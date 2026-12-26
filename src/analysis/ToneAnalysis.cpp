// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "ToneAnalysis.h"
#include "../../third_party/pocketfft/pocketfft_hdronly.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <functional>
#include <limits>
#include <numeric>
#include <sstream>
#include <iomanip>

namespace qeq
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

double db10 (double p) { return 10.0 * std::log10 (std::max (p, 1e-30)); }
double princarg (double p) { return p - 2.0 * kPi * std::floor ((p + kPi) / (2.0 * kPi)); }

double percentile (std::vector<double> v, double q)
{
    if (v.empty()) return 0.0;
    std::sort (v.begin(), v.end());
    double pos = q * (double) (v.size() - 1);
    size_t i = (size_t) pos;
    double fr = pos - (double) i;
    return i + 1 < v.size() ? v[i] * (1 - fr) + v[i + 1] * fr : v[i];
}

double median (const std::vector<double>& v) { return percentile (v, 0.5); }

double smoothstep (double a, double b, double x)
{
    double t = std::clamp ((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3 - 2 * t);
}

std::string fmt (double v, int dec)
{
    std::ostringstream s;
    s << std::fixed << std::setprecision (dec) << v;
    return s.str();
}

struct Frame
{
    double toneMs = 0, totalMs = 0;  // mean-square estimates
    double freq = 0;
    int peakBin = 0;
    std::complex<double> peak;
    bool tonal = false, noisy = false;
};
} // namespace

std::string segmentKindName (SegmentKind k)
{
    switch (k)
    {
        case SegmentKind::Tone:      return "Tone";
        case SegmentKind::DolbyA:    return "Dolby A tone";
        case SegmentKind::DolbyB:    return "Dolby B tone";
        case SegmentKind::DolbyC:    return "Dolby C tone";
        case SegmentKind::DolbyCOld: return "Dolby C tone (pre-1982)";
        case SegmentKind::DolbyS:    return "Dolby S tone";
        case SegmentKind::DolbySR:   return "Dolby SR noise";
        case SegmentKind::Noise:     return "Noise";
        case SegmentKind::Sweep:     return "Sweep";
    }
    return "?";
}

bool isToneLike (SegmentKind k)
{
    return k != SegmentKind::Noise && k != SegmentKind::DolbySR && k != SegmentKind::Sweep;
}

// ============================================================== analyser
struct ToneAnalyzer::Impl
{
    double fs;
    int nCh, N, H;
    std::vector<double> win;
    double sumW2 = 0;
    std::unique_ptr<pocketfft::detail::pocketfft_r<double>> plan;
    std::vector<std::vector<float>> ring;   // last N samples per channel
    std::vector<std::vector<double>> prevSpec; // previous frame halfcomplex spectrum per channel
    std::vector<std::vector<Frame>> frames;
    std::vector<double> buf;
    long long written = 0; // samples per channel received
    long long nextFrameEnd;
    int minBin, maxBin;

    Impl (double sampleRate, int channels) : fs (sampleRate), nCh (std::max (1, std::min (2, channels)))
    {
        N = 1;
        while (N < (int) (fs * 0.17)) N <<= 1;
        H = N / 4;
        win.resize ((size_t) N);
        for (int i = 0; i < N; ++i)
        {
            win[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / N);
            sumW2 += win[(size_t) i] * win[(size_t) i];
        }
        plan = std::make_unique<pocketfft::detail::pocketfft_r<double>> ((size_t) N);
        ring.assign ((size_t) nCh, std::vector<float> ((size_t) N, 0.0f));
        prevSpec.assign ((size_t) nCh, std::vector<double> ((size_t) N, 0.0));
        frames.resize ((size_t) nCh);
        buf.resize ((size_t) N);
        nextFrameEnd = N;
        minBin = std::max (2, (int) std::ceil (15.0 * N / fs));
        maxBin = std::min (N / 2 - 6, (int) (std::min (0.46 * fs, 24000.0) * N / fs));
    }

    std::complex<double> bin (const std::vector<double>& s, int k) const
    {
        if (k <= 0) return { s[0], 0.0 };
        if (k >= N / 2) return { s[(size_t) N - 1], 0.0 };
        return { s[(size_t) (2 * k - 1)], s[(size_t) (2 * k)] };
    }

