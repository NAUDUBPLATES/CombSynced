#include "LfoEditor.h"

using namespace Ui;

LfoEditor::LfoEditor (CombProcessor& p) : proc (p)
{
    auto init = [this] (IconButton& b, bool toggles)
    {
        b.setClickingTogglesState (toggles);
        addAndMakeVisible (b);
    };
    init (drawBtn, true);   init (resetBtn, false); init (saveBtn, false); init (loadBtn, false);
    init (undoBtn, false);  init (redoBtn, false);
    init (snapVBtn, true);  init (snapHBtn, true);
    addAndMakeVisible (gridV);
    addAndMakeVisible (gridH);
    addAndMakeVisible (zoomX);
    addAndMakeVisible (zoomY);

    resetBtn.onClick = [this] { curve = LfoCurve(); switchToCustom(); commit(); pushHistory(); };
    saveBtn.onClick  = [this] { saveShape(); };
    loadBtn.onClick  = [this] { loadShape(); };
    undoBtn.onClick  = [this] { undo(); };
    redoBtn.onClick  = [this] { redo(); };

    gridV.onChange = [this] (int) { saveUiSettings(); repaint(); };
    gridH.onChange = [this] (int) { saveUiSettings(); repaint(); };
    snapVBtn.onClick = [this] { saveUiSettings(); };
    snapHBtn.onClick = [this] { saveUiSettings(); };
    zoomX.onChange = [this] (float, float) { repaint(); };
    zoomY.onChange = [this] (float, float) { repaint(); };

    setTarget (0, 0);
    startTimerHz (30);
}

LfoEditor::~LfoEditor() { stopTimer(); }

//==============================================================================
void LfoEditor::setTarget (int bar, int lfo)
{
    if (bar == editBar && lfo == lfoIdx && ! cachedStr.empty()) { updateHistoryButtons(); return; }
    editBar = bar;
    const bool lfoChanged = lfo != lfoIdx;
    lfoIdx = lfo;
    loadFromModel();
    if (lfoChanged || true) loadUiSettings();
    updateHistoryButtons();
    repaint();
}

void LfoEditor::loadFromModel()
{
    const auto s = proc.seq.getCurve (editBar, lfoIdx);
    cachedStr = s;
    if (s.empty() || ! curve.fromString (juce::String (s))) curve = LfoCurve();
    if (hist().states.empty()) pushHistory();
}

LfoEditor::History& LfoEditor::hist() { return histories[proc.seq.canonical (editBar) * Seq::kLfos + lfoIdx]; }

void LfoEditor::pushHistory()
{
    auto& h = hist();
    const auto s = curve.toString().toStdString();
    if (h.pos >= 0 && h.pos < (int) h.states.size() && h.states[(size_t) h.pos] == s) { updateHistoryButtons(); return; }
    h.states.resize ((size_t) (h.pos + 1));
    h.states.push_back (s);
    if (h.states.size() > 200) h.states.erase (h.states.begin());
    h.pos = (int) h.states.size() - 1;
    updateHistoryButtons();
}

void LfoEditor::applyString (const std::string& s)
{
    curve.fromString (juce::String (s));
    proc.setCurve (editBar, lfoIdx, curve);
    cachedStr = curve.toString().toStdString();
    repaint();
}

void LfoEditor::undo() { auto& h = hist(); if (h.pos > 0) { --h.pos; switchToCustom(); applyString (h.states[(size_t) h.pos]); } updateHistoryButtons(); }
void LfoEditor::redo() { auto& h = hist(); if (h.pos + 1 < (int) h.states.size()) { ++h.pos; switchToCustom(); applyString (h.states[(size_t) h.pos]); } updateHistoryButtons(); }

void LfoEditor::updateHistoryButtons()
{
    auto& h = hist();
    undoBtn.setEnabled (h.pos > 0);
    redoBtn.setEnabled (h.pos + 1 < (int) h.states.size());
    undoBtn.setAlpha (undoBtn.isEnabled() ? 1.f : 0.4f);
    redoBtn.setAlpha (redoBtn.isEnabled() ? 1.f : 0.4f);
}

