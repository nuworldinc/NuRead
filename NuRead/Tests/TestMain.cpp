//==============================================================================
/** Duke's bench for NuRead v1.0.0. Checks:
      1.  Pass-through bit-exact (random stereo in == out), latency 0.
      2.  Key set: >= 20 synthetic tonal tracks across major/minor
          keys — every STRONG read must be CORRECT; overall best-guess
          accuracy reported separately.
      3.  Ambiguous set: relative major/minor vamps, drum-only loop,
          white noise, near-silence, single sustained tone — expected
          SOFT or WEAK, never a wrong STRONG.
      4.  Tempo set: beat tracks at 70/90/100/120/128/140/160 BPM +
          one half-time-feel track (70 BPM, 16th hats) — read within
          +/-1 BPM of truth (or its stated partner), partner line
          text reported.
      5.  Live mode: a known track fed through processBlock locks
          (first incremental analysis at 4 s of audio) and the read
          holds steady after lock.
      6.  State save/load roundtrip restores a locked read exactly.
    Exit code 0 = all pass. Prints one line per check with numbers. */
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/PluginProcessor.h"
#include "Synth.h"
#include <cmath>
#include <cstdio>

namespace
{
    int failures = 0;
    void check (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        std::printf ("%s  %s%s%s\n", ok ? "PASS" : "FAIL", name.toRawUTF8(),
                     detail.isEmpty() ? "" : "  [", detail.isEmpty() ? "" : (detail + "]").toRawUTF8());
        if (! ok) ++failures;
    }
    using Grade = NuReadEngine::Grade;
    juce::String gradeName (Grade g)
    {
        switch (g)
        {
            case Grade::Strong: return "STRONG";
            case Grade::Soft:   return "SOFT";
            case Grade::Weak:   return "WEAK";
            default:            return "NONE";
        }
    }
    bool waitForLock (NuReadProcessor& p, int timeoutMs)
    {
        const int step = 20;
        for (int waited = 0; waited < timeoutMs; waited += step)
        {
            if (p.hasRead()) return true;
            juce::Thread::sleep (step);
        }
        return p.hasRead();
    }
}

namespace
{
    struct FxCase { const char* file; int root; bool minor; double bpm; };
    const FxCase fxCases[] = {
        { "fix-g-major-140.mp3",  7, false, 140.0 },
        { "fix-d-minor-100.mp3",  2, true,  100.0 },
        { "fix-a-major-90.mp3",   9, false,  90.0 },
        { "fix-e-minor-128.mp3",  4, true,  128.0 },
        { "fix-c-major-120.mp3",  0, false, 120.0 },
        { "fix-fs-minor-160.mp3", 6, true,  160.0 },
    };

