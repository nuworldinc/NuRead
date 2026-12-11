#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "AnalysisEngine.h"
#include <vector>

//==============================================================================
/**
    NuRead v1.0.0 — standalone key + tempo reader. "NuRead by Nu Legacy",
    NuWorld Inc. A pass-through analyzer: processBlock NEVER modifies
    the audio (bit-exact in/out, bench-verified) and reports 0 latency.
    It only observes.

    Sources:
    - DROPPED FILE: a file decoded via juce::AudioFormatManager and
      analysed whole (first 10 minutes max) on a background thread.
    - LIVE TRACK: processBlock accumulates the last ~30 s of mono
      input into a ring buffer; incremental analyses run on the
      background thread as audio accumulates (first incremental
      analysis at 4 s of audio, repeating every ~2 s of new audio
      until a read locks). A locked read HOLDS until RE-ANALYZE, a
      new source, or the live source genuinely stops (silence for
      several seconds -> honest drop to idle dashes).

    No APVTS parameters: an analyzer has no audio controls. The editor
    buttons call the processor methods directly.
*/
class NuReadProcessor : public juce::AudioProcessor
{
public:
    enum class Source { None, File, Live };
    enum class State  { Idle, Analysing, Locked };
    using Grade = NuReadEngine::Grade;

    struct Read
    {
        Source source = Source::None;
        juce::String trackName;
        double durationSec = 0.0;
        NuReadEngine::Result result;
        std::vector<float> peaks; // up to 1024 bins for the face
    };

    NuReadProcessor();
    ~NuReadProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "NuRead"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==========================================================================
    // Source control (called by the editor / harnesses).
    /** Decode + analyse a dropped file (async). Returns false only if
        the request itself was empty. An undecodable file surfaces
        honestly via getFormatError() and the face stays idle. */
    void loadFile (const juce::File& file);
    /** Start (or restart) live listening on the input. Clears any old
        read to dashes first — a file's read is never shown against a
        live track. */
    void startLive();
    /** RE-ANALYZE: run the read again on the current source. */
    void reanalyse();
    /** Back to idle: no source, no read. */
    void clearToIdle();

    State getState() const;
    Source getSource() const;
    bool hasRead() const { return getState() == State::Locked; }
    bool isAnalysing() const { return getState() == State::Analysing; }
    /** Snapshot of the locked read (valid when hasRead()). */
    Read getRead() const;
    /** Live progress: seconds of audio accumulated so far. */
    double getLiveSeconds() const { return liveSeconds.load(); }
    /** Peaks for the ANALYSIS window (locked read's peaks; while a
        file read runs, the decoded file's peaks draw progressively —
        the snapshot simply grows with the analysis). */
    std::vector<float> getDisplayPeaks() const;
    /** Set when a dropped file could not be decoded. */
    juce::String getFormatError() const;
    juce::String getPendingTrackLine() const;
    double getSampleRate() const { return currentSampleRate; }

    // Face text helpers (single source of truth for the wording).
    static juce::String gradeText (Grade g, bool forTempo);
    static juce::String partnerText (const NuReadEngine::Result& r);
    static juce::String formatDuration (double seconds);

private:
    class AnalysisJob : public juce::Thread
    {
    public:
        explicit AnalysisJob (NuReadProcessor& p) : Thread ("NuReadAnalysis"), owner (p) {}
        void run() override;
    private:
        NuReadProcessor& owner;
    };
    friend class AnalysisJob;

    void requestAnalysis();          // wakes the background thread
    void runPendingWork();           // executed on the background thread
    void analyseFileNow (const juce::File& f);
    void analyseLiveNow();
    void publishRead (Read&& read);

    double currentSampleRate = 48000.0;
    juce::AudioFormatManager formatManager;

    std::unique_ptr<AnalysisJob> thread;

    juce::CriticalSection stateLock;
    State state = State::Idle;
    Source source = Source::None;
    Read lockedRead;
    juce::String formatError;
    juce::String pendingTrackLine;
    juce::File pendingFile;
    bool fileWorkPending = false;
    bool liveWorkPending = false;
    std::atomic<bool> workRequested { false };
    std::vector<float> fileAudio;    // decoded mono (background thread writes, then publishes peaks)
    double fileSampleRate = 48000.0;
    std::vector<float> displayPeaks;

    // Live ring buffer: last ~30 s of mono input.
    std::vector<float> ring;
    int ringWrite = 0;
    long long ringTotal = 0;         // samples ever written since startLive
    std::atomic<double> liveSeconds { 0.0 };
    double lastLiveAnalysisAt = 0.0; // liveSeconds at the last incremental run
    double silentSeconds = 0.0;
    bool liveLockDropped = false;
    std::vector<float> copyLiveSnapshot(); // chronological mono, up to ring size

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NuReadProcessor)
};
