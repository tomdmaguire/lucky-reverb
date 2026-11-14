#pragma once

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

namespace lucky
{

/** Downloads an IR archive and unpacks it into a folder on a background thread, reporting progress. */
class IrDownloader final : public juce::ChangeBroadcaster,
                           private juce::Thread
{
public:
    /** Samplicity's free Bricasti M7 archive. */
    static inline const juce::URL bricastiArchive {
        "https://cdn.samplicity.com/downloads/Samplicity%20-%20Bricasti%20IRs%20version%202023-10.zip"
    };

    /** Samplicity's downloads page, offered when the one-click download fails. */
    static inline const juce::URL samplicityDownloadsPage { "https://www.samplicity.com/downloads/" };

    /** Approximate download size shown to the user before starting. */
    static constexpr int bricastiArchiveMegabytes = 964;

    enum class Stage { idle, downloading, unpacking, finished, failed };

    struct Status
    {
        Stage stage = Stage::idle;
        float progress = 0.0f;
        juce::String detail;
    };

    IrDownloader();
    ~IrDownloader() override;

    /** Starts downloading the archive into a temporary file inside destination, then unpacks it there. Ignored while busy. */
    void start (const juce::URL& archive, const juce::File& destination);

    /** Stops a download or unpack in progress without waiting for it; the background thread removes the partial
        download as it finishes. */
    void cancel();

    /** Current stage, progress (0-1) and a human-readable detail line. */
    Status getStatus() const;

    /** True while downloading or unpacking. */
    bool isBusy() const;

private:
    void run() override;
    bool download (juce::File& archiveFile);
    std::unique_ptr<juce::InputStream> open();
    bool unpack (const juce::File& archiveFile);
    bool extract (juce::ZipFile& zip, int index, const juce::File& file);
    void setStatus (Stage stage, float progress, const juce::String& detail);
    void stopNow();

    mutable juce::CriticalSection lock;
    Status status;
    juce::WebInputStream* activeStream = nullptr;
    std::atomic<bool> cancelled { false };
    juce::URL source;
    juce::File target;
    juce::uint32 lastNotifyMs = 0;
};

} // namespace lucky
