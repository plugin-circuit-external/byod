/*
    juce::dsp::Convolution for a module without threads. JUCE's loads an impulse response in a background thread, or in
    prepare(). Here every impulse response gets a Convolution of its own, prepared on the main thread before the audio thread
    sees it. The new one fades in over the last one in 50 ms, as in JUCE. The settings are those that BYOD uses: no latency.
*/

#pragma once

#include <juce_dsp/juce_dsp.h>

class Convolver
{
public:
    Convolver() = default;
    ~Convolver()
    {
        delete current;
        delete previous;
        delete next.load();
        collect();
    }

    /** While no audio is processed. A call of loadImpulseResponse() has to follow. */
    void prepare (const juce::dsp::ProcessSpec& newSpec)
    {
        delete std::exchange (current, nullptr);
        delete std::exchange (previous, nullptr);
        delete next.exchange (nullptr);
        spec = newSpec;
        isPrepared = true;
        fade.reset (spec.sampleRate, 0.05);
        fadeBuffer.setSize ((int) spec.numChannels, (int) spec.maximumBlockSize);
    }

    /** Main thread, also while audio is processed. The arguments are those of juce::dsp::Convolution. */
    template <typename... Args>
    void loadImpulseResponse (Args&&... args)
    {
        if (! isPrepared)
            return;

        auto engine = std::make_unique<Engine>();
        engine->convolution.loadImpulseResponse (std::forward<Args> (args)...);
        engine->convolution.prepare (spec); // loads it now
        delete next.exchange (engine.release());
        collect();
    }

    void process (const juce::dsp::ProcessContextReplacing<float>& context) noexcept
    {
        if (previous == nullptr)
        {
            if (auto* engine = next.exchange (nullptr))
            {
                previous = std::exchange (current, engine);
                fade.setCurrentAndTargetValue (1.0f);
                fade.setTargetValue (0.0f);
            }
        }

        if (current == nullptr)
            return;

        if (previous == nullptr)
        {
            current->convolution.process (context);
            return;
        }

        auto& block = context.getOutputBlock();
        const auto numSamples = block.getNumSamples();
        auto oldBlock = juce::dsp::AudioBlock<float> (fadeBuffer).getSubsetChannelBlock (0, block.getNumChannels()).getSubBlock (0, numSamples);
        oldBlock.copyFrom (block);
        previous->convolution.process (juce::dsp::ProcessContextReplacing<float> (oldBlock));
        current->convolution.process (context);

        for (size_t n = 0; n < numSamples; ++n)
        {
            const auto gain = fade.getNextValue();
            for (size_t ch = 0; ch < block.getNumChannels(); ++ch)
            {
                auto& sample = block.getChannelPointer (ch)[n];
                sample = sample * (1.0f - gain) + oldBlock.getChannelPointer (ch)[n] * gain;
            }
        }

        if (! fade.isSmoothing())
        {
            // for the main thread to delete
            previous->nextRetired = retired.load();
            while (! retired.compare_exchange_weak (previous->nextRetired, previous))
            {
            }
            previous = nullptr;
        }
    }

private:
    struct Engine
    {
        juce::dsp::ConvolutionMessageQueue queue { 8 };
        juce::dsp::Convolution convolution { queue };
        Engine* nextRetired = nullptr;
    };

    void collect()
    {
        for (auto* engine = retired.exchange (nullptr); engine != nullptr;)
            delete std::exchange (engine, engine->nextRetired);
    }

    juce::dsp::ProcessSpec spec {};
    bool isPrepared = false;

    // the audio thread's
    Engine *current = nullptr, *previous = nullptr;
    juce::SmoothedValue<float> fade;
    juce::AudioBuffer<float> fadeBuffer;

    std::atomic<Engine*> next { nullptr }, retired { nullptr };
};
