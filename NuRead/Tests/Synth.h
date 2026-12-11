#pragma once
// Synthetic ground-truth material for the NuRead bench + shot harness.
// Everything is rendered in code — no shipped audio, no sample values
// on the face: the reads in the screenshots are earned from these.
#include <juce_core/juce_core.h>
#include <cmath>
#include <vector>

namespace Synth
{
    constexpr double SR = 48000.0;

    inline double midiFreq (int midi) { return 440.0 * std::pow (2.0, (midi - 69) / 12.0); }

    inline void addHarmonicTone (std::vector<float>& buf, double startSec, double durSec,
                                 int midi, float amp, double sr = SR)
    {
        const int i0 = (int) (startSec * sr);
        const int n = (int) (durSec * sr);
        const double f = midiFreq (midi);
        for (int i = 0; i < n && i0 + i < (int) buf.size(); ++i)
        {
            const double t = i / sr;
            const double env = juce::jmin (1.0, t / 0.02) * (0.85 + 0.15 * std::exp (-t / 0.4));
            double s = 0.0;
            for (int h = 1; h <= 8; ++h)
                s += std::sin (2.0 * juce::MathConstants<double>::pi * f * h * t) / h;
            buf[(size_t) (i0 + i)] += (float) (s * 0.45 * amp * env);
        }
    }