    void analyseFrame (int ch, long long endSample)
    {
        // ring holds samples [endSample - N, endSample) at positions (index % N)
        const auto& r = ring[(size_t) ch];
        for (int i = 0; i < N; ++i)
        {
            long long sIdx = endSample - N + i;
            buf[(size_t) i] = (double) r[(size_t) (sIdx % N)] * win[(size_t) i];
        }
        plan->exec (buf.data(), 1.0, true);

        const double norm = 2.0 / ((double) N * sumW2);
        Frame f;
        double total = 0, peakP = 0;
        int peak = minBin;
        std::vector<double> pw ((size_t) (N / 2 + 1), 0.0);
        for (int k = 2; k < N / 2; ++k)
        {
            double p = std::norm (bin (buf, k));
            pw[(size_t) k] = p;
            total += p;
            if (k >= minBin && k <= maxBin && p > peakP) { peakP = p; peak = k; }
        }
        f.totalMs = total * norm;
        f.peakBin = peak;
        f.peak = bin (buf, peak);

        // tone band: +-12 % (keeps Dolby +10 % pulses inside), at least +-4 bins
        int half = std::max (4, (int) std::ceil (peak * 0.12));
        int lo = std::max (2, peak - half), hi = std::min (N / 2 - 1, peak + half);
        double tone = 0;
        for (int k = lo; k <= hi; ++k) tone += pw[(size_t) k];
        f.toneMs = tone * norm;

        // frequency: parabolic interpolation on log magnitude, then phase-vocoder refinement
        double a = std::log (std::max (pw[(size_t) peak - 1], 1e-300)), b = std::log (std::max (pw[(size_t) peak], 1e-300)),
               c = std::log (std::max (pw[(size_t) peak + 1], 1e-300));
        double den = a - 2 * b + c;
        double delta = den < 0 ? 0.5 * (a - c) / den : 0.0;
        double binEst = peak + std::clamp (delta, -0.5, 0.5);
        auto prev = bin (prevSpec[(size_t) ch], peak);
        if (std::abs (prev) > 0 && std::abs (f.peak) > 0 && !frames[(size_t) ch].empty()
            && std::abs (frames[(size_t) ch].back().peakBin - peak) <= 1)
        {
            // window starts move by H; a bin-k component advances 2 pi k H / N per hop
            double dphi = std::arg (f.peak) - std::arg (prev);
            double expected = 2.0 * kPi * peak * H / N;
            double dev = princarg (dphi - expected);
            double pvBin = peak + dev * N / (2.0 * kPi * H);
            if (std::abs (pvBin - binEst) < 0.6) binEst = pvBin;
        }
        f.freq = binEst * fs / N;

        double other = std::max (f.totalMs - f.toneMs, f.totalMs * 1e-9);
        double snr = db10 (f.toneMs / other);
        double levelDb = db10 (2.0 * f.toneMs);
        f.tonal = snr >= 10.0 && levelDb > -80.0;

        // broadband noise: energy spread over octaves 125 Hz .. 8 kHz within 15 dB, or spectrally flat
        if (! f.tonal && db10 (f.totalMs) > -65.0)
        {
            double mn = 1e300, mx = 0;
            int bands = 0;
            for (double fc = 125.0; fc <= 8000.0 && fc < 0.4 * fs; fc *= 2)
            {
                int k0 = (int) (fc / std::sqrt (2.0) * N / fs), k1 = (int) (fc * std::sqrt (2.0) * N / fs);
                double s = 0;
                for (int k = std::max (2, k0); k < std::min (N / 2, k1); ++k) s += pw[(size_t) k];
                mn = std::min (mn, s);
                mx = std::max (mx, s);
                ++bands;
            }
            f.noisy = bands >= 5 && mn > 0 && db10 (mx / mn) < 15.0;
        }

        prevSpec[(size_t) ch].assign (buf.begin(), buf.end());
        frames[(size_t) ch].push_back (f);
    }

    void push (const float* const* data, int n)
    {
        int pos = 0;
        while (pos < n)
        {
            int take = (int) std::min<long long> (n - pos, nextFrameEnd - written);
            for (int ch = 0; ch < nCh; ++ch)
            {
                const float* src = data[std::min (ch, nCh - 1)];
                auto& r = ring[(size_t) ch];
                for (int i = 0; i < take; ++i) r[(size_t) ((written + i) % N)] = src[pos + i];
            }
            written += take;
            pos += take;
            if (written == nextFrameEnd)
            {
                for (int ch = 0; ch < nCh; ++ch) analyseFrame (ch, written);
                nextFrameEnd += H;
            }
        }
    }

    // frame i covers samples [i*H, i*H + N)
    double frameStart (int i) const { return (double) i * H / fs; }
    double frameDur() const { return (double) N / fs; }

