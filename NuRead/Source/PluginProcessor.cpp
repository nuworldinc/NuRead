#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Mp3Format.h"
#include <cmath>

//==============================================================================
NuReadProcessor::NuReadProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    // Built-in MP3 first: registered before the basic formats so
    // .mp3 always resolves to NuRead's own minimp3 decoder on every
    // platform (never an OS-supplied reader). AAC and the rest still
    // fall through to the platform/basic formats below.
    formatManager.registerFormat (new Minimp3AudioFormat(), false);
    formatManager.registerBasicFormats();
    thread = std::make_unique<AnalysisJob> (*this);
    thread->startThread (juce::Thread::Priority::normal);
}

NuReadProcessor::~NuReadProcessor()
{
    if (thread != nullptr)
    {
        workRequested.store (true);
        thread->notify();
        thread->stopThread (3000);
    }
}

bool NuReadProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in  = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    return (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo())
        && out == in;
}

void NuReadProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate = sampleRate;
    setLatencySamples (0); // analyzer: the dry path is the only path
    const int ringSize = (int) (30.0 * sampleRate) + 1;
    {
        juce::ScopedLock sl (stateLock);
        ring.assign ((size_t) ringSize, 0.0f);
        ringWrite = 0;
        ringTotal = 0;
        silentSeconds = 0.0;
    }
}

//==============================================================================
// Pass-through: this function NEVER writes to the buffer. It only
// observes (live ring buffer + silence watch).
void NuReadProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numCh = buffer.getNumChannels();
    const int numSamples = buffer.getNumSamples();
    if (numCh == 0 || numSamples == 0) return;

    bool liveActive = false;
    {
        juce::ScopedLock sl (stateLock);
        liveActive = (source == Source::Live);
    }
    if (! liveActive) return;

    const float* ch0 = buffer.getReadPointer (0);
    const float* ch1 = numCh > 1 ? buffer.getReadPointer (1) : nullptr;

    double blockPeak = 0.0;
    {
        juce::ScopedLock sl (stateLock);
        if (ring.empty()) return;
        for (int i = 0; i < numSamples; ++i)
        {
            const float mono = ch1 != nullptr ? 0.5f * (ch0[i] + ch1[i]) : ch0[i];
            ring[(size_t) ringWrite] = mono;
            ringWrite = (ringWrite + 1) % (int) ring.size();
            ++ringTotal;
            blockPeak = juce::jmax (blockPeak, (double) std::abs (mono));
        }
        liveSeconds.store (juce::jmin ((double) ringTotal, (double) ring.size()) / currentSampleRate);
    }

    const double blockSec = numSamples / currentSampleRate;
    if (blockPeak < 0.001) silentSeconds += blockSec; else silentSeconds = 0.0;

    const double acc = liveSeconds.load();
    State st;
    { juce::ScopedLock sl (stateLock); st = state; }

    // A locked live read that genuinely loses its source drops
    // honestly to idle dashes instead of freezing on a stale read.
    if (st == State::Locked && silentSeconds > 4.0)
    {
        juce::ScopedLock sl (stateLock);
        state = State::Idle;
        lockedRead = Read {};
        displayPeaks.clear();
        liveLockDropped = true;
        return;
    }

    // Incremental analysis: first analysis at 4 s of audio, then
    // every ~2 s of new audio until a read locks.
    if (st != State::Locked && acc >= 4.0 && acc - lastLiveAnalysisAt >= 2.0)
    {
        lastLiveAnalysisAt = acc;
        {
            juce::ScopedLock sl (stateLock);
            liveWorkPending = true;
            if (state == State::Idle) state = State::Analysing;
        }
        requestAnalysis();
    }
}

//==============================================================================
void NuReadProcessor::AnalysisJob::run()
{
    while (! threadShouldExit())
    {
        if (! owner.workRequested.load())
        {
            wait (250);
            continue;
        }
        owner.workRequested.store (false);
        owner.runPendingWork();
    }
}

void NuReadProcessor::requestAnalysis()
{
    workRequested.store (true);
    if (thread != nullptr) thread->notify();
}

