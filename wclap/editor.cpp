/*
    BYOD's editor as ui.wasm.

    The original editor runs on the original's processor, which never processes audio here. The kit's bridge carries the
    parameters and states. The rest is the glue in this file, see sync.h: the board above all, the shown preset, the user's
    files, the window, and what the module measures.

    The exports at the end are called from webclap-ui.js.
*/

#include <emscripten.h>

#include <wclap_juce/editor.h>
#include <wclap_juce/editor_bridge.h>

#include "WebFonts.h"
#include "sync.h"

EM_JS (void, wclap_js_send, (const void* data, int size), {
    const host = Module["webclapHost"];
    if (host && host.send)
        host.send (HEAPU8.slice (data, data + size));
});

namespace
{
using namespace byod_sync;

void sendToHost (const void* data, size_t size) { wclap_js_send (data, (int) size); }

/** What a board frame tells about a processor. */
struct KnownProcessor
{
    uint32_t uid, revision;
    juce::Point<float> position;
    std::vector<float> quantities; // of the netlist
    std::vector<float> values;     // of the parameters, if the host has none for them

    bool operator== (const KnownProcessor& other) const { return uid == other.uid && hasSameState (other) && position == other.position && values == other.values; }
    bool hasSameState (const KnownProcessor& other) const { return revision == other.revision && quantities == other.quantities; }
};

struct Board
{
    std::vector<KnownProcessor> processors;
    std::vector<Connection> connections;

    bool operator== (const Board&) const = default;
};

struct App final
{
    explicit App (double ratio) : pixelRatio (ratio) {}

    void start()
    {
        processor = std::make_unique<BYOD>();
        processor->prepareToPlay (48000.0, 512);
        files.setShipped(); // the settings as they are before the user's come

        bridge = std::make_unique<juce::webclap::ProcessorBridge> (*processor, sendToHost);
        bridge->onPluginFrame = [this] (auto type, const auto* payload, auto size) { receiveFrame (type, payload, size); };
        bridge->onRemoteState = [this] { needsRequest = needsRequest || ! isInReply; };
        bridge->sendStateChange = [] { return true; }; // everything has a frame of its own
        bridge->sendHello();
    }

    int frame (double timeMs)
    {
        now = timeMs;
        if (startTime < 0)
            startTime = timeMs;

        // Without an answer from the module after a second, it shows the defaults
        if (editor == nullptr && ((isKnown && filesReceived) || timeMs - startTime > 1000.0))
            createEditor();

        const auto changed = juce::webclap::tick (timeMs);

        if (editor != nullptr)
            followSize();
        if (isKnown || filesReceived)
            files.sendChanges ([this] (const auto& f) { bridge->sendPluginFrame (kFile, f.data(), f.size()); }, 4 << 20);

        if (std::exchange (needsRequest, false))
            request (false);
        if (isKnown)
            sendBoard(); // before the parameters: they may belong to new processors
        bridge->flush();
        if (isKnown)
        {
            sendPreset();
            sendUi();
        }

        if (timeMs - lastPoll >= 100.0)
        {
            lastPoll = timeMs;
            bridge->sendPluginFrame (kPoll, nullptr, 0);
        }

        // The answer to a request was lost with the plugin's restart, or there is no module
        if (! isKnown && serial != 0 && timeMs - requestTime > 1000.0)
            request (true);

        return changed ? (int) juce::webclap::getDirtyRects().size() : 0;
    }

    /** From the host. Processors, and with them what a menu belongs to, may be gone afterwards. */
    void receive (const void* data, size_t size)
    {
        const auto type = size > 0 ? *static_cast<const juce::uint8*> (data) : juce::uint8 {};

        if (type == juce::webclap::protocol::state)
        {
            juce::PopupMenu::dismissAllActiveMenus();
            isKnown = false;
        }

        // A value for a processor that this board no longer has at this place
        if (type == juce::webclap::protocol::param && ! remapped.empty())
        {
            Reader r (data, size);
            r.get<uint32_t>(); // the frame's type and flags
            if (remapped.count (r.get<uint32_t>()) != 0)
                return;
        }

        bridge->receive (data, size);
    }

