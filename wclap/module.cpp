/*
    BYOD as module.wasm: the original's processor, wrapped by the kit's plugin.cpp. BYOD_HEADLESS leaves out the editor, which
    is ui.wasm (editor.cpp). sync.h lists what the two exchange beside parameters and states.
*/

#include "sync.h"

#include <wclap_juce/plugin.h>

#include <clap/plugin-features.h>

namespace
{
using namespace byod_sync;

/** Runs on the main thread, while the audio thread may be processing. */
struct Page final : wclap_juce::PageExtension
{
    void receive (juce::AudioProcessor& processor, std::uint8_t type, const void* payload, std::size_t size) override
    {
        auto& p = static_cast<BYOD&> (processor);
        Reader r (payload, size);

        if (type == kFile)
        {
            receiveFile (files, payload, size);
        }
        else if (type == kUi)
        {
            if (const auto ui = r.get<Ui>(); r.ok)
            {
                setUi (p, ui);
                pageEditedState = true;
            }
        }
        else if (type == kPreset)
        {
            if (const auto xml = juce::parseXML (readRest (r)))
                static_cast<PresetManager&> (p.getPresetManager()).setCurrentPreset (*xml);
            pageEditedState = true;
        }
        else if (type == kPoll)
        {
            p.getProcChain().updateOnMainThread();
        }
        else if (type == kRequest)
        {
            if (const auto request = r.get<Request>(); r.ok)
                reply (p, request.serial, request.withState != 0);
        }
        else if (type == kBoard)
        {
            const auto xml = juce::parseXML (readRest (r));
            if (xml == nullptr)
                return;

            const auto isCurrent = (uint32_t) xml->getStringAttribute ("epoch").getLargeIntValue() == epoch && numStatesLoaded == p.numStatesLoaded;
            const auto isApplied = isCurrent && apply (p, *xml);
            pageEditedState = pageEditedState || isCurrent;
            reply (p, (uint32_t) xml->getStringAttribute ("serial").getLargeIntValue(), ! isApplied, ! isApplied);
        }
    }

    void opened() override
    {
        files.forget();
        sendsFiles = true;
    }

    void update (juce::AudioProcessor& processor, const Sender& send) override
    {
        auto& p = static_cast<BYOD&> (processor);
        sender = send;

        if (sendsFiles && files.sendChanges ([&] (const auto& frame) { send (kFile, frame.data(), frame.size()); }, 1 << 20))
        {
            sendsFiles = false;
            send (kFiles, nullptr, 0);
        }

        if (std::exchange (needsReply, false))
            reply (p, waitingRequest.serial, waitingRequest.withState != 0);

        sendDisplay (p);
    }

    bool needsMainThread (juce::AudioProcessor& processor) const noexcept override
    {
        return static_cast<BYOD&> (processor).getProcChain().needsMainThread();
    }

