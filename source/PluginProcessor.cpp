#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "InterfaceStateLogic.h"
#include "PresetStateCompatibility.h"
#include <cmath>
#include <algorithm>
#include <charconv>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
namespace ParameterIds
{
constexpr auto mix = "mix";
constexpr auto output = "output";
constexpr auto bypass = "bypass";
}

float onePoleCoefficient(float cutoffHz, double sampleRate) noexcept
{
    const auto safeRate = juce::jmax(1.0, sampleRate);
    const auto safeCutoff = juce::jlimit(
        1.0f, static_cast<float>(safeRate * 0.45), cutoffHz);
    return std::exp(-juce::MathConstants<float>::twoPi * safeCutoff
                    / static_cast<float>(safeRate));
}

constexpr float smoothingSeconds = 0.020f;

}

DynamisAudioProcessor::DynamisAudioProcessor()
    : AudioProcessor(BusesProperties()
          .withInput("Input", juce::AudioChannelSet::stereo(), true)
          .withInput("Sidechain", juce::AudioChannelSet::stereo(), false)
          .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "DynamisParameters", createParameterLayout())
{
    bindParameterPointers();
    for (auto& point : envHistory) point.store(0, std::memory_order_relaxed);
    for (auto& reduction : displayedReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (auto& value : displayedBandAdjustment) value.store(0.0f, std::memory_order_relaxed);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        displayedInputPeak[ch].store(0.0f, std::memory_order_relaxed);
        displayedOutputPeak[ch].store(0.0f, std::memory_order_relaxed);
    }
    sequencerDisplaySteps.store(0, std::memory_order_relaxed);
    for (auto& value : sequencerAnimatedNormalised)
        value.store(-1.0f, std::memory_order_relaxed);
    parameters.state.setProperty("schemaVersion", stateSchemaVersion, nullptr);
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
        parameters.state.setProperty("waveform" + juce::String(bank + 1),
            static_cast<int>(templatefx::sequencer::Waveform::sine), nullptr);
    factoryParameterState = parameters.copyState();
    setSavedParameterState(parameters.copyState());
    getSettingsDirectory().createDirectory();
    (void) sharedTheme();
    initialiseInterfaceState();
    setSavedParameterState(parameters.copyState());
    getPresetsDirectory().createDirectory();
    getSequencesDirectory().createDirectory();
    ensureInitPreset();

    for (auto& event : midiIncoming) event.store(0, std::memory_order_relaxed);
    for (auto& first : midiFirstValue) first.store(0, std::memory_order_relaxed);
    updateMidiCapture();
}

DynamisAudioProcessor::~DynamisAudioProcessor()
{
    midiCaptureEnabled.store(false, std::memory_order_release);
    stopTimer();
}


templateTheme::SharedThemeStore& DynamisAudioProcessor::sharedTheme()
{
    static templateTheme::SharedThemeStore theme([] {
        auto directory = getSettingsDirectory();
        if (directory.createDirectory().failed() || !directory.hasWriteAccess())
            directory = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                .getChildFile("Dead Channel Audio").getChildFile(juce::String(JucePlugin_Name) + "_Data")
                .getChildFile("Settings");
        directory.createDirectory();
        return directory;
    }());
    return theme;
}

void DynamisAudioProcessor::initialiseInterfaceState()
{
    const auto settings = getSettingsDirectory();
    const auto zoomFile = settings.getChildFile("ZoomDefault.txt");
    if (zoomFile.existsAsFile())
    {
        const auto text = zoomFile.loadFileAsString().trim();
        if (text.containsOnly("0123456789") && text.isNotEmpty())
        {
            const int value = text.getIntValue();
            if (value >= 75 && value <= 300) setInstanceZoom(value);
        }
    }

}

void DynamisAudioProcessor::saveDefaultZoom() const
{
    getSettingsDirectory().getChildFile("ZoomDefault.txt").replaceWithText(juce::String(getInstanceZoom()));
}

void DynamisAudioProcessor::stripInstanceProperties(juce::ValueTree& state)
{
    // Presets never carry instance-only UI state, even if externally edited.
    state.removeProperty("instanceZoom", nullptr);
    state.removeProperty("instanceFxView", nullptr);
    state.removeProperty("instanceOttView", nullptr);
    state.removeProperty("editorLowerPanelState", nullptr);

}

namespace
{
bool isSequencerNudge(const juce::String& id)
{
    return templatefx::sequencer::baseId(id) == "sequencerStepNudge" || id == "sequencerGateNudge";
}
}

bool DynamisAudioProcessor::isMidiLearnTarget(const juce::String& id) const
{
    if (templatefx::sequencer::isTargetAssignmentId(id)) return false;
    return templatefx::sequencer::baseId(id) == "sequencerWaveform" || templatefx::sequencer::baseId(id) == "sequencerUserSequence"
        || isSequencerNudge(id) || parameters.getParameter(id) != nullptr;
}

// Called only on the message thread, by either the editor arrows or MIDI.
void DynamisAudioProcessor::nudgeSequencerPattern(bool gates, int displacement, int bank)
{
    constexpr int count = templatefx::sequencer::stepCount;
    if (displacement % count == 0) return;
    std::array<juce::RangedAudioParameter*, count> cells {};
    std::array<float, count> values {};
    for (int i = 0; i < count; ++i)
    {
        const auto index = static_cast<std::size_t>(i);
        cells[index] = parameters.getParameter(gates
            ? templatefx::sequencer::gateStepParameterId(i)
            : templatefx::sequencer::stepParameterId(i, bank));
        if (cells[index] == nullptr) return;
        values[index] = cells[index]->convertFrom0to1(cells[index]->getValue());
    }
    for (int i = 0; i < count; ++i)
    {
        auto* p = cells[static_cast<std::size_t>(i)];
        const auto source = static_cast<std::size_t>(
            dca::interfaceState::nudgeSourceIndex(i, displacement, count));
        p->beginChangeGesture();
        p->setValueNotifyingHost(p->convertTo0to1(values[source]));
        p->endChangeGesture();
    }
}

juce::Array<juce::File> DynamisAudioProcessor::listUserSequences()
{
    juce::Array<juce::File> files;
    getSequencesDirectory().findChildFiles(files, juce::File::findFiles, false, "*.dynamisseq");
    std::sort(files.begin(), files.end(), [](const juce::File& a, const juce::File& b)
    { return a.getFileNameWithoutExtension().compareNatural(b.getFileNameWithoutExtension(), true) < 0; });
    return files;
}

void DynamisAudioProcessor::selectWaveform(int index, bool force, int bank)
{
    const juce::ScopedLock lock(midiStateLock);
    if (!juce::isPositiveAndBelow(index, 14) || (!force && selectedWaveforms[static_cast<size_t>(bank)] == index)) return;
    const bool bipolar = parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerBipolar", bank))->load() >= 0.5f;
    const auto values = templatefx::sequencer::makeWaveform(static_cast<templatefx::sequencer::Waveform>(index), bipolar);
    for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
        if (auto* p = parameters.getParameter(templatefx::sequencer::stepParameterId(step, bank)))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(values[static_cast<size_t>(step)]));
            p->endChangeGesture();
        }
    selectedWaveforms[static_cast<size_t>(bank)] = index;
    selectedUserSequences[static_cast<size_t>(bank)] = juce::File();
    parameters.state.setProperty("waveform" + juce::String(bank + 1), index, nullptr);
}

bool DynamisAudioProcessor::selectUserSequence(const juce::File& file, bool force, int bank)
{
    const juce::ScopedLock lock(midiStateLock);
    if (!force && file == selectedUserSequences[static_cast<size_t>(bank)]) return true;
    if (!file.existsAsFile() || file.getParentDirectory() != getSequencesDirectory()) return false;
    const auto xml = juce::XmlDocument::parse(file);
    if (xml == nullptr || !xml->hasTagName("DynamisSequence")) return false;
    const auto set = [this](const juce::String& id, double value)
    {
        if (auto* p = parameters.getParameter(id); p != nullptr && std::isfinite(value))
        {
            const auto& range = p->getNormalisableRange();
            p->beginChangeGesture();
            p->setValueNotifyingHost(p->convertTo0to1(juce::jlimit(range.start, range.end, static_cast<float>(value))));
            p->endChangeGesture();
        }
    };
    if (xml->hasAttribute("gateShort")) set("sequencerGateShortLength", xml->getDoubleAttribute("gateShort", 0.5));
    if (xml->hasAttribute("gateLong")) set("sequencerGateLongLength", xml->getDoubleAttribute("gateLong", 0.9));
    if (xml->hasAttribute("gateAttack")) set("sequencerGateAttack", xml->getDoubleAttribute("gateAttack", 2.0));
    if (xml->hasAttribute("gateRelease")) set("sequencerGateRelease", xml->getDoubleAttribute("gateRelease", 2.0));
    for (auto* stepElement : xml->getChildWithTagNameIterator("Step"))
    {
        const int step = stepElement->getIntAttribute("index", -1);
        if (!juce::isPositiveAndBelow(step, templatefx::sequencer::stepCount)) continue;
        set(templatefx::sequencer::stepParameterId(step, bank), stepElement->getDoubleAttribute("value", 1.0));
        if (stepElement->hasAttribute("gate")) set(templatefx::sequencer::gateStepParameterId(step), stepElement->getDoubleAttribute("gate", static_cast<int>(templatefx::sequencer::GateStepMode::rest)));
    }
    selectedUserSequences[static_cast<size_t>(bank)] = file;
    selectedWaveforms[static_cast<size_t>(bank)] = -1;
    parameters.state.setProperty("waveform" + juce::String(bank + 1), -1, nullptr);
    return true;
}

void DynamisAudioProcessor::dispatchMidiValue(const juce::String& id, int value)
{
    if (templatefx::sequencer::isTargetAssignmentId(id)) return;
    const int bank = templatefx::sequencer::bankForId(id);
    const auto base = templatefx::sequencer::baseId(id);
    if (base == "sequencerWaveform") { selectWaveform(dca::interfaceState::ccIndex(value, 14), false, bank); return; }
    if (base == "sequencerUserSequence")
    {
        const auto files = listUserSequences();
        if (!files.isEmpty()) selectUserSequence(files[dca::interfaceState::ccIndex(value, files.size())], false, bank);
        else selectedUserSequences[static_cast<size_t>(bank)] = juce::File();
        return;
    }
    if (auto* p = parameters.getParameter(id))
    {
        const std::array<int,5> directions {0,1,2,4,5};
        const auto snapped = base=="sequencerDirection"
            ? p->convertTo0to1(static_cast<float>(directions[static_cast<size_t>(dca::interfaceState::ccIndex(value,5))]))
            : p->convertTo0to1(p->convertFrom0to1(static_cast<float>(value) / 127.0f));
        if (p->getValue() != snapped) p->setValueNotifyingHost(snapped);
    }
}

void DynamisAudioProcessor::writeMidiMappingsToState(juce::ValueTree& state) const
{
    const juce::ScopedLock lock(midiStateLock);
    // Only the DAW state copy receives this child; it never enters APVTS.
    juce::ValueTree mappings { "MidiLearnMappings" };
    for (int cc = 0; cc < midiCCCount; ++cc)
    {
        const auto& id = midiMapping[static_cast<std::size_t>(cc)];
        if (id.isEmpty()) continue;
        juce::ValueTree entry { "Mapping" };
        entry.setProperty("cc", cc, nullptr);
        entry.setProperty("target", id, nullptr);
        mappings.appendChild(entry, nullptr);
    }
    state.appendChild(mappings, nullptr);
}

void DynamisAudioProcessor::restoreMidiMappingsFromState(juce::ValueTree& state)
{
    const juce::ScopedLock lock(midiStateLock);
    const auto mappings = state.getChildWithName("MidiLearnMappings");
    // Replace, never merge. A project saved before this feature has no map.
    midiMapping.fill(juce::String());
    if (mappings.isValid())
    {
        for (int i = 0; i < mappings.getNumChildren(); ++i)
        {
            const auto entry = mappings.getChild(i);
            if (!entry.hasType("Mapping")) continue;
            const auto id = entry.getProperty("target").toString();
            const auto ccText = entry.getProperty("cc").toString();
            if (id.isEmpty() || !isMidiLearnTarget(id) || ccText.isEmpty()
                || ccText.length() > 3 || !ccText.containsOnly("0123456789")) continue;
            const int cc = ccText.getIntValue();
            if (cc < 0 || cc >= midiCCCount) continue;
            for (auto& mapped : midiMapping) if (mapped == id) mapped.clear();
            midiMapping[static_cast<std::size_t>(cc)] = id;
        }
    }
    // Strip all instance-only children before replacing the parameter tree.
    for (int i = state.getNumChildren(); --i >= 0;)
        if (state.getChild(i).hasType("MidiLearnMappings"))
            state.removeChild(i, nullptr);
    midiArmedId.clear();
    midiArmAfter = 0;
    midiLastDrained = 0;
    midiConsumed.fill(0);
    midiCaptureGeneration.fetch_add(1, std::memory_order_release);
    updateMidiCapture();
}

void DynamisAudioProcessor::notifyMidiMappingChanged()
{
    // Mapping edits are non-parameter project changes, even when the learned
    // control value itself does not change. Let the host mark its state dirty.
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
}

int DynamisAudioProcessor::getMidiLearnCC(const juce::String& id) const
{
    const juce::ScopedLock lock(midiStateLock);
    if (id.isEmpty()) return -1;
    for (int cc = 0; cc < midiCCCount; ++cc)
        if (midiMapping[static_cast<std::size_t>(cc)] == id) return cc;
    return -1;
}

void DynamisAudioProcessor::updateMidiCapture()
{
    const bool needed = midiArmedId.isNotEmpty() || std::any_of(midiMapping.begin(), midiMapping.end(),
        [](const juce::String& id) { return id.isNotEmpty(); });
    midiCaptureEnabled.store(needed, std::memory_order_release);
    if (needed) { if (!isTimerRunning()) startTimerHz(60); }
    else stopTimer();
}

void DynamisAudioProcessor::armMidiLearn(const juce::String& id)
{
    const juce::ScopedLock lock(midiStateLock);
    if (!isMidiLearnTarget(id)) return;
    midiArmAfter = midiLatest.load(std::memory_order_acquire) >> 14;
    midiArmedId = id;
    updateMidiCapture();
}

void DynamisAudioProcessor::cancelMidiLearn()
{
    const juce::ScopedLock lock(midiStateLock);
    midiArmedId.clear();
    updateMidiCapture();
}

void DynamisAudioProcessor::clearMidiLearn(const juce::String& id)
{
    bool changed = false;
    {
        const juce::ScopedLock lock(midiStateLock);
        if (midiArmedId == id) midiArmedId.clear();
        const int cc = getMidiLearnCC(id);
        if (cc >= 0)
        {
            midiMapping[static_cast<std::size_t>(cc)].clear();
            changed = true;
        }
        updateMidiCapture();
    }
    if (changed) notifyMidiMappingChanged();
}

void DynamisAudioProcessor::captureMidiCC(const juce::MidiBuffer& midi) noexcept
{
    if (!midiCaptureEnabled.load(std::memory_order_acquire)) return;
    const auto generation = midiCaptureGeneration.load(std::memory_order_acquire);
    if (midiCaptureAcknowledged.load(std::memory_order_relaxed) != generation)
    {
        // Only the producer resets its own mailboxes. Preserve the monotonic
        // serial so arming during a state restore also remains well defined.
        for (auto& event : midiIncoming) event.store(0, std::memory_order_relaxed);
        for (auto& first : midiFirstValue) first.store(0, std::memory_order_relaxed);
        midiLatest.store(0, std::memory_order_relaxed);
        midiCaptureAcknowledged.store(generation, std::memory_order_release);
    }
    for (const auto event : midi)
    {
        if (event.numBytes != 3 || (event.data[0] & 0xf0) != 0xb0) continue;
        const int cc = event.data[1] & 0x7f;
        if (cc >= midiCCCount) continue;
        const int value = event.data[2] & 0x7f;
        const auto index = static_cast<std::size_t>(cc);
        if (midiIncoming[index].load(std::memory_order_relaxed) == 0)
            midiFirstValue[index].store(value, std::memory_order_relaxed);
        const auto packed = (++midiSerial << 14) | (static_cast<std::uint64_t>(cc) << 7)
            | static_cast<std::uint64_t>(value);
        midiIncoming[static_cast<std::size_t>(cc)].store(packed, std::memory_order_release);
        midiLatest.store(packed, std::memory_order_release);
    }
}

