#pragma once
#include "PluginProcessor.h"

// Editor visual de la forma de onda del LFO: puntos de control, curvatura por tramo,
// dibujo a mano alzada, formas tradicionales y biblioteca de formas guardadas.
class LfoEditor : public juce::Component, private juce::Timer
{
public:
    explicit LfoEditor (CombProcessor&);
    ~LfoEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    enum DragMode { dragNone, dragPoint, dragCurve, dragDraw };

    juce::Rectangle<float> canvas() const;
    float xToPx (float x) const;
    float yToPx (float y) const;
    float pxToX (float px) const;
    float pxToY (float py) const;

    int  currentShape() const;
    void switchToCustom();
    void commit();
    int  hitPoint (juce::Point<float> p) const;
    int  hitHandle (juce::Point<float> p) const;
    void beginDraw();
    void drawAt (juce::Point<float> p);

    static juce::File shapesDir();
    void saveShape();
    void writeShapeFile (const juce::String& name);
    void loadShape();

    void timerCallback() override { repaint(); }

    CombProcessor& proc;
    LfoCurve curve;

    juce::ToggleButton drawBtn { "DRAW" }, resetBtn { "RESET" }, saveBtn { "SAVE" }, loadBtn { "LOAD" };

    DragMode dragMode = dragNone;
    int dragIdx = -1;
    float curveStartY = 0.f, curveStartC = 0.f;
    int lastCol = -1;
    float lastColY = 0.f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LfoEditor)
};
