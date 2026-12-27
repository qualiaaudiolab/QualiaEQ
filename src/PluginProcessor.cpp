// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "../third_party/pocketfft/pocketfft_hdronly.h"
#include <chrono>
#include <complex>

namespace qeq
{
static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "applied", 1 }, "Already decoded with",
                                                   QualiaEQProcessor::curveNames(), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "wanted", 1 }, "Correct curve",
                                                   QualiaEQProcessor::curveNames(), 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "infra", 1 }, "Infrasonic limit",
                                                  NormalisableRange<float> (2.0f, 20.0f, 0.1f, 0.6f), 6.0f,
                                                  AudioParameterFloatAttributes().withLabel ("Hz")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Output gain",
                                                  NormalisableRange<float> (-24.0f, 24.0f, 0.01f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Channel mode",
                                                   QualiaEQProcessor::channelModeNames(), 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "bypass", 1 }, "Bypass", false));
    return l;
}

juce::StringArray QualiaEQProcessor::curveNames()
{
    juce::StringArray s;
    for (auto& c : curveLibrary()) s.add (c.name);
    return s;
}

juce::StringArray QualiaEQProcessor::channelModeNames()
{
    return { "Stereo", "Mono", "Mid", "Side", "Left", "Right" };
}

QualiaEQProcessor::QualiaEQProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", makeLayout())
{
    pApplied = apvts.getRawParameterValue ("applied");
    pWanted  = apvts.getRawParameterValue ("wanted");
    pInfra   = apvts.getRawParameterValue ("infra");
    pGain    = apvts.getRawParameterValue ("gain");
    pMode    = apvts.getRawParameterValue ("mode");
    pBypass  = apvts.getRawParameterValue ("bypass");
    for (auto id : { "applied", "wanted", "infra" })
        apvts.addParameterListener (id, this);
    for (auto& p : peakIn) p = 0.0f;
    for (auto& p : peakOut) p = 0.0f;
    graveyard.reserve (16);

    formatManager.registerBasicFormats();
    readAhead.startThread (juce::Thread::Priority::normal);

    // initial design so the UI has something before prepareToPlay
    active = buildEngine (48000.0);
    std::atomic_store (&snapshot, active->snap);
    worker.startThread (juce::Thread::Priority::low);
}

QualiaEQProcessor::~QualiaEQProcessor()
{
    transport.setSource (nullptr);
    readerSource.reset();
    readAhead.stopThread (2000);
    for (auto id : { "applied", "wanted", "infra" })
        apvts.removeParameterListener (id, this);
    worker.signalThreadShouldExit();
    worker.notify();
    worker.stopThread (5000);
}

bool QualiaEQProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

CustomCurveData QualiaEQProcessor::getCustom() const
{
    std::lock_guard<std::mutex> l (customMutex);
    return custom;
}

void QualiaEQProcessor::setCustom (const CustomCurveData& c)
{
    {
        std::lock_guard<std::mutex> l (customMutex);
        custom = c;
    }
    requestDesign();
}

Curve QualiaEQProcessor::curveAt (int index) const
{
    const auto& lib = curveLibrary();
    index = juce::jlimit (0, (int) lib.size() - 1, index);
    Curve c = lib[(size_t) index];
    if (index == customCurveIndex())
    {
        const auto cc = getCustom();
        c.factors.clear();
        for (auto& k : cc.corners)
            if (k.enabled && k.tauUs > 0.0)
                c.factors.push_back ({ (FactorType) juce::jlimit (0, 3, k.type), k.tauUs * 1e-6 });
        c.ref = cc.refAt1k ? RefMode::At1kHz : RefMode::None;
    }
    return c;
}

void QualiaEQProcessor::parameterChanged (const juce::String&, float) { requestDesign(); }

void QualiaEQProcessor::requestDesign()
{
    dirty = true;
    worker.notify();
}