    std::unique_ptr<BYOD> processor;
    std::unique_ptr<juce::webclap::ProcessorBridge> bridge;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
    double pixelRatio;

private:
    ProcessorChain& getChain() { return processor->getProcChain(); }
    PresetManager& getPresets() { return static_cast<PresetManager&> (processor->getPresetManager()); }

    //==============================================================================
    void createEditor()
    {
        editor.reset (processor->createEditorIfNeeded());
        editor->setTopLeftPosition (0, 0);
        lastWidth = editor->getWidth();
        lastHeight = editor->getHeight();
        juce::webclap::setDesktop (lastWidth, lastHeight, pixelRatio);

        editor->addToDesktop (0);
        editor->setVisible (true);
        bridge->sendResize (lastWidth, lastHeight);
        knownUi = getUi (*processor); // what the editor writes there when it opens is no edit
    }

    void followSize()
    {
        const auto width = editor->getWidth(), height = editor->getHeight();
        if (width == lastWidth && height == lastHeight)
            return;

        lastWidth = width;
        lastHeight = height;
        bridge->sendResize (width, height);
    }

    void sendUi()
    {
        const auto ui = getUi (*processor);
        if (editor == nullptr || (ui.width == knownUi.width && ui.height == knownUi.height && ui.zoom == knownUi.zoom))
            return;

        knownUi = ui;
        bridge->sendPluginFrame (kUi, &ui, sizeof (ui));
    }

    //==============================================================================
    void request (bool withState)
    {
        isKnown = false;
        requestTime = now;
        const Request r { ++serial, withState ? 1u : 0u };
        bridge->sendPluginFrame (kRequest, &r, sizeof (r));
    }

    Board getBoard()
    {
        Board board;
        for (auto* proc : getAllProcessors (getChain()))
        {
            KnownProcessor known { getUid (getChain(), proc), proc->revision, proc->getRelativePosition(), {}, {} };
            if (auto* quantities = proc->getNetlistCircuitQuantities())
                for (const auto& quantity : *quantities)
                    known.quantities.push_back (quantity.value);
            if (known.uid < inputUid && ! mapping.empty() && proc->getForwardingParameterSlotIndex() < 0 && processor->getParamForwarder().getForwardingOffset (*proc) < 0)
                for (const auto* parameter : proc->getParameters())
                    known.values.push_back (parameter->getValue());
            board.processors.push_back (std::move (known));
        }
        board.connections = getConnections (getChain());
        return board;
    }

    /** New processors get a uid, and so do those that have changed their place: the module can only add at the end. */
    void giveUids()
    {
        auto last = -1;
        auto isNew = false;
        for (auto* proc : getChain().getProcessors())
        {
            const auto found = std::find_if (sent.processors.begin(), sent.processors.end(), [proc] (const auto& known) { return known.uid == proc->uid; });
            const auto place = found != sent.processors.end() ? (int) (found - sent.processors.begin()) : -1;
            lastUid = juce::jmax (lastUid, proc->uid);
            if (proc->uid == 0 || (place >= 0 && (isNew || place < last)))
                proc->uid = ++lastUid;
            else if (place >= 0)
            {
                last = place;
                continue;
            }
            isNew = true;
        }
    }

    /** What the host's parameters belong to */
    std::vector<const void*> getMapping()
    {
        std::vector<const void*> result;
        for (const auto* parameter : processor->getParamForwarder().getForwardedParameters())
            result.push_back (parameter->getParam());
        return result;
    }

