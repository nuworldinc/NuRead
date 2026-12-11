//==============================================================================
/** Renders the REAL NuRead editor (from the built plugin code) to PNGs
    for the face pass:
      idle.png        — fresh plugin, no source (the idle still).
      strong-read.png — a generated file whose truth is G MAJOR at
                        140 BPM, dropped + analysed for real: the face
                        must earn "G MAJOR / STRONG READ / 140 /
                        or 70 half-time / DROPPED FILE".
      soft-read.png   — a balanced relative major/minor track
                        (Synth::balancedRelativeTrack: shared pitch
                        collection, bass time split evenly between
                        the two candidate tonics) that honestly
                        grades SOFT with the runner-up line visible.
      weak-read.png   — a drum-only file: "CAN'T CALL THE KEY" +
                        WEAK READ + the canonical line.
      live-track.png  — live-mode lock (LIVE TRACK chip).
    Usage: NuReadShot <outDir> */
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "Synth.h"
#include <cstdio>

static bool snap (juce::AudioProcessorEditor& ed, const juce::File& file)
{
    auto img = ed.createComponentSnapshot (ed.getLocalBounds(), false, 1.0f);
    file.deleteFile();
    juce::FileOutputStream stream (file);
    if (! stream.openedOk()) return false;
    juce::PNGImageFormat png;
    return png.writeImageToStream (img, stream);
}

static bool waitForLock (NuReadProcessor& p, int timeoutMs)
{
    for (int waited = 0; waited < timeoutMs; waited += 25)
    {
        if (p.hasRead()) return true;
        juce::Thread::sleep (25);
    }
    return p.hasRead();
}

static juce::String describe (NuReadProcessor& p)
{
    if (! p.hasRead()) return "NO READ";
    const auto r = p.getRead();
    return NuReadEngine::keyName (r.result.keyRoot, r.result.keyMinor)
         + " / " + NuReadProcessor::gradeText (r.result.keyGrade, false)
         + " (corr " + juce::String (r.result.keyCorr, 3)
         + " margin " + juce::String (r.result.keyMargin, 3) + ")"
         + " / " + juce::String (r.result.tempoBpm, 1) + " BPM"
         + " / \"" + NuReadProcessor::partnerText (r.result) + "\""
         + " / " + r.trackName;
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc < 2) { std::printf ("usage: NuReadShot <outDir>\n"); return 2; }
    juce::File dir (juce::String (argv[1]).unquoted());
    dir.createDirectory();
    auto tmp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("nuread-shots");
    tmp.createDirectory();

    int failures = 0;
    auto shot = [&] (NuReadProcessor& p, const char* name) {
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        if (ed == nullptr) { std::printf ("shot %s FAILED (no editor)\n", name); ++failures; return; }
        ed->setSize (1024, 640);
        for (int t = 0; t < 3; ++t) ((NuReadEditor*) ed.get())->refreshStateForTest();
        const bool ok = snap (*ed, dir.getChildFile (name));
        std::printf ("shot %-16s %s  (%s)\n", name, ok ? "OK" : "FAILED", describe (p).toRawUTF8());
        if (! ok) ++failures;
    };

    // idle ------------------------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        shot (p, "idle.png");
    }

    // strong read: G MAJOR @ 140 BPM, dropped file ---------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto f = tmp.getChildFile ("shot-strong-g-major-140.wav");
        f.deleteFile();
        Synth::writeWav (f, Synth::tonalWithBeat (7, false, 140.0, 30.0));
        p.loadFile (f);
        if (! waitForLock (p, 20000)) { std::printf ("strong read never locked\n"); ++failures; }
        shot (p, "strong-read.png");
    }

    // soft read: relative vamp ------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto f = tmp.getChildFile ("shot-soft-balanced-relative.wav");
        f.deleteFile();
        Synth::writeWav (f, Synth::balancedRelativeTrack (7, 24.0));
        p.loadFile (f);
        if (! waitForLock (p, 20000)) { std::printf ("soft read never locked\n"); ++failures; }
        shot (p, "soft-read.png");
    }

    // weak read: drum-only ------------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto f = tmp.getChildFile ("shot-weak-drums.wav");
        f.deleteFile();
        Synth::writeWav (f, Synth::drumOnly (30.0));
        p.loadFile (f);
        if (! waitForLock (p, 20000)) { std::printf ("weak read never locked\n"); ++failures; }
        shot (p, "weak-read.png");
    }

    // live track ------------------------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        p.startLive();
        auto track = Synth::tonalWithBeat (7, false, 140.0, 18.0);
        // Feed in chunks, letting the background thread analyse.
        const size_t chunk = 48000; // 1 s
        for (size_t pos = 0; pos < track.size() && ! p.hasRead(); pos += chunk)
        {
            const int n = juce::jmin ((int) chunk, (int) (track.size() - pos));
            std::vector<float> slice (track.begin() + (long) pos, track.begin() + (long) (pos + (size_t) n));
            Synth::feedLive (p, slice);
            for (int k = 0; k < 40 && ! p.hasRead(); ++k) juce::Thread::sleep (10);
        }
        if (! p.hasRead()) { std::printf ("live read never locked\n"); ++failures; }
        shot (p, "live-track.png");
    }

    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL SHOTS OK" : "SHOT FAILURES", failures);
    return failures == 0 ? 0 : 1;
}
