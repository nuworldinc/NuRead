#pragma once

#include "PluginProcessor.h"

//==============================================================================
/** NuRead editor — built to the approved v1 face (face--nuread-v1.png /
    face--nuread-v1--idle.png, 1920x1280, scaled x 1024/1920, y 640/1280):
    black brushed metal + polished gold, serif "NuRead / by Nu Legacy"
    title, state pill top-right (LISTENING / IDLE — an indicator, never
    a button), two hero displays (KEY left, TEMPO right) with the
    confidence chip as part of the readout, ANALYSIS window with the
    real waveform, source chip and track line, and exactly two
    controls: ANALYZE (small pill, lit on idle — the way in) and
    RE-ANALYZE (large wide gold button, disabled on idle). No knobs,
    no sliders, NO bypass pill — an analyzer has nothing to bypass;
    the idle state replaces it. Metalwork is extracted from the
    approved still (Assets/extract_assets.py); every readout is drawn
    in code from real engine state. Files can be dropped anywhere on
    the window to start a file read. */
class NuReadEditor : public juce::AudioProcessorEditor,
                     private juce::Timer,
                     public juce::FileDragAndDropTarget
{
public:
    explicit NuReadEditor (NuReadProcessor& p);
    ~NuReadEditor() override = default;

    void paint (juce::Graphics& g) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    int getTimerCallCountForTest() const { return timerCallCount; }
    void refreshStateForTest() { timerCallback(); }
    int timerCallCount = 0;

private:
    void timerCallback() override;
    void drawHeroPanel (juce::Graphics& g, juce::Rectangle<float> area,
                        float sheen = 1.0f, bool diagonalBand = false);
    void drawKeyDisplay (juce::Graphics& g, juce::Rectangle<float> area);
    void drawTempoDisplay (juce::Graphics& g, juce::Rectangle<float> area);
    void drawAnalysisPanel (juce::Graphics& g, juce::Rectangle<float> area);
    void drawStatePill (juce::Graphics& g);
    void drawChip (juce::Graphics& g, juce::Rectangle<float> r,
                   const juce::String& text, bool lit);
    void drawScrew (juce::Graphics& g, float cx, float cy);
    void drawGlowText (juce::Graphics& g, const juce::String& text,
                       juce::Rectangle<float> area, juce::Font font,
                       juce::Colour colour, juce::Justification just);

    NuReadProcessor& processor;

    juce::TextButton analyzeButton { "ANALYZE" };
    juce::TextButton reanalyzeButton { "RE-ANALYZE" };

    float pulsePhase = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NuReadEditor)
};
