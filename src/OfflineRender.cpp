// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "OfflineRender.h"
#include "dsp/Convolver.h"

#ifndef QEQ_VERSION
 #define QEQ_VERSION "dev"
#endif

namespace qeq
{
static juce::String modeName (ChannelMode m)
{
    return QualiaEQProcessor::channelModeNames()[(int) m];
}

juce::String operationTag (const RenderSettings& s)
{
    const auto a = juce::String (curveTag (s.applied)), w = juce::String (curveTag (s.wanted));
    if (a == w) return "none";
    if (a == "Flat") return "dec-" + w;
    if (w == "Flat") return "enc-" + a;
    return a + "-to-" + w;
}

juce::String operationDescription (const RenderSettings& s)
{
    const juce::String a (s.applied.name), w (s.wanted.name);
    if (curveTag (s.applied) == curveTag (s.wanted)) return "no change";
    if (curveTag (s.applied) == "Flat") return "decode " + w;
    if (curveTag (s.wanted) == "Flat") return "encode " + a;
    return "convert " + a + " to " + w;
}

juce::String sanitiseForFilename (const juce::String& in)
{
    juce::String out;
    for (auto c : in)
    {
        if (juce::CharacterFunctions::isLetterOrDigit (c) || c == ' ' || c == '.' || c == '_' || c == '-') out += c;
        else if (c == '+') out += "plus";
        else out += '-';
    }
    while (out.contains ("--")) out = out.replace ("--", "-");
    return out.trim();
}

juce::String buildOutputName (const juce::File& source, const NamingOptions& o, const RenderSettings& s)
{
    juce::StringArray parts;
    if (o.text.trim().isNotEmpty()) parts.add (sanitiseForFilename (o.text.trim()));
    if (o.addCurves) parts.add (operationTag (s));
    if (o.addExtras)
    {
        if (s.mode != ChannelMode::Stereo) parts.add (modeName (s.mode) + "-only");
        if (std::abs (s.gainDb) >= 0.005f)
            parts.add ((s.gainDb > 0 ? "plus" : "minus") + juce::String (std::abs (s.gainDb), 2).replaceCharacter ('.', 'p') + "dB");
    }
    const juce::String tag = parts.joinIntoString ("_");
    const juce::String base = source.getFileNameWithoutExtension();
    juce::String name = tag.isEmpty() ? base + "_processed" : (o.suffix ? base + "_" + tag : tag + "_" + base);
    return name + ".wav";
}

juce::File uniqueOutputFile (const juce::File& folder, const juce::String& name)
{
    auto f = folder.getChildFile (name);
    for (int i = 2; f.exists(); ++i)
        f = folder.getChildFile (juce::File (name).getFileNameWithoutExtension() + "_" + juce::String (i) + ".wav");
    return f;
}

SourceInfo probeFile (juce::AudioFormatManager& fm, const juce::File& f)
{
    SourceInfo i;
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) { i.error = "Cannot read this file (unsupported or damaged)."; return i; }
    i.ok = true;
    i.formatName = r->getFormatName();
    i.sampleRate = r->sampleRate;
    i.bits = (int) r->bitsPerSample;
    i.isFloat = r->usesFloatingPointData;
    i.channels = (int) r->numChannels;
    i.lengthSamples = r->lengthInSamples;
    return i;
}

OfflineRenderer::OfflineRenderer (juce::File in, juce::File out, RenderSettings s, OutFormat f)
    : juce::Thread ("QualiaEQ offline render"), inputFile (std::move (in)), outputFile (std::move (out)),
      settings (std::move (s)), format (f)
{
}