    void runMainThread (juce::AudioProcessor& processor) override
    {
        auto& chain = static_cast<BYOD&> (processor).getProcChain();
        if (chain.needsMainThread())
            chain.updateOnMainThread();
    }

private:
    /** False if the board can't be what the editor has now. */
    static bool apply (BYOD& p, const juce::XmlElement& board)
    {
        auto& chain = p.getProcChain();
        auto& procs = chain.getProcessors();
        auto& um = p.getUndoManager();
        const auto version = StateManager::getPluginVersionFromXML (&board);

        std::map<uint32_t, const juce::XmlElement*> wanted;
        for (auto* xml : board.getChildWithTagNameIterator ("proc"))
            wanted[(uint32_t) xml->getStringAttribute ("uid").getLargeIntValue()] = xml;

        for (int i = procs.size(); --i >= 0;)
            if (wanted.count (procs[i]->uid) == 0)
                chain.getActionHelper().removeProcessor (procs[i]);

        const auto setHiddenState = [] (BaseProcessor& proc, const juce::XmlElement& xml) {
            if (const auto* hidden = xml.getChildByName ("hidden"))
                proc.loadHiddenState (*hidden);
        };

        for (auto* xml : board.getChildWithTagNameIterator ("proc"))
        {
            const auto uid = (uint32_t) xml->getStringAttribute ("uid").getLargeIntValue();
            auto* stateParent = xml->getChildByName ("state");
            auto* state = stateParent != nullptr ? stateParent->getFirstChildElement() : nullptr;
            auto* proc = findProcessor (chain, uid);

            if (proc == nullptr)
            {
                auto newProc = chain.getProcStore().createProcByName (xml->getStringAttribute ("name"));
                if (newProc == nullptr || state == nullptr || uid == 0)
                    return false;

                newProc->fromXML (state, version);
                setHiddenState (*newProc, *xml);
                newProc->uid = uid;
                proc = newProc.get();
                um.perform (new AddOrRemoveProcessor (chain, std::move (newProc)));
            }
            else if (state != nullptr)
            {
                proc->loadExtraState (*state);
                setHiddenState (*proc, *xml);
            }

            proc->setRelativePosition ({ (float) xml->getDoubleAttribute ("x"), (float) xml->getDoubleAttribute ("y") });

            if (xml->hasAttribute ("values"))
            {
                auto values = juce::StringArray::fromTokens (xml->getStringAttribute ("values"), " ", {});
                const auto& parameters = proc->getParameters();
                for (int i = 0; i < juce::jmin (values.size(), parameters.size()); ++i)
                    if (const auto value = values[i].getFloatValue(); value >= 0.0f && value <= 1.0f && value != parameters[i]->getValue())
                        parameters[i]->setValueNotifyingHost (value);
            }
        }

        // The same processors in the same order: the connections of a state count them
        auto i = 0;
        for (auto* xml : board.getChildWithTagNameIterator ("proc"))
            if (const auto uid = (uint32_t) xml->getStringAttribute ("uid").getLargeIntValue(); uid < inputUid)
                if (auto* proc = procs[i++]; proc == nullptr || proc->uid != uid)
                    return false;
        if (i != procs.size())
            return false;

        std::vector<Connection> connections;
        const auto numbers = juce::StringArray::fromTokens (board.getStringAttribute ("connections"), " ", {});
        for (int n = 0; n + 3 < numbers.size(); n += 4)
            connections.push_back ({ (uint32_t) numbers[n].getLargeIntValue(), numbers[n + 1].getIntValue(), (uint32_t) numbers[n + 2].getLargeIntValue(), numbers[n + 3].getIntValue() });

        const auto isApplied = connect (chain, um, connections);
        um.clearUndoHistory(); // the editor's is in use
        return isApplied;
    }

    static bool connect (ProcessorChain& chain, juce::UndoManager& um, const std::vector<Connection>& wanted)
    {
        const auto change = [&] (const Connection& c, bool isRemoving) {
            auto* start = findProcessor (chain, c.start);
            auto* end = findProcessor (chain, c.end);
            if (start == nullptr || end == nullptr || start == end || ! juce::isPositiveAndBelow (c.startPort, start->getNumOutputs())
                || ! juce::isPositiveAndBelow (c.endPort, end->getNumInputs()) || end->isInputPortConnected (c.endPort) != isRemoving)
                return false;
            um.perform (new AddOrRemoveConnection (chain, { start, c.startPort, end, c.endPort }, isRemoving));
            return true;
        };
        const auto ofPort = [] (const std::vector<Connection>& all, const Connection& port) {
            std::vector<Connection> result;
            std::copy_if (all.begin(), all.end(), std::back_inserter (result), [&] (const auto& c) { return c.start == port.start && c.startPort == port.startPort; });
            return result;
        };

        for (const auto& c : getConnections (chain))
            if (std::find (wanted.begin(), wanted.end(), c) == wanted.end())
                change (c, true);

        // An output lists its connections in the order they were made. New ones come last: is one wanted before those that are there?
        const auto kept = getConnections (chain);
        for (const auto& c : kept)
        {
            const auto now = ofPort (kept, c), then = ofPort (wanted, c);
            const auto position = std::find (now.begin(), now.end(), c) - now.begin();
            if (! std::equal (now.begin(), now.begin() + position + 1, then.begin(), then.begin() + std::min<std::ptrdiff_t> (position + 1, (std::ptrdiff_t) then.size())))
                change (c, true);
        }

        const auto remaining = getConnections (chain);
        for (const auto& c : wanted)
            if (std::find (remaining.begin(), remaining.end(), c) == remaining.end() && ! change (c, false))
                return false;
        return getConnections (chain).size() == wanted.size();
    }

