#pragma once

#include <pch.h>

/**
 * Like chowdsp::ResampledProcess, for one channel. That one let the unprocessed input pass,
 * or cleared the block, whenever the converters were a sample or more short. Here, a small
 * queue bridges that, so the delay is constant.
 */
template <typename ResamplerType>
class RNNResampler
{
public:
    void prepareWithTargetSampleRate (const juce::dsp::ProcessSpec& spec, double targetSampleRate)
    {
        const auto ratio = targetSampleRate / spec.sampleRate;
        toModel.prepare (spec, ratio);
        fromModel.prepare (spec, 1.0 / ratio);

        // the most that the output is ever behind the input
        delay = 0;
        for (int numIn = 1, numOut = 0; numIn <= 8192; ++numIn)
        {
            const float silence = 0.0f;
            numOut += fromModel.process (toModel.process (chowdsp::BufferView<const float> { &silence, 1 })).getNumSamples();
            delay = juce::jmax (delay, numIn - numOut);
        }
        ++delay; // for rounding

        queue.assign ((size_t) delay + 2 * spec.maximumBlockSize + 16, 0.0f);
        reset();
    }

    void reset()
    {
        toModel.reset();
        fromModel.reset();
        std::fill (queue.begin(), queue.end(), 0.0f);
        numQueued = delay;
    }

    chowdsp::BufferView<float> processIn (const chowdsp::BufferView<const float>& block) noexcept { return toModel.process (block); }

    void processOut (const chowdsp::BufferView<const float>& modelBlock, const chowdsp::BufferView<float>& block) noexcept
    {
        const auto converted = fromModel.process (modelBlock);
        const auto numConverted = juce::jmin (converted.getNumSamples(), (int) queue.size() - numQueued);
        juce::FloatVectorOperations::copy (queue.data() + numQueued, converted.getReadPointer (0), numConverted);
        numQueued += numConverted;

        const auto numOut = juce::jmin (block.getNumSamples(), numQueued);
        block.clear();
        juce::FloatVectorOperations::copy (block.getWritePointer (0), queue.data(), numOut);
        numQueued -= numOut;
        std::memmove (queue.data(), queue.data() + numOut, sizeof (float) * (size_t) numQueued);
    }

private:
    chowdsp::ResamplingProcessor<ResamplerType> toModel, fromModel;
    std::vector<float> queue;
    int delay = 1, numQueued = 0;
};
