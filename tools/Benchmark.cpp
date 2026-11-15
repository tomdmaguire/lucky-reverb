#include "dsp/DecayShaper.h"
#include "dsp/ReverbEngine.h"
#include "ir/IrLibrary.h"
#include <iostream>

namespace
{
constexpr double secondsToProcess = 20.0;
double sampleRate = 48000.0;
double irSampleRate = 48000.0;

struct Result { double averagePercent, worstBlockPercent, p999Percent; };

Result measure (const juce::AudioBuffer<float>& quad, int headSize, int blockSize)
{
    lucky::ReverbEngine engine (headSize);
    engine.prepare (sampleRate, blockSize);
    engine.setOutputGains (0.0f, 1.0f);
    engine.setLowCut (80.0f);

    juce::AudioBuffer<float> copy (quad);
    engine.loadIr (lucky::splitTrueStereo (copy, irSampleRate));
    const auto expectedSize = static_cast<int> (quad.getNumSamples() * sampleRate / irSampleRate * 0.9);

    juce::AudioBuffer<float> block (2, blockSize);
    juce::Random random (1);
    const auto fillNoise = [&]
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                block.setSample (ch, i, random.nextFloat() * 0.2f - 0.1f);
    };

    while (engine.getCurrentIrSize() < expectedSize)
    {
        fillNoise();
        engine.process (block);
        juce::Thread::sleep (1);
    }

    const auto numBlocks = static_cast<int> (secondsToProcess * sampleRate / blockSize);
    double busySeconds = 0.0, worstBlock = 0.0;
    std::vector<double> times;
    times.reserve (static_cast<size_t> (numBlocks));
    for (int b = 0; b < numBlocks; ++b)
    {
        fillNoise();
        const auto start = juce::Time::getHighResolutionTicks();
        engine.process (block);
        const auto elapsed = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
        busySeconds += elapsed;
        worstBlock = std::max (worstBlock, elapsed);
        times.push_back (elapsed);
    }

    std::sort (times.begin(), times.end());
    const auto p999 = times[static_cast<size_t> (static_cast<double> (times.size()) * 0.999)];

    return { 100.0 * busySeconds / secondsToProcess, 100.0 * worstBlock / (blockSize / sampleRate), 100.0 * p999 / (blockSize / sampleRate) };
}
/** Decaying noise standing in for a long user IR (4 channels, about 6 dB lost every 2 s). */
juce::AudioBuffer<float> syntheticIr (double seconds, double rate)
{
    juce::AudioBuffer<float> quad (4, static_cast<int> (seconds * rate));
    juce::Random random (7);
    for (int ch = 0; ch < 4; ++ch)
        for (int i = 0; i < quad.getNumSamples(); ++i)
            quad.setSample (ch, i, (random.nextFloat() - 0.5f) * std::exp (-0.35f * static_cast<float> (i / rate)));
    lucky::normaliseEnergy (quad);
    return quad;
}

/** Plays noise through the engine at the pace of a real audio device and counts tail samples the background thread
    missed, then renders the same length offline (tail inline) to time the whole convolution. */
