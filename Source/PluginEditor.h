#pragma once
#include "PluginProcessor.h"
#include "Widgets.h"
#include "LfoEditor.h"
#include <array>
#include <memory>
#include <string>

class CombEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CombEditor (CombProcessor&);
    ~CombEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Kn
    {
        FineSlider s;
        juce::Label lab;
        int slot = -1;              // >= 0: parametro secuenciable del LFO de la pestana
        juce::String pid;           // id del parametro del host (parametros globales)
    };
    struct Tg
    {
        juce::ToggleButton b;
        int slot = -1;                                              // >= 0: secuenciable
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> att;   // o global
    };

    void timerCallback() override;
    void initKnob (Kn&, const juce::String& text, juce::Colour accent, bool bipolar, bool snap);
    void bindSeq (Kn&, int slot);
    void initToggle (Tg&, const juce::String& text, juce::Colour accent, int slot);
    void placeKnob (Kn&, int x, int y, int size);
    void refresh();
    void updateTabs();
    void setChoice (const char* id, int idx);
    juce::String paramIdOf (const Kn&) const;
    void showHostMenu (const juce::String& id, const juce::MouseEvent& e);
    juce::String tipText (const Kn&) const;
    bool seqSync() const;
    void applyAndRefresh() { proc.applySeqChange(); refresh(); }

    CombLookAndFeel laf;
    CombProcessor& proc;
    float fineScale = 0.25f;        // SHIFT = 25% de la velocidad normal
    int tab = 0;                    // pestana LFO activa: 0 MASTER, 1 NOTE, 2 FEEDBACK, 3 FINE
    int lastIorIdx = -1;
    CombProcessor::BarClip clip;

    Kn noteK, fbK, fineK, glideK, rateK, depthK, phaseK, stereoK;
    std::array<Kn*, 8> tipKnobs { &noteK, &fbK, &fineK, &glideK, &rateK, &depthK, &phaseK, &stereoK };
    Tg glideSyncT, midiT, ledSimT, syncT, retrigT, gateT, iorT;
    std::array<Tg, 3> modOnT;
    juce::TextButton fbNegBtn, fbPosBtn;
    juce::TextButton tabBtn[4];
    juce::ComboBox shapeBox, nlimBox, mirrorBox, iorModelBox, iorLookBox;
    juce::Label iorExplain, barLabel;
    juce::ToggleButton twoFourBtn, followBtn;
    juce::TextButton prevBtn, nextBtn, plusBtn, copyBtn, pasteBtn;
    juce::TextButton cellBtn[4];
    RouteBar route[3];
    StatusLed midiLed, retrigLed, gateLed;
    TipBubble tip;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> noteAtt, fbAtt, fineAtt, glideAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> iorModelAtt, iorLookAtt;
    LfoEditor lfoEditor;
    juce::Rectangle<int> combR, lfoR, seqR, iorR, routeR;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombEditor)
};
