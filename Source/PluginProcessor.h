#pragma once
#include <JuceHeader.h>
#include <array>
#include <atomic>
#include "dsp/Separator.h"
#include "dsp/WaveformMonitor.h"
#include "dsp/FileAuditionQueue.h"
#include "dsp/StemMixer.h"
#include "dsp/SpectralAnalyzer.h"
#include "dsp/StreamingNeural.h"
#include "dsp/LatencyAlignedStems.h"
#include "dsp/NeuralVoiceBlend.h"

class SkellSeparatorAudioProcessor final : public juce::AudioProcessor
{
public:
    SkellSeparatorAudioProcessor();
    ~SkellSeparatorAudioProcessor() override = default;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Skell Separator"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    const juce::String getProgramName(int) override { return {}; }
    void setCurrentProgram(int) override {}
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    SpectralAnalyzer spectra;
    WaveformMonitor waveformMonitor;
    FileAuditionQueue fileAudition;
    std::atomic<std::uint32_t> auditionHostRate{0};
    std::atomic<std::uint64_t> stateRevision { 0 };
    std::atomic<float> inputActivity { 0.0f };
    std::atomic<bool> hostBypassActive { false };
    std::atomic<juce::uint32> audioBlockCounter { 0 };
    // Counts callback blocks with floating-point output above 0 dBFS.
    // Diagnostic only: never silently clamp user-selected boosted gains.
    std::atomic<std::uint64_t> overZeroBlocks { 0 };
    static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout();
    void resetAllParameters();
    bool isNeuralRunning() const noexcept {
        return neural.active() && engineModeParam != nullptr &&
               engineModeParam->load(std::memory_order_relaxed) > 0.5f;
    }
    bool hasNeuralBackend() const noexcept { return neural.active(); }
    bool isOfflineNeural() const noexcept { return neural.active() && neural.rendersOffline(); }
    const char* neuralBackendName() const noexcept {
#if defined(SKELL_WITH_TINY_VOCAL) && SKELL_WITH_TINY_VOCAL
        return "Tiny Vocal Mask — synthetic-trained experimental model";
#elif defined(SKELL_WITH_RNNOISE) && SKELL_WITH_RNNOISE
        return "RNNoise — speech denoiser";
#else
        return "No neural backend compiled";
#endif
    }
    std::uint64_t getNeuralMissedFrames() const noexcept { return neural.missedDeadlines(); }
    std::uint64_t getNeuralQueueDropped() const noexcept { return neural.droppedFrames(); }
    std::uint64_t getNeuralRejectedFrames() const noexcept { return neural.rejectedFrames(); }
    std::uint64_t getNeuralStaleFrames() const noexcept { return neural.staleFrames(); }
    double getNeuralWorkerMeanUs() const noexcept { return neural.meanWorkerFrameUs(); }
    std::uint64_t getNeuralWorkerMaxUs() const noexcept { return neural.maxWorkerFrameUs(); }
    void usePreset(int index);
    int getUiScale() const noexcept { return uiScale.load(); }
    void setUiScale(int scale) noexcept { uiScale.store(juce::jlimit(75, 150, scale)); }
    int getPresetIndex() const noexcept { return presetIndex.load(); }
    void setKnobCircular(bool c) noexcept { circularKnobs.store(c); }
    bool getKnobCircular() const noexcept { return circularKnobs.load(); }

private:
    void processAudio(juce::AudioBuffer<float>&, bool hostBypassed);
    Separator separator;
    LatencyAlignedStems alignment;
    skell::StreamingNeural neural;
    std::int64_t neuralSampleIndex = 0;
    skell::NeuralVoiceBlend neuralBlend;
    StemMixer mixer;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> monoBlend;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> auditionMix,auditionAB,auditionLevel;
    std::array<float,2> lastAudition{};
    std::array<std::atomic<float>*, 3> gainParams {}, soloParams {}, muteParams {};
    std::atomic<float>* modeParam = nullptr;
    std::atomic<float>* bypassParam = nullptr;
    std::atomic<float>* qualityParam = nullptr;
    std::atomic<float>* engineModeParam = nullptr;
    std::atomic<float>* neuralStrengthParam = nullptr;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Linear> strengthSmoothing;
    std::atomic<int> uiScale { 75 }, presetIndex { 0 };
    std::atomic<bool> circularKnobs { false };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SkellSeparatorAudioProcessor)
};
