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

    constexpr float kDragPixelsFullRange = 250.f;     // arrastre normal: 250 px recorren todo el rango
    constexpr float kDefaultFinePercent  = 25.f;      // SHIFT: 25% de la velocidad normal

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
    setColour (juce::Slider::trackColourId, kTeal);
    setColour (juce::Slider::backgroundColourId, juce::Colour (0xff343943));
    setColour (juce::Slider::thumbColourId, kText);
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xff2a2e36));
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (0xff4a505c));
}

void CombLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h,
                                        float pos, float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float arcR = radius - 3.f;
    const float angle = start + pos * (end - start);
    const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const auto accent = s.findColour (juce::Slider::rotarySliderFillColourId);

    // pista
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.f, start, end, true);
    g.setColour (juce::Colour (0xff343943));
    g.strokePath (track, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // arco de valor: desde el centro (0%) si es bipolar, desde el inicio si no
    const float from = bipolar ? (start + end) * 0.5f : start;
    if (std::abs (angle - from) > 0.001f)
    {
        juce::Path v;
        v.addCentredArc (c.x, c.y, arcR, arcR, 0.f, juce::jmin (from, angle), juce::jmax (from, angle), true);
        g.setColour (accent);
        g.strokePath (v, juce::PathStrokeType (4.f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // cuerpo
    const float bodyR = radius - 11.f;
    g.setColour (juce::Colour (0xff2a2e36));
    g.fillEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f);
    g.setColour (juce::Colour (0xff4a505c));
    g.drawEllipse (c.x - bodyR, c.y - bodyR, bodyR * 2.f, bodyR * 2.f, 1.f);

    // aguja
    juce::Path p;
    p.addRoundedRectangle (-1.5f, -bodyR + 3.f, 3.f, bodyR * 0.55f, 1.5f);
    p.applyTransform (juce::AffineTransform::rotation (angle).translated (c.x, c.y));
    g.setColour (accent.brighter (0.2f));
    g.fillPath (p);

    // marca de 0% arriba en los knobs bipolares
    if (bipolar)
    {
        g.setColour (kDim);
        g.fillRect (c.x - 1.f, c.y - radius - 3.f, 2.f, 4.f);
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
    g.setColour (on ? juce::Colours::black : juce::Colour (0xffb8bec9));
    g.setFont (makeFont (12.5f, juce::Font::bold));
    g.drawText (b.getButtonText(), b.getLocalBounds(), juce::Justification::centred);
}

//==============================================================================
// Arrastre propio con velocidad independiente por evento: al apretar o soltar SHIFT en pleno
// arrastre no hay saltos, porque cada movimiento se suma al valor ya alcanzado.
void FineSlider::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        if (onContextClick) onContextClick (e);        // clic derecho: menu del host, no uno propio
        return;
    }

    juce::Slider::mouseDown (e);                       // inicia el gesto de automatizacion
    dragProportion = valueToProportionOfLength (getValue());
    lastPos = e.position;
}

void FineSlider::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) return;

    const auto delta = e.position - lastPos;
    lastPos = e.position;

    const float speed = (e.mods.isShiftDown() && fineScale != nullptr) ? *fineScale : 1.f;
    dragProportion = juce::jlimit (0.0, 1.0, dragProportion + (double) ((delta.x - delta.y) / kDragPixelsFullRange * speed));

    // dragProportion no se redondea: en parametros con paso (NOTE) el movimiento fino se acumula hasta cruzar el siguiente paso
    setValue (proportionOfLengthToValue (dragProportion), juce::sendNotificationSync);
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
        case 2:  c = juce::Colour (0xff8a909c); break;                                       // MIDI ok, sin nota
        default: c = juce::Colour (0xff34e36b); glow = true; break;                          // nota activa
    }

    if (glow)
    {
        g.setColour (c.withAlpha (0.25f));
        g.fillEllipse (r.expanded (3.f));
    }

    if (filled)
    {
        g.setColour (c);
        g.fillEllipse (r);
    }
    else
    {
        g.setColour (c);
        g.drawEllipse (r, 1.5f);
    }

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

void GearButton::paintButton (juce::Graphics& g, bool highlighted, bool)
{
    auto r = getLocalBounds().toFloat().reduced (3.f);
    const auto col = getToggleState() ? kTeal : (highlighted ? kText : kDim);
    const auto c = r.getCentre();
    const float R = juce::jmin (r.getWidth(), r.getHeight()) * 0.5f;

    juce::Path teeth;
    teeth.addStar (c, 8, R * 0.78f, R, 0.f);
    g.setColour (col);
    g.fillPath (teeth);
    g.fillEllipse (c.x - R * 0.8f, c.y - R * 0.8f, R * 1.6f, R * 1.6f);
    g.setColour (kBg);
    g.fillEllipse (c.x - R * 0.32f, c.y - R * 0.32f, R * 0.64f, R * 0.64f);
}

