// What juce_generate_juce_header writes for BYOD: the modules it links, without the log file's and those of the native CLAP.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <chowdsp_compressor/chowdsp_compressor.h>
#include <chowdsp_dsp_utils/chowdsp_dsp_utils.h>
#include <chowdsp_eq/chowdsp_eq.h>
#include <chowdsp_sources/chowdsp_sources.h>
#include <chowdsp_plugin_base/chowdsp_plugin_base.h>
#include <chowdsp_plugin_utils/chowdsp_plugin_utils.h>
#include <chowdsp_gui/chowdsp_gui.h>
#include <chowdsp_reverb/chowdsp_reverb.h>
#include <chowdsp_rhythm/chowdsp_rhythm.h>
#include <chowdsp_presets/chowdsp_presets.h>
#include <chowdsp_serialization/chowdsp_serialization.h>
#include <chowdsp_units/chowdsp_units.h>
#include <chowdsp_fuzzy_search/chowdsp_fuzzy_search.h>
#include <chowdsp_visualizers/chowdsp_visualizers.h>

#include "BinaryData.h"

using namespace juce;