void DynamisAudioProcessor::timerCallback()
{
    bool mappingChanged = false;
    {
        const juce::ScopedLock lock(midiStateLock);
        if (midiCaptureAcknowledged.load(std::memory_order_acquire)
            != midiCaptureGeneration.load(std::memory_order_acquire)) return;
        const auto latest = midiLatest.load(std::memory_order_acquire);
        if (latest == midiLastDrained) return;
        midiLastDrained = latest;
        if (midiArmedId.isNotEmpty() && (latest >> 14) > midiArmAfter)
        {
            const auto cc = static_cast<std::size_t>((latest >> 7) & 0x7f);
            if (cc < midiMapping.size())
            {
                for (std::size_t i = 0; i < midiMapping.size(); ++i)
                {
                    if (midiMapping[i] != midiArmedId) continue;
                    midiMapping[i].clear();
                }
                mappingChanged = true;
                midiMapping[cc] = midiArmedId;
                midiArmedId.clear();
                // The learning gesture sets the starting position without moving
                // the pattern. Subsequent messages use their exact signed change.
                if (isSequencerNudge(midiMapping[cc]))
                    midiConsumed[cc] = latest;
                else
                    // Preserve the existing behaviour for absolute controls.
                    dispatchMidiValue(midiMapping[cc], static_cast<int>(latest & 0x7f));
            }
        }
        for (std::size_t cc = 0; cc < midiIncoming.size(); ++cc)
        {
            const auto event = midiIncoming[cc].load(std::memory_order_acquire);
            const auto previous = midiConsumed[cc];
            if (event == previous) continue;
            midiConsumed[cc] = event;
            if (isSequencerNudge(midiMapping[cc]))
            {
                // Absolute differences telescope: intermediate positions can be
                // coalesced without losing any net circular displacement.
                const int before = previous == 0
                    ? midiFirstValue[cc].load(std::memory_order_relaxed)
                    : static_cast<int>(previous & 0x7f);
                const int shift = dca::interfaceState::absoluteNudgeDelta(
                    before, static_cast<int>(event & 0x7f));
                if (shift != 0)
                    nudgeSequencerPattern(midiMapping[cc] == "sequencerGateNudge", shift, templatefx::sequencer::bankForId(midiMapping[cc]));
                continue;
            }
            if (midiMapping[cc].isEmpty()) continue;
            dispatchMidiValue(midiMapping[cc], static_cast<int>(event & 0x7f));
        }
    }
    if (mappingChanged) notifyMidiMappingChanged();
}
juce::File DynamisAudioProcessor::getDataDirectory()
{
#if JUCE_WINDOWS
    std::array<wchar_t, 32768> modulePath {};
    const auto moduleHandle = static_cast<HMODULE>(
        juce::Process::getCurrentModuleInstanceHandle());
    if (moduleHandle != nullptr)
    {
        const auto pathLength = ::GetModuleFileNameW(
            moduleHandle, modulePath.data(),
            static_cast<DWORD>(modulePath.size()));
        if (pathLength > 0 && pathLength < modulePath.size() - 1)
        {
            const juce::File moduleFile(juce::String(modulePath.data()));
            auto folder = moduleFile.getParentDirectory();
            for (int depth = 0; depth < 6; ++depth)
            {
                if (folder.hasFileExtension(".vst3"))
                    return folder.getParentDirectory().getChildFile(juce::String(JucePlugin_Name) + "_Data");
                const auto parent = folder.getParentDirectory();
                if (parent == folder)
                    break;
                folder = parent;
            }
            return moduleFile.getParentDirectory().getChildFile(juce::String(JucePlugin_Name) + "_Data");
        }
    }
#endif
    return juce::File::getSpecialLocation(juce::File::currentApplicationFile)
        .getParentDirectory().getChildFile(juce::String(JucePlugin_Name) + "_Data");
}

juce::File DynamisAudioProcessor::getSettingsDirectory()
{
    return getDataDirectory().getChildFile("Settings");
}

juce::File DynamisAudioProcessor::getPresetsDirectory()
{
    return getDataDirectory().getChildFile("Presets");
}

juce::File DynamisAudioProcessor::getSequencesDirectory()
{
    return getDataDirectory().getChildFile("Sequences");
}

// Construct INIT from the immutable factory snapshot, not the current patch.
void DynamisAudioProcessor::ensureInitPreset() const
{
    static juce::CriticalSection creationLock;
    const juce::ScopedLock lock(creationLock);
    const auto folder = getPresetsDirectory().getChildFile("Default");
    if (folder.createDirectory().failed()) return;
    const auto target = folder.getChildFile("INIT.dynamispreset");
    if (target.exists()) return;
    auto state = factoryParameterState.createCopy();
    if (auto xml = state.createXml())
    {
        const juce::TemporaryFile temp(target);
        if (temp.getFile().replaceWithText(xml->toString()) && !target.exists())
        {
#if JUCE_WINDOWS
            // Do not replace an INIT created concurrently by a different host.
            ::MoveFileW(temp.getFile().getFullPathName().toWideCharPointer(),
                        target.getFullPathName().toWideCharPointer());
#else
            temp.overwriteTargetFileWithTemporary();
#endif
        }
    }
}

juce::Result DynamisAudioProcessor::savePresetToFile(
    const juce::File& presetFile)
{
    if (presetFile == juce::File())
        return juce::Result::fail("No preset file was selected.");

    const auto parent = presetFile.getParentDirectory();
    const auto root = getPresetsDirectory();
    if (parent != root && ! parent.isAChildOf(root))
        return juce::Result::fail(
            "Presets must be saved inside the Dynamis Presets folder.");
    if (! parent.isDirectory() && parent.createDirectory().failed())
        return juce::Result::fail("The preset folder could not be created.");

    const juce::ScopedLock lock(midiStateLock);
    auto state = parameters.copyState();
    if (!validateSequencerTargetState(state))
        return juce::Result::fail("Invalid sequencer targets: each parameter may be assigned only once.");
    state.setProperty("schemaVersion", stateSchemaVersion, nullptr);
    state.removeProperty("currentPresetPath", nullptr);
    stripInstanceProperties(state);
    const auto xml = state.createXml();
    if (xml == nullptr)
        return juce::Result::fail("The plugin state could not be encoded.");

    const juce::TemporaryFile temporaryFile(presetFile);
    if (! temporaryFile.getFile().replaceWithText(xml->toString())
        || ! temporaryFile.overwriteTargetFileWithTemporary())
        return juce::Result::fail("The preset could not be written safely.");

    parameters.state.setProperty(
        "currentPresetPath", presetFile.getFullPathName(), nullptr);
    setSavedParameterState(state);
    return juce::Result::ok();
}

juce::Result DynamisAudioProcessor::completeCompatibleState(juce::ValueTree& state, bool hostState)
{
    using namespace templatefx::sequencer;
    auto result = dca::presetState::complete(state, factoryParameterState, parameters,
        stateSchemaVersion, bankCount, targetSlotCount, static_cast<int>(Waveform::sine),
        [](int schema)
        {
            if (schema == stateSchemaVersion) return static_cast<int>(targets.size());
            if (schema == 3) return 93;
            if (schema == 2) return 77;
            if (schema == 1) return 74;
            return -1;
        },
        isTargetAssignmentId, targetParameterId, juce::Identifier("instanceZoom"), hostState);
    if (result.failed()) return result;
    // Legacy choice 3 stays reserved for old host automation. In saved states
    // migrate it to Forward + Played so the visible Direction list has no Played.
    for (int bank=0; bank<bankCount; ++bank)
    {
        juce::ValueTree dir, mode;
        for (int i=0; i<state.getNumChildren(); ++i)
        {
            auto child=state.getChild(i);
            const auto id=child.getProperty("id").toString();
            if(id==bankId("sequencerDirection",bank)) dir=child;
            if(id==bankId("sequencerDirectionMode",bank)) mode=child;
        }
        if(dir.isValid() && mode.isValid() && static_cast<int>(dir.getProperty("value"))==3)
        {
            dir.setProperty("value",0,nullptr);
            if(static_cast<int>(mode.getProperty("value"))==0) mode.setProperty("value",3,nullptr);
        }
    }
    return result;
}

juce::Result DynamisAudioProcessor::loadPresetFromFile(
    const juce::File& presetFile)
{
    if (! presetFile.existsAsFile())
        return juce::Result::fail("The preset file no longer exists.");
    const auto parent = presetFile.getParentDirectory();
    const auto root = getPresetsDirectory();
    if (parent != root && ! parent.isAChildOf(root))
        return juce::Result::fail(
            "Presets must be loaded from the Dynamis Presets folder.");

    const auto xml = juce::XmlDocument::parse(presetFile);
    if (xml == nullptr || ! xml->hasTagName("DynamisParameters"))
        return juce::Result::fail("This is not a Dynamis preset.");
    auto restored = juce::ValueTree::fromXml(*xml);
    if (const auto completed = completeCompatibleState(restored, false); completed.failed())
        return completed;

    if (!validateSequencerTargetState(restored))
        return juce::Result::fail("Invalid sequencer targets: each parameter may be assigned only once.");

    setSidechainAudition(dynamis::AuditionSource::off);
    restored.removeProperty("currentPresetPath", nullptr);
    for (int i = restored.getNumChildren(); --i >= 0;)
        if (restored.getChild(i).hasType("MidiLearnMappings"))
            restored.removeChild(i, nullptr);
    stripInstanceProperties(restored);
    const juce::ScopedLock lock(midiStateLock);
    setSavedParameterState(restored);
    parameters.replaceState(restored);
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        selectedWaveforms[static_cast<size_t>(bank)] = juce::jlimit(-1, 13, static_cast<int>(restored.getProperty("waveform" + juce::String(bank + 1), 4)));
        selectedUserSequences[static_cast<size_t>(bank)] = juce::File();
    }
    parameters.state.setProperty(
        "currentPresetPath", presetFile.getFullPathName(), nullptr);
    pendingProcessingReset.store(true, std::memory_order_release);
    return juce::Result::ok();
}

juce::File DynamisAudioProcessor::getCurrentPresetFile() const
{
    const auto path = parameters.state.getProperty(
        "currentPresetPath", juce::String()).toString();
    return path.isEmpty() ? juce::File() : juce::File(path);
}

void DynamisAudioProcessor::setSavedParameterState(const juce::ValueTree& state)
{
    const juce::ScopedLock lock(savedParameterStateLock);
    savedParameterState = state.createCopy();
    savedParameterState.removeProperty("currentPresetPath", nullptr);
}

std::optional<float> DynamisAudioProcessor::getSavedParameterValue(
    const juce::String& parameterId) const
{
    const juce::ScopedLock lock(savedParameterStateLock);
    for (int index = 0; index < savedParameterState.getNumChildren(); ++index)
    {
        const auto child = savedParameterState.getChild(index);
        if (child.getProperty("id").toString() != parameterId)
            continue;
        const float value = child.getProperty("value").toString()
            .getFloatValue();
        return std::isfinite(value) ? std::optional<float>(value)
                                    : std::nullopt;
    }
    return std::nullopt;
}

