#include "IrDownloader.h"
#include "IrLibrary.h"

namespace lucky
{

namespace
{
constexpr int connectionTimeoutMs = 20000;
constexpr int chunkSize = 1 << 16;
constexpr juce::uint32 notifyIntervalMs = 100;
constexpr juce::int64 minimumFreeBytes = 3LL * 1024 * 1024 * 1024;
constexpr juce::int64 unpackMarginBytes = 64LL * 1024 * 1024;
const juce::String partialFileName { ".lucky-reverb-download.zip" };

juce::String megabytes (juce::int64 bytes)
{
    return juce::String (juce::roundToInt (static_cast<double> (bytes) / (1024.0 * 1024.0)));
}

bool shouldExtract (const juce::String& entryName)
{
    const auto fileName = entryName.fromLastOccurrenceOf ("/", false, false);
    return ! entryName.startsWith ("__MACOSX") && ! fileName.startsWithChar ('.') && ! isSamplicitySplitFile (fileName);
}
} // namespace

IrDownloader::IrDownloader() : juce::Thread ("Lucky Reverb IR download") {}

IrDownloader::~IrDownloader()
{
    stopNow();
    stopThread (10000);
}

void IrDownloader::start (const juce::URL& archive, const juce::File& destination)
{
    if (isBusy())
        return;

    stopNow();
    stopThread (2000);
    cancelled = false;
    source = archive;
    target = destination;
    setStatus (Stage::downloading, 0.0f, "Connecting...");
    startThread();
}

void IrDownloader::cancel()
{
    cancelled = true;
    stopNow();
    setStatus (Stage::idle, 0.0f, {});
}

void IrDownloader::stopNow()
{
    signalThreadShouldExit();
    const juce::ScopedLock scope (lock);
    if (activeStream != nullptr)
        activeStream->cancel();
}

IrDownloader::Status IrDownloader::getStatus() const
{
    const juce::ScopedLock scope (lock);
    return status;
}

bool IrDownloader::isBusy() const
{
    const auto stage = getStatus().stage;
    return stage == Stage::downloading || stage == Stage::unpacking;
}

void IrDownloader::setStatus (Stage stage, float progress, const juce::String& detail)
{
    if (cancelled && stage != Stage::idle)
        return;

    {
        const juce::ScopedLock scope (lock);
        status = { stage, progress, detail };
    }

    const auto now = juce::Time::getMillisecondCounter();
    const auto stageChange = stage != Stage::downloading && stage != Stage::unpacking;
    if (stageChange || now - lastNotifyMs >= notifyIntervalMs)
    {
        lastNotifyMs = now;
        sendChangeMessage();
    }
}

void IrDownloader::run()
{
    if (! target.createDirectory())
    {
        setStatus (Stage::failed, 0.0f, "Couldn't create " + target.getFullPathName());
        return;
    }

    if (target.getBytesFreeOnVolume() < minimumFreeBytes)
    {
        setStatus (Stage::failed, 0.0f, "Not enough free disk space: the IRs need about 3 GB while unpacking.");
        return;
    }

    auto archiveFile = target.getChildFile (partialFileName);
    const auto ok = download (archiveFile) && unpack (archiveFile);
    archiveFile.deleteFile();

    if (ok)
        setStatus (Stage::finished, 1.0f, "Done");
}

std::unique_ptr<juce::InputStream> IrDownloader::open()
{
    if (source.isLocalFile())
    {
        auto file = source.getLocalFile().createInputStream();
        if (file == nullptr)
            setStatus (Stage::failed, 0.0f, "Couldn't reach Samplicity. Check your internet connection and try again.");
        return file;
    }

    auto web = std::make_unique<juce::WebInputStream> (source, false);
    web->withConnectionTimeout (connectionTimeoutMs);
    {
        const juce::ScopedLock scope (lock);
        activeStream = web.get();
    }

    const auto forget = [this]
    {
        const juce::ScopedLock scope (lock);
        activeStream = nullptr;
    };

    if (threadShouldExit() || ! web->connect (nullptr))
    {
        forget();
        setStatus (Stage::failed, 0.0f, "Couldn't reach Samplicity. Check your internet connection and try again.");
        return nullptr;
    }

    const auto statusCode = web->getStatusCode();
    const auto contentType = web->getResponseHeaders().getValue ("Content-Type", {});
    if (statusCode != 200 || contentType.containsIgnoreCase ("text/html"))
    {
        forget();
        setStatus (Stage::failed, 0.0f, "Samplicity's server didn't send the IRs (error " + juce::String (statusCode) + "). Try again later.");
        return nullptr;
    }

    forget();
    return web;
}

bool IrDownloader::download (juce::File& archiveFile)
{
    auto stream = open();
    if (stream == nullptr)
        return false;

    if (auto* web = dynamic_cast<juce::WebInputStream*> (stream.get()))
    {
        const juce::ScopedLock scope (lock);
        activeStream = web;
    }

    const juce::ErasedScopeGuard forgetStream ([this]
    {
        const juce::ScopedLock scope (lock);
        activeStream = nullptr;
    });

    archiveFile.deleteFile();
    juce::FileOutputStream output (archiveFile);
    if (! output.openedOk())
    {
        setStatus (Stage::failed, 0.0f, "Couldn't write to " + archiveFile.getParentDirectory().getFullPathName());
        return false;
    }

    const auto total = stream->getTotalLength();
    juce::HeapBlock<char> buffer (chunkSize);
    juce::int64 received = 0;

    while (! stream->isExhausted())
    {
        if (threadShouldExit())
            return false;

        const auto read = stream->read (buffer.get(), chunkSize);
        if (read < 0)
            break;
        if (read == 0)
        {
            if (stream->isExhausted())
                break;
            continue;
        }

        if (! output.write (buffer.get(), static_cast<size_t> (read)))
        {
            setStatus (Stage::failed, 0.0f, "Ran out of disk space while downloading.");
            return false;
        }

        received += read;
        const auto progress = total > 0 ? static_cast<float> (static_cast<double> (received) / static_cast<double> (total)) : 0.0f;
        setStatus (Stage::downloading, progress,
                   "Downloading " + megabytes (received) + (total > 0 ? " of " + megabytes (total) : juce::String()) + " MB");
    }

    output.flush();
    if (received == 0 || (total > 0 && received < total))
    {
        setStatus (Stage::failed, 0.0f, "The download stopped early. Check your connection and try again.");
        return false;
    }

    return true;
}

bool IrDownloader::unpack (const juce::File& archiveFile)
{
    juce::ZipFile zip (archiveFile);
    const auto count = zip.getNumEntries();
    if (count == 0)
    {
        setStatus (Stage::failed, 0.0f, "The downloaded file isn't a valid archive. Try again later.");
        return false;
    }

    juce::int64 unpackedBytes = 0;
    for (int i = 0; i < count; ++i)
        if (const auto* entry = zip.getEntry (i); entry != nullptr && shouldExtract (entry->filename))
            unpackedBytes += entry->uncompressedSize;

    if (target.getBytesFreeOnVolume() < unpackedBytes + unpackMarginBytes)
    {
        setStatus (Stage::failed, 0.0f, "Not enough free disk space: the IRs need " + megabytes (unpackedBytes) + " MB.");
        return false;
    }

    for (int i = 0; i < count; ++i)
    {
        if (threadShouldExit())
            return false;

        if (const auto* entry = zip.getEntry (i); entry != nullptr && shouldExtract (entry->filename))
            if (! extract (zip, i, target.getChildFile (entry->filename)))
                return false;

        setStatus (Stage::unpacking, static_cast<float> (i + 1) / static_cast<float> (count), "Unpacking IRs...");
    }

    return true;
}

bool IrDownloader::extract (juce::ZipFile& zip, int index, const juce::File& file)
{
    const auto* entry = zip.getEntry (index);
    if (entry->filename.endsWithChar ('/'))
        return true;

    if (entry->isSymbolicLink || ! file.isAChildOf (target))
    {
        setStatus (Stage::failed, 0.0f, "The downloaded archive has an unexpected file in it: " + entry->filename);
        return false;
    }

    const std::unique_ptr<juce::InputStream> input (zip.createStreamForEntry (index));
    const auto folderMade = file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream output (file);
    if (input == nullptr || folderMade.failed() || ! output.openedOk())
    {
        setStatus (Stage::failed, 0.0f, "Couldn't write " + file.getFullPathName());
        return false;
    }

    const auto written = output.writeFromInputStream (*input, -1);
    output.flush();
    if (written != entry->uncompressedSize || output.getStatus().failed())
    {
        setStatus (Stage::failed, 0.0f, "Ran out of disk space while unpacking. Free some space and try again.");
        return false;
    }

    return true;
}

} // namespace lucky