    std::vector<Segment> segmentChannel (int ch) const
    {
        const auto& F = frames[(size_t) ch];
        const int nF = (int) F.size();
        std::vector<Segment> out;
        std::vector<char> used ((size_t) nF, 0);

        // ---- steady tones
        int i = 0;
        while (i < nF)
        {
            if (! F[(size_t) i].tonal) { ++i; continue; }
            double fref = F[(size_t) i].freq;
            std::vector<int> members { i };
            size_t nextUpdate = 4;
            int j = i + 1, lastGood = i, pending = 0, gaps = 0;
            const int maxPending = std::max (6, (int) (0.6 * fs / H)); // Dolby S pulse pairs disturb many frames
            while (j < nF)
            {
                const auto& fr = F[(size_t) j];
                double d = fr.tonal ? std::abs (fr.freq / fref - 1.0) : 1.0;
                if (d < 0.03)
                {
                    members.push_back (j); lastGood = j; pending = 0; gaps = 0;
                    if (members.size() >= nextUpdate) // the first frame may hold a Dolby pulse: follow the median
                    {
                        std::vector<double> fq;
                        for (int m : members) fq.push_back (F[(size_t) m].freq);
                        fref = median (fq);
                        nextUpdate *= 2;
                    }
                }
                else if (! fr.tonal) { if (++gaps > 2 || ++pending > maxPending) break; } // dropouts
                else if (d < 0.14) { if (++pending > maxPending) break; }              // Dolby pulse frames
                else break;
                ++j;
            }
            const double dur = (lastGood - i) * (double) H / fs + frameDur() * 0.5;
            if (dur >= 0.4 && members.size() >= 4)
            {
                // central frames only: the first and last windows straddle the edges
                std::vector<int> core;
                int cut = members.size() > 10 ? 3 : 1;
                for (size_t m = (size_t) cut; m + (size_t) cut < members.size(); ++m) core.push_back (members[m]);
                if (core.empty()) core = members;
                std::vector<double> lv, fq, sn;
                for (int m : core)
                {
                    const auto& fr = F[(size_t) m];
                    lv.push_back (db10 (2.0 * fr.toneMs));
                    fq.push_back (fr.freq);
                    sn.push_back (db10 (fr.toneMs / std::max (fr.totalMs - fr.toneMs, fr.totalMs * 1e-9)));
                }
                double fMed = median (fq);
                double fSpread = 1200.0 * std::log2 (percentile (fq, 0.9) / std::max (1e-9, percentile (fq, 0.1)));
                // a slow sweep fails the spread test; Dolby S pulse pairs spread the frames too,
                // so 400 / 850 Hz candidates go through and refineSegment() decides
                const bool dolbyCandidate = dur >= 1.2 && (std::abs (fMed / 400.0 - 1.0) < 0.05 || std::abs (fMed / 850.0 - 1.0) < 0.05);
                if (fSpread < 12.0 || dolbyCandidate)
                {
                    Segment s;
                    s.kind = SegmentKind::Tone;
                    s.channel = ch;
                    s.start = frameStart (i) + frameDur() * 0.25;
                    s.duration = frameStart (lastGood) + frameDur() * 0.75 - s.start;
                    s.frequency = s.frequencyEnd = fMed;
                    s.levelDb = median (lv);
                    s.snrDb = median (sn);
                    s.levelSpreadDb = percentile (lv, 0.9) - percentile (lv, 0.1);
                    s.frequencySpreadCents = fSpread;
                    double c1 = smoothstep (8.0, 35.0, s.snrDb);
                    double c2 = 0.5 + 0.5 * std::min (1.0, s.duration / 1.5);
                    double c3 = 1.0 / (1.0 + std::pow (s.levelSpreadDb / 3.0, 2.0)); // HF tones on real tape wander
                    double c4 = 1.0 / (1.0 + std::pow (fSpread / 8.0, 2.0));
                    s.confidence = std::clamp (c1 * c2 * c3 * c4, 0.0, 1.0);
                    out.push_back (s);
                    for (int m = i; m <= lastGood; ++m) used[(size_t) m] = 1;
                    i = lastGood + 1;
                    continue;
                }
            }
            ++i;
        }

        // ---- sweeps: runs of tonal frames not used above, gliding monotonically
        i = 0;
        while (i < nF)
        {
            if (! F[(size_t) i].tonal || used[(size_t) i]) { ++i; continue; }
            std::vector<int> run { i };
            int j = i + 1, gap = 0;
            while (j < nF && ! used[(size_t) j])
            {
                if (F[(size_t) j].tonal) { run.push_back (j); gap = 0; }
                else if (++gap > 2) break;
                ++j;
            }
            double dur = (run.back() - run.front()) * (double) H / fs + frameDur() * 0.5;
            if (dur >= 1.0 && run.size() >= 8)
            {
                int up = 0, down = 0;
                for (size_t m = 1; m < run.size(); ++m)
                {
                    double r = F[(size_t) run[m]].freq / F[(size_t) run[m - 1]].freq;
                    if (r > 1.0005) ++up; else if (r < 0.9995) ++down;
                }
                // skip the edge frames, which only partly cover the sweep
                size_t e = run.size() > 8 ? 2 : 0;
                double f0 = F[(size_t) run[e]].freq, f1 = F[(size_t) run[run.size() - 1 - e]].freq;
                double ratio = std::max (f0, f1) / std::max (1e-9, std::min (f0, f1));
                int moving = std::max (up, down);
                if (ratio >= 1.5 && moving >= 0.75 * (double) (run.size() - 1))
                {
                    Segment s;
                    s.kind = SegmentKind::Sweep;
                    s.channel = ch;
                    s.start = frameStart (run.front()) + frameDur() * 0.25;
                    s.duration = frameStart (run.back()) + frameDur() * 0.75 - s.start;
                    s.frequency = f0;
                    s.frequencyEnd = f1;
                    std::vector<double> lv;
                    for (int m : run) lv.push_back (db10 (2.0 * F[(size_t) m].toneMs));
                    s.levelDb = median (lv);
                    s.confidence = std::min (1.0, (double) moving / (double) (run.size() - 1));
                    out.push_back (s);
                }
            }
            i = run.back() + 1;
        }

        // ---- broadband noise
        i = 0;
        while (i < nF)
        {
            if (! F[(size_t) i].noisy || used[(size_t) i]) { ++i; continue; }
            std::vector<int> run { i };
            int j = i + 1, gap = 0;
            while (j < nF)
            {
                if (F[(size_t) j].noisy) { run.push_back (j); gap = 0; }
                else if (++gap > 2) break;
                ++j;
            }
            double dur = (run.back() - run.front()) * (double) H / fs + frameDur() * 0.5;
            if (dur >= 1.5)
            {
                std::vector<double> lv;
                for (int m : run) lv.push_back (db10 (F[(size_t) m].totalMs));
                double spread = percentile (lv, 0.9) - percentile (lv, 0.1);
                if (spread < 3.0 && median (lv) > -50.0) // music moves far more; quiet hiss is not a line-up signal
                {
                    Segment s;
                    s.kind = SegmentKind::Noise;
                    s.channel = ch;
                    s.start = frameStart (run.front()) + frameDur() * 0.25;
                    s.duration = frameStart (run.back()) + frameDur() * 0.75 - s.start;
                    s.levelDb = median (lv);
                    s.levelSpreadDb = spread;
                    s.confidence = 1.0 / (1.0 + std::pow (spread / 1.5, 2.0));
                    out.push_back (s);
                }
            }
            i = run.back() + 1;
        }
        return out;
    }
};

ToneAnalyzer::ToneAnalyzer (double sampleRate, int numChannels)
    : impl (std::make_unique<Impl> (sampleRate, numChannels)), fs (sampleRate) {}
ToneAnalyzer::~ToneAnalyzer() = default;

int ToneAnalyzer::frameHop() const { return impl->H; }
int ToneAnalyzer::frameSize() const { return impl->N; }

void ToneAnalyzer::process (const float* const* data, int numSamples)
{
    if (numSamples > 0) impl->push (data, numSamples);
}

std::vector<Segment> ToneAnalyzer::finish()
{
    std::vector<Segment> all;
    for (int ch = 0; ch < impl->nCh; ++ch)
    {
        auto s = impl->segmentChannel (ch);
        all.insert (all.end(), s.begin(), s.end());
    }
    std::sort (all.begin(), all.end(), [] (const Segment& a, const Segment& b)
               { return a.start != b.start ? a.start < b.start : a.channel < b.channel; });
    return all;
}

double ToneAnalyzer::interchannelPhase (double t0, double t1, double hz) const
{
    if (impl->nCh < 2) return std::numeric_limits<double>::quiet_NaN();
    const auto& L = impl->frames[0];
    const auto& R = impl->frames[1];
    std::complex<double> acc { 0, 0 };
    int n = 0;
    for (size_t i = 0; i < L.size() && i < R.size(); ++i)
    {
        double ts = impl->frameStart ((int) i);
        if (ts < t0 || ts + impl->frameDur() > t1) continue;
        if (! L[i].tonal || ! R[i].tonal || L[i].peakBin != R[i].peakBin) continue;
        if (std::abs (L[i].freq / hz - 1.0) > 0.03) continue;
        auto z = L[i].peak * std::conj (R[i].peak);
        acc += z / std::max (std::abs (z), 1e-300);
        ++n;
    }
    if (n < 2 || std::abs (acc) < 0.5 * n) return std::numeric_limits<double>::quiet_NaN();
    return std::arg (acc) * 180.0 / kPi;
}