void OfflineRenderer::run()
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto finish = [&] (bool success, juce::String msg)
    {
        ok = success;
        message = std::move (msg);
        elapsedSeconds = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        finished = true;
    };

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (inputFile));
    if (reader == nullptr) return finish (false, "Cannot read " + inputFile.getFileName());

    const double fs = reader->sampleRate;
    const int nCh = (int) reader->numChannels;
    const juce::int64 total = reader->lengthInSamples;
    if (nCh < 1 || total <= 0 || fs <= 0) return finish (false, "The file contains no audio.");

    // output format
    int bits = 24;
    switch (format)
    {
        case OutFormat::SameAsSource: bits = reader->usesFloatingPointData || reader->bitsPerSample >= 32 ? 32 : (int) juce::jmax (16u, reader->bitsPerSample); break;
        case OutFormat::Int16:   bits = 16; break;
        case OutFormat::Int24:   bits = 24; break;
        case OutFormat::Float32: bits = 32; break;
    }
    if (bits != 16 && bits != 24 && bits != 32) bits = 24;
    outBits = bits;
    outFloat = bits == 32;

    // filter at the file's own sample rate
    const NetCurve net = makeNet (settings.applied, settings.wanted);
    const auto design = designMinimumPhase (net, fs, settings.infrasonicHz);
    const int B = 4096;
    const int convCh = std::max (2, nCh);
    PartitionedConvolver conv (design.ir, B, convCh);
    const bool stereoRouting = nCh == 2;
    const auto mode = stereoRouting ? settings.mode : ChannelMode::Stereo;
    const float gain = juce::Decibels::decibelsToGain (settings.gainDb);

    // metadata: keep the source's, append a BWF coding-history line (EBU R98 style)
    juce::StringPairArray meta = reader->metadataValues;
    if (settings.writeCodingHistory)
    {
        juce::String hist = meta[juce::WavAudioFormat::bwavCodingHistory];
        if (hist.isNotEmpty() && ! hist.endsWith ("\r\n")) hist << "\r\n";
        juce::String taus;
        for (auto& f : net.factors)
        {
            const char* k = f.type == FactorType::Zero ? "R" : f.type == FactorType::Pole ? "F" : f.type == FactorType::BassNoShelf ? "N" : "C";
            taus << k << juce::String (f.tau * 1e6, 2) << "us ";
        }
        hist << "A=PCM,F=" << juce::String ((int) fs) << ",W=" << bits << ",M=" << (nCh == 1 ? "mono" : (nCh == 2 ? "stereo" : juce::String (nCh) + "ch"))
             << ",T=QualiaEQ " << QEQ_VERSION << "; " << operationDescription (settings)
             << "; tau " << taus.trim() << (net.needsInfrasonicLimit ? "; infrasonic limit " + juce::String (settings.infrasonicHz, 1) + " Hz" : juce::String())
             << (mode != ChannelMode::Stereo ? "; " + modeName (mode) + " only" : juce::String())
             << (std::abs (settings.gainDb) >= 0.005f ? "; gain " + juce::String (settings.gainDb, 2) + " dB" : juce::String())
             << "\r\n";
        meta.set (juce::WavAudioFormat::bwavCodingHistory, hist);
    }

    juce::TemporaryFile tmp (outputFile);
    std::unique_ptr<juce::AudioFormatWriter> writer;
    {
        auto os = tmp.getFile().createOutputStream();
        if (os == nullptr) return finish (false, "Cannot write to " + outputFile.getParentDirectory().getFullPathName());
        juce::WavAudioFormat wav;
        writer.reset (wav.createWriterFor (os.get(), fs, (unsigned int) nCh, bits, meta, 0));
        if (writer == nullptr) return finish (false, "Cannot create the WAV writer.");
        os.release();
    }

    const int chunk = B * 4;
    juce::AudioBuffer<float> in (nCh, chunk), work (convCh, chunk), out (nCh, chunk);
    juce::AudioBuffer<float> delay (2, B);
    delay.clear();
    int dPos = 0;
    juce::Random rnd (0x51a1);
    const float lsb = bits == 16 ? 1.0f / 32768.0f : 1.0f / 8388608.0f;

    std::vector<float> dA ((size_t) chunk), dB ((size_t) chunk);
    juce::int64 readPos = 0, written = 0;
    int skip = B; // convolver latency
    double peak = 0.0;
    juce::int64 clipped = 0;

    while (written < total)
    {
        if (threadShouldExit()) { writer.reset(); return finish (false, "Cancelled."); }

        const int m = chunk;
        in.clear();
        if (readPos < total)
        {
            const int n = (int) std::min<juce::int64> (m, total - readPos);
            reader->read (&in, 0, n, readPos, true, true);
        }
        readPos += m;

        // route
        float* a = work.getWritePointer (0);
        float* b = work.getWritePointer (1);
        const float* L = in.getReadPointer (0);
        const float* R = nCh > 1 ? in.getReadPointer (1) : nullptr;
        if (stereoRouting)
        {
            for (int i = 0; i < m; ++i)
            {
                const float l = L[i], r = R[i];
                switch (mode)
                {
                    case ChannelMode::MonoSum: a[i] = 0.5f * (l + r); b[i] = 0.0f; break;
                    case ChannelMode::MidOnly:
                    case ChannelMode::SideOnly: a[i] = 0.5f * (l + r); b[i] = 0.5f * (l - r); break;
                    default: a[i] = l; b[i] = r; break;
                }
            }
        }
        else
        {
            for (int c = 0; c < nCh; ++c) work.copyFrom (c, 0, in, c, 0, m);
            if (nCh == 1) work.clear (1, 0, m);
        }

        // latency-matched copies for unprocessed components
        {
            float* r0 = delay.getWritePointer (0);
            float* r1 = delay.getWritePointer (1);
            int p = dPos;
            for (int i = 0; i < m; ++i)
            {
                dA[(size_t) i] = r0[p]; r0[p] = a[i];
                dB[(size_t) i] = r1[p]; r1[p] = b[i];
                if (++p == B) p = 0;
            }
            dPos = p;
        }

        conv.process (work.getArrayOfWritePointers(), convCh, m);

        // de-route + gain
        for (int i = 0; i < m; ++i)
        {
            if (stereoRouting)
            {
                float l = 0, r = 0;
                switch (mode)
                {
                    case ChannelMode::Stereo:    l = a[i]; r = b[i]; break;
                    case ChannelMode::MonoSum:   l = r = a[i]; break;
                    case ChannelMode::MidOnly:   l = a[i] + dB[(size_t) i]; r = a[i] - dB[(size_t) i]; break;
                    case ChannelMode::SideOnly:  l = dA[(size_t) i] + b[i]; r = dA[(size_t) i] - b[i]; break;
                    case ChannelMode::LeftOnly:  l = a[i]; r = dB[(size_t) i]; break;
                    case ChannelMode::RightOnly: l = dA[(size_t) i]; r = b[i]; break;
                }
                out.setSample (0, i, l * gain);
                out.setSample (1, i, r * gain);
            }
            else
                for (int c = 0; c < nCh; ++c) out.setSample (c, i, work.getSample (c, i) * gain);
        }

        // drop the latency at the start, keep exactly the source length
        int start = std::min (skip, m);
        skip -= start;
        int n = m - start;
        n = (int) std::min<juce::int64> (n, total - written);
        if (n > 0)
        {
            for (int c = 0; c < nCh; ++c)
            {
                float* d = out.getWritePointer (c, start);
                for (int i = 0; i < n; ++i)
                {
                    double v = d[i];
                    peak = std::max (peak, std::abs (v));
                    if (! outFloat)
                    {
                        // TPDF dither, +-1 LSB peak
                        v += (double) ((rnd.nextFloat() - rnd.nextFloat()) * lsb);
                        if (v > 1.0 - lsb || v < -1.0) ++clipped;
                        v = juce::jlimit (-1.0, 1.0 - (double) lsb, v);
                    }
                    d[i] = (float) v;
                }
            }
            juce::AudioBuffer<float> view (out.getArrayOfWritePointers(), nCh, start, n);
            if (! writer->writeFromAudioSampleBuffer (view, 0, n))
            {
                writer.reset();
                return finish (false, "Write error (disk full?)");
            }
            written += n;
        }
        progress = (double) written / (double) total;
    }

    writer.reset(); // flush + close
    if (! tmp.overwriteTargetFileWithTemporary())
        return finish (false, "Could not move the result to " + outputFile.getFullPathName());

    clippedSamples = clipped;
    peakDb = peak > 0 ? 20.0 * std::log10 (peak) : -200.0;
    finish (true, "Saved " + outputFile.getFileName());
}
}
