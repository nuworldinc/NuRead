#pragma once

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include <vector>
#include <cmath>

//==============================================================================
/** NuRead analysis engine (Duke's spec, Victor's build).

    KEY: chromagram from a 4096-point STFT (hop 1024 at 48 kHz, scaled
    with sample rate), FFT bins mapped to the 12 pitch classes
    (log-frequency, A440) with FRACTIONAL assignment — each bin's
    weight splits between the two pitch classes straddling its exact
    pitch (rounding bins to the nearest semitone leaves dead pitch
    classes below ~200 Hz, where a 4096-bin grid is coarser than a
    semitone). Frames energy-weighted, accumulated over the whole
    read. A separate bass chroma comes from a dedicated 16384-point
    FFT (the short FFT cannot resolve bass pitch classes at all) and
    blends in at 40%. All 24 keys scored against the
    Krumhansl-Schmuckler profiles by Pearson correlation. Best = read,
    second = runner-up.

    Grades (shipped thresholds, tuned at the bench — see Tests):
      STRONG  best correlation >= 0.70 AND margin over runner-up
              >= 0.10 AND diatonic coverage: >= 6 of the best key's 7
              scale pitch classes actually present in the chroma (a
              two-chord vamp touches ~4 pitch classes and caps at
              SOFT however tightly it fits one profile) AND the
              disambiguation gates all agree with the winner (mode
              mediant evidence, bass tonic support, relative-rival
              distance, dominant distinguishing evidence — see the
              gates in analyse()). Any gate disagreement caps the
              grade at SOFT: the KS winner is still the best guess
              shown, but it is not claimed strong.
      SOFT    best correlation >= 0.55 (a plausible tonal centre, but
              the margin, correlation, coverage or gates are not
              strong-grade)
      WEAK    below that, or RMS < -50 dBFS, or < 3 s of usable audio,
              or a near-flat high-band chroma (above 300 Hz — no
              tonal centre: drums / noise). A WEAK read reports NO
              key, ever.

    TEMPO: onset envelope = band-split spectral flux at ~100 fps
    (low band < 300 Hz at full weight — the kick/snare body carries
    the beat; high band at 0.45 — hats subdivide it), autocorrelation
    over lags for 40-220 BPM. The autocorrelation peaks at every
    multiple of the beat period and the multiples often stand taller
    (a snare on 2 and 4 makes the pattern repeat every two beats), so
    the tempo is the SMALLEST lag whose [1,2,1]-smoothed peak reaches
    80% of the tallest peak in range — the fundamental period, not its
    echo — followed by an octave-up correction: while the winning
    lag's half carries >= 70% of its support, the half wins (a
    two-beat snare pattern in a foreign timbre can push the true beat
    just under the 80% line; the eighth-note half-lag of a true beat
    never reaches 70%). Prominence = the winning lag's
    autocorrelation as a true correlation coefficient (peak /
    variance). Partner line: half-time by default; if the winning raw
    pulse is below 80 BPM and its double is at least 85% as strongly
    supported, the musical (double) tempo is shown and the partner is
    worded double-time.
      STRONG  sharp autocorrelation peak AND the two halves of the
              track agree within 3 %
      SOFT    a peak is present but ambiguous / halves disagree
      WEAK    no periodicity (prominence below floor) — no tempo shown.
*/
namespace NuReadEngine
{
    enum class Grade { None, Weak, Soft, Strong };

    struct Result
    {
        // Key
        int keyRoot = -1;              // 0..11 pitch class of the best key
        bool keyMinor = false;
        Grade keyGrade = Grade::None;
        int runnerUpRoot = -1;
        bool runnerUpMinor = false;
        double keyCorr = 0.0, keyMargin = 0.0;
        // Tempo
        double tempoBpm = 0.0;         // the tempo shown on the face
        Grade tempoGrade = Grade::None;
        bool partnerIsDouble = false;  // false: partner = tempo/2 "half-time"
        double partnerBpm = 0.0;
        double tempoProminence = 0.0;
    };

