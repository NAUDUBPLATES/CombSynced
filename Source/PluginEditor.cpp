#include "PluginEditor.h"

using namespace Ui;

namespace
{
    const char* const kTabNames[4] = { "MASTER", "NOTE", "FEEDBACK", "FINE" };
    const int kMidiPattern[8] = { 1, 1, 0, 1, 1, 0, 1, 0 };    // 8 columnas que se repiten en cada mitad del compas

    juce::String noteName (float v)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int n = juce::roundToInt (v);
        return juce::String (names[((n % 12) + 12) % 12]) + juce::String ((int) std::floor ((float) n / 12.f) - 1);
    }

    void setupRotary (juce::Slider& s, juce::Colour accent, bool bipolar)
    {
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        s.setColour (juce::Slider::rotarySliderFillColourId, accent);
        s.getProperties().set ("bipolar", bipolar);
    }

    juce::String signedPct (double v) { const int p = juce::roundToInt (v); return (p > 0 ? "+" : "") + juce::String (p) + "%"; }

    const char* const kIorExplain[3] = {
        "A - Pendiente adaptativa: compara la envolvente rapida con una lenta y dispara cuando la senal sube de golpe por encima de un umbral que aprende de los ataques anteriores.",
        "B - Bandas: analiza 4 bandas de frecuencia y dispara cuando al menos dos suben a la vez respecto de su propio fondo. Mas robusto frente a cambios de timbre.",
        "C - Hibrido (recomendado): combina la pendiente temprana de A con la confirmacion de al menos dos bandas de B."
    };
}

