#include "PluginEditor.h"
#include "BinaryData.h"
#include <cmath>

namespace
{
    juce::Image assetImage (const char* data, int size)
    {
        return juce::ImageCache::getFromMemory (data, size);
    }
    const juce::Image& faceBg()
    {
        static juce::Image img = assetImage (BinaryData::face_bg_png, BinaryData::face_bg_pngSize);
        return img;
    }
    const juce::Image& panelTexImg()
    {
        static juce::Image img = assetImage (BinaryData::panel_tex_png, BinaryData::panel_tex_pngSize);
        return img;
    }
    const juce::Image& screwImg()
    {
        static juce::Image img = assetImage (BinaryData::screw_png, BinaryData::screw_pngSize);
        return img;
    }

    const juce::Colour gold      { 0xffc9a227 };
    const juce::Colour goldLight { 0xffe8c96a };
    const juce::Colour goldPale  { 0xfff6dc8e };
    const juce::Colour panelEdge { 0xff3a3d45 };
    const juce::Colour ink       { 0xfff2ead2 };
    const juce::Colour greyMid   { 0xff83848a };
    const juce::Colour dimText   { 0xff8f8875 };

    /** House pill LookAndFeel (NuDelay family): polished gold gradient
        when the button's toggle state is on, dark brushed metal when
        off, dim when disabled — the editor sets the toggle state from
        real processor state every tick, never from clicks. */
    struct NuReadLookAndFeel : public juce::LookAndFeel_V4
    {
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override
        {
            return juce::Font (juce::jmin (15.0f, buttonHeight * 0.52f), juce::Font::bold);
        }
        void drawButtonBackground (juce::Graphics& g, juce::Button& b,
                                   const juce::Colour&, bool highlighted, bool down) override
        {
            auto bounds = b.getLocalBounds().toFloat().reduced (0.5f, 0.5f);
            const bool on = b.getToggleState();
            const bool enabled = b.isEnabled();
            juce::Colour top, bottom, border;
            if (! enabled)
            {
                top = juce::Colour (0xff35353b); bottom = juce::Colour (0xff222227);
                border = juce::Colour (0xff55565c);
            }
            else if (on)
            {
                top = goldLight; bottom = gold; border = goldLight;
            }
            else
            {
                top = juce::Colour (0xff26272c); bottom = juce::Colour (0xff141518);
                border = panelEdge;
            }
            if (down && enabled) { top = top.darker (0.15f); bottom = bottom.darker (0.15f); }
            if (highlighted && enabled) { top = top.brighter (0.1f); bottom = bottom.brighter (0.06f); }
            // Fully-rounded PILLS (approved stills): corner radius is
            // half the height, lit pills get a bright centre highlight
            // and a soft glow halo.
            const float radius = bounds.getHeight() * 0.5f;
            if (on && enabled)
            {
                g.setColour (gold.withAlpha (0.35f));
                g.fillRoundedRectangle (bounds.expanded (3.0f), radius + 3.0f);
            }
            g.setGradientFill (juce::ColourGradient (top, bounds.getCentreX(), bounds.getY(),
                                                     bottom, bounds.getCentreX(), bounds.getBottom(), false));
            g.fillRoundedRectangle (bounds, radius);
            if (on && enabled)
            {
                juce::Graphics::ScopedSaveState save (g);
                juce::Path clip;
                clip.addRoundedRectangle (bounds, radius);
                g.reduceClipRegion (clip);
                g.setGradientFill (juce::ColourGradient (
                    juce::Colours::white.withAlpha (0.0f), bounds.getCentreX(), bounds.getY(),
                    juce::Colours::white.withAlpha (0.30f), bounds.getCentreX(),
                    bounds.getY() + bounds.getHeight() * 0.42f, false));
                g.fillRect (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight() * 0.45f);
                g.setGradientFill (juce::ColourGradient (
                    goldPale.withAlpha (0.20f), bounds.getCentreX(), bounds.getY() + bounds.getHeight() * 0.55f,
                    goldPale.withAlpha (0.0f), bounds.getCentreX(), bounds.getBottom(), false));
                g.fillRect (bounds.getX(), bounds.getY() + bounds.getHeight() * 0.5f,
                            bounds.getWidth(), bounds.getHeight() * 0.5f);
            }
            g.setColour (juce::Colours::white.withAlpha (0.22f));
            g.drawLine (bounds.getX() + radius * 0.7f, bounds.getY() + 1.0f,
                        bounds.getRight() - radius * 0.7f, bounds.getY() + 1.0f, 1.0f);
            g.setColour (border);
            g.drawRoundedRectangle (bounds, radius, 1.2f);
        }
    };
    NuReadLookAndFeel& nureadLnf()
    {
        static NuReadLookAndFeel lnf;
        return lnf;
    }
    void stylePill (juce::TextButton& b, const char* id)
    {
        b.setComponentID (id);
        b.setClickingTogglesState (false);
        b.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff17181c));
        b.setColour (juce::TextButton::buttonOnColourId, gold);
        // Dark-state pills carry GOLD letters (approved stills) —
        // never white. Lit pills carry dark text (set below).
        b.setColour (juce::TextButton::textColourOffId, gold);
        b.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff241a04));
        b.setLookAndFeel (&nureadLnf());
    }
}