    inline juce::String keyName (int root, bool minor)
    {
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F",
                                       "F#", "G", "G#", "A", "A#", "B" };
        if (root < 0) return {};
        return juce::String (names[root % 12]) + (minor ? " MINOR" : " MAJOR");
    }

    // Shipped grade thresholds (documented in README.md).
    constexpr double strongCorrFloor   = 0.70;
    constexpr double strongMarginFloor = 0.10;
    constexpr double softCorrFloor     = 0.55;
    constexpr double weakRmsFloor      = 0.0032; // ~ -50 dBFS
    constexpr double minKeySeconds     = 3.0;
    constexpr double tempoStrongProm   = 0.32;
    constexpr double tempoSoftProm     = 0.14;

    inline double pearson (const std::array<double, 12>& a, const std::array<double, 12>& b)
    {
        double ma = 0.0, mb = 0.0;
        for (int i = 0; i < 12; ++i) { ma += a[(size_t) i]; mb += b[(size_t) i]; }
        ma /= 12.0; mb /= 12.0;
        double num = 0.0, da = 0.0, db = 0.0;
        for (int i = 0; i < 12; ++i)
        {
            const double x = a[(size_t) i] - ma, y = b[(size_t) i] - mb;
            num += x * y; da += x * x; db += y * y;
        }
        if (da <= 1.0e-12 || db <= 1.0e-12) return 0.0;
        return num / std::sqrt (da * db);
    }

    inline Result analyse (const float* mono, int numSamples, double sampleRate)
    {
        Result res;
        if (mono == nullptr || numSamples <= 0 || sampleRate <= 0.0)
        {
            res.keyGrade = Grade::Weak; res.tempoGrade = Grade::Weak;
            return res;
        }
        const double seconds = numSamples / sampleRate;

        double sumSq = 0.0;
        for (int i = 0; i < numSamples; ++i) sumSq += (double) mono[i] * mono[i];
        const double rms = std::sqrt (sumSq / numSamples);

        //================ KEY: chromagram =================================
        {
            const int fftOrder = 12;                       // 4096
            const int fftSize = 1 << fftOrder;
            const int hop = juce::jmax (256, (int) std::round (1024.0 * sampleRate / 48000.0));
            juce::dsp::FFT fft (fftOrder);
            std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
            std::array<double, 12> chroma {};
            chroma.fill (0.0);
            // Bass chroma (55-250 Hz) is tracked separately and blended
            // in: the bass line states the chord roots, and roots are
            // what separate a key from its relative major/minor twin.
            std::array<double, 12> bassChroma {};
            bassChroma.fill (0.0);
            double bassWeight = 0.0;
            // High-band chroma (>= 300 Hz) is the tonal-centre guard:
            // pitched harmony lives there; drums and noise leave it
            // near-flat, which forces a WEAK key read.
            std::array<double, 12> hiChroma {};
            hiChroma.fill (0.0);
            double hiWeight = 0.0;
            double totalWeight = 0.0;

            std::vector<float> window ((size_t) fftSize);
            for (int i = 0; i < fftSize; ++i)
                window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (
                    2.0 * juce::MathConstants<double>::pi * i / (fftSize - 1));

            for (int start = 0; start + fftSize <= numSamples; start += hop)
            {
                std::fill (fftData.begin(), fftData.end(), 0.0f);
                double frameEnergy = 0.0;
                for (int i = 0; i < fftSize; ++i)
                {
                    const float s = mono[start + i] * window[(size_t) i];
                    fftData[(size_t) i] = s;
                    frameEnergy += (double) s * s;
                }
                if (frameEnergy < 1.0e-9) continue;
                fft.performFrequencyOnlyForwardTransform (fftData.data());
                double frameWeight = 0.0;
                std::array<double, 12> frameChroma {};
                frameChroma.fill (0.0);
                for (int bin = 1; bin < fftSize / 2; ++bin)
                {
                    const double freq = bin * sampleRate / fftSize;
                    if (freq < 55.0 || freq > 4200.0) continue;
                    const double mag = fftData[(size_t) bin];
                    if (mag <= 0.0) continue;
                    // HPCP-style folding: a partial at f is evidence
                    // for the pitch class of f itself AND, weighted
                    // 1/h, for the fundamentals it could belong to
                    // (f/2, f/3, f/4). Folding harmonic energy back to
                    // fundamentals sharpens the chroma of real
                    // harmonic tones instead of letting every note's
                    // 3rd partial vote for its fifth.
                    for (int h = 1; h <= 4; ++h)
                    {
                        const double f0 = freq / h;
                        if (f0 < 55.0) break;
                        const double midi = 69.0 + 12.0 * std::log2 (f0 / 440.0);
                        // Fractional pitch-class assignment: split
                        // the weight between the two pitch classes
                        // straddling the exact pitch. Rounding each
                        // FFT bin to its nearest semitone leaves
                        // "dead" pitch classes at low frequencies
                        // (a 4096-bin grid is coarser than a semitone
                        // below ~200 Hz, so e.g. D collects no bin at
                        // all around D3) and lets window leakage vote
                        // wholesale for a neighbouring pitch class.
                        const double fl = std::floor (midi);
                        const double frac = midi - fl;
                        const int pc0 = ((int) fl % 12 + 12) % 12;
                        const int pc1 = (pc0 + 1) % 12;
                        const double wgt = mag / h;
                        frameChroma[(size_t) pc0] += wgt * (1.0 - frac);
                        frameChroma[(size_t) pc1] += wgt * frac;
                        frameWeight += wgt;
                    }
                }
                if (frameWeight <= 0.0) continue;
                // Opening emphasis: tracks overwhelmingly state their
                // tonic first, so the first ~12% of frames vote x3 —
                // the prior that separates a key from its relative
                // major/minor twin when the pitch collection is shared.
                const double posFrac = numSamples > 0 ? (double) start / numSamples : 0.0;
                const double edge = posFrac < 0.12 ? 3.0 : 1.0;
                const double w = std::sqrt (frameWeight) * edge;
                for (int pc = 0; pc < 12; ++pc)
                    chroma[(size_t) pc] += frameChroma[(size_t) pc] / frameWeight * w;
                totalWeight += w;

                // High-band chroma from the same frame (the bass
                // chroma has its own long-FFT pass below).
                double hW = 0.0;
                std::array<double, 12> hFrame {};
                hFrame.fill (0.0);
                for (int bin = 1; bin < fftSize / 2; ++bin)
                {
                    const double freq = bin * sampleRate / fftSize;
                    if (freq < 300.0 || freq > 4200.0) continue;
                    const double mag = fftData[(size_t) bin];
                    if (mag <= 0.0) continue;
                    const double midi = 69.0 + 12.0 * std::log2 (freq / 440.0);
                    const double fl = std::floor (midi);
                    const double frac = midi - fl;
                    const int pc0 = ((int) fl % 12 + 12) % 12;
                    hFrame[(size_t) pc0] += mag * (1.0 - frac);
                    hFrame[(size_t) ((pc0 + 1) % 12)] += mag * frac;
                    hW += mag;
                }
                if (hW > 0.0)
                {
                    const double hw = std::sqrt (hW);
                    for (int pc = 0; pc < 12; ++pc)
                        hiChroma[(size_t) pc] += hFrame[(size_t) pc] / hW * hw;
                    hiWeight += hw;
                }
            }

            // Bass chroma pass: a dedicated 16384-point FFT. Below
            // ~250 Hz a semitone is narrower than a 4096-FFT bin, so
            // the short FFT cannot resolve bass pitch classes at
            // all (whole classes collect no bin; leakage votes for
            // neighbours). The long FFT resolves them, and the
            // fractional assignment keeps leakage split honestly.
            // This channel is the tonic-evidence channel: the bass
            // states chord roots (and, walking, their thirds).
            {
                const int bOrder = 14;                     // 16384
                const int bSize = 1 << bOrder;
                const int bHop = juce::jmax (1024, (int) std::round (4096.0 * sampleRate / 48000.0));
                juce::dsp::FFT bFft (bOrder);
                std::vector<float> bData ((size_t) bSize * 2, 0.0f);
                std::vector<float> bWin ((size_t) bSize);
                for (int i = 0; i < bSize; ++i)
                    bWin[(size_t) i] = 0.5f - 0.5f * (float) std::cos (
                        2.0 * juce::MathConstants<double>::pi * i / (bSize - 1));
                for (int start = 0; start + bSize <= numSamples; start += bHop)
                {
                    std::fill (bData.begin(), bData.end(), 0.0f);
                    double frameEnergy = 0.0;
                    for (int i = 0; i < bSize; ++i)
                    {
                        const float s = mono[start + i] * bWin[(size_t) i];
                        bData[(size_t) i] = s;
                        frameEnergy += (double) s * s;
                    }
                    if (frameEnergy < 1.0e-9) continue;
                    bFft.performFrequencyOnlyForwardTransform (bData.data());
                    std::array<double, 12> bFrame {};
                    bFrame.fill (0.0);
                    double bW = 0.0;
                    for (int bin = 1; bin < bSize / 2; ++bin)
                    {
                        const double freq = bin * sampleRate / bSize;
                        if (freq < 50.0 || freq > 300.0) continue;
                        const double mag = bData[(size_t) bin];
                        if (mag <= 0.0) continue;
                        const double midi = 69.0 + 12.0 * std::log2 (freq / 440.0);
                        const double fl = std::floor (midi);
                        const double frac = midi - fl;
                        const int pc0 = ((int) fl % 12 + 12) % 12;
                        bFrame[(size_t) pc0] += mag * (1.0 - frac);
                        bFrame[(size_t) ((pc0 + 1) % 12)] += mag * frac;
                        bW += mag;
                    }
                    if (bW <= 0.0) continue;
                    const double posFrac = numSamples > 0 ? (double) start / numSamples : 0.0;
                    const double edge = posFrac < 0.12 ? 3.0 : 1.0;
                    const double bw = std::sqrt (bW) * edge;
                    for (int pc = 0; pc < 12; ++pc)
                        bassChroma[(size_t) pc] += bFrame[(size_t) pc] / bW * bw;
                    bassWeight += bw;
                }
            }

            std::array<double, 12> rawChroma {}; rawChroma.fill (0.0); // pre-blend chroma, kept for the grading gates
            bool weak = (rms < weakRmsFloor) || (seconds < minKeySeconds) || totalWeight <= 0.0;
            double chromaSum = 0.0;
            if (totalWeight > 0.0)
            {
                for (int pc = 0; pc < 12; ++pc)
                {
                    chroma[(size_t) pc] /= totalWeight;
                    chromaSum += chroma[(size_t) pc];
                }
                // (No full-band flatness gate: a kick drum's pitch
                // sweep concentrates the full-band chroma MORE than
                // some real tonal tracks, so peak share full-band
                // separates nothing. The high-band guard below is
                // the tonal-centre test.)
                rawChroma = chroma; // pre-blend, normalised
                // Blend the bass chroma in (roots separate relatives).
                if (bassWeight > 0.0)
                    for (int pc = 0; pc < 12; ++pc)
                        chroma[(size_t) pc] = 0.60 * chroma[(size_t) pc]
                                            + 0.40 * bassChroma[(size_t) pc] / bassWeight;
                // High-band guard: no pitched harmony above 300 Hz
                // (drums / noise leave it flat) means no key to call.
                if (hiWeight > 0.0)
                {
                    double hMax = 0.0, hSum = 0.0;
                    for (int pc = 0; pc < 12; ++pc)
                    {
                        hiChroma[(size_t) pc] /= hiWeight;
                        hMax = juce::jmax (hMax, hiChroma[(size_t) pc]);
                        hSum += hiChroma[(size_t) pc];
                    }
                    // Threshold recalibrated for the fractional
                    // pitch-class assignment (which spreads each
                    // bin across two classes and lowers every peak):
                    // tonal tracks measure >= 0.130 peak share in
                    // the high band, drums / noise <= 0.110.
                    if (hSum > 0.0 && hMax / hSum < 0.12) weak = true;
                }
                else weak = true;
            }

            static const std::array<double, 12> ksMajor =
                { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
            static const std::array<double, 12> ksMinor =
                { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };

            double best = -2.0, second = -2.0;
            int bestRoot = -1, secondRoot = -1;
            bool bestMinor = false, secondMinor = false;
            std::array<double, 24> scoresAll {};
            scoresAll.fill (-2.0);
            if (! weak)
            {
                for (int mode = 0; mode < 2; ++mode)
                {
                    const auto& profile = mode == 0 ? ksMajor : ksMinor;
                    for (int root = 0; root < 12; ++root)
                    {
                        std::array<double, 12> rotated {};
                        for (int i = 0; i < 12; ++i)
                            rotated[(size_t) i] = chroma[(size_t) ((root + i) % 12)];
                        const double c = pearson (rotated, profile);
                        scoresAll[(size_t) (mode * 12 + root)] = c;
                        if (c > best)
                        {
                            second = best; secondRoot = bestRoot; secondMinor = bestMinor;
                            best = c; bestRoot = root; bestMinor = (mode == 1);
                        }
                        else if (c > second)
                        {
                            second = c; secondRoot = root; secondMinor = (mode == 1);
                        }
                    }
                }
            }
            res.keyCorr = juce::jmax (0.0, best);
            res.keyMargin = best - second;
            res.runnerUpRoot = secondRoot; res.runnerUpMinor = secondMinor;
            // Diatonic coverage gate for STRONG: a confident key
            // claim needs the track to actually USE the key's scale
            // (>= 6 of its 7 diatonic pitch classes present at >= 4%
            // of the chroma). A two-chord vamp touches only ~4 pitch
            // classes — it can fit one key's profile tightly and
            // still be genuinely ambiguous, so it caps at SOFT.
            int diatonicPresent = 0;
            if (bestRoot >= 0 && chromaSum > 0.0)
            {
                static const int majorScale[7] = { 0, 2, 4, 5, 7, 9, 11 };
                static const int minorScale[7] = { 0, 2, 3, 5, 7, 8, 10 };
                const int* scale = bestMinor ? minorScale : majorScale;
                for (int d = 0; d < 7; ++d)
                {
                    const int pc = (bestRoot + scale[d]) % 12;
                    if (chroma[(size_t) pc] >= 0.04 * chromaSum) ++diatonicPresent;
                }
            }
            //====== Disambiguation gates for STRONG ===================
            // The KS correlation is the prior, not the verdict: a
            // STRONG claim additionally requires the independent
            // evidence channels to AGREE with the KS winner. Any
            // disagreement caps the grade at SOFT (the KS winner is
            // still shown, with its runner-up). The channels:
            //  (a) MODE: for the winner's tonic, the mediant pitch
            //      class the winner's mode predicts (major third
            //      for major, minor third for minor) must clearly
            //      outweigh the parallel mode's mediant in the
            //      full-band chroma. Parallel pairs (F# major vs
            //      F# minor) are decided by this evidence, not by
            //      profile fit alone.
            //  (b) BASS TONIC: the long-FFT bass chroma must
            //      actually support the winner's tonic — a tonic
            //      the bass contradicts (near-absent, or dwarfed
            //      by another root) cannot grade STRONG.
            //  (c) RELATIVE RIVAL: a major key and its relative
            //      minor share the whole pitch collection, so when
            //      the relative twin scores within 75% of the
            //      winner the tonic is genuinely underdetermined
            //      by the collection and the read caps at SOFT.
            //  (d) DOMINANT GUARD: see the code below — the
            //      winner-only distinguishing pitch evidence
            //      against the key a fifth below must clearly
            //      outweigh the rival-only evidence, so a dominant
            //      cannot pose as the tonic.
            int gateFailMask = 0; // bits: 1=mode 2=bass 4=relative 8=dominant
            {
                if (bestRoot >= 0 && bassWeight > 0.0)
                {
                    std::array<double, 12> bassNorm {};
                    double bMax = 0.0;
                    for (int pc = 0; pc < 12; ++pc)
                    {
                        bassNorm[(size_t) pc] = bassChroma[(size_t) pc] / bassWeight;
                        bMax = juce::jmax (bMax, bassNorm[(size_t) pc]);
                    }
                    auto ev = [&] (int pc) { return rawChroma[(size_t) ((pc % 12 + 12) % 12)]; };
                    const double medFor     = bestMinor ? ev (bestRoot + 3) : ev (bestRoot + 4);
                    const double medAgainst = bestMinor ? ev (bestRoot + 4) : ev (bestRoot + 3);
                    if (medFor < 1.25 * medAgainst) gateFailMask |= 1;
                    if (bassNorm[(size_t) bestRoot] < 0.07
                        || bassNorm[(size_t) bestRoot] < 0.45 * bMax) gateFailMask |= 2;
                    const int relRoot = bestMinor ? (bestRoot + 3) % 12 : (bestRoot + 9) % 12;
                    const int relMode = bestMinor ? 0 : 1;
                    if (scoresAll[(size_t) (relMode * 12 + relRoot)] >= 0.75 * best) gateFailMask |= 4;
                    //  (d) DOMINANT GUARD: the winner may be the
                    //      dominant of the true key (a I–IV–V–I in B
                    //      reads as F# when the V chord's profile
                    //      fit outvotes the tonic's). The key a
                    //      fifth below the winner differs from the
                    //      winner by exactly the distinguishing
                    //      pitch classes — for a major winner, its
                    //      leading tone (winner-only) vs its minor
                    //      seventh (the fifth-below key's fourth
                    //      degree); for a minor winner, its minor
                    //      third + minor sixth vs the major third +
                    //      major sixth of the fifth-below major key.
                    //      STRONG requires the winner-only evidence
                    //      to clearly outweigh the rival-only
                    //      evidence.
                    double winOnly = 0.0, rivalOnly = 0.0;
                    if (bestMinor)
                    {
                        winOnly   = ev (bestRoot + 3) + ev (bestRoot + 8);
                        rivalOnly = ev (bestRoot + 4) + ev (bestRoot + 9);
                    }
                    else
                    {
                        winOnly   = ev (bestRoot + 11);
                        rivalOnly = ev (bestRoot + 10);
                    }
                    if (winOnly < 1.18 * rivalOnly) gateFailMask |= 8;
                }
            }
            const bool gatesOk = (gateFailMask == 0);
            if (weak || best < softCorrFloor)
            {
                res.keyGrade = Grade::Weak;
                res.keyRoot = -1;
            }
            else if (best >= strongCorrFloor && res.keyMargin >= strongMarginFloor
                     && diatonicPresent >= 6 && gatesOk)
            {
                res.keyGrade = Grade::Strong;
                res.keyRoot = bestRoot; res.keyMinor = bestMinor;
            }
            else
            {
                res.keyGrade = Grade::Soft;
                res.keyRoot = bestRoot; res.keyMinor = bestMinor;
            }
        }

        //================ TEMPO: onset flux + autocorrelation =============
        {
            const int fftOrder = 11;                       // 2048
            const int fftSize = 1 << fftOrder;
            const int hop = juce::jmax (128, (int) std::round (512.0 * sampleRate / 48000.0));
            const double frameRate = sampleRate / hop;     // ~100 fps
            const int numFrames = numSamples > fftSize ? (numSamples - fftSize) / hop + 1 : 0;
            juce::dsp::FFT fft (fftOrder);
            std::vector<float> fftData ((size_t) fftSize * 2, 0.0f);
            std::vector<float> window ((size_t) fftSize);
            for (int i = 0; i < fftSize; ++i)
                window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (
                    2.0 * juce::MathConstants<double>::pi * i / (fftSize - 1));
            std::vector<double> flux ((size_t) juce::jmax (0, numFrames), 0.0);
            std::vector<float> prevMag ((size_t) fftSize / 2, 0.0f);
            for (int f = 0; f < numFrames; ++f)
            {
                const int start = f * hop;
                std::fill (fftData.begin(), fftData.end(), 0.0f);
                for (int i = 0; i < fftSize; ++i)
                    fftData[(size_t) i] = mono[start + i] * window[(size_t) i];
                fft.performFrequencyOnlyForwardTransform (fftData.data());
                // Band-split flux: the low band (kick / snare body)
                // carries the beat; the high band (hats) subdivides
                // it. Weighting the low band up keeps an 8th-note hat
                // pattern from out-voting the kick's true period.
                double flLow = 0.0, flHigh = 0.0;
                for (int bin = 1; bin < fftSize / 2; ++bin)
                {
                    const double d = (double) fftData[(size_t) bin] - prevMag[(size_t) bin];
                    prevMag[(size_t) bin] = fftData[(size_t) bin];
                    if (d <= 0.0) continue;
                    const double freq = bin * sampleRate / fftSize;
                    if (freq < 300.0) flLow += d; else flHigh += d;
                }
                flux[(size_t) f] = flLow + 0.45 * flHigh;
            }

            bool doubleSupported = false;
            auto estimateTempo = [&] (const std::vector<double>& env, double& promOut) -> double
            {
                const int n = (int) env.size();
                promOut = 0.0;
                if (n < 64) return 0.0;
                double mean = 0.0;
                for (double v : env) mean += v;
                mean /= n;
                const int minLag = juce::jmax (2, (int) std::ceil (60.0 * frameRate / 220.0));
                const int maxLag = juce::jmin (n / 2, (int) std::ceil (60.0 * frameRate / 40.0));
                if (maxLag <= minLag) return 0.0;
                std::vector<double> ac ((size_t) maxLag + 1, 0.0);
                for (int lag = minLag; lag <= maxLag; ++lag)
                {
                    double acc = 0.0;
                    for (int i = 0; i + lag < n; ++i)
                        acc += (env[(size_t) i] - mean) * (env[(size_t) (i + lag)] - mean);
                    ac[(size_t) lag] = acc / (n - lag); // unbiased
                }
                // Fundamental-period rule: the autocorrelation peaks
                // at every multiple of the beat period, and the
                // multiples often stand TALLER than the fundamental
                // (a snare on 2 and 4 makes the flux pattern repeat
                // every two beats, not one). So the tempo is the
                // SMALLEST lag whose autocorrelation peak reaches
                // 85% of the tallest peak in range — the beat itself,
                // not its echo at two or three beats.
                // Selection runs on a [1,2,1]-smoothed autocorrelation:
                // a fractional-frame period (90 BPM = 62.5 frames)
                // splits its peak across two lags, while its integer
                // double (125) concentrates — smoothing levels that.
                auto sac = [&] (int lag) {
                    double v = 2.0 * ac[(size_t) lag];
                    if (lag > minLag) v += ac[(size_t) (lag - 1)];
                    if (lag < maxLag) v += ac[(size_t) (lag + 1)];
                    return v;
                };
                double maxAc = -1.0e18;
                int argmaxLag = -1;
                for (int lag = minLag; lag <= maxLag; ++lag)
                    if (sac (lag) > maxAc) { maxAc = sac (lag); argmaxLag = lag; }
                int bestLag = argmaxLag;
                for (int lag = minLag; lag <= maxLag; ++lag)
                {
                    const bool localMax = (lag == minLag || sac (lag) >= sac (lag - 1))
                                       && (lag == maxLag || sac (lag) >= sac (lag + 1));
                    if (localMax && sac (lag) >= 0.80 * maxAc) { bestLag = lag; break; }
                }
                // Octave-up correction: a strong two-beat pattern
                // (snare on 2 and 4, in a timbre far from the
                // kick's) makes the autocorrelation peak at TWO
                // beats, with the true beat lag close behind —
                // close enough that the 80% rule above can miss it
                // by a hair (measured: the true lag holds 0.80 /
                // 0.83 / 0.86 of the two-beat peak on the failing
                // material, while on correctly-read tracks the
                // half-lag — the eighth-note lag — holds at most
                // 0.62). So: while the winning lag's half carries
                // at least 70% of the winner's support, take the
                // half. The low band corroborates on the failing
                // material (its true-beat support is 0.96–1.06 of
                // the two-beat peak — the kick still states the
                // beat even when the combined flux prefers two).
                for (int iter = 0; iter < 2; ++iter)
                {
                    if (bestLag < 2 * minLag) break;
                    const int half = bestLag / 2;
                    int bestHalf = -1;
                    double bestHalfVal = -1.0e18;
                    for (int l = juce::jmax (minLag, half - 2); l <= juce::jmin (maxLag, half + 2); ++l)
                        if (sac (l) > bestHalfVal) { bestHalfVal = sac (l); bestHalf = l; }
                    if (bestHalf > 0 && bestHalfVal >= 0.70 * sac (bestLag))
                        bestLag = bestHalf;
                    else
                        break;
                }
                if (bestLag < 0) return 0.0;
                // Double-time support: the raw pulse's double is at
                // least 85% as strong as the pulse itself (used by
                // the caller's octave rule for sub-80 BPM winners).
                if (bestLag / 2 >= minLag && sac (bestLag / 2) >= 0.85 * sac (bestLag))
                    doubleSupported = true;
                // Prominence = the autocorrelation at the winning lag
                // as a true correlation coefficient (peak / variance):
                // ~1 for a metronomic track, ~0 for rubato / noise.
                double var = 0.0;
                for (double v : env) var += (v - mean) * (v - mean);
                var /= n;
                promOut = var > 1.0e-12 ? juce::jlimit (0.0, 1.0, ac[(size_t) bestLag] / var) : 0.0;
                // Parabolic refinement around the peak lag.
                double refined = bestLag;
                if (bestLag > minLag && bestLag < maxLag)
                {
                    const double a = ac[(size_t) (bestLag - 1)], b = ac[(size_t) bestLag],
                               c = ac[(size_t) (bestLag + 1)];
                    const double denom = a - 2.0 * b + c;
                    if (std::abs (denom) > 1.0e-12)
                        refined = bestLag + juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / denom);
                }
                return 60.0 * frameRate / refined;
            };

            double prom = 0.0;
            const double bpm = estimateTempo (flux, prom);
            const bool fullDoubleSupported = doubleSupported;
            res.tempoProminence = prom;
            if (bpm <= 0.0 || prom < tempoSoftProm || rms < weakRmsFloor || seconds < 2.0)
            {
                res.tempoGrade = Grade::Weak;
                res.tempoBpm = 0.0;
            }
            else
            {
                // Consistency: the two halves should agree.
                bool halvesAgree = false;
                if (flux.size() > 128)
                {
                    const size_t half = flux.size() / 2;
                    std::vector<double> h1 (flux.begin(), flux.begin() + (long) half);
                    std::vector<double> h2 (flux.begin() + (long) half, flux.end());
                    double p1 = 0.0, p2 = 0.0;
                    const double b1 = estimateTempo (h1, p1);
                    const double b2 = estimateTempo (h2, p2);
                    if (b1 > 0.0 && b2 > 0.0)
                    {
                        double ratio = b1 / b2;
                        if (ratio < 1.0) ratio = 1.0 / ratio;
                        if (ratio > 1.9 && ratio < 2.1) ratio /= 2.0; // octave twins agree
                        halvesAgree = ratio < 1.03;
                    }
                }
                res.tempoGrade = (prom >= tempoStrongProm && halvesAgree)
                                   ? Grade::Strong : Grade::Soft;
                res.tempoBpm = bpm;
                // Partner + octave rule (spec): the partner is the
                // shown tempo / 2, worded half-time — UNLESS the
                // winning raw pulse sits below the musical range
                // (< 80 BPM) and its double is at least 85% as
                // strongly supported in the autocorrelation, in which
                // case the musical tempo is the double and the raw
                // pulse becomes the partner, worded double-time.
                res.partnerIsDouble = false;
                res.partnerBpm = bpm / 2.0;
                if (bpm < 80.0 && fullDoubleSupported)
                {
                    res.tempoBpm = bpm * 2.0;
                    res.partnerIsDouble = true;
                    res.partnerBpm = bpm;
                }
            }
        }
        return res;
    }

    /** Waveform peaks for the face: `bins` peak magnitudes, oldest first. */
    inline std::vector<float> computePeaks (const float* mono, int numSamples, int bins = 512)
    {
        std::vector<float> peaks ((size_t) bins, 0.0f);
        if (mono == nullptr || numSamples <= 0) return peaks;
        for (int b = 0; b < bins; ++b)
        {
            const int i0 = (int) ((long long) b * numSamples / bins);
            const int i1 = (int) ((long long) (b + 1) * numSamples / bins);
            float pk = 0.0f;
            for (int i = i0; i < i1; ++i) pk = juce::jmax (pk, std::abs (mono[i]));
            peaks[(size_t) b] = pk;
        }
        return peaks;
    }
}