//==============================================================================
CombEditor::CombEditor (CombProcessor& p)
    : juce::AudioProcessorEditor (&p), proc (p), lfoEditor (p)
{
    setLookAndFeel (&laf);
    setSize (1120, 840);

    // ---- COMB: parametros globales (attachments) ----
    initKnob (noteK, "NOTE", teal, false, false);
    noteK.pid = "note";
    noteAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "note", noteK.s);
    noteK.s.setDoubleClickReturnValue (true, 57.0);

    initKnob (fbK, "FEEDBACK", teal, false, false);
    fbK.pid = "fbamt";
    fbAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "fbamt", fbK.s);
    fbK.s.setDoubleClickReturnValue (true, 70.0);

    initKnob (fineK, "FINE", teal, true, true);
    fineK.pid = "fine";
    fineAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "fine", fineK.s);
    fineK.s.setDoubleClickReturnValue (true, 0.0);

    initKnob (glideK, "GLIDE", teal, false, false);
    glideK.pid = "glide";
    glideAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "glide", glideK.s);
    glideK.s.setRange (0.0, CombDsp::rateMax, 0.0);

    fbNegBtn.setButtonText ("-");
    fbPosBtn.setButtonText ("+");
    fbNegBtn.onClick = [this] { setChoice ("fbpol", 0); refresh(); };
    fbPosBtn.onClick = [this] { setChoice ("fbpol", 1); refresh(); };
    addAndMakeVisible (fbNegBtn);
    addAndMakeVisible (fbPosBtn);

    initToggle (glideSyncT, "SYNC", teal, -1);
    glideSyncT.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "glidesync", glideSyncT.b);
    initToggle (midiT, "MIDI TRACK", teal, -1);
    midiT.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "midi", midiT.b);
    initToggle (ledSimT, "LED SIM", orange, -1);
    ledSimT.att = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "ledsim", ledSimT.b);

    // ---- LFO: parametros de la pestana activa (secuenciables) ----
    initKnob (rateK, "RATE", orange, false, false);     bindSeq (rateK, Seq::sRate);
    initKnob (depthK, "DEPTH", orange, true, true);     bindSeq (depthK, Seq::sDepth);
    initKnob (phaseK, "PHASE", orange, false, false);   bindSeq (phaseK, Seq::sPhase);
    initKnob (stereoK, "STEREO", orange, false, false); bindSeq (stereoK, Seq::sStereo);

    initToggle (syncT, "SYNC", orange, Seq::sSync);
    initToggle (retrigT, "RETRIG", orange, Seq::sRetrig);
    initToggle (gateT, "GATE", orange, Seq::sGate);
    initToggle (iorT, "IOR", orange, Seq::sIor);
    // RETRIG MIDI e IOR son excluyentes: encender uno apaga el otro
    retrigT.b.onClick = [this]
    {
        const int bar = proc.seq.editBar; const bool on = retrigT.b.getToggleState();
        proc.setLfoValueGestured (bar, tab, Seq::sRetrig, on ? 1.f : 0.f);
        if (on) proc.setLfoValueGestured (bar, tab, Seq::sIor, 0.f);
        refresh();
    };
    iorT.b.onClick = [this]
    {
        const int bar = proc.seq.editBar; const bool on = iorT.b.getToggleState();
        proc.setLfoValueGestured (bar, tab, Seq::sIor, on ? 1.f : 0.f);
        if (on) proc.setLfoValueGestured (bar, tab, Seq::sRetrig, 0.f);
        refresh();
    };

    shapeBox.addItemList ({ "Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Custom" }, 1);
    shapeBox.onChange = [this]
    {
        proc.setLfoValueGestured (proc.seq.editBar, tab, Seq::sShape, (float) (shapeBox.getSelectedId() - 1));
        refresh();
    };
    addAndMakeVisible (shapeBox);

    // ---- pestanas ----
    for (int i = 0; i < 4; ++i)
    {
        tabBtn[i].setButtonText (kTabNames[i]);
        tabBtn[i].setClickingTogglesState (true);
        tabBtn[i].onClick = [this, i] { tab = i; updateTabs(); refresh(); };
        addAndMakeVisible (tabBtn[i]);
    }
    updateTabs();

    // ---- ruteo del MASTER: tres barras de rango independientes ----
    for (int r = 0; r < 3; ++r)
    {
        const int base = Seq::sR0On + 3 * r;
        initToggle (modOnT[(size_t) r], kTabNames[r + 1], orange, base);
        auto& rb = route[r];
        if (r == 0) { rb.lo = -9.f; rb.hi = 9.f; rb.centre = 0.f; rb.step = 1.f;
                      rb.labelFn = [] (float v) { return juce::String (juce::roundToInt (v)) + " st"; }; }
        else        { rb.lo = 0.f; rb.hi = 100.f; rb.centre = 50.f; rb.step = 1.f;
                      rb.labelFn = [] (float v) { return juce::String (juce::roundToInt (v)) + "%"; }; }
        rb.onGestureStart = [this, base] { proc.beginSlotGesture (proc.seq.editBar, 0, base + 1); proc.beginSlotGesture (proc.seq.editBar, 0, base + 2); };
        rb.onGestureEnd   = [this, base] { proc.endSlotGesture (proc.seq.editBar, 0, base + 1); proc.endSlotGesture (proc.seq.editBar, 0, base + 2); };
        rb.onChange = [this, base] (float mn, float mx)
        {
            proc.setLfoValue (proc.seq.editBar, 0, base + 1, mn);
            proc.setLfoValue (proc.seq.editBar, 0, base + 2, mx);
        };
        addAndMakeVisible (rb);
    }
    nlimBox.addItemList ({ "NOTE range +/-3 st", "NOTE range +/-7 st", "NOTE range +/-9 st" }, 1);
    nlimBox.onChange = [this] { proc.setLfoValueGestured (proc.seq.editBar, 0, Seq::sNoteLimit, (float) (nlimBox.getSelectedId() - 1)); refresh(); };
    addAndMakeVisible (nlimBox);

    // ---- IOR: modelo y lookahead (globales) ----
    iorModelBox.addItemList ({ "Model A", "Model B", "Model C" }, 1);
    iorModelAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "iormodel", iorModelBox);
    iorModelBox.onChange = [this] { refresh(); };
    addAndMakeVisible (iorModelBox);
    iorLookBox.addItemList ({ "Lookahead 0 ms", "Lookahead 1 ms", "Lookahead 2 ms", "Lookahead 5 ms" }, 1);
    iorLookAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "iorlook", iorLookBox);
    addAndMakeVisible (iorLookBox);
    iorExplain.setFont (font (12.f));
    iorExplain.setColour (juce::Label::textColourId, dim);
    iorExplain.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (iorExplain);

    // ---- BAR SEQUENCER ----
    for (int k = 0; k < 4; ++k)
    {
        cellBtn[k].onClick = [this, k]
        {
            proc.seq.editBar = proc.seq.viewPage * 4 + k;
            proc.seq.follow = false;
            followBtn.setToggleState (false, juce::dontSendNotification);
            applyAndRefresh();
        };
        addAndMakeVisible (cellBtn[k]);
    }
    prevBtn.setButtonText ("<");
    nextBtn.setButtonText (">");
    plusBtn.setButtonText ("+");
    prevBtn.onClick = [this] { if (proc.seq.viewPage > 0) { --proc.seq.viewPage; applyAndRefresh(); } };
    nextBtn.onClick = [this] { if (proc.seq.viewPage < proc.seq.maxBars / 4 - 1) { ++proc.seq.viewPage; applyAndRefresh(); } };
    plusBtn.onClick = [this]
    {
        proc.seq.maxBars = proc.seq.maxBars == 16 ? 32 : 16;
        proc.seq.viewPage = juce::jmin (proc.seq.viewPage, proc.seq.maxBars / 4 - 1);
        applyAndRefresh();
    };
    copyBtn.setButtonText ("COPY");
    pasteBtn.setButtonText ("PASTE");
    copyBtn.onClick = [this] { clip = proc.makeClip (proc.seq.editBar); };
    pasteBtn.onClick = [this] { if (clip.valid) { proc.pasteClip (proc.seq.editBar, clip); refresh(); } };
    addAndMakeVisible (prevBtn); addAndMakeVisible (nextBtn); addAndMakeVisible (plusBtn);
    addAndMakeVisible (copyBtn); addAndMakeVisible (pasteBtn);

    mirrorBox.addItemList ({ "Mirror OFF", "MIRROR", "REVERSE" }, 1);
    mirrorBox.onChange = [this] { proc.seq.mirrorMode = mirrorBox.getSelectedId() - 1; applyAndRefresh(); };
    addAndMakeVisible (mirrorBox);

    twoFourBtn.setButtonText ("2/4");
    twoFourBtn.setClickingTogglesState (true);
    twoFourBtn.onClick = [this] { proc.seq.beatsPerBar = twoFourBtn.getToggleState() ? 2 : 4; applyAndRefresh(); };
    addAndMakeVisible (twoFourBtn);

    followBtn.setButtonText ("FOLLOW");
    followBtn.setClickingTogglesState (true);
    followBtn.setToggleState (proc.seq.follow, juce::dontSendNotification);
    followBtn.onClick = [this] { proc.seq.follow = followBtn.getToggleState(); applyAndRefresh(); };
    addAndMakeVisible (followBtn);
    barLabel.setFont (font (12.f, juce::Font::bold));
    barLabel.setColour (juce::Label::textColourId, text);
    addAndMakeVisible (barLabel);

    // ---- LFO: forma, LEDs y editor ----
    addAndMakeVisible (syncT.b); addAndMakeVisible (retrigT.b); addAndMakeVisible (gateT.b); addAndMakeVisible (iorT.b);
    addAndMakeVisible (glideSyncT.b); addAndMakeVisible (midiT.b); addAndMakeVisible (ledSimT.b);
    addAndMakeVisible (midiLed); addAndMakeVisible (retrigLed); addAndMakeVisible (gateLed);
    addAndMakeVisible (lfoEditor);

    addAndMakeVisible (noteK.s); addAndMakeVisible (noteK.lab);
    addAndMakeVisible (fbK.s);   addAndMakeVisible (fbK.lab);
    addAndMakeVisible (fineK.s); addAndMakeVisible (fineK.lab);
    addAndMakeVisible (glideK.s); addAndMakeVisible (glideK.lab);
    addAndMakeVisible (rateK.s); addAndMakeVisible (rateK.lab);
    addAndMakeVisible (depthK.s); addAndMakeVisible (depthK.lab);
    addAndMakeVisible (phaseK.s); addAndMakeVisible (phaseK.lab);
    addAndMakeVisible (stereoK.s); addAndMakeVisible (stereoK.lab);
    addChildComponent (tip);

    refresh();
    startTimerHz (30);
}