//==============================================================================
NuReadEditor::NuReadEditor (NuReadProcessor& p) : AudioProcessorEditor (&p), processor (p)
{
    setSize (1024, 640);
    stylePill (analyzeButton, "analyze");
    stylePill (reanalyzeButton, "reanalyze");
    analyzeButton.onClick = [this] {
        // The way in: with a file loaded, ANALYZE re-runs its read;
        // with nothing loaded it starts listening to the live track.
        if (processor.getSource() == NuReadProcessor::Source::File)
            processor.reanalyse();
        else if (processor.getSource() == NuReadProcessor::Source::Live
                 && processor.hasRead())
            processor.reanalyse();
        else
            processor.startLive();
    };
    reanalyzeButton.onClick = [this] { processor.reanalyse(); };
    addAndMakeVisible (analyzeButton);
    addAndMakeVisible (reanalyzeButton);
    startTimerHz (20);
    timerCallback();
}

void NuReadEditor::resized()
{
    analyzeButton.setBounds (84, 565, 104, 28);
    reanalyzeButton.setBounds (369, 563, 291, 33);
}

bool NuReadEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() > 0;
}

void NuReadEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (files.size() > 0)
        processor.loadFile (juce::File (files[0]));
}

//==============================================================================
void NuReadEditor::timerCallback()
{
    ++timerCallCount;
    pulsePhase += 0.35f;
    const auto st = processor.getState();
    const bool idle = st == NuReadProcessor::State::Idle
                   && processor.getSource() == NuReadProcessor::Source::None;
    // ANALYZE is lit on idle (the way in); RE-ANALYZE is lit and live
    // once a read exists, dark and disabled while there is nothing
    // loaded to re-read.
    analyzeButton.setToggleState (idle, juce::dontSendNotification);
    analyzeButton.setColour (juce::TextButton::textColourOnId, juce::Colour (0xff241a04));
    const bool hasSource = processor.getSource() != NuReadProcessor::Source::None;
    reanalyzeButton.setToggleState (processor.hasRead(), juce::dontSendNotification);
    reanalyzeButton.setEnabled (hasSource);
    reanalyzeButton.setColour (juce::TextButton::textColourOffId,
                                 hasSource ? gold.withAlpha (0.85f) : juce::Colour (0xffb3a37e));
    repaint();
}

//==============================================================================
void NuReadEditor::drawScrew (juce::Graphics& g, float cx, float cy)
{
    // Tight-extracted silver head (see Assets/extract_assets.py):
    // drawn at its still-true size so the head fills the disc and
    // sits fully inside the gold frame at every corner.
    const float d = 20.0f;
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (cx - d * 0.5f, cy - d * 0.5f + 1.8f, d, d);
    const auto& img = screwImg();
    g.setOpacity (1.0f);
    g.drawImage (img, cx - d * 0.5f, cy - d * 0.5f, d, d,
                 0, 0, img.getWidth(), img.getHeight());
}