void NuReadProcessor::runPendingWork()
{
    for (;;)
    {
        juce::File f;
        bool doFile = false, doLive = false;
        {
            juce::ScopedLock sl (stateLock);
            if (fileWorkPending) { doFile = true; f = pendingFile; fileWorkPending = false; }
            else if (liveWorkPending) { doLive = true; liveWorkPending = false; }
        }
        if (doFile) analyseFileNow (f);
        else if (doLive) analyseLiveNow();
        else break;
    }
}

void NuReadProcessor::analyseFileNow (const juce::File& f)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (f));
    if (reader == nullptr)
    {
        juce::ScopedLock sl (stateLock);
        formatError = f.getFileName() + juce::String::fromUTF8 (" \xe2\x80\x94 format not readable");
        state = State::Idle;
        source = Source::None;
        pendingTrackLine = formatError;
        return;
    }
    const double sr = reader->sampleRate;
    const long long totalFrames = reader->lengthInSamples;
    const double fullDuration = sr > 0.0 ? (double) totalFrames / sr : 0.0;
    const long long capFrames = (long long) (600.0 * sr); // first 10 minutes
    const int frames = (int) juce::jmin (totalFrames, capFrames);

    juce::AudioBuffer<float> buf (juce::jmax (1, (int) reader->numChannels), frames);
    reader->read (&buf, 0, frames, 0, true, reader->numChannels > 1);

    std::vector<float> mono ((size_t) frames, 0.0f);
    const int nch = buf.getNumChannels();
    for (int i = 0; i < frames; ++i)
    {
        float s = buf.getSample (0, i);
        if (nch > 1) s = 0.5f * (s + buf.getSample (1, i));
        mono[(size_t) i] = s;
    }

    {
        juce::ScopedLock sl (stateLock);
        fileAudio = mono;
        fileSampleRate = sr;
        displayPeaks = NuReadEngine::computePeaks (mono.data(), frames, 512);
    }

    auto result = NuReadEngine::analyse (mono.data(), frames, sr);

    Read read;
    read.source = Source::File;
    read.trackName = f.getFileName();
    read.durationSec = fullDuration;
    read.result = result;
    read.peaks = NuReadEngine::computePeaks (mono.data(), frames, 1024);
    publishRead (std::move (read));
}

void NuReadProcessor::analyseLiveNow()
{
    auto snapshot = copyLiveSnapshot();
    if (snapshot.empty()) return;
    const double sr = currentSampleRate;
    {
        juce::ScopedLock sl (stateLock);
        displayPeaks = NuReadEngine::computePeaks (snapshot.data(), (int) snapshot.size(), 512);
    }
    auto result = NuReadEngine::analyse (snapshot.data(), (int) snapshot.size(), sr);
    // Live lock rule: a read locks when at least one side earns a
    // SOFT or better grade; WEAK/WEAK keeps listening (more audio may
    // settle it) until the ring is full, then the honest weak read
    // itself locks as the result.
    const bool anyReadable = result.keyGrade != Grade::Weak || result.tempoGrade != Grade::Weak;
    const bool ringFull = snapshot.size() >= (size_t) (29.0 * sr);
    if (! anyReadable && ! ringFull)
    {
        juce::ScopedLock sl (stateLock);
        if (state == State::Analysing && source == Source::Live) { /* keep listening */ }
        return;
    }
    Read read;
    read.source = Source::Live;
    read.trackName = "Live Track";
    read.durationSec = (double) snapshot.size() / sr;
    read.result = result;
    read.peaks = NuReadEngine::computePeaks (snapshot.data(), (int) snapshot.size(), 1024);
    publishRead (std::move (read));
}

std::vector<float> NuReadProcessor::copyLiveSnapshot()
{
    juce::ScopedLock sl (stateLock);
    std::vector<float> out;
    if (ring.empty() || ringTotal == 0) return out;
    const int n = (int) juce::jmin ((long long) ring.size(), ringTotal);
    out.resize ((size_t) n);
    const int start = (ringWrite - n + (int) ring.size() * 2) % (int) ring.size();
    for (int i = 0; i < n; ++i)
        out[(size_t) i] = ring[(size_t) ((start + i) % (int) ring.size())];
    return out;
}

void NuReadProcessor::publishRead (Read&& read)
{
    juce::ScopedLock sl (stateLock);
    lockedRead = std::move (read);
    // The editor draws whatever peak count it is given (1024 stored).
    displayPeaks = lockedRead.peaks;
    state = State::Locked;
    formatError.clear();
}