CombEditor::~CombEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

//==============================================================================
void CombEditor::initKnob (Kn& k, const juce::String& text, juce::Colour accent, bool bipolar, bool snap)
{
    setupRotary (k.s, accent, bipolar);
    k.s.fineScale = &fineScale;                 // SHIFT: ultrapreciso
    k.s.snapToCenter = snap;
    if (bipolar) k.s.setDoubleClickReturnValue (true, 0.0);
    k.s.onContextClick = [this, &k] (const juce::MouseEvent& e) { showHostMenu (paramIdOf (k), e); };
    k.s.onAltClick = [this, &k]
    {
        if (k.slot >= 0 && proc.seq.editBar != 0) { proc.clearLfoOverride (proc.seq.editBar, tab, k.slot); refresh(); }
    };
    k.lab.setText (text, juce::dontSendNotification);
    k.lab.setJustificationType (juce::Justification::centred);
    k.lab.setFont (font (12.f, juce::Font::bold));
    k.lab.setColour (juce::Label::textColourId, juce::Colour (0xffb8bec9));
}

void CombEditor::bindSeq (Kn& k, int slot)
{
    k.slot = slot;
    float lo, hi, st, def;
    CombDsp::slotRange (slot, lo, hi, st, def);
    k.s.setRange ((double) lo, (double) hi, st > 0.f ? (double) st : 0.0);
    k.s.setDoubleClickReturnValue (true, (double) def);
    k.s.onValueChange = [this, &k] { proc.setLfoValue (proc.seq.editBar, tab, k.slot, (float) k.s.getValue()); };
    k.s.onDragStart = [this, &k] { proc.beginSlotGesture (proc.seq.editBar, tab, k.slot); };
    k.s.onDragEnd = [this, &k] { proc.endSlotGesture (proc.seq.editBar, tab, k.slot); };
}

