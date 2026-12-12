#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>

namespace Ui
{
    inline const juce::Colour bg        { 0xff111317 };
    inline const juce::Colour panelComb { 0xff1a1d23 };
    inline const juce::Colour panelLfo  { 0xff211b17 };
    inline const juce::Colour teal      { 0xff3fd0c9 };
    inline const juce::Colour orange    { 0xffff8c42 };
    inline const juce::Colour text      { 0xffe6e9ef };
    inline const juce::Colour dim       { 0xff8a909c };
    inline const juce::Colour neon      { 0xff39ff7a };      // verde fluorescente: estados activos
    inline const juce::Colour offGrey   { 0xff5a6070 };

    inline juce::Font font (float size, int style = juce::Font::plain)
    {
        return juce::Font (juce::FontOptions (size, style));
    }

    enum class Icon { Pencil, Reset, Save, Load, Undo, Redo, Magnet, GridHLines, GridVLines, TriDown, TriUp, Swap, Light, Minus, Plus };

    // Todos los pictogramas son vectoriales propios (los emojis no se renderizan de forma confiable en JUCE)
    void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> bounds, juce::Colour col);
}

class CombLookAndFeel : public juce::LookAndFeel_V4
{
public:
    CombLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
};

// Knob: SHIFT = modo ultrapreciso; Snap to Zero sensible a la velocidad (solo bipolares);
// clic derecho = menu nativo del host; Alt+clic = vuelve a heredar (override del BAR SEQUENCER).
// Propiedades opcionales (se leen al dibujar): "bipolar", "modPos" (0..1, marcador de modulacion), "overridden".
class FineSlider : public juce::Slider
{
public:
    const float* fineScale = nullptr;
    bool snapToCenter = false;
    std::function<void (const juce::MouseEvent&)> onContextClick;
    std::function<void()> onAltClick;

    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    float zoneForSpeed (float pixelsPerSecond) const;
    double dragProportion = 0.0;
    juce::Point<float> lastPos;
    juce::Time lastTime;
    float speedEma = 0.f, lastZone = 0.f;
    bool ignoreGesture = false;
};

class StatusLed : public juce::Component
{
public:
    void setState (int s) { if (s != state || s == 1) { state = s; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    int state = 0;      // 0 apagado, 1 rojo parpadeante, 2 gris, 3 verde, 4 rojo encendido, 5 rojo tenue (simulacion MIDI)
};

class TipBubble : public juce::Component
{
public:
    TipBubble() { setInterceptsMouseClicks (false, false); setSize (130, 24); }
    void setText (const juce::String& t) { if (t != text) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;
private:
    juce::String text;
};

// Boton con pictograma (sin etiquetas de texto). Si 'glowOn', al estar activo muestra un resplandor.
class IconButton : public juce::Button
{
public:
    IconButton (Ui::Icon i, juce::Colour activeCol = Ui::orange, bool glowWhenOn = false)
        : juce::Button ({}), icon (i), active (activeCol), glow (glowWhenOn) {}
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;
private:
    Ui::Icon icon;
    juce::Colour active;
    bool glow;
};

// Barra de zoom/desplazamiento (estilo scrollbar con extremos): arrastrar un extremo = zoom,
// arrastrar el centro = desplazar. SHIFT = ajuste fino. Doble clic = zoom completo. Rueda = zoom.
class RangeBar : public juce::Component
{
public:
    explicit RangeBar (bool vertical) : isVertical (vertical) {}
    std::function<void (float lo, float hi)> onChange;
    void setRange (float lo, float hi);                 // sin callback
    float getLo() const { return lo; }
    float getHi() const { return hi; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    float posOf (const juce::MouseEvent& e) const;     // 0..1 a lo largo de la barra (vertical: 0 abajo, 1 arriba)
    void apply (float l, float h);
    bool isVertical;
    float lo = 0.f, hi = 1.f;
    int mode = 0;                                       // 1 extremo bajo, 2 extremo alto, 3 mover
    float startPos = 0.f, startLo = 0.f, startHi = 1.f;
    static constexpr float minSpan = 0.02f;             // hasta 50x de zoom
};

// Icono de grilla + [v] valor [^] (1..32). El valor se ajusta tambien con clic derecho mantenido y arrastre vertical.
class StepperControl : public juce::Component
{
public:
    StepperControl (Ui::Icon gridIcon, int initial);
    std::function<void (int)> onChange;
    int getValue() const { return value; }
    void setValue (int v, bool notify);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
private:
    juce::Rectangle<int> downArea() const, upArea() const, numArea() const;
    Ui::Icon icon;
    int value, dragStartValue = 1;
    bool rightDragging = false;
};

// Barra de rango con dos flechas (minimo y maximo), valor de referencia en 'centre'.
class RouteBar : public juce::Component
{
public:
    float lo = 0.f, hi = 100.f, centre = 50.f, step = 1.f;
    std::function<juce::String (float)> labelFn;
    std::function<void (float mn, float mx)> onChange;       // durante el arrastre
    std::function<void()> onGestureStart, onGestureEnd;

    void setValues (float mn, float mx) { vMin = mn; vMax = mx; repaint(); }
    void setEnabledLook (bool e) { enabledLook = e; repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    float xOf (float v) const;
    float vOf (float x) const;
    float vMin = 0.f, vMax = 100.f;
    int dragging = 0;                                         // 1 = minimo, 2 = maximo
    bool enabledLook = true;
};
