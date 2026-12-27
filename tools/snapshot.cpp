// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// Development tool: renders the editor to PNG files without a host.
// usage: qeq_snapshot <outdir> [applied wanted fs]
#include <JuceHeader.h>
#include "../src/PluginProcessor.h"
#include "../src/PluginEditor.h"
#include "../src/OfflineRender.h"
#include "../src/ui/TonePanel.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

static void render (juce::Component& c, const juce::File& f)
{
    const float sc = std::getenv ("QEQ_SCALE") ? juce::String (std::getenv ("QEQ_SCALE")).getFloatValue() : 1.0f;
    juce::Image img (juce::Image::ARGB, juce::roundToInt (c.getWidth() * sc), juce::roundToInt (c.getHeight() * sc), true);
    juce::Graphics g (img);
    g.addTransform (juce::AffineTransform::scale (sc));
    c.paintEntireComponent (g, true);
    f.deleteFile();
    juce::FileOutputStream os (f);
    juce::PNGImageFormat().writeImageToStream (img, os);
}

static int selfTest()
{
    using namespace qeq;
    int failures = 0;
    std::unique_ptr<juce::AudioProcessor> base (createPluginFilter());
    auto* p = dynamic_cast<QualiaEQProcessor*> (base.get());
    auto setChoice = [&] (const char* id, int idx)
    {
        auto* prm = p->apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) idx));
    };
    const double fs = 44100.0;
    setChoice ("applied", 0); setChoice ("wanted", 1); setChoice ("mode", 0);
    p->prepareToPlay (fs, 256);
    const int B = p->getLatencySamples();
    auto snap = p->getSnapshot();
    const auto ir = designMinimumPhase (snap->net, fs, snap->infrasonicHz).ir;
    std::printf ("latency %d, taps %zu\n", B, ir.size());

    juce::MidiBuffer midi;
    auto run = [&] (float l0, float r0, int total, std::vector<float>& outL, std::vector<float>& outR)
    {
        outL.assign ((size_t) total, 0); outR.assign ((size_t) total, 0);
        juce::AudioBuffer<float> b (2, 256);
        for (int pos = 0; pos < total; pos += 256)
        {
            b.clear();
            if (pos == 0) { b.setSample (0, 0, l0); b.setSample (1, 0, r0); }
            p->processBlock (b, midi);
            for (int i = 0; i < 256 && pos + i < total; ++i) { outL[(size_t) (pos + i)] = b.getSample (0, i); outR[(size_t) (pos + i)] = b.getSample (1, i); }
        }
    };
    auto maxDiff = [&] (const std::vector<float>& out, float scale, bool processed)
    {
        double m = 0;
        for (size_t i = 0; i < out.size(); ++i)
        {
            double want = 0;
            if (i >= (size_t) B)
            {
                const size_t k = i - (size_t) B;
                want = processed ? (k < ir.size() ? scale * ir[k] : 0.0) : (k == 0 ? scale : 0.0);
            }
            m = std::max (m, std::abs (out[i] - want));
        }
        return m;
    };
    auto check = [&] (const char* name, double d)
    {
        const bool ok = d < 1e-5;
        if (! ok) ++failures;
        std::printf ("%-46s max diff %.3g  %s\n", name, d, ok ? "OK" : "FAIL");
    };
    std::vector<float> L, R;
    const int total = (int) ir.size() + 4 * B;

    run (1, 0, total, L, R);
    check ("stereo: L impulse -> L = IR (delayed)", maxDiff (L, 1, true));
    check ("stereo: R stays silent", maxDiff (R, 0, true));

    setChoice ("mode", 2); // Mid
    run (1, 1, total, L, R);
    check ("mid: pure mid -> processed on L", maxDiff (L, 1, true));
    check ("mid: pure mid -> processed on R", maxDiff (R, 1, true));
    run (1, -1, total, L, R);
    check ("mid: pure side -> untouched (latency-aligned) L", maxDiff (L, 1, false));
    check ("mid: pure side -> untouched (latency-aligned) R", maxDiff (R, -1, false));

    setChoice ("mode", 3); // Side
    run (1, -1, total, L, R);
    check ("side: pure side -> processed L", maxDiff (L, 1, true));
    run (1, 1, total, L, R);
    check ("side: pure mid -> untouched L", maxDiff (L, 1, false));

    setChoice ("mode", 4); // Left only
    run (1, 1, total, L, R);
    check ("left only: L processed", maxDiff (L, 1, true));
    check ("left only: R untouched", maxDiff (R, 1, false));

    setChoice ("mode", 1); // Mono sum
    run (1, 0, total, L, R);
    check ("mono: (L+R)/2 processed on both (L)", maxDiff (L, 0.5f, true));
    check ("mono: (L+R)/2 processed on both (R)", maxDiff (R, 0.5f, true));

    // live curve change: CD -> RIAA while running
    setChoice ("mode", 0);
    setChoice ("wanted", 5);
    {
        juce::AudioBuffer<float> b (2, 256);
        for (int i = 0; i < 2000; ++i)
        {
            b.clear();
            p->processBlock (b, midi);
            if (i % 50 == 0) juce::Thread::sleep (5);
        }
    }
    auto snap2 = p->getSnapshot();
    const auto ir2 = designMinimumPhase (snap2->net, fs, snap2->infrasonicHz).ir;
    run (1, 0, (int) ir2.size() + 4 * B, L, R);
    double d = 0;
    for (size_t i = 0; i < L.size(); ++i)
    {
        const double want = i >= (size_t) B && i - (size_t) B < ir2.size() ? ir2[i - (size_t) B] : 0.0;
        d = std::max (d, (double) std::abs (L[i] - want));
    }
    check ("live switch CD -> RIAA: new IR active", d);
    // bypass: output must be the input delayed by the latency (after the 30 ms ramp)
    setChoice ("bypass", 1);
    {
        juce::AudioBuffer<float> b (2, 256);
        for (int i = 0; i < 20; ++i) { b.clear(); p->processBlock (b, midi); }
    }
    run (0.7f, -0.3f, 4 * B, L, R);
    check ("bypass: L = input delayed by latency", maxDiff (L, 0.7f, false));
    check ("bypass: R = input delayed by latency", maxDiff (R, -0.3f, false));
    setChoice ("bypass", 0);
    {
        juce::AudioBuffer<float> b (2, 256);
        for (int i = 0; i < 20; ++i) { b.clear(); p->processBlock (b, midi); }
    }

    // low latency mode
    p->setLowLatency (true);
    const int B2 = p->getLatencySamples();
    std::printf ("low latency: %d samples (%.2f ms)\n", B2, 1000.0 * B2 / fs);
    {
        const auto irL = designMinimumPhase (p->getSnapshot()->net, fs, p->getSnapshot()->infrasonicHz).ir;
        run (1, 0, (int) irL.size() + 4 * B2, L, R);
        double dd = 0;
        for (size_t i = 0; i < L.size(); ++i)
        {
            const double want = i >= (size_t) B2 && i - (size_t) B2 < irL.size() ? irL[i - (size_t) B2] : 0.0;
            dd = std::max (dd, (double) std::abs (L[i] - want));
        }
        check ("low latency: same filter, shorter latency", B2 * 4 == B ? dd : 1.0);
    }
    p->setLowLatency (false);
    check ("back to normal latency", p->getLatencySamples() == B ? 0.0 : 1.0);

    // curve changed while audio is stopped: the very first block after resuming must use the new curve
    {
        setChoice ("wanted", 2); // FM 50 us
        juce::Thread::sleep (800); // design done, no audio processed
        const auto irS = designMinimumPhase (p->getSnapshot()->net, fs, p->getSnapshot()->infrasonicHz).ir;
        const int Bs = p->getLatencySamples();
        run (1, 0, (int) irS.size() + 4 * Bs, L, R);
        double dS = 0;
        for (size_t i = 0; i < L.size(); ++i)
        {
            const double want = i >= (size_t) Bs && i - (size_t) Bs < irS.size() ? irS[i - (size_t) Bs] : 0.0;
            dS = std::max (dS, (double) std::abs (L[i] - want));
        }
        check ("change while stopped: new curve from sample 0", dS);
        setChoice ("wanted", 5);
        juce::Thread::sleep (800);
    }

    // state round trip by tag
    {
        setChoice ("applied", 5); setChoice ("wanted", customCurveIndex() - 2);
        juce::MemoryBlock mb; p->getStateInformation (mb);
        setChoice ("applied", 0); setChoice ("wanted", 1);
        p->setStateInformation (mb.getData(), (int) mb.getSize());
        const int a = (int) p->apvts.getRawParameterValue ("applied")->load(), w = (int) p->apvts.getRawParameterValue ("wanted")->load();
        check ("state round trip (curves by tag)", a == 5 && w == customCurveIndex() - 2 ? 0.0 : 1.0);
        setChoice ("applied", 0); setChoice ("wanted", 5);
        juce::Thread::sleep (800);
    }

    // listen L / R (monitoring only) - compare against the currently active filter
    setChoice ("mode", 0);
    {
        const auto irNow = designMinimumPhase (p->getSnapshot()->net, fs, p->getSnapshot()->infrasonicHz).ir;
        const int Bn = p->getLatencySamples();
        auto expect = [&] (const std::vector<float>& out, float scale)
        {
            double m = 0;
            for (size_t i = 0; i < out.size(); ++i)
            {
                const double want = i >= (size_t) Bn && i - (size_t) Bn < irNow.size() ? scale * irNow[i - (size_t) Bn] : 0.0;
                m = std::max (m, (double) std::abs (out[i] - want));
            }
            return m;
        };
        const int tot = (int) irNow.size() + 4 * Bn;
        p->listenMode = 1;
        run (1, 0.25f, tot, L, R);
        check ("listen L: both outputs = processed L", std::max (expect (L, 1), expect (R, 1)));
        p->listenMode = 2;
        run (1, 0.25f, tot, L, R);
        check ("listen R: both outputs = processed R", std::max (expect (L, 0.25f), expect (R, 0.25f)));
        p->listenMode = 0;
        run (1, 0.25f, tot, L, R);
        check ("listen ST: stereo restored", std::max (expect (L, 1), expect (R, 0.25f)));
    }

    // ---- offline render ----
    {
        const double frs = 96000.0;
        const int len = 96000; // 1 s
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("qeq_test");
        dir.deleteRecursively();
        dir.createDirectory();
        auto src = dir.getChildFile ("Test Track.wav");
        juce::AudioBuffer<float> x (2, len);
        x.clear();
        juce::Random rr (7);
        for (int i = 0; i < len; ++i) { x.setSample (0, i, 0.25f * (rr.nextFloat() * 2 - 1)); x.setSample (1, i, 0.0f); }
        x.setSample (1, 1000, 0.5f); // impulse on R
        {
            juce::StringPairArray md;
            md.set (juce::WavAudioFormat::bwavDescription, "unit test");
            md.set (juce::WavAudioFormat::bwavCodingHistory, "A=PCM,F=96000,W=24,M=stereo,T=test\r\n");
            std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (src.createOutputStream().release(), frs, 2, 32, md, 0));
            w->writeFromAudioSampleBuffer (x, 0, len);
        }
        RenderSettings rs { curveLibrary()[0], curveLibrary()[1], 6.0, 0.0f, ChannelMode::Stereo };
        NamingOptions no;
        const auto name = buildOutputName (src, no, rs);
        check ("naming: suffix", name == "Test Track_QEQ_dec-CDemph5015.wav" ? 0.0 : 1.0);
        no.suffix = false; no.text = "J-42";
        rs.gainDb = -1.5f; rs.mode = ChannelMode::MidOnly;
        const auto name2 = buildOutputName (src, no, rs);
        std::printf ("  %s\n  %s\n", name.toRawUTF8(), name2.toRawUTF8());
        check ("naming: prefix + extras", name2 == "J-42_dec-CDemph5015_Mid-only_minus1p50dB_Test Track.wav" ? 0.0 : 1.0);
        rs.gainDb = 0.0f; rs.mode = ChannelMode::Stereo;

        auto out = uniqueOutputFile (dir, name);
        OfflineRenderer job (src, out, rs, OutFormat::Float32);
        job.startThread();
        while (! job.finished.load()) juce::Thread::sleep (10);
        job.stopThread (1000);
        check ("offline render ok", job.ok ? 0.0 : 1.0);
        if (! job.ok) std::printf ("  %s\n", job.message.toRawUTF8());

        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (out));
        check ("offline: same length", rd && rd->lengthInSamples == len ? 0.0 : 1.0);
        check ("offline: same sample rate", rd && rd->sampleRate == frs ? 0.0 : 1.0);
        juce::AudioBuffer<float> y (2, len);
        rd->read (&y, 0, len, 0, true, true);
        const auto irf = designMinimumPhase (makeNet (rs.applied, rs.wanted), frs, 6.0).ir;
        double e = 0;
        for (int c = 0; c < 2; ++c)
            for (int n = 0; n < len; ++n)
            {
                double acc = 0;
                const int kmax = std::min (n, (int) irf.size() - 1);
                for (int k = 0; k <= kmax; ++k) acc += (double) irf[(size_t) k] * x.getSample (c, n - k);
                e = std::max (e, std::abs (acc - y.getSample (c, n)));
            }
        check ("offline: output = input * IR (no offset)", e < 1e-5 ? e : 1.0);
        const auto hist = rd->metadataValues[juce::WavAudioFormat::bwavCodingHistory];
        std::printf ("  coding history:\n%s", hist.toRawUTF8());
        check ("offline: BWF description kept", rd->metadataValues[juce::WavAudioFormat::bwavDescription] == "unit test" ? 0.0 : 1.0);
        check ("offline: coding history appended", hist.contains ("T=test") && hist.contains ("QualiaEQ") ? 0.0 : 1.0);

        // coding history switched off: source metadata kept, no QualiaEQ line
        {
            auto rs3 = rs; rs3.writeCodingHistory = false;
            auto out3 = dir.getChildFile ("nohist.wav");
            OfflineRenderer job3 (src, out3, rs3, OutFormat::Float32);
            job3.startThread();
            while (! job3.finished.load()) juce::Thread::sleep (10);
            std::unique_ptr<juce::AudioFormatReader> rd3 (fm.createReaderFor (out3));
            const auto h3 = rd3 ? rd3->metadataValues[juce::WavAudioFormat::bwavCodingHistory] : juce::String();
            check ("offline: BWF history off -> source history only", rd3 && h3.contains ("T=test") && ! h3.contains ("QualiaEQ") ? 0.0 : 1.0);
        }

        // edge cases: short mono 16-bit file, 4-channel file
        {
            auto writeTest = [&] (const juce::File& f, int ch, int n, double rate, int bits)
            {
                juce::AudioBuffer<float> t (ch, n);
                juce::Random rq (3);
                for (int c = 0; c < ch; ++c) for (int i = 0; i < n; ++i) t.setSample (c, i, 0.2f * (rq.nextFloat() * 2 - 1));
                std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (f.createOutputStream().release(), rate, (unsigned) ch, bits, {}, 0));
                w->writeFromAudioSampleBuffer (t, 0, n);
            };
            auto renderTo = [&] (const juce::File& in, OutFormat fmt) -> std::unique_ptr<juce::AudioFormatReader>
            {
                auto o = in.getSiblingFile (in.getFileNameWithoutExtension() + "_out.wav");
                OfflineRenderer j (in, o, rs, fmt);
                j.startThread();
                while (! j.finished.load()) juce::Thread::sleep (5);
                if (! j.ok) std::printf ("  %s\n", j.message.toRawUTF8());
                return std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (o));
            };
            auto m = dir.getChildFile ("mono.wav");
            writeTest (m, 1, 1000, 44100.0, 16);
            auto rm = renderTo (m, OutFormat::SameAsSource);
            check ("offline: short mono 16-bit -> same length/format", rm && rm->numChannels == 1 && rm->lengthInSamples == 1000 && rm->bitsPerSample == 16 ? 0.0 : 1.0);
            auto q = dir.getChildFile ("quad.wav");
            writeTest (q, 4, 20000, 48000.0, 24);
            auto rq4 = renderTo (q, OutFormat::SameAsSource);
            check ("offline: 4-channel 24-bit -> 4 channels, same length", rq4 && rq4->numChannels == 4 && rq4->lengthInSamples == 20000 && rq4->bitsPerSample == 24 ? 0.0 : 1.0);
        }

        // 16-bit, unique naming
        auto out2 = uniqueOutputFile (dir, name);
        OfflineRenderer job2 (src, out2, rs, OutFormat::Int16);
        job2.startThread();
        while (! job2.finished.load()) juce::Thread::sleep (10);
        std::unique_ptr<juce::AudioFormatReader> rd2 (fm.createReaderFor (out2));
        std::printf ("  second output: %s, %d-bit\n", out2.getFileName().toRawUTF8(), rd2 ? (int) rd2->bitsPerSample : 0);
        check ("offline: 16-bit + unique name", rd2 && rd2->bitsPerSample == 16 && out2.getFileName().endsWith ("_2.wav") ? 0.0 : 1.0);
    }

    std::printf (failures == 0 ? "ALL TESTS PASSED\n" : "%d FAILURES\n", failures);
    return failures;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 1 && juce::String (argv[1]) == "--selftest") return selfTest();
    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
    const int applied = argc > 2 ? juce::String (argv[2]).getIntValue() : 0;
    const int wanted = argc > 3 ? juce::String (argv[3]).getIntValue() : 1;
    const double fs = argc > 4 ? juce::String (argv[4]).getDoubleValue() : 44100.0;
    const bool light = argc > 5 && juce::String (argv[5]) == "light";

    std::unique_ptr<juce::AudioProcessor> base (createPluginFilter());
    auto* p = dynamic_cast<qeq::QualiaEQProcessor*> (base.get());
    auto setChoice = [&] (const char* id, int idx)
    {
        auto* prm = p->apvts.getParameter (id);
        prm->setValueNotifyingHost (prm->convertTo0to1 ((float) idx));
    };
    setChoice ("applied", applied);
    setChoice ("wanted", wanted);
    p->prepareToPlay (fs, 512);

    // pink-ish noise through the processor so the analyser has content
    juce::Random rnd (1);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    float b0 = 0, b1 = 0, b2 = 0;
    auto fill = [&]
    {
        for (int i = 0; i < 512; ++i)
        {
            const float w = rnd.nextFloat() * 2.0f - 1.0f;
            b0 = 0.99765f * b0 + w * 0.0990460f;
            b1 = 0.96300f * b1 + w * 0.2965164f;
            b2 = 0.57000f * b2 + w * 1.0526913f;
            const float v = (std::getenv ("QEQ_LEVEL") ? juce::String (std::getenv ("QEQ_LEVEL")).getFloatValue() : 0.12f) * (b0 + b1 + b2 + w * 0.1848f);
            buf.setSample (0, i, v);
            buf.setSample (1, i, v * 0.9f);
        }
    };
    for (int blk = 0; blk < 200; ++blk)
    {
        fill();
        p->processBlock (buf, midi);
        if (std::getenv ("QEQ_DEBUG") && (blk % 20 == 0))
        {
            float mx = 0; bool bad = false;
            for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i) { float v = buf.getSample (c, i); if (! std::isfinite (v)) bad = true; else mx = std::max (mx, std::abs (v)); }
            std::printf ("blk %d max %g bad %d\n", blk, mx, (int) bad);
        }
    }

    if (auto* fp = std::getenv ("QEQ_FILE"))
    {
        p->forceFilePanel = true;
        juce::String err;
        p->loadFile (juce::File (juce::String (fp)), err);
        p->transport.setPosition (0.8);
    }
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    if (auto* ws = std::getenv ("QEQ_W")) ed->setSize (juce::String (ws).getIntValue(), std::getenv ("QEQ_H") ? juce::String (std::getenv ("QEQ_H")).getIntValue() : ed->getHeight());
    auto clickTheme = [&]
    {
        for (auto* c : ed->getChildren())
            if (auto* tb = dynamic_cast<juce::TextButton*> (c))
                if (tb->getButtonText() == "LIGHT" || tb->getButtonText() == "DARK") { tb->onClick(); return; }
    };
    if (light) clickTheme();
    if (std::getenv ("QEQ_ABOUT"))
        for (auto* c : ed->getChildren())
            if (auto* hl = dynamic_cast<qeq::ui::HeaderLink*> (c)) hl->onClick();
    if (std::getenv ("QEQ_TONES") && p->loadedFile.existsAsFile())
        for (auto* c : ed->getChildren())
            if (auto* tp = dynamic_cast<qeq::ui::TonePanel*> (c))
            {
                tp->setVisible (true);
                tp->setResult (qeq::ui::analyseFileNow (p->formatManager, p->loadedFile, 300.0));
                tp->open();
                if (auto* sel = std::getenv ("QEQ_TONES_SPEED")) juce::ignoreUnused (sel);
            }
    // let timers run so the snapshot and analyser are picked up
    for (int i = 0; i < 40; ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil (30);
        for (int blk = 0; blk < 3; ++blk) { fill(); p->processBlock (buf, midi); }
    }
    render (*ed, outDir.getChildFile ("ui_" + juce::String (applied) + "_" + juce::String (wanted) + "_" + juce::String ((int) fs)
                                      + (light ? "_light" : "") + ".png"));
    if (light) clickTheme();
    ed.reset();
    return 0;
}
