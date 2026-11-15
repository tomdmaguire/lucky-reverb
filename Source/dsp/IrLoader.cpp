#include "IrLoader.h"
#include "DecayShaper.h"

namespace lucky
{

namespace
{
constexpr int pollIntervalMs = 10;
constexpr float ratioTolerance = 0.001f;
constexpr float dampingToleranceHz = 1.0f;
} // namespace

bool IrLoader::Shape::differsFrom (const Shape& other) const noexcept
{
    return std::abs (ratio - other.ratio) > ratioTolerance || std::abs (dampingHz - other.dampingHz) > dampingToleranceHz;
}

IrLoader::IrLoader (ReverbEngine& engineToFeed, std::atomic<float>& decayPercentSource, std::atomic<float>& dampingHzSource)
    : juce::Thread ("Lucky Reverb IR loader"), engine (engineToFeed), decayPercent (decayPercentSource), dampingHz (dampingHzSource)
{
    startThread();
}

IrLoader::~IrLoader()
{
    stopThread (5000);
}

void IrLoader::requestEntry (const IrEntry& entry, double hostSampleRate)
{
    const juce::ScopedLock scope (requestLock);
    pendingEntry = entry;
    pendingRate = hostSampleRate;
    pendingSilence = false;
    notify();
}

void IrLoader::requestSilence()
{
    const juce::ScopedLock scope (requestLock);
    pendingEntry.reset();
    pendingSilence = true;
    notify();
}

void IrLoader::invalidate()
{
    forceRebuild = true;
    notify();
}

IrLoader::Shape IrLoader::readShape() const noexcept
{
    return { juce::jlimit (0.1f, 1.0f, decayPercent.load() / 100.0f), dampingHz.load() };
}

void IrLoader::run()
{
    Shape lastSeen;
    auto stableSinceMs = juce::Time::getMillisecondCounter();

    while (! threadShouldExit())
    {
        wait (pollIntervalMs);

        std::optional<IrEntry> entryToLoad;
        double rateToLoad = 48000.0;
        auto silenceNow = false;
        {
            const juce::ScopedLock scope (requestLock);
            entryToLoad = std::exchange (pendingEntry, std::nullopt);
            rateToLoad = pendingRate;
            silenceNow = std::exchange (pendingSilence, false);
        }

        if (silenceNow)
        {
            failed = false;
            silence();
            continue;
        }

        const auto shape = readShape();
        const auto now = juce::Time::getMillisecondCounter();
        if (shape.differsFrom (lastSeen))
        {
            lastSeen = shape;
            stableSinceMs = now;
        }

        if (entryToLoad)
        {
            loadEntry (*entryToLoad, rateToLoad);
            install (shape);
            continue;
        }

        const auto settled = now - stableSinceMs >= static_cast<juce::uint32> (settleMs);
        if (original.getNumSamples() > 0 && (forceRebuild.exchange (false) || (settled && shape.differsFrom (installed))))
            install (shape);
    }
}

void IrLoader::loadEntry (const IrEntry& entry, double hostSampleRate)
{
    double rate = 0.0;
    auto buffer = readIrEntry (entry, hostSampleRate, rate);
    failed = buffer.getNumSamples() == 0;
    if (failed)
    {
        silence();
        return;
    }

    trimNoiseFloor (buffer, rate);
    normaliseEnergy (buffer);
    trimTail (buffer, rate);
    profile = analyse (buffer, rate);
    original = std::move (buffer);
    originalRate = rate;
    originalT60 = profile.midT60;
}

void IrLoader::silence()
{
    original.setSize (0, 0);
    engine.loadIr ({});
    originalT60 = 0.0f;
    installedDecayRatio = -1.0f;
    installedDampingHz = -1.0f;
}

void IrLoader::install (Shape shape)
{
    if (original.getNumSamples() == 0)
        return;

    const auto shaped = shortenDecay (original, originalRate, profile, shape.ratio, shape.dampingHz);
    engine.loadIr (splitTrueStereo (shaped, originalRate));
    installed = shape;
    installedDecayRatio = shape.ratio;
    installedDampingHz = shape.dampingHz;
}

} // namespace lucky
