# BYOD as a WCLAP, see circuit-forge/cmake/circuit-forge.cmake for the two configurations.
cmake_minimum_required(VERSION 3.25)
project(byod-wclap VERSION 1.3.0 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="BYOD" JucePlugin_Desc="BYOD" JucePlugin_Manufacturer="chowdsp"
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=0 JucePlugin_IsMidiEffect=0 JucePlugin_EditorRequiresKeyboardFocus=0)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(MODULES_DIR "${ROOT}/modules")
set(SRC "${ROOT}/src")
set(CHOWDSP "${MODULES_DIR}/chowdsp_utils/modules")
set(BUNDLE "${CMAKE_BINARY_DIR}/byod.wclap")

# xsimd 9 has no WebAssembly, but SSE. Emscripten has these intrinsics on WebAssembly's 128 bit, as plain headers that
# wasi-sdk's clang takes as well. SSE4.1 is what the original is built for on Intel Macs.
set(SSE "${CIRCUIT_FORGE_ROOT}/.toolchains/emsdk-7.0.0/upstream/emscripten/system/include/compat")
foreach(header xmmintrin emmintrin pmmintrin tmmintrin smmintrin)
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/sse/${header}.h" CONTENT "#include \"${SSE}/${header}.h\"\n")
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/sse/mmintrin.h" CONTENT "#include \"${SSE}/xmmintrin.h\"\n") # MMX: Eigen asks for it, uses SSE

# A few lines of chowdsp_utils don't compile with JUCE 8 or for the web. They are changed in copies of these modules.
# copied(<module> <file>...): all files but the ones named, which patched(<module> <file> <old> <new>...) writes.
set(PATCHED "${CMAKE_BINARY_DIR}/patched")
function(copied module)
    cmake_path(GET module FILENAME name)
    file(GLOB_RECURSE files RELATIVE "${CHOWDSP}/${module}" "${CHOWDSP}/${module}/*")
    list(REMOVE_ITEM files ${ARGN})
    foreach(file ${files})
        configure_file("${CHOWDSP}/${module}/${file}" "${PATCHED}/${name}/${file}" COPYONLY)
    endforeach()
endfunction()
function(patched module file)
    cmake_path(GET module FILENAME name)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CHOWDSP}/${module}/${file}")
    file(READ "${CHOWDSP}/${module}/${file}" text)
    math(EXPR last "${ARGC} - 1")
    foreach(i RANGE 2 ${last} 2)
        math(EXPR j "${i} + 1")
        string(FIND "${text}" "${ARGV${i}}" position)
        if(position EQUAL -1)
            message(FATAL_ERROR "${file} has no \"${ARGV${i}}\"")
        endif()
        string(REPLACE "${ARGV${i}}" "${ARGV${j}}" text "${text}")
    endforeach()
    set(before)
    if(EXISTS "${PATCHED}/${name}/${file}")
        file(READ "${PATCHED}/${name}/${file}" before)
    endif()
    if(NOT "${before}" STREQUAL "${text}")
        file(WRITE "${PATCHED}/${name}/${file}" "${text}")
    endif()
endfunction()

copied(common/chowdsp_core DataStructures/chowdsp_GraphicsHelpers.h DataStructures/chowdsp_AtomicHelpers.h)
copied(dsp/chowdsp_filters LowerOrderFilters/chowdsp_IIRFilter.h)
patched(dsp/chowdsp_filters LowerOrderFilters/chowdsp_IIRFilter.h # a restart must not leave the old sound, or a NaN, in the filters
    "z.resize (numChannels);" "z.resize (numChannels);\n        reset();")
set(WDF ../../chowdsp_wdf/include/chowdsp_wdf) # the same for the circuits: their last waves are part of what they remember
copied(${WDF} wdft/wdft_base.h wdft/wdft_adaptors.h wdft/wdft_one_ports.h wdft/wdft_sources.h rtype/rtype_adaptor.h rtype/root_rtype_adaptor.h)
patched(${WDF} wdft/wdft_one_ports.h
    "            z = (T) 0.0;\n        }" "            z = (T) 0.0;\n            wdf.a = (T) 0;\n            wdf.b = (T) 0;\n        }")