void NuReadEditor::drawGlowText (juce::Graphics& g, const juce::String& text,
                                 juce::Rectangle<float> area, juce::Font font,
                                 juce::Colour colour, juce::Justification just)
{
    g.setFont (font);
    g.setColour (colour.withAlpha (0.16f));
    for (float dx : { -2.0f, 2.0f })
        for (float dy : { -2.0f, 2.0f })
            g.drawText (text, area.translated (dx, dy), just);
    g.setColour (colour.withAlpha (0.30f));
    g.drawText (text, area.translated (0.0f, 1.0f), just);
    g.setColour (colour);
    g.drawText (text, area, just);
}

void NuReadEditor::drawChip (juce::Graphics& g, juce::Rectangle<float> r,
                             const juce::String& text, bool lit)
{
    // Fully-rounded polished-gold PILLS: radius = half the height.
    const float radius = r.getHeight() * 0.5f;
    if (lit)
    {
        g.setColour (gold.withAlpha (0.35f));
        g.fillRoundedRectangle (r.expanded (3.0f), radius + 3.0f);
        g.setGradientFill (juce::ColourGradient (goldLight, r.getCentreX(), r.getY(),
                                                 gold, r.getCentreX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        {
            juce::Graphics::ScopedSaveState save (g);
            juce::Path clip;
            clip.addRoundedRectangle (r, radius);
            g.reduceClipRegion (clip);
            g.setGradientFill (juce::ColourGradient (
                juce::Colours::white.withAlpha (0.0f), r.getCentreX(), r.getY(),
                juce::Colours::white.withAlpha (0.32f), r.getCentreX(),
                r.getY() + r.getHeight() * 0.42f, false));
            g.fillRect (r.getX(), r.getY(), r.getWidth(), r.getHeight() * 0.45f);
        }
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        g.drawLine (r.getX() + radius * 0.7f, r.getY() + 1.0f, r.getRight() - radius * 0.7f, r.getY() + 1.0f, 1.0f);
        g.setColour (juce::Colour (0xff241a04));
    }
    else
    {
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff26272c), r.getCentreX(), r.getY(),
                                                 juce::Colour (0xff141518), r.getCentreX(), r.getBottom(), false));
        g.fillRoundedRectangle (r, radius);
        g.setColour (panelEdge);
        g.drawRoundedRectangle (r, radius, 1.1f);
        g.setColour (gold);
    }
    g.setFont (juce::Font (juce::jmin (16.0f, r.getHeight() * 0.5f), juce::Font::bold));
    g.drawText (text, r, juce::Justification::centred);
}

void NuReadEditor::drawStatePill (juce::Graphics& g)
{
    auto r = juce::Rectangle<float> (866.0f, 27.0f, 102.0f, 27.0f);
    const bool listening = processor.getState() != NuReadProcessor::State::Idle
                        || processor.getSource() != NuReadProcessor::Source::None;
    const bool pulsing = processor.isAnalysing();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff26272c), r.getCentreX(), r.getY(),
                                             juce::Colour (0xff141518), r.getCentreX(), r.getBottom(), false));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (gold.withAlpha (0.7f));
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.1f);
    float dotAlpha = 0.25f;
    if (listening)
        dotAlpha = pulsing ? 0.55f + 0.45f * std::sin (pulsePhase) : 1.0f;
    if (listening && dotAlpha > 0.6f)
    {
        g.setColour (gold.withAlpha (0.30f));
        g.fillEllipse (r.getX() + 8.0f, r.getCentreY() - 7.0f, 14.0f, 14.0f);
    }
    g.setColour (listening ? goldLight.withAlpha (dotAlpha) : greyMid.withAlpha (0.6f));
    g.fillEllipse (r.getX() + 11.0f, r.getCentreY() - 4.0f, 8.0f, 8.0f);
    // Approved stills: GOLD letters on the dark pill in BOTH states
    // (the dot alone carries lit/unlit).
    g.setColour (gold);
    g.setFont (juce::Font (12.0f, juce::Font::bold));
    g.drawText (listening ? "LISTENING" : "IDLE",
                r.getX() + 22.0f, r.getY(), r.getWidth() - 24.0f, r.getHeight(),
                juce::Justification::centred);
}