void CombEditor::initToggle (Tg& t, const juce::String& text, juce::Colour accent, int slot)
{
    t.slot = slot;
    t.b.setButtonText (text);
    t.b.setClickingTogglesState (true);
    t.b.setColour (juce::ToggleButton::tickColourId, accent);
    t.b.onClick = [this, &t]
    {
        if (t.slot >= 0) { proc.setLfoValueGestured (proc.seq.editBar, tab, t.slot, t.b.getToggleState() ? 1.f : 0.f); refresh(); }
    };
}

void CombEditor::placeKnob (Kn& k, int x, int y, int size)
{
    k.s.setBounds (x, y, size, size);
    k.lab.setBounds (x - 10, y + size + 2, size + 20, 18);
}

juce::String CombEditor::paramIdOf (const Kn& k) const
{
    return k.slot >= 0 ? "l" + juce::String (tab) + "_" + juce::String (Seq::slotId (k.slot)) : k.pid;
}

void CombEditor::showHostMenu (const juce::String& id, const juce::MouseEvent& e)
{
    if (auto* ctx = getHostContext())
        if (auto* prm = proc.apvts.getParameter (id))
            if (auto menu = ctx->getContextMenuForParameter (prm))
                menu->showNativeMenu (e.getEventRelativeTo (this).getPosition());
}

void CombEditor::setChoice (const char* id, int idx)
{
    if (auto* p = proc.apvts.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) idx));
        p->endChangeGesture();
    }
}

bool CombEditor::seqSync() const
{
    return proc.getLfoValue (proc.seq.editBar, tab, Seq::sSync) > 0.5f;
}

