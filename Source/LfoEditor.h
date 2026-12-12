#pragma once
#include "PluginProcessor.h"
#include "Widgets.h"
#include <map>

// Editor visual de la forma de onda del LFO (uno por pestana; edita la curva del (compas, LFO) seleccionado).
class LfoEditor : public juce::Component, private juce::Timer
{
public:
    explicit LfoEditor (CombProcessor&);
    ~LfoEditor() override;

    void setTarget (int bar, int lfo);                    // que compas y que LFO se editan
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    enum DragMode { dragNone, dragPoint, dragCurve, dragDraw, dragDelete };
    struct History { std::vector<std::string> states; int pos = -1; };

    // transformaciones (consideran zoom, e inversion visual cuando DEPTH es negativo)
    float xToPx (float x) const;
    float yToPx (float y) const;
    float pxToX (float px) const;
    float pxToY (float py) const;
    float yWindowLo() const;
    float yWindowHi() const;
    bool  isFlipped() const;

    int  currentShape() const;
    void switchToCustom();
    void commit();
    void loadFromModel();
    void applyString (const std::string& s);
    History& hist();
    void pushHistory();
    void undo();
    void redo();
    void updateHistoryButtons();

    int  hitPoint (juce::Point<float> p) const;
    int  hitHandle (juce::Point<float> p) const;
    void beginDraw();
    void drawAt (juce::Point<float> p);
    float snapX (float x) const;
    float snapY (float y) const;
    void deleteAlong (juce::Point<float> a, juce::Point<float> b, float radius);

    void loadUiSettings();
    void saveUiSettings();
    static juce::File shapesDir();
    void saveShape();
    void writeShapeFile (const juce::String& name);
    void loadShape();
    void timerCallback() override;

    CombProcessor& proc;
    int editBar = 0, lfoIdx = 0;
    LfoCurve curve;
    std::string cachedStr;
    std::map<int, History> histories;

    IconButton drawBtn { Ui::Icon::Pencil }, resetBtn { Ui::Icon::Reset }, saveBtn { Ui::Icon::Save }, loadBtn { Ui::Icon::Load };
    IconButton undoBtn { Ui::Icon::Undo }, redoBtn { Ui::Icon::Redo };
    IconButton snapVBtn { Ui::Icon::Magnet, Ui::neon, true }, snapHBtn { Ui::Icon::Magnet, Ui::neon, true };
    StepperControl gridV { Ui::Icon::GridHLines, 1 }, gridH { Ui::Icon::GridVLines, 6 };
    RangeBar zoomX { false }, zoomY { true };
    juce::Rectangle<int> canvasArea, scaleArea;

    DragMode dragMode = dragNone;
    int dragIdx = -1;
    float curveStartY = 0.f, curveStartC = 0.f;
    int lastCol = -1;
    float lastColY = 0.f;
    juce::Point<float> lastDelPos;
    float delTravel = 0.f;
    bool deletedAny = false, changedInDrag = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LfoEditor)
};
