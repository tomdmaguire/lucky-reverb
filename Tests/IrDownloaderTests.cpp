#include "ir/IrDownloader.h"
#include "ir/IrLibrary.h"
#include <csignal>

namespace
{
/** A one-route HTTP server on 127.0.0.1 that answers every request with the given handler. */
class TestServer final : private juce::Thread
{
public:
    using Handler = std::function<void (juce::StreamingSocket&, const std::function<bool()>& stopping)>;

    explicit TestServer (Handler handlerToUse) : juce::Thread ("Lucky Reverb test server"), handler (std::move (handlerToUse))
    {
        std::signal (SIGPIPE, SIG_IGN);
        listener.createListener (0, "127.0.0.1");
        startThread();
    }

    ~TestServer() override
    {
        signalThreadShouldExit();
        listener.close();
        stopThread (5000);
    }

    juce::URL url() const { return juce::URL ("http://127.0.0.1:" + juce::String (listener.getBoundPort()) + "/archive.zip"); }

private:
    void run() override
    {
        while (! threadShouldExit())
        {
            const std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
            if (client == nullptr)
                return;

            char request[4096] {};
            client->read (request, sizeof (request) - 1, false);
            handler (*client, [this] { return threadShouldExit(); });
        }
    }

    juce::StreamingSocket listener;
    Handler handler;
};

void send (juce::StreamingSocket& socket, const juce::String& text)
{
    socket.write (text.toRawUTF8(), static_cast<int> (text.getNumBytesAsUTF8()));
}

lucky::IrDownloader::Status waitUntilIdle (lucky::IrDownloader& downloader, int timeoutMs = 20000)
{
    const auto deadline = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);
    while (downloader.isBusy() && juce::Time::getMillisecondCounter() < deadline)
        juce::Thread::sleep (20);
    return downloader.getStatus();
}
} // namespace

class IrDownloaderTests final : public juce::UnitTest
{
public:
    IrDownloaderTests() : juce::UnitTest ("IrDownloader", "Lucky Reverb") {}

