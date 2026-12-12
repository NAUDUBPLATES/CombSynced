#include "Widgets.h"

using namespace Ui;

//==============================================================================
void Ui::drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> bounds, juce::Colour col)
{
    const float s = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto sq = juce::Rectangle<float> (s, s).withCentre (bounds.getCentre());
    auto P = [&sq, s] (float x, float y) { return juce::Point<float> (sq.getX() + x * s, sq.getY() + y * s); };
    const float sw = juce::jmax (1.2f, s * 0.09f);
    const auto stroke = juce::PathStrokeType (sw, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    g.setColour (col);

    auto triangle = [&] (juce::Point<float> a, juce::Point<float> b, juce::Point<float> c)
    {
        juce::Path p;
        p.addTriangle (a, b, c);
        g.fillPath (p);
    };

    switch (icon)
    {
        case Icon::Pencil:
        {
            g.drawLine ({ P (0.76f, 0.24f), P (0.34f, 0.66f) }, s * 0.17f);
            triangle (P (0.24f, 0.60f), P (0.40f, 0.76f), P (0.13f, 0.87f));
            break;
        }
        case Icon::Reset:
        {
            const float cx = sq.getCentreX(), cy = sq.getCentreY(), r = s * 0.31f;
            juce::Path arc;
            arc.addCentredArc (cx, cy, r, r, 0.f, 0.55f, 5.7f, true);
            g.strokePath (arc, stroke);
            const float a = 0.55f;                                   // punta de flecha al inicio del arco (antihorario)
            const juce::Point<float> tip (cx + r * std::sin (a), cy - r * std::cos (a));
            const juce::Point<float> tan (-std::cos (a), -std::sin (a));
            const juce::Point<float> nor (-tan.y, tan.x);
            triangle (tip + tan * (s * 0.16f), tip + nor * (s * 0.12f), tip - nor * (s * 0.12f));
            break;
        }
        case Icon::Undo:
        case Icon::Redo:
        {
            juce::Path p;
            p.startNewSubPath (P (0.80f, 0.78f));
            p.quadraticTo (P (0.82f, 0.30f), P (0.38f, 0.30f));
            juce::Path head;
            head.addTriangle (P (0.16f, 0.30f), P (0.42f, 0.10f), P (0.42f, 0.50f));
            if (icon == Icon::Redo)
            {
                const auto t = juce::AffineTransform::scale (-1.f, 1.f).translated (2.f * sq.getCentreX(), 0.f);
                p.applyTransform (t);
                head.applyTransform (t);
            }
            g.strokePath (p, stroke);
            g.fillPath (head);
            break;
        }
        case Icon::Save:
        {
            g.drawRoundedRectangle (sq.reduced (s * 0.13f), s * 0.08f, sw);
            g.fillRect (juce::Rectangle<float> (P (0.32f, 0.15f), P (0.66f, 0.38f)));
            g.drawRect (juce::Rectangle<float> (P (0.27f, 0.56f), P (0.73f, 0.87f)), sw * 0.8f);
            break;
        }
        case Icon::Load:
        {
            juce::Path p;
            p.startNewSubPath (P (0.12f, 0.80f)); p.lineTo (P (0.12f, 0.26f)); p.lineTo (P (0.40f, 0.26f));
            p.lineTo (P (0.48f, 0.37f)); p.lineTo (P (0.88f, 0.37f)); p.lineTo (P (0.88f, 0.80f)); p.closeSubPath();
            g.setColour (col.withAlpha (0.25f));
            g.fillPath (p);
            g.setColour (col);
            g.strokePath (p, stroke);
            break;
        }
        case Icon::Magnet:
        {
            juce::Path u;
            u.addCentredArc (sq.getCentreX(), P (0.5f, 0.44f).y, s * 0.29f, s * 0.29f, 0.f, juce::MathConstants<float>::halfPi,
                             juce::MathConstants<float>::pi * 1.5f, true);
            u.startNewSubPath (P (0.21f, 0.44f)); u.lineTo (P (0.21f, 0.22f));
            u.startNewSubPath (P (0.79f, 0.44f)); u.lineTo (P (0.79f, 0.22f));
            g.strokePath (u, juce::PathStrokeType (s * 0.15f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
            g.setColour (juce::Colours::white.withAlpha (0.9f));                 // puntas del iman
            g.fillRect (juce::Rectangle<float> (P (0.135f, 0.12f), P (0.285f, 0.24f)));
            g.fillRect (juce::Rectangle<float> (P (0.715f, 0.12f), P (0.865f, 0.24f)));
            break;
        }
        case Icon::GridHLines:
        case Icon::GridVLines:
        {
            // mismo grafico para ambos: el de lineas verticales es el otro rotado 90 grados
            juce::Path p;
            p.addRoundedRectangle (sq.reduced (s * 0.10f), s * 0.05f);
            for (float y : { 0.32f, 0.50f, 0.68f })
            {
                p.startNewSubPath (P (0.24f, y));
                p.lineTo (P (0.76f, y));
            }
            if (icon == Icon::GridVLines)
                p.applyTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, sq.getCentreX(), sq.getCentreY()));
            g.strokePath (p, juce::PathStrokeType (sw * 0.9f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt));
            break;
        }
        case Icon::TriDown: triangle (P (0.22f, 0.34f), P (0.78f, 0.34f), P (0.5f, 0.72f)); break;
        case Icon::TriUp:   triangle (P (0.22f, 0.68f), P (0.78f, 0.68f), P (0.5f, 0.30f)); break;
        case Icon::Swap:
        {
            g.drawLine ({ P (0.15f, 0.34f), P (0.80f, 0.34f) }, sw);
            triangle (P (0.88f, 0.34f), P (0.68f, 0.20f), P (0.68f, 0.48f));
            g.drawLine ({ P (0.20f, 0.66f), P (0.85f, 0.66f) }, sw);
            triangle (P (0.12f, 0.66f), P (0.32f, 0.52f), P (0.32f, 0.80f));
            break;
        }
        case Icon::Light:
            g.fillEllipse (sq.reduced (s * 0.25f));
            break;
        case Icon::Minus:
            g.fillRoundedRectangle (P (0.14f, 0.43f).x, P (0.14f, 0.43f).y, s * 0.72f, s * 0.14f, s * 0.07f);
            break;
        case Icon::Plus:
            g.fillRoundedRectangle (P (0.14f, 0.43f).x, P (0.14f, 0.43f).y, s * 0.72f, s * 0.14f, s * 0.07f);
            g.fillRoundedRectangle (P (0.43f, 0.14f).x, P (0.43f, 0.14f).y, s * 0.14f, s * 0.72f, s * 0.07f);
            break;
    }
}

//==============================================================================
CombLookAndFeel::CombLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2a2e36));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff4a505c));
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffb8bec9));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1d2026));
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, orange);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::Label::textColourId, juce::Colour (0xffb8bec9));
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1d2026));
    setColour (juce::AlertWindow::textColourId, text);
}

void CombLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                        float pos, float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (2.f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float trackW = juce::jlimit (2.5f, 4.5f, radius * 0.06f);
    const float arcR = radius - trackW;
    const float bodyR = arcR - trackW * 1.8f - 2.f;
    const float angle = start + pos * (end - start);
    const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.f, start, end, true);
    g.setColour (juce::Colour (0xff343943));
    g.strokePath (track, juce::PathStrokeType (trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float from = bipolar ? (start + end) * 0.5f : start;
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path v;
        v.addCentredArc (c.x, c.y, arcR, arcR, 0.f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent);
        g.strokePath (v, juce::PathStrokeType (trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    if (bipolar)
    {
        g.setColour (juce::Colour (0xffb8bec9));
        g.drawLine (c.x, c.y - arcR - trackW, c.x, c.y - arcR + trackW, 1.5f);
    }

    g.setColour (juce::Colour (0xff2a2e36));
    g.fillEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f);
    g.setColour (juce::Colour (0xff4a505c));
    g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f, 1.f);

    const float pw = juce::jmax (2.f, bodyR * 0.07f);
    juce::Path p;
    p.addRoundedRectangle (-pw * 0.5f, -bodyR + 3.f, pw, bodyR * 0.5f, pw * 0.5f);
    p.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    g.setColour (accent.brighter (0.2f));
    g.fillPath (p);

    // marcador de MODULACION REAL: sigue el valor efectivo que aplica el DSP (el puntero queda en el valor del usuario)
    const float modPos = (float) (double) s.getProperties().getWithDefault ("modPos", -1.0);
    if (modPos >= 0.f)
    {
        const float ma = start + juce::jlimit (0.f, 1.f, modPos) * (end - start);
        juce::Path m;
        m.addTriangle (0.f, -arcR - trackW * 1.2f, -trackW * 1.6f, -arcR - trackW * 3.6f, trackW * 1.6f, -arcR - trackW * 3.6f);
        m.applyTransform (juce::AffineTransform::rotation (ma).translated (c.x, c.y));
        g.setColour (neon);
        g.fillPath (m);
        juce::Path dot;
        dot.addEllipse (-trackW * 0.9f, -arcR - trackW * 0.9f, trackW * 1.8f, trackW * 1.8f);
        dot.applyTransform (juce::AffineTransform::rotation (ma).translated (c.x, c.y));
        g.fillPath (dot);
    }

    // punto: este parametro tiene un valor propio en el compas seleccionado (override del BAR SEQUENCER)
    if ((bool) s.getProperties().getWithDefault ("overridden", false))
    {
        g.setColour (neon);
        g.fillEllipse (bounds.getRight() - 7.f, bounds.getY() + 1.f, 6.f, 6.f);
    }
}

void CombLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.f);
    const bool on = b.getToggleState();
    const auto col = b.findColour (juce::ToggleButton::tickColourId);

    g.setColour (on ? col : juce::Colour (0xff2a2e36));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (on ? col.brighter (0.2f) : juce::Colour (0xff4a505c));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.f, 1.2f);
    g.setColour (on ? juce::Colours::black : juce::Colour (0xff8a909c));         // la opcion no elegida queda atenuada
    g.setFont (font (juce::jmin (12.5f, (float) b.getHeight() * 0.5f), juce::Font::bold));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
