#include "LfoEditor.h"

namespace
{
    const juce::Colour kOrange (0xffff8c42);
    const juce::Colour kText   (0xffe6e9ef);
    const juce::Colour kDim    (0xff8a909c);

    juce::Font smallFont (float s, int style = juce::Font::plain)
    {
        return juce::Font (juce::FontOptions (s, style));
    }
}

LfoEditor::LfoEditor (CombProcessor& p) : proc (p)
{
    if (! curve.fromString (proc.getCustomCurveString()))
        curve = LfoCurve();

    auto setupAction = [this] (juce::ToggleButton& b, bool toggles)
    {
        b.setClickingTogglesState (toggles);
        b.setColour (juce::ToggleButton::tickColourId, kOrange);
        addAndMakeVisible (b);
    };
    setupAction (drawBtn, true);
    setupAction (resetBtn, false);
    setupAction (saveBtn, false);
    setupAction (loadBtn, false);

    resetBtn.onClick = [this] { curve = LfoCurve(); switchToCustom(); commit(); };
    saveBtn.onClick  = [this] { saveShape(); };
    loadBtn.onClick  = [this] { loadShape(); };

    startTimerHz (30);
}

LfoEditor::~LfoEditor() { stopTimer(); }

//==============================================================================
juce::Rectangle<float> LfoEditor::canvas() const
{
    return getLocalBounds().toFloat().withTrimmedBottom (34.f).reduced (2.f);
}

float LfoEditor::xToPx (float x) const { auto r = canvas().reduced (10.f, 0.f); return r.getX() + x * r.getWidth(); }
float LfoEditor::yToPx (float y) const { auto r = canvas().reduced (0.f, 12.f); return r.getY() + (1.f - (y + 1.f) * 0.5f) * r.getHeight(); }
float LfoEditor::pxToX (float px) const { auto r = canvas().reduced (10.f, 0.f); return juce::jlimit (0.f, 1.f, (px - r.getX()) / r.getWidth()); }
float LfoEditor::pxToY (float py) const { auto r = canvas().reduced (0.f, 12.f); return juce::jlimit (-1.f, 1.f, 1.f - 2.f * (py - r.getY()) / r.getHeight()); }

int LfoEditor::currentShape() const
{
    return juce::jlimit (0, 5, (int) proc.apvts.getRawParameterValue ("shape")->load());
}

// al tocar una forma tradicional se copia a Custom y pasa a ser editable
void LfoEditor::switchToCustom()
{
    if (auto* prm = proc.apvts.getParameter ("shape"))
    {
        prm->beginChangeGesture();
        prm->setValueNotifyingHost (prm->convertTo0to1 (5.f));
        prm->endChangeGesture();
    }
}

void LfoEditor::commit()
{
    proc.setCustomCurve (curve);
    repaint();
}

int LfoEditor::hitPoint (juce::Point<float> p) const
{
    for (size_t i = 0; i < curve.pts.size(); ++i)
        if (p.getDistanceFrom ({ xToPx (curve.pts[i].x), yToPx (curve.pts[i].y) }) < 8.f)
            return (int) i;
    return -1;
}

int LfoEditor::hitHandle (juce::Point<float> p) const
{
    for (size_t i = 0; i + 1 < curve.pts.size(); ++i)
    {
        const float mx = 0.5f * (curve.pts[i].x + curve.pts[i + 1].x);
        if (p.getDistanceFrom ({ xToPx (mx), yToPx (curve.evaluate (mx)) }) < 7.f)
            return (int) i;
    }
    return -1;
}

void LfoEditor::beginDraw()
{
    curve.resample (65);          // 64 columnas editables a mano alzada
    lastCol = -1;
}

void LfoEditor::drawAt (juce::Point<float> p)
{
    const int col = juce::jlimit (0, 64, juce::roundToInt (pxToX (p.x) * 64.f));
    const float y = pxToY (p.y);

    if (lastCol < 0)
    {
        curve.pts[(size_t) col].y = y;
    }
    else
    {
        const int a = juce::jmin (lastCol, col), b = juce::jmax (lastCol, col);
        for (int c = a; c <= b; ++c)
        {
            const float t = b == a ? 1.f : (float) (c - lastCol) / (float) (col - lastCol);
            curve.pts[(size_t) c].y = lastColY + (y - lastColY) * t;
        }
    }
    lastCol = col;
    lastColY = y;
}

