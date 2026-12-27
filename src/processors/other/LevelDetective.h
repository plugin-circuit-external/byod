#pragma once

#include "../BaseProcessor.h"

class LevelDetective : public BaseProcessor
{
public:
    explicit LevelDetective (UndoManager* um);

    ProcessorType getProcessorType() const override { return Other; }
    static ParamLayout createParameterLayout();

    bool getCustomComponents (OwnedArray<Component>& customComps, chowdsp::HostContextProvider&) override;

    void prepare (double sampleRate, int samplesPerBlock) override;
    void processAudio (AudioBuffer<float>& buffer) override;
    void processAudioBypassed (AudioBuffer<float>& buffer) override;

#if BYOD_PAGE
    void prepareDisplay (double sampleRate, int samplesPerBlock) override;
#endif
#if JUCE_WASM
    void writeDisplay (OutputStream& out) override;
    void readDisplay (InputStream& in) override;
#endif

private:
    enum InputPort
    {
        AudioInput
    };

    enum OutputPort
    {
        LevelOutput
    };

    chowdsp::FloatParameter* attackMsParam = nullptr;
    chowdsp::FloatParameter* releaseMsParam = nullptr;

    AudioBuffer<float> levelOutBuffer;
    chowdsp::LevelDetector<float> level;
    chowdsp::compressor::LevelDetectorVisualizer levelVisualizer;

#if JUCE_WASM
    /** The audio thread writes what a block shows, the page repeats it. */
    struct ShownBlock
    {
        int numSamples;
        juce::Range<float> audio, level;
    };
    void addShownBlock (const float* audio, const float* levels, int numSamples) noexcept;
    std::array<ShownBlock, 4096> shownBlocks {};
    std::atomic<uint32_t> numShownBlocks { 0 };
    uint32_t numSentBlocks = 0;
#endif

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LevelDetective)
};