float FineSlider::zoneForSpeed (float v) const
{
    constexpr float slow = 250.f, fast = 700.f, maxZone = 0.03f;       // px/s ; 3% del recorrido a cada lado del 0
    const float t = juce::jlimit (0.f, 1.f, (v - slow) / (fast - slow));
    return maxZone * t * t * (3.f - 2.f * t);
}

void FineSlider::mouseDown (const juce::MouseEvent& e)
{
    ignoreGesture = e.mods.isPopupMenu() || (e.mods.isAltDown() && onAltClick);
    if (e.mods.isPopupMenu()) { if (onContextClick) onContextClick (e); return; }
    if (e.mods.isAltDown() && onAltClick) { onAltClick(); return; }

    juce::Slider::mouseDown (e);
    dragProportion = valueToProportionOfLength (getValue());
    lastPos = e.position;
    lastTime = e.eventTime;
    speedEma = 0.f;
    lastZone = 0.f;
}

void FineSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (ignoreGesture) return;

    const auto delta = e.position - lastPos;
    lastPos = e.position;
    const double dt = juce::jmax (0.004, (e.eventTime - lastTime).inSeconds());
    lastTime = e.eventTime;
    speedEma = speedEma * 0.6f + 0.4f * (std::hypot (delta.x, delta.y) / (float) dt);

    const bool shift = e.mods.isShiftDown();
    const float speed = (shift && fineScale != nullptr) ? *fineScale : 1.f;
    dragProportion = juce::jlimit (0.0, 1.0, dragProportion + (double) ((delta.x - delta.y) / 250.f * speed));

    double shown = dragProportion;
    lastZone = 0.f;
    if (snapToCenter && ! shift)
    {
        lastZone = zoneForSpeed (speedEma);
        const double centre = valueToProportionOfLength (0.0);
        if (std::abs (dragProportion - centre) <= (double) lastZone) shown = centre;
    }
    setValue (proportionOfLengthToValue (shown), juce::sendNotificationSync);
}