//==============================================================================
void LfoEditor::mouseDown (const juce::MouseEvent& e)
{
    dragMode = dragNone;
    if (! canvas().contains (e.position)) return;

    if (currentShape() != 5)
    {
        curve.setPreset (currentShape());
        switchToCustom();
        commit();
    }

    // clic derecho o Alt: borrar el punto (los extremos no se borran)
    if (e.mods.isPopupMenu() || e.mods.isAltDown())
    {
        const int i = hitPoint (e.position);
        if (i > 0 && i < (int) curve.pts.size() - 1)
        {
            curve.pts.erase (curve.pts.begin() + i);
            commit();
        }
        return;
    }

    if (const int i = hitPoint (e.position); i >= 0)
    {
        dragMode = dragPoint;
        dragIdx = i;
        return;
    }

    if (const int h = hitHandle (e.position); h >= 0)
    {
        dragMode = dragCurve;
        dragIdx = h;
        curveStartY = e.position.y;
        curveStartC = curve.pts[(size_t) h].curve;
        return;
    }

    if (drawBtn.getToggleState())
    {
        dragMode = dragDraw;
        beginDraw();
        drawAt (e.position);
        commit();
        return;
    }

    // clic en vacio: crear punto de control
    const float x = pxToX (e.position.x);
    size_t i = 1;
    while (i < curve.pts.size() - 1 && curve.pts[i].x < x) ++i;
    if (curve.pts[i].x - curve.pts[i - 1].x > 4.f * LfoCurve::minGap && curve.pts.size() < 200)
    {
        const float xc = juce::jlimit (curve.pts[i - 1].x + 2.f * LfoCurve::minGap, curve.pts[i].x - 2.f * LfoCurve::minGap, x);
        dragIdx = curve.insertPoint (xc, pxToY (e.position.y));
        dragMode = dragPoint;
        commit();
    }
}

void LfoEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == dragPoint && dragIdx >= 0 && dragIdx < (int) curve.pts.size())
    {
        auto& pt = curve.pts[(size_t) dragIdx];
        if (dragIdx > 0 && dragIdx < (int) curve.pts.size() - 1)
        {
            const float lo = curve.pts[(size_t) dragIdx - 1].x + LfoCurve::minGap;
            const float hi = curve.pts[(size_t) dragIdx + 1].x - LfoCurve::minGap;
            pt.x = juce::jlimit (lo, hi, pxToX (e.position.x));
        }
        pt.y = pxToY (e.position.y);
        commit();
    }
    else if (dragMode == dragCurve && dragIdx >= 0 && dragIdx + 1 < (int) curve.pts.size())
    {
        auto& a = curve.pts[(size_t) dragIdx];
        const auto& b = curve.pts[(size_t) dragIdx + 1];
        const float sign = b.y > a.y ? -1.f : 1.f;      // arrastrar hacia arriba curva el tramo hacia arriba
        a.curve = juce::jlimit (-1.f, 1.f, curveStartC + sign * (curveStartY - e.position.y) / 80.f);
        commit();
    }
    else if (dragMode == dragDraw)
    {
        drawAt (e.position);
        commit();
    }
}

void LfoEditor::mouseUp (const juce::MouseEvent&)
{
    dragMode = dragNone;
    dragIdx = -1;
    lastCol = -1;
}