void NuReadEditor::drawHeroPanel (juce::Graphics& g, juce::Rectangle<float> area,
                                  float sheen, bool diagonalBand)
{
    g.setColour (juce::Colours::black.withAlpha (0.65f));
    g.fillRoundedRectangle (area.translated (0.0f, 4.0f).expanded (2.0f), 12.0f);
    {
        const auto& ptex = panelTexImg();
        g.setOpacity (1.0f);
        g.drawImage (ptex, area.getX(), area.getY(), area.getWidth(), area.getHeight(),
                     0, 0, ptex.getWidth(), ptex.getHeight());
    }
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xf0141519), 0.0f, area.getY(),
                                             juce::Colour (0xf0050506), 0.0f, area.getBottom(), false));
    g.fillRoundedRectangle (area, 10.0f);
    g.setColour (gold.withAlpha (0.55f));
    g.drawRoundedRectangle (area, 10.0f, 1.2f);
    // Glass finish (approved stills, NuDelay trace-window method):
    // a diagonal white-alpha sheen clipped to the inset, plus — on
    // the TEMPO display and the ANALYSIS window — the stills' harder
    // diagonal glass band, drawn as layered polygons for a soft edge.
    // KEY carries the lighter sheen only.
    juce::Graphics::ScopedSaveState save (g);
    juce::Path clip;
    clip.addRoundedRectangle (area, 10.0f);
    g.reduceClipRegion (clip);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.085f * sheen),
                                             area.getX(), area.getY(),
                                             juce::Colours::white.withAlpha (0.0f),
                                             area.getX() + area.getWidth() * 0.45f,
                                             area.getY() + area.getHeight() * 0.6f, false));
    g.fillRect (area);
    if (diagonalBand)
    {
        const float w = area.getWidth(), h = area.getHeight();
        const float x = area.getX(), y = area.getY();
        for (auto layer : { std::pair<float, float> { 10.0f, 0.020f },
                            std::pair<float, float> { 5.0f, 0.030f },
                            std::pair<float, float> { 0.0f, 0.045f } })
        {
            const float e = layer.first;
            juce::Path band;
            band.startNewSubPath (x + w * 0.62f - e, y);
            band.lineTo (x + w * 0.80f + e, y);
            band.lineTo (x + w * 0.48f + e, y + h);
            band.lineTo (x + w * 0.30f - e, y + h);
            band.closeSubPath();
            g.setColour (juce::Colours::white.withAlpha (layer.second * sheen));
            g.fillPath (band);
        }
    }
    g.setColour (juce::Colours::white.withAlpha (0.14f));
    g.drawLine (area.getX() + 8.0f, area.getY() + 0.75f, area.getRight() - 8.0f, area.getY() + 0.75f, 1.0f);
}

static void drawDashes (juce::Graphics& g, juce::Rectangle<float> area, int count)
{
    g.setColour (juce::Colour (0xff6e6a5e).withAlpha (0.85f));
    const float dashW = 62.0f, dashH = 13.0f, gap = 26.0f;
    const float total = count * dashW + (count - 1) * gap;
    float x = area.getCentreX() - total * 0.5f;
    const float y = area.getCentreY() - dashH * 0.5f;
    for (int i = 0; i < count; ++i)
    {
        g.fillRect (x, y, dashW, dashH);
        x += dashW + gap;
    }
}

