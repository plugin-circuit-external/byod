#pragma once

#include "../BaseProcessor.h"

#if JUCE_WASM
#include "Convolver.h"
#endif

class LofiIrs : public BaseProcessor, private AudioProcessorValueTreeState::Listener
{
public:
    explicit LofiIrs (UndoManager* um = nullptr);
    ~LofiIrs() override;

    ProcessorType getProcessorType() const override { return Tone; }
    static ParamLayout createParameterLayout();

    void parameterChanged (const String& parameterID, float newValue) override;

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;

#if JUCE_WASM
    bool needsMainThread() const noexcept override { return irParamChanged; }
    void updateOnMainThread() override;
#endif

private:
    void loadIR (int irIdx);

    chowdsp::FloatParameter* mixParam = nullptr;
    chowdsp::FloatParameter* gainParam = nullptr;

    using IRType = std::pair<void*, size_t>;
    std::unordered_map<String, IRType> irMap;

#if JUCE_WASM
    Convolver convolution;
    std::atomic_bool irParamChanged { false };
#else
    dsp::Convolution convolution;
#endif
    dsp::Gain<float> gain;

    float makeupGainDB = 0.0f;

    dsp::DryWetMixer<float> dryWetMixer;
    dsp::DryWetMixer<float> dryWetMixerMono;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LofiIrs)
};
