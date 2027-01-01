#pragma once

#include <JuceHeader.h>
#include "TemplateSequencer.h"
#include "SequencerTrigger.h"
#include "TemplateEnvelope.h"
#include "SharedThemeStore.h"
#include "DynamicsDSP.h"
#include "LimiterQuality.h"
#include "MasteringMonitor.h"
#include <array>
#include <cstdint>
#include <optional>

class DynamisAudioProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    DynamisAudioProcessor();
    ~DynamisAudioProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    using juce::AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlockBypassed;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    // Internal power is an ordinary automatable parameter, not the VST3
    // host bypass flag. JUCE supplies the separate native bypass parameter.
    // Keep CC capture in both audio callbacks, including host bypass.
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // MIDI learn is independent of preset state. All mapping edits and host
    // notifications run on the message thread; audio only captures CC bytes.
    // Non-audio state owned by the processor, not the disposable editor.
    enum class FxView { compressor = 0, multiband = 1, limiter = 2, expander = 3 };
    FxView getInstanceFxView() const noexcept { return static_cast<FxView>(instanceFxView.load(std::memory_order_relaxed)); }
    void setInstanceFxView(FxView view) noexcept
    {
        const int value = static_cast<int>(view);
        if (value >= 0 && value <= 3) instanceFxView.store(value, std::memory_order_relaxed);
    }
    bool getInstanceOttView() const noexcept { return instanceOttView.load(std::memory_order_relaxed); }
    void setInstanceOttView(bool value) noexcept { instanceOttView.store(value,std::memory_order_relaxed); }
    int getInstanceZoom() const noexcept { return instanceZoom.load(); }
    void setInstanceZoom(int value) noexcept { instanceZoom.store(juce::jlimit(75, 300, value)); }
    // Instance-only UI flags: bit 0 = open, bit 1 = ENV, bits 2–3 = bank.
    int getEditorLowerPanelState() const noexcept { return editorLowerPanelState.load(std::memory_order_relaxed); }
    void setEditorLowerPanelState(int state) noexcept
    {
        if (state >= 0 && state < 4 * templatefx::sequencer::bankCount)
            editorLowerPanelState.store(state, std::memory_order_relaxed);
    }
    void saveDefaultZoom() const;
    // Global live theme, shared by every editor, independent of host/preset state.
    templateTheme::Palette& componentPalette() noexcept { return sharedTheme().palette; }
    juce::File& componentThemeFile() noexcept { return sharedTheme().association; }
    const juce::File& componentThemeSettings() const noexcept { return sharedTheme().settings; }
    void componentThemeChanged() { sharedTheme().changed(); }
    void flushComponentTheme() { sharedTheme().flush(); }
    void serviceComponentTheme(bool forcePoll=false) { sharedTheme().service(forcePoll); }
    std::uint64_t componentThemeRevision() const noexcept { return sharedTheme().revision(); }
    bool isMidiLearnTarget(const juce::String& id) const;
    void nudgeSequencerPattern(bool gates, int displacement, int bank = 0);
    static juce::Array<juce::File> listUserSequences();
    int getSelectedWaveform(int bank = 0) const { const juce::ScopedLock lock(midiStateLock); return selectedWaveforms[static_cast<size_t>(bank)]; }
    juce::File getSelectedUserSequence(int bank = 0) const { const juce::ScopedLock lock(midiStateLock); return selectedUserSequences[static_cast<size_t>(bank)]; }
    void selectWaveform(int index, bool force = false, int bank = 0);
    bool selectUserSequence(const juce::File&, bool force = false, int bank = 0);
    void armMidiLearn(const juce::String& id);
    void cancelMidiLearn();
    void clearMidiLearn(const juce::String& id);
    int getMidiLearnCC(const juce::String& id) const;
    juce::String getArmedMidiLearn() const
    {
        const juce::ScopedLock lock(midiStateLock);
        return midiArmedId;
    }
    juce::AudioProcessorValueTreeState parameters;
    float expanderReductionDb(int ch) const noexcept { return displayedExpanderReduction[static_cast<size_t>(ch)].load(std::memory_order_relaxed); }
    float compressorReductionDb(int ch) const noexcept { return displayedReduction[static_cast<size_t>(ch)].load(std::memory_order_relaxed); }
    bool externalSidechainAvailable() const noexcept { return getChannelCountOfBus(true, 1) > 0; }
    float multibandAdjustmentDb(size_t band) const noexcept { return displayedBandAdjustment[band].load(std::memory_order_relaxed); }
    float limiterReductionDb(int ch) const noexcept { return displayedLimiterReduction[static_cast<size_t>(ch)].load(std::memory_order_relaxed); }
    float limiterCeilingAmplitude() const noexcept { return displayedLimiterCeiling.load(std::memory_order_relaxed); }
    float inputPeak(int channel) const noexcept { return displayedInputPeak[static_cast<size_t>(channel)].load(std::memory_order_relaxed); }
    float outputPeak(int channel) const noexcept { return displayedOutputPeak[static_cast<size_t>(channel)].load(std::memory_order_relaxed); }
    float inputHeldDb(int channel) const noexcept { return inputHolds[static_cast<size_t>(channel)].value(); }
    float outputHeldDb(int channel) const noexcept { return outputHolds[static_cast<size_t>(channel)].value(); }
    float compressorHeldDb(int channel) const noexcept
    {
        const auto ch = static_cast<size_t>(channel);
        const float down = compressorHolds[ch].value(), up = compressorBoostHolds[ch].value();
        return up > down ? -up : down;
    }
    float limiterHeldDb(int channel) const noexcept { return limiterHolds[static_cast<size_t>(channel)].value(); }
    float expanderHeldDb(int ch) const noexcept { return expanderHolds[static_cast<size_t>(ch)].value(); }
    float multibandHeldDb(size_t band) const noexcept { return bandHolds[band].value(); }
    float multibandBoostHeldDb(size_t band) const noexcept { return bandBoostHolds[band].value(); }
    void setSidechainAudition(dynamis::AuditionSource source) noexcept
    {
        auditionRequested.store(static_cast<int>(source), std::memory_order_relaxed);
    }
    dynamis::AuditionSource getSidechainAudition() const noexcept
    {
        return static_cast<dynamis::AuditionSource>(auditionRequested.load(std::memory_order_relaxed));
    }
    void setWaveformMonitoring(bool active) noexcept { waveformRequested.store(active, std::memory_order_relaxed); }
    dynamis::WaveformHistory::Snapshot limiterWaveform() const noexcept { return waveformHistory.snapshot(); }
    void resetMasteringStats() noexcept { statsResetRequested.store(true, std::memory_order_relaxed); }
    dynamis::MasteringStats::Snapshot masteringSnapshot() const noexcept
    {
        return { statsPeak.load(std::memory_order_relaxed), statsReduction.load(std::memory_order_relaxed),
            statsLoudness.load(std::memory_order_relaxed), statsClips.load(std::memory_order_relaxed) };
    }
    static juce::AudioProcessorValueTreeState::ParameterLayout
        createParameterLayout();
    static juce::File getDataDirectory();
    static juce::File getSettingsDirectory();
    static juce::File getPresetsDirectory();
    static juce::File getSequencesDirectory();
    juce::Result savePresetToFile(const juce::File&);
    juce::Result loadPresetFromFile(const juce::File&);
    juce::File getCurrentPresetFile() const;
    std::optional<float> getSavedParameterValue(
        const juce::String& parameterId) const;
    struct SequencerDisplaySteps { int sequence; int gate; };
    SequencerDisplaySteps getSequencerDisplaySteps(int bank) const noexcept
    {
        const auto snapshot = sequencerDisplaySteps.load(std::memory_order_relaxed);
        return { static_cast<int>((snapshot >> (6 * bank)) & 63u) - 1,
                 static_cast<int>((snapshot >> 18) & 63u) - 1 };
    }
    int assignedSequencerBank(int targetChoice) const noexcept;
    dca::targetOwnership::DropPlan planSequencerTargetDrop(int targetChoice, int bank) const noexcept;
    bool commitSequencerTargetDrop(int targetChoice, int bank, dca::targetOwnership::Location expectedOwner);
    void randomiseSequencerTargets(int bank);
    void removeSequencerTarget(int bank, int slot);
    bool addEnvelopeTarget(int choice);
    void removeEnvelopeTarget(int slot);
    bool isEnvelopeTargetAssigned(int choice) const noexcept;
    juce::Colour envelopeColour() const noexcept { return templateTheme::colour(sharedTheme().palette, templateTheme::envelopeTrace); }
    std::array<std::uint32_t, templatefx::envelope::historySize> envelopeDisplay() const noexcept;
    bool isEnvelopeEffective() const noexcept
    {
        const auto stamp=lastProcessBlockMs.load(std::memory_order_relaxed);
        return !lastCallbackWasBypassed.load(std::memory_order_relaxed) && envEffective.load(std::memory_order_relaxed) && stamp!=0
            && juce::Time::getMillisecondCounter()-stamp<=250u;
    }
    bool isEnvelopeExternalSelected() const noexcept
    {
        const auto stamp = lastProcessBlockMs.load(std::memory_order_relaxed);
        if (stamp == 0 || juce::Time::getMillisecondCounter() - stamp > 250u
            || lastCallbackWasBypassed.load(std::memory_order_relaxed))
            return load(envControls[7]) >= 0.5f;
        return envExternalSelected.load(std::memory_order_relaxed);
    }
    bool isEnvelopeExternalAvailable() const noexcept { return envExternalAvailable.load(std::memory_order_relaxed); }
    juce::Colour sequencerColour(int bank) const noexcept
    { return templateTheme::colour(sharedTheme().palette, templateTheme::sequencerRole(bank)); }
    std::optional<float> getSequencerAnimatedNormalised(
        const juce::String& parameterId) const noexcept;

    std::optional<float> getSequencerAnimatedNormalised(int choice) const noexcept;
    struct TargetHighlights
    {
        templatefx::sequencer::TargetLayout::Owners sequencerOwners {};
        std::array<bool, templatefx::sequencer::targets.size()+1> envelopeOwners {};
    };
    TargetHighlights getTargetHighlights() const noexcept;