void NuReadEditor::drawKeyDisplay (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawHeroPanel (g, area, 0.5f, false);
    g.setColour (gold);
    g.setFont (juce::Font (17.0f, juce::Font::bold));
    g.drawText ("KEY", area.getX(), area.getY() + 18.0f, area.getWidth(), 24.0f,
                juce::Justification::centred);

    const auto st = processor.getState();
    auto keyRect = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 48.0f,
                                           area.getWidth() - 16.0f, 108.0f);
    auto chipRect = juce::Rectangle<float> (area.getCentreX() - 94.0f, area.getY() + 185.0f,
                                            188.0f, 38.0f);
    auto lineRect = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 158.0f,
                                            area.getWidth() - 16.0f, 24.0f);

    if (st == NuReadProcessor::State::Locked)
    {
        const auto read = processor.getRead();
        const auto& r = read.result;
        using Grade = NuReadProcessor::Grade;
        if (r.keyGrade == Grade::Weak || r.keyRoot < 0)
        {
            g.setColour (dimText);
            g.setFont (juce::Font (34.0f, juce::Font::bold));
            g.drawText ("CAN'T CALL THE KEY", keyRect, juce::Justification::centred);
            drawChip (g, chipRect, "WEAK READ", false);
            g.setColour (gold);
            g.setFont (juce::Font (12.5f));
            g.drawText (juce::String::fromUTF8 (
                            "Not enough clean signal \xe2\x80\x94 try a fuller section of the track."),
                        area.getX() + 6.0f, chipRect.getBottom() + 4.0f,
                        area.getWidth() - 12.0f, 18.0f, juce::Justification::centred);
        }
        else
        {
            const auto name = NuReadEngine::keyName (r.keyRoot, r.keyMinor);
            const float size = name.length() > 7 ? 58.0f : 68.0f;
            drawGlowText (g, name, keyRect, juce::Font (size, juce::Font::bold),
                          goldPale, juce::Justification::centred);
            if (r.keyGrade == Grade::Soft && r.runnerUpRoot >= 0)
            {
                g.setColour (gold);
                g.setFont (juce::Font (16.0f));
                g.drawText ("could be " + NuReadEngine::keyName (r.runnerUpRoot, r.runnerUpMinor),
                            lineRect, juce::Justification::centred);
            }
            drawChip (g, chipRect, NuReadProcessor::gradeText (r.keyGrade, false),
                      r.keyGrade == Grade::Strong);
        }
    }
    else if (st == NuReadProcessor::State::Analysing)
    {
        drawDashes (g, keyRect, 2);
        drawChip (g, chipRect, "NO READ", false);
    }
    else
    {
        drawDashes (g, keyRect, 2);
        drawChip (g, chipRect, "NO READ", false);
    }
}

void NuReadEditor::drawTempoDisplay (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawHeroPanel (g, area, 1.0f, true);
    g.setColour (gold);
    g.setFont (juce::Font (17.0f, juce::Font::bold));
    g.drawText ("TEMPO", area.getX(), area.getY() + 18.0f, area.getWidth(), 24.0f,
                juce::Justification::centred);

    const auto st = processor.getState();
    auto numRect = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 48.0f,
                                           area.getWidth() - 16.0f, 108.0f);
    auto partnerRect = juce::Rectangle<float> (area.getX() + 8.0f, area.getY() + 182.0f,
                                               area.getWidth() - 16.0f, 30.0f);

    if (st == NuReadProcessor::State::Locked)
    {
        const auto read = processor.getRead();
        const auto& r = read.result;
        using Grade = NuReadProcessor::Grade;
        if (r.tempoGrade == Grade::Weak || r.tempoBpm <= 0.0)
        {
            g.setColour (dimText);
            g.setFont (juce::Font (30.0f, juce::Font::bold));
            g.drawText ("CAN'T CALL THE TEMPO", numRect, juce::Justification::centred);
            auto pill = juce::Rectangle<float> (area.getCentreX() - 70.0f,
                                                partnerRect.getY() - 2.0f, 140.0f, 34.0f);
            drawChip (g, pill, "WEAK READ", false);
        }
        else
        {
            const int bpm = (int) std::round (r.tempoBpm);
            // Number + smaller BPM letters as ONE attributed line,
            // measured and centred by TextLayout (exact widths).
            auto makeLayout = [&] (juce::Colour col) {
                juce::AttributedString as;
                as.append (juce::String (bpm), juce::Font (84.0f, juce::Font::bold), col);
                as.append (" BPM", juce::Font (26.0f, juce::Font::bold), col);
                juce::TextLayout layout;
                layout.createLayout (as, 1000.0f);
                return layout;
            };
            const float lw = makeLayout (goldPale).getWidth();
            const float lh = makeLayout (goldPale).getHeight();
            auto layoutRect = juce::Rectangle<float> (area.getCentreX() - lw * 0.5f,
                                                      numRect.getCentreY() - lh * 0.5f, lw, lh);
            for (float dx : { -2.0f, 2.0f })
                for (float dy : { -2.0f, 2.0f })
                    makeLayout (goldPale.withAlpha (0.16f)).draw (g, layoutRect.translated (dx, dy));
            makeLayout (goldPale).draw (g, layoutRect);
            g.setColour (gold);
            g.setFont (juce::Font (17.0f));
            g.drawText (NuReadProcessor::partnerText (r), partnerRect,
                        juce::Justification::centred);
        }
    }
    else
    {
        drawDashes (g, numRect, 3);
        g.setColour (gold);
        g.setFont (juce::Font (17.0f));
        g.drawText (st == NuReadProcessor::State::Analysing ? "listening..." : "no tempo yet",
                    partnerRect, juce::Justification::centred);
    }
}

