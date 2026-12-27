#pragma once

#include "../BaseProcessor.h"

#if JUCE_WASM
#include "DisplayTask.h"
#endif

class Tuner : public BaseProcessor
{
public:
    explicit Tuner (UndoManager* um = nullptr);

    ProcessorType getProcessorType() const override { return Utility; }
    static ParamLayout createParameterLayout();

    bool getCustomComponents (OwnedArray<Component>& customComps, chowdsp::HostContextProvider&) override;
    void inputConnectionChanged (int portIndex, bool wasConnected) override;

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;

#if BYOD_PAGE
    void prepareDisplay (double sampleRate, int samplesPerBlock) override { prepare (sampleRate, samplesPerBlock); }
#endif
#if JUCE_WASM
    void writeDisplay (OutputStream& out) override { tunerTask.write (out); }
    void readDisplay (InputStream& in) override { tunerTask.read (in); }
#endif

private:
#if JUCE_WASM
    struct TunerBackgroundTask : DisplayTask
    {
        TunerBackgroundTask() : DisplayTask (96000.0) {}
#else
    struct TunerBackgroundTask : chowdsp::TimeSliceAudioUIBackgroundTask
    {
        TunerBackgroundTask() : chowdsp::TimeSliceAudioUIBackgroundTask ("Tuner Background Task") {}
#endif

        void prepareTask (double sampleRate, int samplesPerBlock, int& requestedBlockSize, int& waitMs) override;
        void resetTask() override;
        void runTask (const AudioBuffer<float>& data) override;

        double getCurrentFreqHz() noexcept;

    private:
        chowdsp::TunerProcessor<float> tuner;
        std::atomic<double> curFreqHz {};

        SmoothedValue<double, ValueSmoothingTypes::Multiplicative> freqValSmoother;

    } tunerTask;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tuner)
};