private:
    static templateTheme::SharedThemeStore& sharedTheme();
    std::atomic<int> instanceZoom { 100 };
    std::atomic<int> editorLowerPanelState { -1 };
    std::atomic<bool> instanceOttView { false };
    std::atomic<int> instanceFxView { static_cast<int>(FxView::compressor) };
    void initialiseInterfaceState();
    void stripInstanceProperties(juce::ValueTree&);
    void dispatchMidiValue(const juce::String&, int);
    std::array<int, templatefx::sequencer::bankCount> selectedWaveforms { 4, 4, 4 };
    std::array<juce::File, templatefx::sequencer::bankCount> selectedUserSequences;
    static constexpr int midiCCCount = 120; // Channel-mode CCs 120–127 are reserved.
    std::array<std::atomic<std::uint64_t>, midiCCCount> midiIncoming {};
    // First captured position for a restored mapping, even if several CCs
    // arrive before the first timer update. Published before midiIncoming.
    static_assert(std::atomic<int>::is_always_lock_free, "MIDI capture must be lock-free");
    std::array<std::atomic<int>, midiCCCount> midiFirstValue {};
    std::array<std::uint64_t, midiCCCount> midiConsumed {};
    // Mapping state is per processor instance, never shared on disk. Host state
    // callbacks can run outside the message thread; capture never takes this lock.
    mutable juce::CriticalSection midiStateLock;
    std::array<juce::String, midiCCCount> midiMapping {};
    // The audio producer acknowledges a restore before publishing fresh CCs.
    // Old pending events must not reach newly restored assignments.
    std::atomic<unsigned int> midiCaptureGeneration { 0 };
    std::atomic<unsigned int> midiCaptureAcknowledged { 0 };
    static_assert(std::atomic<unsigned int>::is_always_lock_free, "MIDI capture must be lock-free");
    std::atomic<std::uint64_t> midiLatest { 0 };
    std::atomic<bool> midiCaptureEnabled { false };
    std::uint64_t midiSerial = 0; // Audio thread only.
    std::uint64_t midiArmAfter = 0;
    std::uint64_t midiLastDrained = 0;
    juce::String midiArmedId;
    void captureMidiCC(const juce::MidiBuffer&) noexcept;
    void timerCallback() override;
    void updateMidiCapture();
    void writeMidiMappingsToState(juce::ValueTree&) const;
    void restoreMidiMappingsFromState(juce::ValueTree&);
    void notifyMidiMappingChanged();
    static constexpr int stateSchemaVersion = 4;
    static constexpr int channelCount = 2;

    using LinearSmoother = juce::SmoothedValue<
        float, juce::ValueSmoothingTypes::Linear>;

    struct ParameterPointers
    {
        std::atomic<float>* threshold = nullptr;
        std::atomic<float>* ratio = nullptr;
        std::atomic<float>* knee = nullptr;
        std::atomic<float>* compAttack = nullptr;
        std::atomic<float>* compRelease = nullptr;
        std::atomic<float>* makeup = nullptr;
        std::atomic<float>* compEnabled = nullptr;
        std::atomic<float>* compMode = nullptr;
        std::atomic<float>* compRms = nullptr;
        std::atomic<float>* compExternal = nullptr;
        std::atomic<float>* compAuto = nullptr;
        std::atomic<float>* compAutoRelease = nullptr;
        std::atomic<float>* compScHP = nullptr;
        std::atomic<float>* compScHPSlope = nullptr;
        std::atomic<float>* compScLP = nullptr;
        std::atomic<float>* compScLPSlope = nullptr;
        std::atomic<float>* compLink = nullptr;
        std::atomic<float>* compDrive = nullptr;
        std::atomic<float>* compPunch = nullptr;
        std::atomic<float>* compBlend = nullptr;
        std::atomic<float>* expEnabled = nullptr;
        std::atomic<float>* expGate = nullptr;
        std::atomic<float>* expScHP = nullptr;
        std::atomic<float>* expScHPSlope = nullptr;
        std::atomic<float>* expScLP = nullptr;
        std::atomic<float>* expScLPSlope = nullptr;
        std::atomic<float>* expExternal = nullptr;
        std::atomic<float>* expRms = nullptr;
        std::atomic<float>* expAutoRelease = nullptr;
        std::atomic<float>* expLink = nullptr;
        std::atomic<float>* expKnee = nullptr;
        std::array<std::atomic<float>*, 7> expParams {};
        std::atomic<float>* mbEnabled = nullptr;
        std::atomic<float>* mbUpDepth = nullptr;
        std::atomic<float>* mbDownDepth = nullptr;
        std::atomic<float>* mbLowCross = nullptr;
        std::atomic<float>* mbHighCross = nullptr;
        std::atomic<float>* mbSlope = nullptr;
        std::atomic<float>* mbHighSlope = nullptr;
        std::array<std::array<std::atomic<float>*, dynamis::bandControls>, dynamis::bandCount> mbBands {};
        std::array<std::atomic<float>*, dynamis::bandCount> mbBypass {}, mbSolo {}, mbModes {}, mbRms {}, mbLink {}, mbMix {}, mbAutoRelease {};
        std::atomic<float>* limEnabled = nullptr;
        std::atomic<float>* limThreshold = nullptr;
        std::atomic<float>* limCeiling = nullptr;
        std::atomic<float>* limRelease = nullptr;
        std::atomic<float>* limLink = nullptr;
        std::atomic<float>* limHold = nullptr;
        std::atomic<float>* limAuto = nullptr;
        std::atomic<float>* limLookahead = nullptr;
        std::atomic<float>* limOversampling = nullptr;
        std::atomic<float>* limTruePeak = nullptr;
        std::atomic<float>* limKnee = nullptr;
        std::atomic<float>* limReleaseShape = nullptr;
        std::atomic<float>* limTransientShape = nullptr;
        std::atomic<float>* fxOrder = nullptr;
        std::atomic<float>* mix = nullptr;
        std::atomic<float>* output = nullptr;
        std::atomic<float>* bypass = nullptr;
        std::atomic<float>* sequencerEnabled = nullptr;
        std::atomic<float>* sequencerHostSync = nullptr;
        std::atomic<float>* sequencerRate = nullptr;
        std::atomic<float>* sequencerStart = nullptr;
        std::atomic<float>* sequencerEnd = nullptr;
        std::atomic<float>* sequencerDirection = nullptr;
        std::atomic<float>* sequencerDirectionMode = nullptr;
        std::atomic<float>* sequencerBipolar = nullptr;
        std::atomic<float>* sequencerUnipolarNegative = nullptr;
        std::atomic<float>* sequencerAttack = nullptr;
        std::atomic<float>* sequencerRelease = nullptr;
        std::atomic<float>* sequencerPeak = nullptr;
        std::atomic<float>* sequencerMove = nullptr;
        std::atomic<float>* sequencerGateShortLength = nullptr;
        std::atomic<float>* sequencerGateLongLength = nullptr;
        std::atomic<float>* sequencerGateAttack = nullptr;
        std::atomic<float>* sequencerGateRelease = nullptr;
        std::atomic<float>* sequencerGateMode = nullptr;
        std::array<std::atomic<float>*, templatefx::sequencer::stepCount>
            sequencerSteps {};
        std::array<std::atomic<float>*, templatefx::sequencer::stepCount>
            sequencerGateSteps {};
        std::array<std::atomic<float>*, templatefx::sequencer::targetSlotCount>
            sequencerTargets {};
        std::array<std::atomic<float>*, templatefx::sequencer::targetSlotCount>
            sequencerTargetEnabled {};
        std::array<std::atomic<float>*, templatefx::sequencer::targetSlotCount>
            sequencerTargetDepth {};
        std::array<std::atomic<float>*, templatefx::sequencer::targetSlotCount> sequencerTargetPhase {};
    } raw;
    std::array<ParameterPointers, templatefx::sequencer::bankCount - 1> extraBanks {};
    std::atomic<float>* masterSequencerEnabled = nullptr;
    const ParameterPointers& bankPointers(int bank) const noexcept
    { return bank == 0 ? raw : extraBanks[static_cast<size_t>(bank - 1)]; }

    void bindParameterPointers();
    templatefx::sequencer::TargetLayout sequencerTargetLayout() const noexcept;
    static bool validateSequencerTargetState(const juce::ValueTree&);
    void setSequencerTargetValue(const juce::String& id, float value);
    void setSavedParameterState(const juce::ValueTree&);
    static float load(const std::atomic<float>*) noexcept;
    bool isSequencerTargetAssigned(int targetChoice) const noexcept;
    float applySequencerFrames(int targetChoice, float baseValue,
        const std::array<templatefx::sequencer::ModulationFrame, templatefx::sequencer::bankCount>& frames) const noexcept;

    static float sanitiseSample(float sample, float limit) noexcept;

    using BankClock = dca::sequencerTrigger::Clock;
    dca::sequencerTrigger::MidiPhraseTracker midiPhrases;
    dca::sequencerTrigger::EnvelopeEdges envTriggerEdges;
    std::array<BankClock, templatefx::sequencer::bankCount> bankClocks {};
    // Four six-bit fields (three banks and Gate); zero denotes no active step.
    std::atomic<std::uint32_t> lastProcessBlockMs { 0 };
    std::atomic<bool> lastCallbackWasBypassed { false };
    std::atomic<std::uint32_t> sequencerDisplaySteps { 0 };
    std::array<templatefx::sequencer::ModulationFrame, templatefx::sequencer::bankCount> previousFrames {};
    templatefx::sequencer::GateRouteEnvelopes sequencerGateEnvelopes;
    std::array<juce::RangedAudioParameter*, templatefx::sequencer::targets.size()>
        sequencerTargetParameters {};
    std::array<int, templatefx::sequencer::targets.size()> sequencerSelectorChoiceCounts {};
    // Audio-thread state; GUI reads only the atomic graph and status snapshots.
    templatefx::envelope::Detector envDetector;
    std::array<std::atomic<float>*, 8> envControls {};
    std::array<std::atomic<float>*, templatefx::envelope::slotCount> envChoices {}, envDepths {}, envEnabledSlots {};
    std::array<float, templatefx::sequencer::targets.size()+1> envAmounts {};
    std::array<std::atomic<std::uint32_t>, templatefx::envelope::historySize> envHistory {};
    std::atomic<unsigned> envHistoryWrite { 0 };
    std::atomic<bool> envEffective { false }, envExternalAvailable { false }, envExternalSelected { false };
    unsigned envHistoryCounter = 0;
    float envBlockLevel = 0.0f, envDetectedPeak = 0.0f;
    // Audio-thread-only cache; invalidated on processing reset/sample rate change.
    std::array<float, 5> envCoefficientSettings { -1000, -1, -1, -1, -1 };
    float envGain = 1, envAttackCoefficient = 0, envReleaseCoefficient = 0;
    float envHPCoefficient = 0, envLPCoefficient = 0;
    bool envLastExternal = false, envWasActive = false;
    void resetEnvelopeState() noexcept;
    mutable std::array<std::atomic<float>, templatefx::sequencer::targets.size()>
        sequencerAnimatedNormalised {};

    double currentSampleRate = 44100.0;
    dynamis::AdvancedCompressor compressor;
    dynamis::CompressorCharacter compressorCharacter;
    dynamis::Expander expander;
    dynamis::QualityLimiter limiter;
    void updateLimiterLatency();
    dynamis::Multiband multiband;
    std::array<std::atomic<float>, dynamis::bandCount> displayedBandAdjustment {};
    dynamis::WaveformHistory waveformHistory;
    dynamis::SidechainAudition sidechainAudition;
    dynamis::DeltaMonitor deltaMonitor;
    dynamis::LimiterMatch limiterMatch;
    dynamis::MasteringStats masteringStats;
    std::atomic<bool> statsResetRequested { false };
    std::atomic<float> statsPeak { 0 }, statsReduction { 0 }, statsLoudness { -100 };
    std::atomic<std::uint32_t> statsClips { 0 };
    bool statsWasActive = false;
    void publishMasteringStats() noexcept
    {
        const auto snapshot = masteringStats.snapshot();
        statsPeak.store(snapshot.truePeak, std::memory_order_relaxed);
        statsReduction.store(snapshot.reduction, std::memory_order_relaxed);
        statsLoudness.store(snapshot.integrated, std::memory_order_relaxed);
        statsClips.store(snapshot.clips, std::memory_order_relaxed);
    }
    dynamis::FxOrderTransition fxOrderTransition;
    int sidechainMonitorTail = 0;
    bool compAwake = false, expAwake = false, mbAwake = false;
    std::atomic<int> auditionRequested { 0 };
    std::atomic<bool> waveformRequested { false };
    bool waveformWasRequested = false;
    std::array<std::atomic<float>, 2> displayedExpanderReduction {};
    std::array<std::atomic<float>, 2> displayedReduction {};
    std::array<std::atomic<float>, 2> displayedLimiterReduction {};
    std::atomic<float> displayedLimiterCeiling { 1.0f };
    std::array<std::atomic<float>, 2> displayedInputPeak {}, displayedOutputPeak {};
    std::array<dynamis::PeakHold, 2> inputHolds, outputHolds, compressorHolds, compressorBoostHolds, limiterHolds;
    std::array<dynamis::PeakHold, dynamis::bandCount> bandHolds, bandBoostHolds;
    std::array<dynamis::PeakHold, 2> expanderHolds;
    void resetReductionHolds() noexcept;
    void resetMeterHolds() noexcept;
    using StereoPeak = std::array<float, 2>;
    static StereoPeak bufferPeaks(const juce::AudioBuffer<float>&) noexcept;
    void updatePeakMeters(StereoPeak inPeak, StereoPeak outPeak, int samples) noexcept;
    LinearSmoother expanderBlend, compressorBlend, multibandBlend, limiterBlend, limiterDrive;
    LinearSmoother makeupGain, sidechainBlend, expSidechainBlend;
    LinearSmoother characterDrive, characterPunch, localCompBlend;
    LinearSmoother limiterLink, limiterAuto;
    LinearSmoother mixValue;
    LinearSmoother outputGainValue;
    LinearSmoother bypassValue;
    mutable juce::CriticalSection savedParameterStateLock;
    juce::ValueTree savedParameterState;
    void ensureInitPreset() const;
    juce::ValueTree factoryParameterState; // Immutable after construction.
    juce::Result completeCompatibleState(juce::ValueTree&, bool hostState);
    std::atomic<bool> pendingProcessingReset { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DynamisAudioProcessor)
};
