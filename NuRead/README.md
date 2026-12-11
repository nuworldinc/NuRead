# NuRead v1.0.0

The key + tempo detector by NuWorld Inc ("NuRead by Nu Legacy").
Working name — pending Evelyn's clearance, internal use only.

NuRead reads a track — a file dropped onto its window, or the live
track it sits on in the session — and reports two things honestly:
the **KEY**, always with its confidence (STRONG / SOFT / WEAK — a
weak read prints no key at all, only "CAN'T CALL THE KEY"), and the
**TEMPO**, always with its half-time partner stated on the readout
("or 70 half-time"). It is a pass-through analyzer: it never modifies
the audio (bit-exact in/out, bench check 1) and reports 0 latency.
There is no bypass pill — an analyzer has nothing to bypass; the
idle state (dashes, "NO READ", "no tempo yet") replaces it.

## Sources

- **DROPPED FILE** — drop an audio file anywhere on the window (or
  RE-ANALYZE an already loaded one). The whole file is decoded and
  analysed on a background thread; files longer than 10 minutes are
  read from their first 10 minutes (the track line still shows the
  file's real full duration).
- **LIVE TRACK** — press ANALYZE with nothing loaded (or sit NuRead
  on a track and play). The processor accumulates the last ~30 s of
  mono input in a ring buffer and runs incremental analyses as audio
  arrives (first incremental analysis at 4 s of audio, repeating
  every ~2 s of new audio until a read locks). A locked
  read **holds steady** — it changes only on RE-ANALYZE, a new
  source, or the live source genuinely stopping (several seconds of
  silence drops the face honestly back to idle dashes). The live
  track line reads "Live Track" plus the length read so far — a
  plugin cannot know the session's track name, so none is invented.

## Engine (Source/AnalysisEngine.h)

- **Key** — chromagram from a 4096-point STFT (hop 1024 at 48 kHz,
  scaled with sample rate). FFT bins map to the 12 pitch classes
  (log-frequency, A440) with HPCP-style folding: a partial at f also
  votes, weighted 1/h, for the fundamentals f/2, f/3, f/4 it could
  belong to, which folds harmonic energy back to fundamentals
  instead of letting every note's 3rd partial vote for its fifth.
  Assignment is **fractional**: each bin's weight splits between the
  two pitch classes straddling its exact pitch — rounding bins to
  the nearest semitone leaves dead pitch classes below ~200 Hz,
  where a 4096-bin grid is coarser than a semitone. Frames are
  energy-weighted; the first 12% of the track votes ×3 (tracks
  overwhelmingly state their tonic first — the prior that separates
  a key from its relative major/minor twin). A separate bass chroma
  comes from a **dedicated 16384-point FFT** over 50–300 Hz (the
  short FFT cannot resolve bass pitch classes at all; the bass line
  states the chord roots) and is blended in at 40%. All 24 keys are
  scored against the Krumhansl-Schmuckler profiles by Pearson
  correlation; best is the read, second-best is the runner-up
  ("could be E MINOR").
- **Key grades (shipped thresholds)** —
  STRONG: correlation ≥ 0.70 **and** margin over the runner-up
  ≥ 0.10 **and** diatonic coverage ≥ 6 of the key's 7 scale pitch
  classes present (a two-chord vamp touches ~4 pitch classes and
  caps at SOFT however tightly it fits one profile) **and** all
  four disambiguation gates agree with the winner: (a) **mode** —
  the mediant pitch class the winner's mode predicts outweighs the
  parallel mode's mediant by ≥ 1.25× in the full-band chroma
  (decides F# major vs F# minor on mediant evidence, not profile
  fit); (b) **bass tonic** — the bass chroma's share for the
  winner's tonic is ≥ 0.07 and ≥ 45% of the largest bass share (a
  tonic the bass contradicts cannot grade STRONG); (c) **relative
  rival** — the relative major/minor twin (same pitch collection)
  scores < 75% of the winner, else the tonic is underdetermined;
  (d) **dominant guard** — the winner-only distinguishing pitch
  evidence against the key a fifth below (for a major winner, its
  leading tone vs its minor seventh; for a minor winner, its minor
  third + minor sixth vs the major third + sixth) outweighs the
  rival-only evidence by ≥ 1.18×, so a dominant cannot pose as the
  tonic. Any gate disagreement caps the grade at SOFT — the KS
  winner is still shown as the best guess, honestly labelled.
  SOFT: correlation ≥ 0.55.
  WEAK: below that, or RMS < −50 dBFS, or < 3 s of usable audio, or
  a near-flat chroma above 300 Hz (peak share < 0.12), where
  pitched harmony lives and drums/noise leave it flat. A WEAK read
  reports **no key**, ever.