void LfoEditor::loadUiSettings()
{
    const auto v = proc.apvts.state.getProperty ("lfoui" + juce::String (lfoIdx), "1 6 0 0").toString();
    const auto t = juce::StringArray::fromTokens (v, " ", "");
    gridV.setValue (t.size() > 0 ? t[0].getIntValue() : 1, false);
    gridH.setValue (t.size() > 1 ? t[1].getIntValue() : 6, false);
    snapVBtn.setToggleState (t.size() > 2 && t[2].getIntValue() != 0, juce::dontSendNotification);
    snapHBtn.setToggleState (t.size() > 3 && t[3].getIntValue() != 0, juce::dontSendNotification);
}

void LfoEditor::saveUiSettings()
{
    proc.apvts.state.setProperty ("lfoui" + juce::String (lfoIdx),
                                  juce::String (gridV.getValue()) + " " + juce::String (gridH.getValue()) + " "
                                      + (snapVBtn.getToggleState() ? "1" : "0") + " " + (snapHBtn.getToggleState() ? "1" : "0"), nullptr);
}

int LfoEditor::currentShape() const
{
    return juce::jlimit (0, 5, juce::roundToInt (proc.getLfoValue (editBar, lfoIdx, Seq::sShape)));
}

bool LfoEditor::isFlipped() const { return proc.getLfoValue (editBar, lfoIdx, Seq::sDepth) < 0.f; }

// al tocar una forma tradicional se copia a Custom y pasa a ser editable
void LfoEditor::switchToCustom()
{
    if (currentShape() != 5) proc.setLfoValueGestured (editBar, lfoIdx, Seq::sShape, 5.f);
}

void LfoEditor::commit()
{
    proc.setCurve (editBar, lfoIdx, curve);
    cachedStr = curve.toString().toStdString();
    repaint();
}

void LfoEditor::timerCallback()
{
    if (dragMode == dragNone)
    {
        const auto s = proc.seq.getCurve (editBar, lfoIdx);
        if (s != cachedStr) { loadFromModel(); updateHistoryButtons(); }
    }
    repaint();
}

//==============================================================================
float LfoEditor::yWindowLo() const { return -1.f + 2.f * zoomY.getLo(); }
float LfoEditor::yWindowHi() const { return -1.f + 2.f * zoomY.getHi(); }

float LfoEditor::xToPx (float x) const
{
    const auto r = canvasArea.toFloat();
    return r.getX() + (x - zoomX.getLo()) / (zoomX.getHi() - zoomX.getLo()) * r.getWidth();
}
float LfoEditor::pxToX (float px) const
{
    const auto r = canvasArea.toFloat();
    return zoomX.getLo() + (px - r.getX()) / r.getWidth() * (zoomX.getHi() - zoomX.getLo());
}
float LfoEditor::yToPx (float y) const
{
    const auto r = canvasArea.toFloat();
    const float v = isFlipped() ? -y : y;                      // inversion visual: no toca los datos guardados
    return r.getY() + (yWindowHi() - v) / (yWindowHi() - yWindowLo()) * r.getHeight();
}
float LfoEditor::pxToY (float py) const
{
    const auto r = canvasArea.toFloat();
    const float v = yWindowHi() - (py - r.getY()) / r.getHeight() * (yWindowHi() - yWindowLo());
    return juce::jlimit (-1.f, 1.f, isFlipped() ? -v : v);
}

float LfoEditor::snapX (float x) const
{
    if (! snapHBtn.getToggleState()) return x;
    const float n = (float) gridH.getValue();
    return std::round (x * n) / n;
}
float LfoEditor::snapY (float y) const
{
    if (! snapVBtn.getToggleState()) return y;
    const float n = (float) gridV.getValue();
    return std::round (y * n) / n;
}

int LfoEditor::hitPoint (juce::Point<float> p) const
{
    for (size_t i = 0; i < curve.pts.size(); ++i)
        if (p.getDistanceFrom ({ xToPx (curve.pts[i].x), yToPx (curve.pts[i].y) }) < 8.f) return (int) i;
    return -1;
}

int LfoEditor::hitHandle (juce::Point<float> p) const
{
    for (size_t i = 0; i + 1 < curve.pts.size(); ++i)
    {
        const float mx = 0.5f * (curve.pts[i].x + curve.pts[i + 1].x);
        if (p.getDistanceFrom ({ xToPx (mx), yToPx (curve.evaluate (mx)) }) < 7.f) return (int) i;
    }
    return -1;
}