//==============================================================================
AdvancedPanel::AdvancedPanel (juce::AudioProcessorValueTreeState& apvts, float initialFinePercent,
                              std::function<void (float)> onFinePercentChanged)
    : onFine (std::move (onFinePercentChanged))
{
    auto styleLabel = [this] (juce::Label& l, const juce::String& t)
    {
        l.setText (t, juce::dontSendNotification);
        l.setFont (makeFont (12.f, juce::Font::bold));
        l.setJustificationType (juce::Justification::left);
        addAndMakeVisible (l);
    };

    styleLabel (sensLabel, "SHIFT FINE SENSITIVITY  (% of normal knob speed)");
    styleLabel (qualityLabel, "INTERPOLATION QUALITY");

    // fader de sensibilidad SHIFT: 5% .. 100%, valor siempre visible a la derecha
    sensSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    sensSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
    sensSlider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)) + "%"; };
    sensSlider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue(); };
    sensSlider.setRange (5.0, 100.0, 1.0);
    sensSlider.setDoubleClickReturnValue (true, (double) kDefaultFinePercent);
    sensSlider.setValue ((double) initialFinePercent, juce::dontSendNotification);
    sensSlider.onValueChange = [this] { if (onFine) onFine ((float) sensSlider.getValue()); };
    addAndMakeVisible (sensSlider);

    // calidad de interpolacion: parametro real del motor DSP (75% .. 200%)
    qualitySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    qualitySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
    addAndMakeVisible (qualitySlider);
    qualityAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "quality", qualitySlider);
    qualitySlider.setDoubleClickReturnValue (true, 100.0);
    qualitySlider.onValueChange = [this] { updateQualityInfo(); };

    infoLabel.setFont (makeFont (12.f));
    infoLabel.setColour (juce::Label::textColourId, kDim);
    infoLabel.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (infoLabel);

    updateQualityInfo();
}

void AdvancedPanel::updateQualityInfo()
{
    const float q = (float) qualitySlider.getValue();
    infoLabel.setText ("Algorithm: " + CombDsp::qualityText (q)
                       + "\nInterpolation CPU: " + CombDsp::qualityCost (q)
                       + "   |   Added latency: 0 samples"
                       + "\n75% linear  |  100% Hermite (default)  |  101-200% windowed sinc 6-32 pts",
                       juce::dontSendNotification);
}

void AdvancedPanel::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xff181b21));
    g.fillRoundedRectangle (r, 10.f);
    g.setColour (juce::Colour (0xff5a6070));
    g.drawRoundedRectangle (r.reduced (0.5f), 10.f, 1.5f);
    g.setColour (kText);
    g.setFont (makeFont (13.f, juce::Font::bold));
    g.drawText ("ADVANCED SETTINGS", 14, 8, 240, 18, juce::Justification::left);
}

void AdvancedPanel::resized()
{
    auto in = getLocalBounds().reduced (14);
    in.removeFromTop (26);
    sensLabel.setBounds (in.removeFromTop (18));
    sensSlider.setBounds (in.removeFromTop (26));
    in.removeFromTop (10);
    qualityLabel.setBounds (in.removeFromTop (18));
    qualitySlider.setBounds (in.removeFromTop (26));
    in.removeFromTop (8);
    infoLabel.setBounds (in);
}

//==============================================================================
CombEditor::CombEditor (CombProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p)
{
    setLookAndFeel (&laf);

    // sensibilidad de SHIFT guardada en el estado del plugin (por defecto 25%)
    const float finePercent = juce::jlimit (5.f, 100.f,
        (float) (double) proc.apvts.state.getProperty ("fineSens", (double) kDefaultFinePercent));
    fineScale = finePercent * 0.01f;

    // ---- COMB ----
    setupKnob (noteK,     "note",     "NOTE",     kTeal);
    setupKnob (fineK,     "fine",     "FINE",     kTeal);
    setupKnob (glideK,    "glide",    "GLIDE",    kTeal);
    setupKnob (feedbackK, "feedback", "FEEDBACK", kTeal, true);
    setupKnob (mixK,      "mix",      "MIX",      kTeal);
    feedbackK.slider.setDoubleClickReturnValue (true, 0.0);   // doble clic = 0% (sin realimentacion)

    setupToggle (midiBtn, midiAtt, "midi", kTeal);

    // ---- LFO ----
    setupKnob (rateK,   "rate",   "RATE",   kOrange);
    setupKnob (depthK,  "depth",  "DEPTH",  kOrange);
    setupKnob (stereoK, "stereo", "STEREO", kOrange);

    // el mismo knob cambia de escala segun SYNC; el tooltip muestra la subdivision o los Hz reales
    rateK.tip = [this] { return CombDsp::rateText ((float) rateK.slider.getValue(), syncBtn.getToggleState()); };

    setupToggle (syncBtn, syncAtt, "sync", kOrange);
    setupToggle (retrigBtn, retrigAtt, "retrig", kOrange);
    setupToggle (gateBtn, gateAtt, "gate", kOrange);

    shapeBox.addItemList ({ "Sine", "Triangle" }, 1);
    addAndMakeVisible (shapeBox);
    shapeAtt = std::make_unique<ComboAtt> (proc.apvts, "shape", shapeBox);

    addAndMakeVisible (retrigLed);
    addAndMakeVisible (gateLed);

    // ---- engranaje + panel avanzado ----
    addAndMakeVisible (gearBtn);
    advanced = std::make_unique<AdvancedPanel> (proc.apvts, finePercent, [this] (float pct)
    {
        fineScale = pct * 0.01f;
        proc.apvts.state.setProperty ("fineSens", (double) pct, nullptr);
    });
    addChildComponent (*advanced);
    gearBtn.onClick = [this]
    {
        advanced->setVisible (gearBtn.getToggleState());
        if (gearBtn.getToggleState()) advanced->toFront (true);
    };

    addChildComponent (tip);

    setSize (840, 364);
    startTimerHz (30);
}