void NuReadEditor::drawAnalysisPanel (juce::Graphics& g, juce::Rectangle<float> area)
{
    drawHeroPanel (g, area, 1.0f, true);
    g.setColour (gold);
    g.setFont (juce::Font (14.0f, juce::Font::bold));
    g.drawText ("ANALYSIS", area.getX() + 14.0f, area.getY() + 7.0f, 140.0f, 18.0f,
                juce::Justification::centredLeft);

    const auto st = processor.getState();
    const auto src = processor.getSource();
    // Source chip — always matches the real source.
    if (src != NuReadProcessor::Source::None)
    {
        auto chip = juce::Rectangle<float> (area.getRight() - 142.0f, area.getY() + 5.0f,
                                            128.0f, 26.0f);
        drawChip (g, chip, src == NuReadProcessor::Source::File ? "DROPPED FILE" : "LIVE TRACK", true);
    }

    auto waveArea = juce::Rectangle<float> (area.getX() + 14.0f, area.getY() + 38.0f,
                                            area.getWidth() - 28.0f, 92.0f);
    const float centreY = waveArea.getCentreY();
    const auto peaks = processor.getDisplayPeaks();
    const bool hasWave = ! peaks.empty()
        && (st == NuReadProcessor::State::Locked || st == NuReadProcessor::State::Analysing);

    // Faint grid.
    g.setColour (juce::Colours::white.withAlpha (0.045f));
    for (int i = 1; i < 12; ++i)
    {
        const float x = waveArea.getX() + waveArea.getWidth() * (float) i / 12.0f;
        g.drawVerticalLine ((int) x, (int) waveArea.getY(), (int) waveArea.getBottom());
    }
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawHorizontalLine ((int) centreY, (int) waveArea.getX(), (int) waveArea.getRight());

    if (hasWave)
    {
        const int n = (int) peaks.size();
        const float binW = waveArea.getWidth() / (float) n;
        const float halfH = waveArea.getHeight() * 0.48f;
        for (int i = 0; i < n; ++i)
        {
            const float p = peaks[(size_t) i];
            if (p < 0.004f) continue;
            const float x = waveArea.getX() + (float) i * binW + binW * 0.5f;
            const float h = juce::jmin (p, 1.0f) * halfH;
            const float t = juce::jlimit (0.0f, 1.0f, std::sqrt (p) * 0.95f);
            if (p > 0.12f)
            {
                g.setColour (gold.withAlpha (0.10f));
                g.drawLine (x, centreY - h, x, centreY + h, binW + 1.5f);
            }
            g.setColour (goldLight.withAlpha (0.35f + 0.65f * t));
            g.drawLine (x, centreY - h, x, centreY + h, juce::jmax (1.0f, binW));
        }
    }
    else if (st == NuReadProcessor::State::Idle && src == NuReadProcessor::Source::None)
    {
        g.setColour (gold);
        g.setFont (juce::Font (16.0f, juce::Font::bold));
        g.drawText ("DROP A TRACK OR PRESS ANALYZE", waveArea, juce::Justification::centred);
    }

    // Track line.
    juce::String line;
    if (processor.getFormatError().isNotEmpty())
        line = processor.getFormatError();
    else if (st == NuReadProcessor::State::Locked)
    {
        const auto read = processor.getRead();
        const juce::String bullet = " " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " ";
        line = read.trackName + bullet + NuReadProcessor::formatDuration (read.durationSec);
    }
    else if (st == NuReadProcessor::State::Analysing)
    {
        if (src == NuReadProcessor::Source::Live)
        {
            const juce::String bullet = " " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " ";
            line = "Live Track" + bullet + NuReadProcessor::formatDuration (processor.getLiveSeconds());
        }
        else
            line = processor.getPendingTrackLine();
    }
    if (line.isNotEmpty())
    {
        g.setColour (ink);
        g.setFont (juce::Font (12.5f, juce::Font::bold));
        g.drawText (line, area.getX() + 14.0f, area.getBottom() - 24.0f,
                    area.getWidth() - 28.0f, 16.0f, juce::Justification::centredLeft);
    }
}