    void sendBoard()
    {
        giveUids();
        auto board = getBoard();
        if (board == sent)
            return;

        juce::XmlElement xml ("board");
        xml.setAttribute ("serial", juce::String (++serial));
        xml.setAttribute ("epoch", juce::String (epoch));
        StateManager::setCurrentPluginVersionInXML (&xml);

        for (const auto& known : board.processors)
        {
            auto* proc = findProcessor (getChain(), known.uid);
            auto* element = xml.createNewChildElement ("proc");
            element->setAttribute ("uid", juce::String (known.uid));
            element->setAttribute ("x", (double) known.position.x);
            element->setAttribute ("y", (double) known.position.y);

            const auto before = std::find_if (sent.processors.begin(), sent.processors.end(), [&] (const auto& other) { return other.uid == known.uid; });
            if (before == sent.processors.end() || ! before->hasSameState (known))
            {
                element->setAttribute ("name", proc->getName());
                element->createNewChildElement ("state")->addChildElement (proc->toXML().release());
                proc->saveHiddenState (*element->createNewChildElement ("hidden"));
            }

            if (! known.values.empty())
            {
                juce::StringArray values;
                for (const auto value : known.values)
                    values.add (juce::String (value));
                element->setAttribute ("values", values.joinIntoString (" "));
            }
        }

        juce::StringArray connections;
        for (const auto& c : board.connections)
            for (const auto& number : { juce::String (c.start), juce::String (c.startPort), juce::String (c.end), juce::String (c.endPort) })
                connections.add (number);
        xml.setAttribute ("connections", connections.joinIntoString (" "));

        const auto text = toText (xml);
        bridge->sendPluginFrame (kBoard, text.toRawUTF8(), text.getNumBytesAsUTF8());
        sent = std::move (board);

        const auto newMapping = getMapping();
        const auto& parameters = processor->getParamForwarder().getForwardedParameters();
        for (size_t i = 0; i < newMapping.size(); ++i)
            if (newMapping[i] != mapping[i])
                remapped.insert (juce::webclap::clapIdFor (*parameters[i]));
        mapping = newMapping;
    }

    /** After the parameters, which mark the preset as changed in the module. They may get there later, so it goes out again. */
    void sendPreset()
    {
        const auto& manager = getPresets();
        const auto* preset = manager.getCurrentPreset();
        const std::pair<const void*, bool> shown { preset, manager.getIsDirty() };
        const auto isNew = std::exchange (knownPreset, shown) != shown;
        if (isNew)
            presetRepeatTime = manager.getIsDirty() ? 0.0 : now + 300.0;
        else if (presetRepeatTime == 0.0 || now < presetRepeatTime)
            return;
        else
            presetRepeatTime = 0.0;

        if (const auto xml = manager.saveXmlState())
        {
            const auto text = toText (*xml);
            bridge->sendPluginFrame (kPreset, text.toRawUTF8(), text.getNumBytesAsUTF8());
        }
    }

    //==============================================================================
    void receiveFrame (juce::uint8 type, const juce::uint8* payload, size_t size)
    {
        Reader r (payload, size);

        if (type == kFile)
        {
            receiveFile (files, payload, size);
        }
        else if (type == kFiles)
        {
            filesReceived = true;
            getPresets().loadUserPresetsFromFolder (getPresets().getUserPresetPath());
            rememberPreset();
        }
        else if (type == kReply)
        {
            if (const auto reply = r.get<Reply>(); r.ok && reply.serial == serial) // else a newer one will come
                receiveReply (reply, r);
        }
        else if (type == kDisplay)
        {
            receiveDisplay (r);
        }
    }

