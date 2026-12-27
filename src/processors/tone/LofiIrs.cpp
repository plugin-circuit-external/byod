#include "LofiIrs.h"
#include "../ParameterHelpers.h"

namespace LofiIRTags
{
const StringArray irNames {
    "Mini Keys 1",
    "Mini Keys 2",
    "Cassette Speaker",
    "Toy Circuits",
    "Toy Mic",
    "Toy Speaker",
    "Keyboard 1",
    "Keyboard 2",
    "Keyboard 3",
    "Keyboard 4",
};

const String irTag = "ir";
const String mixTag = "mix";
const String gainTag = "gain";
} // namespace LofiIRTags

LofiIrs::LofiIrs (UndoManager* um) : BaseProcessor ("LoFi IRs", createParameterLayout(), um)
#if ! JUCE_WASM
                                     ,
                                     convolution (getSharedConvolutionMessageQueue())
#endif
{
    for (const auto& irName : LofiIRTags::irNames)
    {
        auto binaryName = irName.replaceCharacter (' ', '_') + "_wav";
        int binarySize;
        auto* irData = BinaryData::getNamedResource (binaryName.getCharPointer(), binarySize);

        irMap.insert (std::make_pair (irName, std::make_pair ((void*) irData, (size_t) binarySize)));
    }

    using namespace ParameterHelpers;
    vts.addParameterListener (LofiIRTags::irTag, this);
    loadParameterPointer (mixParam, vts, LofiIRTags::mixTag);
    loadParameterPointer (gainParam, vts, LofiIRTags::gainTag);

    uiOptions.backgroundColour = Colours::darkgrey.brighter (0.15f);
    uiOptions.powerColour = Colours::red.darker (0.1f);
    uiOptions.info.description = "Calculated impulse responses in the character of small speakers, toys and keyboards.";
    uiOptions.info.authors = StringArray { "Jatin Chowdhury" };
}

LofiIrs::~LofiIrs()
{
    vts.removeParameterListener (LofiIRTags::irTag, this);
}

ParamLayout LofiIrs::createParameterLayout()
{
    using namespace ParameterHelpers;
    auto params = createBaseParams();

    params.push_back (std::make_unique<AudioParameterChoice> (LofiIRTags::irTag,
                                                              "IR",
                                                              LofiIRTags::irNames,
                                                              0));

    createGainDBParameter (params, LofiIRTags::gainTag, "Gain", -18.0f, 18.0f, 0.0f);
    createPercentParameter (params, LofiIRTags::mixTag, "Mix", 1.0f);

    return { params.begin(), params.end() };
}

void LofiIrs::parameterChanged (const String& parameterID, float newValue)
{
    if (parameterID != LofiIRTags::irTag)
        return;

#if BYOD_HEADLESS // may be the audio thread
    irParamChanged = true;
#else
    loadIR ((int) newValue);
#endif
}

#if JUCE_WASM
void LofiIrs::updateOnMainThread()
{
    if (irParamChanged.exchange (false))
        loadIR ((int) vts.getRawParameterValue (LofiIRTags::irTag)->load());
}
#endif

void LofiIrs::loadIR (int irIdx)
{
    auto& irData = irMap[LofiIRTags::irNames[irIdx]];
    convolution.loadImpulseResponse (irData.first, irData.second, dsp::Convolution::Stereo::yes, dsp::Convolution::Trim::yes, 0);
}

void LofiIrs::prepare (double sampleRate, int samplesPerBlock)
{
    dsp::ProcessSpec spec { sampleRate, (uint32) samplesPerBlock, 2 };
    convolution.prepare (spec);
    loadIR ((int) vts.getRawParameterValue (LofiIRTags::irTag)->load());

    gain.prepare (spec);
    gain.setRampDurationSeconds (0.01);

    dryWetMixer.prepare (spec);
    dryWetMixerMono.prepare ({ sampleRate, (uint32) samplesPerBlock, 1 });

    makeupGainDB = Decibels::gainToDecibels (std::sqrt (96000.0f / (float) sampleRate));
}

void LofiIrs::processAudio (AudioBuffer<float>& buffer)
{
    const auto numChannels = buffer.getNumChannels();
    auto& dryWet = numChannels == 1 ? dryWetMixerMono : dryWetMixer;

    dsp::AudioBlock<float> block (buffer);
    dsp::ProcessContextReplacing<float> context (block);

    dryWet.setWetMixProportion (mixParam->getCurrentValue());
    gain.setGainDecibels (gainParam->getCurrentValue() + makeupGainDB);

    dryWet.pushDrySamples (block);
    convolution.process (context);
    gain.process (context);
    dryWet.mixWetSamples (block);
}
