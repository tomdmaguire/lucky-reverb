#include "dsp/ReverbEngine.h"

namespace
{
constexpr int blockSize = 256;
constexpr std::array<double, 4> sampleRates { 44100.0, 48000.0, 88200.0, 96000.0 };

lucky::TrueStereoIr makeDecayingIr (double sampleRate, int length)
{
    juce::AudioBuffer<float> quad (4, length);
    juce::Random random (7);
    for (int ch = 0; ch < 4; ++ch)
        for (int i = 0; i < length; ++i)
            quad.setSample (ch, i, (random.nextFloat() - 0.5f) * std::exp (-6.9f * static_cast<float> (i) / static_cast<float> (length)));
    return lucky::splitTrueStereo (quad, sampleRate);
}

lucky::TrueStereoIr makeUnitImpulse (double sampleRate)
{
    juce::AudioBuffer<float> quad (4, 64);
    quad.clear();
    quad.setSample (0, 0, 1.0f);
    quad.setSample (3, 0, 1.0f);
    return lucky::splitTrueStereo (quad, sampleRate);
}

float blockPeak (const juce::AudioBuffer<float>& buffer)
{
    return std::max (buffer.getMagnitude (0, 0, buffer.getNumSamples()), buffer.getMagnitude (1, 0, buffer.getNumSamples()));
}

/** Processes near-silent blocks until the engine reports an IR of the expected length, or gives up. */
void waitForIr (lucky::ReverbEngine& engine, int expectedLength)
{
    juce::AudioBuffer<float> block (2, blockSize);
    for (int attempt = 0; attempt < 2000 && engine.getCurrentIrSize() != expectedLength; ++attempt)
    {
        block.clear();
        for (int ch = 0; ch < 2; ++ch)
            block.setSample (ch, 0, 1.0e-3f);
        engine.process (block);
        juce::Thread::sleep (1);
    }
}

void processSilence (lucky::ReverbEngine& engine, int blocks)
{
    juce::AudioBuffer<float> block (2, blockSize);
    for (int i = 0; i < blocks; ++i)
    {
        block.clear();
        engine.process (block);
    }
}
} // namespace

class ReverbEngineTests final : public juce::UnitTest
{
public:
    ReverbEngineTests() : juce::UnitTest ("ReverbEngine", "Lucky Reverb") {}

    void runTest() override
    {
        for (const auto rate : sampleRates)
        {
            const auto label = " at " + juce::String (rate / 1000.0, 1) + " kHz";
            testTailAndIdle (rate, label);
            testPredelay (rate, label);
            testResampledIr (rate, label);
            testWidth (rate, label);

            beginTest ("head plus background tail nulls against one full convolution" + label);
            expectLessThan (nullAgainstFullConvolution (rate), -100.0f);

            beginTest ("dry passes at exactly unity with the reverb at -inf" + label);
            expectLessThan (dryError (rate, 1.0f, 0.0f, 1.0f), 1.0e-6f);

            beginTest ("send mode removes the dry signal" + label);
            expectLessThan (dryError (rate, 0.0f, 0.0f, 0.0f), 1.0e-6f);

            beginTest ("the reverb is silent until an IR has loaded" + label);
            expectLessThan (dryError (rate, 0.0f, 1.0f, 0.0f), 1.0e-6f);

            testNonFiniteInput (rate, label);
        }
    }

    void testNonFiniteInput (double rate, const juce::String& label)
    {
        beginTest ("a NaN or infinite input sample doesn't stick" + label);
        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (1.0f, 1.0f);
        engine.setLowCut (200.0f);
        engine.reset();
        engine.loadIr (makeUnitImpulse (rate));
        waitForIr (engine, 64);

        juce::AudioBuffer<float> block (2, blockSize);
        block.clear();
        block.setSample (0, 10, std::numeric_limits<float>::quiet_NaN());
        block.setSample (1, 20, std::numeric_limits<float>::infinity());
        engine.process (block);

        auto finite = true;
        for (int b = 0; b < 8; ++b)
        {
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < blockSize; ++i)
                    block.setSample (ch, i, 0.1f);
            engine.process (block);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < blockSize; ++i)
                    finite = finite && std::isfinite (block.getSample (ch, i));
        }
        expect (finite);
    }

