#pragma once

#include "../BaseProcessor.h"
#include "../ParameterHelpers.h"
#include "../utility/DCBlocker.h"

class RONN : public BaseProcessor,
             private AudioProcessorValueTreeState::Listener
{
public:
    explicit RONN (UndoManager* um = nullptr);

    ProcessorType getProcessorType() const override { return Drive; }
    static ParamLayout createParameterLayout();
    void parameterChanged (const String& parameterID, float newValue) final;

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;

#if JUCE_WASM
    bool needsMainThread() const noexcept override { return seedChanged; }
    void updateOnMainThread() override;
#endif

private:
    void doPrebuffering();
    void loadSeed (int seedIdx);

    // model loading utils
    SpinLock modelLoadingLock;
    void reloadModel (int randomSeed);

    // input gain
    chowdsp::FloatParameter* inGainDbParam = nullptr;
    dsp::Gain<float> inputGain;
    dsp::Gain<float> outputGain;
    float makeupGain = 1.0f;

    RTNeural::ModelT<float, 1, 1, RTNeural::DenseT<float, 1, 8>, RTNeural::TanhActivationT<float, 8>, RTNeural::Conv1DT<float, 8, 4, 3, 2>, RTNeural::TanhActivationT<float, 4>, RTNeural::GRULayerT<float, 4, 8>, RTNeural::DenseT<float, 8, 1>> neuralNet[2];

    std::atomic_bool needsPrebuffering { false };
#if JUCE_WASM
    std::atomic_bool seedChanged { false };
#endif
    int maxBlockSize = 0;
    AudioBuffer<float> prebuffer;
    DCBlocker dcBlocker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RONN)
};