void LfoEditor::beginDraw() { curve.resample (65); lastCol = -1; }

void LfoEditor::drawAt (juce::Point<float> p)
{
    const int col = juce::jlimit (0, 64, juce::roundToInt (juce::jlimit (0.f, 1.f, pxToX (p.x)) * 64.f));
    const float y = snapY (pxToY (p.y));
    if (lastCol < 0) curve.pts[(size_t) col].y = y;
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

// Borra, a lo largo del trazo del cursor, los puntos interiores que quedan a menos de 'radius' pixeles
void LfoEditor::deleteAlong (juce::Point<float> a, juce::Point<float> b, float radius)
{
    const juce::Line<float> seg (a, b);
    for (int i = (int) curve.pts.size() - 2; i >= 1; --i)
    {
        const juce::Point<float> pp (xToPx (curve.pts[(size_t) i].x), yToPx (curve.pts[(size_t) i].y));
        juce::Point<float> nearest;
        if (seg.getDistanceFromPoint (pp, nearest) <= radius)
        {
            curve.pts.erase (curve.pts.begin() + i);
            deletedAny = true;
        }
    }
}

//==============================================================================
void LfoEditor::mouseDown (const juce::MouseEvent& e)
{
    dragMode = dragNone;
    changedInDrag = false;
    if (! canvasArea.toFloat().contains (e.position)) return;

    // borrado continuo: boton derecho mantenido + deslizar (se arma recien tras ~4 px de recorrido)
    if (e.mods.isPopupMenu())
    {
        if (currentShape() != 5) return;
        dragMode = dragDelete;
        lastDelPos = e.position;
        delTravel = 0.f;
        deletedAny = false;
        return;
    }

    if (currentShape() != 5)
    {
        curve.setPreset (currentShape());
        switchToCustom();
        commit();
        pushHistory();
    }

    if (const int i = hitPoint (e.position); i >= 0) { dragMode = dragPoint; dragIdx = i; return; }

    if (const int h = hitHandle (e.position); h >= 0)
    {
        dragMode = dragCurve; dragIdx = h;
        curveStartY = e.position.y; curveStartC = curve.pts[(size_t) h].curve;
        return;
    }

    if (drawBtn.getToggleState())
    {
        dragMode = dragDraw;
        beginDraw();
        drawAt (e.position);
        changedInDrag = true;
        commit();
        return;
    }

    // clic en vacio: crear punto de control
    const float x = juce::jlimit (0.f, 1.f, snapX (pxToX (e.position.x)));
    size_t i = 1;
    while (i < curve.pts.size() - 1 && curve.pts[i].x < x) ++i;
    if (curve.pts[i].x - curve.pts[i - 1].x > 4.f * LfoCurve::minGap && curve.pts.size() < 200)
    {
        const float xc = juce::jlimit (curve.pts[i - 1].x + 2.f * LfoCurve::minGap, curve.pts[i].x - 2.f * LfoCurve::minGap, x);
        dragIdx = curve.insertPoint (xc, snapY (pxToY (e.position.y)));
        dragMode = dragPoint;
        changedInDrag = true;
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
            pt.x = juce::jlimit (lo, hi, snapX (pxToX (e.position.x)));
        }
        pt.y = snapY (pxToY (e.position.y));
        changedInDrag = true;
        commit();
    }
    else if (dragMode == dragCurve && dragIdx >= 0 && dragIdx + 1 < (int) curve.pts.size())
    {
        auto& a = curve.pts[(size_t) dragIdx];
        const auto& b = curve.pts[(size_t) dragIdx + 1];
        float sign = b.y > a.y ? -1.f : 1.f;
        if (isFlipped()) sign = -sign;                          // en vista invertida "arriba" es el otro sentido
        a.curve = juce::jlimit (-1.f, 1.f, curveStartC + sign * (curveStartY - e.position.y) / 80.f);
        changedInDrag = true;
        commit();
    }
    else if (dragMode == dragDraw)
    {
        drawAt (e.position);
        changedInDrag = true;
        commit();
    }
    else if (dragMode == dragDelete)
    {
        delTravel += e.position.getDistanceFrom (lastDelPos);
        if (delTravel >= 4.f)                                    // intencion: solo borra si hubo recorrido real
        {
            const int before = (int) curve.pts.size();
            deleteAlong (lastDelPos, e.position, 6.f);
            if ((int) curve.pts.size() != before) { changedInDrag = true; commit(); }
        }
        lastDelPos = e.position;
    }
}

void LfoEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragMode == dragDelete && delTravel < 4.f && ! deletedAny)
    {
        const int i = hitPoint (e.position);                     // clic derecho simple: borra el punto bajo el cursor
        if (i > 0 && i < (int) curve.pts.size() - 1)
        {
            curve.pts.erase (curve.pts.begin() + i);
            changedInDrag = true;
            commit();
        }
    }
    if (changedInDrag) pushHistory();
    dragMode = dragNone;
    dragIdx = -1;
    lastCol = -1;
    changedInDrag = false;
}

//==============================================================================
void LfoEditor::paint (juce::Graphics& g)
{
    const auto cv = canvasArea.toFloat();
    const int shape = currentShape();
    const bool custom = shape == 5;
    const bool flipped = isFlipped();

    g.setColour (juce::Colour (0xff17130f));
    g.fillRoundedRectangle (cv, 8.f);

    {
    juce::Graphics::ScopedSaveState ss (g);
    g.reduceClipRegion (canvasArea);

    // ---- grilla (subdivisiones independientes por eje) ----
    const int nV = gridV.getValue(), nH = gridH.getValue();
    for (int k = 0; k <= nH; ++k)                                // lineas verticales: tiempo
    {
        const float x = xToPx ((float) k / (float) nH);
        if (x < cv.getX() - 1.f || x > cv.getRight() + 1.f) continue;
        g.setColour (juce::Colours::white.withAlpha (k == 0 || k == nH ? 0.12f : 0.06f));
        g.drawVerticalLine ((int) x, cv.getY(), cv.getBottom());
    }
    for (int k = -nV; k <= nV; ++k)                              // lineas horizontales: amplitud
    {
        const float y = yToPx ((float) k / (float) nV);
        if (y < cv.getY() - 1.f || y > cv.getBottom() + 1.f) continue;
        g.setColour (juce::Colours::white.withAlpha (k == 0 ? 0.20f : 0.06f));
        g.drawHorizontalLine ((int) y, cv.getX(), cv.getRight());
    }

    auto f = [&] (float p) { return custom ? curve.evaluate (p) : LfoCurve::presetValue (shape, p); };

    // ---- forma de onda (visible segun el zoom; invertida si DEPTH < 0) ----
    juce::Path wave, fill;
    const int steps = juce::jmax (64, canvasArea.getWidth());
    for (int i = 0; i <= steps; ++i)
    {
        const float px = cv.getX() + cv.getWidth() * (float) i / (float) steps;
        const float p = juce::jlimit (0.f, 1.f, pxToX (px));
        const juce::Point<float> pt (px, yToPx (f (p)));
        if (i == 0) { wave.startNewSubPath (pt); fill.startNewSubPath (px, yToPx (0.f)); fill.lineTo (pt); }
        else        { wave.lineTo (pt); fill.lineTo (pt); }
    }
    fill.lineTo (cv.getRight(), yToPx (0.f));
    fill.closeSubPath();
    g.setColour (orange.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (orange);
    g.strokePath (wave, juce::PathStrokeType (2.f, juce::PathStrokeType::curved));

    if (custom)
    {
        for (size_t i = 0; i + 1 < curve.pts.size(); ++i)        // manijas de curvatura
        {
            const float mx = 0.5f * (curve.pts[i].x + curve.pts[i + 1].x);
            const juce::Point<float> c (xToPx (mx), yToPx (curve.evaluate (mx)));
            if (! cv.expanded (6.f).contains (c)) continue;
            juce::Path d;
            d.addQuadrilateral (c.x, c.y - 5.f, c.x + 5.f, c.y, c.x, c.y + 5.f, c.x - 5.f, c.y);
            g.setColour (juce::Colour (0xff3a2a1c));
            g.fillPath (d);
            g.setColour (orange.withAlpha (0.8f));
            g.strokePath (d, juce::PathStrokeType (1.2f));
        }
        for (size_t i = 0; i < curve.pts.size(); ++i)            // puntos de control
        {
            const bool endPt = i == 0 || i + 1 == curve.pts.size();
            const juce::Point<float> c (xToPx (curve.pts[i].x), yToPx (curve.pts[i].y));
            if (! cv.expanded (6.f).contains (c)) continue;
            g.setColour (endPt ? text : orange.brighter (0.3f));
            g.fillEllipse (c.x - 5.f, c.y - 5.f, 10.f, 10.f);
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.drawEllipse (c.x - 5.f, c.y - 5.f, 10.f, 10.f, 1.f);
        }
    }

    // ---- cabezal: posicion en tiempo real del LFO ----
    const float ph = proc.lfoUiPhase[(size_t) lfoIdx].load();
    if (ph >= 0.f)
    {
        const float x = xToPx (ph);
        g.setColour (juce::Colours::white.withAlpha (0.55f));
        g.drawVerticalLine ((int) x, cv.getY(), cv.getBottom());
        g.setColour (text);
        g.fillEllipse (x - 4.f, yToPx (f (ph)) - 4.f, 8.f, 8.f);
    }

    static const char* names[] = { "SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE", "CUSTOM" };
    g.setColour (dim);
    g.setFont (font (11.f, juce::Font::bold));
    g.drawText (juce::String (names[shape]) + (flipped ? "   (DEPTH < 0: inverted view)" : ""),
                (int) cv.getX() + 8, (int) cv.getY() + 4, 280, 16, juce::Justification::left);

    }   // fin del recorte al area de la curva

    // ---- escala bipolar a la derecha: +100 arriba, 0 al centro, -100 abajo.
    // Sigue exactamente la misma transformacion que la curva: con DEPTH < 0 los signos intercambian sus posiciones. ----
    g.setFont (font (11.f, juce::Font::bold));
    for (int k = -4; k <= 4; ++k)
    {
        const float y = yToPx ((float) k * 0.25f);
        if (y < cv.getY() - 2.f || y > cv.getBottom() + 2.f) continue;
        const int val = k * 25;
        g.setColour (k == 0 ? text : dim);
        g.drawLine ((float) scaleArea.getX(), y, (float) scaleArea.getX() + 5.f, y, 1.f);
        g.drawText ((val > 0 ? "+" : "") + juce::String (val), scaleArea.getX() + 8, (int) y - 8,
                    scaleArea.getWidth() - 8, 16, juce::Justification::centredLeft);
    }
}

void LfoEditor::resized()
{
    auto b = getLocalBounds();

    auto top = b.removeFromTop (30);
    drawBtn.setBounds (top.removeFromLeft (30));  top.removeFromLeft (4);
    resetBtn.setBounds (top.removeFromLeft (30)); top.removeFromLeft (4);
    saveBtn.setBounds (top.removeFromLeft (30));  top.removeFromLeft (4);
    loadBtn.setBounds (top.removeFromLeft (30));

    auto bottom = b.removeFromBottom (32);
    b.removeFromBottom (4);

    auto left = b.removeFromLeft (16);
    b.removeFromLeft (4);
    scaleArea = b.removeFromRight (44);
    auto zoomRow = b.removeFromBottom (14);
    b.removeFromBottom (4);
    canvasArea = b;
    zoomY.setBounds (left.withTrimmedBottom (18));
    zoomX.setBounds (zoomRow);

    undoBtn.setBounds (bottom.removeFromLeft (30)); bottom.removeFromLeft (4);
    redoBtn.setBounds (bottom.removeFromLeft (30)); bottom.removeFromLeft (22);
    gridV.setBounds (bottom.removeFromLeft (96));   bottom.removeFromLeft (4);
    snapVBtn.setBounds (bottom.removeFromLeft (30)); bottom.removeFromLeft (26);
    gridH.setBounds (bottom.removeFromLeft (96));   bottom.removeFromLeft (4);
    snapHBtn.setBounds (bottom.removeFromLeft (30));
}

//==============================================================================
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
        if (result == 1 && safe != nullptr) safe->writeShapeFile (aw->getTextEditorContents ("name"));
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
    for (int i = 0; i < files.size(); ++i) m.addItem (i + 1, files[i].getFileNameWithoutExtension());

    juce::Component::SafePointer<LfoEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadBtn), [safe, files] (int id)
    {
        if (safe == nullptr || id <= 0 || id > files.size()) return;
        if (safe->curve.fromString (files[id - 1].loadFileAsString()))
        {
            safe->switchToCustom();
            safe->commit();
            safe->pushHistory();
        }
    });
}