std::unique_ptr<QualiaEQProcessor::Engine> QualiaEQProcessor::buildEngine (double fs)
{
    const int ia = (int) pApplied->load(), iw = (int) pWanted->load();
    const double infra = (double) pInfra->load();

    auto snap = std::make_shared<DesignSnapshot>();
    snap->applied = curveAt (ia);
    snap->wanted = curveAt (iw);
    snap->net = makeNet (snap->applied, snap->wanted);
    snap->sampleRate = fs;
    snap->infrasonicHz = infra;

    const auto t0 = std::chrono::steady_clock::now();
    auto d = designMinimumPhase (snap->net, fs, infra);
    snap->designMs = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count();
    snap->taps = (int) d.ir.size();

    auto e = std::make_unique<Engine>();
    e->conv = std::make_unique<PartitionedConvolver> (d.ir, blockSizeForRate (fs, lowLatency.load()), 2);
    snap->latency = e->conv->getLatency();

    // realised response for display / verification
    {
        // fine frequency resolution (<= 0.1 Hz) so the display grid is not interpolation-limited
        size_t N = 1 << 16;
        while ((N < 4 * d.ir.size() || fs / (double) N > 0.1) && N < ((size_t) 1 << 22)) N <<= 1;
        std::vector<double> x (N, 0.0);
        for (size_t i = 0; i < d.ir.size() && i < N; ++i) x[i] = d.ir[i];
        std::vector<std::complex<double>> X (N / 2 + 1);
        pocketfft::r2c ({ N }, { sizeof (double) }, { sizeof (std::complex<double>) }, 0, true, x.data(), X.data(), 1.0);

        const int G = 900;
        const double f0 = 5.0, f1 = fs * 0.5 * 0.9995;
        snap->gridHz.resize (G);
        snap->realisedDb.resize (G);
        snap->idealDb.resize (G);
        double maxErr = 0.0;
        const double top = std::min (20000.0, 0.45 * fs);
        for (int i = 0; i < G; ++i)
        {
            const double hz = f0 * std::pow (f1 / f0, (double) i / (double) (G - 1));
            const double bin = hz * (double) N / fs;
            const size_t k0 = (size_t) bin;
            const double fr = bin - (double) k0;
            const double m = std::abs (X[k0]) * (1.0 - fr) + std::abs (X[std::min (k0 + 1, N / 2)]) * fr;
            const double r = 20.0 * std::log10 (std::max (m, 1e-12));
            const double id = 20.0 * std::log10 (std::max (idealMagnitude (snap->net, hz), 1e-12));
            snap->gridHz[(size_t) i] = (float) hz;
            snap->realisedDb[(size_t) i] = (float) r;
            snap->idealDb[(size_t) i] = (float) id;
        }
        // precise error check on exact bins
        for (size_t k = 1; k < N / 2; ++k)
        {
            const double hz = (double) k * fs / (double) N;
            if (hz < 20.0) continue;
            if (hz > top) break;
            const double err = std::abs (20.0 * std::log10 (std::abs (X[k]) + 1e-300)
                                         - 20.0 * std::log10 (idealMagnitude (snap->net, hz) + 1e-300));
            maxErr = std::max (maxErr, err);
        }
        snap->maxErrAudioDb = maxErr;
    }
    e->snap = snap;
    return e;
}

void QualiaEQProcessor::Worker::run()
{
    while (! threadShouldExit())
    {
        wait (250);
        if (threadShouldExit()) break;
        if (owner.dirty.exchange (false))
        {
            const double fs = owner.currentRate.load();
            auto e = owner.buildEngine (fs);
            if (fs != owner.currentRate.load())
            {
                owner.dirty = true; // rate changed meanwhile, redo
                continue;
            }
            auto snap = e->snap;
            {
                std::lock_guard<std::mutex> l (owner.pendingMutex);
                owner.pending = std::move (e); // a superseded pending engine is freed here
            }
            std::atomic_store (&owner.snapshot, snap);
            ++owner.designVersion;
        }
        std::vector<std::unique_ptr<Engine>> dead;
        {
            std::lock_guard<std::mutex> l (owner.pendingMutex);
            for (auto& g : owner.graveyard) dead.push_back (std::move (g));
            owner.graveyard.clear();
        }
        dead.clear(); // freed off the audio thread
    }
}

void QualiaEQProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentRate = sampleRate;
    currentBlock = samplesPerBlock;

    auto e = buildEngine (sampleRate);
    {
        std::lock_guard<std::mutex> l (pendingMutex);
        pending.reset();
        if (incoming) graveyard.push_back (std::move (incoming));
        if (retiring) graveyard.push_back (std::move (retiring));
        if (active) graveyard.push_back (std::move (active));
    }
    active = std::move (e);
    dirty = false;
    std::atomic_store (&snapshot, active->snap);
    ++designVersion;
    worker.notify();

    allocateBuffers (active->conv->getLatency(), samplesPerBlock);
    transport.prepareToPlay (samplesPerBlock, sampleRate);
    outGain.reset (sampleRate, 0.03);
    outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pGain->load()));
    bypassMix.reset (sampleRate, 0.03);
    bypassMix.setCurrentAndTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);
    prepared = true;
}

void QualiaEQProcessor::allocateBuffers (int B, int samplesPerBlock)
{
    setLatencySamples (B);
    const int maxBlock = std::max (samplesPerBlock, 512);
    work.setSize (6, maxBlock);    // 0-1 routed, 2-3 delayed routed, 4-5 delayed dry (bypass)
    workNew.setSize (2, maxBlock);
    delayBuf.setSize (4, B);       // 0-1: unprocessed-path delay, 2-3: dry/bypass delay
    delayBuf.clear();
    delayPos = bypassPos = 0;
    monoTmp.assign ((size_t) maxBlock, 0.0f);
    warmCount = fadePos = 0;
}

void QualiaEQProcessor::setLowLatency (bool shouldBeLow)
{
    if (lowLatency.load() == shouldBeLow) return;
    lowLatency = shouldBeLow;
    if (! prepared) { requestDesign(); return; }

    // the latency changes, so swap engines synchronously with processing suspended
    auto e = buildEngine (currentRate.load());
    suspendProcessing (true);
    {
        std::lock_guard<std::mutex> l (pendingMutex);
        pending.reset();
        if (incoming) graveyard.push_back (std::move (incoming));
        if (retiring) graveyard.push_back (std::move (retiring));
        if (active) graveyard.push_back (std::move (active));
    }
    active = std::move (e);
    allocateBuffers (active->conv->getLatency(), currentBlock.load());
    std::atomic_store (&snapshot, active->snap);
    ++designVersion;
    suspendProcessing (false);
    worker.notify();
}

double QualiaEQProcessor::getTailLengthSeconds() const
{
    auto s = getSnapshot();
    return s ? (double) s->taps / s->sampleRate : 0.0;
}

void QualiaEQProcessor::runFilter (Engine& e, float* a, float* b, int n)
{
    float* d[2] = { a, b };
    e.conv->process (d, 2, n);
}

void QualiaEQProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nCh = std::min (buffer.getNumChannels(), getTotalNumOutputChannels());
    numChannelsActive = nCh;
    if (n == 0 || nCh == 0 || active == nullptr) return;

    // standalone file playback replaces the live input
    if (useFileSource.load())
    {
        juce::AudioSourceChannelInfo info (&buffer, 0, n);
        transport.getNextAudioBlock (info);
    }

    // input meters + analyser
    for (int ch = 0; ch < std::min (nCh, 2); ++ch)
    {
        peakIn[(size_t) ch] = std::max (peakIn[(size_t) ch].load(), buffer.getMagnitude (ch, 0, n));
        const float r = buffer.getRMSLevel (ch, 0, n);
        sumSqIn[(size_t) ch] = sumSqIn[(size_t) ch].load() + r * r * (float) n;
    }
    sumSqCountIn = sumSqCountIn.load() + n;

    // Audio resumed after a pause (or host renders offline): a new filter must apply from the
    // first sample, without a warm-up/crossfade that would still carry the previous curve.
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    const double blockMs = 1000.0 * n / std::max (1.0, currentRate.load());
    const bool resumed = nowMs - lastBlockMs > 3.0 * blockMs + 150.0;
    lastBlockMs = nowMs;
    const bool switchHard = resumed || isNonRealtime();

    // pick up a newly designed engine
    if ((incoming == nullptr || switchHard) && pendingMutex.try_lock())
    {
        if (pending != nullptr)
        {
            if (pending->snap->sampleRate == currentRate.load())
            {
                if (switchHard)
                {
                    if (incoming) graveyard.push_back (std::move (incoming));
                    if (! retiring) retiring = std::move (active); else graveyard.push_back (std::move (active));
                    active = std::move (pending);
                    warmCount = fadePos = 0;
                }
                else
                {
                    incoming = std::move (pending);
                    warmCount = fadePos = 0;
                }
            }
            else
                graveyard.push_back (std::move (pending));
        }
        else if (switchHard && incoming != nullptr)
        {
            // a crossfade was interrupted by a pause: finish it immediately
            if (! retiring) retiring = std::move (active); else graveyard.push_back (std::move (active));
            active = std::move (incoming);
        }
        pendingMutex.unlock();
    }

    const int B = active->conv->getLatency();
    const auto mode = nCh < 2 ? ChannelMode::Stereo : (ChannelMode) (int) pMode->load();
    outGain.setTargetValue (juce::Decibels::decibelsToGain (pGain->load()));
    bypassMix.setTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);

    int done = 0;
    while (done < n)
    {
        const int m = std::min (n - done, work.getNumSamples());
        float* L = buffer.getWritePointer (0) + done;
        float* R = nCh > 1 ? buffer.getWritePointer (1) + done : nullptr;
        float* a = work.getWritePointer (0);
        float* b = work.getWritePointer (1);
        float* dA = work.getWritePointer (2);
        float* dB = work.getWritePointer (3);
        float* dryL = work.getWritePointer (4);
        float* dryR = work.getWritePointer (5);

        // latency-aligned copy of the untouched input, for bypass
        {
            float* r0 = delayBuf.getWritePointer (2);
            float* r1 = delayBuf.getWritePointer (3);
            int p = bypassPos;
            for (int i = 0; i < m; ++i)
            {
                dryL[i] = r0[p]; r0[p] = L[i];
                dryR[i] = r1[p]; r1[p] = R ? R[i] : 0.0f;
                if (++p == B) p = 0;
            }
            bypassPos = p;
        }

        // analyser input (mono sum)
        for (int i = 0; i < m; ++i) monoTmp[(size_t) i] = R ? 0.5f * (L[i] + R[i]) : L[i];
        analyserIn.push (monoTmp.data(), m);

        // route
        for (int i = 0; i < m; ++i)
        {
            const float l = L[i], r = R ? R[i] : 0.0f;
            switch (mode)
            {
                case ChannelMode::Stereo:   a[i] = l; b[i] = r; break;
                case ChannelMode::MonoSum:  a[i] = 0.5f * (l + r); b[i] = 0.0f; break;
                case ChannelMode::MidOnly:
                case ChannelMode::SideOnly: a[i] = 0.5f * (l + r); b[i] = 0.5f * (l - r); break;
                case ChannelMode::LeftOnly:
                case ChannelMode::RightOnly: a[i] = l; b[i] = r; break;
            }
        }
        // latency-matched copies for channels left unprocessed
        {
            float* r0 = delayBuf.getWritePointer (0);
            float* r1 = delayBuf.getWritePointer (1);
            int p = delayPos;
            for (int i = 0; i < m; ++i)
            {
                dA[i] = r0[p]; r0[p] = a[i];
                dB[i] = r1[p]; r1[p] = b[i];
                if (++p == B) p = 0;
            }
            delayPos = p;
        }

        if (incoming != nullptr)
        {
            float* an = workNew.getWritePointer (0);
            float* bn = workNew.getWritePointer (1);
            std::copy (a, a + m, an);
            std::copy (b, b + m, bn);
            runFilter (*active, a, b, m);
            runFilter (*incoming, an, bn, m);

            const int warmNeeded = incoming->conv->getIRLength() + B;
            bool finished = false;
            for (int i = 0; i < m; ++i)
            {
                if (warmCount < warmNeeded) { ++warmCount; continue; }
                if (fadePos < fadeLen)
                {
                    const float g = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) fadePos / (float) fadeLen);
                    a[i] += g * (an[i] - a[i]);
                    b[i] += g * (bn[i] - b[i]);
                    ++fadePos;
                }
                else { a[i] = an[i]; b[i] = bn[i]; finished = true; }
            }
            if (fadePos >= fadeLen) finished = true;
            if (finished)
            {
                retiring = std::move (active);
                active = std::move (incoming);
            }
        }
        else
            runFilter (*active, a, b, m);

        // hand the replaced engine to the worker thread for deletion
        if (retiring != nullptr && pendingMutex.try_lock())
        {
            graveyard.push_back (std::move (retiring));
            pendingMutex.unlock();
        }

        // de-route
        for (int i = 0; i < m; ++i)
        {
            const float g = outGain.getNextValue();
            float l = 0, r = 0;
            switch (mode)
            {
                case ChannelMode::Stereo:   l = a[i]; r = b[i]; break;
                case ChannelMode::MonoSum:  l = r = a[i]; break;
                case ChannelMode::MidOnly:  l = a[i] + dB[i]; r = a[i] - dB[i]; break;
                case ChannelMode::SideOnly: l = dA[i] + b[i]; r = dA[i] - b[i]; break;
                case ChannelMode::LeftOnly: l = a[i]; r = dB[i]; break;
                case ChannelMode::RightOnly: l = dA[i]; r = b[i]; break;
            }
            const float bm = bypassMix.getNextValue();
            L[i] = l * g + bm * (dryL[i] - l * g);
            if (R) R[i] = r * g + bm * (dryR[i] - r * g);
        }

        for (int i = 0; i < m; ++i) monoTmp[(size_t) i] = R ? 0.5f * (L[i] + R[i]) : L[i];
        analyserOut.push (monoTmp.data(), m);
        done += m;
    }

    for (int ch = 0; ch < std::min (nCh, 2); ++ch)
    {
        peakOut[(size_t) ch] = std::max (peakOut[(size_t) ch].load(), buffer.getMagnitude (ch, 0, n));
        const float r = buffer.getRMSLevel (ch, 0, n);
        sumSqOut[(size_t) ch] = sumSqOut[(size_t) ch].load() + r * r * (float) n;
    }
    sumSqCountOut = sumSqCountOut.load() + n;

    // monitoring: listen to one channel on both outputs (after metering)
    if (nCh >= 2)
    {
        const int lm = listenMode.load();
        if (lm == 1) buffer.copyFrom (1, 0, buffer, 0, 0, n);
        else if (lm == 2) buffer.copyFrom (0, 0, buffer, 1, 0, n);
    }
    for (int ch = nCh; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
}

void QualiaEQProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // keep the reported latency while bypassed
    if (active == nullptr || delayBuf.getNumSamples() == 0) return;
    const int B = delayBuf.getNumSamples();
    const int n = buffer.getNumSamples();
    for (int ch = 0; ch < std::min (buffer.getNumChannels(), 2); ++ch)
    {
        float* d = buffer.getWritePointer (ch);
        float* r = delayBuf.getWritePointer (2 + ch);
        int p = bypassPos;
        for (int i = 0; i < n; ++i)
        {
            const float x = d[i];
            d[i] = r[p];
            r[p] = x;
            if (++p == B) p = 0;
        }
        if (ch == std::min (buffer.getNumChannels(), 2) - 1) bypassPos = p;
    }
}

void QualiaEQProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto state = apvts.copyState();
    juce::ValueTree c ("Custom");
    const auto cc = getCustom();
    c.setProperty ("refAt1k", cc.refAt1k, nullptr);
    for (auto& k : cc.corners)
    {
        juce::ValueTree t ("Corner");
        t.setProperty ("enabled", k.enabled, nullptr);
        t.setProperty ("type", k.type, nullptr);
        t.setProperty ("tauUs", k.tauUs, nullptr);
        c.appendChild (t, nullptr);
    }
    state.removeChild (state.getChildWithName ("Custom"), nullptr);
    state.removeChild (state.getChildWithName ("UI"), nullptr);
    state.appendChild (c, nullptr);
    state.appendChild (uiState.createCopy(), nullptr);
    state.setProperty ("lowLatency", lowLatency.load(), nullptr);
    state.setProperty ("appliedTag", juce::String (curveLibrary()[(size_t) juce::jlimit (0, customCurveIndex(), (int) pApplied->load())].tag), nullptr);
    state.setProperty ("wantedTag", juce::String (curveLibrary()[(size_t) juce::jlimit (0, customCurveIndex(), (int) pWanted->load())].tag), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, dest);
}

void QualiaEQProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto state = juce::ValueTree::fromXml (*xml);
    if (! state.isValid()) return;

    if (auto c = state.getChildWithName ("Custom"); c.isValid())
    {
        CustomCurveData cc;
        cc.refAt1k = (bool) c.getProperty ("refAt1k", false);
        for (int i = 0; i < (int) cc.corners.size(); ++i)
        {
            auto t = c.getChild (i);
            if (! t.isValid()) { cc.corners[(size_t) i] = {}; continue; }
            cc.corners[(size_t) i] = { (bool) t.getProperty ("enabled", false), (int) t.getProperty ("type", 0),
                                       (double) t.getProperty ("tauUs", 50.0) };
        }
        std::lock_guard<std::mutex> l (customMutex);
        custom = cc;
    }
    if (auto u = state.getChildWithName ("UI"); u.isValid())
        uiState.copyPropertiesAndChildrenFrom (u, nullptr);

    state.removeChild (state.getChildWithName ("Custom"), nullptr);
    state.removeChild (state.getChildWithName ("UI"), nullptr);
    const bool low = (bool) state.getProperty ("lowLatency", false);
    const juce::String appliedTag = state.getProperty ("appliedTag", {}), wantedTag = state.getProperty ("wantedTag", {});
    for (auto id : { "lowLatency", "appliedTag", "wantedTag" }) state.removeProperty (id, nullptr);
    apvts.replaceState (state);
    // map curves by tag, so presets can be added or reordered in later versions
    auto byTag = [this] (const char* paramId, const juce::String& tag)
    {
        if (tag.isEmpty()) return;
        const auto& lib = curveLibrary();
        for (int i = 0; i < (int) lib.size(); ++i)
            if (tag == juce::String (lib[(size_t) i].tag))
            {
                auto* prm = apvts.getParameter (paramId);
                prm->setValueNotifyingHost (prm->convertTo0to1 ((float) i));
                return;
            }
    };
    byTag ("applied", appliedTag);
    byTag ("wanted", wantedTag);
    setLowLatency (low);
    requestDesign();
}

bool QualiaEQProcessor::loadFile (const juce::File& f, juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> r (formatManager.createReaderFor (f));
    if (r == nullptr) { error = "Cannot read " + f.getFileName() + " (unsupported or damaged)."; return false; }
    const double rate = r->sampleRate;
    const int ch = (int) r->numChannels;
    auto src = std::make_unique<juce::AudioFormatReaderSource> (r.release(), true);
    transport.stop();
    transport.setSource (nullptr);
    readerSource = std::move (src);
    transport.setSource (readerSource.get(), 1 << 16, &readAhead, rate, juce::jmax (2, ch));
    transport.setPosition (0.0);
    loadedFile = f;
    loadedFileRate = rate;
    thumbnail.setSource (new juce::FileInputSource (f));
    useFileSource = true;
    return true;
}

void QualiaEQProcessor::setLooping (bool l)
{
    if (readerSource) readerSource->setLooping (l);
}

QualiaEQProcessor::Settings QualiaEQProcessor::currentSettings() const
{
    return { curveAt ((int) pApplied->load()), curveAt ((int) pWanted->load()), (double) pInfra->load(),
             pGain->load(), (ChannelMode) (int) pMode->load() };
}

juce::AudioProcessorEditor* QualiaEQProcessor::createEditor() { return new QualiaEQEditor (*this); }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new qeq::QualiaEQProcessor(); }