void NuReadEditor::paint (juce::Graphics& g)
{
    auto bounds = getLocalBounds().toFloat();
    {
        const auto& bg = faceBg();
        g.setOpacity (1.0f);
        g.drawImage (bg, 0.0f, 0.0f, bounds.getWidth(), bounds.getHeight(),
                     0, 0, bg.getWidth(), bg.getHeight());
    }
    // Gold frame at the approved stills' bounds (still 49,47 ->
    // 1872,1216 at 1920x1280, scaled): inset 26/24, bottom at 608 —
    // leaving the outer margin below it for the footer lines.
    auto frame = juce::Rectangle<float> (26.0f, 24.0f, 972.0f, 584.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (frame.translated (0.0f, 1.5f), 12.0f, 2.0f);
    g.setColour (gold.withAlpha (0.85f));
    g.drawRoundedRectangle (frame, 12.0f, 1.4f);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.drawLine (frame.getX() + 12.0f, frame.getY() + 0.75f,
                frame.getRight() - 12.0f, frame.getY() + 0.75f, 1.0f);

    // Title sits BELOW the frame's top trim, as in the stills (the
    // trim line passes above the glyphs, never through them).
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.setFont (juce::Font (juce::FontOptions ("DejaVu Serif", 38.0f, juce::Font::plain)));
    g.drawText ("NuRead", 0, 24, getWidth(), 42, juce::Justification::centred);
    g.setColour (gold);
    g.drawText ("NuRead", 0, 22, getWidth(), 42, juce::Justification::centred);
    g.setFont (juce::Font (juce::FontOptions ("DejaVu Serif", 13.0f, juce::Font::plain)));
    g.setColour (gold.withAlpha (0.9f));
    g.drawText ("by Nu Legacy", 0, 64, getWidth(), 16, juce::Justification::centred);

    drawStatePill (g);
    drawKeyDisplay (g, juce::Rectangle<float> (90.0f, 107.0f, 394.0f, 253.0f));
    drawTempoDisplay (g, juce::Rectangle<float> (548.0f, 107.0f, 386.0f, 253.0f));
    drawAnalysisPanel (g, juce::Rectangle<float> (90.0f, 381.0f, 844.0f, 161.0f));

    // Footer: BELOW/OUTSIDE the gold frame in the outer margin,
    // small light (non-bold) lettering, as in the approved stills.
    const juce::String bullet = " " + juce::String::charToString ((juce::juce_wchar) 0x2022) + " ";
    g.setColour (gold.withAlpha (0.85f));
    g.setFont (juce::Font (10.5f, juce::Font::plain));
    g.drawText ("KEY + TEMPO DETECTOR", 30, 617, 340, 14,
                juce::Justification::centredLeft);
    g.drawText ("NuRead v1.0.0" + bullet + "by Nu Legacy",
                getWidth() - 370, 617, 340, 14, juce::Justification::centredRight);

    // Screws at the stills' centres (scaled), fully inside the
    // frame, top-right clear of the state pill (pill right = 968,
    // screw left edge = 970).
    drawScrew (g, 41.0f, 34.0f);
    drawScrew (g, 980.0f, 35.0f);
    drawScrew (g, 41.0f, 597.0f);
    drawScrew (g, 980.0f, 598.0f);
}