- **Tempo** — onset envelope = band-split spectral flux at ~100 fps
  (bins < 300 Hz at full weight — the kick/snare body carries the
  beat; higher bins at 0.45 — hats subdivide it). Autocorrelation
  over lags for 40–220 BPM. The autocorrelation peaks at every
  multiple of the beat period and the multiples often stand taller
  (a snare on 2 and 4 makes the pattern repeat every two beats), so
  the tempo is the **smallest lag whose [1,2,1]-smoothed peak
  reaches 80% of the tallest peak in range** — the fundamental
  period, not its echo — followed by an **octave-up correction**:
  while the winning lag's half carries ≥ 70% of the winner's
  support, the half wins (a two-beat snare pattern in a foreign
  timbre can push the true beat just under the 80% line — measured
  0.80–0.86 support on the failing material, while the
  eighth-note half-lag of a true beat never exceeds 0.62).
  Prominence = the winning lag's
  autocorrelation as a true correlation coefficient (peak /
  variance). STRONG needs prominence ≥ 0.32 and the track's two
  halves agreeing within 3%; SOFT needs ≥ 0.14; below that the read
  is WEAK ("CAN'T CALL THE TEMPO"). Key and tempo are graded
  independently — a weak key never drags a strong tempo down.
- **Partner line** — always the displayed (rounded) tempo ÷ 2,
  worded "or N half-time" (one decimal only when needed: 141 →
  "or 70.5 half-time"). Octave rule: if the winning raw pulse is
  below 80 BPM and its double is at least 85% as strongly supported
  in the autocorrelation, the musical tempo shown is the double and
  the partner is worded "or N double-time".

## File format support

**WAV / AIFF / FLAC / OGG / MP3 are decoded by NuRead itself, on
every platform.** WAV/AIFF/FLAC/OGG come from JUCE's basic formats;
MP3 comes from NuRead's built-in decoder — **minimp3** by lieff
(CC0 1.0, public domain; vendored under `Source/ThirdParty/minimp3/`,
see `THIRD-PARTY-NOTICES.md`) — registered ahead of the platform
formats, so an MP3 reads the same way on Windows, macOS, and Linux
and never depends on an operating-system MP3 reader.

**AAC is the one exception: it stays platform-dependent.** NuRead
carries no built-in AAC decoder, so an AAC/M4A file decodes only
where the platform supplies a reader (Windows/macOS system codecs;
a stock Linux build has none). That is stated plainly here rather
than papered over.

A file NuRead cannot decode is never faked: the track line shows
the file name + " — format not readable" and the face stays idle.

## State

No APVTS parameters (an analyzer has no audio controls; the buttons
call the processor directly). `getStateInformation` saves a locked
read — source, track name, duration, key + grade, runner-up, tempo +
grade + partner mode, and the waveform peaks (up to 1024 floats) —
so a reopened session shows the same held read (bench check 6).

## Build

JUCE 8 (shared dev-tree checkout), VST3 + Standalone, company
"NuWorld Inc", plugin code `NuRd`.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
```

## Harnesses (Tests/)

- `NuReadTest` — Duke's bench (pass-through bit-exact + latency 0;
  22-track key set with STRONG-accuracy and best-guess reporting;
  ambiguous set that must never produce a STRONG; tempo set at
  70–160 BPM plus a half-time-feel track; live-mode lock time and
  hold; state roundtrip; **MP3 fixture set** — real MP3 files under
  `Tests/fixtures/` (libmp3lame 192k encodings of Synth material)
  loaded through the processor's own built-in MP3 path and compared
  read-for-read against the identical PCM, with any grade flip
  reported). Material is synthetic ground truth rendered in code
  (Tests/Synth.h) — no shipped audio. `NuReadTest --file <path>`
  runs one real file through the processor and prints the locked
  read; `--make-fixtures <dir>` regenerates the fixture WAV sources.
- `NuReadShot <outDir>` — editor screenshots (idle / strong-read /
  soft-read / weak-read / live-track) from the real built editor,
  each read earned from generated material whose truth matches the
  face: G MAJOR at 140 BPM for the strong read, a dual-key vamp for
  the soft read, a drum-only loop for the weak read.
