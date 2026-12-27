#pragma once

#include "../BaseProcessor.h"

#if JUCE_WASM
#include "DisplayTask.h"
#endif

class Oscilloscope : public BaseProcessor
{
public:
    explicit Oscilloscope (UndoManager* um = nullptr);

    ProcessorType getProcessorType() const override { return Utility; }
    static ParamLayout createParameterLayout();

    void inputConnectionChanged (int portIndex, bool wasConnected) override;
    bool getCustomComponents (OwnedArray<Component>& customComps, chowdsp::HostContextProvider&) override;

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;

#if BYOD_PAGE
    void prepareDisplay (double sampleRate, int samplesPerBlock) override { prepare (sampleRate, samplesPerBlock); }
#endif
#if JUCE_WASM
    void writeDisplay (OutputStream& out) override { scopeTask.write (out); }
    void readDisplay (InputStream& in) override { scopeTask.read (in); }
#endif

private:
#if JUCE_WASM
    struct ScopeBackgroundTask : DisplayTask
    {
        ScopeBackgroundTask() : DisplayTask (192000.0) {}
#else
    struct ScopeBackgroundTask : chowdsp::TimeSliceAudioUIBackgroundTask
    {
        ScopeBackgroundTask() : chowdsp::TimeSliceAudioUIBackgroundTask ("Oscilloscope Background Task") {}
#endif

        void prepareTask (double sampleRate, int samplesPerBlock, int& requstedBlockSize, int& waitMs) override;
        void resetTask() override;
        void runTask (const AudioBuffer<float>& data) override;

        juce::Point<float> mapXY (int sampleIndex, float yVal) const;
        void setBounds (juce::Rectangle<int> newBounds);
        Path getScopePath() const noexcept;

    private:
        CriticalSection crit;
        Path scopePath;
        juce::Rectangle<float> bounds {};

        int samplesToDisplay = 0;
        int triggerBuffer = 0;
    } scopeTask;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Oscilloscope)
};