    inline void addBassTone (std::vector<float>& buf, double startSec, double durSec,
                             int midi, float amp, double sr = SR)
    {
        const int i0 = (int) (startSec * sr);
        const int n = (int) (durSec * sr);
        const double f = midiFreq (midi);
        for (int i = 0; i < n && i0 + i < (int) buf.size(); ++i)
        {
            const double t = i / sr;
            const double env = juce::jmin (1.0, t / 0.015);
            const double s = std::sin (2.0 * juce::MathConstants<double>::pi * f * t)
                           + 0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * f * 2.0 * t)
                           + 0.25 * std::sin (2.0 * juce::MathConstants<double>::pi * f * 3.0 * t);
            buf[(size_t) (i0 + i)] += (float) (s * amp * env);
        }
    }

    /** A tonal track: chord progression, 2 s per chord, harmonic-rich
        chord tones + bass on the chord root. Major: I V vi IV.
        Minor: i VI III VII. Root is a pitch class (0=C). */
    inline std::vector<float> tonalTrack (int rootPc, bool minor, double seconds,
                                          unsigned int seed = 7)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        (void) seed;
        const int rootMidi = 60 + rootPc; // around C4
        std::vector<std::vector<int>> prog;
        if (! minor)
            prog = { { 0, 4, 7 }, { 7, 11, 14 }, { 9, 12, 16 }, { 5, 9, 12 } };
        else
            prog = { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } };
        const double chordDur = 2.0;
        int ci = 0;
        for (double t = 0.0; t + chordDur <= seconds + 0.001; t += chordDur, ++ci)
        {
            const auto& chord = prog[(size_t) (ci % (int) prog.size())];
            addBassTone (buf, t, chordDur, rootMidi + chord[0] - 12, 0.42f);
            for (int tone : chord)
                addHarmonicTone (buf, t, chordDur, rootMidi + tone, 0.30f);
            // Melodic fifth/octave colour on top, still in-key.
            addHarmonicTone (buf, t + 1.0, 1.0, rootMidi + chord[0] + 12, 0.18f);
        }
        return buf;
    }

    /** Two-chord relative major/minor vamp (e.g. G major <-> E minor):
        the classic ambiguous case — the same pitch collection argued
        two ways. */
    inline std::vector<float> relativeVamp (int majorRootPc, double seconds)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        const int rootMidi = 60 + majorRootPc;
        const std::vector<std::vector<int>> prog = { { 0, 4, 7 }, { -3, 0, 4 } }; // I, vi
        const double chordDur = 1.0;
        int ci = 0;
        for (double t = 0.0; t + chordDur <= seconds + 0.001; t += chordDur, ++ci)
        {
            const auto& chord = prog[(size_t) (ci % 2)];
            addBassTone (buf, t, chordDur, rootMidi + chord[0] - 12, 0.40f);
            for (int tone : chord)
                addHarmonicTone (buf, t, chordDur, rootMidi + tone, 0.30f);
        }
        return buf;
    }

    inline void addKick (std::vector<float>& buf, double tSec, float amp, double sr = SR)
    {
        const int i0 = (int) (tSec * sr);
        const int n = (int) (0.16 * sr);
        double phase = 0.0;
        for (int i = 0; i < n && i0 + i < (int) buf.size(); ++i)
        {
            const double t = i / sr;
            const double f = 45.0 + 80.0 * std::exp (-t / 0.03);
            phase += 2.0 * juce::MathConstants<double>::pi * f / sr;
            buf[(size_t) (i0 + i)] += (float) (std::sin (phase) * amp * std::exp (-t / 0.055));
        }
    }

    inline void addNoiseBurst (std::vector<float>& buf, double tSec, double durSec,
                               float amp, unsigned int& lcg, bool highpass, double sr = SR)
    {
        const int i0 = (int) (tSec * sr);
        const int n = (int) (durSec * sr);
        float prev = 0.0f;
        for (int i = 0; i < n && i0 + i < (int) buf.size(); ++i)
        {
            lcg = lcg * 1664525u + 1013904223u;
            const float w = (float) (((double) (lcg >> 8) / 16777216.0) * 2.0 - 1.0);
            const float s = highpass ? (w - prev) : w;
            prev = w;
            const double env = std::exp (-(i / sr) / (durSec * 0.4));
            buf[(size_t) (i0 + i)] += (float) (s * amp * env);
        }
    }

    /** Beat track: kick on every beat, hats on 8ths (16ths when
        halfTimeFeel), snare noise on beats 2 and 4. */
    inline std::vector<float> beatTrack (double bpm, double seconds, bool halfTimeFeel = false,
                                         unsigned int seed = 99)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        unsigned int lcg = seed;
        const double beat = 60.0 / bpm;
        for (double t = 0.0; t < seconds; t += beat)
        {
            addKick (buf, t, 0.9f);
            const int beatIdx = (int) std::round (t / beat);
            if (beatIdx % 2 == 1)
                addNoiseBurst (buf, t, 0.12, 0.35f, lcg, false); // snare-ish
        }
        const double hatStep = halfTimeFeel ? beat / 4.0 : beat / 2.0;
        for (double t = 0.0; t < seconds; t += hatStep)
            addNoiseBurst (buf, t, 0.04, 0.16f, lcg, true);
        return buf;
    }

    /** Drum-only loop: kick + snare + hats, no pitched harmony — the
        tonal content is a low thump, not a key. */
    inline std::vector<float> drumOnly (double seconds, unsigned int seed = 5)
    {
        return beatTrack (100.0, seconds, false, seed);
    }

    inline std::vector<float> whiteNoise (double seconds, float amp, unsigned int seed = 3)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        unsigned int lcg = seed;
        for (auto& s : buf)
        {
            lcg = lcg * 1664525u + 1013904223u;
            s = (float) (((double) (lcg >> 8) / 16777216.0) * 2.0 - 1.0) * amp;
        }
        return buf;
    }

    inline std::vector<float> singleTone (int midi, double seconds, float amp = 0.5f)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        addHarmonicTone (buf, 0.0, seconds, midi, amp);
        return buf;
    }

    /** Tonal track WITH a beat at the given BPM (the shot-harness
        strong-read file: key and tempo in one track). A real produced
        song carries its harmony in more than block chords, so this
        also adds a chord-tone arpeggio melody at the beat rate — the
        truth is unchanged (same key, same tempo); the engine still
        has to find both. */
    inline std::vector<float> tonalWithBeat (int rootPc, bool minor, double bpm, double seconds)
    {
        auto buf = tonalTrack (rootPc, minor, seconds);
        auto beat = beatTrack (bpm, seconds);
        for (size_t i = 0; i < buf.size(); ++i) buf[i] = juce::jlimit (-0.95f, 0.95f, buf[i] * 0.85f + beat[i] * 0.5f);
        const int rootMidi = 60 + rootPc;
        std::vector<std::vector<int>> prog;
        if (! minor)
            prog = { { 0, 4, 7 }, { 7, 11, 14 }, { 9, 12, 16 }, { 5, 9, 12 } };
        else
            prog = { { 0, 3, 7 }, { 8, 12, 15 }, { 3, 7, 10 }, { 10, 14, 17 } };
        const double beatSec = 60.0 / bpm;
        const int arpPattern[4] = { 0, 1, 2, 1 };
        int step = 0;
        for (double t = 0.0; t + beatSec <= seconds; t += beatSec, ++step)
        {
            const int chordIdx = (int) (t / 2.0) % (int) prog.size();
            const auto& chord = prog[(size_t) chordIdx];
            const int tone = chord[(size_t) arpPattern[step % 4]];
            addHarmonicTone (buf, t, beatSec * 0.95, rootMidi + tone + 12, 0.20f);
        }
        for (auto& s : buf) s = juce::jlimit (-0.95f, 0.95f, s);
        return buf;
    }

    /** Tonic-heavy tonal track with a beat: the harmony sits on the
        tonic (I 4s, V 2s, I 4s, IV 2s, V 2s, I 2s, repeating) the way
        plenty of real songs do, with a chord-tone arpeggio at the
        beat rate. Used for the strong-read shot: the truth is the
        given key at the given BPM, stated the way a confident song
        states it. */
    inline std::vector<float> tonicHeavyWithBeat (int rootPc, bool minor, double bpm, double seconds)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        const int rootMidi = 60 + rootPc;
        struct Seg { std::vector<int> chord; double dur; };
        std::vector<Seg> segs;
        if (! minor)
            segs = { { { 0, 4, 7 }, 4.0 }, { { 7, 11, 14 }, 2.0 }, { { 0, 4, 7 }, 4.0 },
                     { { 5, 9, 12 }, 2.0 }, { { 7, 11, 14 }, 2.0 }, { { 0, 4, 7 }, 2.0 } };
        else
            segs = { { { 0, 3, 7 }, 4.0 }, { { 7, 10, 14 }, 2.0 }, { { 0, 3, 7 }, 4.0 },
                     { { 8, 12, 15 }, 2.0 }, { { 7, 10, 14 }, 2.0 }, { { 0, 3, 7 }, 2.0 } };
        double t = 0.0;
        size_t si = 0;
        while (t < seconds)
        {
            const auto& seg = segs[si % segs.size()];
            const double dur = juce::jmin (seg.dur, seconds - t);
            addBassTone (buf, t, dur, rootMidi + seg.chord[0] - 12, 0.42f);
            for (int tone : seg.chord)
                addHarmonicTone (buf, t, dur, rootMidi + tone, 0.30f);
            addHarmonicTone (buf, t + dur * 0.5, dur * 0.5, rootMidi + seg.chord[0] + 12, 0.18f);
            t += seg.dur;
            ++si;
        }
        auto beat = beatTrack (bpm, seconds);
        for (size_t i = 0; i < buf.size(); ++i) buf[i] = juce::jlimit (-0.95f, 0.95f, buf[i] * 0.85f + beat[i] * 0.5f);
        const double beatSec = 60.0 / bpm;
        const int arpPattern[4] = { 0, 1, 2, 1 };
        int step = 0;
        t = 0.0; si = 0;
        double segEnd = segs[0].dur;
        for (double bt = 0.0; bt + beatSec <= seconds; bt += beatSec, ++step)
        {
            while (bt >= segEnd && si + 1 < segs.size() * 64)
            {
                ++si;
                segEnd += segs[si % segs.size()].dur;
            }
            const auto& chord = segs[si % segs.size()].chord;
            addHarmonicTone (buf, bt, beatSec * 0.95, rootMidi + chord[(size_t) arpPattern[step % 4]] + 12, 0.20f);
        }
        for (auto& s : buf) s = juce::jlimit (-0.95f, 0.95f, s);
        return buf;
    }

    /** Dual-progression vamp for the SOFT shot: 4 s of the major
        key's progression, then 4 s of its relative minor's, three
        rounds — the track genuinely argues both keys, so an honest
        engine must answer with a small margin. */
    inline std::vector<float> dualKeyVamp (int majorRootPc, double seconds)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        const double segSec = 4.0;
        int seg = 0;
        for (double t = 0.0; t < seconds; t += segSec, ++seg)
        {
            const bool majorSeg = (seg % 2 == 0);
            auto part = tonalTrack (majorSeg ? majorRootPc : (majorRootPc + 9) % 12,
                                    ! majorSeg, segSec);
            const int i0 = (int) (t * SR);
            for (size_t i = 0; i < part.size() && i0 + (int) i < (int) buf.size(); ++i)
                buf[(size_t) (i0 + (int) i)] = part[i];
        }
        return buf;
    }

    /** Balanced relative major/minor track for the SOFT shot
        (replaces dualKeyVamp, which the fixed engine now honestly
        grades STRONG — its opening major segment takes the x3
        opening-edge vote and the two halves never truly balance).
        This material is built to be genuinely ambiguous:
          - six 2 s chords, all diatonic to BOTH the major key and
            its relative minor (one shared pitch collection, all 7
            pitch classes present, so coverage cannot settle it);
          - the cycle G — Em — C — Em — G — D (for root G) gives
            the two candidate tonics EQUAL bass time (2 chords
            each), so the bass channel splits its tonic evidence
            between the relative pair instead of crowning one;
          - neither candidate's distinguishing evidence dominates:
            the mediants / leading tones are just the shared
            collection argued two ways.
        An honest engine must answer SOFT with the relative twin
        as runner-up ("could be ..."). No beat track: the tempo
        side is whatever the 2 s chord changes earn on their own. */
    inline std::vector<float> balancedRelativeTrack (int majorRootPc, double seconds)
    {
        std::vector<float> buf ((size_t) (seconds * SR), 0.0f);
        const int rootMidi = 60 + majorRootPc;
        // Chord tone offsets from the major root + bass offset.
        struct Chord { std::vector<int> tones; int bass; };
        const std::vector<Chord> cycle = {
            { { 0, 4, 7 },   0 },   // I    (G)
            { { -3, 0, 4 }, -3 },   // vi   (Em) — relative tonic
            { { -7, -3, 0 }, -7 },  // IV   (C)  — VI in the minor
            { { -3, 0, 4 }, -3 },   // vi   (Em)
            { { 0, 4, 7 },   0 },   // I    (G)
            { { -5, -1, 2 }, -5 },  // V    (D)  — VII in the minor
        };
        const double chordDur = 2.0;
        int ci = 0;
        for (double t = 0.0; t + chordDur <= seconds + 0.001; t += chordDur, ++ci)
        {
            const auto& chord = cycle[(size_t) (ci % (int) cycle.size())];
            addBassTone (buf, t, chordDur, rootMidi + chord.bass - 12, 0.40f);
            for (int tone : chord.tones)
                addHarmonicTone (buf, t, chordDur, rootMidi + tone, 0.30f);
        }
        return buf;
    }

    /** Write a mono buffer as a 16-bit WAV file (shot/test harness). */
    inline bool writeWav (const juce::File& file, const std::vector<float>& mono, double sr = SR)
    {
        juce::AudioBuffer<float> buf (1, (int) mono.size());
        buf.copyFrom (0, 0, mono.data(), (int) mono.size());
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (
            wav.createWriterFor (new juce::FileOutputStream (file), sr, 1, 16, {}, 0));
        if (writer == nullptr) return false;
        return writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
    }

    /** Feed a mono buffer through a processor as stereo, in blocks. */
    template <typename Proc>
    inline void feedLive (Proc& p, const std::vector<float>& mono, int blockSize = 512)
    {
        juce::AudioBuffer<float> buf (2, blockSize);
        juce::MidiBuffer midi;
        for (size_t pos = 0; pos < mono.size(); pos += (size_t) blockSize)
        {
            const int n = juce::jmin (blockSize, (int) (mono.size() - pos));
            buf.setSize (2, n, false, false, true);
            for (int i = 0; i < n; ++i)
            {
                buf.setSample (0, i, mono[pos + (size_t) i]);
                buf.setSample (1, i, mono[pos + (size_t) i]);
            }
            p.processBlock (buf, midi);
        }
    }
}
