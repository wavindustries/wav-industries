#include "WaveformView.h"
#include "Look.h"

WaveformView::WaveformView (TingleProcessor& p) : proc (p)
{
    setTooltip ("Drag the edges to choose the part to play. Click inside to set the grain position.");
    startTimerHz (30);
}

float WaveformView::value (const char* id) const { return proc.params.getRawParameterValue (id)->load(); }

static float peakOf (const juce::AudioBuffer<float>& b, int from, int to)
{
    return to > from ? b.getMagnitude (from, to - from) : 0.0f;
}

void WaveformView::rebuild()
{
    peaks.clear();
    const auto s = proc.getSample();
    if (s == nullptr) return;
    const int w = juce::jmax (1, getWidth() / 3);
    for (int i = 0; i < w; ++i)
        peaks.push_back (peakOf (s->audio, (int) ((juce::int64) s->length() * i / w), (int) ((juce::int64) s->length() * (i + 1) / w)));
    const float top = *std::max_element (peaks.begin(), peaks.end());
    if (top > 0) for (auto& x : peaks) x /= top;   // ASMR is quiet, so draw it full height
}

void WaveformView::timerCallback()
{
    if (revision != proc.getSampleRevision()) { revision = proc.getSampleRevision(); rebuild(); }

    const bool rec = proc.recorder.isRecording();
    if (rec)
    {
        if (! wasRecording) { live.assign ((size_t) juce::jmax (1, getWidth() / 3), 0.0f); liveDone = 0; }
        const auto& b = proc.recorder.getBuffer();
        const auto at = [&] (size_t i) { return (int) ((juce::int64) b.getNumSamples() * (juce::int64) i / (juce::int64) live.size()); };
        while (liveDone < live.size() && at (liveDone + 1) <= proc.recorder.getNumWritten())
        {
            live[liveDone] = juce::jmin (1.0f, 2.0f * peakOf (b, at (liveDone), at (liveDone + 1)));
            ++liveDone;
        }
    }
    wasRecording = rec;

    for (auto& p : petals) p.age += 1.0f / 14.0f;
    std::erase_if (petals, [] (const Petal& p) { return p.age >= 1.0f; });
    for (float x; proc.engine.popGrain (x);) if (petals.size() < 200) petals.push_back ({ x, 0.0f });
    repaint();
}

void WaveformView::paintWave (juce::Graphics& g, const std::vector<float>& v, size_t used, juce::Colour c) const
{
    g.setColour (c);
    const float mid = (float) getHeight() * 0.5f, scale = mid - 14.0f;
    for (size_t i = 0; i < used; ++i)
    {
        const float h = juce::jmax (1.0f, v[i] * scale);
        g.fillRoundedRectangle ((float) i * 3.0f, mid - h, 2.0f, h * 2.0f, 1.0f);
    }
}

void WaveformView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const float w = area.getWidth(), h = area.getHeight();
    g.setColour (Look::ink);
    g.fillRoundedRectangle (area, 6.0f);

    if (proc.recorder.isRecording())
    {
        paintWave (g, live, liveDone, Look::record);
        g.setColour (Look::paper.withAlpha (0.7f));
        g.setFont (Look::font (14.0f));
        g.drawText ("Recording. Stops by itself at 60 seconds.", getLocalBounds().reduced (12, 6), juce::Justification::topRight);
        return;
    }
    if (peaks.empty())
    {
        g.setColour (Look::paper.withAlpha (0.75f));
        g.setFont (Look::font (16.0f));
        g.drawText ("Play a video and press Record, or drop an audio file here", getLocalBounds(), juce::Justification::centred);
        return;
    }

    const float a = juce::jmin (value ("start"), value ("end")) * w, b = juce::jmax (value ("start"), value ("end")) * w;
    g.setColour (Look::mauve.withAlpha (0.16f));
    g.fillRect (a, 0.0f, b - a, h);
    paintWave (g, peaks, peaks.size(), Look::mauve);
    g.setColour (Look::ink.withAlpha (0.68f));
    g.fillRect (0.0f, 0.0f, a, h);
    g.fillRect (b, 0.0f, w - b, h);

    if (value ("mode") > 0.5f)
    {
        for (const auto& p : petals)
        {
            const float ph = h * (0.25f + 0.45f * std::sin (p.age * juce::MathConstants<float>::pi));
            g.setColour (Look::peach.withAlpha (0.75f * (1.0f - p.age)));
            g.fillEllipse (p.x * w - 2.5f, h * 0.5f - ph * 0.5f, 5.0f, ph);
        }
        const float x = a + value ("position") * (b - a), spray = value ("spray") * (b - a) * 0.5f;
        g.setColour (Look::peach.withAlpha (0.12f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (juce::jmax (a, x - spray), 0, juce::jmin (b, x + spray), h));
        g.setColour (Look::peach);
        g.fillRect (x - 1.0f, 0.0f, 2.0f, h);
    }

    g.setColour (Look::paper);
    for (const float x : { a, b })
    {
        const float cx = juce::jlimit (1.0f, w - 1.0f, x);
        g.fillRect (cx - 1.0f, 0.0f, 2.0f, h);
        g.fillRoundedRectangle (juce::jlimit (0.0f, w - 8.0f, cx - 4.0f), h * 0.5f - 13.0f, 8.0f, 26.0f, 3.0f);
    }
}

const char* WaveformView::hitTestParam (float x) const
{
    const float w = (float) getWidth(), ds = std::abs (x - value ("start") * w), de = std::abs (x - value ("end") * w);
    if (juce::jmin (ds, de) < 9.0f) return ds < de ? "start" : "end";
    return value ("mode") > 0.5f ? "position" : nullptr;
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    const auto* id = peaks.empty() ? nullptr : hitTestParam (e.position.x);
    setMouseCursor (id == nullptr ? juce::MouseCursor::NormalCursor
                  : juce::String (id) == "position" ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragging = peaks.empty() || proc.recorder.isRecording() ? nullptr : hitTestParam (e.position.x);
    if (dragging == nullptr) return;
    proc.params.getParameter (dragging)->beginChangeGesture();
    mouseDrag (e);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == nullptr) return;
    float v = juce::jlimit (0.0f, 1.0f, e.position.x / (float) getWidth());
    const juce::String id (dragging);
    if (id == "start")    v = juce::jmin (v, value ("end") - 0.005f);
    if (id == "end")      v = juce::jmax (v, value ("start") + 0.005f);
    if (id == "position")
    {
        const float a = juce::jmin (value ("start"), value ("end")), b = juce::jmax (value ("start"), value ("end"));
        v = (v - a) / juce::jmax (0.001f, b - a);
    }
    proc.params.getParameter (dragging)->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, v));
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    if (dragging != nullptr) proc.params.getParameter (dragging)->endChangeGesture();
    dragging = nullptr;
}