    void runTest() override
    {
        const auto workspace = juce::File::createTempFile ("lucky-reverb-download");
        workspace.createDirectory();
        const auto archive = workspace.getChildFile ("archive.zip");
        const auto destination = workspace.getChildFile ("IRs");

        writeArchive (archive, {
            "Samplicity quad channel files, 48 Khz/1 Halls 01 Large Hall, 48K.wav",
            "Samplicity left-right files, 48 Khz/1 Halls 01 Large Hall, 48K L.wav",
            "Samplicity left-right files, 48 Khz/1 Halls 01 Large Hall, 48K R.wav",
            "__MACOSX/Samplicity quad channel files, 48 Khz/._1 Halls 01 Large Hall, 48K.wav",
        });

        beginTest ("downloads and unpacks an archive, skipping split and Mac metadata files");
        lucky::IrDownloader downloader;
        downloader.start (juce::URL (archive), destination);

        const auto deadline = juce::Time::getMillisecondCounter() + 20000;
        while (downloader.isBusy() && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (20);

        const auto status = downloader.getStatus();
        expect (status.stage == lucky::IrDownloader::Stage::finished, status.detail);
        expect (destination.getChildFile ("Samplicity quad channel files, 48 Khz/1 Halls 01 Large Hall, 48K.wav").existsAsFile());
        expect (! destination.getChildFile ("Samplicity left-right files, 48 Khz").exists());
        expect (! destination.getChildFile ("__MACOSX").exists());
        expect (! destination.getChildFile (".lucky-reverb-download.zip").exists());

        beginTest ("reports a failure for a missing archive");
        lucky::IrDownloader failing;
        failing.start (juce::URL (workspace.getChildFile ("missing.zip")), destination);
        const auto failDeadline = juce::Time::getMillisecondCounter() + 20000;
        while (failing.isBusy() && juce::Time::getMillisecondCounter() < failDeadline)
            juce::Thread::sleep (20);
        expect (failing.getStatus().stage == lucky::IrDownloader::Stage::failed);

        testServerErrors (destination);
        testCancel (destination);
        testUnpackFailure (workspace, archive);

        workspace.deleteRecursively();

        const auto realTarget = juce::SystemStats::getEnvironmentVariable ("LUCKY_REVERB_REAL_DOWNLOAD", {});
        if (realTarget.isEmpty())
            return;

        beginTest ("downloads the real Bricasti archive and finds all 134 programs");
        const juce::File realDestination (realTarget);
        lucky::IrDownloader real;
        real.start (lucky::IrDownloader::bricastiArchive, realDestination);
        const auto start = juce::Time::getMillisecondCounter();
        while (real.isBusy() && juce::Time::getMillisecondCounter() - start < 900000)
            juce::Thread::sleep (200);

        expect (real.getStatus().stage == lucky::IrDownloader::Stage::finished, real.getStatus().detail);
        const auto entries = lucky::scanLibrary (realDestination);
        logMessage ("downloaded in " + juce::String ((juce::Time::getMillisecondCounter() - start) / 1000) + " s, "
                    + juce::String (static_cast<int> (entries.size())) + " programs");
        expectEquals (static_cast<int> (entries.size()), 134);
    }

private:
    void testServerErrors (const juce::File& destination)
    {
        beginTest ("reports a server error instead of unpacking the error page");
        TestServer server ([] (juce::StreamingSocket& socket, const std::function<bool()>&)
        {
            send (socket, "HTTP/1.1 404 Not Found\r\nContent-Type: text/html\r\nContent-Length: 9\r\nConnection: close\r\n\r\nNot found");
        });
        lucky::IrDownloader downloader;
        downloader.start (server.url(), destination);
        const auto status = waitUntilIdle (downloader);
        expect (status.stage == lucky::IrDownloader::Stage::failed, status.detail);
        expect (status.detail.contains ("404"), status.detail);
    }

    void testCancel (const juce::File& destination)
    {
        beginTest ("cancelling a slow download returns at once and stays cancelled");
        TestServer server ([] (juce::StreamingSocket& socket, const std::function<bool()>& stopping)
        {
            send (socket, "HTTP/1.1 200 OK\r\nContent-Type: application/zip\r\nContent-Length: 50000000\r\nConnection: close\r\n\r\n");
            const juce::HeapBlock<char> chunk (1024, true);
            while (! stopping() && socket.write (chunk.get(), 1024) == 1024)
                juce::Thread::sleep (50);
        });

        lucky::IrDownloader downloader;
        downloader.start (server.url(), destination);
        const auto deadline = juce::Time::getMillisecondCounter() + 10000;
        while (downloader.getStatus().progress <= 0.0f && juce::Time::getMillisecondCounter() < deadline)
            juce::Thread::sleep (20);
        expect (downloader.getStatus().stage == lucky::IrDownloader::Stage::downloading, downloader.getStatus().detail);

        const auto start = juce::Time::getMillisecondCounterHiRes();
        downloader.cancel();
        expectLessThan (juce::Time::getMillisecondCounterHiRes() - start, 200.0);

        juce::Thread::sleep (1500);
        expect (downloader.getStatus().stage == lucky::IrDownloader::Stage::idle, downloader.getStatus().detail);
        expect (! destination.getChildFile (".lucky-reverb-download.zip").exists());
    }

    void testUnpackFailure (const juce::File& workspace, const juce::File& archive)
    {
        beginTest ("a file that can't be written fails the unpack instead of reporting done");
        const auto destination = workspace.getChildFile ("Blocked");
        destination.getChildFile ("Samplicity quad channel files, 48 Khz/1 Halls 01 Large Hall, 48K.wav/keep").create();
        lucky::IrDownloader downloader;
        downloader.start (juce::URL (archive), destination);
        const auto status = waitUntilIdle (downloader);
        expect (status.stage == lucky::IrDownloader::Stage::failed, status.detail);
    }

    static void writeArchive (const juce::File& archive, std::initializer_list<const char*> entries)
    {
        juce::ZipFile::Builder builder;
        for (const auto* name : entries)
        {
            juce::MemoryOutputStream content;
            content << "not really audio: " << name;
            builder.addEntry (std::make_unique<juce::MemoryInputStream> (content.getMemoryBlock(), true), 0, name, juce::Time::getCurrentTime());
        }

        juce::FileOutputStream output (archive);
        builder.writeToStream (output, nullptr);
    }
};

static IrDownloaderTests irDownloaderTests;
