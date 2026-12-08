#include "PluginEditor.h"

namespace
{
    const juce::Colour kBg       (0xff111317);
    const juce::Colour kPanelComb(0xff1a1d23);
    const juce::Colour kPanelLfo (0xff211b17);
    const juce::Colour kTeal     (0xff3fd0c9);
    const juce::Colour kOrange   (0xffff8c42);
    const juce::Colour kText     (0xffe6e9ef);
    const juce::Colour kDim      (0xff8a909c);

    constexpr float kDragPixelsFullRange = 250.f;   // arrastre normal: 250 px recorren todo el rango

    juce::Font makeFont (float size, int style = juce::Font::plain)
    {
        return juce::Font (juce::FontOptions (size, style));
    }
}

//==============================================================================
CombLookAndFeel::CombLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff2a2e36));
    setColour (juce::ComboBox::outlineColourId, juce::Colour (0xff4a505c));
    setColour (juce::ComboBox::textColourId, kText);
    setColour (juce::ComboBox::arrowColourId, juce::Colour (0xffb8bec9));
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1d2026));
    setColour (juce::PopupMenu::textColourId, kText);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kOrange);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::black);
    setColour (juce::Label::textColourId, juce::Colour (0xffb8bec9));
    setColour (juce::AlertWindow::backgroundColourId, juce::Colour (0xff1d2026));
    setColour (juce::AlertWindow::textColourId, kText);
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

    // pista
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.f, start, end, true);
    g.setColour (juce::Colour (0xff343943));
    g.strokePath (track, juce::PathStrokeType (trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // arco de valor: desde el centro (0) si es bipolar, desde el inicio si no
    const float from = bipolar ? (start + end) * 0.5f : start;
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path v;
        v.addCentredArc (c.x, c.y, arcR, arcR, 0.f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent);
        g.strokePath (v, juce::PathStrokeType (trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // marca del punto central (0)
    if (bipolar)
    {
        g.setColour (juce::Colour (0xffb8bec9));
        g.drawLine (c.x, c.y - arcR - trackW, c.x, c.y - arcR + trackW, 1.5f);
    }

    // cuerpo
    g.setColour (juce::Colour (0xff2a2e36));
    g.fillEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f);
    g.setColour (juce::Colour (0xff4a505c));
    g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f, 1.f);

    // aguja
    const float pw = juce::jmax (2.f, bodyR * 0.07f);
    juce::Path p;
    p.addRoundedRectangle (-pw * 0.5f, -bodyR + 3.f, pw, bodyR * 0.5f, pw * 0.5f);
    p.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    g.setColour (accent.brighter (0.2f));
    g.fillPath (p);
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
    g.setColour (on ? juce::Colours::black : juce::Colour (0xff8a909c));      // la opcion no elegida queda atenuada
    g.setFont (makeFont (juce::jmin (12.5f, (float) b.getHeight() * 0.5f), juce::Font::bold));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
// Arrastre propio. Cada movimiento se suma al valor ya alcanzado (sin saltos al apretar o soltar SHIFT).
//   SHIFT: velocidad reducida (fineScale) y Snap to Zero desactivado.
//   Snap to Zero: la zona de captura alrededor de 0 crece con la VELOCIDAD real del mouse (px/s):
//   lento = sin zona (ajuste exacto de +0.6, -0.4...), rapido = iman al 0.
float FineSlider::zoneForSpeed (float v) const
{
    constexpr float slow = 250.f, fast = 700.f;     // px/s: debajo de 'slow' no hay captura, desde 'fast' captura completa
    constexpr float maxZone = 0.03f;                // 3% del recorrido total a cada lado del 0
    const float t = juce::jlimit (0.f, 1.f, (v - slow) / (fast - slow));
    return maxZone * t * t * (3.f - 2.f * t);
}

void FineSlider::mouseDown (const juce::MouseEvent& e)
{
    ignoreGesture = e.mods.isPopupMenu();
    if (ignoreGesture)
    {
        if (onContextClick) onContextClick (e);        // clic derecho: menu del host, no uno propio
        return;
    }

    juce::Slider::mouseDown (e);                       // inicia el gesto de automatizacion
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
    dragProportion = juce::jlimit (0.0, 1.0, dragProportion + (double) ((delta.x - delta.y) / kDragPixelsFullRange * speed));

    double shown = dragProportion;       // dragProportion nunca se redondea ni se captura: no hay saltos al salir de la zona
    lastZone = 0.f;
    if (snapToCenter && ! shift)
    {
        lastZone = zoneForSpeed (speedEma);
        const double centre = valueToProportionOfLength (0.0);
        if (std::abs (dragProportion - centre) <= (double) lastZone)
            shown = centre;
    }

    setValue (proportionOfLengthToValue (shown), juce::sendNotificationSync);
}

void FineSlider::mouseUp (const juce::MouseEvent& e)
{
    if (ignoreGesture) { ignoreGesture = false; return; }

    // al soltar: si estaba dentro de la zona de captura vigente, termina exactamente en 0
    if (snapToCenter && ! e.mods.isShiftDown())
    {
        const double idle = (juce::Time::getCurrentTime() - lastTime).inSeconds();
        const float zone = idle > 0.08 ? 0.f : lastZone;           // si el mouse ya estaba quieto, no hay captura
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
    bool filled = true;
    bool glow = false;

    switch (state)
    {
        case 0:  c = juce::Colour (0xff3a3f4a); filled = false; break;                       // funcion apagada
        case 1:  c = blinkOn ? juce::Colour (0xffff3b30) : juce::Colour (0xff4a1512);        // falta senal MIDI
                 glow = blinkOn; break;
        case 2:  c = juce::Colour (0xff8a909c); break;                                       // MIDI ok, en reposo
        default: c = juce::Colour (0xff34e36b); glow = true; break;                          // activo
    }

    if (glow)
    {
        g.setColour (c.withAlpha (0.25f));
        g.fillEllipse (r.expanded (3.f));
    }

    if (filled) { g.setColour (c); g.fillEllipse (r); }
    else        { g.setColour (c); g.drawEllipse (r, 1.5f); }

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
    g.setColour (kText);
    g.setFont (makeFont (13.f, juce::Font::bold));
    g.drawText (text, getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
CombEditor::CombEditor (CombProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p), lfoEditor (p)
{
    setLookAndFeel (&laf);

    // ---- COMB: NOTE - FEEDBACK - FINE (+ GLIDE con SYNC debajo de NOTE) ----
    setupKnob (noteK,     "note",     "NOTE",     kTeal);
    setupKnob (feedbackK, "feedback", "FEEDBACK", kTeal, 24);
    setupKnob (fineK,     "fine",     "FINE",     kTeal, 24);
    setupKnob (glideK,    "glide",    "GLIDE",    kTeal);
    glideK.tip = [this] { return CombDsp::glideText ((float) glideK.slider.getValue(), glideSyncBtn.getToggleState()); };

    setupToggle (glideSyncBtn, glideSyncAtt, "glidesync", kTeal);
    setupToggle (midiBtn, midiAtt, "midi", kTeal);

    // ---- LFO ----
    setupKnob (rateK,   "rate",   "RATE",   kOrange);
    setupKnob (depthK,  "depth",  "DEPTH",  kOrange, 24);
    setupKnob (stereoK, "stereo", "STEREO", kOrange);
    setupKnob (cyclesK, "cycles", "CYCLES", kOrange);
    cyclesK.label.setJustificationType (juce::Justification::centredLeft);

    // el mismo knob cambia de escala segun SYNC; el tooltip muestra la subdivision o los Hz reales
    rateK.tip = [this] { return CombDsp::rateText ((float) rateK.slider.getValue(), syncBtn.getToggleState()); };

    // DEPTH: porcentaje + equivalente en la unidad elegida (destino NOTE al 100%)
    depthK.tip = [this]
    {
        const double pct = depthK.slider.getValue();
        const bool hz = hzBtn.getToggleState();
        const double amount = pct * 0.01 * (hz ? CombDsp::depthNoteHz : CombDsp::depthNoteSemis);
        const int p = juce::roundToInt (pct);
        return juce::String (p > 0 ? "+" : "") + juce::String (p) + "%  (" + juce::String (amount, 1) + (hz ? " Hz)" : " st)");
    };

    setupToggle (syncBtn, syncAtt, "sync", kOrange);
    setupToggle (retrigBtn, retrigAtt, "retrig", kOrange);
    setupToggle (gateBtn, gateAtt, "gate", kOrange);

    // unidades: dos botones excluyentes sobre un unico parametro; el no elegido queda atenuado
    semiBtn.setColour (juce::ToggleButton::tickColourId, kOrange);
    hzBtn.setColour (juce::ToggleButton::tickColourId, kOrange);
    addAndMakeVisible (semiBtn);
    addAndMakeVisible (hzBtn);
    unitAtt = std::make_unique<juce::ParameterAttachment> (*proc.apvts.getParameter ("unit"), [this] (float v)
    {
        const bool hz = v > 0.5f;
        hzBtn.setToggleState (hz, juce::dontSendNotification);
        semiBtn.setToggleState (! hz, juce::dontSendNotification);
        repaint();
    });
    semiBtn.onClick = [this] { unitAtt->setValueAsCompleteGesture (0.f); unitAtt->sendInitialUpdate(); };
    hzBtn.onClick   = [this] { unitAtt->setValueAsCompleteGesture (1.f); unitAtt->sendInitialUpdate(); };
    unitAtt->sendInitialUpdate();

    shapeBox.addItemList ({ "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Custom" }, 1);
    addAndMakeVisible (shapeBox);
    shapeAtt = std::make_unique<ComboAtt> (proc.apvts, "shape", shapeBox);

    addAndMakeVisible (lfoEditor);
    addAndMakeVisible (retrigLed);
    addAndMakeVisible (gateLed);

    // ---- LFO ROUTING: una fuente, tres destinos con cantidad bipolar propia ----
    setupToggle (modNoteBtn, modNoteAtt, "modnoteon", kOrange);
    setupToggle (modFbBtn, modFbAtt, "modfbon", kOrange);
    setupToggle (modFineBtn, modFineAtt, "modfineon", kOrange);
    setupKnob (mNoteK, "modnoteamt", "AMOUNT", kOrange, 16);
    setupKnob (mFbK,   "modfbamt",   "AMOUNT", kOrange, 16);
    setupKnob (mFineK, "modfineamt", "AMOUNT", kOrange, 16);

    addChildComponent (tip);

    setSize (1080, 640);
    startTimerHz (30);
}

CombEditor::~CombEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CombEditor::setupKnob (Knob& k, const juce::String& id, const juce::String& text,
                            juce::Colour accent, int signSize)
{
    const bool bipolar = signSize > 0;
    k.signSize = signSize;

    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                  juce::MathConstants<float>::pi * 2.75f, true);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    k.slider.getProperties().set ("bipolar", bipolar);
    k.slider.fineScale = &fineScale;
    k.slider.snapToCenter = bipolar;
    addAndMakeVisible (k.slider);

    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (makeFont (12.f, juce::Font::bold));
    addAndMakeVisible (k.label);

    // SliderAttachment: valor + gestos de inicio/fin de cambio hacia el host (automatizacion)
    k.att = std::make_unique<SliderAtt> (proc.apvts, id, k.slider);

    if (bipolar)
    {
        k.slider.setDoubleClickReturnValue (true, 0.0);     // doble clic = 0
        Knob* kp = &k;
        k.slider.onValueChange = [this, kp] { repaint (kp->slider.getBounds().expanded (2)); };   // simbolos - / +
    }
    else if (auto* prm = proc.apvts.getParameter (id))
    {
        k.slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
    }

    k.slider.onContextClick = [this, id] (const juce::MouseEvent& e) { showHostMenu (id, e); };

    Knob* kp = &k;
    k.tip = [kp] { return kp->slider.getTextFromValue (kp->slider.getValue()); };
}

void CombEditor::setupToggle (juce::ToggleButton& b, std::unique_ptr<ButtonAtt>& att,
                              const juce::String& id, juce::Colour accent)
{
    b.setColour (juce::ToggleButton::tickColourId, accent);
    addAndMakeVisible (b);
    att = std::make_unique<ButtonAtt> (proc.apvts, id, b);
}

// Clic derecho: se muestra el menu NATIVO del host para ese parametro (crear automatizacion,
// asignar controlador, etc.). Si el host no ofrece menu de contexto, no se muestra nada propio.
void CombEditor::showHostMenu (const juce::String& id, const juce::MouseEvent& e)
{
    if (auto* ctx = getHostContext())
        if (auto* prm = proc.apvts.getParameter (id))
            if (auto menu = ctx->getContextMenuForParameter (prm))
                menu->showNativeMenu (e.getEventRelativeTo (this).getPosition());
}

void CombEditor::timerCallback()
{
    // tooltip: centrado debajo del knob, fijo (no sigue al cursor); solo mientras se interactua con el control
    Knob* hot = nullptr;
    for (auto* k : knobs)
        if (k->slider.isMouseOverOrDragging()) { hot = k; break; }

    if (hot != nullptr)
    {
        tip.setText (hot->tip());
        const auto b = hot->slider.getBounds();
        const int x = juce::jlimit (0, juce::jmax (0, getWidth() - tip.getWidth()), b.getCentreX() - tip.getWidth() / 2);
        const int y = juce::jmin (getHeight() - tip.getHeight(), juce::jmax (b.getBottom(), hot->label.getBottom()) + 2);
        tip.setTopLeftPosition (x, y);
        tip.setVisible (true);
        tip.toFront (false);
    }
    else
    {
        tip.setVisible (false);
    }

    retrigLed.setState (proc.ledState.load());
    gateLed.setState (proc.gateLedState.load());
}

void CombEditor::drawSigns (juce::Graphics& g, const Knob& k, juce::Colour accent) const
{
    const auto b = k.slider.getBounds();
    const float s = (float) k.signSize;
    const double v = k.slider.getValue();

    auto drawSign = [&g, s] (juce::Rectangle<float> r, bool plus, bool active, juce::Colour col)
    {
        g.setColour (active ? col : juce::Colour (0xff4a505c));
        const float t = s * 0.16f, len = s * 0.8f;
        g.fillRoundedRectangle (r.getCentreX() - len * 0.5f, r.getCentreY() - t * 0.5f, len, t, t * 0.5f);
        if (plus)
            g.fillRoundedRectangle (r.getCentreX() - t * 0.5f, r.getCentreY() - len * 0.5f, t, len, t * 0.5f);
    };

    drawSign ({ (float) b.getX(), (float) b.getY(), s, s }, false, v < -0.0001, accent);
    drawSign ({ (float) b.getRight() - s, (float) b.getY(), s, s }, true, v > 0.0001, accent);
}

void CombEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);

    g.setColour (kText);
    g.setFont (makeFont (22.f, juce::Font::bold));
    g.drawText ("COMBSYNCED", 20, 12, 300, 30, juce::Justification::left);
    g.setColour (kDim);
    g.setFont (makeFont (12.f));
    g.drawText ("tuned comb filter / ultra-short delay", 190, 18, 320, 20, juce::Justification::left);

    auto drawPanel = [&g] (juce::Rectangle<int> r, juce::Colour fill, juce::Colour accent, const juce::String& title)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r.toFloat(), 10.f);
        g.setColour (accent.withAlpha (0.55f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.f, 1.5f);
        g.setColour (accent);
        g.setFont (makeFont (13.f, juce::Font::bold));
        g.drawText (title, r.getX() + 14, r.getY() + 8, 240, 18, juce::Justification::left);
    };

    drawPanel (combPanel, kPanelComb, kTeal, "COMB");
    drawPanel (lfoPanel, kPanelLfo, kOrange, "LFO");
    drawPanel (routePanel, kPanelLfo, kOrange, "LFO MODULATION ROUTING");

    for (auto* k : knobs)
        if (k->signSize > 0)
            drawSigns (g, *k, k->slider.findColour (juce::Slider::rotarySliderFillColourId));
}

void CombEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (36);                    // cabecera
    auto left = area.removeFromLeft (480);
    area.removeFromLeft (16);                   // separacion COMB / LFO
    lfoPanel = area;
    combPanel = left.removeFromTop (350);
    left.removeFromTop (12);
    routePanel = left;

    // knob (cuadrado, pegado abajo) con su etiqueta debajo
    auto placeKnob = [] (Knob& k, juce::Rectangle<int> slot, int size)
    {
        k.label.setBounds (slot.removeFromBottom (20));
        k.slider.setBounds (slot.removeFromBottom (size).withSizeKeepingCentre (size, size));
    };

    // ---------- COMB ----------
    {
        auto in = combPanel.reduced (14);
        in.removeFromTop (26);

        auto mainRow = in.removeFromTop (196);                     // jerarquia: los tres knobs principales, grandes
        placeKnob (noteK,     mainRow.removeFromLeft (150), 150);
        placeKnob (feedbackK, mainRow.removeFromLeft (150), 150);
        placeKnob (fineK,     mainRow.removeFromLeft (150), 150);

        in.removeFromTop (10);
        auto glideRow = in.removeFromTop (90);
        auto gslot = glideRow.removeFromLeft (150);                // GLIDE queda debajo de NOTE
        placeKnob (glideK, gslot.removeFromLeft (76), 70);
        glideSyncBtn.setBounds (gslot.withSizeKeepingCentre (66, 28));
        midiBtn.setBounds (glideRow.withTrimmedLeft (50).removeFromLeft (130).withSizeKeepingCentre (130, 30));
    }

    // ---------- ROUTING ----------
    {
        auto in = routePanel.reduced (14);
        in.removeFromTop (26);

        auto column = [&] (juce::ToggleButton& t, Knob& k, juce::Rectangle<int> slot)
        {
            t.setBounds (slot.removeFromTop (28).withSizeKeepingCentre (110, 26));
            slot.removeFromTop (6);
            placeKnob (k, slot, 90);
        };
        column (modNoteBtn, mNoteK, in.removeFromLeft (150));
        column (modFbBtn,   mFbK,   in.removeFromLeft (150));
        column (modFineBtn, mFineK, in.removeFromLeft (150));
    }

    // ---------- LFO ----------
    {
        auto in = lfoPanel.reduced (14);
        in.removeFromTop (26);

        lfoEditor.setBounds (in.removeFromTop (290));
        in.removeFromTop (8);

        auto row2 = in.removeFromTop (44);
        shapeBox.setBounds (row2.removeFromLeft (110).withSizeKeepingCentre (110, 28));
        row2.removeFromLeft (14);
        cyclesK.slider.setBounds (row2.removeFromLeft (44));
        row2.removeFromLeft (6);
        cyclesK.label.setBounds (row2.removeFromLeft (80));
        in.removeFromTop (8);

        auto row3 = in.removeFromTop (166);
        placeKnob (rateK, row3.removeFromLeft (130), 120);

        auto depthSlot = row3.removeFromLeft (140);
        auto unitRow = depthSlot.removeFromTop (22);               // SEMITONES | HZ arriba del control de desplazamiento
        semiBtn.setBounds (unitRow.removeFromLeft (76).withSizeKeepingCentre (74, 20));
        unitRow.removeFromLeft (4);
        hzBtn.setBounds (unitRow.removeFromLeft (40).withSizeKeepingCentre (40, 20));
        placeKnob (depthK, depthSlot, 120);

        placeKnob (stereoK, row3.removeFromLeft (90), 80);

        auto btns = row3;
        btns.removeFromTop (22);
        syncBtn.setBounds (btns.removeFromTop (30).removeFromLeft (80));
        btns.removeFromTop (8);
        auto r2 = btns.removeFromTop (30);
        retrigBtn.setBounds (r2.removeFromLeft (80));
        r2.removeFromLeft (4);
        retrigLed.setBounds (r2.removeFromLeft (24));
        btns.removeFromTop (8);
        auto r3 = btns.removeFromTop (30);
        gateBtn.setBounds (r3.removeFromLeft (80));
        r3.removeFromLeft (4);
        gateLed.setBounds (r3.removeFromLeft (24));
    }
}