CombEditor::~CombEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void CombEditor::setupKnob (Knob& k, const juce::String& id, const juce::String& text,
                            juce::Colour accent, bool bipolar)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                  juce::MathConstants<float>::pi * 2.75f, true);
    k.slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    k.slider.getProperties().set ("bipolar", bipolar);
    k.slider.fineScale = &fineScale;
    addAndMakeVisible (k.slider);

    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (makeFont (12.f, juce::Font::bold));
    addAndMakeVisible (k.label);

    // SliderAttachment: valor + gestos de inicio/fin de cambio hacia el host (automatizacion)
    k.att = std::make_unique<SliderAtt> (proc.apvts, id, k.slider);

    if (auto* prm = proc.apvts.getParameter (id))
        k.slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));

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
    Knob* hot = nullptr;
    for (auto* k : knobs)
        if (k->slider.isMouseOverOrDragging()) { hot = k; break; }

    if (hot != nullptr)
    {
        tip.setText (hot->tip());
        const auto m = getMouseXYRelative();
        const int x = juce::jlimit (0, juce::jmax (0, getWidth() - tip.getWidth()), m.x - tip.getWidth() / 2);
        const int y = juce::jmin (getHeight() - tip.getHeight(), m.y + 24);   // debajo del cursor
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

void CombEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBg);

    g.setColour (kText);
    g.setFont (makeFont (22.f, juce::Font::bold));
    g.drawText ("COMBSYNCED", 56, 12, 300, 30, juce::Justification::left);
    g.setColour (kDim);
    g.setFont (makeFont (12.f));
    g.drawText ("tuned comb filter / ultra-short delay", 226, 18, 320, 20, juce::Justification::left);

    auto drawPanel = [&g] (juce::Rectangle<int> r, juce::Colour fill, juce::Colour accent, const juce::String& title)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r.toFloat(), 10.f);
        g.setColour (accent.withAlpha (0.55f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.f, 1.5f);
        g.setColour (accent);
        g.setFont (makeFont (13.f, juce::Font::bold));
        g.drawText (title, r.getX() + 14, r.getY() + 8, 200, 18, juce::Justification::left);
    };

    drawPanel (combPanel, kPanelComb, kTeal, "COMB");
    drawPanel (lfoPanel, kPanelLfo, kOrange, "LFO");
}

void CombEditor::resized()
{
    gearBtn.setBounds (16, 12, 30, 30);

    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (52);                    // cabecera
    combPanel = area.removeFromLeft (500);
    area.removeFromLeft (16);                   // espacio entre secciones
    lfoPanel = area;

    advanced->setBounds (16, 48, 470, 190);

    auto layoutRow = [] (juce::Rectangle<int> row, std::initializer_list<Knob*> ks)
    {
        const int w = row.getWidth() / (int) ks.size();
        for (auto* k : ks)
        {
            auto slot = row.removeFromLeft (w);
            k->label.setBounds (slot.removeFromBottom (20));
            k->slider.setBounds (slot.reduced (4));
        }
    };

    // COMB
    {
        auto in = combPanel.reduced (14);
        in.removeFromTop (26);
        layoutRow (in.removeFromTop (150), { &noteK, &fineK, &glideK, &feedbackK, &mixK });
        in.removeFromTop (10);
        midiBtn.setBounds (in.removeFromTop (30).removeFromLeft (120));
    }

    // LFO
    {
        auto in = lfoPanel.reduced (14);
        in.removeFromTop (26);
        layoutRow (in.removeFromTop (150), { &rateK, &depthK, &stereoK });
        in.removeFromTop (10);

        auto row2 = in.removeFromTop (30);
        syncBtn.setBounds (row2.removeFromLeft (80));
        row2.removeFromLeft (8);
        shapeBox.setBounds (row2.removeFromLeft (90));

        in.removeFromTop (6);
        auto row3 = in.removeFromTop (30);
        retrigBtn.setBounds (row3.removeFromLeft (70));
        row3.removeFromLeft (4);
        retrigLed.setBounds (row3.removeFromLeft (24));
        row3.removeFromLeft (16);
        gateBtn.setBounds (row3.removeFromLeft (60));
        row3.removeFromLeft (4);
        gateLed.setBounds (row3.removeFromLeft (24));
    }
}