void FineSlider::mouseUp (const juce::MouseEvent& e)
{
    if (ignoreGesture) { ignoreGesture = false; return; }
    if (snapToCenter && ! e.mods.isShiftDown())
    {
        const double idle = (juce::Time::getCurrentTime() - lastTime).inSeconds();
        const float zone = idle > 0.08 ? 0.f : lastZone;
        if (zone > 0.f && std::abs (dragProportion - valueToProportionOfLength (0.0)) <= (double) zone)
            setValue (0.0, juce::sendNotificationSync);
    }
    juce::Slider::mouseUp (e);
}

//==============================================================================
void StatusLed::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (4.f);
    const bool blinkOn = ((juce::Time::getMillisecondCounter() / 350) % 2) == 0;
    juce::Colour c;
    bool filled = true, glow = false;
    switch (state)
    {
        case 0:  c = juce::Colour (0xff3a3f4a); filled = false; break;
        case 1:  c = blinkOn ? juce::Colour (0xffff3b30) : juce::Colour (0xff4a1512); glow = blinkOn; break;
        case 2:  c = juce::Colour (0xff8a909c); break;
        case 4:  c = juce::Colour (0xffff3b30); glow = true; break;                    // simulacion: nota encendida
        case 5:  c = juce::Colour (0xff4a1512); break;                                 // simulacion: tenue
        default: c = neon; glow = true; break;
    }
    if (glow) { g.setColour (c.withAlpha (0.25f)); g.fillEllipse (r.expanded (3.f)); }
    if (filled) { g.setColour (c); g.fillEllipse (r); } else { g.setColour (c); g.drawEllipse (r, 1.5f); }
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (r, 1.f);
}

void TipBubble::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    g.setColour (juce::Colour (0xf0101216));
    g.fillRoundedRectangle (r, 5.f);
    g.setColour (juce::Colour (0xff5a6070));
    g.drawRoundedRectangle (r, 5.f, 1.f);
    g.setColour (Ui::text);
    g.setFont (Ui::font (13.f, juce::Font::bold));
    g.drawText (this->text, getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    const bool on = getToggleState();
    juce::Colour col = on ? active : (highlighted ? Ui::text : dim);
    if (on && glow)
    {
        g.setColour (active.withAlpha (0.22f));
        g.fillRoundedRectangle (r.expanded (1.5f), 7.f);
        g.setColour (active.withAlpha (0.12f));
        g.fillRoundedRectangle (r.expanded (3.f), 9.f);
    }
    g.setColour (down ? juce::Colour (0xff343943) : juce::Colour (0xff23272e));
    g.fillRoundedRectangle (r, 6.f);
    g.setColour (on ? active.withAlpha (0.8f) : juce::Colour (0xff3d424d));
    g.drawRoundedRectangle (r.reduced (0.5f), 6.f, 1.f);
    Ui::drawIcon (g, icon, r.reduced (r.getWidth() * 0.18f), col);
}

//==============================================================================
float RangeBar::posOf (const juce::MouseEvent& e) const
{
    if (isVertical) return juce::jlimit (0.f, 1.f, 1.f - e.position.y / (float) juce::jmax (1, getHeight()));
    return juce::jlimit (0.f, 1.f, e.position.x / (float) juce::jmax (1, getWidth()));
}

void RangeBar::setRange (float l, float h) { lo = l; hi = h; repaint(); }

void RangeBar::apply (float l, float h)
{
    if (h - l < minSpan) { const float c = 0.5f * (l + h); l = c - minSpan * 0.5f; h = c + minSpan * 0.5f; }
    if (l < 0.f) { h -= l; l = 0.f; }
    if (h > 1.f) { l -= (h - 1.f); h = 1.f; }
    lo = juce::jlimit (0.f, 1.f, l);
    hi = juce::jlimit (0.f, 1.f, h);
    repaint();
    if (onChange) onChange (lo, hi);
}