int paced (const juce::AudioBuffer<float>& quad, int blockSize, double seconds)
{
    lucky::ReverbEngine engine;
    engine.prepare (sampleRate, blockSize);
    engine.setOutputGains (0.0f, 1.0f);
    engine.loadIr (lucky::splitTrueStereo (quad, irSampleRate));
    const auto expectedSize = static_cast<int> (quad.getNumSamples() * sampleRate / irSampleRate * 0.9);

    juce::AudioBuffer<float> block (2, blockSize);
    juce::Random random (1);
    const auto fillNoise = [&]
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                block.setSample (ch, i, random.nextFloat() * 0.2f - 0.1f);
    };

    while (engine.getCurrentIrSize() < expectedSize)
    {
        fillNoise();
        engine.process (block);
        juce::Thread::sleep (1);
    }

    const auto startUnderflows = engine.getTailUnderflowCount();
    const auto blockSeconds = blockSize / sampleRate;
    const auto numBlocks = static_cast<int> (seconds / blockSeconds);
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int b = 0; b < numBlocks; ++b)
    {
        fillNoise();
        engine.process (block);
        const auto due = start + (b + 1) * blockSeconds * 1000.0;
        while (juce::Time::getMillisecondCounterHiRes() < due)
            juce::Thread::sleep (juce::jmax (0, static_cast<int> (due - juce::Time::getMillisecondCounterHiRes()) - 1));
    }
    const auto underflows = engine.getTailUnderflowCount() - startUnderflows;

    engine.setNonRealtime (true);
    const auto offlineStart = juce::Time::getHighResolutionTicks();
    for (int b = 0; b < numBlocks; ++b)
    {
        fillNoise();
        engine.process (block);
    }
    const auto offlineSeconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - offlineStart);

    std::cout << "paced " << seconds << " s at " << sampleRate << " Hz, block " << blockSize << ": " << underflows
              << " tail samples missed; offline (whole convolution on one thread) " << juce::String (100.0 * offlineSeconds / (numBlocks * blockSeconds), 1)
              << " % of real time\n";
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc >= 3 && juce::String (argv[1]) == "--paced")
    {
        double rate = 0.0;
        const juce::String source (argv[2]);
        sampleRate = argc > 3 ? std::atof (argv[3]) : 48000.0;
        const auto blockSize = argc > 4 ? std::atoi (argv[4]) : 64;
        auto ir = source.startsWith ("synthetic:") ? syntheticIr (source.fromFirstOccurrenceOf (":", false, false).getDoubleValue(), sampleRate)
                                                   : lucky::readIrFile (juce::File (source), rate);
        irSampleRate = source.startsWith ("synthetic:") ? sampleRate : rate;
        if (! source.startsWith ("synthetic:"))
            lucky::normaliseEnergy (ir);
        return paced (ir, blockSize, 10.0);
    }

    if (argc < 2)
    {
        std::cerr << "usage: LuckyReverbBench <ir.wav> [decay ratio] [block size] [host sample rate]\n"
                     "       LuckyReverbBench --paced <ir.wav | synthetic:seconds> [host sample rate] [block size]\n";
        return 1;
    }

    double rate = 0.0;
    auto ir = lucky::readIrFile (juce::File (argv[1]), rate);
    irSampleRate = rate;
    sampleRate = argc > 4 ? std::atof (argv[4]) : rate;
    std::cout << "host rate " << sampleRate << " Hz, IR rate " << rate << " Hz\n";
    lucky::normaliseEnergy (ir);

    if (argc > 2)
    {
        const auto ratio = static_cast<float> (std::atof (argv[2]));
        const auto profile = lucky::analyse (ir, rate);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        ir = lucky::shortenDecay (ir, rate, profile, ratio);
        std::cout << "shortenDecay(" << ratio << ") took " << juce::Time::getMillisecondCounterHiRes() - start << " ms\n";
    }

    std::cout << juce::File (argv[1]).getFileNameWithoutExtension() << ": " << ir.getNumSamples() / rate << " s, "
              << ir.getNumChannels() << " ch\n";

    const auto blockSizes = argc > 3 ? std::vector<int> { std::atoi (argv[3]) } : std::vector<int> { 64, 128, 512 };
    for (const auto blockSize : blockSizes)
        for (const auto headSize : { 1024, 2048, 4096 })
        {
            const auto result = measure (ir, headSize, blockSize);
            std::cout << "block " << blockSize << "  head " << headSize << "  avg " << juce::String (result.averagePercent, 2)
                      << " %  p99.9 block " << juce::String (result.p999Percent, 1) << " %  worst block " << juce::String (result.worstBlockPercent, 1) << " % of budget\n";
        }

    return 0;
}