patched(${WDF} wdft/wdft_sources.h "            v_1 = (T) 0;" "            v_0 = (T) 0;\n            v_1 = (T) 0;")
patched(${WDF} wdft/wdft_base.h "    /** Helper struct for common" "    /** Clears the waves of a port and of all that is connected to it */
    template <typename Port>
    void clearWaves (Port& port)
    {
        port.wdf.a = {}, port.wdf.b = {};
        if constexpr (requires { port.bDiff = {}; })
            port.bDiff = {};
        if constexpr (requires { port.port1.wdf, port.port2.wdf; })
            clearWaves (port.port1), clearWaves (port.port2);
    }

    /** Helper struct for common")
patched(${WDF} wdft/wdft_adaptors.h "private:\n        T port1Reflect = (T) 1.0;\n        T bDiff" "T port1Reflect = (T) 1.0;\n        T bDiff")
foreach(file rtype/rtype_adaptor.h rtype/root_rtype_adaptor.h)
    patched(${WDF} ${file} "        /** Use this function to set the scattering" "        /** Clears all waves */
        void reset()
        {
            b_vec.clear();
            a_vec.clear();
            rtype_detail::forEachInTuple ([] (auto& port, size_t) { clearWaves (port); }, downPorts);
        }

        /** Use this function to set the scattering")
endforeach()
copied(gui/chowdsp_gui InfoUtils/chowdsp_SystemInfo.h PluginComponents/chowdsp_InfoComp.cpp PluginComponents/chowdsp_TitleComp.cpp
    PluginComponents/chowdsp_TooltipComp.cpp Presets/chowdsp_PresetsComp.cpp)
patched(common/chowdsp_core DataStructures/chowdsp_GraphicsHelpers.h "+= r.h;" "+= r.height;" "-= r.h;" "-= r.height;" "+= r.w;" "+= r.width;"
    "-= r.w;" "-= r.width;")
# Reading the numbers of a version is from an answer on Stack Overflow in the original: shim/version_number.h does it here
copied(plugin/chowdsp_version chowdsp_version.h Version/chowdsp_Version.h Version/chowdsp_VersionDetail.h)
patched(plugin/chowdsp_version chowdsp_version.h "Version/chowdsp_VersionDetail.h" "version_number.h")
patched(plugin/chowdsp_version Version/chowdsp_Version.h "version_detail::stoi" "version_detail::firstNumberIn")
# So are two functions for atomic booleans. Nothing uses them: they aren't in the copy
set(ATOMICS DataStructures/chowdsp_AtomicHelpers.h)
file(READ "${CHOWDSP}/common/chowdsp_core/${ATOMICS}" text)
string(FIND "${text}" "\n    /**\n     * Implementation of std::fetch_or" begin)
string(FIND "${text}" "} // namespace AtomicHelpers" end)
math(EXPR length "${end} - ${begin}")
string(SUBSTRING "${text}" ${begin} ${length} booleans)
patched(common/chowdsp_core ${ATOMICS} "${booleans}" "")
set(WIDTH "juce::GlyphArrangement::getStringWidthInt")
patched(gui/chowdsp_gui InfoUtils/chowdsp_SystemInfo.h "#if JUCE_WINDOWS" "#if JUCE_WASM\n        return \"Web\";\n#elif JUCE_WINDOWS" "N/A" "WASM")
patched(gui/chowdsp_gui PluginComponents/chowdsp_InfoComp.cpp
    "g.getCurrentFont().getStringWidthFloat (totalStr)" "juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), totalStr)"
    "font.getStringWidth (text)" "${WIDTH} (font, text)")
patched(gui/chowdsp_gui PluginComponents/chowdsp_TitleComp.cpp "curFont.getStringWidth (text)" "${WIDTH} (curFont, text)")
patched(gui/chowdsp_gui PluginComponents/chowdsp_TooltipComp.cpp
    "font.getStringWidth (whitespace)" "${WIDTH} (font, whitespace)" "font.getStringWidth (name + \": \")" "${WIDTH} (font, name + \": \")")
patched(gui/chowdsp_gui Presets/chowdsp_PresetsComp.cpp # not used: WebPresetsComp.h asks instead
    "NativeMessageBox::showMessageBox (" "NativeMessageBox::showMessageBoxAsync (" "cannot be undone.\")" "cannot be undone.\", nullptr, nullptr)")
copied(plugin/chowdsp_plugin_utils SharedUtils/chowdsp_GlobalPluginSettings.h Files/chowdsp_TweaksFile.h)
patched(plugin/chowdsp_plugin_utils Files/chowdsp_TweaksFile.h "../../../common/" "")
patched(plugin/chowdsp_plugin_utils SharedUtils/chowdsp_GlobalPluginSettings.h # for when the file comes from the other half
    "private:\n    bool loadSettingsFromFile()" "    bool loadSettingsFromFile()" "void writeSettingsToFile() const;" "\nprivate:\n    void writeSettingsToFile() const;")

# The original's lists of files
file(READ "${SRC}/CMakeLists.txt" list)
string(REGEX MATCHALL "(BYOD|gui|state|processors)[A-Za-z0-9_/]*\\.cpp" SOURCES "${list}")
list(REMOVE_DUPLICATES SOURCES)
list(REMOVE_ITEM SOURCES processors/drive/neural_utils/RNNAccelerated.cpp)
list(TRANSFORM SOURCES PREPEND "${SRC}/")
file(READ "${ROOT}/res/CMakeLists.txt" list)
string(REGEX MATCHALL "(ui_assets|guitar_ml_models|amp_irs|lofi_irs)/[A-Za-z0-9_/ -]*\\.[a-z]+" RESOURCES "${list}")
list(TRANSFORM RESOURCES PREPEND "${ROOT}/res/")
file(GLOB MORE CONFIGURE_DEPENDS "${ROOT}/res/presets/*.chowpreset" "${ROOT}/res/schematics/*.svg")
circuit_forge_binary_data(BINARY_DATA BinaryData ${RESOURCES} ${MORE})

set(MODULES common/chowdsp_core dsp/chowdsp_buffers dsp/chowdsp_dsp_data_structures dsp/chowdsp_dsp_utils dsp/chowdsp_filters dsp/chowdsp_math
    gui/chowdsp_gui gui/chowdsp_visualizers plugin/chowdsp_parameters plugin/chowdsp_plugin_utils plugin/chowdsp_presets plugin/chowdsp_version)
list(TRANSFORM MODULES REPLACE "(.+)/(.+)" "${CHOWDSP}/\\1/\\2/\\2.cpp")
list(TRANSFORM MODULES REPLACE ".+/(chowdsp_core|chowdsp_filters|chowdsp_gui|chowdsp_plugin_utils|chowdsp_version)/" "${PATCHED}/\\1/")
set(AVAILABLE core data_structures json listeners reflection serialization units buffers compressor dsp_data_structures dsp_utils eq filters math
    reverb simd sources gui visualizers rhythm fuzzy_search parameters plugin_base plugin_utils presets version)
list(TRANSFORM AVAILABLE REPLACE "(.+)" "JUCE_MODULE_AVAILABLE_chowdsp_\\1=1")

add_library(byod_processor OBJECT ${SOURCES} ${MODULES} ${BINARY_DATA})
target_include_directories(byod_processor PUBLIC "${CMAKE_BINARY_DIR}/sse" "${CMAKE_CURRENT_LIST_DIR}/shim" "${PATCHED}"
    "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated" "${SRC}"
    "${CHOWDSP}/common" "${CHOWDSP}/dsp" "${CHOWDSP}/gui" "${CHOWDSP}/music" "${CHOWDSP}/plugin"
    "${MODULES_DIR}/RTNeural" "${MODULES_DIR}/RTNeural/modules/xsimd/include" "${MODULES_DIR}/chowdsp_wdf/include"
    "${MODULES_DIR}/magic_enum/include" "${MODULES_DIR}/sst-cpputils/include" "${MODULES_DIR}/ea_variant" "${MODULES_DIR}/math_approx/include")
target_compile_definitions(byod_processor PUBLIC ${AVAILABLE} BYOD_BUILD_PRESET_SERVER=0 BYOD_ENABLE_ADD_ON_MODULES=0
    RTNEURAL_USE_XSIMD=1 RTNEURAL_DEFAULT_ALIGNMENT=16 # as the original's target says publicly
    $<IF:$<STREQUAL:${CIRCUIT_FORGE_VARIANT},editor>,BYOD_PAGE,BYOD_HEADLESS>=1
    __SSE__=1 __SSE2__=1 __SSE3__=1 __SSSE3__=1 __SSE4_1__=1)
target_compile_options(byod_processor PRIVATE -w)
target_precompile_headers(byod_processor PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${SRC}/pch.h>")
set_source_files_properties(${MODULES} ${BINARY_DATA} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
target_link_libraries(byod_processor PUBLIC circuit_forge_juce)

# As in the original a library of its own: the neural networks with xsimd
add_library(byod_networks OBJECT "${SRC}/processors/drive/neural_utils/RNNAccelerated.cpp")
target_include_directories(byod_networks PRIVATE "${CMAKE_BINARY_DIR}/sse" "${MODULES_DIR}/RTNeural"
    "${MODULES_DIR}/RTNeural/modules/xsimd/include" "${MODULES_DIR}/math_approx/include")
target_compile_definitions(byod_networks PRIVATE RTNEURAL_USE_XSIMD=1 RTNEURAL_DEFAULT_ALIGNMENT=16 RTNEURAL_NAMESPACE=RTNeural_sse_arm
    __SSE__=1 __SSE2__=1 __SSE3__=1 __SSSE3__=1 __SSE4_1__=1 NDEBUG=1)
target_compile_options(byod_networks PRIVATE ${CIRCUIT_FORGE_COMPILE_OPTIONS} -w)

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    set(FONTS "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf" "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans-Bold.ttf")
    circuit_forge_binary_data(WEB_FONTS WebFonts ${FONTS})
    add_executable(byod_editor editor.cpp ${WEB_FONTS})
    target_compile_options(byod_editor PRIVATE -w)
    target_compile_definitions(byod_editor PRIVATE BYOD_TEST=$<BOOL:$ENV{BYOD_TEST}>)
    target_link_libraries(byod_editor PRIVATE byod_processor byod_networks)
    circuit_forge_editor(byod_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    add_executable(byod_module module.cpp setjmp.c "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    set_source_files_properties(setjmp.c PROPERTIES COMPILE_OPTIONS "-fno-builtin")
    target_link_libraries(byod_module PRIVATE byod_processor byod_networks)
    circuit_forge_module(byod_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET byod_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/LICENSE" "${BUNDLE}/LICENSE" VERBATIM)
endif()
