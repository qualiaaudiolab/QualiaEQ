// QualiaEQ - Copyright (C) 2026 Carlos Nascimento, Qualia Audio Lab
// SPDX-License-Identifier: AGPL-3.0-only (with additional terms: see NOTICE.md)
// QualiaEQ - audio processor
#pragma once
#include <JuceHeader.h>
#include "dsp/Design.h"
#include "dsp/Convolver.h"
#include <array>
#include <atomic>
#include <mutex>

namespace qeq
{
// Snapshot of the active design, shared with the UI (immutable once published).
struct DesignSnapshot
{
    NetCurve net;
    Curve applied, wanted;
    double sampleRate = 48000.0;
    double infrasonicHz = 6.0;
    int taps = 0;
    int latency = 0;
    double designMs = 0.0;
    double maxErrAudioDb = 0.0; // max |realised - ideal| 20 Hz .. min(20 kHz, 0.45 fs)
    // realised and ideal response on a log grid, for display
    std::vector<float> gridHz, realisedDb, idealDb;
};

struct CustomCorner
{
    bool enabled = false;
    int type = 0; // FactorType
    double tauUs = 50.0;
};

struct CustomCurveData
{
    std::array<CustomCorner, 8> corners {};
    bool refAt1k = false;
    CustomCurveData()
    {
        corners[0] = { true, (int) FactorType::Zero, 15.0 };
        corners[1] = { true, (int) FactorType::Pole, 50.0 };
    }
};

enum class ChannelMode { Stereo = 0, MonoSum, MidOnly, SideOnly, LeftOnly, RightOnly };

class LockFreeFifo
{
public:
    explicit LockFreeFifo (int size) : fifo (size), buf ((size_t) size, 0.0f) {}
    void push (const float* d, int n)
    {
        int s1, n1, s2, n2;
        fifo.prepareToWrite (n, s1, n1, s2, n2);
        if (n1 > 0) std::copy (d, d + n1, buf.begin() + s1);
        if (n2 > 0) std::copy (d + n1, d + n1 + n2, buf.begin() + s2);
        fifo.finishedWrite (n1 + n2);
    }
    int pull (float* d, int maxN)
    {
        int s1, n1, s2, n2;
        fifo.prepareToRead (std::min (maxN, fifo.getNumReady()), s1, n1, s2, n2);
        if (n1 > 0) std::copy (buf.begin() + s1, buf.begin() + s1 + n1, d);
        if (n2 > 0) std::copy (buf.begin() + s2, buf.begin() + s2 + n2, d + n1);
        fifo.finishedRead (n1 + n2);
        return n1 + n2;
    }
private:
    juce::AbstractFifo fifo;
    std::vector<float> buf;
};

class QualiaEQProcessor : public juce::AudioProcessor,
                          private juce::AudioProcessorValueTreeState::Listener
{
public:
    QualiaEQProcessor();
    ~QualiaEQProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override { transport.releaseResources(); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    // Latency mode (not automatable; changes the reported latency)
    void setLowLatency (bool shouldBeLow);
    bool isLowLatency() const { return lowLatency.load(); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "QualiaEQ"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override;
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- shared with UI ----
    juce::AudioProcessorValueTreeState apvts;

    CustomCurveData getCustom() const;
    void setCustom (const CustomCurveData&);
    Curve curveAt (int index) const; // resolves Custom
    std::shared_ptr<const DesignSnapshot> getSnapshot() const { return std::atomic_load (&snapshot); }
    std::atomic<int> designVersion { 0 };

    LockFreeFifo analyserIn { 1 << 17 }, analyserOut { 1 << 17 };
    std::array<std::atomic<float>, 2> peakIn {}, peakOut {};
    std::array<std::atomic<float>, 2> sumSqIn {}, sumSqOut {}; // sum of squares since the meters last read them
    std::atomic<int> sumSqCountIn { 0 }, sumSqCountOut { 0 };
    std::atomic<int> numChannelsActive { 2 };
    double getCurrentSampleRate() const { return currentRate.load(); }

    juce::ValueTree uiState { "UI" }; // analyser settings etc. (message thread only)

    // ---- standalone: file playback through the filter ----
    juce::AudioFormatManager formatManager;
    juce::AudioTransportSource transport;
    juce::AudioThumbnailCache thumbCache { 4 };
    juce::AudioThumbnail thumbnail { 256, formatManager, thumbCache };
    std::atomic<bool> useFileSource { false };
    // Standalone monitoring only: 0 = stereo, 1 = left on both outputs, 2 = right on both outputs.
    // Applied after meters/analyser; never affects offline rendering.
    std::atomic<int> listenMode { 0 };
    juce::File loadedFile;
    double loadedFileRate = 0.0;
    bool loadFile (const juce::File&, juce::String& error); // message thread
    void setLooping (bool);
    bool forceFilePanel = false; // development: show the standalone panel outside the standalone

    // current settings, resolved (for offline rendering)
    struct Settings
    {
        Curve applied, wanted;
        double infrasonicHz;
        float gainDb;
        ChannelMode mode;
    };
    Settings currentSettings() const;

    static juce::StringArray curveNames();
    static juce::StringArray channelModeNames();

private:
    struct Engine
    {
        std::unique_ptr<PartitionedConvolver> conv;
        std::shared_ptr<const DesignSnapshot> snap;
    };

    class Worker : public juce::Thread
    {
    public:
        explicit Worker (QualiaEQProcessor& p) : juce::Thread ("QualiaEQ design"), owner (p) {}
        void run() override;
        QualiaEQProcessor& owner;
    };

    void parameterChanged (const juce::String&, float) override;
    void requestDesign();
    std::unique_ptr<Engine> buildEngine (double fs);
    void allocateBuffers (int latency, int maxBlock);
    void runFilter (Engine& e, float* a, float* b, int n);

    juce::TimeSliceThread readAhead { "QualiaEQ read-ahead" };
    std::unique_ptr<juce::AudioFormatReaderSource> readerSource;

    std::shared_ptr<const DesignSnapshot> snapshot;
    std::unique_ptr<Engine> active, incoming, retiring;
    std::unique_ptr<Engine> pending;  // guarded by pendingMutex
    std::vector<std::unique_ptr<Engine>> graveyard; // guarded by pendingMutex
    std::mutex pendingMutex;
    mutable std::mutex customMutex;
    CustomCurveData custom;

    Worker worker { *this };
    std::atomic<bool> dirty { false };
    std::atomic<double> currentRate { 48000.0 };
    std::atomic<int> currentBlock { 512 };
    std::atomic<bool> lowLatency { false };
    bool prepared = false;

    // processing state
    int warmCount = 0, fadePos = 0;
    double lastBlockMs = 0.0;
    static constexpr int fadeLen = 2048;
    juce::AudioBuffer<float> work, workNew, delayBuf;
    int delayPos = 0, bypassPos = 0;
    juce::SmoothedValue<float> outGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> bypassMix;
    std::vector<float> monoTmp;

    std::atomic<float>* pApplied = nullptr;
    std::atomic<float>* pWanted = nullptr;
    std::atomic<float>* pInfra = nullptr;
    std::atomic<float>* pGain = nullptr;
    std::atomic<float>* pMode = nullptr;
    std::atomic<float>* pBypass = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (QualiaEQProcessor)
};
}