juce::AudioProcessorValueTreeState::ParameterLayout
DynamisAudioProcessor::createParameterLayout()
{
    using APF = juce::AudioParameterFloat;
    using APB = juce::AudioParameterBool;
    using APC = juce::AudioParameterChoice;
    using API = juce::AudioParameterInt;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> layout;

    const auto targetDepthAttributes = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float value, int)
        {
            return juce::String(juce::roundToInt(value * 100.0f)) + "%";
        })
        .withValueFromStringFunction([](const juce::String& text)
        {
            return text.getFloatValue() * 0.01f;
        });
    const auto targetPhaseAttributes = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float value, int)
        {
            return juce::String(juce::roundToInt(value * 360.0f)) + juce::String::fromUTF8("\xc2\xb0");
        })
        .withValueFromStringFunction([](const juce::String& text)
        {
            return text.getFloatValue() / 360.0f;
        });
    const auto sequencerDepthOffsetAttributes = juce::AudioParameterFloatAttributes()
        .withStringFromValueFunction([](float value, int)
        {
            const auto percent = value * 100.0f;
            return std::abs(percent) < 0.05f
                ? juce::String("0%")
                : juce::String(percent, 1) + "%";
        })
        .withValueFromStringFunction([](const juce::String& text)
        {
            return text.getFloatValue() * 0.01f;
        });
    auto outputRange = juce::NormalisableRange<float>(-24.0f, 12.0f, 0.1f);
    outputRange.setSkewForCentre(0.0f);

    const auto db = juce::AudioParameterFloatAttributes().withLabel("dB");
    const auto ms = juce::AudioParameterFloatAttributes().withLabel("ms");
    auto ratioRange = juce::NormalisableRange<float>(1.0f, 20.0f, 0.1f);
    ratioRange.setSkewForCentre(4.0f);
    auto attackRange = juce::NormalisableRange<float>(0.1f, 200.0f, 0.1f);
    attackRange.setSkewForCentre(10.0f);
    auto releaseRange = juce::NormalisableRange<float>(5.0f, 2000.0f, 0.1f);
    releaseRange.setSkewForCentre(100.0f);
    layout.push_back(std::make_unique<APF>(juce::ParameterID("threshold", 1), "Threshold",
        juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), 0.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("ratio", 1), "Ratio", ratioRange, 4.0f,
        juce::AudioParameterFloatAttributes().withLabel(":1")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("knee", 1), "Knee",
        juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compAttack", 1), "Compressor Attack", attackRange, 10.0f, ms));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compRelease", 1), "Compressor Release", releaseRange, 100.0f, ms));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("makeup", 1), "Makeup Gain",
        juce::NormalisableRange<float>(-12.0f, 24.0f, 0.1f), 0.0f, db));

    layout.push_back(std::make_unique<APB>(juce::ParameterID("compEnabled", 1), "Compressor Enabled", true));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("limEnabled", 1), "Limiter Enabled", false));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limThreshold", 1), "Limiter Threshold",
        juce::NormalisableRange<float>(-36.0f, 0.0f, 0.1f), 0.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limCeiling", 1), "Limiter Ceiling",
        juce::NormalisableRange<float>(-24.0f, 0.0f, 0.1f), -0.1f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limRelease", 1), "Limiter Release", releaseRange, 100.0f, ms));

    layout.push_back(std::make_unique<APB>(juce::ParameterID("mbEnabled", 1), "Multiband Enabled", false));
    auto loCross = juce::NormalisableRange<float>(40.0f, 1000.0f, 1.0f);
    auto hiCross = juce::NormalisableRange<float>(1200.0f, 12000.0f, 1.0f);
    loCross.setSkewForCentre(250.0f);
    hiCross.setSkewForCentre(2500.0f);
    const auto hz = juce::AudioParameterFloatAttributes().withLabel("Hz");
    layout.push_back(std::make_unique<APF>(juce::ParameterID("mbLowCross", 1), "Low/Mid Crossover", loCross, 250.0f, hz));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("mbHighCross", 1), "Mid/High Crossover", hiCross, 2500.0f, hz));
    const char* bandNames[] = { "Low ", "Mid ", "High " };
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const auto& ids = dynamis::bandIds[band];
        const juce::String name(bandNames[band]);
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[0], 1), name + "Threshold",
            juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), 0.0f, db));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[1], 1), name + "Ratio", ratioRange, 4.0f,
            juce::AudioParameterFloatAttributes().withLabel(":1")));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[2], 1), name + "Knee",
            juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, db));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[3], 1), name + "Attack", attackRange, 10.0f, ms));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[4], 1), name + "Release", releaseRange, 100.0f, ms));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(ids[5], 1), name + "Makeup",
            juce::NormalisableRange<float>(-12.0f, 24.0f, 0.1f), 0.0f, db));
    }

    layout.push_back(std::make_unique<APF>(
        juce::ParameterID(ParameterIds::mix, 1), "Mix",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")
            .withStringFromValueFunction([](float value, int)
            { return juce::String(2.0f * value - 100.0f, 1); })
            .withValueFromStringFunction([](const juce::String& text)
            { return juce::jlimit(0.0f, 100.0f, 50.0f + 0.5f * text.getFloatValue()); })));
    layout.push_back(std::make_unique<APF>(
        juce::ParameterID(ParameterIds::output, 1), "Output", outputRange,
        0.0f, juce::AudioParameterFloatAttributes().withLabel("dB")));
    layout.push_back(std::make_unique<APB>(
        juce::ParameterID(ParameterIds::bypass, 1), "Internal Bypass", false));

    layout.push_back(std::make_unique<APB>(juce::ParameterID("sequencerMasterEnabled", 1), "Sequencer Master Enabled", true));
    const auto defaultSteps = templatefx::sequencer::makeWaveform(templatefx::sequencer::Waveform::sine, false);
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        const auto bankName = "SEQ " + juce::String(bank + 1);
        layout.push_back(std::make_unique<APB>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerEnabled", bank), 1), bankName + " Enabled", bank == 0));
        layout.push_back(std::make_unique<APB>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerHostSync", bank), 1), bankName + " Host Sync", true));
        layout.push_back(std::make_unique<APC>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerRate", bank), 1), bankName + " Rate",
            juce::StringArray { "1/128", "1/64T", "1/64", "1/32T", "1/32",
                "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2T",
                "1/2", "1/1" }, 6));
        layout.push_back(std::make_unique<API>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerStart", bank), 1), bankName + " Start", 1,
            templatefx::sequencer::stepCount - 1, 1));
        layout.push_back(std::make_unique<API>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerEnd", bank), 1), bankName + " End", 2,
            templatefx::sequencer::stepCount, templatefx::sequencer::stepCount));
        layout.push_back(std::make_unique<APB>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerRangeLink", bank), 1),
            bankName + " Range Link", false));
        layout.push_back(std::make_unique<APC>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerDirection", bank), 1), bankName + " Direction",
            juce::StringArray { "Forward", "Bounce", "Reverse", "Played (Legacy)", "Random", "Once" },
            0));
        layout.push_back(std::make_unique<APC>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerDirectionMode", bank), 1), bankName + " Direction Mode",
            juce::StringArray { "Normal", "Env Played", "Env Step", "Played", "Step" }, 0));
        layout.push_back(std::make_unique<APB>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerBipolar", bank), 1), bankName + " Bipolar", false));
        layout.push_back(std::make_unique<APB>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerUnipolarNegative", bank), 1),
            bankName + " Unipolar Negative", false));
        layout.push_back(std::make_unique<APF>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerAttack", bank), 1), bankName + " Attack",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f,
            targetDepthAttributes));
        layout.push_back(std::make_unique<APF>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerRelease", bank), 1), bankName + " Release",
            juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 0.0f,
            targetDepthAttributes));
        layout.push_back(std::make_unique<APF>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerPeak", bank), 1), bankName + " Depth",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f,
            sequencerDepthOffsetAttributes));
        layout.push_back(std::make_unique<APF>(
            juce::ParameterID(templatefx::sequencer::bankId("sequencerMove", bank), 1), bankName + " Offset",
            juce::NormalisableRange<float>(-1.0f, 1.0f, 0.001f), 0.0f,
            sequencerDepthOffsetAttributes));
        for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            layout.push_back(std::make_unique<APF>(
                juce::ParameterID(templatefx::sequencer::stepParameterId(step, bank), 1),
                bankName + " Step " + juce::String(step + 1),
                juce::NormalisableRange<float>(0.0f, 1.0f, 0.0001f), defaultSteps[static_cast<size_t>(step)]));

        juce::StringArray targetNames { "None" };
        for (const auto& target : templatefx::sequencer::targets)
            targetNames.add(target.displayName);
        for (int slot = 0; slot < templatefx::sequencer::targetSlotCount; ++slot)
        {
            layout.push_back(std::make_unique<APC>(
                juce::ParameterID(templatefx::sequencer::targetParameterId(slot, bank), 1),
                bankName + " Target " + juce::String(slot + 1), targetNames, 0,
                juce::AudioParameterChoiceAttributes().withAutomatable(false)));
            layout.push_back(std::make_unique<APB>(
                juce::ParameterID(
                    templatefx::sequencer::targetEnabledParameterId(slot, bank), 1),
                bankName + " Target " + juce::String(slot + 1) + " Enabled", true));
            layout.push_back(std::make_unique<APF>(
                juce::ParameterID(
                    templatefx::sequencer::targetDepthParameterId(slot, bank), 1),
                bankName + " Target " + juce::String(slot + 1) + " Depth",
                juce::NormalisableRange<float>(0.0f, 1.0f, 0.001f), 1.0f,
                targetDepthAttributes));
            layout.push_back(std::make_unique<APF>(
                juce::ParameterID(templatefx::sequencer::targetPhaseParameterId(slot, bank), 1),
                bankName + " Target " + juce::String(slot + 1) + " Phase",
                juce::NormalisableRange<float>(0.0f, 1.0f, 1.0f / 360.0f), 0.0f,
                targetPhaseAttributes));
        }

    }

    layout.push_back(std::make_unique<APF>(
        juce::ParameterID("sequencerGateShortLength", 1),
        "Sequencer Gate Short Length",
        juce::NormalisableRange<float>(0.10f, 0.60f, 0.01f), 0.50f,
        targetDepthAttributes));
    layout.push_back(std::make_unique<APF>(
        juce::ParameterID("sequencerGateLongLength", 1),
        "Sequencer Gate Long Length",
        juce::NormalisableRange<float>(0.65f, 0.95f, 0.01f), 0.90f,
        targetDepthAttributes));
    for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
        layout.push_back(std::make_unique<APC>(
            juce::ParameterID(templatefx::sequencer::gateStepParameterId(step), 1),
            "Sequencer Gate Step " + juce::String(step + 1),
            juce::StringArray { "Off", "Short", "Long", "Rest" },
            static_cast<int>(templatefx::sequencer::GateStepMode::rest)));
    layout.push_back(std::make_unique<APC>(
        juce::ParameterID("sequencerGateMode", 1), "Sequencer Gate Mode",
        juce::StringArray { "Input", "Effect", "Output", "Off" }, 0));

    const auto gateTimeAttributes = juce::AudioParameterFloatAttributes()
        .withLabel("ms")
        .withStringFromValueFunction([](float value, int) { return juce::String(value, 1) + " ms"; })
        .withValueFromStringFunction([](const juce::String& text) { return text.getFloatValue(); });
    for (const auto* id : { "sequencerGateAttack", "sequencerGateRelease" })
        layout.push_back(std::make_unique<APF>(juce::ParameterID(id, 1),
            juce::String(id) == "sequencerGateAttack" ? "Gate Attack" : "Gate Release",
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 2.0f, gateTimeAttributes));

    layout.push_back(std::make_unique<APB>(juce::ParameterID("expEnabled", 1), "Expander Enabled", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("expGate", 1), "Noise Gate Mode", false));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expThreshold", 1), "Expander Threshold",
        juce::NormalisableRange<float>(-60.0f, 0.0f, 0.1f), -40.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expRatio", 1), "Expander Ratio", ratioRange, 2.0f,
        juce::AudioParameterFloatAttributes().withLabel(":1")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expRange", 1), "Expander Range",
        juce::NormalisableRange<float>(0.0f, 80.0f, 0.1f), 60.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expAttack", 1), "Expander Attack", attackRange, 5.0f, ms));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expHold", 1), "Expander Hold",
        juce::NormalisableRange<float>(0.0f, 500.0f, 0.1f), 30.0f, ms));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expRelease", 1), "Expander Release", releaseRange, 100.0f, ms));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expHysteresis", 1), "Expander Hysteresis",
        juce::NormalisableRange<float>(0.0f, 12.0f, 0.1f), 3.0f, db));

    layout.push_back(std::make_unique<APB>(juce::ParameterID("compRms", 1), "Compressor RMS Detection", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("compExternal", 1), "Compressor External Sidechain", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("compAuto", 1), "Compressor Automatic Makeup", false));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compScHP", 1), "Sidechain Highpass",
        juce::NormalisableRange<float>(0.0f, 20000.0f, 1.0f), 0.0f, hz));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compScLP", 1), "Sidechain Lowpass",
        juce::NormalisableRange<float>(20.0f, 20000.0f, 1.0f), 20000.0f, hz));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compLink", 1), "Compressor Stereo Link",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compDrive", 1), "Compressor Drive",
        juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, db));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compPunch", 1), "Compressor Punch",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f, juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("compBlend", 1), "Compressor Blend",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limLink", 1), "Limiter Stereo Link",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f, juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limHold", 1), "Limiter Hold",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 0.0f, ms));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("limAuto", 1), "Limiter Adaptive Release", false));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expScHP", 1), "Expander Sidechain Highpass",
        juce::NormalisableRange<float>(0.0f, 20000.0f, 1.0f), 0.0f, hz));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expScLP", 1), "Expander Sidechain Lowpass",
        juce::NormalisableRange<float>(20.0f, 20000.0f, 1.0f), 20000.0f, hz));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("expExternal", 1), "Expander External Sidechain", false));
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const juce::String bandName(dynamis::bandFullNames[band]);
        layout.push_back(std::make_unique<APB>(juce::ParameterID(dynamis::bandBypassIds[band], 1), bandName + " Bypass", false));
        layout.push_back(std::make_unique<APB>(juce::ParameterID(dynamis::bandSoloIds[band], 1), bandName + " Solo", false));
    }
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        layout.push_back(std::make_unique<APC>(juce::ParameterID(dynamis::bandModeIds[band], 1),
            juce::String(dynamis::bandFullNames[band]) + " Compression Direction",
            juce::StringArray { "Downward", "Upward", "Both" }, 0));
    layout.push_back(std::make_unique<APC>(juce::ParameterID("mbSlope", 1), "Low/Mid Crossover Slope",
        juce::StringArray { "6 dB/oct", "12 dB/oct", "24 dB/oct" }, 0));
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        layout.push_back(std::make_unique<APB>(juce::ParameterID(dynamis::bandRmsIds[band], 1),
            juce::String(dynamis::bandFullNames[band]) + " RMS Detection", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("compAutoRelease", 1),
        "Compressor Automatic Release", false));
    // Follow Low (index 0) preserves every existing preset and automation
    // lane using the previous shared mbSlope parameter.
    layout.push_back(std::make_unique<APC>(juce::ParameterID("mbHighSlope", 1), "Mid/High Crossover Slope",
        juce::StringArray { "Follow Low", "6 dB/oct", "12 dB/oct", "24 dB/oct" }, 0));
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        layout.push_back(std::make_unique<APC>(juce::ParameterID(dynamis::bandLinkIds[band], 1),
            juce::String(dynamis::bandFullNames[band]) + " Stereo Link",
            juce::StringArray { "0%", "25%", "50%", "75%", "100%" }, 4));
    layout.push_back(std::make_unique<APC>(juce::ParameterID("limLookahead", 1), "Limiter Lookahead",
        juce::StringArray { "Off", "1 ms", "2 ms", "5 ms", "10 ms" }, 0));
    layout.push_back(std::make_unique<APC>(juce::ParameterID("limOversampling", 1), "Limiter Oversampling",
        juce::StringArray { "Off", "2x", "4x", "8x" }, 0));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("limTruePeak", 1), "Limiter True Peak", false));
    // Append rather than inserting into the existing six-control band groups.
    // All released parameter and sequencer target indices remain unchanged.
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        layout.push_back(std::make_unique<APF>(juce::ParameterID(dynamis::bandMixIds[band], 1),
            juce::String(dynamis::bandFullNames[band]) + " Mix",
            juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
            juce::AudioParameterFloatAttributes().withLabel("%")
                .withStringFromValueFunction([](float value, int)
                { return juce::String(2.0f * value - 100.0f, 1); })
                .withValueFromStringFunction([](const juce::String& text)
                { return juce::jlimit(0.0f, 100.0f, 50.0f + 0.5f * text.getFloatValue()); })));
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        layout.push_back(std::make_unique<APB>(juce::ParameterID(dynamis::bandAutoReleaseIds[band], 1),
            juce::String(dynamis::bandFullNames[band]) + " Automatic Release", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("expRms", 1), "Expander RMS Detection", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("expAutoRelease", 1), "Expander Automatic Release", false));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("expLink", 1), "Expander Stereo Link",
        juce::NormalisableRange<float>(0.0f, 100.0f, 0.1f), 100.0f,
        juce::AudioParameterFloatAttributes().withLabel("%")));
    layout.push_back(std::make_unique<APC>(juce::ParameterID("expKnee", 1), "Expander Knee",
        juce::StringArray { "Off", "3 dB", "6 dB", "12 dB" }, 0));
    juce::StringArray orderNames;
    for (const auto* name : dynamis::fxOrderNames) orderNames.add(name);
    layout.push_back(std::make_unique<APC>(juce::ParameterID("fxOrder", 1), "FX Processing Order",
        orderNames, 0, juce::AudioParameterChoiceAttributes().withAutomatable(false)));
    layout.push_back(std::make_unique<APF>(juce::ParameterID("limKnee", 1), "Limiter Knee",
        juce::NormalisableRange<float>(0.0f, 24.0f, 0.1f), 0.0f, db));
    for (const auto* id : { "limReleaseShape", "limTransientShape" })
        layout.push_back(std::make_unique<APF>(juce::ParameterID(id, 1),
            juce::String(id) == "limReleaseShape" ? "Limiter Release Shape" : "Limiter Transient Shape",
            juce::NormalisableRange<float>(-100.0f, 100.0f, 0.1f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel("%")));
    // Append the new choice; existing host parameter order/IDs are untouched.
    layout.push_back(std::make_unique<APC>(juce::ParameterID("compMode", 1), "Compressor Direction",
        juce::StringArray { "Downward", "Upward", "Both" }, 0));
    // Envelope follower is independent of the three sequencer banks and Gate.
    const auto envFloat = [&](const char* id, const char* name, float lo, float hi, float interval, float def,
                              const char* unit, int decimals, bool skew)
    {
        auto range = juce::NormalisableRange<float>(lo, hi, interval);
        if (skew) range.setSkewForCentre(std::sqrt(lo * hi));
        const juce::String suffix(unit);
        auto attrs = juce::AudioParameterFloatAttributes().withLabel(suffix)
            .withStringFromValueFunction([suffix, decimals](float v, int) { return juce::String(v, v==0.0f?0:decimals) + suffix; })
            .withValueFromStringFunction([](const juce::String& text) { return text.getFloatValue(); });
        layout.push_back(std::make_unique<APF>(juce::ParameterID(id, 1), name, range, def, attrs));
    };
    envFloat("envSensitivity", "Envelope Sensitivity", -24, 24, 0.1f, 0, " dB", 1, false);
    envFloat("envAttack", "Envelope Attack", 1, 500, 0.1f, 10, " ms", 1, true);
    envFloat("envRelease", "Envelope Release", 1, 2000, 0.1f, 80, " ms", 1, true);
    envFloat("envHP", "Envelope Detection HP", 20, 20000, 1, 20, " Hz", 0, true);
    envFloat("envLP", "Envelope Detection LP", 20, 20000, 1, 20000, " Hz", 0, true);
    envFloat("envDepth", "Envelope Depth", -100, 100, 0.1f, 100, "%", 1, false);
    layout.push_back(std::make_unique<APB>(juce::ParameterID("envEnabled", 1), "Envelope On", false));
    layout.push_back(std::make_unique<APB>(juce::ParameterID("envExternal", 1), "Envelope External", false));
    juce::StringArray envTargetNames { "None" };
    for (int choice = 1; choice <= static_cast<int>(templatefx::sequencer::targets.size()); ++choice)
        envTargetNames.add(templatefx::sequencer::targetName(choice));
    for (int slot = 0; slot < templatefx::envelope::slotCount; ++slot)
    {
        using namespace templatefx::sequencer;
        layout.push_back(std::make_unique<APC>(juce::ParameterID(envTargetId(slot), 1),
            "Envelope Target " + juce::String(slot+1), envTargetNames, 0,
            juce::AudioParameterChoiceAttributes().withAutomatable(false)));
        layout.push_back(std::make_unique<APB>(juce::ParameterID(envTargetEnabledId(slot), 1),
            "Envelope Target " + juce::String(slot+1) + " Enabled", true));
        layout.push_back(std::make_unique<APF>(juce::ParameterID(envTargetDepthId(slot), 1),
            "Envelope Target " + juce::String(slot+1) + " Depth",
            juce::NormalisableRange<float>(0, 1, 0.0005f), 1.0f,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction([](float v, int) { return juce::String(v*200.0f-100.0f, v==0.5f?0:1)+"%"; })
                .withValueFromStringFunction([](const juce::String& v) { return (v.getFloatValue()+100.0f)/200.0f; })));
    }
    layout.push_back(std::make_unique<APB>(juce::ParameterID("limThresholdCeilingLink", 1), "Link Limiter Threshold and Ceiling", false));
    for (const auto* id : {"compScHPSlope", "compScLPSlope", "expScHPSlope", "expScLPSlope"})
        layout.push_back(std::make_unique<APC>(juce::ParameterID(id, 1), juce::String(id).startsWith("comp") ?
            (juce::String(id).contains("HP") ? "Compressor SC Highpass Slope" : "Compressor SC Lowpass Slope") :
            (juce::String(id).contains("HP") ? "Expander SC Highpass Slope" : "Expander SC Lowpass Slope"),
            juce::StringArray {"6 dB", "12 dB", "24 dB", "48 dB", "72 dB"}, 0));
    for (const auto* id : {"mbUpDepth", "mbDownDepth"})
        layout.push_back(std::make_unique<APF>(juce::ParameterID(id,1),
            juce::String(id)=="mbUpDepth" ? "Multiband Upward Strength" : "Multiband Downward Strength",
            juce::NormalisableRange<float>(0.0f,100.0f,0.1f),100.0f,juce::AudioParameterFloatAttributes().withLabel("%")));
    return { layout.begin(), layout.end() };
}

