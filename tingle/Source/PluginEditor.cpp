#include "PluginEditor.h"

//==============================================================================
class TingleEditor::Browser final : public juce::WebBrowserComponent
{
public:
    Browser() : WebBrowserComponent (options()) {}
    void newWindowAttemptingToLoad (const juce::String& url) override { juce::URL (url).launchInDefaultBrowser(); }

private:
    static Options options()
    {
        const auto data = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("wav industries/Tingle Browser");
        return Options{}.withBackend (Options::Backend::webview2)
                        .withKeepPageLoadedWhenBrowserIsHidden()
                        .withWinWebView2Options (Options::WinWebView2{}.withUserDataFolder (data).withStatusBarDisabled().withBackgroundColour (Look::ink));
    }
};

//==============================================================================
TingleEditor::Knob::Knob (TingleProcessor& p, const char* id, const char* text, const char* tip, bool bipolar)
    : attachment (p.params, id, slider)
{
    slider.setTooltip (tip);
    slider.setTitle (text);
    slider.getProperties().set ("bipolar", bipolar);
    slider.setDoubleClickReturnValue (true, p.params.getParameter (id)->convertFrom0to1 (p.params.getParameter (id)->getDefaultValue()));
    name.setText (text, juce::dontSendNotification);
    name.setJustificationType (juce::Justification::centred);
    name.setInterceptsMouseClicks (false, false);
    addAndMakeVisible (slider);
    addAndMakeVisible (name);
}

void TingleEditor::Knob::resized()
{
    auto r = getLocalBounds();
    name.setBounds (r.removeFromTop (18));
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, r.getWidth(), 18);
    slider.setBounds (r);
}

void TingleEditor::Meter::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (Look::line);
    g.fillRoundedRectangle (r, 3.0f);
    const float x = juce::jlimit (0.0f, 1.0f, (juce::Decibels::gainToDecibels (level, -60.0f) + 60.0f) / 60.0f);
    g.setColour (level > 0.98f ? Look::record : Look::plum);
    if (x > 0) g.fillRoundedRectangle (r.withWidth (r.getWidth() * x), 3.0f);
}

