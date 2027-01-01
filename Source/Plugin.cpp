#include <juce_audio_utils/juce_audio_utils.h>
#include <BinaryData.h>

using namespace juce;
using APVTS = AudioProcessorValueTreeState;

static APVTS::ParameterLayout makeLayout()
{
    APVTS::ParameterLayout p;
    auto knob = [&] (const char* id, const char* name, float lo, float hi, float def,
                     float mid, const char* unit)
    {
        NormalisableRange<float> r (lo, hi, 0.1f);
        if (mid != 0) r.setSkewForCentre (mid);
        p.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, r, def,
               AudioParameterFloatAttributes().withLabel (unit)));
    };
    auto toggle = [&] (const char* id, const char* name)
    {
        p.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, false));
    };

    knob ("thresh",  "Threshold",  -40, 0,    -18, 0,   "dB");
    knob ("ratio",   "Ratio",        1, 20,     4, 5,   ":1");
    knob ("attack",  "Attack",    0.1f, 200,   10, 15,  "ms");
    knob ("release", "Release",     50, 3000, 200, 400, "ms");
    knob ("output",  "Output",     -20, 20,     0, 0,   "dB");
    knob ("gate",    "Gate",       -80, 0,    -80, 0,   "dB");
    knob ("depth",   "Depth",        0, 100,  100, 0,   "%");
    knob ("grit",    "Grit",         0, 100,   20, 0,   "%");
    knob ("mix",     "Mix",          0, 100,  100, 0,   "%");
    toggle ("rms",     "RMS");
    toggle ("soft",    "Soft knee");
    toggle ("auto",    "Auto release");
    toggle ("makeup",  "Auto makeup");
    toggle ("clip",    "Soft clip");
    toggle ("limit",   "Limiter");
    toggle ("ext",     "Ext sidechain");
    return p;
}

class GlossProcessor : public AudioProcessor
{
public:
    GlossProcessor() : AudioProcessor (BusesProperties()
        .withInput  ("Input",     AudioChannelSet::stereo(), true)
        .withOutput ("Output",    AudioChannelSet::stereo(), true)
        .withInput  ("Sidechain", AudioChannelSet::stereo(), false)) {}

    APVTS params { *this, nullptr, "state", makeLayout() };
    std::atomic<float> reduction { 0.0f };

    bool isBusesLayoutSupported (const BusesLayout& l) const override
    {
        auto main = l.getMainOutputChannelSet();
        if (main != l.getMainInputChannelSet()) return false;
        if (main != AudioChannelSet::mono() && main != AudioChannelSet::stereo()) return false;
        return l.getChannelSet (true, 1).size() <= 2;
    }

    void prepareToPlay (double sr, int) override
    {
        rate = sr;
        meanSquare = fast = slow = gateLevel = 0.0f;
        gateGain = 1.0f;
    }
    void releaseResources() override {}

