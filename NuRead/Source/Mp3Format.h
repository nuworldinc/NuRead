#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

//==============================================================================
/**
    Built-in MP3 decoding for NuRead, via the vendored minimp3 decoder
    (Source/ThirdParty/minimp3 — CC0 1.0, public domain dedication;
    author lieff, https://github.com/lieff/minimp3; see
    THIRD-PARTY-NOTICES.md).

    Registered in NuReadProcessor BEFORE registerBasicFormats(), so
    .mp3 always resolves to this decoder on every platform — NuRead
    decodes MP3 itself and never depends on an OS-supplied reader.
    AAC and everything else still fall through to the platform/basic
    formats, exactly as before. A stream that is not really MP3 fails
    cleanly (nullptr) so other formats still get their turn, and a
    file nothing can decode surfaces through the processor's existing
    "format not readable" path — never faked.

    The reader decodes with minimp3_ex in float mode. Reads seek with
    mp3dec_ex_seek (sample-accurate via the built-in index) and pull
    interleaved float PCM; the processor's downstream path (10-minute
    cap, downmix, analysis) is unchanged.
*/
class Minimp3AudioFormat final : public juce::AudioFormat
{
public:
    Minimp3AudioFormat();

    juce::Array<int> getPossibleSampleRates() override;
    juce::Array<int> getPossibleBitDepths() override;
    bool canDoStereo() override { return true; }
    bool canDoMono() override { return true; }
    bool isCompressed() override { return true; }
    juce::StringArray getQualityOptions() override { return {}; }

    juce::AudioFormatReader* createReaderFor (juce::InputStream* sourceStream,
                                              bool deleteStreamIfOpeningFails) override;

    juce::AudioFormatWriter* createWriterFor (juce::OutputStream*, double, unsigned int,
                                              int, const juce::StringPairArray&, int) override
    {
        return nullptr; // decode only — NuRead never writes audio files
    }
};
