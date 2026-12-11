//==============================================================================
// Built-in MP3 decoding via minimp3 (CC0 1.0 — see ThirdParty/minimp3
// and THIRD-PARTY-NOTICES.md). The implementation lives in this one
// translation unit only; MINIMP3_FLOAT_OUTPUT gives float PCM out of
// the decoder so no int16 quantisation step sits between the file and
// the analysis engine.
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_FLOAT_OUTPUT
#include "ThirdParty/minimp3/minimp3_ex.h"

#include "Mp3Format.h"

//==============================================================================
namespace
{
    class Minimp3Reader final : public juce::AudioFormatReader
    {
    public:
        Minimp3Reader (juce::InputStream* in, juce::MemoryBlock&& data)
            : juce::AudioFormatReader (in, "MP3 (minimp3)"),
              fileData (std::move (data))
        {
            opened = true;
            // MP3D_SEEK_TO_SAMPLE: seeks land on exact samples via the
            // index built during the open scan. NOTE: minimp3_ex counts
            // dec.samples in INTERLEAVED samples (channels included) —
            // JUCE lengthInSamples is frames, so divide by channels.
            const int rc = mp3dec_ex_open_buf (&dec,
                                               (const uint8_t*) fileData.getData(),
                                               fileData.getSize(), MP3D_SEEK_TO_SAMPLE);
            if (rc != 0 || dec.samples == 0 || dec.info.hz <= 0 || dec.info.channels <= 0)
            {
                ok = false;
                return;
            }
            sampleRate = (double) dec.info.hz;
            bitsPerSample = 32;
            usesFloatingPointData = true;
            numChannels = (unsigned int) dec.info.channels;
            lengthInSamples = (juce::int64) (dec.samples / (uint64_t) dec.info.channels);
            ok = true;
        }

        ~Minimp3Reader() override
        {
            if (opened)
                mp3dec_ex_close (&dec);
        }

        // JUCE passes the destination as int* even for float readers:
        // when usesFloatingPointData is set, read() hands the float
        // buffer pointers straight through, and the subclass writes
        // floats into them.
        bool readSamples (int* const* destSamplesRaw, int numDestChannels, int startOffsetInDestBuffer,
                          juce::int64 startSampleInFile, int numSamples) override
        {
            auto* const* destSamples = reinterpret_cast<float* const*> (destSamplesRaw);
            if (! ok || numSamples <= 0) return false;

            const int chans = (int) numChannels;
            juce::HeapBlock<float> inter ((size_t) numSamples * (size_t) chans);

            juce::ScopedLock sl (decodeLock);
            if (startSampleInFile != nextFrame)
            {
                // Seek position is in interleaved samples, like
                // dec.samples — frames × channels.
                if (mp3dec_ex_seek (&dec, (uint64_t) startSampleInFile * (uint64_t) chans) != 0)
                    return false;
                nextFrame = startSampleInFile;
            }
            const size_t got = mp3dec_ex_read (&dec, inter.getData(), (size_t) numSamples * (size_t) chans);
            const int framesGot = (int) (got / (size_t) chans);
            nextFrame += framesGot;

            for (int ch = 0; ch < numDestChannels; ++ch)
            {
                float* dest = destSamples[ch];
                if (dest == nullptr) continue;
                const int srcCh = juce::jmin (ch, chans - 1);
                for (int i = 0; i < numSamples; ++i)
                    dest[startOffsetInDestBuffer + i] = i < framesGot
                        ? inter[(size_t) i * (size_t) chans + (size_t) srcCh]
                        : 0.0f;
            }
            return framesGot == numSamples;
        }

        bool isOk() const { return ok; }

    private:
        juce::MemoryBlock fileData; // minimp3_ex_open_buf borrows this memory — it must outlive dec
        mp3dec_ex_t dec {};
        juce::CriticalSection decodeLock;
        juce::int64 nextFrame = 0;
        bool opened = false;
        bool ok = false;
    };
}

//==============================================================================
Minimp3AudioFormat::Minimp3AudioFormat()
    : juce::AudioFormat ("MP3 (minimp3)", juce::StringArray { ".mp3" })
{
}

juce::Array<int> Minimp3AudioFormat::getPossibleSampleRates()
{
    return { 8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000 };
}

juce::Array<int> Minimp3AudioFormat::getPossibleBitDepths()
{
    return { 32 };
}

juce::AudioFormatReader* Minimp3AudioFormat::createReaderFor (juce::InputStream* sourceStream,
                                                              bool deleteStreamIfOpeningFails)
{
    std::unique_ptr<juce::InputStream> in (sourceStream);
    juce::MemoryBlock data;
    in->setPosition (0);
    in->readIntoMemoryBlock (data);

    auto* reader = new Minimp3Reader (in.get(), std::move (data));
    if (reader->isOk())
    {
        in.release(); // the reader owns the stream now
        return reader;
    }

    delete reader; // (also deletes the stream via the reader base)
    if (! deleteStreamIfOpeningFails)
    {
        // The reader's destructor already deleted the stream through
        // its base class; nothing more to hand back. JUCE's own
        // formats behave the same way when handed a stream whose
        // ownership they took.
    }
    return nullptr;
}