    void processBlock (AudioBuffer<float>& buffer, MidiBuffer&) override
    {
        ScopedNoDenormals noDenormals;
        auto val = [this] (const char* id) { return params.getRawParameterValue (id)->load(); };
        auto on  = [&] (const char* id) { return val (id) > 0.5f; };
        auto coef = [this] (float ms) { return std::exp (-1.0f / (float) (0.001 * ms * rate)); };

        auto main = getBusBuffer (buffer, true, 0);
        auto side = getBusBuffer (buffer, true, 1);
        auto& key = (on ("ext") && side.getNumChannels() > 0) ? side : main;

        const float thr = val ("thresh"), gateThr = val ("gate");
        const float slope = on ("limit") ? 1.0f : 1.0f - 1.0f / val ("ratio");
        const float knee = on ("soft") ? 10.0f : 0.0f;
        const float att = coef (val ("attack")), rel = coef (val ("release"));
        const float slowAtt = coef (200.0f), slowRel = coef (1500.0f);
        const float rmsC = coef (10.0f), gateRel = coef (100.0f), gateAtt = coef (1.0f);
        const float depth = val ("depth") / 100, grit = val ("grit") / 100, mix = val ("mix") / 100;
        const float makeup = on ("makeup") ? -thr * slope * 0.5f * depth : 0.0f;
        const float gain = Decibels::decibelsToGain (val ("output") + makeup);
        const bool rms = on ("rms"), autoRel = on ("auto"), clip = on ("clip");
        float peakReduction = 0.0f;

        for (int i = 0; i < main.getNumSamples(); ++i)
        {
            float peak = 0.0f;
            for (int c = 0; c < key.getNumChannels(); ++c)
                peak = jmax (peak, std::abs (key.getSample (c, i)));

            meanSquare = rmsC * meanSquare + (1 - rmsC) * peak * peak;
            const float level = Decibels::gainToDecibels (rms ? std::sqrt (meanSquare) : peak, -100.0f);

            // Gain computer (dB of reduction wanted)
            const float over = level - thr;
            float want = 0.0f;
            if (knee > 0 && std::abs (over) < knee / 2)
                want = slope * square (over + knee / 2) / (2 * knee);
            else if (over > 0)
                want = slope * over;

            fast = want + (want > fast ? att : rel) * (fast - want);
            slow = want + (want > slow ? slowAtt : slowRel) * (slow - want);
            const float gr = (autoRel ? jmax (fast, slow) : fast) * depth;
            peakReduction = jmax (peakReduction, gr);

            // Gate, keyed from the main input
            float inPeak = 0.0f;
            for (int c = 0; c < main.getNumChannels(); ++c)
                inPeak = jmax (inPeak, std::abs (main.getSample (c, i)));
            gateLevel = jmax (inPeak, gateLevel * gateRel);
            const bool open = gateThr <= -80 || Decibels::gainToDecibels (gateLevel, -100.0f) > gateThr;
            const float target = open ? 1.0f : 0.0f;
            gateGain = target + (open ? gateAtt : gateRel) * (gateGain - target);

            const float g = Decibels::decibelsToGain (-gr) * gateGain;

            for (int c = 0; c < main.getNumChannels(); ++c)
            {
                const float dry = main.getSample (c, i);
                float wet = dry * g;
                // Asymmetric saturation for some cheap-box dirt
                const float dirty = std::tanh (1.5f * wet + 0.15f) - std::tanh (0.15f);
                wet += grit * (dirty / 1.5f - wet);
                wet *= gain;
                float out = dry + mix * (wet - dry);
                if (clip && std::abs (out) > 0.8f)
                    out = std::copysign (0.8f + 0.2f * std::tanh ((std::abs (out) - 0.8f) / 0.2f), out);
                main.setSample (c, i, out);
            }
        }
        reduction.store (peakReduction);
    }

    AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const String getName() const override { return "Gloss Comp"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const String getProgramName (int) override { return {}; }
    void changeProgramName (int, const String&) override {}

    void getStateInformation (MemoryBlock& d) override
    {
        if (auto xml = params.copyState().createXml()) copyXmlToBinary (*xml, d);
    }
    void setStateInformation (const void* data, int size) override
    {
        if (auto xml = getXmlFromBinary (data, size))
            params.replaceState (ValueTree::fromXml (*xml));
    }

private:
    double rate = 44100;
    float meanSquare = 0, fast = 0, slow = 0, gateLevel = 0, gateGain = 1;
};

// ---------------- Y2K look: brushed silver, aqua gel, blue LCD ----------------
static const Colour ink (0xff1d2b45), aqua (0xff2aa8ff), lcd (0xff0a2a5e), ice (0xffbff4ff);

static void gel (Graphics& g, Rectangle<float> r, Colour c, float corner)
{
    g.setGradientFill ({ c.darker (0.25f), 0, r.getY(), c.brighter (0.5f), 0, r.getBottom(), false });
    g.fillRoundedRectangle (r, corner);
    g.setGradientFill ({ Colours::white.withAlpha (0.85f), 0, r.getY(),
                         Colours::white.withAlpha (0.1f), 0, r.getCentreY(), false });
    g.fillRoundedRectangle (r.reduced (3, 2).withHeight (r.getHeight() * 0.45f), corner * 0.7f);
    g.setColour (ink.withAlpha (0.45f));
    g.drawRoundedRectangle (r, corner, 1.0f);
}

struct GlossLook : LookAndFeel_V4
{
    GlossLook()
    {
        setColour (Slider::textBoxTextColourId, ink);
        setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        setColour (Label::textColourId, ink);
    }