bool ToneAnalyzer::needsRefinement (const Segment& s)
{
    if (s.kind == SegmentKind::Noise) return s.duration >= 3.0;
    if (s.kind != SegmentKind::Tone || s.duration < 1.2) return false;
    return std::abs (s.frequency / 400.0 - 1.0) < 0.05 || std::abs (s.frequency / 850.0 - 1.0) < 0.05;
}

void ToneAnalyzer::refineSegment (Segment& s, const float* x, int n, double fs)
{
    if (n < (int) (fs * 0.5)) return;

    if (s.kind == SegmentKind::Noise)
    {
        // Dolby Noise: ~20 ms gaps every 2 s. 2 ms RMS envelope, look for deep, short dips.
        int w = std::max (1, (int) (fs * 0.002));
        std::vector<double> env;
        for (int i = 0; i + w <= n; i += w)
        {
            double a = 0;
            for (int k = 0; k < w; ++k) a += (double) x[i + k] * x[i + k];
            env.push_back (a / w);
        }
        double med = median (env);
        std::vector<double> gaps;
        size_t i = 0;
        while (i < env.size())
        {
            if (env[i] < med * 0.01) // 20 dB down
            {
                size_t j = i;
                while (j < env.size() && env[j] < med * 0.01) ++j;
                double len = (double) (j - i) * w / fs;
                if (len >= 0.008 && len <= 0.045) gaps.push_back ((double) i * w / fs);
                i = j;
            }
            else ++i;
        }
        if (gaps.size() >= 2)
        {
            std::vector<double> d;
            for (size_t k = 1; k < gaps.size(); ++k) d.push_back (gaps[k] - gaps[k - 1]);
            double per = median (d);
            int ok = 0;
            for (double v : d) if (std::abs (v - 2.0) < 0.15) ++ok;
            if (std::abs (per - 2.0) < 0.15 && ok >= (int) d.size() * 0.7)
            {
                s.kind = SegmentKind::DolbySR;
                s.pulsePeriodMs = per * 1000.0;
                s.confidence = std::max (s.confidence, (double) ok / (double) d.size());
            }
        }
        return;
    }

    // Dolby tones: demodulate at the measured frequency, look at the instantaneous frequency offset.
    const double f0 = s.frequency;
    const double w0 = 2.0 * kPi * f0 / fs;
    const int L = std::max (2, (int) std::lround (fs / f0)); // one period: nulls f0 multiples (removes 2 f0 image)
    std::vector<std::complex<double>> z ((size_t) n);
    for (int i = 0; i < n; ++i) z[(size_t) i] = (double) x[i] * std::polar (1.0, -w0 * i);
    auto movingAverage = [&] (std::vector<std::complex<double>>& v)
    {
        std::vector<std::complex<double>> o (v.size());
        std::complex<double> acc { 0, 0 };
        for (size_t i = 0; i < v.size(); ++i)
        {
            acc += v[i];
            if (i >= (size_t) L) acc -= v[i - (size_t) L];
            o[i] = acc / (double) L;
        }
        v.swap (o);
    };
    movingAverage (z);
    movingAverage (z);

    std::vector<double> mag;
    for (int i = 2 * L; i < n; i += 4 * L) mag.push_back (std::abs (z[(size_t) i]));
    const double magMed = median (mag);

    // offset in Hz, decimated to 1 ms steps
    const int step = std::max (1, (int) (fs * 0.001));
    std::vector<double> off;
    for (int i = 2 * L + step; i < n; i += step)
    {
        auto a = z[(size_t) i], b = z[(size_t) (i - 1)];
        if (std::abs (a) < 0.3 * magMed) { off.push_back (0.0); continue; } // dropout
        off.push_back (std::arg (a * std::conj (b)) * fs / (2.0 * kPi));
    }
    // pulses: offset above 3.5 % of f0 (pulses are +10 %; short ones are smeared by the filter)
    const double on = 0.035 * f0, offT = 0.02 * f0;
    std::vector<double> starts, lens;
    bool inP = false;
    size_t st = 0;
    for (size_t i = 0; i < off.size(); ++i)
    {
        if (! inP && off[i] > on) { inP = true; st = i; }
        else if (inP && off[i] < offT)
        {
            inP = false;
            double len = (double) (i - st) * step / fs;
            if (len >= 0.002 && len <= 0.06) { starts.push_back ((double) st * step / fs); lens.push_back (len); }
        }
    }
    if (starts.size() < 3) return;

    // group pulses closer than 150 ms
    std::vector<double> groupStart;
    std::vector<int> groupSize;
    std::vector<double> groupSep;
    for (size_t k = 0; k < starts.size(); ++k)
    {
        if (k > 0 && starts[k] - starts[k - 1] < 0.004) continue; // hysteresis chatter
        if (! groupStart.empty() && starts[k] - starts[k - 1] < 0.15)
        {
            if (groupSize.back() == 1) groupSep.push_back (starts[k] - starts[k - 1]);
            ++groupSize.back();
        }
        else { groupStart.push_back (starts[k]); groupSize.push_back (1); }
    }
    if (groupStart.size() < 3) return;
    std::vector<double> per;
    for (size_t k = 1; k < groupStart.size(); ++k) per.push_back (groupStart[k] - groupStart[k - 1]);
    const double P = median (per);
    std::vector<double> gs (groupSize.begin(), groupSize.end());
    const double size = median (gs);
    const double sep = groupSep.empty() ? 0.0 : median (groupSep);
    const double plen = median (lens);

    // Real Dolby units drift: a Cat. 22 module was measured at 866 Hz with an 826 ms period.
    // So the nominal period is matched loosely (+-15 %) and regularity is judged against
    // the measured period itself.
    auto regular = [&]()
    {
        int ok = 0;
        for (double v : per) if (std::abs (v / P - 1.0) < 0.06) ++ok;
        return (double) ok / (double) per.size();
    };
    auto near = [&] (double target) { return std::abs (P / target - 1.0) < 0.15; };
    // carrier frequency from the samples outside the pulses (the frame median is pulled up by them)
    {
        std::vector<double> calm;
        for (double v : off) if (std::abs (v) < offT) calm.push_back (v);
        if (calm.size() > off.size() / 2) s.frequency = s.frequencyEnd = f0 + median (calm);
    }
    const bool near400 = std::abs (f0 / 400.0 - 1.0) < 0.05, near850 = std::abs (f0 / 850.0 - 1.0) < 0.05;
    SegmentKind k = SegmentKind::Tone;
    if (near850 && size < 1.5 && near (0.75))      k = SegmentKind::DolbyA;
    else if (near400 && size < 1.5 && near (0.5))  k = SegmentKind::DolbyB;
    else if (near400 && size < 1.5 && near (1.1))  k = SegmentKind::DolbyC;
    else if (near400 && size >= 1.5 && near (0.5))
    {
        if (std::abs (sep / 0.1 - 1.0) < 0.25) k = SegmentKind::DolbyS;
        else if (sep < 0.075)                  k = SegmentKind::DolbyCOld;
    }
    const double reg = regular();
    (void) plen;
    if (k != SegmentKind::Tone && reg >= 0.7)
    {
        s.kind = k;
        s.pulsePeriodMs = P * 1000.0;
        // the pulses themselves spread the frame frequencies, so judge on SNR and pulse regularity
        s.confidence = std::clamp (smoothstep (8.0, 35.0, s.snrDb) * (0.5 + 0.5 * reg), 0.0, 1.0);
    }
}

