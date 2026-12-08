#pragma once
#include "PluginProcessor.h"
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

// Knob con modo ultrapreciso (SHIFT) y clic derecho que delega en el menu del host
class FineSlider : public juce::Slider
{
public:
    const float* fineScale = nullptr;                              // 0.05 .. 1.0 (1.0 = velocidad normal)
    std::function<void (const juce::MouseEvent&)> onContextClick;  // menu de automatizacion del DAW

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

private:
    double dragProportion = 0.0;
    juce::Point<float> lastPos;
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

// Burbuja de valor que sigue al cursor
class TipBubble : public juce::Component
{
public:
    TipBubble() { setInterceptsMouseClicks (false, false); setSize (120, 24); }
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    juce::String text;
};

// Engranaje (boton con estado: abierto / cerrado)
class GearButton : public juce::Button
{
public:
    GearButton() : juce::Button ("settings") { setClickingTogglesState (true); }
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
};

// Panel de configuracion avanzada
class AdvancedPanel : public juce::Component
{
public:
    AdvancedPanel (juce::AudioProcessorValueTreeState& apvts, float initialFinePercent,
                   std::function<void (float)> onFinePercentChanged);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void updateQualityInfo();

    juce::Slider sensSlider, qualitySlider;
    juce::Label sensLabel, qualityLabel, infoLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> qualityAtt;
    std::function<void (float)> onFine;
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
    };

    void setupKnob (Knob& k, const juce::String& paramId, const juce::String& text,
                    juce::Colour accent, bool bipolar = false);
    void setupToggle (juce::ToggleButton& b, std::unique_ptr<ButtonAtt>& att,
                      const juce::String& paramId, juce::Colour accent);
    void showHostMenu (const juce::String& paramId, const juce::MouseEvent& e);
    void timerCallback() override;

    CombProcessor& proc;
    CombLookAndFeel laf;

    float fineScale = 0.25f;     // sensibilidad de SHIFT respecto a la normal (solo interfaz, se guarda en el estado)

    Knob noteK, fineK, glideK, feedbackK, mixK;      // seccion COMB
    Knob rateK, depthK, stereoK;                      // seccion LFO
    std::array<Knob*, 8> knobs { &noteK, &fineK, &glideK, &feedbackK, &mixK, &rateK, &depthK, &stereoK };

    juce::ToggleButton midiBtn { "MIDI TRACK" };
    juce::ToggleButton syncBtn { "SYNC" };
    juce::ToggleButton retrigBtn { "RETRIG" };
    juce::ToggleButton gateBtn { "GATE" };
    juce::ComboBox shapeBox;
    StatusLed retrigLed, gateLed;
    TipBubble tip;
    GearButton gearBtn;
    std::unique_ptr<AdvancedPanel> advanced;

    std::unique_ptr<ButtonAtt> midiAtt, syncAtt, retrigAtt, gateAtt;
    std::unique_ptr<ComboAtt> shapeAtt;

    juce::Rectangle<int> combPanel, lfoPanel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CombEditor)
};