    void drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                           float start, float end, Slider&) override
    {
        auto area = Rectangle<int> (x, y, w, h).toFloat();
        const float d = jmin (area.getWidth(), area.getHeight()) - 6;
        auto c = area.getCentre();
        const float angle = start + pos * (end - start);

        Path arc;
        arc.addCentredArc (c.x, c.y, d / 2, d / 2, 0, start, angle, true);
        g.setColour (aqua);
        g.strokePath (arc, PathStrokeType (3.5f, PathStrokeType::curved, PathStrokeType::rounded));

        auto cap = Rectangle<float> (d - 12, d - 12).withCentre (c);
        g.setGradientFill ({ Colours::white, cap.getX(), cap.getY(),
                             Colour (0xff8793a8), cap.getRight(), cap.getBottom(), false });
        g.fillEllipse (cap);
        g.setColour (ink.withAlpha (0.5f));
        g.drawEllipse (cap, 1.0f);
        g.setColour (lcd);
        g.drawLine ({ c.getPointOnCircumference (cap.getWidth() * 0.18f, angle),
                      c.getPointOnCircumference (cap.getWidth() * 0.44f, angle) }, 3.0f);
    }

    void drawToggleButton (Graphics& g, ToggleButton& b, bool over, bool) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (2);
        auto base = b.getToggleState() ? aqua : Colour (0xffcfd6e2);
        gel (g, r, over ? base.brighter (0.15f) : base, r.getHeight() / 2);
        g.setColour (ink);
        g.setFont (13.0f);
        g.drawFittedText (b.getButtonText(), b.getLocalBounds(), Justification::centred, 1);
        if (b.hasKeyboardFocus (false)) g.drawRoundedRectangle (r.reduced (2), r.getHeight() / 2, 1.5f);
    }
};

// Controls are grouped into titled panels, each marked by one icon.
struct Panel { const char* title; const char* svg; int size; Rectangle<int> area; };

class GlossEditor : public AudioProcessorEditor, private Timer
{
public:
    explicit GlossEditor (GlossProcessor& p) : AudioProcessorEditor (p), proc (p)
    {
        setLookAndFeel (&look);
        const char* ids[]   = { "thresh", "ratio", "depth", "attack", "release",
                                "gate", "grit", "mix", "output" };
        const char* names[] = { "Threshold", "Ratio", "Depth", "Attack", "Release",
                                "Level", "Grit", "Mix", "Gain" };
        for (int i = 0; i < 9; ++i)
        {
            auto& s = knobs[i];
            s.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            s.setTextBoxStyle (Slider::TextBoxBelow, false, 84, 18);
            addAndMakeVisible (s);
            s.lookAndFeelChanged();
            s.setTitle (p.params.getParameter (ids[i])->getName (64));
            knobAtt[i] = std::make_unique<APVTS::SliderAttachment> (p.params, ids[i], s);
            s.setTextValueSuffix (" " + p.params.getParameter (ids[i])->getLabel());
            s.updateText();
            labels[i].setText (names[i], dontSendNotification);
            labels[i].setJustificationType (Justification::centred);
            addAndMakeVisible (labels[i]);
        }
        const char* tids[]   = { "soft", "limit", "auto", "rms", "ext", "makeup", "clip" };
        const char* tnames[] = { "Soft knee", "Limiter", "Auto release", "RMS", "Sidechain",
                                 "Auto makeup", "Soft clip" };
        for (int i = 0; i < 7; ++i)
        {
            buttons[i].setButtonText (tnames[i]);
            addAndMakeVisible (buttons[i]);
            buttonAtt[i] = std::make_unique<APVTS::ButtonAttachment> (p.params, tids[i], buttons[i]);
        }
        for (int i = 0; i < 5; ++i)
        {
            icons[i] = Drawable::createFromImageData (panels[i].svg, (size_t) panels[i].size);
            if (icons[i] != nullptr) icons[i]->replaceColour (Colours::white, ink);
        }
        setSize (676, 532);
        startTimerHz (30);
    }
    ~GlossEditor() override { setLookAndFeel (nullptr); }