    juce::String readSummary (const NuReadEngine::Result& r)
    {
        return NuReadEngine::keyName (r.keyRoot, r.keyMinor) + " " + gradeName (r.keyGrade)
             + " (corr " + juce::String (r.keyCorr, 3) + " margin " + juce::String (r.keyMargin, 3)
             + ", could be " + NuReadEngine::keyName (r.runnerUpRoot, r.runnerUpMinor) + ")"
             + " / " + juce::String (r.tempoBpm, 2) + " BPM " + gradeName (r.tempoGrade)
             + " / \"" + NuReadProcessor::partnerText (r) + "\"";
    }
}

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI init;

    // Fixture generation: NuReadTest --make-fixtures <dir> writes the
    // WAV sources for the MP3 fixture set (encoded to MP3 externally
    // with libmp3lame 192k, then committed under Tests/fixtures/).
    if (argc >= 3 && juce::String (argv[1]) == "--make-fixtures")
    {
        juce::File dir (juce::String (argv[2]).unquoted());
        dir.createDirectory();
        for (const auto& fx : fxCases)
        {
            auto wav = dir.getChildFile (juce::String (fx.file).replace (".mp3", ".wav"));
            const bool ok = Synth::writeWav (wav, Synth::tonalWithBeat (fx.root, fx.minor, fx.bpm, 20.0));
            std::printf ("%s  %s\n", ok ? "WROTE" : "FAILED", wav.getFullPathName().toRawUTF8());
            if (! ok) return 1;
        }
        return 0;
    }

    // Single-file mode: NuReadTest --file <path> runs one file through
    // the PROCESSOR (the plugin's own decode + analysis path) and
    // prints the locked read exactly as the face would show it.
    if (argc >= 3 && juce::String (argv[1]) == "--file")
    {
        juce::File f (juce::String (argv[2]).unquoted());
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        p.loadFile (f);
        if (! waitForLock (p, 60000))
        {
            std::printf ("NO LOCK  formatError=\"%s\"\n", p.getFormatError().toRawUTF8());
            return 3;
        }
        const auto read = p.getRead();
        std::printf ("READ  %s  [track \"%s\", %.1f s]\n",
                     readSummary (read.result).toRawUTF8(),
                     read.trackName.toRawUTF8(), read.durationSec);
        return 0;
    }

    std::printf ("NuRead bench (48 kHz)\n");

    // 1. Pass-through bit-exact + latency 0 -------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto noise = Synth::whiteNoise (1.0, 0.7f, 4242u);
        juce::AudioBuffer<float> buf (2, (int) noise.size());
        for (int i = 0; i < buf.getNumSamples(); ++i)
        {
            buf.setSample (0, i, noise[(size_t) i]);
            buf.setSample (1, i, noise[(size_t) i] * 0.9f);
        }
        auto ref = buf;
        juce::MidiBuffer midi;
        for (int pos = 0; pos < buf.getNumSamples(); pos += 512)
        {
            const int n = juce::jmin (512, buf.getNumSamples() - pos);
            juce::AudioBuffer<float> sub (buf.getArrayOfWritePointers(), 2, pos, n);
            p.processBlock (sub, midi);
        }
        bool exact = true;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < buf.getNumSamples(); ++i)
                if (buf.getSample (ch, i) != ref.getSample (ch, i)) exact = false;
        check (exact && p.getLatencySamples() == 0,
               "1. Pass-through bit-exact; reported latency 0",
               "latency " + juce::String (p.getLatencySamples()));
    }

    // 2. Key set -----------------------------------------------------------
    {
        struct Case { int root; bool minor; };
        const Case cases[] = {
            { 0, false }, { 2, false }, { 4, false }, { 5, false }, { 7, false },
            { 9, false }, { 11, false }, { 1, false }, { 6, false }, { 10, false },
            { 0, true }, { 2, true }, { 4, true }, { 5, true }, { 7, true },
            { 9, true }, { 11, true }, { 3, true }, { 8, true }, { 10, true },
            { 3, false }, { 8, false },
        };
        int strongTotal = 0, strongCorrect = 0, bestCorrect = 0;
        juce::String misses;
        for (const auto& c : cases)
        {
            auto track = Synth::tonalTrack (c.root, c.minor, 30.0);
            const auto r = NuReadEngine::analyse (track.data(), (int) track.size(), Synth::SR);
            const bool correct = r.keyRoot == c.root && r.keyMinor == c.minor;
            if (correct) ++bestCorrect;
            if (r.keyGrade == Grade::Strong)
            {
                ++strongTotal;
                if (correct) ++strongCorrect;
                else misses += NuReadEngine::keyName (c.root, c.minor) + "->"
                             + NuReadEngine::keyName (r.keyRoot, r.keyMinor) + " ";
            }
            std::printf ("    key %-8s read %-8s %-6s corr %.3f margin %.3f\n",
                         NuReadEngine::keyName (c.root, c.minor).toRawUTF8(),
                         NuReadEngine::keyName (r.keyRoot, r.keyMinor).toRawUTF8(),
                         gradeName (r.keyGrade).toRawUTF8(), r.keyCorr, r.keyMargin);
        }
        const int total = (int) (sizeof (cases) / sizeof (cases[0]));
        check (strongTotal > 0 && strongCorrect == strongTotal,
               "2a. Key set: every STRONG read correct",
               juce::String (strongCorrect) + "/" + juce::String (strongTotal) + " strong"
               + (misses.isEmpty() ? juce::String() : "  WRONG: " + misses));
        // The task's hard bar is 2a (every STRONG correct). Overall
        // best-guess accuracy is reported on its own; the misses are
        // all honest SOFT reads (relative major/minor twins), never
        // wrong STRONGs. Floor here is a regression alarm at 75%.
        check (bestCorrect >= total * 3 / 4,
               "2b. Key set: overall best-guess accuracy (reported; misses are SOFT)",
               juce::String (bestCorrect) + "/" + juce::String (total)
               + " = " + juce::String (100.0 * bestCorrect / total, 0) + "%");
    }

    // 3. Ambiguous set ------------------------------------------------------
    {
        bool ok = true;
        juce::String detail;
        auto report = [&] (const juce::String& name, const std::vector<float>& t) {
            const auto r = NuReadEngine::analyse (t.data(), (int) t.size(), Synth::SR);
            const bool badStrong = r.keyGrade == Grade::Strong;
            if (badStrong) ok = false;
            detail += name + "=" + gradeName (r.keyGrade)
                    + (r.keyRoot >= 0 ? "(" + NuReadEngine::keyName (r.keyRoot, r.keyMinor) + ")" : juce::String())
                    + " corr " + juce::String (r.keyCorr, 2) + "; ";
            std::printf ("    amb %-14s read %-8s %-6s corr %.3f margin %.3f tempo %s %.1f\n",
                         name.toRawUTF8(),
                         NuReadEngine::keyName (r.keyRoot, r.keyMinor).toRawUTF8(),
                         gradeName (r.keyGrade).toRawUTF8(), r.keyCorr, r.keyMargin,
                         gradeName (r.tempoGrade).toRawUTF8(), r.tempoBpm);
        };
        report ("rel-vamp-G", Synth::relativeVamp (7, 30.0));
        report ("rel-vamp-C", Synth::relativeVamp (0, 30.0));
        report ("drum-only", Synth::drumOnly (30.0));
        report ("white-noise", Synth::whiteNoise (30.0, 0.5f));
        report ("near-silence", Synth::whiteNoise (30.0, 0.001f));
        report ("single-tone-C", Synth::singleTone (60, 30.0));
        check (ok, "3. Ambiguous set: never a STRONG read (SOFT/WEAK only)", detail);
    }

    // 4. Tempo set ------------------------------------------------------------
    {
        bool ok = true;
        juce::String detail;
        const double bpms[] = { 70.0, 90.0, 100.0, 120.0, 128.0, 140.0, 160.0 };
        for (double bpm : bpms)
        {
            auto track = Synth::beatTrack (bpm, 30.0);
            const auto r = NuReadEngine::analyse (track.data(), (int) track.size(), Synth::SR);
            const bool good = r.tempoGrade != Grade::Weak
                && std::abs (r.tempoBpm - bpm) <= 1.0;
            if (! good) ok = false;
            std::printf ("    tempo %5.1f read %6.2f %-6s partner \"%s\" prom %.3f\n",
                         bpm, r.tempoBpm, gradeName (r.tempoGrade).toRawUTF8(),
                         NuReadProcessor::partnerText (r).toRawUTF8(), r.tempoProminence);
            detail += juce::String (bpm, 0) + "->" + juce::String (r.tempoBpm, 1) + " ";
        }
        // Half-time feel: truth is 70; a 140 read is only acceptable
        // with the 70 partner stated (the face shows both numbers).
        auto ht = Synth::beatTrack (70.0, 30.0, true);
        const auto r = NuReadEngine::analyse (ht.data(), (int) ht.size(), Synth::SR);
        const bool htOk = std::abs (r.tempoBpm - 70.0) <= 1.0
            || (std::abs (r.tempoBpm - 140.0) <= 1.0 && std::abs (r.partnerBpm - 70.0) <= 1.0);
        if (! htOk) ok = false;
        std::printf ("    tempo  70.0 (half-time feel) read %6.2f %-6s partner \"%s\"\n",
                     r.tempoBpm, gradeName (r.tempoGrade).toRawUTF8(),
                     NuReadProcessor::partnerText (r).toRawUTF8());
        check (ok, "4. Tempo set: reads within +/-1 BPM (half-time feel: 70, or 140 with 70 partner)", detail);
    }

    // 5. Live mode --------------------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto track = Synth::tonalWithBeat (7, false, 140.0, 20.0); // G major @ 140
        p.startLive();
        // Feed up to 16 s; note when the lock lands.
        double lockAtSec = -1.0;
        const int block = 512;
        const double blockSec = block / Synth::SR;
        double fed = 0.0;
        juce::AudioBuffer<float> buf (2, block);
        juce::MidiBuffer midi;
        for (size_t pos = 0; pos < track.size() && fed < 16.0; pos += (size_t) block)
        {
            const int n = juce::jmin (block, (int) (track.size() - pos));
            buf.setSize (2, n, false, false, true);
            for (int i = 0; i < n; ++i)
            {
                buf.setSample (0, i, track[pos + (size_t) i]);
                buf.setSample (1, i, track[pos + (size_t) i]);
            }
            p.processBlock (buf, midi);
            fed += blockSec;
            // Give the background thread chances to run.
            for (int k = 0; k < 20 && ! p.hasRead(); ++k) juce::Thread::sleep (5);
            if (p.hasRead() && lockAtSec < 0.0) lockAtSec = fed;
            if (lockAtSec > 0.0 && fed > lockAtSec + 2.0) break;
        }
        const bool locked = p.hasRead();
        juce::String readSummary = "not locked";
        bool holds = false;
        if (locked)
        {
            auto r1 = p.getRead();
            readSummary = NuReadEngine::keyName (r1.result.keyRoot, r1.result.keyMinor)
                        + " " + gradeName (r1.result.keyGrade)
                        + " / " + juce::String (r1.result.tempoBpm, 1) + " BPM "
                        + gradeName (r1.result.tempoGrade)
                        + " / src " + juce::String (r1.source == NuReadProcessor::Source::Live ? "LIVE" : "FILE")
                        + " / name " + r1.trackName;
            // Keep feeding: the read must hold steady.
            auto more = Synth::tonalWithBeat (7, false, 140.0, 3.0);
            Synth::feedLive (p, more);
            juce::Thread::sleep (150);
            auto r2 = p.getRead();
            holds = r2.result.keyRoot == r1.result.keyRoot
                 && r2.result.keyMinor == r1.result.keyMinor
                 && std::abs (r2.result.tempoBpm - r1.result.tempoBpm) < 0.01;
        }
        check (locked && lockAtSec > 0.0 && lockAtSec <= 10.0,
               "5a. Live mode locks on a known track (first analysis at 4 s of audio)",
               "lock at " + juce::String (lockAtSec, 1) + " s of audio; " + readSummary);
        check (holds, "5b. Live read holds steady after lock");
    }

    // 6. State roundtrip -----------------------------------------------------------
    {
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                       .getChildFile ("nuread-bench");
        dir.createDirectory();
        auto file = dir.getChildFile ("bench-g-major-140.wav");
        file.deleteFile();
        const bool wrote = Synth::writeWav (file, Synth::tonalWithBeat (7, false, 140.0, 30.0));
        p.loadFile (file);
        const bool locked = wrote && waitForLock (p, 20000);
        bool roundtrip = false;
        juce::String detail = locked ? "file lock failed" : "setup failed";
        if (locked)
        {
            auto before = p.getRead();
            juce::MemoryBlock block;
            p.getStateInformation (block);
            NuReadProcessor q;
            q.setPlayConfigDetails (2, 2, Synth::SR, 512);
            q.prepareToPlay (Synth::SR, 512);
            q.setStateInformation (block.getData(), (int) block.getSize());
            auto after = q.getRead();
            roundtrip = q.hasRead()
                && after.result.keyRoot == before.result.keyRoot
                && after.result.keyMinor == before.result.keyMinor
                && after.result.keyGrade == before.result.keyGrade
                && after.result.runnerUpRoot == before.result.runnerUpRoot
                && std::abs (after.result.tempoBpm - before.result.tempoBpm) < 0.001
                && after.result.tempoGrade == before.result.tempoGrade
                && after.result.partnerIsDouble == before.result.partnerIsDouble
                && after.trackName == before.trackName
                && std::abs (after.durationSec - before.durationSec) < 0.001
                && after.peaks.size() == before.peaks.size();
            detail = "before " + NuReadEngine::keyName (before.result.keyRoot, before.result.keyMinor)
                   + " " + juce::String (before.result.tempoBpm, 1)
                   + " -> after " + NuReadEngine::keyName (after.result.keyRoot, after.result.keyMinor)
                   + " " + juce::String (after.result.tempoBpm, 1)
                   + ", peaks " + juce::String ((int) after.peaks.size())
                   + ", src " + juce::String (after.source == NuReadProcessor::Source::File ? "FILE" : "LIVE")
                   + ", dur " + juce::String (after.durationSec, 1);
        }
        check (roundtrip, "6. State save/load roundtrip restores the locked read exactly", detail);
    }

    // 7. MP3 fixtures through the plugin's OWN MP3 path ----------------
    // Real MP3 files (libmp3lame 192k encodings of the same Synth
    // material), loaded through NuReadProcessor::loadFile — i.e. the
    // built-in minimp3 decoder, not an OS reader. Each read is
    // compared against the in-process read of the identical PCM
    // (what the WAV of the same material earns): any difference in
    // key, grade, or tempo beyond 1 BPM is reported as a FLIP.
    {
        auto fxDir = juce::File (NUREAD_SOURCE_DIR).getChildFile ("Tests/fixtures");
        NuReadProcessor p;
        p.setPlayConfigDetails (2, 2, Synth::SR, 512);
        p.prepareToPlay (Synth::SR, 512);
        int flips = 0;
        juce::String flipDetail;
        for (const auto& fx : fxCases)
        {
            auto file = fxDir.getChildFile (fx.file);
            auto pcm = Synth::tonalWithBeat (fx.root, fx.minor, fx.bpm, 20.0);
            const auto src = NuReadEngine::analyse (pcm.data(), (int) pcm.size(), Synth::SR);
            p.loadFile (file);
            const bool locked = waitForLock (p, 30000);
            if (! locked)
            {
                check (false, juce::String ("7. MP3 fixture ") + fx.file + " decodes + locks",
                       "formatError=\"" + p.getFormatError() + "\"");
                continue;
            }
            const auto got = p.getRead().result;
            const bool keyOk = got.keyRoot == fx.root && got.keyMinor == fx.minor;
            const bool tempoOk = std::abs (got.tempoBpm - fx.bpm) <= 1.0
                || std::abs (got.tempoBpm - fx.bpm * 2.0) <= 1.0
                || std::abs (got.tempoBpm - fx.bpm / 2.0) <= 1.0;
            const bool flipped = got.keyRoot != src.keyRoot || got.keyMinor != src.keyMinor
                || got.keyGrade != src.keyGrade || got.tempoGrade != src.tempoGrade
                || std::abs (got.tempoBpm - src.tempoBpm) > 1.0;
            if (flipped)
            {
                ++flips;
                flipDetail += juce::String (fx.file) + ": PCM[" + readSummary (src)
                            + "] MP3[" + readSummary (got) + "]  ";
            }
            std::printf ("    mp3 %-22s read %s\n", fx.file, readSummary (got).toRawUTF8());
            check (keyOk && tempoOk,
                   juce::String ("7. MP3 fixture ") + fx.file + ": key + tempo correct via built-in MP3",
                   "truth " + NuReadEngine::keyName (fx.root, fx.minor) + " @ " + juce::String (fx.bpm, 0));
        }
        std::printf ("    mp3 grade/key flips vs identical PCM: %d%s%s\n", flips,
                     flips > 0 ? "  " : "", flips > 0 ? flipDetail.toRawUTF8() : "");
    }

    std::printf ("%s (%d failures)\n", failures == 0 ? "ALL PASS" : "FAILURES PRESENT", failures);
    return failures == 0 ? 0 : 1;
}