// ============================================================== events
std::vector<ToneEvent> groupEvents (const std::vector<Segment>& segs, int numChannels, const ToneAnalyzer* phaseSrc)
{
    std::vector<ToneEvent> ev;
    std::vector<char> taken (segs.size(), 0);
    for (size_t i = 0; i < segs.size(); ++i)
    {
        if (taken[i]) continue;
        const auto& a = segs[i];
        ToneEvent e;
        e.kind = a.kind;
        e.start = a.start;
        e.duration = a.duration;
        e.frequency = a.frequency;
        e.frequencyEnd = a.frequencyEnd;
        e.has[a.channel] = true;
        e.levelDb[a.channel] = a.levelDb;
        e.confidence = a.confidence;
        e.pulsePeriodMs = a.pulsePeriodMs;
        e.phaseLRDeg = std::numeric_limits<double>::quiet_NaN();
        taken[i] = 1;
        if (numChannels > 1)
        {
            for (size_t j = i + 1; j < segs.size(); ++j)
            {
                const auto& b = segs[j];
                if (taken[j] || b.channel == a.channel) continue;
                if (b.start > a.start + a.duration) break;
                double ov = std::min (a.start + a.duration, b.start + b.duration) - std::max (a.start, b.start);
                bool sameKindClass = isToneLike (a.kind) == isToneLike (b.kind) && (a.kind == SegmentKind::Sweep) == (b.kind == SegmentKind::Sweep);
                bool sameF = ! isToneLike (a.kind) || std::abs (b.frequency / a.frequency - 1.0) < 0.01;
                if (ov > 0.5 * std::min (a.duration, b.duration) && sameKindClass && sameF)
                {
                    e.has[b.channel] = true;
                    e.levelDb[b.channel] = b.levelDb;
                    e.start = std::min (a.start, b.start);
                    e.duration = std::max (a.start + a.duration, b.start + b.duration) - e.start;
                    e.confidence = std::min (a.confidence, b.confidence);
                    if (b.kind != SegmentKind::Tone && a.kind == SegmentKind::Tone) { e.kind = b.kind; e.pulsePeriodMs = b.pulsePeriodMs; }
                    taken[j] = 1;
                    if (phaseSrc != nullptr && isToneLike (e.kind))
                        e.phaseLRDeg = phaseSrc->interchannelPhase (std::max (a.start, b.start), std::min (a.start + a.duration, b.start + b.duration), e.frequency);
                    break;
                }
            }
        }
        ev.push_back (e);
    }
    return ev;
}

int pickReference (const std::vector<ToneEvent>& ev)
{
    // The EQ reference is the plain line-up tone (1 kHz, else 400 / 700 / 315 Hz).
    // A Dolby tone sits at Dolby level, not reference level, so it is used only if nothing else exists.
    int best = -1;
    double bestScore = -1e9;
    for (size_t i = 0; i < ev.size(); ++i)
    {
        const auto& e = ev[i];
        if (! isToneLike (e.kind)) continue;
        double dist = 1e9;
        for (double f : { 1000.0, 400.0, 700.0, 315.0 })
            dist = std::min (dist, std::abs (std::log2 (e.frequency / f)) + (f == 1000.0 ? 0.0 : 0.05));
        double score = (dist < 0.06 ? 500.0 : 0.0) - dist * 100.0;
        if (e.kind != SegmentKind::Tone) score -= 1000.0;
        score += e.confidence * 5.0 - (double) i * 0.01; // surer, earlier
        if (score > bestScore) { bestScore = score; best = (int) i; }
    }
    return best;
}

double nominalFrequency (double hz)
{
    static const double list[] = { 20, 25, 31.5, 40, 50, 60, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 700, 800, 850,
                                   1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 14000, 15000,
                                   16000, 18000, 20000 };
    double best = hz, bd = 1e9;
    for (double f : list)
    {
        double d = std::abs (std::log (hz / f));
        if (d < bd) { bd = d; best = f; }
    }
    return bd < std::log (1.06) ? best : 0.0;
}