    //==============================================================================
    void reply (BYOD& p, uint32_t serial, bool withState, bool beginsEpoch = true)
    {
        if (! sender) // it is known from the first update() on
        {
            needsReply = true;
            waitingRequest = { serial, withState };
            return;
        }

        if (beginsEpoch)
            ++epoch;
        numStatesLoaded = p.numStatesLoaded;

        auto& procs = p.getProcChain().getProcessors();
        for (auto* proc : procs)
            lastUid = juce::jmax (lastUid, proc->uid);

        std::vector<Entry> entries;
        juce::XmlElement hidden ("hidden");
        for (auto* proc : procs)
        {
            if (proc->uid == 0)
                proc->uid = ++lastUid;
            entries.push_back ({ proc->uid, p.getParamForwarder().getForwardingOffset (*proc), proc->getForwardingParameterSlotIndex(), proc->getName().hashCode() });
            proc->saveHiddenState (*hidden.createNewChildElement ("proc"));
        }

        const auto hiddenText = toText (hidden).toStdString();
        juce::MemoryBlock state;
        if (withState)
            p.getStateInformation (state);

        juce::MemoryOutputStream out;
        const Reply header { serial, epoch, (uint32_t) entries.size(), (uint32_t) hiddenText.size(), (uint32_t) state.getSize() };
        out.write (&header, sizeof (header));
        out.write (entries.data(), entries.size() * sizeof (Entry));
        out.write (hiddenText.data(), hiddenText.size());
        out.write (state.getData(), state.getSize());
        sender (kReply, out.getData(), out.getDataSize());
    }

    /** For each processor: uid, number of bytes, the inputs' levels and what it shows itself */
    void sendDisplay (BYOD& p)
    {
        auto& chain = p.getProcChain();
        juce::MemoryOutputStream out;
        const Display display { p.getSampleRate(), p.getBlockSize(), chain.getOversampling().hasBeenPrepared() ? chain.getOversampling().getOSFactor() : 1, (float) p.getLoadMeasurer().getLoadAsProportion(), 0 };
        out.write (&display, sizeof (display));

        for (auto* proc : getAllProcessors (chain))
        {
            juce::MemoryOutputStream shown;
            for (int i = 0; i < proc->getNumInputs(); ++i)
                shown.writeFloat (proc->getInputLevelDB (i));
            proc->writeDisplay (shown);

            const uint32_t header[] { getUid (chain, proc), (uint32_t) shown.getDataSize() };
            out.write (header, sizeof (header));
            out.write (shown.getData(), shown.getDataSize());
        }

        sender (kDisplay, out.getData(), out.getDataSize());
    }

    wclap_juce::FileSync files { getUserFolder() };
    Sender sender;
    Request waitingRequest {};
    uint32_t epoch = 1, numStatesLoaded = 0, lastUid = 0;
    bool sendsFiles = false, needsReply = false;
};
} // namespace

std::unique_ptr<wclap_juce::PageExtension> wclap_juce::createPageExtension() { return std::make_unique<Page>(); }

const wclap_juce::PluginInfo& wclap_juce::getPluginInfo()
{
    static const char* const features[] = { CLAP_PLUGIN_FEATURE_AUDIO_EFFECT, CLAP_PLUGIN_FEATURE_DISTORTION, nullptr };

    static const PluginInfo info {
        "org.chowdsp.byod",
        "BYOD",
        "chowdsp",
        "https://github.com/Chowdhury-DSP/BYOD",
        JucePlugin_VersionString,
        "Build your own distortion: a board of guitar effects and circuit models to connect freely",
        features,
        "/ui/index.html",
        1000,
        600
    };

    return info;
}