juce::String CombEditor::tipText (const Kn& k) const
{
    const int bar = proc.seq.editBar;
    const float v = (float) k.s.getValue();
    if (&k == &noteK)   return noteName (v);
    if (&k == &fbK)     return juce::roundToInt (v) == 0 ? "0%" : juce::String (juce::roundToInt (v)) + "%";
    if (&k == &fineK)   return juce::String (v, 1) + " ct";
    if (&k == &glideK)  return CombDsp::glideText (v, glideSyncT.b.getToggleState());
    if (&k == &rateK)   return CombDsp::rateText (v, seqSync());
    if (&k == &depthK)  return signedPct (v) + "  (NOTE " + juce::String (v * 0.12f, 1) + " st)";
    if (&k == &phaseK)  return juce::String (juce::roundToInt (v)) + " deg";
    if (&k == &stereoK) return juce::String (juce::roundToInt (v * 360.f)) + " deg";
    (void) bar;
    return {};
}

void CombEditor::updateTabs()
{
    for (int i = 0; i < 4; ++i) tabBtn[i].setToggleState (i == tab, juce::dontSendNotification);
    const bool master = tab == 0;
    for (int r = 0; r < 3; ++r) { route[r].setVisible (master); modOnT[(size_t) r].b.setVisible (master); }
    nlimBox.setVisible (master);
    resized();
}

//==============================================================================
void CombEditor::refresh()
{
    const int bar = proc.seq.editBar;
    lfoEditor.setTarget (bar, tab);

    // knobs secuenciables: siguen el valor efectivo del compas (sin pisar el arrastre del usuario)
    for (auto* k : { &rateK, &depthK, &phaseK, &stereoK })
        if (k->slot >= 0)
        {
            if (! k->s.isMouseButtonDown()) k->s.setValue (proc.getLfoValue (bar, tab, k->slot), juce::dontSendNotification);
            k->s.getProperties().set ("overridden", proc.isLfoOverridden (bar, tab, k->slot));
        }

    for (auto* t : { &syncT, &retrigT, &gateT, &iorT })
        t->b.setToggleState (proc.getLfoValue (bar, tab, t->slot) > 0.5f, juce::dontSendNotification);
    shapeBox.setSelectedId (juce::roundToInt (proc.getLfoValue (bar, tab, Seq::sShape)) + 1, juce::dontSendNotification);

    // marcadores de modulacion real (valor que aplica el DSP en el instante)
    const float mN = (float) proc.uiModNote.load(), mF = (float) proc.uiModFb.load() * 100.f, mI = (float) proc.uiModFine.load();
    auto mark = [] (Kn& k, double eff, double lo, double hi, bool active)
    {
        k.s.getProperties().set ("modPos", active ? (eff - lo) / (hi - lo) : -1.0);
        k.s.repaint();
    };
    const float noteBase = proc.apvts.getRawParameterValue ("note")->load();
    const float fbBase = proc.apvts.getRawParameterValue ("fbamt")->load();
    const float fineBase = proc.apvts.getRawParameterValue ("fine")->load();
    mark (noteK, noteBase + mN, 12.0, 108.0, std::abs (mN) > 0.01f);
    mark (fbK, fbBase + mF, 0.0, 100.0, std::abs (mF) > 0.05f);
    mark (fineK, fineBase + mI, -100.0, 100.0, std::abs (mI) > 0.05f);

    // ruteo MASTER
    for (int r = 0; r < 3; ++r)
    {
        const int base = Seq::sR0On + 3 * r;
        modOnT[(size_t) r].b.setToggleState (proc.getLfoValue (bar, 0, base) > 0.5f, juce::dontSendNotification);
        if (! route[r].isMouseButtonDown())
            route[r].setValues (proc.getLfoValue (bar, 0, base + 1), proc.getLfoValue (bar, 0, base + 2));
    }
    nlimBox.setSelectedId (juce::roundToInt (proc.getLfoValue (bar, 0, Seq::sNoteLimit)) + 1, juce::dontSendNotification);

    // feedback: polaridad (global)
    const bool pos = proc.apvts.getRawParameterValue ("fbpol")->load() > 0.5f;
    fbNegBtn.setColour (juce::TextButton::buttonColourId, pos ? juce::Colour (0xff2a2e36) : orange);
    fbPosBtn.setColour (juce::TextButton::buttonColourId, pos ? orange : juce::Colour (0xff2a2e36));

    // IOR: explicacion del modelo elegido
    const int mi = iorModelBox.getSelectedItemIndex();
    if (mi != lastIorIdx && mi >= 0 && mi < 3) { lastIorIdx = mi; iorExplain.setText (kIorExplain[mi], juce::dontSendNotification); }

    // BAR SEQUENCER
    const int pages = juce::jmax (1, proc.seq.maxBars / 4);
    const int playing = proc.uiPlayBar.load();
    for (int k = 0; k < 4; ++k)
    {
        const int idx = proc.seq.viewPage * 4 + k;
        const bool vis = idx < proc.seq.maxBars;
        cellBtn[k].setVisible (vis);
        cellBtn[k].setButtonText (juce::String (idx + 1));
        juce::Colour c = juce::Colour (0xff2a2e36);
        if (idx == proc.seq.editBar) c = orange;
        else if (idx == playing && proc.uiRunning.load() != 0) c = juce::Colour (0xff1f6b3a);
        cellBtn[k].setColour (juce::TextButton::buttonColourId, c);
        cellBtn[k].setColour (juce::TextButton::textColourOffId, idx == proc.seq.editBar ? juce::Colours::black : text);
    }
    prevBtn.setEnabled (proc.seq.viewPage > 0);
    nextBtn.setEnabled (proc.seq.viewPage < pages - 1);
    plusBtn.setButtonText (proc.seq.maxBars == 16 ? "+" : "-");
    mirrorBox.setSelectedId (proc.seq.mirrorMode + 1, juce::dontSendNotification);
    twoFourBtn.setToggleState (proc.seq.beatsPerBar == 2, juce::dontSendNotification);
    followBtn.setToggleState (proc.seq.follow, juce::dontSendNotification);
    pasteBtn.setEnabled (clip.valid);
    barLabel.setText ("edit: bar " + juce::String (bar + 1) + "   playing: bar " + juce::String (playing + 1)
                          + "   loop: " + juce::String (proc.seq.loopBars()) + " bars",
                      juce::dontSendNotification);

    // LEDs
    const int ms = proc.midiLedState.load();
    if (ms == 0)
    {
        if (ledSimT.b.getToggleState())
        {
            int step = (int) std::floor (proc.uiSongPos.load() * 4.0) % 8;
            if (step < 0) step += 8;
            midiLed.setState (kMidiPattern[step] ? 4 : 5);
        }
        else midiLed.setState (0);
    }
    else midiLed.setState (ms == 2 ? 3 : 2);
    retrigLed.setState (proc.retrigLed[(size_t) tab].load());
    gateLed.setState (proc.gateLed[(size_t) tab].load());
}

