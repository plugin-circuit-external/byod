#pragma once

#include "DryWetProcessor.h"

namespace GlobalParamTags
{
const String monoModeTag = "mono_mode";
const String inGainTag = "in_gain";
const String outGainTag = "out_gain";
const String dryWetTag = "dry_wet";
} // namespace GlobalParamTags

class ChainIOProcessor
{
public:
    explicit ChainIOProcessor (AudioProcessorValueTreeState& vts, std::function<void (int)>&& latencyChangedCallback);

    static void createParameters (Parameters& params);
    void prepare (double sampleRate, int samplesPerBlock);
    void reset() noexcept;

    int getOversamplingFactor() const;
    dsp::AudioBlock<float> processAudioInput (const AudioBuffer<float>& buffer, bool& sampleRateChanged);
    void processAudioOutput (const AudioBuffer<float>& processedBuffer, AudioBuffer<float>& outputBuffer);

    auto& getOversampling() { return oversampling; }

#if JUCE_WASM
    /** True if the oversampling parameters have changed since the last call of updateOversampling() or prepare() */
    bool needsOversamplingUpdate() const noexcept { return osParams[0]->load() != osValues[0] || osParams[1]->load() != osValues[1]; }

    /** Main thread, while no audio is processed */
    void updateOversampling();
#endif

private:
    bool processChannelInputs (const AudioBuffer<float>& buffer);
    void processChannelOutputs (AudioBuffer<float>& buffer, int numChannelsProcessed) const;

    const std::function<void (int)> latencyChangedCallbackFunc;

    chowdsp::VariableOversampling<float> oversampling;

#if JUCE_WASM
    std::atomic<float>* osParams[2] {};
    std::atomic<float> osValues[2] {};
#endif

    std::atomic<float>* monoModeParam = nullptr;
    AudioBuffer<float> ioBuffer;
    dsp::AudioBlock<float> processBlock;

    chowdsp::FloatParameter* inGainParam = nullptr;
    chowdsp::FloatParameter* outGainParam = nullptr;
    dsp::Gain<float> inGain, outGain;

    chowdsp::FloatParameter* dryWetParam = nullptr;
    DryWetProcessor dryWetMixer;

    bool isPrepared = false;

    chowdsp::DeferredAction mainThreadAction { 256 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChainIOProcessor)
};