    void receiveReply (const Reply& reply, Reader& r)
    {
        epoch = reply.epoch;
        remapped.clear();

        if (reply.numProcessors > 100000 || ! r.has ((size_t) reply.numProcessors * sizeof (Entry)))
            return;
        std::vector<Entry> entries (reply.numProcessors);
        for (auto& entry : entries)
            entry = r.get<Entry>();
        if (! r.has ((size_t) reply.hiddenSize + reply.stateSize))
            return;
        const auto hidden = juce::parseXML (juce::String::fromUTF8 (reinterpret_cast<const char*> (r.p), (int) reply.hiddenSize));
        r.p += reply.hiddenSize;

        if (reply.stateSize > 0) // the module couldn't do what the board asked for
        {
            const juce::ScopedValueSetter<bool> scope (isInReply, true);
            juce::webclap::protocol::Writer w (juce::webclap::protocol::state);
            w.put (r.p, reply.stateSize);
            receive (w.bytes.data(), w.bytes.size());
        }

        auto& procs = getChain().getProcessors();
        const auto isSame = procs.size() == (int) entries.size()
                            && std::equal (entries.begin(), entries.end(), procs.begin(), [] (const auto& entry, const auto* proc) { return entry.nameHash == proc->getName().hashCode(); });

        if (! isSame)
        {
            if (! isKnown || reply.stateSize > 0) // the user has edited the board before its uids came
                request (true);
            return; // else the user has edited it since: the next board is on its way
        }

        std::vector<ParamForwardManager::Offset> offsets;
        for (int i = 0; i < procs.size(); ++i)
        {
            const auto& entry = entries[(size_t) i];
            if (isKnown && procs[i]->uid != entry.uid)
                return;
            procs[i]->uid = entry.uid;
            offsets.push_back ({ procs[i], entry.offset, entry.slotIndex });
        }
        processor->getParamForwarder().setForwardingOffsets (offsets);
        mapping = getMapping();

        if (! isKnown)
        {
            if (hidden != nullptr)
                for (int i = 0; i < procs.size(); ++i)
                    if (const auto* element = hidden->getChildElement (i))
                        procs[i]->loadHiddenState (*element);

            sent = getBoard();
            rememberPreset();
            knownUi = getUi (*processor);
            isKnown = true;
        }
    }

    void rememberPreset()
    {
        knownPreset = { getPresets().getCurrentPreset(), getPresets().getIsDirty() };
        presetRepeatTime = 0.0;
    }

    void receiveDisplay (Reader& r)
    {
        const auto display = r.get<Display>();
        if (! r.ok)
            return;

        if (display.sampleRate > 0.0 && display.blockSize > 0
            && std::exchange (format, { display.sampleRate, display.blockSize, display.osFactor }) != std::tuple { display.sampleRate, display.blockSize, display.osFactor })
            processor->prepareToPlay (display.sampleRate, display.blockSize);

        const auto milliseconds = 1000.0 * processor->getBlockSize() / processor->getSampleRate();
        processor->getLoadMeasurer().registerRenderTime (display.load * milliseconds, processor->getBlockSize());

        while (r.has (2 * sizeof (uint32_t)))
        {
            const auto uid = r.get<uint32_t>(), size = r.get<uint32_t>();
            if (! r.has (size))
                return;

            juce::MemoryInputStream in (r.p, size, false);
            r.p += size;
            auto* proc = isKnown ? findProcessor (getChain(), uid) : nullptr;
            if (proc == nullptr)
                continue;

            for (int i = 0; i < proc->getNumInputs(); ++i)
                proc->setInputLevelDB (i, in.readFloat());
            proc->readDisplay (in);
        }
    }

    //==============================================================================
    Board sent;                       // what the module has, or will have when it has read what was sent
    std::vector<const void*> mapping; // likewise
    std::set<uint32_t> remapped;      // parameters that a board the module hasn't answered gives to other processors
    bool isKnown = false;             // both sides have the same uids
    bool needsRequest = true, isInReply = false, filesReceived = false;
    uint32_t serial = 0, epoch = 0, lastUid = 0;

    std::pair<const void*, bool> knownPreset {};
    double presetRepeatTime = 0.0;
    Ui knownUi {};
    std::tuple<double, int, int> format {};
    wclap_juce::FileSync files { getUserFolder() };

    int lastWidth = 0, lastHeight = 0;
    double now = 0.0, startTime = -1.0, lastPoll = 0.0, requestTime = 0.0;
};

std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInitialiser;
App* app = nullptr;
} // namespace

