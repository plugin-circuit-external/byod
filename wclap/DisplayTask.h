/*
    What chowdsp::TimeSliceAudioUIBackgroundTask does with a thread: it keeps the latest samples and computes from them what is
    shown. Here the module collects the samples, and the page computes, with a timer. In between they are a display frame.
*/

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_events/juce_events.h>

class DisplayTask : private juce::Timer
{
public:
    /** From higher rates (with oversampling) the module only sends every second sample, or fewer. */
    explicit DisplayTask (double maximumSampleRate) : maximumRate (maximumSampleRate) {}
    ~DisplayTask() override { stopTimer(); }

    void prepare (double sampleRate, int samplesPerBlock, int /*numChannels*/)
    {
        stopTimer();
        stride = juce::jmax (1, (int) std::ceil (sampleRate / maximumRate - 0.001));
        const auto rate = sampleRate / stride;

        waitMilliseconds = -1;
        prepareTask (rate, samplesPerBlock, requestedSize, waitMilliseconds);
        if (waitMilliseconds < 0)
            waitMilliseconds = (int) (1000.0 * 2.0 * juce::jmax (requestedSize, samplesPerBlock) / rate);

        ring.assign ((size_t) juce::nextPowerOfTwo (2 * juce::jmax (requestedSize, samplesPerBlock)), 0.0f);
        numWritten = numSent = 0;
        phase = 0;
        latestData.setSize (1, requestedSize);
        if (shouldBeRunning)
            startTimer (juce::jmax (1, waitMilliseconds));
    }

    void reset()
    {
        std::fill (ring.begin(), ring.end(), 0.0f);
        resetTask();
    }

    /** Audio thread */
    void pushSamples (int /*channel*/, const float* samples, int numSamples) noexcept
    {
        if (ring.empty())
            return;

        auto position = numWritten.load (std::memory_order_relaxed);
        for (; phase < numSamples; phase += stride)
            ring[position++ & (ring.size() - 1)] = samples[phase];
        phase -= numSamples;
        numWritten.store (position, std::memory_order_release);
    }

    void setShouldBeRunning (bool shouldRun)
    {
        shouldBeRunning = shouldRun;
        if (! shouldRun)
            stopTimer();
        else if (! ring.empty() && ! isTimerRunning())
            startTimer (juce::jmax (1, waitMilliseconds));
    }

    void write (juce::OutputStream& out)
    {
        const auto end = numWritten.load (std::memory_order_acquire);
        const auto count = juce::jmin (end - numSent, (uint32_t) requestedSize);
        out.writeInt ((int) count);
        for (auto i = end - count; i != end; ++i)
            out.writeFloat (ring[i & (ring.size() - 1)]);
        numSent = end;
    }

    void read (juce::InputStream& in)
    {
        if (ring.empty())
            return;

        auto position = numWritten.load();
        for (auto count = in.readInt(); count > 0 && ! in.isExhausted(); --count)
            ring[position++ & (ring.size() - 1)] = in.readFloat();
        numWritten = position;
    }

protected:
    virtual void prepareTask (double sampleRate, int samplesPerBlock, int& requestedBlockSize, int& waitMs) = 0;
    virtual void resetTask() {}
    virtual void runTask (const juce::AudioBuffer<float>& data) = 0;

private:
    void timerCallback() override
    {
        auto position = numWritten.load() - (uint32_t) requestedSize;
        for (int i = 0; i < requestedSize; ++i)
            latestData.setSample (0, i, ring[position++ & (ring.size() - 1)]);
        runTask (latestData);
    }

    const double maximumRate;
    std::vector<float> ring; // its size is a power of two
    std::atomic<uint32_t> numWritten { 0 };
    uint32_t numSent = 0;
    int stride = 1, phase = 0, requestedSize = 0, waitMilliseconds = 0;
    bool shouldBeRunning = false;
    juce::AudioBuffer<float> latestData;
};