    void paint (Graphics& g) override
    {
        g.setGradientFill ({ Colour (0xfff4f7fb), 0, 0, Colour (0xffaab5c8), 0, (float) getHeight(), false });
        g.fillAll();
        g.setColour (Colours::white.withAlpha (0.35f));
        for (int y = 0; y < getHeight(); y += 3) g.drawHorizontalLine (y, 0, (float) getWidth());

        g.setColour (ink);
        g.setFont (FontOptions (30.0f, Font::bold | Font::italic));
        g.drawText ("gloss comp", 20, 14, 220, 34, Justification::centredLeft);
        g.setFont (FontOptions (14.0f));
        g.drawText (".wav industries", 22, 48, 220, 18, Justification::centredLeft);

        for (int i = 0; i < 5; ++i)
        {
            auto r = panels[i].area.toFloat();
            g.setColour (Colours::white.withAlpha (0.62f));
            g.fillRoundedRectangle (r, 14);
            g.setColour (Colours::white);
            g.drawRoundedRectangle (r.reduced (1), 13, 1.5f);
            g.setColour (ink.withAlpha (0.25f));
            g.drawRoundedRectangle (r, 14, 1.0f);
            if (icons[i] != nullptr)
                icons[i]->drawWithin (g, { r.getX() + 12, r.getY() + 9, 24, 24 }, RectanglePlacement::centred, 1.0f);
            g.setColour (ink);
            g.setFont (FontOptions (16.0f, Font::bold));
            g.drawText (panels[i].title, panels[i].area.getX() + 44, panels[i].area.getY() + 9,
                        panels[i].area.getWidth() - 50, 24, Justification::centredLeft);
        }

        auto screen = Rectangle<float> (280, 14, 380, 54);
        g.setColour (lcd);
        g.fillRoundedRectangle (screen, 14);
        g.setColour (ice);
        g.setFont (12.0f);
        g.drawText ("Gain reduction  " + String (shown, 1) + " dB", 296, 19, 250, 18, Justification::left);
        for (int i = 0; i < 24; ++i)   // 1 dB per segment
        {
            g.setColour (shown > (float) i + 0.5f ? ice : ice.withAlpha (0.14f));
            g.fillRoundedRectangle (296 + i * 14.6f, 42, 11, 16, 3);
        }

        g.setColour (ink);
        g.setFont (11.0f);
        g.drawText ("Icons by Delapouite and Lorc, game-icons.net, CC BY 3.0 (recolored)",
                    16, getHeight() - 22, getWidth() - 32, 16, Justification::centredRight);
    }

    void resized() override
    {
        auto knob = [this] (int i, int x, int y)
        {
            labels[i].setBounds (x, y, 112, 18);
            knobs[i].setBounds (x + 6, y + 18, 100, 100);
        };
        for (int i = 0; i < 3; ++i) knob (i, 28 + i * 112, 118);     // squeeze
        for (int i = 0; i < 2; ++i) knob (3 + i, 416 + i * 118, 118); // timing
        knob (5, 22, 336);                                            // gate
        for (int i = 0; i < 3; ++i) knob (6 + i, 300 + i * 118, 336); // output

        buttons[0].setBounds (80, 244, 112, 30);   // soft knee
        buttons[1].setBounds (200, 244, 112, 30);  // limiter
        buttons[2].setBounds (470, 244, 124, 30);  // auto release
        buttons[3].setBounds (160, 374, 112, 30);  // rms
        buttons[4].setBounds (160, 412, 112, 30);  // sidechain
        buttons[5].setBounds (350, 462, 124, 30);  // auto makeup
        buttons[6].setBounds (500, 462, 124, 30);  // soft clip
    }

private:
    void timerCallback() override
    {
        shown = jmax (proc.reduction.load(), shown * 0.85f);
        repaint (280, 14, 380, 54);
    }

    GlossProcessor& proc;
    GlossLook look;
    Slider knobs[9];
    Label labels[9];
    ToggleButton buttons[7];
    std::unique_ptr<APVTS::SliderAttachment> knobAtt[9];
    std::unique_ptr<APVTS::ButtonAttachment> buttonAtt[7];
    std::unique_ptr<Drawable> icons[5];
    const Panel panels[5] = {
        { "Squeeze", BinaryData::clamp_svg,     BinaryData::clamp_svgSize,     { 16, 80, 360, 208 } },
        { "Timing",  BinaryData::stopwatch_svg, BinaryData::stopwatch_svgSize, { 388, 80, 272, 208 } },
        { "Gate",    BinaryData::gate_svg,      BinaryData::gate_svgSize,      { 16, 298, 124, 206 } },
        { "Detect",  BinaryData::drum_svg,      BinaryData::drum_svgSize,      { 150, 298, 132, 206 } },
        { "Output",  BinaryData::speaker_svg,   BinaryData::speaker_svgSize,   { 292, 298, 368, 206 } } };
    float shown = 0;
};

AudioProcessorEditor* GlossProcessor::createEditor() { return new GlossEditor (*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new GlossProcessor(); }