void CombEditor::timerCallback()
{
    refresh();

    Kn* hot = nullptr;
    for (auto* k : tipKnobs) if (k->s.isMouseOverOrDragging()) { hot = k; break; }
    if (hot != nullptr)
    {
        tip.setText (tipText (*hot));
        const auto b = hot->s.getBounds();
        const int x = juce::jlimit (0, juce::jmax (0, getWidth() - tip.getWidth()), b.getCentreX() - tip.getWidth() / 2);
        tip.setTopLeftPosition (x, hot->lab.getBottom() + 2);
        tip.setVisible (true);
        tip.toFront (false);
    }
    else tip.setVisible (false);
}

//==============================================================================
void CombEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (text);
    g.setFont (font (22.f, juce::Font::bold));
    g.drawText ("COMBSYNCED", 16, 8, 240, 30, juce::Justification::left);
    g.setColour (dim);
    g.setFont (font (12.f));
    g.drawText ("tuned comb filter / ultra-short delay", 250, 14, 300, 20, juce::Justification::left);

    auto panel = [&g] (juce::Rectangle<int> r, juce::Colour fill, juce::Colour acc, const juce::String& title)
    {
        g.setColour (fill);
        g.fillRoundedRectangle (r.toFloat(), 10.f);
        g.setColour (acc.withAlpha (0.55f));
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 10.f, 1.5f);
        if (title.isNotEmpty())
        {
            g.setColour (acc);
            g.setFont (font (13.f, juce::Font::bold));
            g.drawText (title, r.getX() + 14, r.getY() + 8, 300, 18, juce::Justification::left);
        }
    };
    panel (combR, panelComb, teal, "COMB");
    panel (lfoR, panelLfo, orange, "");
    panel (seqR, panelLfo, orange, "");
    panel (iorR, panelComb, teal, "INTELLIGENT ONSET RETRIGGER (IOR)");
    if (tab == 0) panel (routeR, panelLfo, orange, "LFO MODULATION ROUTING (MASTER)");

    g.setColour (dim);
    g.setFont (font (11.f, juce::Font::bold));
    g.drawText ("MIDI", 420, 120, 46, 16, juce::Justification::right);
    g.drawText ("GLIDE / MIDI", 130, 96, 1, 1, juce::Justification::left);
}

