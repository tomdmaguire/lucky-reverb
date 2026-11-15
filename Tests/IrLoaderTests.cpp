#include "dsp/IrLoader.h"

namespace
{
constexpr double rate = 48000.0;
constexpr int blockSize = 256;

/** Largest output sample with the dry signal off, after feeding noise for about half a second. */
float wetPeak (lucky::ReverbEngine& engine)
{
    juce::AudioBuffer<float> block (2, blockSize);
    juce::Random random (9);
    auto peak = 0.0f;
    for (int b = 0; b < static_cast<int> (0.5 * rate / blockSize); ++b)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                block.setSample (ch, i, random.nextFloat() - 0.5f);
        engine.process (block);
        peak = std::max ({ peak, block.getMagnitude (0, 0, blockSize), block.getMagnitude (1, 0, blockSize) });
    }
    return peak;
}

void writeDecayingIr (const juce::File& file)
{
    juce::AudioBuffer<float> ir (2, static_cast<int> (0.5 * rate));
    juce::Random random (4);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < ir.getNumSamples(); ++i)
            ir.setSample (ch, i, (random.nextFloat() - 0.5f) * std::exp (-10.0f * static_cast<float> (i / rate)));

    juce::WavAudioFormat format;
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    const auto options = juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24);
    if (auto writer = format.createWriterFor (stream, options))
        writer->writeFromAudioSampleBuffer (ir, 0, ir.getNumSamples());
}

lucky::IrEntry entryFor (const juce::File& file)
{
    lucky::IrEntry entry { lucky::firstCustomCategoryIndex, "Tests", 0, file.getFileNameWithoutExtension(), {}, {}, {} };
    entry.filesByRate[static_cast<int> (rate)] = file;
    return entry;
}

template <typename Condition>
bool waitFor (Condition condition)
{
    const auto deadline = juce::Time::getMillisecondCounter() + 5000;
    while (! condition() && juce::Time::getMillisecondCounter() < deadline)
        juce::Thread::sleep (10);
    return condition();
}
} // namespace

class IrLoaderTests final : public juce::UnitTest
{
public:
    IrLoaderTests() : juce::UnitTest ("IrLoader", "Lucky Reverb") {}

    void runTest() override
    {
        const auto workspace = juce::File::createTempFile ("lucky-reverb-loader");
        workspace.createDirectory();
        const auto good = workspace.getChildFile ("Room.wav");
        writeDecayingIr (good);
        const auto broken = workspace.getChildFile ("Broken.wav");
        broken.replaceWithText ("not audio");

        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (0.0f, 1.0f);
        std::atomic<float> decay { 100.0f }, damping { 20000.0f };
        lucky::IrLoader loader (engine, decay, damping);

        beginTest ("a readable IR plays");
        loader.requestEntry (entryFor (good), rate);
        expect (waitFor ([&] { return loader.getOriginalT60() > 0.0f; }));
        juce::Thread::sleep (200);
        expectGreaterThan (wetPeak (engine), 0.01f);

        beginTest ("an IR that can't be read silences the reverb and reports it");
        loader.requestEntry (entryFor (broken), rate);
        expect (waitFor ([&] { return loader.hasFailed(); }));
        juce::Thread::sleep (200);
        wetPeak (engine);
        expectLessThan (wetPeak (engine), 1.0e-6f);

        beginTest ("silence on request, e.g. for a program missing from the library");
        loader.requestEntry (entryFor (good), rate);
        expect (waitFor ([&] { return ! loader.hasFailed() && loader.getOriginalT60() > 0.0f; }));
        loader.requestSilence();
        expect (waitFor ([&] { return loader.getOriginalT60() <= 0.0f; }));
        juce::Thread::sleep (200);
        wetPeak (engine);
        expectLessThan (wetPeak (engine), 1.0e-6f);

        workspace.deleteRecursively();
    }
};

static IrLoaderTests irLoaderTests;