void RangeBar::mouseDown (const juce::MouseEvent& e)
{
    const float p = posOf (e);
    const float len = isVertical ? (float) getHeight() : (float) getWidth();
    const float edge = 7.f / juce::jmax (1.f, len);
    mode = std::abs (p - lo) < edge ? 1 : (std::abs (p - hi) < edge ? 2 : ((p > lo && p < hi) ? 3 : 0));
    if (mode == 0) { const float half = (hi - lo) * 0.5f; apply (p - half, p + half); mode = 3; }
    startPos = p; startLo = lo; startHi = hi;
}

void RangeBar::mouseDrag (const juce::MouseEvent& e)
{
    const float fine = e.mods.isShiftDown() ? 0.25f : 1.f;
    const float d = (posOf (e) - startPos) * fine;
    if (mode == 1) apply (startLo + d, startHi);
    else if (mode == 2) apply (startLo, startHi + d);
    else if (mode == 3) apply (startLo + d, startHi + d);
}

void RangeBar::mouseDoubleClick (const juce::MouseEvent&) { apply (0.f, 1.f); }

void RangeBar::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w)
{
    const float c = 0.5f * (lo + hi), span = (hi - lo) * (w.deltaY > 0 ? 0.85f : 1.15f);
    apply (c - span * 0.5f, c + span * 0.5f);
}

void RangeBar::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.f);
    g.setColour (juce::Colour (0xff1b1e24));
    g.fillRoundedRectangle (r, 4.f);
    juce::Rectangle<float> th = isVertical
        ? juce::Rectangle<float> (r.getX(), r.getY() + (1.f - hi) * r.getHeight(), r.getWidth(), (hi - lo) * r.getHeight())
        : juce::Rectangle<float> (r.getX() + lo * r.getWidth(), r.getY(), (hi - lo) * r.getWidth(), r.getHeight());
    g.setColour (juce::Colour (0xff6a4a30));
    g.fillRoundedRectangle (th, 4.f);
    g.setColour (orange.withAlpha (0.9f));
    g.drawRoundedRectangle (th.reduced (0.5f), 4.f, 1.2f);
    g.setColour (orange);                                           // agarraderas de los extremos
    if (isVertical) { g.fillRect (th.withHeight (2.f)); g.fillRect (th.withTop (th.getBottom() - 2.f)); }
    else            { g.fillRect (th.withWidth (2.f));  g.fillRect (th.withLeft (th.getRight() - 2.f)); }
}

//==============================================================================
StepperControl::StepperControl (Ui::Icon i, int initial) : icon (i), value (juce::jlimit (1, 32, initial)) {}

juce::Rectangle<int> StepperControl::downArea() const { return { 30, 0, 18, getHeight() }; }
juce::Rectangle<int> StepperControl::numArea() const  { return { 48, 0, 26, getHeight() }; }
juce::Rectangle<int> StepperControl::upArea() const   { return { 74, 0, 18, getHeight() }; }

void StepperControl::setValue (int v, bool notify)
{
    v = juce::jlimit (1, 32, v);
    if (v == value) return;
    value = v;
    repaint();
    if (notify && onChange) onChange (value);
}

void StepperControl::paint (juce::Graphics& g)
{
    Ui::drawIcon (g, icon, juce::Rectangle<float> (2.f, (float) (getHeight() - 22) * 0.5f, 24.f, 22.f), dim);
    Ui::drawIcon (g, Ui::Icon::TriDown, downArea().toFloat().reduced (2.f), Ui::text);
    Ui::drawIcon (g, Ui::Icon::TriUp, upArea().toFloat().reduced (2.f), Ui::text);
    g.setColour (Ui::text);
    g.setFont (Ui::font (14.f, juce::Font::bold));
    g.drawText (juce::String (value), numArea(), juce::Justification::centred);
}

void StepperControl::mouseDown (const juce::MouseEvent& e)
{
    rightDragging = false;
    if (e.mods.isPopupMenu() && numArea().contains (e.getPosition()))
    {
        rightDragging = true;                      // clic derecho mantenido sobre el numero + arrastre vertical
        dragStartValue = value;
        return;
    }
    if (downArea().contains (e.getPosition())) setValue (value - 1, true);
    else if (upArea().contains (e.getPosition())) setValue (value + 1, true);
}

void StepperControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! rightDragging) return;
    const int dy = e.getDistanceFromDragStartY();
    setValue (dragStartValue - juce::roundToInt ((float) dy / 8.f), true);    // arriba aumenta, abajo disminuye
}

//==============================================================================
float RouteBar::xOf (float v) const
{
    const float m = 10.f;
    return m + (juce::jlimit (lo, hi, v) - lo) / (hi - lo) * ((float) getWidth() - 2.f * m);
}

float RouteBar::vOf (float x) const
{
    const float m = 10.f;
    float v = lo + (x - m) / ((float) getWidth() - 2.f * m) * (hi - lo);
    if (step > 0.f) v = std::round (v / step) * step;
    return juce::jlimit (lo, hi, v);
}

void RouteBar::paint (juce::Graphics& g)
{
    const float a = enabledLook ? 1.f : 0.4f;
    const float cy = 22.f, th = 8.f;
    juce::Rectangle<float> track (10.f, cy - th * 0.5f, (float) getWidth() - 20.f, th);
    g.setColour (juce::Colour (0xff2a2e36).withAlpha (a));
    g.fillRoundedRectangle (track, 4.f);

    const float x0 = xOf (vMin), x1 = xOf (vMax), xc = xOf (centre);
    g.setColour (orange.withAlpha (0.55f * a));
    g.fillRoundedRectangle ({ juce::jmin (x0, x1), cy - th * 0.5f, std::abs (x1 - x0), th }, 3.f);

    g.setColour (dim.withAlpha (a));                                  // referencia (50% = valor del knob)
    g.drawLine (xc, cy - 9.f, xc, cy + 9.f, 1.5f);

    // sentido del rango: de minimo a maximo (si estan invertidos la flecha lo muestra)
    g.setColour (Ui::text.withAlpha (0.8f * a));
    const float dir = x1 >= x0 ? 1.f : -1.f;
    if (std::abs (x1 - x0) > 14.f)
    {
        juce::Path ah;
        ah.addTriangle (x1, cy, x1 - dir * 7.f, cy - 3.5f, x1 - dir * 7.f, cy + 3.5f);
        g.fillPath (ah);
    }

    auto thumb = [&] (float x, juce::Colour c, bool isMax)
    {
        juce::Path p;                                                  // flecha que apunta al rango
        p.addTriangle (x, cy - 9.f, x - 6.f, cy - 19.f, x + 6.f, cy - 19.f);
        g.setColour (c.withAlpha (a));
        g.fillPath (p);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.strokePath (p, juce::PathStrokeType (1.f));
        (void) isMax;
    };
    thumb (x0, Ui::text, false);
    thumb (x1, orange, true);

    if (labelFn)
    {
        g.setFont (Ui::font (11.f, juce::Font::bold));
        g.setColour (Ui::text.withAlpha (a));
        g.drawText (labelFn (vMin), juce::Rectangle<int> ((int) x0 - 42, 36, 84, 16), juce::Justification::centred);
        g.setColour (orange.withAlpha (a));
        g.drawText (labelFn (vMax), juce::Rectangle<int> ((int) x1 - 42, 36 + (std::abs (x1 - x0) < 80.f ? 14 : 0), 84, 16), juce::Justification::centred);
    }
}

void RouteBar::mouseDown (const juce::MouseEvent& e)
{
    const float x = e.position.x;
    dragging = std::abs (x - xOf (vMin)) <= std::abs (x - xOf (vMax)) ? 1 : 2;
    if (onGestureStart) onGestureStart();
    mouseDrag (e);
}

void RouteBar::mouseDrag (const juce::MouseEvent& e)
{
    const float v = vOf (e.position.x);
    if (dragging == 1) vMin = v; else if (dragging == 2) vMax = v; else return;
    repaint();
    if (onChange) onChange (vMin, vMax);
}

void RouteBar::mouseUp (const juce::MouseEvent&)
{
    if (dragging != 0 && onGestureEnd) onGestureEnd();
    dragging = 0;
}