//==============================================================================
TingleEditor::TingleEditor (TingleProcessor& p)
    : AudioProcessorEditor (p), proc (p), waveform (p),
      keys (p.keyboard, juce::MidiKeyboardComponent::horizontalKeyboard),
      loopAttachment (p.params, "loop", loop)
{
    setLookAndFeel (&look);

    find.setColour (juce::TextButton::buttonColourId, Look::plum);
    find.setColour (juce::TextButton::textColourOffId, Look::raised);
    find.onClick = [this] { findVideo(); };
    find.setTooltip ("Jump to another random ASMR video");
    creativeCommons.setToggleState (proc.settings.getBoolValue ("creativeCommons", true), juce::dontSendNotification);
    creativeCommons.setTooltip ("Only find videos whose makers allow reuse with credit");
    creativeCommons.onClick = [this] { proc.settings.setValue ("creativeCommons", creativeCommons.getToggleState()); };
    keyButton.onClick = [this] { showKeyEntry (true); };
    keySave.onClick = [this] { saveKey(); };
    keyCancel.onClick = [this] { showKeyEntry (false); };
    keyGet.onClick = [] { juce::URL ("https://console.cloud.google.com/apis/library/youtube.googleapis.com").launchInDefaultBrowser(); };
    keyEntry.setPasswordCharacter (0x2022);
    keyEntry.setFont (Look::font (16.0f));
    keyEntry.setTextToShowWhenEmpty ("Paste your YouTube API key", Look::soft);
    keyEntry.onReturnKey = [this] { saveKey(); };
    keyEntry.onEscapeKey = [this] { showKeyEntry (false); };

    source.addItem ("Computer audio", 1);
    source.addItem ("Plugin input", 2);
    source.setSelectedId (proc.settings.getIntValue ("source", 1), juce::dontSendNotification);
    source.setTooltip ("Computer audio records the video. Plugin input records whatever your DAW sends to Tingle.");
    source.onChange = [this] { proc.settings.setValue ("source", source.getSelectedId()); };
    record.setColour (juce::TextButton::buttonColourId, Look::record);
    record.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    record.onClick = [this] { toggleRecord(); };

    load.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load a sound", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [this] (const auto& c) { if (c.getResult().existsAsFile()) proc.loadFile (c.getResult()); });
    };
    normalise.setTooltip ("Turn the recording up as far as it goes without distorting");
    normalise.onClick = [this] { proc.normalise(); };
    exportWav.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Export WAV", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Tingle.wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this] (const auto& c)
        {
            const auto f = c.getResult();
            const auto s = proc.getSample();
            if (f == juce::File() || s == nullptr) return;
            proc.status = s->writeWav (f.withFileExtension ("wav")) ? "Saved " + f.withFileExtension ("wav").getFileName() + "." : juce::String ("Couldn't save there.");
        });
    };

    for (auto* b : { &sampler, &grains })
    {
        b->setClickingTogglesState (false);
        b->onClick = [this, b]
        {
            auto* m = proc.params.getParameter ("mode");
            m->beginChangeGesture();
            m->setValueNotifyingHost (b == &grains ? 1.0f : 0.0f);
            m->endChangeGesture();
        };
    }
    sampler.setConnectedEdges (juce::Button::ConnectedOnRight);
    grains.setConnectedEdges (juce::Button::ConnectedOnLeft);

    const auto addKnob = [this] (auto& list, const char* id, const char* name, const char* tip, bool bipolar = false)
    {
        list.push_back (std::make_unique<Knob> (proc, id, name, tip, bipolar));
        addAndMakeVisible (*list.back());
    };
    addKnob (grainKnobs, "position", "Position", "Where in the selection grains are taken from");
    addKnob (grainKnobs, "spray", "Spray", "How far grains scatter around the position");
    addKnob (grainKnobs, "size", "Size", "Length of each grain");
    addKnob (grainKnobs, "density", "Density", "Grains started per second");
    addKnob (grainKnobs, "scan", "Scan", "Moves the position while a note is held. 1x is the original speed, 0 is frozen.", true);
    addKnob (grainKnobs, "pitchspray", "Pitch spray", "Random pitch for each grain");
    addKnob (grainKnobs, "reverse", "Reverse", "Chance that a grain plays backwards. In Sampler, over 50% plays the sound backwards.");
    addKnob (grainKnobs, "width", "Width", "How widely grains spread left and right");
    addKnob (voiceKnobs, "tune", "Tune", "Transpose in semitones", true);
    addKnob (voiceKnobs, "root", "Root", "The key that plays the recording at its original pitch");
    addKnob (voiceKnobs, "attack", "Attack", "Fade-in time");
    addKnob (voiceKnobs, "decay", "Decay", "Time to fall to the sustain level");
    addKnob (voiceKnobs, "sustain", "Sustain", "Level while a key is held");
    addKnob (voiceKnobs, "release", "Release", "Fade-out time");
    addKnob (voiceKnobs, "cutoff", "Cutoff", "Low-pass filter");
    addKnob (voiceKnobs, "resonance", "Resonance", "Emphasis at the cutoff");
    addKnob (voiceKnobs, "space", "Space", "Reverb amount");
    addKnob (voiceKnobs, "level", "Level", "Output level", true);

    for (auto* l : { &videoTitle, &timeLabel, &statusLabel }) { l->getProperties().set ("own", true); l->setFont (Look::font (15.0f)); addAndMakeVisible (*l); }
    videoTitle.setMinimumHorizontalScale (1.0f);
    statusLabel.setMinimumHorizontalScale (0.85f);
    timeLabel.setJustificationType (juce::Justification::centredRight);

    keys.setAvailableRange (36, 96);
    keys.setLowestVisibleKey (36);
    keys.setScrollButtonsVisible (false);
    keys.setOctaveForMiddleC (3);
    keys.setColour (juce::MidiKeyboardComponent::whiteNoteColourId, Look::raised);
    keys.setColour (juce::MidiKeyboardComponent::blackNoteColourId, Look::ink);
    keys.setColour (juce::MidiKeyboardComponent::keySeparatorLineColourId, Look::line);
    keys.setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, Look::peach);
    keys.setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, Look::mauve.withAlpha (0.35f));
    keys.setColour (juce::MidiKeyboardComponent::shadowColourId, juce::Colours::transparentBlack);

    for (auto* c : std::initializer_list<juce::Component*> { &find, &creativeCommons, &keyButton, &record, &source, &meter, &load, &normalise,
                                                             &exportWav, &sampler, &grains, &loop, &waveform, &keys })
        addAndMakeVisible (*c);
    for (auto* c : std::initializer_list<juce::Component*> { &keyEntry, &keySave, &keyCancel, &keyGet }) addChildComponent (*c);

    showKeyEntry (false);
    refreshMode();
    setSize (1040, 752);
    startTimerHz (20);
    timerCallback();
}