//==============================================================================
void NuReadProcessor::loadFile (const juce::File& file)
{
    if (file == juce::File()) return;
    {
        juce::ScopedLock sl (stateLock);
        // Switching source clears the old read to dashes first.
        lockedRead = Read {};
        displayPeaks.clear();
        formatError.clear();
        source = Source::File;
        state = State::Analysing;
        pendingFile = file;
        pendingTrackLine = file.getFileName();
        fileWorkPending = true;
        fileAudio.clear();
    }
    requestAnalysis();
}

void NuReadProcessor::startLive()
{
    {
        juce::ScopedLock sl (stateLock);
        lockedRead = Read {};
        displayPeaks.clear();
        formatError.clear();
        source = Source::Live;
        state = State::Analysing;
        ringWrite = 0;
        ringTotal = 0;
        liveSeconds.store (0.0);
        lastLiveAnalysisAt = 0.0;
        silentSeconds = 0.0;
        liveLockDropped = false;
        std::fill (ring.begin(), ring.end(), 0.0f);
    }
}

void NuReadProcessor::reanalyse()
{
    bool wakeThread = false;
    {
        juce::ScopedLock sl (stateLock);
        if (source == Source::File && pendingFile != juce::File())
        {
            lockedRead = Read {};
            displayPeaks.clear();
            state = State::Analysing;
            fileWorkPending = true;
            wakeThread = true;
        }
        else if (source == Source::Live)
        {
        lockedRead = Read {};
        displayPeaks.clear();
        state = State::Analysing;
        ringWrite = 0; ringTotal = 0;
        liveSeconds.store (0.0);
        lastLiveAnalysisAt = 0.0;
            silentSeconds = 0.0;
            std::fill (ring.begin(), ring.end(), 0.0f);
        }
    }
    if (wakeThread) requestAnalysis();
}

void NuReadProcessor::clearToIdle()
{
    juce::ScopedLock sl (stateLock);
    source = Source::None;
    state = State::Idle;
    lockedRead = Read {};
    displayPeaks.clear();
    formatError.clear();
    pendingTrackLine.clear();
    fileWorkPending = false;
    liveWorkPending = false;
}

//==============================================================================
NuReadProcessor::State NuReadProcessor::getState() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return state;
}

NuReadProcessor::Source NuReadProcessor::getSource() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return source;
}

NuReadProcessor::Read NuReadProcessor::getRead() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return lockedRead;
}

std::vector<float> NuReadProcessor::getDisplayPeaks() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return displayPeaks;
}

juce::String NuReadProcessor::getFormatError() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return formatError;
}

juce::String NuReadProcessor::getPendingTrackLine() const
{
    juce::ScopedLock sl (const_cast<juce::CriticalSection&> (stateLock));
    return pendingTrackLine;
}

//==============================================================================
juce::String NuReadProcessor::gradeText (Grade g, bool)
{
    switch (g)
    {
        case Grade::Strong: return "STRONG READ";
        case Grade::Soft:   return "SOFT READ";
        case Grade::Weak:   return "WEAK READ";
        default:            return "NO READ";
    }
}

juce::String NuReadProcessor::partnerText (const NuReadEngine::Result& r)
{
    if (r.tempoGrade == Grade::None || r.tempoGrade == Grade::Weak)
        return "CAN'T CALL THE TEMPO";
    // The partner is computed from the DISPLAYED (rounded) tempo:
    // a 140 read partners with exactly 70, never 70.1.
    const double partner = r.partnerIsDouble ? r.partnerBpm
                                             : std::round (r.tempoBpm) / 2.0;
    juce::String num = (std::abs (partner - std::round (partner)) < 0.01)
        ? juce::String ((int) std::round (partner))
        : juce::String (partner, 1);
    juce::String text = "or " + num + (r.partnerIsDouble ? " double-time" : " half-time");
    if (r.tempoGrade == Grade::Soft)
        text += juce::String::fromUTF8 (" \xe2\x80\x94 tempo read is soft");
    return text;
}

juce::String NuReadProcessor::formatDuration (double seconds)
{
    const int total = (int) std::round (seconds);
    return juce::String (total / 60) + ":" + juce::String (total % 60).paddedLeft ('0', 2);
}

//==============================================================================
juce::AudioProcessorEditor* NuReadProcessor::createEditor()
{
    return new NuReadEditor (*this);
}

void NuReadProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement xml ("NuReadState");
    xml.setAttribute ("version", 1);
    Read read;
    State st;
    {
        juce::ScopedLock sl (stateLock);
        read = lockedRead;
        st = state;
    }
    if (st == State::Locked)
    {
        xml.setAttribute ("hasRead", 1);
        xml.setAttribute ("source", read.source == Source::File ? "file" : "live");
        {
            juce::ScopedLock sl2 (stateLock);
            if (read.source == Source::File)
                xml.setAttribute ("filePath", pendingFile.getFullPathName());
        }
        xml.setAttribute ("trackName", read.trackName);
        xml.setAttribute ("durationSec", read.durationSec);
        const auto& r = read.result;
        xml.setAttribute ("keyRoot", r.keyRoot);
        xml.setAttribute ("keyMinor", r.keyMinor ? 1 : 0);
        xml.setAttribute ("keyGrade", (int) r.keyGrade);
        xml.setAttribute ("runnerUpRoot", r.runnerUpRoot);
        xml.setAttribute ("runnerUpMinor", r.runnerUpMinor ? 1 : 0);
        xml.setAttribute ("keyCorr", r.keyCorr);
        xml.setAttribute ("keyMargin", r.keyMargin);
        xml.setAttribute ("tempoBpm", r.tempoBpm);
        xml.setAttribute ("tempoGrade", (int) r.tempoGrade);
        xml.setAttribute ("partnerIsDouble", r.partnerIsDouble ? 1 : 0);
        xml.setAttribute ("partnerBpm", r.partnerBpm);
        if (! read.peaks.empty())
        {
            juce::MemoryBlock raw (read.peaks.data(), read.peaks.size() * sizeof (float));
            auto* child = xml.createNewChildElement ("peaks");
            child->addTextElement (raw.toBase64Encoding());
        }
    }
    else
    {
        xml.setAttribute ("hasRead", 0);
    }
    copyXmlToBinary (xml, destData);
}

void NuReadProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr || ! xml->hasTagName ("NuReadState")) return;
    juce::ScopedLock sl (stateLock);
    if (xml->getIntAttribute ("hasRead", 0) == 0)
    {
        state = State::Idle;
        source = Source::None;
        lockedRead = Read {};
        displayPeaks.clear();
        return;
    }
    Read read;
    read.source = xml->getStringAttribute ("source") == "file" ? Source::File : Source::Live;
    read.trackName = xml->getStringAttribute ("trackName");
    read.durationSec = xml->getDoubleAttribute ("durationSec", 0.0);
    auto& r = read.result;
    r.keyRoot = xml->getIntAttribute ("keyRoot", -1);
    r.keyMinor = xml->getIntAttribute ("keyMinor", 0) != 0;
    r.keyGrade = (Grade) xml->getIntAttribute ("keyGrade", 0);
    r.runnerUpRoot = xml->getIntAttribute ("runnerUpRoot", -1);
    r.runnerUpMinor = xml->getIntAttribute ("runnerUpMinor", 0) != 0;
    r.keyCorr = xml->getDoubleAttribute ("keyCorr", 0.0);
    r.keyMargin = xml->getDoubleAttribute ("keyMargin", 0.0);
    r.tempoBpm = xml->getDoubleAttribute ("tempoBpm", 0.0);
    r.tempoGrade = (Grade) xml->getIntAttribute ("tempoGrade", 0);
    r.partnerIsDouble = xml->getIntAttribute ("partnerIsDouble", 0) != 0;
    r.partnerBpm = xml->getDoubleAttribute ("partnerBpm", 0.0);
    if (auto* child = xml->getChildByName ("peaks"))
    {
        juce::MemoryBlock raw;
        if (raw.fromBase64Encoding (child->getAllSubText().trim()))
        {
            const size_t n = raw.getSize() / sizeof (float);
            read.peaks.assign ((const float*) raw.getData(), (const float*) raw.getData() + n);
        }
    }
    lockedRead = read;
    displayPeaks = read.peaks;
    source = read.source;
    if (read.source == Source::File)
    {
        pendingTrackLine = read.trackName;
        const auto path = xml->getStringAttribute ("filePath");
        if (path.isNotEmpty()) pendingFile = juce::File (path);
    }
    state = State::Locked;
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new NuReadProcessor();
}