private:
    void testTailAndIdle (double rate, const juce::String& label)
    {
        const auto irLength = static_cast<int> (rate / 2.0);
        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (0.0f, 1.0f);
        engine.loadIr (makeDecayingIr (rate, irLength));
        waitForIr (engine, irLength);

        beginTest ("IR loads" + label);
        expectEquals (engine.getCurrentIrSize(), irLength);

        processSilence (engine, 4 * irLength / blockSize);

        beginTest ("the tail rings out after the input stops" + label);
        juce::AudioBuffer<float> block (2, blockSize);
        block.clear();
        block.setSample (0, 0, 1.0f);
        block.setSample (1, 0, 1.0f);
        engine.process (block);

        auto lastAudibleBlock = 0;
        for (int b = 1; b < 3 * irLength / blockSize; ++b)
        {
            block.clear();
            engine.process (block);
            if (blockPeak (block) > 1.0e-5f)
                lastAudibleBlock = b;
        }
        expectGreaterThan (lastAudibleBlock * blockSize, irLength * 3 / 4);

        beginTest ("goes idle and outputs silence after the tail" + label);
        block.clear();
        engine.process (block);
        expectEquals (blockPeak (block), 0.0f);
    }

    void testPredelay (double rate, const juce::String& label)
    {
        beginTest ("100 ms pre-delay lands on the right sample" + label);
        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (0.0f, 1.0f);
        engine.setPredelayMs (100.0f);
        engine.reset();
        engine.loadIr (makeUnitImpulse (rate));
        waitForIr (engine, 64);
        processSilence (engine, static_cast<int> (rate / blockSize));

        const auto expectedDelay = juce::roundToInt (0.1 * rate);
        const auto blocks = expectedDelay / blockSize + 4;
        juce::AudioBuffer<float> block (2, blockSize);
        auto peakIndex = -1;
        auto peakValue = 0.0f;

        for (int b = 0; b < blocks; ++b)
        {
            block.clear();
            if (b == 0)
            {
                block.setSample (0, 0, 1.0f);
                block.setSample (1, 0, 1.0f);
            }
            engine.process (block);

            for (int i = 0; i < blockSize; ++i)
                if (std::abs (block.getSample (0, i)) > peakValue)
                {
                    peakValue = std::abs (block.getSample (0, i));
                    peakIndex = b * blockSize + i;
                }
        }

        expectWithinAbsoluteError (peakIndex, expectedDelay, 1);
    }

    void testResampledIr (double rate, const juce::String& label)
    {
        beginTest ("a 48 kHz IR keeps its timing and level" + label);
        constexpr double irRate = 48000.0;
        constexpr int irLength = 256, impulseAt = 20;
        juce::AudioBuffer<float> quad (4, irLength);
        quad.clear();
        quad.setSample (0, impulseAt, 1.0f);
        quad.setSample (3, impulseAt, 1.0f);

        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (0.0f, 1.0f);
        engine.reset();
        engine.loadIr (lucky::splitTrueStereo (quad, irRate));
        waitForIr (engine, static_cast<int> (std::ceil (irLength * rate / irRate)));
        processSilence (engine, static_cast<int> (rate / blockSize));

        auto peakIndex = -1;
        auto peakValue = 0.0f;
        juce::AudioBuffer<float> block (2, blockSize);
        for (int b = 0; b < 4; ++b)
        {
            block.clear();
            if (b == 0)
                for (int ch = 0; ch < 2; ++ch)
                    block.setSample (ch, 0, 1.0f);
            engine.process (block);
            for (int i = 0; i < blockSize; ++i)
                if (std::abs (block.getSample (0, i)) > peakValue)
                {
                    peakValue = std::abs (block.getSample (0, i));
                    peakIndex = b * blockSize + i;
                }
        }
        expectWithinAbsoluteError (peakIndex, juce::roundToInt (impulseAt * rate / irRate), 1);

        const auto amplitude = 0.5f;
        const auto step = juce::MathConstants<double>::twoPi * 1000.0 / rate;
        const auto blocks = static_cast<int> (0.5 * rate / blockSize);
        double sumSquares = 0.0;
        int counted = 0;
        for (int b = 0, n = 0; b < blocks; ++b)
        {
            for (int i = 0; i < blockSize; ++i, ++n)
                for (int ch = 0; ch < 2; ++ch)
                    block.setSample (ch, i, amplitude * static_cast<float> (std::sin (step * n)));
            engine.process (block);
            if (b >= blocks / 2)
                for (int i = 0; i < blockSize; ++i, ++counted)
                    sumSquares += block.getSample (0, i) * block.getSample (0, i);
        }
        const auto rmsDb = juce::Decibels::gainToDecibels (static_cast<float> (std::sqrt (sumSquares / counted)));
        expectWithinAbsoluteError (rmsDb, juce::Decibels::gainToDecibels (amplitude / std::sqrt (2.0f)), 0.5f);
    }

    void testWidth (double rate, const juce::String& label)
    {
        beginTest ("width scales the reverb's side signal and leaves its mid alone" + label);
        lucky::ReverbEngine engine;
        engine.setNonRealtime (true);
        engine.prepare (rate, blockSize);
        engine.setOutputGains (0.0f, 1.0f);
        engine.loadIr (makeUnitImpulse (rate));
        waitForIr (engine, 64);

        for (const auto [amount, expectedLeft, expectedRight] : { std::tuple { 1.0f, 1.0f, 0.0f },
                                                                  std::tuple { 0.5f, 0.75f, 0.25f },
                                                                  std::tuple { 0.0f, 0.5f, 0.5f } })
        {
            engine.setWidth (amount);
            engine.reset();

            juce::AudioBuffer<float> block (2, blockSize);
            block.clear();
            for (int i = 0; i < blockSize; ++i)
                block.setSample (0, i, 0.5f * std::sin (0.05f * static_cast<float> (i)));
            const auto input = block;
            engine.process (block);

            auto worst = 0.0f;
            for (int i = 0; i < blockSize; ++i)
            {
                worst = std::max (worst, std::abs (block.getSample (0, i) - expectedLeft * input.getSample (0, i)));
                worst = std::max (worst, std::abs (block.getSample (1, i) - expectedRight * input.getSample (0, i)));
            }
            expectLessThan (worst, 1.0e-5f, "width " + juce::String (amount));
        }
    }

    /** Renders noise through the engine (64-sample blocks paced at roughly real time, background tail running) and through a single full-length
        JUCE convolution per side, returning the peak difference relative to the reference peak, in dB. */
    float nullAgainstFullConvolution (double rate)
    {
        const auto irLength = static_cast<int> (rate * 0.6);
        const auto inputLength = static_cast<int> (rate * 1.0);
        const auto ir = makeDecayingIr (rate, irLength);

        juce::AudioBuffer<float> input (2, inputLength);
        juce::Random random (5);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < inputLength; ++i)
                input.setSample (ch, i, random.nextFloat() - 0.5f);

        lucky::ReverbEngine engine;
        engine.prepare (rate, 64);
        engine.setOutputGains (0.0f, 1.0f);
        engine.reset();
        auto engineIr = ir;
        engine.loadIr (std::move (engineIr));
        waitForIr (engine, irLength);
        engine.reset();

        juce::AudioBuffer<float> rendered (input);
        juce::AudioBuffer<float> block (2, 64);
        for (int start = 0; start < inputLength; start += 64)
        {
            const auto count = std::min (64, inputLength - start);
            block.setSize (2, count, false, false, true);
            for (int ch = 0; ch < 2; ++ch)
                block.copyFrom (ch, 0, input, ch, start, count);
            engine.process (block);
            for (int ch = 0; ch < 2; ++ch)
                rendered.copyFrom (ch, start, block, ch, 0, count);
            juce::Thread::sleep (juce::roundToInt (1000.0 * 64.0 / rate));
        }
        expectEquals (engine.getTailUnderflowCount(), static_cast<juce::int64> (0));

        juce::AudioBuffer<float> expected (2, inputLength);
        expected.clear();
        const std::array<const juce::AudioBuffer<float>*, 2> sides { &ir.fromLeft, &ir.fromRight };
        for (int side = 0; side < 2; ++side)
        {
            juce::dsp::Convolution full;
            full.prepare ({ rate, static_cast<juce::uint32> (inputLength), 2 });
            auto copy = *sides[static_cast<size_t> (side)];
            full.loadImpulseResponse (std::move (copy), rate, juce::dsp::Convolution::Stereo::yes,
                                      juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);

            juce::AudioBuffer<float> probe (2, 64);
            for (int attempt = 0; attempt < 2000 && full.getCurrentIRSize() != irLength; ++attempt)
            {
                probe.clear();
                auto probeBlock = juce::dsp::AudioBlock<float> (probe);
                full.process (juce::dsp::ProcessContextReplacing<float> (probeBlock));
                juce::Thread::sleep (1);
            }
            full.reset();

            juce::AudioBuffer<float> sideInput (2, inputLength);
            sideInput.copyFrom (0, 0, input, side, 0, inputLength);
            sideInput.copyFrom (1, 0, input, side, 0, inputLength);
            auto sideBlock = juce::dsp::AudioBlock<float> (sideInput);
            full.process (juce::dsp::ProcessContextReplacing<float> (sideBlock));
            for (int ch = 0; ch < 2; ++ch)
                expected.addFrom (ch, 0, sideInput, ch, 0, inputLength);
        }

        auto peak = 0.0f, difference = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < inputLength; ++i)
            {
                peak = std::max (peak, std::abs (expected.getSample (ch, i)));
                difference = std::max (difference, std::abs (expected.getSample (ch, i) - rendered.getSample (ch, i)));
            }

        const auto db = juce::Decibels::gainToDecibels (difference / std::max (peak, 1.0e-9f), -200.0f);
        logMessage ("null depth at " + juce::String (rate) + " Hz: " + juce::String (db, 1) + " dB");
        return db;
    }

    /** Largest difference between output and input * expectedDryGain with the given output gains and no IR loaded. */
    static float dryError (double rate, float dry, float wet, float expectedDryGain)
    {
        lucky::ReverbEngine engine;
        engine.prepare (rate, blockSize);
        engine.setOutputGains (dry, wet);
        engine.reset();

        juce::AudioBuffer<float> input (2, blockSize);
        juce::Random random (3);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                input.setSample (ch, i, random.nextFloat() - 0.5f);

        auto output = input;
        engine.process (output);

        auto worst = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < blockSize; ++i)
                worst = std::max (worst, std::abs (output.getSample (ch, i) - input.getSample (ch, i) * expectedDryGain));
        return worst;
    }
};

static ReverbEngineTests reverbEngineTests;