TingleEditor::~TingleEditor() { browser.reset(); setLookAndFeel (nullptr); }

void TingleEditor::showKeyEntry (bool on)
{
    for (auto* c : std::initializer_list<juce::Component*> { &find, &creativeCommons, &keyButton }) c->setVisible (! on);
    for (auto* c : std::initializer_list<juce::Component*> { &keyEntry, &keySave, &keyCancel, &keyGet }) c->setVisible (on);
    keyButton.setButtonText (apiKey().isEmpty() ? "Add API key" : "API key");
    if (on) { keyEntry.setText (apiKey(), false); keyEntry.grabKeyboardFocus(); }
}

void TingleEditor::saveKey()
{
    proc.settings.setValue ("youtubeApiKey", keyEntry.getText().trim());
    proc.settings.saveIfNeeded();
    finderMessage.clear();
    showKeyEntry (false);
}

void TingleEditor::findVideo()
{
    const bool cc = creativeCommons.getToggleState();
    if (apiKey().isEmpty())
    {
        const auto term = YouTubeFinder::randomTerm();
        proc.currentVideo.reset();
        finderMessage = "Showing \"" + term + "\". Pick a video, or add an API key to jump straight to one.";
        open (YouTubeFinder::searchPageUrl (term, cc), false);
        return;
    }
    find.setEnabled (false);
    finderMessage = "Finding something...";
    proc.finder.random (apiKey(), cc, [self = juce::Component::SafePointer<TingleEditor> (this)] (auto video, juce::String error)
    {
        if (self == nullptr) return;
        self->find.setEnabled (true);
        if (! video) { self->finderMessage = error; return; }
        self->finderMessage.clear();
        self->proc.currentVideo = video;
        self->open ("https://www.youtube.com/embed/" + video->id + "?autoplay=1&playsinline=1&rel=0", true);
    });
}

void TingleEditor::open (const juce::String& url, bool embedded)
{
    if (browser == nullptr)
    {
        LoopbackCapture::browserAboutToOpen();
        browser = std::make_unique<Browser>();
        addAndMakeVisible (*browser);
        browser->setBounds (videoArea);
    }
    // YouTube's embedded player requires apps to identify themselves with a Referer.
    const juce::StringArray headers { "Referer: https://com.wavindustries.tingle" };
    browser->goToURL (url, embedded ? &headers : nullptr);
}

void TingleEditor::toggleRecord()
{
    if (proc.recorder.isRecording()) proc.stopRecording();
    else proc.startRecording (source.getSelectedId() == 2 ? Recorder::Source::pluginInput : Recorder::Source::computer);
}

void TingleEditor::filesDropped (const juce::StringArray& files, int, int) { if (! proc.recorder.isRecording()) proc.loadFile (files[0]); }

void TingleEditor::refreshMode()
{
    const bool g = proc.params.getRawParameterValue ("mode")->load() > 0.5f;
    sampler.setToggleState (! g, juce::dontSendNotification);
    grains.setToggleState (g, juce::dontSendNotification);
    loop.setEnabled (! g);
    loop.setAlpha (g ? 0.4f : 1.0f);
    for (size_t i = 0; i < grainKnobs.size(); ++i)
    {
        const bool on = g || i == 6;   // Reverse also works in Sampler
        grainKnobs[i]->setEnabled (on);
        grainKnobs[i]->setAlpha (on ? 1.0f : 0.4f);
    }
}

void TingleEditor::timerCallback()
{
    refreshMode();
    const bool rec = proc.recorder.isRecording();
    const auto sample = proc.getSample();
    record.setButtonText (rec ? "Stop" : "Record");
    source.setEnabled (! rec);
    load.setEnabled (! rec);
    normalise.setEnabled (! rec && sample != nullptr);
    exportWav.setEnabled (! rec && sample != nullptr);

    meter.level = rec ? juce::jmax (proc.recorder.takePeak(), meter.level * 0.8f) : 0.0f;
    meter.repaint();
    timeLabel.setText (rec ? juce::String (proc.recorder.seconds(), 1) + " s"
                           : sample != nullptr ? juce::String (sample->length() / sample->sampleRate, 1) + " s" : juce::String(), juce::dontSendNotification);

    const auto credit = sample != nullptr && sample->credit.isNotEmpty() ? "Sampled from " + sample->credit : juce::String();
    statusLabel.setText (proc.status.isNotEmpty() ? proc.status : credit, juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId, proc.status.isNotEmpty() ? Look::ink : Look::soft);

    videoTitle.setText (finderMessage.isNotEmpty() ? finderMessage
                        : proc.currentVideo && browser != nullptr ? proc.currentVideo->title + "  /  " + proc.currentVideo->channel : juce::String(), juce::dontSendNotification);
}

void TingleEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    r.removeFromTop (48);

    auto top = r.removeFromTop (364);
    auto left = top.removeFromLeft (560);
    videoArea = left.removeFromTop (288);
    if (browser != nullptr) browser->setBounds (videoArea);
    left.removeFromTop (4);
    videoTitle.setBounds (left.removeFromTop (24));
    left.removeFromTop (4);
    auto strip = left.removeFromTop (36);
    auto entry = strip;
    find.setBounds (strip.removeFromLeft (170));
    keyButton.setBounds (strip.removeFromRight (120));
    strip.removeFromLeft (16);
    creativeCommons.setBounds (strip.removeFromLeft (200));
    keyCancel.setBounds (entry.removeFromRight (76));
    entry.removeFromRight (6);
    keySave.setBounds (entry.removeFromRight (70));
    entry.removeFromRight (6);
    keyGet.setBounds (entry.removeFromRight (124));
    entry.removeFromRight (6);
    keyEntry.setBounds (entry);

    top.removeFromLeft (24);
    auto modes = top.removeFromTop (36);
    sampler.setBounds (modes.removeFromLeft (110));
    grains.setBounds (modes.removeFromLeft (110));
    modes.removeFromLeft (20);
    loop.setBounds (modes.removeFromLeft (90));
    top.removeFromTop (16);
    for (int i = 0; i < 8; ++i)
        grainKnobs[(size_t) i]->setBounds (top.getX() + (i % 4) * (top.getWidth() / 4), top.getY() + (i / 4) * 150, top.getWidth() / 4, 138);

    r.removeFromTop (4);
    auto bar = r.removeFromTop (36);
    record.setBounds (bar.removeFromLeft (110));
    bar.removeFromLeft (8);
    source.setBounds (bar.removeFromLeft (150));
    bar.removeFromLeft (12);
    meter.setBounds (bar.removeFromLeft (110).withSizeKeepingCentre (110, 8));
    timeLabel.setBounds (bar.removeFromLeft (62));
    exportWav.setBounds (bar.removeFromRight (110));
    bar.removeFromRight (8);
    normalise.setBounds (bar.removeFromRight (100));
    bar.removeFromRight (8);
    load.setBounds (bar.removeFromRight (70));
    bar.removeFromLeft (8);
    bar.removeFromRight (8);
    statusLabel.setBounds (bar);

    r.removeFromTop (8);
    waveform.setBounds (r.removeFromTop (118));
    r.removeFromTop (8);
    auto row = r.removeFromTop (92);
    for (size_t i = 0; i < voiceKnobs.size(); ++i)
        voiceKnobs[i]->setBounds (row.getX() + (int) i * row.getWidth() / (int) voiceKnobs.size(), row.getY(), row.getWidth() / (int) voiceKnobs.size(), row.getHeight());

    r.removeFromTop (8);
    keys.setKeyWidth ((float) r.getWidth() / 36.0f);
    keys.setBounds (r.removeFromTop (58));
}

void TingleEditor::paint (juce::Graphics& g)
{
    g.fillAll (Look::paper);
    g.setColour (Look::ink);
    g.setFont (Look::font (28.0f, true));
    g.drawText ("Tingle", 16, 0, 200, 48, juce::Justification::centredLeft);
    g.setFont (Look::font (18.0f, true));
    g.drawText (".wav industries", getWidth() - 216, 0, 200, 48, juce::Justification::centredRight);

    // Until the first click there's no web page, so the plugin opens instantly.
    g.setColour (Look::ink);
    g.fillRoundedRectangle (videoArea.toFloat(), 6.0f);
    g.setColour (Look::mauve);
    g.setFont (Look::font (22.0f, true));
    g.drawText ("Press Random ASMR", videoArea.withTrimmedBottom (28), juce::Justification::centred);
    g.setColour (Look::paper.withAlpha (0.8f));
    g.setFont (Look::font (16.0f));
    g.drawText ("Then record what you hear straight into the sampler", videoArea.withTrimmedTop (28), juce::Justification::centred);
}
