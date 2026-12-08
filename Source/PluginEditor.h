#pragma once
#include "PluginProcessor.h"
#include "LfoEditor.h"
#include <functional>

class CombLookAndFeel : public juce::LookAndFeel_V4
{
public:
    CombLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider&) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
};

// Knob con: modo ultrapreciso (SHIFT), Snap to Zero sensible a la velocidad del mouse
// (solo knobs bipolares) y clic derecho que delega en el menu nativo del host.
class FineSlider : public juce::Slider
{
public:
    const float* fineScale = nullptr;                               // velocidad con SHIFT respecto a la normal
    bool snapToCenter = false;                                      // knob bipolar con punto central 0
    std::function<void (const juce::MouseEvent&)> onContextClick;   // menu de automatizacion del DAW

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    float zoneForSpeed (float pixelsPerSecond) const;

    double dragProportion = 0.0;
    juce::Point<float> lastPos;
    juce::Time lastTime;
    float speedEma = 0.f;      // velocidad del mouse (px/s), suavizada
    float lastZone = 0.f;      // zona de captura vigente en el ultimo movimiento (fraccion del recorrido)
    bool ignoreGesture = false;
};

// LED de estado: apagado / rojo parpadeante / gris / verde
class StatusLed : public juce::Component
{
public:
    void setState (int s) { if (s != state || s == 1) { state = s; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    int state = 0;
};

// Burbuja de valor: aparece centrada debajo del knob
class TipBubble : public juce::Component
{
public:
    TipBubble() { setInterceptsMouseClicks (false, false); setSize (130, 24); }
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    juce::String text;
};

class CombEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit CombEditor (CombProcessor&);
    ~CombEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    using SliderAtt = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAtt = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAtt  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    struct Knob
    {
        FineSlider slider;
        juce::Label label;
        std::unique_ptr<SliderAtt> att;
        std::function<juce::String()> tip;
        int signSize = 0;       // > 0: dibuja los simbolos - y + arriba del knob (knob bipolar)
    };

    void setupKnob (Knob& k, const juce::String& paramId, const juce::String& text,
                    juce::Colour accent, int signSize = 0);
    void setupToggle (juce::ToggleButton& b, std::unique_ptr<ButtonAtt>& att,
                      const juce::String& paramId, juce::Colour accent);
    void drawSigns (juce::Graphics& g, const Knob& k, juce::Colour accent) const;
    void showHostMenu (const juce::String& paramId, const juce::MouseEvent& e);
    void timerCallback() override;

    CombProcessor& proc;
    LfoEditor lfoEditor;
    CombLookAndFeel laf;

    float fineScale = 0.25f;     // SHIFT: 25% de la velocidad normal

    Knob noteK, feedbackK, fineK, glideK;                    // COMB
    Knob rateK, depthK, stereoK, cyclesK;                    // LFO
    Knob mNoteK, mFbK, mFineK;                               // LFO ROUTING (cantidad por destino)
    std::array<Knob*, 11> knobs { &noteK, &feedbackK, &fineK, &glideK, &rateK, &depthK, &stereoK, &cyclesK,
                                  &mNoteK, &mFbK, &mFineK };

    juce::ToggleButton midiBtn { "MIDI TRACK" }, glideSyncBtn { "SYNC" };
    juce::ToggleButton syncBtn { "SYNC" }, retrigBtn { "RETRIG" }, gateBtn { "GATE" };
    juce::ToggleButton semiBtn { "SEMITONES" }, hzBtn { "HZ" };
    juce::ToggleButton modNoteBtn { "NOTE" }, modFbBtn { "FEEDBACK" }, modFineBtn { "FINE" };
    juce::ComboBox shapeBox;
    StatusLed retrigLed, gateLed;
    TipBubble tip;

    std::unique_ptr<ButtonAtt> midiAtt, glideSyncAtt, syncAtt, retrigAtt, gateAtt, modNoteAtt, modFbAtt, modFineAtt;
    std::unique_ptr<ComboAtt> shapeAtt;
    std::unique_ptr<juce::ParameterAttachment> unitAtt;

    juce::Rectangle<int> combPanel, lfoPanel, routePanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombEditor)
};
