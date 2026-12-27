#pragma once

#include "processors/chain/ProcessorChain.h"

class ParamForwardManager : public chowdsp::ForwardingParametersManager<ParamForwardManager, 500>,
                            public chowdsp::TrackedByBroadcasters
{
    using SettingID = chowdsp::GlobalPluginSettings::SettingID;

public:
    static constexpr int maxParameterCount = 12;
    static constexpr auto numParamSlots = 40;
    static constexpr std::string_view processorSlotIndexTag = "forwarding_params_slot_index";

    ParamForwardManager (AudioProcessorValueTreeState& vts, ProcessorChain& chain);
    ~ParamForwardManager();

    static juce::ParameterID getForwardingParameterID (int paramNum);

    void processorAdded (BaseProcessor* proc);
    void processorRemoved (const BaseProcessor* proc);

    const RangedAudioParameter* getForwardedParameterFromInternal (const RangedAudioParameter& internalParameter) const;

    void setUsingLegacyMode (bool useLegacy);

#if JUCE_WASM
    struct Offset
    {
        BaseProcessor* proc;
        int offset, slotIndex;
    };

    /** The first parameter of this processor for the host, or -1 */
    int getForwardingOffset (const BaseProcessor& proc) const;

    /** For all processors. After a state in legacy mode, they can't be told from the state. */
    void setForwardingOffsets (const std::vector<Offset>& offsets);
#endif

    static constexpr SettingID refreshParamTreeID = "refresh_param_tree"; // IOS+AUv3 only!

private:
    void deferHostNotificationsGlobalSettingChanged (SettingID settingID);
    int getNextUnusedParamSlot() const;

    ProcessorChain& chain;

    chowdsp::ScopedCallbackList callbacks;

    chowdsp::SharedPluginSettings pluginSettings;
    std::optional<ScopedForceDeferHostNotifications> deferHostNotifs {};

    bool paramSlotUsed[numParamSlots] {};
    bool usingLegacyMode = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ParamForwardManager)
};
