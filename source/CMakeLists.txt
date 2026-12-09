set(BaseTargetName Dexed)

set(DEXED_JUCE_FORMATS Standalone)

if(NOT DEXED_SKIP_VST3)
  list(APPEND DEXED_JUCE_FORMATS VST3)
endif()

if (APPLE)
  list(APPEND DEXED_JUCE_FORMATS AU)
endif()

message(STATUS "Building Dexed in formats: ${DEXED_JUCE_FORMATS}")

juce_add_plugin("${BaseTargetName}"
        VERSION "${PROJECT_VERSION}"
        ICON_BIG "../assets/ui/dexedIcon.png"
        ICON_SMALL "../assets/ui/dexedIcon.png"
        COMPANY_NAME "Digital Suburban"
        IS_SYNTH TRUE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        PLUGIN_MANUFACTURER_CODE DGSB
        PLUGIN_CODE Dexd
        FORMATS ${DEXED_JUCE_FORMATS}
        PRODUCT_NAME "Dexed"
        DESCRIPTION "Dexed FM Synth"
        BUNDLE_ID "com.digitalsuburban.Dexed"
        COPY_PLUGIN_AFTER_BUILD TRUE
)

clap_juce_extensions_plugin(TARGET ${BaseTargetName}
        CLAP_ID "com.digital-suburban.dexed"
        CLAP_FEATURES instrument FM DX7)

juce_generate_juce_header(${PROJECT_NAME})

include_directories(../libs/MTS-ESP/Client .)

target_sources(${BaseTargetName} PRIVATE
	msfa/dx7note.cc
	msfa/env.cc
	msfa/exp2.cc
	msfa/fm_core.cc
	msfa/fm_op_kernel.cc
	msfa/freqlut.cc
	msfa/lfo.cc
	msfa/pitchenv.cc
	msfa/sin.cc
	msfa/tuning.cc
	msfa/porta.cpp

	PluginProcessor.cpp

	PluginData.cpp
	PluginFx.cpp
	Tuning.cpp

	core/Cartridge.cpp
	core/Program.cpp

    engine/EngineMkI.cpp
	engine/EngineOpl.cpp

    ui/PluginEditor.cpp
		ui/window/CartManager.cpp
	ui/DXLookNFeel.cpp
    ui/GlobalEditor.cpp
	ui/OperatorEditor.cpp
		ui/window/ParamDialog.cpp
		ui/window/TuningShow.cpp
	ui/component/AlgoDisplay.cpp
	ui/component/DXComponents.cpp
	ui/component/EnvDisplay.cpp
	ui/component/ProgramListBox.cpp
	ui/component/VUMeter.cpp

	midi/SysexComm.cpp
	midi/PluginMidi.cpp

	parameter/DexedApvts.cpp
	parameter/ParametersMapper.cpp
	parameter/State.cpp
    parameter/Preference.cpp

        debugger/ValueTreeDebugger.cpp
        debugger/MemoryLogger.h

    # until MTS-ESP has is own cmake project
    ../libs/MTS-ESP/Client/libMTSClient.cpp
)

if(DEXED_NO_ALSA)
    set(DEXED_ALSA FALSE)
    message(STATUS "Building Dexed without ALSA support")
else()
    set(DEXED_ALSA TRUE)
endif()

find_package(Jack QUIET)

target_compile_definitions(${BaseTargetName} PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_JACK=$<IF:$<BOOL:${Jack_FOUND}>,1,0>
    JUCE_ALSA=$<IF:$<BOOL:${DEXED_ALSA}>,1,0>
    JUCE_MODAL_LOOPS_PERMITTED=0 # needed for FileBrowser in CartManager
    JUCE_REPORT_APP_USAGE=0
    # JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1     # REVERT BACK SINCE THERE IS AN ISSUE WITH JUCE 7.0.0
)

# Optional FxmeNet support (https://github.com/odoare/FxmeNet), see doc/FxmeNet.md.
# Off by default: a normal build is unchanged and downloads nothing more.
option(DEXED_FXMENET "Make Dexed FxmeNet-aware (VST3 format, see doc/FxmeNet.md)" OFF)

if(DEXED_FXMENET)
    if(CMAKE_VERSION VERSION_LESS 3.18)
        message(FATAL_ERROR "DEXED_FXMENET needs CMake 3.18 or later")
    endif()
    if(DEXED_SKIP_VST3)
        message(WARNING "DEXED_FXMENET without the VST3 format: FxmeNet only hosts VST3 plugins")
    endif()

    # Only headers of FxmeTools are used (its FxmeNet bridge and the JUCE-free
    # classes it builds on): the sources are populated and nothing of it is built.
    # To use a checkout of your own: -DFETCHCONTENT_SOURCE_DIR_FXMETOOLS=/path/to/FxmeTools
    include(FetchContent)
    FetchContent_Declare(FxmeTools
        GIT_REPOSITORY https://github.com/odoare/FxmeTools
        GIT_TAG a7926eb8fb83708cd97ffe474621c286a24713ac
        GIT_SUBMODULES ""
        SOURCE_SUBDIR fxme-populate-only)
    FetchContent_MakeAvailable(FxmeTools)
    message(STATUS "Building Dexed with FxmeNet support (FxmeTools in ${fxmetools_SOURCE_DIR})")

    target_sources(${BaseTargetName} PRIVATE fxmenet/DexedFxmeNet.cpp)
    target_include_directories(${BaseTargetName} PRIVATE
        ${fxmetools_SOURCE_DIR}          # <FxmeTools/net/NetBridge.h>
        ${fxmetools_SOURCE_DIR}/core)    # <FxmeTools/net/TelemetryRegistry.h> and the like
    target_compile_definitions(${BaseTargetName} PUBLIC DEXED_FXMENET=1)
endif()

target_link_libraries(${BaseTargetName} 
PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_plugin_client
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    surgesynthteam_tuningui
    tuning-library
    DexedResources
PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
)