void CombEditor::resized()
{
    combR = { 16, 112, 520, 300 };
    lfoR  = { 552, 112, 552, 520 };
    seqR  = { 16, 52, 1088, 52 };
    iorR  = { 16, 424, 520, 120 };
    routeR = { 16, 556, 520, 260 };

    ledSimT.b.setBounds (960, 12, 130, 26);

    // BAR SEQUENCER
    prevBtn.setBounds (30, 62, 30, 32);
    for (int k = 0; k < 4; ++k) cellBtn[k].setBounds (64 + k * 50, 62, 46, 32);
    nextBtn.setBounds (268, 62, 30, 32);
    plusBtn.setBounds (306, 62, 30, 32);
    copyBtn.setBounds (350, 62, 64, 32);
    pasteBtn.setBounds (420, 62, 64, 32);
    mirrorBox.setBounds (500, 66, 120, 26);
    twoFourBtn.setBounds (640, 66, 56, 26);
    followBtn.setBounds (704, 66, 90, 26);
    barLabel.setBounds (810, 62, 290, 32);

    // COMB
    fbNegBtn.setBounds (218, 120, 46, 24);
    fbPosBtn.setBounds (268, 120, 46, 24);
    midiLed.setBounds (470, 120, 16, 16);
    placeKnob (noteK, 30, 150, 110);
    placeKnob (fbK, 190, 150, 110);
    placeKnob (fineK, 350, 150, 110);
    placeKnob (glideK, 30, 296, 72);
    glideSyncT.b.setBounds (130, 318, 80, 26);
    midiT.b.setBounds (220, 318, 120, 26);

    // IOR
    iorModelBox.setBounds (30, 452, 300, 26);
    iorLookBox.setBounds (350, 452, 170, 26);
    iorExplain.setBounds (30, 484, 490, 52);

    // LFO
    for (int i = 0; i < 4; ++i) tabBtn[i].setBounds (564 + i * 134, 124, 128, 26);
    placeKnob (rateK, 564, 160, 104);
    placeKnob (depthK, 684, 160, 104);
    placeKnob (phaseK, 804, 160, 104);
    placeKnob (stereoK, 924, 160, 104);
    shapeBox.setBounds (564, 300, 120, 26);
    syncT.b.setBounds (696, 300, 70, 26);
    retrigT.b.setBounds (776, 300, 88, 26);
    retrigLed.setBounds (868, 305, 16, 16);
    gateT.b.setBounds (900, 300, 70, 26);
    gateLed.setBounds (974, 305, 16, 16);
    iorT.b.setBounds (1000, 300, 60, 26);
    lfoEditor.setBounds (564, 336, 528, 280);

    // ROUTING (MASTER)
    for (int r = 0; r < 3; ++r)
    {
        const int y = routeR.getY() + 34 + r * 66;
        modOnT[(size_t) r].b.setBounds (routeR.getX() + 14, y + 14, 100, 24);
        route[r].setBounds (routeR.getX() + 124, y, 380, 56);
    }
    nlimBox.setBounds (routeR.getX() + 14, routeR.getBottom() - 34, 200, 26);
}
