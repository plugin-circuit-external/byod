/*
    What the editor (ui.wasm) and the engine (module.wasm) exchange beside parameters and states. Both sides hold a BYOD. The
    editor's never plays: it is what the editor edits and shows.

    The board (which processors there are, how they are connected, and what they have beside parameters) is no parameter. After
    an edit the editor sends the board as it is now, and the module changes only what differs: the sound goes on, where loading
    a whole state would silence every processor. Both sides name a processor by the same uid. In the editor's undo history a
    processor that comes back is the same again. The module has no such history, and gets its state with it.

    A state from the host goes to the editor as a state. Then the editor asks for the uids of the processors in it. Boards count
    in epochs: with every state a new one begins, and the module refuses a board of an old one.

        UI -> module:
            board       As XML, see Editor::sendBoard
            request     Asks for a reply, with or without the state
            preset      Which preset is shown, and if it was changed since
            ui          Size of the window and zoom, part of the state
            file        A file of the user, see wclap_juce/file_sync.h. Both ways
            poll        Makes the module's main thread work while the host doesn't process

        module -> UI:
            reply       To a board or a request: epoch, uids, the processors' places in the host's parameters, the state if needed
            display     What the audio thread has measured, 30 times a second
            file
            files       Empty: those were all of them

    Everything here runs on the main thread.
*/

#pragma once

#include "BYOD.h"
#include "processors/chain/ProcessorChainActionHelper.h"
#include "processors/chain/ProcessorChainActions.h"
#include "processors/netlist_helpers/CircuitQuantity.h"
#include "state/ParamForwardManager.h"
#include "state/StateManager.h"
#include "state/presets/PresetManager.h"

#include <wclap_juce/file_sync.h>
#include <wclap_juce/protocol.h>

namespace byod_sync
{
using juce::webclap::protocol::Reader;

enum Frame : uint8_t
{
    kBoard = juce::webclap::protocol::firstPluginType,
    kRequest,
    kPreset,
    kUi,
    kFile,
    kPoll,
    kReply,
    kDisplay,
    kFiles
};

constexpr uint32_t inputUid = 0xfffffffe, outputUid = 0xffffffff;

struct Request
{
    uint32_t serial, withState;
};

struct Ui
{
    int32_t width, height;
    double zoom;
};

/** The frame "reply" begins with this. An Entry for each processor, the hidden states as XML and the state follow. */
struct Reply
{
    uint32_t serial, epoch, numProcessors, hiddenSize, stateSize;
};

struct Entry
{
    uint32_t uid;
    int32_t offset, slotIndex, nameHash;
};

struct Display
{
    double sampleRate;
    int32_t blockSize, osFactor;
    float load;
    uint32_t reserved;
};

//==============================================================================
struct Connection
{
    uint32_t start;
    int startPort;
    uint32_t end;
    int endPort;

    bool operator== (const Connection&) const = default;
};

inline uint32_t getUid (ProcessorChain& chain, const BaseProcessor* proc)
{
    return proc == &chain.getInputProcessor() ? inputUid : proc == &chain.getOutputProcessor() ? outputUid
                                                                                               : proc->uid;
}

inline BaseProcessor* findProcessor (ProcessorChain& chain, uint32_t uid)
{
    if (uid == inputUid)
        return &chain.getInputProcessor();
    if (uid == outputUid)
        return &chain.getOutputProcessor();
    for (auto* proc : chain.getProcessors())
        if (proc->uid == uid)
            return proc;
    return nullptr;
}

/** All of them, the input and the output last, as in the state */
inline std::vector<BaseProcessor*> getAllProcessors (ProcessorChain& chain)
{
    std::vector<BaseProcessor*> all (chain.getProcessors().begin(), chain.getProcessors().end());
    all.push_back (&chain.getInputProcessor());
    all.push_back (&chain.getOutputProcessor());
    return all;
}

inline std::vector<Connection> getConnections (ProcessorChain& chain)
{
    std::vector<Connection> connections;
    for (auto* proc : getAllProcessors (chain))
        for (int port = 0; port < proc->getNumOutputs(); ++port)
            for (int i = 0; i < proc->getNumOutputConnections (port); ++i)
            {
                const auto& info = proc->getOutputConnection (port, i);
                connections.push_back ({ getUid (chain, proc), port, getUid (chain, info.endProc), info.endPort });
            }
    return connections;
}

inline juce::String toText (const juce::XmlElement& xml)
{
    return xml.toString (juce::XmlElement::TextFormat().singleLine().withoutHeader());
}

inline juce::String readRest (Reader& r)
{
    const auto text = juce::String::fromUTF8 (reinterpret_cast<const char*> (r.p), (int) (r.end - r.p));
    r.p = r.end;
    return text;
}

//==============================================================================
inline const juce::Identifier lastSizeTag { "ui_state-last-size" }, widthTag { "ui_state-ui-width" }, heightTag { "ui_state-ui-height" }, zoomTag { "zoom_level" };

/** Part of the state, with the names of the original's */
inline Ui getUi (BYOD& p)
{
    const auto& state = p.getVTS().state;
    const auto size = state.getChildWithName (lastSizeTag);
    return { size.getProperty (widthTag), size.getProperty (heightTag), state.getProperty (zoomTag) };
}

inline void setUi (BYOD& p, const Ui& ui)
{
    auto& state = p.getVTS().state;
    if (ui.width > 0 && ui.height > 0 && ui.width <= 20000 && ui.height <= 20000)
    {
        auto size = state.getOrCreateChildWithName (lastSizeTag, nullptr);
        size.setProperty (widthTag, ui.width, nullptr);
        size.setProperty (heightTag, ui.height, nullptr);
    }
    if (ui.zoom >= 0.1 && ui.zoom <= 10.0)
        state.setProperty (zoomTag, ui.zoom, nullptr);
}

/** The settings and the user's presets */
inline juce::File getUserFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("ChowdhuryDSP/BYOD");
}

/** Returns true if it was the settings, which are in use at once. */
inline bool receiveFile (wclap_juce::FileSync& files, const void* payload, size_t size)
{
    if (files.receive (payload, size) != ".plugin_settings.json")
        return false;
    chowdsp::SharedPluginSettings settings;
    settings->loadSettingsFromFile();
    return true;
}
} // namespace byod_sync