void DynamisAudioProcessor::bindParameterPointers()
{
    const auto bind = [this](const juce::String& id)
    {
        auto* value = parameters.getRawParameterValue(id);
        jassert(value != nullptr);
        return value;
    };
    raw.threshold = bind("threshold");
    raw.ratio = bind("ratio");
    raw.knee = bind("knee");
    raw.compAttack = bind("compAttack");
    raw.compRelease = bind("compRelease");
    raw.makeup = bind("makeup");
    raw.compEnabled = bind("compEnabled");
    raw.compMode = bind("compMode");
    raw.compRms = bind("compRms");
    raw.compExternal = bind("compExternal");
    raw.compAuto = bind("compAuto");
    raw.compAutoRelease = bind("compAutoRelease");
    raw.compScHP = bind("compScHP");
    raw.compScHPSlope = bind("compScHPSlope");
    raw.compScLP = bind("compScLP");
    raw.compScLPSlope = bind("compScLPSlope");
    raw.compLink = bind("compLink");
    raw.compDrive = bind("compDrive");
    raw.compPunch = bind("compPunch");
    raw.compBlend = bind("compBlend");
    raw.expEnabled = bind("expEnabled");
    raw.expGate = bind("expGate");
    raw.expScHP = bind("expScHP");
    raw.expScHPSlope = bind("expScHPSlope");
    raw.expScLP = bind("expScLP");
    raw.expScLPSlope = bind("expScLPSlope");
    raw.expExternal = bind("expExternal");
    raw.expRms = bind("expRms");
    raw.expAutoRelease = bind("expAutoRelease");
    raw.expLink = bind("expLink");
    raw.expKnee = bind("expKnee");
    const char* expIds[] = { "expThreshold", "expRatio", "expRange", "expAttack", "expHold", "expRelease", "expHysteresis" };
    for (size_t i = 0; i < raw.expParams.size(); ++i) raw.expParams[i] = bind(expIds[i]);
    raw.mbEnabled = bind("mbEnabled");
    raw.mbUpDepth = bind("mbUpDepth");
    raw.mbDownDepth = bind("mbDownDepth");
    raw.mbLowCross = bind("mbLowCross");
    raw.mbHighCross = bind("mbHighCross");
    raw.mbSlope = bind("mbSlope");
    raw.mbHighSlope = bind("mbHighSlope");
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        for (size_t control = 0; control < dynamis::bandControls; ++control)
            raw.mbBands[band][control] = bind(dynamis::bandIds[band][control]);
        raw.mbBypass[band] = bind(dynamis::bandBypassIds[band]);
        raw.mbSolo[band] = bind(dynamis::bandSoloIds[band]);
        raw.mbModes[band] = bind(dynamis::bandModeIds[band]);
        raw.mbRms[band] = bind(dynamis::bandRmsIds[band]);
        raw.mbLink[band] = bind(dynamis::bandLinkIds[band]);
        raw.mbMix[band] = bind(dynamis::bandMixIds[band]);
        raw.mbAutoRelease[band] = bind(dynamis::bandAutoReleaseIds[band]);
    }
    raw.limEnabled = bind("limEnabled");
    raw.limThreshold = bind("limThreshold");
    raw.limCeiling = bind("limCeiling");
    raw.limRelease = bind("limRelease");
    raw.limLink = bind("limLink");
    raw.limHold = bind("limHold");
    raw.limAuto = bind("limAuto");
    raw.limLookahead = bind("limLookahead");
    raw.limOversampling = bind("limOversampling");
    raw.limTruePeak = bind("limTruePeak");
    raw.limKnee = bind("limKnee");
    raw.limReleaseShape = bind("limReleaseShape");
    raw.limTransientShape = bind("limTransientShape");
    raw.fxOrder = bind("fxOrder");
    raw.mix = bind(ParameterIds::mix);
    raw.output = bind(ParameterIds::output);
    raw.bypass = bind(ParameterIds::bypass);
    masterSequencerEnabled = bind("sequencerMasterEnabled");
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        auto& bankRaw = bank == 0 ? raw : extraBanks[static_cast<size_t>(bank - 1)];
        bankRaw.sequencerEnabled = bind(templatefx::sequencer::bankId("sequencerEnabled", bank));
        bankRaw.sequencerHostSync = bind(templatefx::sequencer::bankId("sequencerHostSync", bank));
        bankRaw.sequencerRate = bind(templatefx::sequencer::bankId("sequencerRate", bank));
        bankRaw.sequencerStart = bind(templatefx::sequencer::bankId("sequencerStart", bank));
        bankRaw.sequencerEnd = bind(templatefx::sequencer::bankId("sequencerEnd", bank));
        bankRaw.sequencerDirection = bind(templatefx::sequencer::bankId("sequencerDirection", bank));
        bankRaw.sequencerDirectionMode = bind(templatefx::sequencer::bankId("sequencerDirectionMode", bank));
        bankRaw.sequencerBipolar = bind(templatefx::sequencer::bankId("sequencerBipolar", bank));
        bankRaw.sequencerUnipolarNegative = bind(templatefx::sequencer::bankId("sequencerUnipolarNegative", bank));
        bankRaw.sequencerAttack = bind(templatefx::sequencer::bankId("sequencerAttack", bank));
        bankRaw.sequencerRelease = bind(templatefx::sequencer::bankId("sequencerRelease", bank));
        bankRaw.sequencerPeak = bind(templatefx::sequencer::bankId("sequencerPeak", bank));
        bankRaw.sequencerMove = bind(templatefx::sequencer::bankId("sequencerMove", bank));
        for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
        {
            const auto index = static_cast<size_t>(step);
            bankRaw.sequencerSteps[index] = bind(
                templatefx::sequencer::stepParameterId(step, bank));
        }
        for (int slot = 0; slot < templatefx::sequencer::targetSlotCount; ++slot)
        {
            const auto index = static_cast<size_t>(slot);
            bankRaw.sequencerTargets[index] = bind(
                templatefx::sequencer::targetParameterId(slot, bank));
            bankRaw.sequencerTargetEnabled[index] = bind(
                templatefx::sequencer::targetEnabledParameterId(slot, bank));
            bankRaw.sequencerTargetDepth[index] = bind(
                templatefx::sequencer::targetDepthParameterId(slot, bank));
            bankRaw.sequencerTargetPhase[index] = bind(templatefx::sequencer::targetPhaseParameterId(slot, bank));
        }
    }
    raw.sequencerGateShortLength = bind("sequencerGateShortLength");
    raw.sequencerGateLongLength = bind("sequencerGateLongLength");
    raw.sequencerGateAttack = bind("sequencerGateAttack");
    raw.sequencerGateRelease = bind("sequencerGateRelease");
    raw.sequencerGateMode = bind("sequencerGateMode");
    for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
        raw.sequencerGateSteps[static_cast<size_t>(step)] = bind(templatefx::sequencer::gateStepParameterId(step));
    const std::array<const char*, 8> envIds { "envSensitivity","envAttack","envRelease","envHP","envLP","envDepth","envEnabled","envExternal" };
    for (size_t i=0; i<envIds.size(); ++i) envControls[i] = bind(envIds[i]);
    for (int i=0; i<templatefx::envelope::slotCount; ++i)
    {
        envChoices[static_cast<size_t>(i)] = bind(templatefx::sequencer::envTargetId(i));
        envDepths[static_cast<size_t>(i)] = bind(templatefx::sequencer::envTargetDepthId(i));
        envEnabledSlots[static_cast<size_t>(i)] = bind(templatefx::sequencer::envTargetEnabledId(i));
    }
    for (size_t target = 0; target < templatefx::sequencer::targets.size(); ++target)
    {
        const auto& info = templatefx::sequencer::targets[target];
        auto* parameter = parameters.getParameter(info.parameterId);
        sequencerTargetParameters[target] = parameter;
        using Response = templatefx::sequencer::TargetResponse;
        const bool mirrored = info.response == Response::mirrored ||
            (info.response == Response::automatic &&
                (dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr ||
                 dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr));
        // Cache the legal number of states once, outside the audio callback.
        // Explicit float-backed radio selectors have a linear integer range.
        if (mirrored && parameter != nullptr)
        {
            if (dynamic_cast<juce::AudioParameterBool*>(parameter) != nullptr)
                sequencerSelectorChoiceCounts[target] = 2;
            else if (dynamic_cast<juce::AudioParameterChoice*>(parameter) != nullptr)
                sequencerSelectorChoiceCounts[target] = parameter->getNumSteps();
            else
            {
                const auto& range = parameter->getNormalisableRange();
                sequencerSelectorChoiceCounts[target] = range.interval > 0.0f
                    ? juce::jmax(1, juce::roundToInt((range.end-range.start)/range.interval)+1) : 0;
            }
        }
    }
}

float DynamisAudioProcessor::load(const std::atomic<float>* value) noexcept
{
    const float loaded = value != nullptr
        ? value->load(std::memory_order_relaxed) : 0.0f;
    return std::isfinite(loaded) ? loaded : 0.0f;
}

templatefx::sequencer::TargetLayout DynamisAudioProcessor::sequencerTargetLayout() const noexcept
{
    templatefx::sequencer::TargetLayout layout;
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        const auto& bankRaw = bankPointers(bank);
        for (size_t slot = 0; slot < bankRaw.sequencerTargets.size(); ++slot)
            layout.choices[static_cast<size_t>(bank)][slot] = juce::roundToInt(load(bankRaw.sequencerTargets[slot]));
    }
    return layout;
}

bool DynamisAudioProcessor::validateSequencerTargetState(const juce::ValueTree& state)
{
    using namespace templatefx::sequencer;
    TargetLayout layout;
    for (int bank = 0; bank < bankCount; ++bank)
        for (int slot = 0; slot < targetSlotCount; ++slot)
        {
            const auto id = targetParameterId(slot, bank);
            int matches = 0;
            for (int i = 0; i < state.getNumChildren(); ++i)
            {
                const auto child = state.getChild(i);
                if (child.getProperty("id").toString() != id) continue;
                if (++matches != 1 || !child.hasProperty("value")) return false;
                const auto valueText = child.getProperty("value").toString();
                const auto* begin = valueText.toRawUTF8();
                const auto* end = begin + valueText.getNumBytesAsUTF8();
                double value = 0.0;
                const auto parsed = std::from_chars(begin, end, value);
                if (parsed.ec != std::errc{} || parsed.ptr != end || !std::isfinite(value) || value < 0.0
                    || value > static_cast<double>(targets.size()) || std::floor(value) != value) return false;
                layout.choices[static_cast<size_t>(bank)][static_cast<size_t>(slot)] = static_cast<int>(value);
            }
            if (matches != 1) return false;
        }
    if (!layout.valid()) return false;
    std::array<bool, targets.size()+1> envOwned {};
    for (int slot=0; slot<templatefx::envelope::slotCount; ++slot)
    {
        int matches=0;
        for (int i=0; i<state.getNumChildren(); ++i)
        {
            const auto field=state.getChild(i);
            if (field.getProperty("id").toString()!=envTargetId(slot)) continue;
            double value=0;
            if (++matches != 1 || !dca::presetState::number(field.getProperty("value"), value)
                || value<0 || value>static_cast<double>(targets.size()) || std::floor(value)!=value) return false;
            const int choice=static_cast<int>(value);
            if (choice!=0 && (!isEnvelopeDestination(choice) || envOwned[static_cast<size_t>(choice)])) return false;
            envOwned[static_cast<size_t>(choice)]=true;
        }
        if (matches != 1) return false;
    }
    return true;
}

int DynamisAudioProcessor::assignedSequencerBank(int targetChoice) const noexcept
{
    if (!templatefx::sequencer::TargetLayout::validChoice(targetChoice)) return -1;
    // Label colour follows ownership, not enabled state.
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
        for (auto* choice : bankPointers(bank).sequencerTargets)
            if (juce::roundToInt(load(choice)) == targetChoice) return bank;
    return -1;
}

dca::targetOwnership::DropPlan DynamisAudioProcessor::planSequencerTargetDrop(int choice, int bank) const noexcept
{
    return sequencerTargetLayout().plan(choice, bank);
}

void DynamisAudioProcessor::setSequencerTargetValue(const juce::String& id, float value)
{
    if (auto* parameter = parameters.getParameter(id))
    {
        const auto normalised = parameter->convertTo0to1(value);
        if (parameter->getValue() == normalised) return;
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(normalised);
        parameter->endChangeGesture();
    }
}

