cmake_minimum_required(VERSION 3.22)
project(CombSynced VERSION 0.5.0)

# JUCE lo descarga el workflow de GitHub (o: git clone --depth 1 https://github.com/juce-framework/JUCE.git)
add_subdirectory(JUCE)

juce_add_plugin(CombSynced
    COMPANY_NAME "TuNombre"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE Tnom
    PLUGIN_CODE Cmbs
    FORMATS VST3 Standalone
    PRODUCT_NAME "CombSynced")

target_sources(CombSynced PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/LfoEditor.cpp
    Source/LfoEditor.h
    Source/Widgets.cpp
    Source/Widgets.h
    Source/LfoCurve.h
    Source/SeqModel.h
    Source/Ior.h)

target_compile_definitions(CombSynced PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(CombSynced
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