std::vector<std::string> eventWarnings (const std::vector<ToneEvent>& ev, int ref)
{
    std::vector<std::string> w;
    double worstPhase = 0, worstF = 0;
    for (const auto& e : ev)
        if (isToneLike (e.kind) && e.frequency >= 4000.0 && ! std::isnan (e.phaseLRDeg) && std::abs (e.phaseLRDeg) > std::abs (worstPhase))
        { worstPhase = e.phaseLRDeg; worstF = e.frequency; }
    if (std::abs (worstPhase) > 30.0)
        w.push_back ("L/R phase is " + fmt (worstPhase, 0) + " deg at " + fmt (worstF / 1000.0, 1)
                     + " kHz: check replay azimuth before judging the HF tones.");
    // speed: independent oscillators agreeing on the same offset point to the tape, not the oscillators
    {
        std::vector<double> off;
        for (const auto& e : ev)
        {
            if (! isToneLike (e.kind)) continue;
            double nom = e.kind == SegmentKind::DolbyA ? 850.0 : e.kind == SegmentKind::Tone ? nominalFrequency (e.frequency) : 400.0;
            if (nom > 0 && std::abs (e.frequency / nom - 1.0) < 0.05) off.push_back (e.frequency / nom - 1.0);
        }
        size_t bestN = 0;
        double bestC = 0;
        for (double c : off)
        {
            std::vector<double> in;
            for (double o : off) if (std::abs (o - c) < 0.004) in.push_back (o);
            if (in.size() > bestN) { bestN = in.size(); bestC = median (in); }
        }
        if (bestN >= 3 && bestN * 2 > off.size() && std::abs (bestC) > 0.003)
            w.push_back (std::to_string (bestN) + " of " + std::to_string (off.size()) + " tones read " + (bestC > 0 ? "+" : "-")
                         + fmt (std::abs (bestC) * 100.0, 1) + "% from nominal. Line-up oscillators were often this far out; "
                         + "only if these tones came from separate oscillators does it point to a speed error.");
    }
    if (ref >= 0 && ref < (int) ev.size() && ev[(size_t) ref].has[0] && ev[(size_t) ref].has[1])
    {
        double d = ev[(size_t) ref].levelDb[0] - ev[(size_t) ref].levelDb[1];
        if (std::abs (d) > 1.0)
            w.push_back ("Reference tone differs by " + fmt (d, 1) + " dB between L and R (L - R).");
    }
    return w;
}

// ============================================================== inference
double correctionDb (const NetCurve& n, double hz, double refHz)
{
    double a = idealMagnitude (n, hz), b = idealMagnitude (n, refHz);
    if (! std::isfinite (a) || ! std::isfinite (b) || a <= 0 || b <= 0) return 0.0;
    return 20.0 * std::log10 (a / b);
}

namespace
{
bool inFamily (const Curve& c, CurveFamily f, const std::string& speed)
{
    if (c.group == "Custom") return false;
    if (c.group == "Flat") return true;
    if (! speed.empty())
    {
        if (speed == "cassette") { if (c.group != "Cassette") return false; }
        else if (c.name.find (speed) == std::string::npos || c.name.find ("1" + speed) != std::string::npos) return false; // "15 ips" must not match "1.875"
    }
    switch (f)
    {
        case CurveFamily::TapeAndCassette: return c.group == "Reel-to-reel tape" || c.group == "Cassette";
        case CurveFamily::Disc:            return c.group == "RIAA" || c.group == "Pre-RIAA LP / 45" || c.group == "78 rpm";
        case CurveFamily::EmphasisFM:      return c.group == "Digital emphasis / FM";
        case CurveFamily::All:             return true;
    }
    return true;
}

double magFactor (FactorType t, double tau, double hz)
{
    double x = 2.0 * kPi * hz * tau;
    double m = std::sqrt (1.0 + x * x);
    switch (t)
    {
        case FactorType::Zero:        return m;
        case FactorType::Pole:        return 1.0 / m;
        case FactorType::BassNoShelf: return m / x;
        case FactorType::BassCut:     return x / m;
    }
    return 1.0;
}

struct Stats { double rms = 0, mx = 0; std::vector<double> res; };

Stats evaluate (const std::vector<ToneMeasurement>& t, const std::vector<double>& dev, int ref,
                const std::function<double (double)>& corr)
{
    Stats s;
    double sw = 0, acc = 0;
    const double c0 = corr (t[(size_t) ref].frequency);
    s.res.resize (t.size());
    for (size_t i = 0; i < t.size(); ++i)
    {
        double r = dev[i] + (corr (t[i].frequency) - c0);
        s.res[i] = r;
        if ((int) i == ref) continue;
        acc += t[i].weight * r * r;
        sw += t[i].weight;
        s.mx = std::max (s.mx, std::abs (r));
    }
    s.rms = sw > 0 ? std::sqrt (acc / sw) : 0.0;
    return s;
}

std::string pairLabel (const Curve& a, const Curve& w)
{
    return "Replayed as " + a.name + ", should be " + w.name;
}

// Nelder-Mead on a small parameter vector
std::vector<double> nelderMead (std::function<double (const std::vector<double>&)> f, std::vector<double> x0, double step, int iters)
{
    const size_t n = x0.size();
    std::vector<std::vector<double>> p (n + 1, x0);
    for (size_t i = 0; i < n; ++i) p[i + 1][i] += step;
    std::vector<double> v (n + 1);
    for (size_t i = 0; i <= n; ++i) v[i] = f (p[i]);
    for (int it = 0; it < iters; ++it)
    {
        std::vector<size_t> idx (n + 1);
        std::iota (idx.begin(), idx.end(), 0);
        std::sort (idx.begin(), idx.end(), [&] (size_t a, size_t b) { return v[a] < v[b]; });
        auto P = p; auto V = v;
        for (size_t i = 0; i <= n; ++i) { p[i] = P[idx[i]]; v[i] = V[idx[i]]; }
        std::vector<double> c (n, 0.0);
        for (size_t i = 0; i < n; ++i) for (size_t k = 0; k < n; ++k) c[k] += p[i][k] / (double) n;
        auto lerp = [&] (double t) { std::vector<double> r (n); for (size_t k = 0; k < n; ++k) r[k] = c[k] + t * (p[n][k] - c[k]); return r; };
        auto xr = lerp (-1.0); double fr = f (xr);
        if (fr < v[0]) { auto xe = lerp (-2.0); double fe = f (xe); if (fe < fr) { p[n] = xe; v[n] = fe; } else { p[n] = xr; v[n] = fr; } }
        else if (fr < v[n - 1]) { p[n] = xr; v[n] = fr; }
        else
        {
            auto xc = lerp (0.5); double fc = f (xc);
            if (fc < v[n]) { p[n] = xc; v[n] = fc; }
            else for (size_t i = 1; i <= n; ++i) { for (size_t k = 0; k < n; ++k) p[i][k] = p[0][k] + 0.5 * (p[i][k] - p[0][k]); v[i] = f (p[i]); }
        }
    }
    size_t b = (size_t) (std::min_element (v.begin(), v.end()) - v.begin());
    return p[b];
}
} // namespace