//==============================================================================
void LfoEditor::paint (juce::Graphics& g)
{
    auto cv = canvas();
    const int shape = currentShape();
    const bool custom = shape == 5;

    g.setColour (juce::Colour (0xff17130f));
    g.fillRoundedRectangle (cv, 8.f);
    g.setColour (kOrange.withAlpha (0.35f));
    g.drawRoundedRectangle (cv.reduced (0.5f), 8.f, 1.f);

    // grilla
    for (int i = 1; i < 8; ++i)
    {
        const float x = xToPx ((float) i / 8.f);
        g.setColour (juce::Colours::white.withAlpha (i == 4 ? 0.10f : 0.05f));
        g.drawVerticalLine ((int) x, cv.getY() + 4.f, cv.getBottom() - 4.f);
    }
    for (int k = -1; k <= 1; ++k)
    {
        g.setColour (juce::Colours::white.withAlpha (k == 0 ? 0.18f : 0.06f));
        g.drawHorizontalLine ((int) yToPx ((float) k), cv.getX() + 4.f, cv.getRight() - 4.f);
    }

    auto f = [&] (float p) { return custom ? curve.evaluate (p) : LfoCurve::presetValue (shape, p); };

    juce::Path wave, fill;
    for (int i = 0; i <= 256; ++i)
    {
        const float p = (float) i / 256.f;
        const juce::Point<float> pt (xToPx (p), yToPx (f (p)));
        if (i == 0) { wave.startNewSubPath (pt); fill.startNewSubPath (xToPx (0.f), yToPx (0.f)); fill.lineTo (pt); }
        else        { wave.lineTo (pt); fill.lineTo (pt); }
    }
    fill.lineTo (xToPx (1.f), yToPx (0.f));
    fill.closeSubPath();
    g.setColour (kOrange.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (kOrange);
    g.strokePath (wave, juce::PathStrokeType (2.f, juce::PathStrokeType::curved));

    if (custom)
    {
        // manijas de curvatura (rombos) en el medio de cada tramo
        for (size_t i = 0; i + 1 < curve.pts.size(); ++i)
        {
            const float mx = 0.5f * (curve.pts[i].x + curve.pts[i + 1].x);
            const juce::Point<float> c (xToPx (mx), yToPx (curve.evaluate (mx)));
            juce::Path d;
            d.addQuadrilateral (c.x, c.y - 5.f, c.x + 5.f, c.y, c.x, c.y + 5.f, c.x - 5.f, c.y);
            g.setColour (juce::Colour (0xff3a2a1c));
            g.fillPath (d);
            g.setColour (kOrange.withAlpha (0.8f));
            g.strokePath (d, juce::PathStrokeType (1.2f));
        }
        // puntos de control
        for (size_t i = 0; i < curve.pts.size(); ++i)
        {
            const bool endPt = i == 0 || i + 1 == curve.pts.size();
            const juce::Point<float> c (xToPx (curve.pts[i].x), yToPx (curve.pts[i].y));
            g.setColour (endPt ? kText : kOrange.brighter (0.3f));
            g.fillEllipse (c.x - 5.f, c.y - 5.f, 10.f, 10.f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawEllipse (c.x - 5.f, c.y - 5.f, 10.f, 10.f, 1.f);
        }
    }

    // cabezal: donde esta el LFO ahora mismo dentro de su ciclo
    const float ph = proc.lfoUiPhase.load();
    if (ph >= 0.f)
    {
        const float x = xToPx (ph);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.drawVerticalLine ((int) x, cv.getY() + 4.f, cv.getBottom() - 4.f);
        g.setColour (kText);
        g.fillEllipse (x - 4.f, yToPx (f (ph)) - 4.f, 8.f, 8.f);
    }

    static const char* names[] = { "SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE", "CUSTOM" };
    const int cycles = (int) proc.apvts.getRawParameterValue ("cycles")->load();
    g.setColour (kDim);
    g.setFont (smallFont (11.f, juce::Font::bold));
    g.drawText (juce::String (names[shape]) + (cycles > 1 ? "  x" + juce::String (cycles) + " cycles" : ""),
                (int) cv.getX() + 10, (int) cv.getY() + 4, 220, 16, juce::Justification::left);

    // ayuda de la barra inferior
    g.setFont (smallFont (10.5f));
    g.drawText ("click: add point  |  drag: move  |  diamond: curve  |  right-click: delete",
                getLocalBounds().withTrimmedLeft (270).removeFromBottom (30), juce::Justification::centredRight);
}

void LfoEditor::resized()
{
    auto tb = getLocalBounds().removeFromBottom (30);
    drawBtn.setBounds (tb.removeFromLeft (62));   tb.removeFromLeft (6);
    resetBtn.setBounds (tb.removeFromLeft (62));  tb.removeFromLeft (6);
    saveBtn.setBounds (tb.removeFromLeft (62));   tb.removeFromLeft (6);
    loadBtn.setBounds (tb.removeFromLeft (62));
}

//==============================================================================
// Biblioteca de formas: archivos .lfocurve en la carpeta de datos del usuario
juce::File LfoEditor::shapesDir()
{
    auto d = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                 .getChildFile ("CombSynced").getChildFile ("Shapes");
    d.createDirectory();
    return d;
}

void LfoEditor::saveShape()
{
    auto* aw = new juce::AlertWindow ("Save LFO shape", "Name:", juce::MessageBoxIconType::NoIcon);
    aw->addTextEditor ("name", "My Shape");
    aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    juce::Component::SafePointer<LfoEditor> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int result)
    {
        if (result == 1 && safe != nullptr)
            safe->writeShapeFile (aw->getTextEditorContents ("name"));
    }), true);
}

void LfoEditor::writeShapeFile (const juce::String& name)
{
    const auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return;
    shapesDir().getChildFile (clean + ".lfocurve").replaceWithText (curve.toString());
}

void LfoEditor::loadShape()
{
    auto files = shapesDir().findChildFiles (juce::File::findFiles, false, "*.lfocurve");

    juce::PopupMenu m;
    if (files.isEmpty()) m.addItem (1, "(no saved shapes yet)", false);
    for (int i = 0; i < files.size(); ++i)
        m.addItem (i + 1, files[i].getFileNameWithoutExtension());

    juce::Component::SafePointer<LfoEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadBtn), [safe, files] (int id)
    {
        if (safe == nullptr || id <= 0 || id > files.size()) return;
        if (safe->curve.fromString (files[id - 1].loadFileAsString()))
        {
            safe->switchToCustom();
            safe->commit();
        }
    });
}