bool DynamisAudioProcessor::commitSequencerTargetDrop(int choice, int bank, dca::targetOwnership::Location expectedOwner)
{
    using namespace templatefx::sequencer;
    using dca::targetOwnership::DropKind;
    {
        const juce::ScopedLock lock(midiStateLock);
        // Recheck ownership and capacity after the asynchronous confirmation.
        const auto plan = sequencerTargetLayout().plan(choice, bank);
        if (!(plan.source == expectedOwner)) return false;
        if (plan.kind == DropKind::unchanged) return true;
        if (plan.kind != DropKind::add && plan.kind != DropKind::move) return false;
        const int slot = plan.destination.slot;
        if (plan.kind == DropKind::move)
        {
            const auto& source = bankPointers(plan.source.bank);
            const auto index = static_cast<size_t>(plan.source.slot);
            const auto depth = load(source.sequencerTargetDepth[index]);
            const auto phase = load(source.sequencerTargetPhase[index]);
            const auto enabled = load(source.sequencerTargetEnabled[index]);
            // Clear source before publishing destination; no duplicate exists during the edit.
            setSequencerTargetValue(targetParameterId(plan.source.slot, plan.source.bank), 0.0f);
            setSequencerTargetValue(targetDepthParameterId(slot, bank), depth);
            setSequencerTargetValue(targetPhaseParameterId(slot, bank), phase);
            setSequencerTargetValue(targetEnabledParameterId(slot, bank), enabled);
        }
        else
        {
            // A newly assigned target starts at full depth; only a Move
            // carries the previous target's customised depth and phase.
            setSequencerTargetValue(targetDepthParameterId(slot, bank), 1.0f);
            setSequencerTargetValue(targetPhaseParameterId(slot, bank), 0.0f);
            setSequencerTargetValue(targetEnabledParameterId(slot, bank), 1.0f);
        }
        setSequencerTargetValue(targetParameterId(slot, bank), static_cast<float>(choice));
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    return true;
}

void DynamisAudioProcessor::removeSequencerTarget(int bank, int slot)
{
    using namespace templatefx::sequencer;
    if (!juce::isPositiveAndBelow(bank, bankCount) || !juce::isPositiveAndBelow(slot, targetSlotCount)) return;
    {
        const juce::ScopedLock lock(midiStateLock);
        setSequencerTargetValue(targetParameterId(slot, bank), 0.0f);
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
}

void DynamisAudioProcessor::randomiseSequencerTargets(int bank)
{
    using namespace templatefx::sequencer;
    if (!juce::isPositiveAndBelow(bank, bankCount)) return;
    {
        const juce::ScopedLock lock(midiStateLock);
        const auto layout = sequencerTargetLayout();
        if (!layout.valid()) return;
        juce::Random random;
        const auto replacement = layout.randomBank(bank, [&random](int count) { return random.nextInt(count); });
        // Clear the whole edited bank before reassigning, so slot permutations cannot duplicate targets.
        for (int slot = 0; slot < targetSlotCount; ++slot)
            setSequencerTargetValue(targetParameterId(slot, bank), 0.0f);
        for (int slot = 0; slot < targetSlotCount; ++slot)
        {
            setSequencerTargetValue(targetEnabledParameterId(slot, bank), random.nextBool() ? 1.0f : 0.0f);
            setSequencerTargetValue(targetDepthParameterId(slot, bank), random.nextFloat());
            setSequencerTargetValue(targetParameterId(slot, bank), static_cast<float>(replacement[static_cast<size_t>(slot)]));
        }
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
}

DynamisAudioProcessor::TargetHighlights DynamisAudioProcessor::getTargetHighlights() const noexcept
{
    using namespace templatefx::sequencer;
    TargetHighlights result;
    result.sequencerOwners = sequencerTargetLayout().owners();
    for (auto* target : envChoices)
    {
        const auto choice = juce::roundToInt(load(target));
        if (isEnvelopeDestination(choice))
            result.envelopeOwners[static_cast<size_t>(canonicalTargetChoice(choice))] = true;
    }
    return result;
}

bool DynamisAudioProcessor::isEnvelopeTargetAssigned(int choice) const noexcept
{
    using namespace templatefx::sequencer;
    if (!isEnvelopeDestination(choice)) return false;
    const int canonical=canonicalTargetChoice(choice);
    for (auto* target : envChoices)
        if (canonicalTargetChoice(juce::roundToInt(load(target)))==canonical) return true;
    return false;
}

bool DynamisAudioProcessor::addEnvelopeTarget(int choice)
{
    using namespace templatefx::sequencer;
    const juce::ScopedLock lock(midiStateLock);
    if (!isEnvelopeDestination(choice) || isEnvelopeTargetAssigned(choice)) return false;
    for (int slot=0;slot<templatefx::envelope::slotCount;++slot)
        if (load(envChoices[static_cast<size_t>(slot)])==0)
        {
            setSequencerTargetValue(envTargetDepthId(slot),1);
            setSequencerTargetValue(envTargetEnabledId(slot),1);
            setSequencerTargetValue(envTargetId(slot),static_cast<float>(choice));
            updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
            return true;
        }
    return false;
}

void DynamisAudioProcessor::removeEnvelopeTarget(int slot)
{
    if (slot<0 || slot>=templatefx::envelope::slotCount) return;
    {
        const juce::ScopedLock lock(midiStateLock);
        setSequencerTargetValue(templatefx::sequencer::envTargetId(slot),0);
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
}

std::array<std::uint32_t, templatefx::envelope::historySize> DynamisAudioProcessor::envelopeDisplay() const noexcept
{
    std::array<std::uint32_t, templatefx::envelope::historySize> result {};
    if (!isEnvelopeEffective()) return result;
    auto write=envHistoryWrite.load(std::memory_order_acquire);
    for (size_t i=0;i<result.size();++i)
        result[i]=envHistory[(write+i)%result.size()].load(std::memory_order_relaxed);
    return result;
}

bool DynamisAudioProcessor::isSequencerTargetAssigned(int targetChoice) const noexcept
{ return assignedSequencerBank(targetChoice) >= 0; }
float DynamisAudioProcessor::applySequencerFrames(int targetChoice, float baseValue,
    const std::array<templatefx::sequencer::ModulationFrame, templatefx::sequencer::bankCount>& frames) const noexcept
{
    if (targetChoice <= 0 || targetChoice > static_cast<int>(sequencerTargetParameters.size())) return baseValue;
    auto* parameter = sequencerTargetParameters[static_cast<size_t>(targetChoice - 1)];
    if (parameter == nullptr) return baseValue;
    const int frameChoice = templatefx::sequencer::canonicalTargetChoice(targetChoice);
    bool assigned = false;
    for (const auto& frame : frames) assigned = assigned || frame[static_cast<size_t>(frameChoice)].assigned;
    auto& animated = sequencerAnimatedNormalised[static_cast<size_t>(targetChoice - 1)];
    const float envAmount = envAmounts[static_cast<size_t>(frameChoice)];
    const bool envAssigned = envAmount != 0.0f;
    if (!assigned && !envAssigned) { animated.store(-1.0f, std::memory_order_relaxed); return baseValue; }
    const float base = juce::jlimit(0.0f, 1.0f, parameter->convertTo0to1(baseValue));
    const int selectorChoiceCount = sequencerSelectorChoiceCounts[static_cast<size_t>(targetChoice - 1)];
    float value = targetChoice == templatefx::sequencer::bypassTargetChoice
        ? templatefx::sequencer::combineBypassAsPower(base, frames)
        : templatefx::sequencer::combineModulation(base, frames, frameChoice, selectorChoiceCount);
    if (targetChoice >= templatefx::sequencer::mbFirstPowerTargetChoice && targetChoice < templatefx::sequencer::mbFirstPowerTargetChoice + 3)
        value = 1.0f - templatefx::sequencer::combineModulation(1.0f - base, frames, frameChoice, 2);
    if (envAssigned)
    {
        if (selectorChoiceCount == 0)
            value = templatefx::envelope::modulate(value,envBlockLevel,envAmount);
        else if (std::abs(envAmount)>=0.5f)
        {
            const bool on=(envBlockLevel>=0.5f)==(envAmount>0.0f);
            const bool invertedPower = targetChoice == templatefx::sequencer::bypassTargetChoice
                || (targetChoice >= templatefx::sequencer::mbFirstPowerTargetChoice
                    && targetChoice < templatefx::sequencer::mbFirstPowerTargetChoice + 3);
            value = (on != invertedPower) ? 1.0f : 0.0f;
        }
    }
    const float actual = parameter->convertFrom0to1(value);
    animated.store(selectorChoiceCount > 0 ? parameter->convertTo0to1(actual) : value, std::memory_order_relaxed);
    return actual;
}
std::optional<float> DynamisAudioProcessor::getSequencerAnimatedNormalised(const juce::String& parameterId) const noexcept
{
    return getSequencerAnimatedNormalised(templatefx::sequencer::targetChoiceForParameter(parameterId));
}

std::optional<float> DynamisAudioProcessor::getSequencerAnimatedNormalised(int choice) const noexcept
{
    if (choice <= 0 || choice > static_cast<int>(sequencerAnimatedNormalised.size())) return std::nullopt;
    // Most controls are not modulated. Avoid ownership scans for those
    // whose audio-thread animation snapshot is already inactive.
    const float value = sequencerAnimatedNormalised[static_cast<size_t>(choice - 1)].load(std::memory_order_relaxed);
    if (!std::isfinite(value) || value < 0.0f) return std::nullopt;
    if ((!(load(masterSequencerEnabled) >= 0.5f && isSequencerTargetAssigned(choice))
            && !(isEnvelopeEffective() && isEnvelopeTargetAssigned(choice)))
        || lastCallbackWasBypassed.load(std::memory_order_relaxed)) return std::nullopt;
    const auto lastCallback = lastProcessBlockMs.load(std::memory_order_relaxed);
    if (lastCallback == 0 || juce::Time::getMillisecondCounter() - lastCallback > 250u) return std::nullopt;
    return juce::jlimit(0.0f, 1.0f, value);
}

bool DynamisAudioProcessor::isBusesLayoutSupported(
    const BusesLayout& layouts) const
{
    const auto input = layouts.getMainInputChannelSet();
    const auto output = layouts.getMainOutputChannelSet();
    const auto sidechain = layouts.inputBuses.size() > 1
        ? layouts.getChannelSet(true, 1) : juce::AudioChannelSet::disabled();
    return input == output
        && (output == juce::AudioChannelSet::mono()
            || output == juce::AudioChannelSet::stereo())
        && (sidechain.isDisabled() || sidechain == juce::AudioChannelSet::mono()
            || sidechain == juce::AudioChannelSet::stereo());
}

void DynamisAudioProcessor::resetEnvelopeState() noexcept
{
    envDetector.reset();
    envTriggerEdges.reset();
    envCoefficientSettings.fill(-1000.0f);
    envAmounts.fill(0);
    envBlockLevel=0;
    envWasActive=false;
    envEffective.store(false,std::memory_order_relaxed);
    envExternalSelected.store(load(envControls[7])>=0.5f,std::memory_order_relaxed);
    envHistoryCounter=0;
    envDetectedPeak=0;
    for(auto& cell:envHistory) cell.store(0,std::memory_order_relaxed);
    envHistoryWrite.store(0,std::memory_order_release);
}

void DynamisAudioProcessor::updateLimiterLatency()
{
    const int wanted = dynamis::lookaheadSamples(juce::roundToInt(load(raw.limLookahead)), currentSampleRate);
    limiter.setQuality(wanted, juce::roundToInt(load(raw.limOversampling)), load(raw.limTruePeak) >= 0.5f);
    const int latency = limiter.latency();
    if (getLatencySamples() != latency)
    {
        setLatencySamples(latency);
        waveformHistory.reset();
    }
}

void DynamisAudioProcessor::prepareToPlay(double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused(samplesPerBlock);
    currentSampleRate = juce::jmax(1.0, sampleRate);
    setSidechainAudition(dynamis::AuditionSource::off);
    sidechainAudition.prepare(currentSampleRate);
    deltaMonitor.prepare(currentSampleRate);
    limiterMatch.prepare(currentSampleRate);
    masteringStats.prepare(currentSampleRate);
    statsWasActive = false;
    publishMasteringStats();
    fxOrderTransition.prepare(currentSampleRate, juce::roundToInt(load(raw.fxOrder)));
    sidechainMonitorTail = 0;
    compAwake = expAwake = mbAwake = false;
    resetMeterHolds();
    compressorCharacter.prepare(currentSampleRate);
    compressor.reset();
    compressorCharacter.reset();
    expander.reset();
    limiter.reset();
    multiband.reset();
    for (auto& value : displayedBandAdjustment) value.store(0.0f, std::memory_order_relaxed);
    waveformHistory.prepare(currentSampleRate);
    limiter.prepare(currentSampleRate);
    updateLimiterLatency();
    waveformWasRequested = false;
    displayedLimiterCeiling.store(dynamis::fromDb(load(raw.limCeiling)), std::memory_order_relaxed);
    for (auto& reduction : displayedReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (auto& value : displayedExpanderReduction) value.store(0.0f, std::memory_order_relaxed);
    for (auto& reduction : displayedLimiterReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        displayedInputPeak[ch].store(0.0f, std::memory_order_relaxed);
        displayedOutputPeak[ch].store(0.0f, std::memory_order_relaxed);
    }
    const auto resetSmoother = [this](LinearSmoother& smoother, float value)
    {
        smoother.reset(currentSampleRate, smoothingSeconds);
        smoother.setCurrentAndTargetValue(value);
    };
    resetSmoother(mixValue,
        juce::jlimit(0.0f, 1.0f, load(raw.mix) * 0.01f));
    resetSmoother(outputGainValue,
        juce::Decibels::decibelsToGain(load(raw.output)));
    resetSmoother(bypassValue, load(raw.bypass) >= 0.5f ? 1.0f : 0.0f);
    const float automaticDb = load(raw.compAuto) >= 0.5f && juce::roundToInt(load(raw.compMode)) != 1
        ? dynamis::automaticMakeupDb(load(raw.threshold), load(raw.ratio), load(raw.knee)) : 0.0f;
    resetSmoother(makeupGain, dynamis::fromDb(juce::jmin(24.0f, load(raw.makeup) + automaticDb)));
    resetSmoother(sidechainBlend, load(raw.compExternal) >= 0.5f && externalSidechainAvailable() ? 1.0f : 0.0f);
    resetSmoother(expSidechainBlend, load(raw.expExternal) >= 0.5f && externalSidechainAvailable() ? 1.0f : 0.0f);
    resetSmoother(multibandBlend, load(raw.mbEnabled) >= 0.5f ? 1.0f : 0.0f);
    resetSmoother(expanderBlend, load(raw.expEnabled) >= 0.5f ? 1.0f : 0.0f);
    resetSmoother(compressorBlend, load(raw.compEnabled) >= 0.5f ? 1.0f : 0.0f);
    resetSmoother(characterDrive, load(raw.compDrive));
    resetSmoother(characterPunch, load(raw.compPunch) * 0.01f);
    resetSmoother(localCompBlend, load(raw.compBlend) * 0.01f);
    resetSmoother(limiterBlend, load(raw.limEnabled) >= 0.5f ? 1.0f : 0.0f);
    resetSmoother(limiterLink, load(raw.limLink) * 0.01f);
    resetSmoother(limiterAuto, load(raw.limAuto) >= 0.5f ? 1.0f : 0.0f);
    resetSmoother(limiterDrive, dynamis::fromDb(load(raw.limCeiling) - load(raw.limThreshold)));
    resetEnvelopeState();
    bankClocks = {};
    midiPhrases.reset();
    envTriggerEdges.reset();
    previousFrames = {};
    sequencerDisplaySteps.store(0, std::memory_order_relaxed);
    sequencerGateEnvelopes.reset();
}

void DynamisAudioProcessor::releaseResources()
{
    resetEnvelopeState();
    midiPhrases.reset();
    bankClocks = {};
    setSidechainAudition(dynamis::AuditionSource::off);
    sidechainAudition.reset();
    deltaMonitor.reset();
    limiterMatch.reset();
    sidechainMonitorTail = 0;
    compAwake = expAwake = mbAwake = false;
    resetMeterHolds();
    compressor.reset();
    compressorCharacter.reset();
    expander.reset();
    limiter.reset();
    multiband.reset();
    for (auto& value : displayedBandAdjustment) value.store(0.0f, std::memory_order_relaxed);
    waveformHistory.reset();
    waveformWasRequested = false;
    for (auto& reduction : displayedReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (auto& value : displayedExpanderReduction) value.store(0.0f, std::memory_order_relaxed);
    for (auto& reduction : displayedLimiterReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        displayedInputPeak[ch].store(0.0f, std::memory_order_relaxed);
        displayedOutputPeak[ch].store(0.0f, std::memory_order_relaxed);
    }
    sequencerDisplaySteps.store(0, std::memory_order_relaxed);
}

float DynamisAudioProcessor::sanitiseSample(float sample, float limit) noexcept
{
    if (! std::isfinite(sample))
        return 0.0f;
    return juce::jlimit(-limit, limit, sample);
}

DynamisAudioProcessor::StereoPeak DynamisAudioProcessor::bufferPeaks(const juce::AudioBuffer<float>& buffer) noexcept
{
    const int samples = buffer.getNumSamples();
    if (samples <= 0 || buffer.getNumChannels() <= 0) return {};
    const float left = buffer.getMagnitude(0, 0, samples);
    return { left, buffer.getNumChannels() > 1 ? buffer.getMagnitude(1, 0, samples) : left };
}

void DynamisAudioProcessor::resetReductionHolds() noexcept
{
    for (auto& marker : expanderHolds) marker.reset();
    for (auto& marker : compressorHolds) marker.reset();
    for (auto& marker : compressorBoostHolds) marker.reset();
    for (auto& marker : limiterHolds) marker.reset();
    for (auto& marker : bandHolds) marker.reset();
    for (auto& marker : bandBoostHolds) marker.reset();
}

void DynamisAudioProcessor::resetMeterHolds() noexcept
{
    resetReductionHolds();
    for (auto& marker : inputHolds) marker.reset();
    for (auto& marker : outputHolds) marker.reset();
}

void DynamisAudioProcessor::updatePeakMeters(StereoPeak inPeak, StereoPeak outPeak, int samples) noexcept
{
    const float decay = dynamis::peakMeterDecay(samples, currentSampleRate);
    for (size_t ch = 0; ch < 2; ++ch)
    {
        inputHolds[ch].advance(dynamis::signalMeterDb(inPeak[ch]), samples, currentSampleRate);
        outputHolds[ch].advance(dynamis::signalMeterDb(outPeak[ch]), samples, currentSampleRate);
        displayedInputPeak[ch].store(dynamis::peakMeterEnvelope(
            displayedInputPeak[ch].load(std::memory_order_relaxed), inPeak[ch], decay), std::memory_order_relaxed);
        displayedOutputPeak[ch].store(dynamis::peakMeterEnvelope(
            displayedOutputPeak[ch].load(std::memory_order_relaxed), outPeak[ch], decay), std::memory_order_relaxed);
    }
}

void DynamisAudioProcessor::processBlockBypassed(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    lastProcessBlockMs.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    lastCallbackWasBypassed.store(true, std::memory_order_relaxed);
    midiPhrases.reset(); envTriggerEdges.reset(); bankClocks = {}; previousFrames = {};
    sequencerDisplaySteps.store(0, std::memory_order_relaxed);
    if (envWasActive) resetEnvelopeState();
    setSidechainAudition(dynamis::AuditionSource::off);
    sidechainAudition.reset();
    deltaMonitor.reset();
    limiterMatch.reset();
    sidechainMonitorTail = 0;
    fxOrderTransition.reset(juce::roundToInt(load(raw.fxOrder)));
    resetReductionHolds();
    captureMidiCC(midi);
    if (compAwake) { compressor.reset(); compressorCharacter.reset(); compAwake = false; }
    if (expAwake) { expander.reset(); expAwake = false; }
    if (mbAwake) { multiband.reset(); mbAwake = false; }
    for (auto& value : displayedBandAdjustment) value.store(0.0f, std::memory_order_relaxed);
    for (auto& reduction : displayedReduction) reduction.store(0.0f, std::memory_order_relaxed);
    for (auto& value : displayedExpanderReduction) value.store(0.0f, std::memory_order_relaxed);
    for (auto& reduction : displayedLimiterReduction) reduction.store(0.0f, std::memory_order_relaxed);
    auto main = getBusBuffer(buffer, false, 0);
    const auto inPeak = bufferPeaks(main);
    // Report and honour the same selected delay in host bypass.
    // Do not touch the auxiliary key input bus.
    updateLimiterLatency();
    if (waveformWasRequested) waveformHistory.reset();
    waveformWasRequested = false;
    if (statsWasActive) masteringStats.pause();
    statsWasActive = false;
    if (statsResetRequested.exchange(false, std::memory_order_relaxed)) { masteringStats.reset(); publishMasteringStats(); }
    if (main.getNumChannels() > 0)
    {
        auto* l = main.getWritePointer(0);
        auto* r = main.getNumChannels() > 1 ? main.getWritePointer(1) : nullptr;
        for (int i = 0; i < main.getNumSamples(); ++i)
        {
            const dynamis::LookaheadDelay::Stereo dry { l[i], r != nullptr ? r[i] : l[i] };
            const dynamis::LookaheadDelay::Stereo driven { sanitiseSample(dry[0], 64.0f), sanitiseSample(dry[1], 64.0f) };
            const auto delayed = limiter.process({ dry, driven, dry }, false, 1.0f, 0.0f).delayed.dry;
            l[i] = delayed[0];
            if (r != nullptr) r[i] = delayed[1];
        }
    }
    updatePeakMeters(inPeak, bufferPeaks(main), main.getNumSamples());
}

void DynamisAudioProcessor::processBlock(
    juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    lastProcessBlockMs.store(juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    lastCallbackWasBypassed.store(false, std::memory_order_relaxed);
    captureMidiCC(midi);
    juce::ScopedNoDenormals noDenormals;
    auto main = getBusBuffer(buffer, false, 0);
    const auto sidechain = externalSidechainAvailable()
        ? getBusBuffer(buffer, true, 1) : juce::AudioBuffer<float>();
    const int sampleCount = main.getNumSamples();
    const int activeChannels = juce::jmin(channelCount, main.getNumChannels());
    if (sampleCount <= 0 || activeChannels <= 0)
        return;
    updateLimiterLatency();
    const auto inPeak = bufferPeaks(main);
    const auto* keyLeft = sidechain.getNumChannels() > 0 ? sidechain.getReadPointer(0) : nullptr;
    const auto* keyRight = sidechain.getNumChannels() > 1 ? sidechain.getReadPointer(1) : keyLeft;
    if (keyLeft == nullptr) sidechainBlend.setCurrentAndTargetValue(0.0f);
    else sidechainBlend.setTargetValue(load(raw.compExternal) >= 0.5f ? 1.0f : 0.0f);
    if (keyLeft == nullptr) expSidechainBlend.setCurrentAndTargetValue(0.0f);
    else expSidechainBlend.setTargetValue(load(raw.expExternal) >= 0.5f ? 1.0f : 0.0f);
    if (pendingProcessingReset.exchange(false, std::memory_order_acq_rel))
    {
        resetEnvelopeState();
        bankClocks = {}; midiPhrases.reset(); previousFrames = {};
        resetMeterHolds();
        compressor.reset();
        compressorCharacter.reset();
        expander.reset();
        limiter.resetGain();
        multiband.reset();
        waveformHistory.reset();
        masteringStats.reset();
        publishMasteringStats();
        statsWasActive = false;
        deltaMonitor.reset();
        limiterMatch.reset();
        sidechainAudition.reset();
        sidechainMonitorTail = 0;
        compAwake = expAwake = mbAwake = false;
        fxOrderTransition.reset(juce::roundToInt(load(raw.fxOrder)));
    }
    fxOrderTransition.request(juce::roundToInt(load(raw.fxOrder)));

    using namespace templatefx::sequencer;
    using dca::sequencerTrigger::Mode;
    using dca::sequencerTrigger::isStep;
    using dca::sequencerTrigger::isPlayed;
    using dca::sequencerTrigger::usesEnvelope;
    const bool midiInitiallyHeld = midiPhrases.held>0;
    int midiRises=0, lastPhraseOffset=0, lastNoteOffset=-1, lastReleaseOffset=sampleCount;
    for (const auto metadata : midi)
    {
        const auto message=metadata.getMessage();
        const int offset=juce::jlimit(0,sampleCount-1,metadata.samplePosition);
        if(message.isNoteOn())
        {
            lastNoteOffset=offset;
            if(midiPhrases.noteOn(message.getChannel(),message.getNoteNumber()))
            { ++midiRises; lastPhraseOffset=offset; lastReleaseOffset=sampleCount; }
        }
        else if(message.isNoteOff() || message.isAllNotesOff() || message.isAllSoundOff())
        {
            const bool wasHeld=midiPhrases.held>0;
            if(message.isNoteOff()) midiPhrases.noteOff(message.getChannel(),message.getNoteNumber());
            else midiPhrases.allOff(message.getChannel());
            if(wasHeld && midiPhrases.held==0) lastReleaseOffset=offset;
        }
    }
    // Detector runs after current sequencer frames: consume the previous
    // callback's complete envelope-edge summary to avoid a modulation cycle.
    const int envRises=envTriggerEdges.rises;
    const bool envelopeHigh=envTriggerEdges.high;
    const bool masterEnabled = load(masterSequencerEnabled) >= 0.5f;
    const int gateMode = juce::jlimit(
        0, 3, juce::roundToInt(load(raw.sequencerGateMode)));
    const bool gateEnabled = gateMode != 3;
    struct GateClock { bool enabled=false, once=false, running=false, stepped=false; double phase=0.0, increment=0.0, stepBase=0.0; int length=32, first=0, last=31, from=0, until=0; Direction direction=Direction::loop; } gateClock;
    std::array<int, bankCount> displaySteps { -1, -1, -1 };
    // Snapshot all slot choices once per block, including disabled banks/targets.
    // Even if a host writes a structural choice directly, only one owner may modulate.
    const auto targetLayout = masterEnabled ? sequencerTargetLayout() : TargetLayout {};
    const auto owners = targetLayout.owners();
    auto priorFrames = previousFrames;
    for (int bank = 0; bank < bankCount; ++bank)
        if (!masterEnabled || load(bankPointers(bank).sequencerEnabled) < 0.5f) priorFrames[static_cast<size_t>(bank)] = {};
    // Discard a previous-block modulation sample if its target has moved or been removed.
    for (int bank = 0; bank < bankCount; ++bank)
        for (size_t choice = 1; choice < owners.size(); ++choice)
            if (priorFrames[static_cast<size_t>(bank)][choice].assigned && owners[choice].bank != bank)
                priorFrames[static_cast<size_t>(bank)][choice] = {};
    std::array<ModulationFrame, bankCount> frames {};
    std::array<bool, targets.size()+1> hardTargets {};
    for (int bank = 0; bank < bankCount; ++bank)
    {
        const auto& bankRaw = bankPointers(bank);
        auto& clock = bankClocks[static_cast<size_t>(bank)];
        const bool sequenceEnabled = masterEnabled && load(bankRaw.sequencerEnabled) >= 0.5f;
        // Bank 1 supplies the shared Gate clock even with modulation disabled.
        const bool clockEnabled = sequenceEnabled || (bank == 0 && gateEnabled);
        if (!clockEnabled)
        {
            clock.suspend();
            continue;
        }
        const bool hostSync=load(bankRaw.sequencerHostSync)>=0.5f;
        auto direction=static_cast<Direction>(juce::jlimit(0,5,juce::roundToInt(load(bankRaw.sequencerDirection))));
        auto mode=static_cast<Mode>(juce::jlimit(0,4,juce::roundToInt(load(bankRaw.sequencerDirectionMode))));
        if(direction==Direction::played)
        {
            // Legacy host automation can still address the reserved old index.
            direction=Direction::loop;
            if(mode==Mode::normal) mode=Mode::played;
        }
        const bool changed=clock.select(mode,static_cast<int>(direction));
        const bool onceMode=direction==Direction::once;
        const bool stepMode=isStep(mode);
        const bool playedMode=isPlayed(mode);
        const bool envMode=usesEnvelope(mode);
        juce::Optional<juce::AudioPlayHead::PositionInfo> hostPosition;
        if(hostSync)
            if(auto* playhead=getPlayHead()) hostPosition=playhead->getPosition();
        double bpm=120.0;
        if(hostPosition.hasValue())
            if(const auto hostBpm=hostPosition->getBpm())
                if(std::isfinite(*hostBpm) && *hostBpm>0.0) bpm=juce::jlimit(10.0,1000.0,*hostBpm);
        const bool sourceHigh=envMode?envelopeHigh:midiPhrases.held>0;
        const int rises=envMode?envRises:midiRises;
        const int triggerOffset=envMode?0:lastPhraseOffset;
        const bool phraseTriggered=playedMode && (rises>0 || (changed && sourceHigh));
        const bool normalOnceTriggered=mode==Mode::normal && onceMode && lastNoteOffset>=0;
        if(normalOnceTriggered || phraseTriggered) clock.onceRunning=true;
        if(!onceMode) clock.onceRunning=false;
        const auto previousTick=clock.stepTick;
        const double previousElapsed=clock.stepElapsed;
        if(stepMode) clock.advanceSteps(rises);
        const bool playedDuring=sourceHigh || (!envMode && (midiInitiallyHeld || rises>0))
            || (envMode && rises>0);
        const bool clockRunning=stepMode ? clock.stepTick>=0
            : playedMode ? playedDuring && (!onceMode || clock.onceRunning)
            : !onceMode || clock.onceRunning;
        clock.sourceHeld=sourceHigh;

        std::array<float, templatefx::sequencer::stepCount> steps {};
        const bool bipolar = sequenceEnabled && load(bankRaw.sequencerBipolar) >= 0.5f;
        const bool unipolarNegative = sequenceEnabled && ! bipolar
            && load(bankRaw.sequencerUnipolarNegative) >= 0.5f;
        const auto modulatedPrevious = [this, bank, clockEnabled, &priorFrames](int target, const std::atomic<float>* parameter)
        {
            const float base = load(parameter);
            return clockEnabled ? applySequencerFrames(templatefx::sequencer::bankControlChoice(target, bank), base, priorFrames) : base;
        };
        if (sequenceEnabled)
        {
            float sequenceMinimum = 1.0f;
            float sequenceMaximum = 0.0f;
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                const auto index = static_cast<size_t>(step);
                steps[index] = juce::jlimit(
                    0.0f, 1.0f, load(bankRaw.sequencerSteps[index]));
                sequenceMinimum = juce::jmin(sequenceMinimum, steps[index]);
                sequenceMaximum = juce::jmax(sequenceMaximum, steps[index]);
            }
            const float peak = juce::jlimit(-1.0f, 1.0f, modulatedPrevious(
                templatefx::sequencer::sequencerDepthTargetChoice, bankRaw.sequencerPeak));
            const float move = juce::jlimit(-1.0f, 1.0f, modulatedPrevious(
                templatefx::sequencer::sequencerOffsetTargetChoice, bankRaw.sequencerMove));
            if (std::abs(peak) > 0.000001f || std::abs(move) > 0.000001f)
                for (auto& value : steps)
                    value = templatefx::sequencer::applyDepthOffset(
                        value, sequenceMinimum, sequenceMaximum,
                        peak, move, bipolar);
        }

        const int rate = juce::jlimit(
            0, templatefx::sequencer::rateChoiceCount - 1,
            static_cast<int>(std::lround(load(bankRaw.sequencerRate))));
        const double beatsPerStep = templatefx::sequencer::beatsForRate(rate);
        const double phaseIncrement = bpm / (
            60.0 * beatsPerStep * currentSampleRate);
        if(normalOnceTriggered || phraseTriggered)
            clock.freePhase=-static_cast<double>(normalOnceTriggered?lastNoteOffset:triggerOffset)*phaseIncrement;
        double clockPhaseAtBlockStart=clock.freePhase;
        double sequencePhase=clock.freePhase+0.5*static_cast<double>(sampleCount)*phaseIncrement;
        int activeFrom=0, activeUntil=sampleCount;
        if(playedMode)
        {
            if(phraseTriggered) activeFrom=triggerOffset;
            if(!envMode && !sourceHigh) activeUntil=lastReleaseOffset;
            if(activeUntil>activeFrom)
                sequencePhase=clock.freePhase+0.5*static_cast<double>(activeFrom+activeUntil)*phaseIncrement;
        }
        if(mode==Mode::normal && hostSync && !onceMode && hostPosition.hasValue())
            if(const auto ppq=hostPosition->getPpqPosition())
                if(std::isfinite(*ppq)){sequencePhase=*ppq/beatsPerStep; clockPhaseAtBlockStart=sequencePhase;}
        if(clockRunning && !stepMode)
            clock.freePhase+=static_cast<double>(playedMode?activeUntil:sampleCount)*phaseIncrement;
        if(!onceMode && clock.freePhase>1048576.0)
            clock.freePhase=std::fmod(clock.freePhase,static_cast<double>(stepCount*8));

        const int firstStep = juce::jlimit(
            1, templatefx::sequencer::stepCount - 1,
            static_cast<int>(std::lround(modulatedPrevious(
                templatefx::sequencer::sequencerStartTargetChoice,
                bankRaw.sequencerStart)))) - 1;
        const int lastStep = juce::jlimit(
            firstStep + 2, templatefx::sequencer::stepCount,
            static_cast<int>(std::lround(modulatedPrevious(
                templatefx::sequencer::sequencerEndTargetChoice,
                bankRaw.sequencerEnd)))) - 1;
        const float attack = juce::jlimit(0.0f, 1.0f, modulatedPrevious(
            templatefx::sequencer::sequencerAttackTargetChoice, bankRaw.sequencerAttack));
        const float release = juce::jlimit(0.0f, 1.0f, modulatedPrevious(
            templatefx::sequencer::sequencerReleaseTargetChoice,
            bankRaw.sequencerRelease));
        const int onceLength = lastStep - firstStep + 1;
        double stepBase=0.0;
        if(stepMode && clock.stepTick>=0)
        {
            const int cycle=direction==Direction::bounce?2*(onceLength-1):direction==Direction::random?8*onceLength:onceLength;
            clock.constrainStep(onceLength,cycle,onceMode);
            const bool finishedOnce=onceMode && previousTick>=onceLength-1;
            if(finishedOnce) clock.stepElapsed=previousElapsed;
            stepBase=static_cast<double>(clock.stepTick);
            sequencePhase=stepBase;
            if(rises>0 && !finishedOnce) activeFrom=triggerOffset;
            clockPhaseAtBlockStart=stepBase+clock.stepElapsed-static_cast<double>(activeFrom)*phaseIncrement;
            clock.stepElapsed=(std::min)(0.999999,clock.stepElapsed+static_cast<double>(sampleCount-activeFrom)*phaseIncrement);
        }
        const bool onceBlockRunning=onceMode && clock.onceRunning;
        const bool inRange=!onceMode || stepMode || (onceBlockRunning && oncePhaseActive(sequencePhase,onceLength));
        const bool sequenceActive=sequenceEnabled && clockRunning && inRange && activeUntil>activeFrom;
        if(onceBlockRunning && !stepMode && clock.freePhase>=onceLength) clock.onceRunning=false;
        if(playedMode && !sourceHigh) clock.onceRunning=false;
        float canonical=onceMode?0.5f:1.0f;
        if(sequenceActive)
            canonical=templatefx::sequencer::evaluate(steps,sequencePhase,firstStep,lastStep,direction,
                stepMode?0.0f:attack,stepMode?0.0f:release);
        auto& frame = frames[static_cast<size_t>(bank)];
        if (sequenceActive)
            for (size_t slot = 0; slot < bankRaw.sequencerTargets.size(); ++slot)
            {
                if (load(bankRaw.sequencerTargetEnabled[slot]) < 0.5f) continue;
                const int choice = targetLayout.choices[static_cast<size_t>(bank)][slot];
                if (!TargetLayout::validChoice(choice)) continue;
                if (!(owners[static_cast<size_t>(choice)] == dca::targetOwnership::Location { bank, static_cast<int>(slot) })) continue;
                auto& destination = frame[static_cast<size_t>(choice)];
                if (destination.assigned) continue;
                float value = canonical;
                const float phase = load(bankRaw.sequencerTargetPhase[slot]);
                if (phase > 0.0f && phase < 1.0f)
                    value = templatefx::sequencer::evaluate(steps, templatefx::sequencer::phaseWithTargetOffset(sequencePhase, onceLength, direction, phase), firstStep, lastStep, direction, stepMode?0.0f:attack, stepMode?0.0f:release);
                destination = { value, load(bankRaw.sequencerTargetDepth[slot]), true, bipolar, unipolarNegative };
                hardTargets[static_cast<size_t>(choice)] = hardStepModulation(destination, stepMode, attack, release);
            }
        // Display every bank at the final sample, like Gate, independently of
        // the block-rate modulation evaluation. Each bank retains its own clock.
        const double displayPhase=stepMode?stepBase:clockPhaseAtBlockStart+static_cast<double>(sampleCount-1)*phaseIncrement;
        const bool displayActive=sequenceEnabled && clockRunning && (!playedMode || sourceHigh)
            && (!onceMode || stepMode || oncePhaseActive(displayPhase,onceLength));
        displaySteps[static_cast<size_t>(bank)]=displayActive?firstStep+templatefx::sequencer::positionForPhase(displayPhase,onceLength,direction).current:-1;
        if(bank==0)
            gateClock={gateEnabled,onceMode&&!stepMode,clockRunning,stepMode,clockPhaseAtBlockStart,phaseIncrement,stepBase,
                onceLength,firstStep,lastStep,activeFrom,activeUntil,direction};
    }
    previousFrames = frames;
    for (size_t target = 1; target <= sequencerAnimatedNormalised.size(); ++target)
    {
        bool assigned = false;
        for (const auto& frame : frames) assigned = assigned || frame[target].assigned;
        if (!assigned && !(isSequencerControlDestination(static_cast<int>(target)) && envAmounts[target] != 0.0f))
            sequencerAnimatedNormalised[target - 1].store(-1.0f, std::memory_order_relaxed);
    }
    const auto sequenced = [this, &frames](int target, const std::atomic<float>* parameter)
    { return applySequencerFrames(target, load(parameter), frames); };
    // Evaluate envelope controls AFTER the sequencer, then scan only the
    // chosen input bus before writing any output. Never feed ENV back to
    // sequencer or ENV controls. Effect destinations combine in that order.
    envAmounts.fill(0.0f);
    envTriggerEdges.beginBlock();
    const bool envOn=sequenced(envEnabledTargetChoice,envControls[6])>=0.5f;
    const bool external=sequenced(envExternalTargetChoice,envControls[7])>=0.5f;
    const bool sideAvailable=getBusCount(true)>1 && getChannelCountOfBus(true,1)>0;
    envExternalAvailable.store(sideAvailable,std::memory_order_relaxed);
    envExternalSelected.store(external,std::memory_order_relaxed);
    const bool envActive=envOn && (!external || sideAvailable);
    envEffective.store(envActive,std::memory_order_relaxed);
    const float sens=sequenced(envSensitivityTargetChoice,envControls[0]);
    const float att=sequenced(envAttackTargetChoice,envControls[1]);
    const float rel=sequenced(envReleaseTargetChoice,envControls[2]);
    const float hp=sequenced(envHPTargetChoice,envControls[3]);
    const float lp=sequenced(envLPTargetChoice,envControls[4]);
    const float depth=sequenced(envDepthTargetChoice,envControls[5])*0.01f;
    if (envActive)
    {
        if (!envWasActive || external!=envLastExternal) { envDetector.reset(); envTriggerEdges.reset(); envDetectedPeak=0; envHistoryCounter=0; }
        if (sens != envCoefficientSettings[0]) envGain = juce::Decibels::decibelsToGain(sens);
        if (att != envCoefficientSettings[1]) envAttackCoefficient = templatefx::envelope::timeCoefficient(att,currentSampleRate);
        if (rel != envCoefficientSettings[2]) envReleaseCoefficient = templatefx::envelope::timeCoefficient(rel,currentSampleRate);
        if (hp != envCoefficientSettings[3]) envHPCoefficient = onePoleCoefficient(hp,currentSampleRate);
        if (lp != envCoefficientSettings[4]) envLPCoefficient = onePoleCoefficient(lp,currentSampleRate);
        envCoefficientSettings = { sens, att, rel, hp, lp };
        const bool highPass = hp > 20, lowPass = lp < 20000;
        const auto input=getBusBuffer(buffer,true,external?1:0);
        const auto* inL=input.getReadPointer(0);
        const auto* inR=input.getNumChannels()>1?input.getReadPointer(1):inL;
        const unsigned graphPeriod=static_cast<unsigned>(juce::jmax(1.0,currentSampleRate/100.0));
        for(int sample=0;sample<sampleCount;++sample)
        {
            float detected=0;
            envBlockLevel=envDetector.step(inL[sample], inR[sample], envHPCoefficient, envLPCoefficient,
                highPass, lowPass, envGain, envAttackCoefficient, envReleaseCoefficient, detected);
            envTriggerEdges.observe(envBlockLevel);
            envDetectedPeak=juce::jmax(envDetectedPeak,detected);
            if (++envHistoryCounter>=graphPeriod)
            {
                envHistoryCounter=0;
                const auto write=envHistoryWrite.load(std::memory_order_relaxed);
                envHistory[write % envHistory.size()].store(templatefx::envelope::pack(envDetectedPeak,envBlockLevel),std::memory_order_relaxed);
                envHistoryWrite.store((write+1)%static_cast<unsigned>(envHistory.size()),std::memory_order_release);
                envDetectedPeak=0;
            }
        }
        std::array<bool,templatefx::sequencer::targets.size()+1> envOwned {};
        for (size_t slot=0;slot<envChoices.size();++slot)
        {
            const int choice=juce::roundToInt(load(envChoices[slot]));
            if (!isEnvelopeDestination(choice) || load(envEnabledSlots[slot])<0.5f) continue;
            const auto key=static_cast<size_t>(canonicalTargetChoice(choice));
            if (!envOwned[key]) { envOwned[key]=true; envAmounts[key]=depth*(2.0f*load(envDepths[slot])-1.0f); }
        }
    }
    else
    {
        envBlockLevel=0;
        envTriggerEdges.reset();
        if (envWasActive)
        {
            envDetector.reset();
            for (auto& cell:envHistory) cell.store(0,std::memory_order_relaxed);
        }
    }
    envWasActive=envActive;
    envLastExternal=external;

    const auto hard = [&hardTargets](int choice) noexcept
    { return hardTargets[static_cast<size_t>(canonicalTargetChoice(choice))]; };
    const bool effectiveBypass = sequenced(bypassTargetChoice, raw.bypass) >= 0.5f;
    const bool effectiveComp = sequenced(compPowerTargetChoice, raw.compEnabled) >= 0.5f;
    const bool effectiveExp = sequenced(expPowerTargetChoice, raw.expEnabled) >= 0.5f;
    const bool effectiveMb = sequenced(mbPowerTargetChoice, raw.mbEnabled) >= 0.5f;
    const bool effectiveLim = sequenced(limPowerTargetChoice, raw.limEnabled) >= 0.5f;
    dynamis::Multiband::BandFlags effectiveBandBypass {};
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        effectiveBandBypass[band] = sequenced(mbFirstPowerTargetChoice + static_cast<int>(band), raw.mbBypass[band]) >= 0.5f;
    auto audition = getSidechainAudition();
    if (isNonRealtime())
    {
        // Never leak an editor monitor into an offline export.
        setSidechainAudition(dynamis::AuditionSource::off);
        sidechainAudition.reset();
        deltaMonitor.reset();
        limiterMatch.reset();
        sidechainMonitorTail = 0;
        audition = dynamis::AuditionSource::off;
    }
    else if (effectiveBypass
        || (audition == dynamis::AuditionSource::compressor && !effectiveComp)
        || (audition == dynamis::AuditionSource::expander && !effectiveExp)
        || (audition == dynamis::AuditionSource::match && !effectiveLim))
    {
        int expected = static_cast<int>(audition);
        auditionRequested.compare_exchange_strong(expected, 0, std::memory_order_relaxed);
        audition = dynamis::AuditionSource::off;
    }
    setModulatedTarget(expanderBlend, effectiveExp ? 1.0f : 0.0f, hard(expPowerTargetChoice));
    if (expanderBlend.getCurrentValue() > 0.0f || expanderBlend.getTargetValue() > 0.0f)
    {
        expAwake = true;
        std::array<float, 7> values {};
        for (size_t i = 0; i < values.size(); ++i)
            values[i] = sequenced(expanderFirstTargetChoice + static_cast<int>(i), raw.expParams[i]);
        expander.configure(values[0], values[1], values[2], values[3], values[4], values[5], values[6],
                           load(raw.expGate) >= 0.5f, currentSampleRate,
                           sequenced(expScHPTargetChoice, raw.expScHP), sequenced(expScLPTargetChoice, raw.expScLP),
                           load(raw.expRms) >= 0.5f, load(raw.expAutoRelease) >= 0.5f,
                           sequenced(expLinkTargetChoice, raw.expLink),
                           dynamis::expanderKneeWidth(juce::roundToInt(load(raw.expKnee))),
                           juce::roundToInt(load(raw.expScHPSlope)), juce::roundToInt(load(raw.expScLPSlope)));
    }
    else if (expAwake) { expander.reset(); expAwake = false; }
    setModulatedTarget(compressorBlend, effectiveComp ? 1.0f : 0.0f, hard(compPowerTargetChoice));
    const float compThreshold = sequenced(thresholdTargetChoice, raw.threshold);
    const float compRatio = sequenced(ratioTargetChoice, raw.ratio);
    const float compKnee = sequenced(kneeTargetChoice, raw.knee);
    const auto compMode = static_cast<dynamis::BandMode>(juce::jlimit(0, 2, juce::roundToInt(load(raw.compMode))));
    if (compressorBlend.getCurrentValue() > 0.0f || compressorBlend.getTargetValue() > 0.0f)
    {
        compAwake = true;
        compressor.configure(compThreshold, compRatio, compKnee,
            sequenced(compAttackTargetChoice, raw.compAttack),
            sequenced(compReleaseTargetChoice, raw.compRelease),
            load(raw.compRms) >= 0.5f, sequenced(compLinkTargetChoice, raw.compLink),
            sequenced(compScHPTargetChoice, raw.compScHP), sequenced(compScLPTargetChoice, raw.compScLP), currentSampleRate,
            load(raw.compAutoRelease) >= 0.5f, compMode,
            juce::roundToInt(load(raw.compScHPSlope)), juce::roundToInt(load(raw.compScLPSlope)));
    }
    else if (compAwake)
    {
        compressor.reset();
        compressorCharacter.reset();
        compAwake = false;
    }
    const float automaticDb = load(raw.compAuto) >= 0.5f && compMode != dynamis::BandMode::upward
        ? dynamis::automaticMakeupDb(compThreshold, compRatio, compKnee) : 0.0f;
    setModulatedTarget(makeupGain, dynamis::fromDb(juce::jmin(24.0f, sequenced(makeupTargetChoice, raw.makeup) + automaticDb)), hard(makeupTargetChoice));
    setModulatedTarget(characterDrive, sequenced(compDriveTargetChoice, raw.compDrive), hard(compDriveTargetChoice));
    setModulatedTarget(characterPunch, sequenced(compPunchTargetChoice, raw.compPunch) * 0.01f, hard(compPunchTargetChoice));
    setModulatedTarget(localCompBlend, sequenced(compBlendTargetChoice, raw.compBlend) * 0.01f, hard(compBlendTargetChoice));
    setModulatedTarget(multibandBlend, effectiveMb ? 1.0f : 0.0f, hard(mbPowerTargetChoice));
    const float mbUp = sequenced(mbUpDepthTargetChoice, raw.mbUpDepth);
    const float mbDown = sequenced(mbDownDepthTargetChoice, raw.mbDownDepth);
    if (multibandBlend.getCurrentValue() > 0.0f || multibandBlend.getTargetValue() > 0.0f)
    {
        mbAwake = true;
        const int lowSlope = juce::jlimit(0, 2, juce::roundToInt(load(raw.mbSlope)));
        const int upperChoice = juce::jlimit(0, 3, juce::roundToInt(load(raw.mbHighSlope)));
        const int highSlope = upperChoice == 0 ? lowSlope : upperChoice - 1;
        multiband.configureCrossovers(sequenced(multibandLowCrossTargetChoice, raw.mbLowCross),
            sequenced(multibandHighCrossTargetChoice, raw.mbHighCross), currentSampleRate,
            static_cast<dynamis::CrossoverSlope>(lowSlope), static_cast<dynamis::CrossoverSlope>(highSlope));
        dynamis::Multiband::BandFlags bypassed {}, soloed {};
        for (size_t band = 0; band < dynamis::bandCount; ++band)
        {
            bypassed[band] = effectiveBandBypass[band];
            soloed[band] = load(raw.mbSolo[band]) >= 0.5f;
            const int choice = multibandFirstBandTargetChoice + static_cast<int>(band * dynamis::bandControls);
            const auto& p = raw.mbBands[band];
            multiband.configureBand(band, sequenced(choice, p[0]), sequenced(choice + 1, p[1]),
                sequenced(choice + 2, p[2]), sequenced(choice + 3, p[3]),
                sequenced(choice + 4, p[4]), sequenced(choice + 5, p[5]), currentSampleRate,
                static_cast<dynamis::BandMode>(juce::jlimit(0, 2, juce::roundToInt(load(raw.mbModes[band])))),
                load(raw.mbRms[band]) >= 0.5f,
                25.0f * static_cast<float>(juce::jlimit(0, 4, juce::roundToInt(load(raw.mbLink[band])))),
                sequenced(multibandFirstMixTargetChoice + static_cast<int>(band), raw.mbMix[band]), load(raw.mbAutoRelease[band]) >= 0.5f, mbUp, mbDown);
        }
        multiband.configureRouting(bypassed, soloed);
    }
    else if (mbAwake) { multiband.reset(); mbAwake = false; }
    setModulatedTarget(limiterBlend, effectiveLim ? 1.0f : 0.0f, hard(limPowerTargetChoice));
    const float ceilingDb = sequenced(limiterCeilingTargetChoice, raw.limCeiling);
    limiter.configure(ceilingDb, sequenced(limiterReleaseTargetChoice, raw.limRelease),
        sequenced(limiterHoldTargetChoice, raw.limHold), sequenced(limiterKneeTargetChoice, raw.limKnee),
        0.01f * sequenced(limiterReleaseShapeTargetChoice, raw.limReleaseShape),
        0.01f * sequenced(limiterTransientShapeTargetChoice, raw.limTransientShape));
    setModulatedTarget(limiterLink, sequenced(limiterLinkTargetChoice, raw.limLink) * 0.01f, hard(limiterLinkTargetChoice));
    limiterAuto.setTargetValue(load(raw.limAuto) >= 0.5f ? 1.0f : 0.0f);
    setModulatedTarget(limiterDrive, dynamis::fromDb(ceilingDb - sequenced(limiterThresholdTargetChoice, raw.limThreshold)), hard(limiterThresholdTargetChoice) || hard(limiterCeilingTargetChoice));
    displayedLimiterCeiling.store(dynamis::fromDb(ceilingDb), std::memory_order_relaxed);
    const bool monitor = waveformRequested.load(std::memory_order_relaxed) && effectiveLim
        && !effectiveBypass;
    if (monitor != waveformWasRequested) waveformHistory.reset();
    waveformWasRequested = monitor;
    if (statsResetRequested.exchange(false, std::memory_order_relaxed))
    {
        masteringStats.reset(); publishMasteringStats();
    }
    const bool statsActive = monitor && !isNonRealtime()
        && (audition == dynamis::AuditionSource::off || audition == dynamis::AuditionSource::match);
    if (!statsActive && statsWasActive) masteringStats.pause();
    statsWasActive = statsActive;
    setModulatedTarget(mixValue, juce::jlimit(
        0.0f, 1.0f, sequenced(templatefx::sequencer::mixTargetChoice,
            raw.mix) * 0.01f), hard(mixTargetChoice));
    setModulatedTarget(outputGainValue, juce::Decibels::decibelsToGain(
        sequenced(templatefx::sequencer::outputTargetChoice, raw.output)), hard(outputTargetChoice));
    setModulatedTarget(bypassValue, effectiveBypass ? 1.0f : 0.0f, hard(bypassTargetChoice));

    std::array<templatefx::sequencer::GateStepMode,
               templatefx::sequencer::stepCount> gateSteps {};
    if (gateEnabled)
        for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            gateSteps[static_cast<size_t>(step)] =
                templatefx::sequencer::gateStepModeFromChoice(
                    load(raw.sequencerGateSteps[static_cast<size_t>(step)]));
    const float shortLength = juce::jlimit(0.10f, 0.60f, sequenced(
        templatefx::sequencer::sequencerGateShortTargetChoice,
        raw.sequencerGateShortLength));
    const float longLength = juce::jlimit(0.65f, 0.95f, sequenced(
        templatefx::sequencer::sequencerGateLongTargetChoice,
        raw.sequencerGateLongLength));
    const bool gateProcessing = gateEnabled || !sequencerGateEnvelopes.open();
    const double gateAttack = gateProcessing ? templatefx::sequencer::gateSmoothingCoefficient(
        juce::jlimit(0.0f, 100.0f, sequenced(templatefx::sequencer::sequencerGateAttackTargetChoice,
            raw.sequencerGateAttack)), currentSampleRate) : 0.0f;
    const double gateRelease = gateProcessing ? templatefx::sequencer::gateSmoothingCoefficient(
        juce::jlimit(0.0f, 100.0f, sequenced(templatefx::sequencer::sequencerGateReleaseTargetChoice,
            raw.sequencerGateRelease)), currentSampleRate) : 0.0f;
    int gateActiveStep = -1;
    StereoPeak peakExpReduction {};
    StereoPeak peakCompReduction {}, peakCompBoost {}, minimumLimiterGain { 1.0f, 1.0f };
    std::array<float, dynamis::bandCount> peakBandReduction {}, peakBandBoost {};

    auto* left = main.getWritePointer(0);
    auto* right = activeChannels > 1 ? main.getWritePointer(1) : nullptr;
    for (int sample = 0; sample < sampleCount; ++sample)
    {
        const float dryL = left[sample];
        const float dryR = right != nullptr ? right[sample] : dryL;
        float gateTarget = 1.0f;
        if (gateEnabled)
        {
            gateActiveStep = -1;
            const double rawPhase=gateClock.phase+static_cast<double>(sample)*gateClock.increment;
            const double gatePhase=gateClock.stepped?juce::jlimit(gateClock.stepBase,gateClock.stepBase+0.999999,rawPhase):rawPhase;
            if(gateClock.enabled && gateClock.running && sample>=gateClock.from && sample<gateClock.until
                && (!gateClock.once || templatefx::sequencer::oncePhaseActive(gatePhase,gateClock.length)))
            {
                const auto position=templatefx::sequencer::positionForPhase(gatePhase,
                    gateClock.last-gateClock.first+1,gateClock.direction);
                gateActiveStep = gateClock.first + position.current;
                gateTarget = templatefx::sequencer::gateStepTarget(
                    gateSteps[static_cast<size_t>(gateActiveStep)],
                    position.fraction, shortLength, longLength);
            }
        }
        const auto gateGains = gateProcessing
            ? sequencerGateEnvelopes.advance(gateMode, gateTarget, gateAttack, gateRelease)
            : std::array<float, 3> { 1.0f, 1.0f, 1.0f };

        const float chainInputL = sanitiseSample(dryL * gateGains[0], 64.0f);
        const float chainInputR = sanitiseSample(dryR * gateGains[0], 64.0f);
        float wetL = chainInputL, wetR = chainInputR;
        const float expMix = expanderBlend.getNextValue();
        const float expKeyMix = expSidechainBlend.getNextValue();
        const float compMix = compressorBlend.getNextValue();
        const float makeup = makeupGain.getNextValue();
        const float keyMix = sidechainBlend.getNextValue();
        const float driveDb = characterDrive.getNextValue();
        const float punch = characterPunch.getNextValue();
        const float localBlend = localCompBlend.getNextValue();
        const float mbMix = multibandBlend.getNextValue();
        fxOrderTransition.advance();
        for (const auto stage : fxOrderTransition.order())
        {
            switch (stage)
            {
                case dynamis::FxStage::expander:
                    if (expMix > 0.0f)
                    {
                        const bool externalKey = keyLeft != nullptr && expKeyMix > 0.0f;
                        const auto detectorGain = externalKey
                            ? expander.stereoGain(wetL, wetR, sanitiseSample(keyLeft[sample], 64.0f),
                                sanitiseSample(keyRight[sample], 64.0f), expKeyMix, activeChannels == 1)
                            : expander.stereoGain(wetL, wetR, 0.0f, 0.0f, 0.0f, activeChannels == 1);
                        wetL *= 1.0f + expMix * (detectorGain[0] - 1.0f);
                        wetR *= 1.0f + expMix * (detectorGain[1] - 1.0f);
                    }
                    break;
                case dynamis::FxStage::compressor:
                    if (compMix > 0.0f)
                    {
                        const float effectInputL = wetL, effectInputR = wetR;
                        float detectorL = effectInputL, detectorR = effectInputR;
                        if (keyLeft != nullptr && keyMix > 0.0f)
                        {
                            detectorL += keyMix * (sanitiseSample(keyLeft[sample], 64.0f) - detectorL);
                            detectorR += keyMix * (sanitiseSample(keyRight[sample], 64.0f) - detectorR);
                        }
                        const auto gains = compressor.gain(detectorL, detectorR, activeChannels == 1);
                        const float relief = compressorCharacter.transientRelief(effectInputL, effectInputR, punch);
                        const float compressedL = dynamis::CompressorCharacter::reliefGain(gains[0], relief) * makeup;
                        const float compressedR = dynamis::CompressorCharacter::reliefGain(gains[1], relief) * makeup;
                        const float amount = compMix * localBlend;
                        if (driveDb <= 0.0f)
                        {
                            wetL *= dynamis::CompressorCharacter::blend(1.0f, compressedL, amount);
                            wetR *= dynamis::CompressorCharacter::blend(1.0f, compressedR, amount);
                        }
                        else if (amount > 0.0f)
                        {
                            wetL = dynamis::CompressorCharacter::blend(effectInputL,
                                dynamis::CompressorCharacter::saturate(effectInputL * compressedL, driveDb), amount);
                            wetR = dynamis::CompressorCharacter::blend(effectInputR,
                                dynamis::CompressorCharacter::saturate(effectInputR * compressedR, driveDb), amount);
                        }
                    }
                    else if (compAwake)
                    {
                        compressor.reset();
                        compressorCharacter.reset();
                        compAwake = false;
                    }
                    break;
                case dynamis::FxStage::multiband:
                    if (mbMix > 0.0f)
                    {
                        const auto bands = multiband.process(sanitiseSample(wetL, 64.0f), sanitiseSample(wetR, 64.0f));
                        wetL = mbMix >= 1.0f ? bands[0] : wetL + mbMix * (bands[0] - wetL);
                        wetR = mbMix >= 1.0f ? bands[1] : wetR + mbMix * (bands[1] - wetR);
                    }
                    break;
            }
        }
        const float orderWet = fxOrderTransition.wet();
        if (orderWet < 1.0f)
        {
            wetL = orderWet == 0.0f ? chainInputL : chainInputL + orderWet * (wetL - chainInputL);
            wetR = orderWet == 0.0f ? chainInputR : chainInputR + orderWet * (wetR - chainInputR);
        }
        wetL *= gateGains[1];
        wetR *= gateGains[1];
        const float mix = mixValue.getNextValue();
        const float gain = outputGainValue.getNextValue();
        float processedL = gain * (dryL * (1.0f - mix) + wetL * mix);
        float processedR = gain * (dryR * (1.0f - mix) + wetR * mix);
        processedL *= gateGains[2];
        processedR *= gateGains[2];
        // Audition the exact selected, filtered detector key (pre-envelope),
        // independent of MIX and the output Gate but controlled by OUT.
        // The normal DSP remains running and final limiting still applies.
        // Mutually exclusive monitors: fade Delta out before engaging LISTEN.
        sidechainAudition.setTarget(audition == dynamis::AuditionSource::delta || deltaMonitor.active() || limiterMatch.active()
            ? dynamis::AuditionSource::off : audition);
        const bool keyWasMonitored = sidechainAudition.active();
        const auto monitored = sidechainAudition.process({ processedL, processedR },
            compressor.filteredKey(), expander.filteredKey(), gain, activeChannels == 1);
        processedL = monitored[0]; processedR = monitored[1];
        // Wait for the previous key audition to leave the quality delay
        // before subtracting the dry and normal processed signals.
        if (keyWasMonitored || sidechainAudition.active())
            sidechainMonitorTail = limiter.latency() + static_cast<int>(currentSampleRate * 0.02);
        else if (sidechainMonitorTail > 0) --sidechainMonitorTail;
        // Final wet-path protection: OUT, MIX and the output Gate are upstream.
        const float limMix = limiterBlend.getNextValue();
        const float drive = limiterDrive.getNextValue();
        const float stereoLink = limiterLink.getNextValue();
        const float adaptiveRelease = limiterAuto.getNextValue();
        float waveInL = sanitiseSample(processedL, 64.0f), waveInR = sanitiseSample(processedR, 64.0f);
        const dynamis::LookaheadDelay::Stereo driven { waveInL * drive, waveInR * drive };
        const auto quality = limiter.process({ { processedL, processedR }, driven, { dryL, dryR } },
            limMix > 0.0f, stereoLink, adaptiveRelease);
        const auto& delayed = quality.delayed;
        const auto& limited = quality.limited;
        processedL = delayed.raw[0]; processedR = delayed.raw[1];
        waveInL = limMix > 0.0f ? delayed.driven[0] : sanitiseSample(processedL, 64.0f);
        waveInR = limMix > 0.0f ? delayed.driven[1] : sanitiseSample(processedR, 64.0f);
        if (limMix > 0.0f)
        {
            processedL = limMix >= 1.0f ? limited[0] : processedL + limMix * (limited[0] - processedL);
            processedR = limMix >= 1.0f ? limited[1] : processedR + limMix * (limited[1] - processedR);
        }
        const float bypass = bypassValue.getNextValue();
        // Capture intra-block maxima, not merely the last sample.
        // Track limiter gain in the linear domain and convert once per block.
        if (bypass < 0.999f)
        {
            for (size_t ch = 0; ch < 2; ++ch)
            {
                const size_t detectorChannel = activeChannels == 1 ? 0 : ch;
                if (expMix > 0.0f) peakExpReduction[ch] = juce::jmax(peakExpReduction[ch], expander.reductionDb(detectorChannel));
                if (compMix > 0.0f)
                {
                    const float adjustment = compressor.adjustmentDb(detectorChannel);
                    peakCompReduction[ch] = juce::jmax(peakCompReduction[ch], -adjustment);
                    peakCompBoost[ch] = juce::jmax(peakCompBoost[ch], adjustment);
                }
                if (limMix > 0.0f) minimumLimiterGain[ch] = juce::jmin(minimumLimiterGain[ch], limiter.meterGain(detectorChannel));
            }
            if (mbMix > 0.0f)
                for (size_t band = 0; band < dynamis::bandCount; ++band)
                {
                    for (size_t ch = 0; ch < 2; ++ch)
                    {
                        const float adjustment = multiband.gainAdjustmentDb(band, ch);
                        peakBandReduction[band] = juce::jmax(peakBandReduction[band], -adjustment);
                        peakBandBoost[band] = juce::jmax(peakBandBoost[band], adjustment);
                    }
                }
        }
        if (monitor)
            waveformHistory.push(bypass >= 0.999f ? sanitiseSample(delayed.dry[0], 64.0f) : waveInL,
                bypass >= 0.999f ? sanitiseSample(delayed.dry[1], 64.0f) : waveInR,
                bypass >= 0.999f ? sanitiseSample(delayed.dry[0], 64.0f) : sanitiseSample(processedL, 64.0f),
                bypass >= 0.999f ? sanitiseSample(delayed.dry[1], 64.0f) : sanitiseSample(processedR, 64.0f));
        const bool normalMonitor = !sidechainAudition.active() && sidechainMonitorTail == 0 && !deltaMonitor.active();
        if (statsActive && normalMonitor && bypass <= 0.0f && limMix >= 1.0f)
            masteringStats.process({ sanitiseSample(processedL, 64.0f), sanitiseSample(processedR, 64.0f) },
                juce::jmin(quality.gain[0], quality.gain[activeChannels == 1 ? 0 : 1]), activeChannels == 1);
        const bool matchWanted = audition == dynamis::AuditionSource::match && normalMonitor;
        if (monitor || matchWanted || limiterMatch.active())
        {
            const auto result = limiterMatch.process(delayed.raw, { processedL, processedR }, matchWanted,
                normalMonitor && (audition == dynamis::AuditionSource::off || matchWanted));
            processedL = result[0]; processedR = result[1];
        }
        if (audition == dynamis::AuditionSource::delta || deltaMonitor.active())
        {
            const auto output = deltaMonitor.process({ processedL, processedR }, delayed.dry,
                audition == dynamis::AuditionSource::delta && !sidechainAudition.active() && sidechainMonitorTail == 0 && !limiterMatch.active());
            processedL = output[0]; processedR = output[1];
        }
        left[sample] = sanitiseSample(
            processedL + (delayed.dry[0] - processedL) * bypass, 64.0f);
        if (right != nullptr)
            right[sample] = sanitiseSample(
                processedR + (delayed.dry[1] - processedR) * bypass, 64.0f);
    }
    if (statsActive) publishMasteringStats();
    // Publish one coherent display snapshot after the final audio sample.
    std::uint32_t displaySnapshot = static_cast<std::uint32_t>(gateActiveStep + 1) << 18;
    for (int bank = 0; bank < bankCount; ++bank)
        displaySnapshot |= static_cast<std::uint32_t>(displaySteps[static_cast<size_t>(bank)] + 1) << (6 * bank);
    sequencerDisplaySteps.store(displaySnapshot, std::memory_order_relaxed);
    for (size_t ch = 0; ch < displayedExpanderReduction.size(); ++ch)
        displayedExpanderReduction[ch].store(bypassValue.getCurrentValue() >= 0.999f || expanderBlend.getCurrentValue() <= 0.0f
            ? 0.0f : expander.reductionDb(activeChannels == 1 ? 0 : ch), std::memory_order_relaxed);
    for (size_t ch = 0; ch < displayedReduction.size(); ++ch)
        displayedReduction[ch].store(bypassValue.getCurrentValue() >= 0.999f || compressorBlend.getCurrentValue() <= 0.0f
            ? 0.0f : -compressor.adjustmentDb(activeChannels == 1 ? 0 : ch), std::memory_order_relaxed);
    for (size_t ch = 0; ch < displayedLimiterReduction.size(); ++ch)
        displayedLimiterReduction[ch].store(bypassValue.getCurrentValue() >= 0.999f || limiterBlend.getCurrentValue() <= 0.0f
            ? 0.0f : limiter.reductionDb(activeChannels == 1 ? 0 : ch), std::memory_order_relaxed);
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        displayedBandAdjustment[band].store(
            bypassValue.getCurrentValue() >= 0.999f || multibandBlend.getCurrentValue() <= 0.0f
                ? 0.0f : multiband.gainAdjustmentDb(band), std::memory_order_relaxed);
    const bool meteringActive = bypassValue.getCurrentValue() < 0.999f;
    const auto updateHold = [this, sampleCount](dynamis::PeakHold& marker, float peak, bool active)
    {
        if (active) marker.advance(peak, sampleCount, currentSampleRate);
        else marker.reset();
    };
    for (size_t ch = 0; ch < 2; ++ch)
    {
        updateHold(expanderHolds[ch], peakExpReduction[ch], meteringActive && expanderBlend.getCurrentValue() > 0.0f);
        updateHold(compressorHolds[ch], peakCompReduction[ch], meteringActive && compressorBlend.getCurrentValue() > 0.0f);
        updateHold(compressorBoostHolds[ch], peakCompBoost[ch], meteringActive && compressorBlend.getCurrentValue() > 0.0f);
        updateHold(limiterHolds[ch], -dynamis::toDb(minimumLimiterGain[ch]), meteringActive && limiterBlend.getCurrentValue() > 0.0f);
    }
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const bool active = meteringActive && multibandBlend.getCurrentValue() > 0.0f && multiband.meterActive(band);
        updateHold(bandHolds[band], peakBandReduction[band], active);
        updateHold(bandBoostHolds[band], peakBandBoost[band], active);
    }
    updatePeakMeters(inPeak, bufferPeaks(main), sampleCount);
}

void DynamisAudioProcessor::getStateInformation(juce::MemoryBlock& destination)
{
    const juce::ScopedLock lock(midiStateLock);
    auto state = parameters.copyState();
    state.setProperty("schemaVersion", stateSchemaVersion, nullptr);
    state.setProperty("instanceZoom", getInstanceZoom(), nullptr);
    state.setProperty("instanceFxView", static_cast<int>(getInstanceFxView()), nullptr);
    state.setProperty("instanceOttView", getInstanceOttView(), nullptr);
    if (const int lowerPanel = getEditorLowerPanelState(); lowerPanel >= 0)
        state.setProperty("editorLowerPanelState", lowerPanel, nullptr);
    writeMidiMappingsToState(state);
    if (const auto xml = state.createXml())
        copyXmlToBinary(*xml, destination);
}

void DynamisAudioProcessor::setStateInformation(const void* data, int size)
{
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || ! xml->hasTagName("DynamisParameters"))
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    // CompleteCompatibleState intentionally copies only shared/preset
    // fields and known instance metadata. Validate this product-specific
    // editor selection from the original host state before completion.
    // Read optional UI metadata before completing the parameter schema.
    double lowerPanel = -1.0;
    const bool validLowerPanel = state.hasProperty("editorLowerPanelState")
        && dca::presetState::number(state.getProperty("editorLowerPanelState"), lowerPanel)
        && lowerPanel >= 0.0 && lowerPanel < 4 * templatefx::sequencer::bankCount
        && std::floor(lowerPanel) == lowerPanel;
    state.removeProperty("editorLowerPanelState", nullptr);
    double view = 0.0;
    const bool validView = state.hasProperty("instanceFxView")
        && dca::presetState::number(state.getProperty("instanceFxView"), view)
        && view >= 0.0 && view <= 3.0 && std::floor(view) == view;
    if (completeCompatibleState(state, true).failed())
        return;
    if (!validateSequencerTargetState(state)) return;
    setSidechainAudition(dynamis::AuditionSource::off);
    const juce::ScopedLock lock(midiStateLock);
    restoreMidiMappingsFromState(state);
    setInstanceZoom(static_cast<int>(state.getProperty("instanceZoom", getInstanceZoom())));
    if (validLowerPanel) setEditorLowerPanelState(static_cast<int>(lowerPanel));
    if (validView) setInstanceFxView(static_cast<FxView>(static_cast<int>(view)));
    setInstanceOttView(static_cast<bool>(state.getProperty("instanceOttView", false)));
    stripInstanceProperties(state);
    setSavedParameterState(state);
    parameters.replaceState(state);
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        selectedWaveforms[static_cast<size_t>(bank)] = juce::jlimit(-1, 13, static_cast<int>(state.getProperty("waveform" + juce::String(bank + 1), 4)));
        selectedUserSequences[static_cast<size_t>(bank)] = juce::File();
    }
    pendingProcessingReset.store(true, std::memory_order_release);
}

juce::AudioProcessorEditor* DynamisAudioProcessor::createEditor()
{
    return new DynamisAudioProcessorEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DynamisAudioProcessor();
}