InferenceResult inferCorrection (const std::vector<ToneMeasurement>& tonesIn, int ref, const InferenceOptions& opt)
{
    InferenceResult R;
    if (ref < 0 || ref >= (int) tonesIn.size() || tonesIn.size() < 2) return R;

    // usable band
    const double fmax = std::min (22000.0, 0.45 * opt.sampleRate);
    std::vector<ToneMeasurement> t = tonesIn;
    const double refLvl = t[(size_t) ref].levelDb, refExp = t[(size_t) ref].expectedRelDb;
    R.deviationDb.resize (t.size());
    for (size_t i = 0; i < t.size(); ++i)
    {
        R.deviationDb[i] = (t[i].levelDb - refLvl) - (t[i].expectedRelDb - refExp);
        if (t[i].frequency < 20.0 || t[i].frequency > fmax) t[i].weight = 0.0;
    }
    auto none = [] (double) { return 0.0; };
    auto base = evaluate (t, R.deviationDb, ref, none);
    R.rmsUncorrectedDb = base.rms;

    int nUsed = 0, nHF = 0, nLF = 0;
    const double fRef = t[(size_t) ref].frequency;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if ((int) i == ref || t[i].weight <= 0) continue;
        ++nUsed;
        if (t[i].frequency > 2500.0 && t[i].frequency > fRef * 1.5) ++nHF;
        if (t[i].frequency < 400.0 && t[i].frequency < fRef / 1.5) ++nLF;
    }
    if (nUsed == 0) { R.notes.push_back ("Only the reference tone is in use: nothing to compare."); return R; }
    if (base.rms < 0.25)
        R.notes.push_back ("Tones already match the expected levels within " + fmt (base.mx, 2) + " dB: no EQ change needed.");

    // ---- library pairs
    const auto& lib = curveLibrary();
    struct Cand { CurveSuggestion s; std::vector<double> sig; bool sameGroup; };
    std::vector<Cand> cands;
    std::vector<double> sigF;
    for (double f = 31.5; f < fmax; f *= 1.5) sigF.push_back (f);
    for (int a = 0; a < (int) lib.size(); ++a)
    {
        if (! inFamily (lib[(size_t) a], opt.family, opt.speed)) continue;
        if (opt.fixedApplied >= 0 && a != opt.fixedApplied) continue;
        for (int w = 0; w < (int) lib.size(); ++w)
        {
            if (w == a || ! inFamily (lib[(size_t) w], opt.family, opt.speed)) continue;
            NetCurve net = makeNet (lib[(size_t) a], lib[(size_t) w]);
            if (net.factors.empty()) continue; // identical response: same as no correction
            auto corr = [&] (double hz) { return correctionDb (net, hz, fRef); };
            auto st = evaluate (t, R.deviationDb, ref, corr);
            Cand c;
            c.s.applied = a;
            c.s.wanted = w;
            c.s.label = pairLabel (lib[(size_t) a], lib[(size_t) w]);
            c.s.rmsResidualDb = st.rms;
            c.s.maxResidualDb = st.mx;
            c.s.residualDb = st.res;
            for (double f : sigF) c.sig.push_back (corr (f));
            c.sameGroup = lib[(size_t) a].group == lib[(size_t) w].group || lib[(size_t) a].group == "Flat";
            cands.push_back (std::move (c));
        }
    }
    std::stable_sort (cands.begin(), cands.end(), [] (const Cand& x, const Cand& y)
    {
        if (std::abs (x.s.rmsResidualDb - y.s.rmsResidualDb) > 1e-6) return x.s.rmsResidualDb < y.s.rmsResidualDb;
        return x.sameGroup && ! y.sameGroup;
    });
    struct Group { Cand head; std::vector<std::pair<int, int>> members; };
    std::vector<Group> kept;
    for (auto& c : cands)
    {
        if (c.s.rmsResidualDb > base.rms - 0.1) break;
        bool dup = false;
        for (auto& k : kept)
        {
            double md = 0;
            for (size_t i = 0; i < c.sig.size(); ++i) md = std::max (md, std::abs (c.sig[i] - k.head.sig[i]));
            if (md < 0.02) { k.members.push_back ({ c.s.applied, c.s.wanted }); dup = true; break; }
        }
        if (! dup && kept.size() < 8) kept.push_back ({ c, { { c.s.applied, c.s.wanted } } });
    }
    // among responses that are the same, name the pair that reads most plausibly:
    // same tape speed in both names, then same group
    auto speedOf = [] (const std::string& n)
    {
        for (const char* sp : { "1.875 ips", "3.75 ips", "7.5 ips", "15 ips", "30 ips" })
            if (n.find (sp) != std::string::npos) return std::string (sp);
        return std::string();
    };
    for (auto& k : kept)
    {
        int bestScore = -1;
        std::pair<int, int> bestPair = k.members.front();
        for (auto& m : k.members)
        {
            const auto& A = lib[(size_t) m.first];
            const auto& W = lib[(size_t) m.second];
            auto sa = speedOf (A.name), sw = speedOf (W.name);
            int sc = (! sa.empty() && sa == sw ? 2 : 0) + (A.group == W.group ? 1 : 0);
            if (sc > bestScore) { bestScore = sc; bestPair = m; }
        }
        CurveSuggestion s = k.head.s;
        s.applied = bestPair.first;
        s.wanted = bestPair.second;
        s.label = pairLabel (lib[(size_t) s.applied], lib[(size_t) s.wanted]);
        for (auto& m : k.members)
            if (m != bestPair) s.equivalents.push_back (pairLabel (lib[(size_t) m.first], lib[(size_t) m.second]));
        R.standards.push_back (s);
    }

    // ---- custom time-constant fit: HF shelf (1+sTa)/(1+sTb), LF shelf (1+sTc)/(1+sTd)
    const bool fitHF = nHF >= 2, fitLF = nLF >= 2;
    if (fitHF || fitLF)
    {
        auto model = [&] (const std::vector<double>& p)
        {
            // p in log10(seconds): [a, b] (HF) then [c, d] (LF) when fitted
            size_t k = 0;
            double Ta = 0, Tb = 0, Tc = 0, Td = 0;
            if (fitHF) { Ta = std::pow (10.0, p[k]); Tb = std::pow (10.0, p[k + 1]); k += 2; }
            if (fitLF) { Tc = std::pow (10.0, p[k]); Td = std::pow (10.0, p[k + 1]); }
            return [=] (double hz)
            {
                double g = 1.0;
                if (fitHF) g *= magFactor (FactorType::Zero, Ta, hz) * magFactor (FactorType::Pole, Tb, hz);
                if (fitLF) g *= magFactor (FactorType::Zero, Tc, hz) * magFactor (FactorType::Pole, Td, hz);
                return 20.0 * std::log10 (g);
            };
        };
        auto clampP = [&] (std::vector<double> p)
        {
            size_t k = 0;
            if (fitHF) { for (int q = 0; q < 2; ++q) p[k + (size_t) q] = std::clamp (p[k + (size_t) q], std::log10 (2e-6), std::log10 (800e-6)); k += 2; }
            if (fitLF) for (int q = 0; q < 2; ++q) p[k + (size_t) q] = std::clamp (p[k + (size_t) q], std::log10 (100e-6), std::log10 (30000e-6));
            return p;
        };
        auto cost = [&] (const std::vector<double>& p)
        {
            auto q = clampP (p);
            double penalty = 0;
            for (size_t i = 0; i < p.size(); ++i) penalty += std::pow (p[i] - q[i], 2.0) * 100.0;
            auto st = evaluate (t, R.deviationDb, ref, model (q));
            return st.rms * st.rms + penalty;
        };
        // coarse grid per band, then joint refinement
        std::vector<double> best;
        if (fitHF) { best.push_back (std::log10 (50e-6)); best.push_back (std::log10 (50e-6)); }
        if (fitLF) { best.push_back (std::log10 (3180e-6)); best.push_back (std::log10 (3180e-6)); }
        auto grid = [&] (size_t off, double lo, double hi)
        {
            double bc = cost (best);
            auto keep = best;
            for (int i = 0; i <= 40; ++i)
                for (int j = 0; j <= 40; ++j)
                {
                    auto p = best;
                    p[off] = lo + (hi - lo) * i / 40.0;
                    p[off + 1] = lo + (hi - lo) * j / 40.0;
                    double c = cost (p);
                    if (c < bc) { bc = c; keep = p; }
                }
            best = keep;
        };
        if (fitHF) grid (0, std::log10 (2e-6), std::log10 (800e-6));
        if (fitLF) grid (fitHF ? 2 : 0, std::log10 (100e-6), std::log10 (30000e-6));
        for (int round = 0; round < 3; ++round) best = clampP (nelderMead (cost, best, 0.05, 400));

        auto st = evaluate (t, R.deviationDb, ref, model (best));
        CurveSuggestion cs;
        cs.label = "Custom fit";
        cs.rmsResidualDb = st.rms;
        cs.maxResidualDb = st.mx;
        cs.residualDb = st.res;
        size_t k = 0;
        auto addPair = [&] (double zT, double pT)
        {
            if (std::abs (std::log10 (zT / pT)) < 0.004) return; // no change in this band
            cs.customFactors.push_back ({ FactorType::Zero, zT });
            cs.customFactors.push_back ({ FactorType::Pole, pT });
        };
        if (fitHF) { addPair (std::pow (10.0, best[0]), std::pow (10.0, best[1])); k = 2; }
        if (fitLF) addPair (std::pow (10.0, best[k]), std::pow (10.0, best[k + 1]));
        int params = (fitHF ? 2 : 0) + (fitLF ? 2 : 0);
        int pts = (fitHF ? nHF : 0) + (fitLF ? nLF : 0);
        cs.exactFit = pts <= params;
        if (! cs.customFactors.empty() && st.rms < base.rms - 0.1)
        {
            std::string d;
            for (auto& f : cs.customFactors)
                d += (d.empty() ? "" : "  ") + std::string (f.type == FactorType::Zero ? "Rise " : "Fall ") + fmt (f.tau * 1e6, f.tau < 1e-4 ? 1 : 0) + " us";
            cs.label = "Custom fit: " + d;
            R.custom = cs;
            R.customValid = true;
        }
    }

    // ---- notes
    double bestRms = base.rms;
    const CurveSuggestion* bestS = nullptr;
    for (auto& s : R.standards) if (s.rmsResidualDb < bestRms) { bestRms = s.rmsResidualDb; bestS = &s; }
    if (R.customValid && R.custom.rmsResidualDb < bestRms) { bestRms = R.custom.rmsResidualDb; bestS = &R.custom; }
    {
        // HF still low after the best correction -> loss that no first-order EQ explains
        int hi = -1;
        for (size_t i = 0; i < t.size(); ++i)
            if ((int) i != ref && t[i].weight > 0 && t[i].frequency > 8000.0 && (hi < 0 || t[i].frequency > t[(size_t) hi].frequency)) hi = (int) i;
        if (hi >= 0)
        {
            double r = bestS ? bestS->residualDb[(size_t) hi] : R.deviationDb[(size_t) hi];
            if (r < -1.5)
                R.notes.push_back (fmt (t[(size_t) hi].frequency / 1000.0, 1) + " kHz is still " + fmt (-r, 1)
                                   + " dB low after the best fit: a loss this steep usually means azimuth, head wear or contact, not EQ.");
        }
    }
    if (R.standards.empty() && ! R.customValid && base.rms >= 0.25)
        R.notes.push_back ("No curve in this family improves the match.");
    if (! fitHF && nHF == 1) R.notes.push_back ("Only one HF tone: the custom fit needs at least two above 2.5 kHz.");
    return R;
}
} // namespace qeq
