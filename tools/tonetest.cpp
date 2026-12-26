// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// Headless test of the line-up tone analysis on synthetic tape headers.
#include "../src/analysis/ToneAnalysis.h"
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace qeq;
static const double PI = 3.14159265358979323846;
static int failures = 0;

static void check (bool ok, const std::string& what)
{
    std::printf ("%s  %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (! ok) ++failures;
}

static int findCurve (const std::string& tag)
{
    const auto& lib = curveLibrary();
    for (size_t i = 0; i < lib.size(); ++i) if (lib[i].tag == tag) return (int) i;
    return -1;
}

struct Gen
{
    double fs;
    std::vector<float> L, R;
    std::mt19937 rng { 1234 };
    double wowPhase = 0;
    explicit Gen (double rate) : fs (rate) {}

    void silence (double sec, double hissDb = -70)
    {
        std::normal_distribution<double> n (0, std::pow (10.0, hissDb / 20.0));
        for (int i = 0; i < (int) (sec * fs); ++i) { L.push_back ((float) n (rng)); R.push_back ((float) n (rng)); }
    }
    // steady tone with wow, hiss, optional frequency pulses (Dolby), L/R phase offset
    void tone (double sec, double f, double dbL, double dbR, double hissDb = -62,
               double pulseMs = 0, double periodMs = 0, int pulses = 1, double sepMs = 0, double phaseDeg = 0)
    {
        std::normal_distribution<double> n (0, std::pow (10.0, hissDb / 20.0));
        double aL = std::sqrt (2.0) * std::pow (10.0, dbL / 20.0) / std::sqrt (2.0), aR = std::pow (10.0, dbR / 20.0);
        aL = std::pow (10.0, dbL / 20.0);
        double ph = 0;
        int N = (int) (sec * fs);
        for (int i = 0; i < N; ++i)
        {
            double t = i / fs;
            double inst = f * (1.0 + 0.001 * std::sin (2 * PI * 0.5 * (t + wowPhase))); // 0.1 % wow
            if (pulseMs > 0)
            {
                double tm = std::fmod (t * 1000.0, periodMs);
                for (int p = 0; p < pulses; ++p)
                    if (tm >= p * sepMs && tm < p * sepMs + pulseMs) inst *= 1.10;
            }
            ph += 2 * PI * inst / fs;
            L.push_back ((float) (aL * std::sin (ph) + n (rng)));
            R.push_back ((float) (aR * std::sin (ph - phaseDeg * PI / 180.0) + n (rng)));
        }
        wowPhase += sec;
    }
    void sweep (double sec, double f0, double f1, double db)
    {
        double a = std::pow (10.0, db / 20.0), ph = 0;
        int N = (int) (sec * fs);
        for (int i = 0; i < N; ++i)
        {
            double f = f0 * std::pow (f1 / f0, (double) i / N);
            ph += 2 * PI * f / fs;
            L.push_back ((float) (a * std::sin (ph)));
            R.push_back ((float) (a * std::sin (ph)));
        }
    }
    void dolbyNoise (double sec, double rmsDb)
    {
        // Paul Kellet pink filter
        std::normal_distribution<double> n (0, 1);
        double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
        std::vector<double> x;
        int N = (int) (sec * fs);
        for (int i = 0; i < N; ++i)
        {
            double w = n (rng);
            b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
            b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
            x.push_back (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362); b6 = w * 0.115926;
        }
        double ms = 0; for (double v : x) ms += v * v; ms /= x.size();
        double g = std::pow (10.0, rmsDb / 20.0) / std::sqrt (ms);
        for (int i = 0; i < N; ++i)
        {
            double t = i / fs;
            bool gap = std::fmod (t, 2.0) >= 1.0 && std::fmod (t, 2.0) < 1.02;
            float v = gap ? 0.0f : (float) (x[(size_t) i] * g);
            L.push_back (v); R.push_back (v);
        }
    }
};

static std::vector<Segment> analyse (Gen& g, ToneAnalyzer& an)
{
    const int blk = 4096;
    for (size_t p = 0; p < g.L.size(); p += blk)
    {
        int n = (int) std::min<size_t> (blk, g.L.size() - p);
        const float* d[2] = { g.L.data() + p, g.R.data() + p };
        an.process (d, n);
    }
    auto segs = an.finish();
    for (auto& s : segs)
        if (ToneAnalyzer::needsRefinement (s))
        {
            size_t a = (size_t) (s.start * g.fs), n = (size_t) (s.duration * g.fs);
            const auto& src = s.channel == 0 ? g.L : g.R;
            ToneAnalyzer::refineSegment (s, src.data() + a, (int) n, g.fs);
        }
    return segs;
}

static void print (const std::vector<ToneEvent>& ev)
{
    for (auto& e : ev)
        std::printf ("    %6.2fs %5.2fs  %-24s %9.2f Hz  L %7.2f  R %7.2f  conf %.2f  ph %6.1f  per %.0f\n",
                     e.start, e.duration, segmentKindName (e.kind).c_str(), e.frequency,
                     e.levelDb[0], e.levelDb[1], e.confidence, e.phaseLRDeg, e.pulsePeriodMs);
}

int main()
{
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::printf ("\n=== %.0f Hz: NAB 15 ips test tape replayed with IEC 15 ips, Dolby B, SR, sweep ===\n", fs);
        // deviation the replay introduces = Playback(IEC)/Playback(NAB)
        const auto& lib = curveLibrary();
        int nab = findCurve ("NAB15ips"), iec = findCurve ("IEC15ips");
        NetCurve dev = makeNet (lib[(size_t) nab], lib[(size_t) iec]);
        std::vector<double> freqs { 1000, 31.5, 63, 125, 250, 500, 2000, 4000, 8000, 10000, 12500, 16000 };
        Gen g (fs);
        g.silence (0.5);
        g.tone (6.0, 1000, -10, -10.1);            // reference 0 dB = -10 dBFS here
        g.silence (0.5);
        g.tone (5.0, 400, -14, -14, -62, 15, 500); // Dolby B tone
        g.silence (0.5);
        g.tone (5.0, 850, -12, -12, -62, 30, 750); // Dolby A tone
        g.silence (0.5);
        g.tone (5.0, 400, -14, -14, -62, 15, 500, 2, 100); // Dolby S
        g.silence (0.5);
        g.tone (5.0, 400, -14, -14, -62, 5.5, 1100);       // Dolby C
        g.silence (0.5);
        std::vector<double> truth;
        for (size_t i = 1; i < freqs.size(); ++i)
        {
            double d = correctionDb (dev, freqs[i], 1000.0);
            truth.push_back (d);
            double phase = freqs[i] >= 8000 ? 45.0 * freqs[i] / 16000.0 : 0.0; // a little azimuth error
            g.tone (3.0, freqs[i], -20 + d, -20 + d, -62, 0, 0, 1, 0, phase);  // test tape tones at -10 dB rel ref
            g.silence (0.3);
        }
        g.sweep (8.0, 20, 20000, -30);
        g.silence (0.5);
        g.dolbyNoise (8.5, -25);
        g.silence (0.5);

        ToneAnalyzer an (fs, 2);
        auto segs = analyse (g, an);
        auto ev = groupEvents (segs, 2, &an);
        print (ev);

        auto findEv = [&] (SegmentKind k) { for (auto& e : ev) if (e.kind == k) return (const ToneEvent*) &e; return (const ToneEvent*) nullptr; };
        check (findEv (SegmentKind::DolbyB) != nullptr, "Dolby B tone recognised");
        check (findEv (SegmentKind::DolbyA) != nullptr, "Dolby A tone recognised");
        check (findEv (SegmentKind::DolbyS) != nullptr, "Dolby S tone recognised");
        check (findEv (SegmentKind::DolbyC) != nullptr, "Dolby C tone recognised");
        check (findEv (SegmentKind::DolbySR) != nullptr, "Dolby SR noise recognised");
        check (findEv (SegmentKind::Sweep) != nullptr, "sweep recognised");

        // tones: measured vs truth
        std::vector<ToneMeasurement> tm;
        int ref = -1;
        double worstLvl = 0, worstF = 0;
        for (auto& e : ev)
        {
            if (e.kind != SegmentKind::Tone) continue;
            ToneMeasurement m;
            m.frequency = e.frequency;
            m.levelDb = e.levelDb[0];
            bool isRef = std::abs (e.frequency - 1000) < 5 && e.levelDb[0] > -12;
            m.expectedRelDb = isRef ? 0.0 : -10.0;
            m.weight = e.confidence;
            if (isRef) ref = (int) tm.size();
            for (size_t i = 1; i < freqs.size(); ++i)
                if (std::abs (e.frequency / freqs[i] - 1) < 0.01)
                {
                    worstLvl = std::max (worstLvl, std::abs (e.levelDb[0] - (-20 + truth[i - 1])));
                    worstF = std::max (worstF, std::abs (e.frequency / freqs[i] - 1) * 1e6);
                }
            tm.push_back (m);
        }
        check (tm.size() == freqs.size(), "all " + std::to_string (freqs.size()) + " steady tones found (got " + std::to_string (tm.size()) + ")");
        check (worstLvl < 0.05, "tone levels within 0.05 dB (worst " + std::to_string (worstLvl) + ")");
        check (worstF < 1100, "tone frequencies within 1100 ppm (0.1 % wow) (worst " + std::to_string (worstF) + " ppm)");
        int pr = pickReference (ev);
        check (pr >= 0 && ev[(size_t) pr].kind == SegmentKind::Tone && std::abs (ev[(size_t) pr].frequency - 1000) < 5, "reference picks the 1 kHz tone, not a Dolby tone");

        InferenceOptions o;
        o.sampleRate = fs;
        auto res = inferCorrection (tm, ref, o);
        std::printf ("  uncorrected rms %.2f dB\n", res.rmsUncorrectedDb);
        for (auto& s : res.standards)
            std::printf ("  %.3f dB  %s  (+%zu equivalent)\n", s.rmsResidualDb, s.label.c_str(), s.equivalents.size());
        if (res.customValid) std::printf ("  %.3f dB  %s\n", res.custom.rmsResidualDb, res.custom.label.c_str());
        for (auto& n : res.notes) std::printf ("  note: %s\n", n.c_str());
        for (auto& w : eventWarnings (ev, pr)) std::printf ("  warn: %s\n", w.c_str());
        bool top = ! res.standards.empty() && res.standards[0].rmsResidualDb < 0.05;
        bool named = false;
        if (! res.standards.empty())
        {
            auto& s = res.standards[0];
            named = (s.applied == iec && s.wanted == nab);
            for (auto& e : s.equivalents) named |= e == "Replayed as " + lib[(size_t) iec].name + ", should be " + lib[(size_t) nab].name;
        }
        check (top && named, "top suggestion is IEC -> NAB 15 ips");
        check (res.customValid && res.custom.rmsResidualDb < 0.15, "custom fit residual < 0.15 dB");

        // with the replay EQ fixed to IEC 15 ips
        o.fixedApplied = iec;
        auto r2 = inferCorrection (tm, ref, o);
        check (! r2.standards.empty() && r2.standards[0].wanted == nab, "fixed replay EQ: wanted = NAB 15 ips");

        // phase measurement on the HF tones
        bool phaseOk = false;
        for (auto& e : ev)
            if (e.kind == SegmentKind::Tone && std::abs (e.frequency - 16000) < 50)
                phaseOk = std::abs (e.phaseLRDeg - 45.0) < 3.0;
        check (phaseOk, "L/R phase at 16 kHz = 45 deg");
    }

    // no-correction case: flat tape replayed correctly
    {
        Gen g (48000);
        g.tone (4, 1000, -10, -10);
        g.silence (0.3);
        for (double f : { 100.0, 10000.0, 15000.0 }) { g.tone (3, f, -10, -10); g.silence (0.3); }
        ToneAnalyzer an (48000, 2);
        auto ev = groupEvents (analyse (g, an), 2, &an);
        std::vector<ToneMeasurement> tm;
        for (auto& e : ev) tm.push_back ({ e.frequency, e.levelDb[0], 0.0, e.confidence });
        auto res = inferCorrection (tm, 0, InferenceOptions {});
        check (res.standards.empty() && ! res.notes.empty(), "matching tones: no suggestion, note says no change needed");
    }

    // music must not produce tones: a chord with vibrato and amplitude movement
    {
        Gen g (48000);
        std::mt19937 rng (7);
        for (int i = 0; i < 48000 * 10; ++i)
        {
            double t = i / 48000.0, v = 0;
            for (double f : { 220.0, 277.2, 329.6, 440.0 }) v += 0.1 * std::sin (2 * PI * f * t + 0.6 * std::sin (2 * PI * 5.5 * t)) * (0.6 + 0.4 * std::sin (2 * PI * 0.7 * t + f));
            g.L.push_back ((float) v); g.R.push_back ((float) v);
        }
        ToneAnalyzer an (48000, 2);
        auto ev = groupEvents (analyse (g, an), 2, &an);
        int tones = 0; for (auto& e : ev) if (isToneLike (e.kind)) ++tones;
        check (tones == 0, "chord with vibrato: no tones reported (" + std::to_string (tones) + ")");
    }

    std::printf ("\n%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