extern "C"
{
    EMSCRIPTEN_KEEPALIVE void wclap_ui_set_screen (int width, int height)
    {
        juce::webclap::setScreenSize (width, height);
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_init (double pixelRatio)
    {
        if (app != nullptr)
            return 1;

        juce::webclap::registerFont (WebFonts::DejaVuSans_ttf, (size_t) WebFonts::DejaVuSans_ttfSize, true);
        juce::webclap::registerFont (WebFonts::DejaVuSansBold_ttf, (size_t) WebFonts::DejaVuSansBold_ttfSize);
        juce::webclap::setDesktop (16, 16, pixelRatio);

        juceInitialiser = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
        app = new App (pixelRatio);
        app->start();
        return 1;
    }

    /** Returns the number of dirty rectangles to copy to the canvas. */
    EMSCRIPTEN_KEEPALIVE int wclap_ui_frame (double timeMs) { return app != nullptr ? app->frame (timeMs) : 0; }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_set_desktop (int width, int height, double pixelRatio)
    {
        if (app != nullptr)
            app->pixelRatio = pixelRatio;

        juce::webclap::setDesktop (width, height, pixelRatio);
    }

    EMSCRIPTEN_KEEPALIVE const uint8_t* wclap_ui_framebuffer() { return juce::webclap::getFramebuffer(); }
    EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_width() { return juce::webclap::getFramebufferWidth(); }
    EMSCRIPTEN_KEEPALIVE int wclap_ui_framebuffer_height() { return juce::webclap::getFramebufferHeight(); }

    /** x, y, width, height per rectangle, physical pixels. */
    EMSCRIPTEN_KEEPALIVE const int* wclap_ui_dirty_rects()
    {
        return reinterpret_cast<const int*> (juce::webclap::getDirtyRects().data());
    }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_mouse (int type, float x, float y, int buttons, int modifiers)
    {
        juce::webclap::mouse ((juce::webclap::MouseEventType) type, x, y, buttons, modifiers);
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_wheel (float x, float y, float deltaX, float deltaY, int isSmooth, int modifiers)
    {
        return juce::webclap::wheel (x, y, deltaX, deltaY, isSmooth != 0, modifiers) ? 1 : 0;
    }

    EMSCRIPTEN_KEEPALIVE int wclap_ui_key (int isDown, int keyCode, int textCharacter, int modifiers)
    {
        return juce::webclap::key (isDown != 0, keyCode, (juce::juce_wchar) textCharacter, modifiers) ? 1 : 0;
    }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_focus (int hasFocus) { juce::webclap::focus (hasFocus != 0); }

    EMSCRIPTEN_KEEPALIVE void wclap_ui_clipboard (const char* utf8)
    {
        juce::webclap::setClipboardText (juce::String::fromUTF8 (utf8));
    }

    /** A protocol frame from the DSP side (relayed by the host). */
    EMSCRIPTEN_KEEPALIVE void wclap_ui_receive (const uint8_t* data, int size)
    {
        if (app != nullptr)
            app->receive (data, (size_t) size);
    }

   #if BYOD_TEST
    /** The state of this half, to compare it with the module's. */
    EMSCRIPTEN_KEEPALIVE const char* wclap_ui_state()
    {
        static std::string text;
        juce::MemoryBlock state;
        app->processor->getStateInformation (state);
        text = juce::AudioProcessor::getXmlFromBinary (state.getData(), (int) state.getSize())->toString().toStdString();
        return text.c_str();
    }
   #endif

    /** Parameter list as JSON, for test hosts that have no DSP module to ask. Not part of the protocol. */
    EMSCRIPTEN_KEEPALIVE const char* wclap_ui_describe()
    {
        static std::string json;

        if (app == nullptr)
            return "[]";

        juce::Array<juce::var> list;

        for (auto* parameter : app->processor->getParameters())
        {
            auto* object = new juce::DynamicObject();
            object->setProperty ("id", (juce::int64) juce::webclap::ProcessorBridge::clapIdFor (*parameter));
            object->setProperty ("name", parameter->getName (64));
            object->setProperty ("value", parameter->getValue());
            object->setProperty ("text", parameter->getCurrentValueAsText());
            list.add (juce::var (object));
        }

        json = juce::JSON::toString (juce::var (list), true).toStdString();
        return json.c_str();
    }

    /** Display text for a normalised value, for the same test hosts. */
    EMSCRIPTEN_KEEPALIVE const char* wclap_ui_value_text (uint32_t clapId, double value)
    {
        static std::string text;

        if (app == nullptr)
            return "";

        if (auto* parameter = app->bridge->findParameter (clapId))
            text = parameter->getText ((float) value, 32).toStdString();
        else
            text.clear();

        return text.c_str();
    }
}
