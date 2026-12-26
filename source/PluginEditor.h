#pragma once
#include "SortedChoiceAttachment.h"

#include "PluginProcessor.h"
#include "CompactRadioStyle.h"
#include "ComponentThemeEditor.h"
#include <array>
#include <cmath>
#include <functional>

class DynamisAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                       public juce::DragAndDropContainer,
                                       private juce::Timer,
                                       private juce::ListBoxModel
{
public:
    explicit DynamisAudioProcessorEditor(DynamisAudioProcessor&);
    ~DynamisAudioProcessorEditor() override;
    void paint(juce::Graphics&) override;
    void paintOverChildren(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseEnter(const juce::MouseEvent&) override;
    bool keyPressed(const juce::KeyPress&) override;

private:
    using SliderAttachment =
        juce::AudioProcessorValueTreeState::SliderAttachment;

    class PrecisionSlider final : public juce::Slider
    {
    public:
        std::function<bool()> onSavedStateReset;
        std::function<void()> onInitReset;
        // Centre-origin arcs are visual only. Never magnetise any knob value.
        void setArcOrigin(double value)
        {
            getProperties().set("hasArcOrigin", true);
            getProperties().set("arcOriginValue", value);
        }
        void mouseDown(const juce::MouseEvent& event) override
        {
            middleResetGesture = event.mods.isMiddleButtonDown();
            if (middleResetGesture)
            {
                if (isEnabled() && onInitReset != nullptr)
                    onInitReset();
                return;
            }
            // Latch precision for the gesture: changing the native drag
            // sensitivity halfway through an absolute drag would jump the value.
            if (normalDragSensitivity > 0)
                setMouseDragSensitivity(normalDragSensitivity);
            normalDragSensitivity = 0;
            if (event.mods.isLeftButtonDown() && event.mods.isShiftDown())
            {
                normalDragSensitivity = getMouseDragSensitivity();
                setMouseDragSensitivity(normalDragSensitivity * 5);
            }
            juce::Slider::mouseDown(event);
        }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (! middleResetGesture)
                juce::Slider::mouseDrag(event);
        }
        void mouseUp(const juce::MouseEvent& event) override
        {
            if (middleResetGesture)
            {
                middleResetGesture = false;
                return;
            }
            juce::Slider::mouseUp(event);
            if (normalDragSensitivity > 0)
            {
                setMouseDragSensitivity(normalDragSensitivity);
                normalDragSensitivity = 0;
            }
        }
        void mouseWheelMove(const juce::MouseEvent& event,
                            const juce::MouseWheelDetails& wheel) override
        {
            // Keep JUCE's native parameter gestures, range mapping and minimum
            // discrete increment; scale only the wheel movement.
            auto adjusted = wheel;
            if (event.mods.isShiftDown())
            {
                adjusted.deltaX *= 0.2f;
                adjusted.deltaY *= 0.2f;
            }
            juce::Slider::mouseWheelMove(event, adjusted);
        }
        void mouseDoubleClick(const juce::MouseEvent& event) override
        {
            if (!event.mods.isLeftButtonDown() || middleResetGesture || event.mods.isMiddleButtonDown() || event.mods.isRightButtonDown())
                return;
            if (onSavedStateReset != nullptr)
            {
                if (onSavedStateReset())
                    return;
                if (onInitReset != nullptr)
                {
                    onInitReset();
                    return;
                }
            }
            juce::Slider::mouseDoubleClick(event);
        }
    private:
        bool middleResetGesture = false;
        int normalDragSensitivity = 0;
    };

    class SteppedComboBox final : public juce::ComboBox
    {
    public:
        void mouseWheelMove(const juce::MouseEvent&,
                            const juce::MouseWheelDetails& wheel) override
        {
            if (! isEnabled() || getNumItems() <= 0
                || std::abs(wheel.deltaY) < 0.0001f)
                return;
            const int direction = wheel.deltaY > 0.0f ? -1 : 1;
            const auto now = juce::Time::getMillisecondCounter();
            if (direction == lastWheelDirection
                && now - lastWheelTimeMs < 100u)
                return;
            lastWheelDirection = direction;
            lastWheelTimeMs = now;
            const int current = getSelectedItemIndex();
            const int next = current < 0
                ? (direction > 0 ? 0 : getNumItems() - 1)
                : juce::jlimit(0, getNumItems() - 1, current + direction);
            if (next != getSelectedItemIndex())
                setSelectedItemIndex(next, juce::sendNotificationSync);
        }
    private:
        juce::uint32 lastWheelTimeMs = 0;
        int lastWheelDirection = 0;
    };

    class PresetDisplayLabel final : public juce::Label
    {
    public:
        std::function<void(int)> onStep;
        std::function<void()> onShowMenu;
        void paint(juce::Graphics&) override;
        void mouseDown(const juce::MouseEvent&) override;
        void mouseWheelMove(const juce::MouseEvent&,
                            const juce::MouseWheelDetails&) override;
    private:
        juce::uint32 lastWheelTimeMs = 0;
        int lastWheelDirection = 0;
    };

    class PresetListBox final : public juce::ListBox
    {
    public:
        using juce::ListBox::ListBox;
        std::function<bool(int)> onHorizontalStep;
        bool keyPressed(const juce::KeyPress& key) override
        {
            int direction = 0;
            if (key.getKeyCode() == juce::KeyPress::leftKey)
                direction = -1;
            else if (key.getKeyCode() == juce::KeyPress::rightKey)
                direction = 1;
            if (direction != 0 && onHorizontalStep != nullptr
                && onHorizontalStep(direction))
                return true;
            return juce::ListBox::keyPressed(key);
        }
    };

    class ParameterDragLabel final : public juce::Label
    {
    public:
        std::function<juce::String()> parameterIdProvider;
        bool dragHandleOnly = false;
        bool dragHandleRight = false;
        void setTargetAppearance(bool assigned, juce::Colour accent);
        void refreshThemeColour();
        void paint(juce::Graphics&) override;
        void mouseDrag(const juce::MouseEvent&) override;
    private:
        bool targetAssigned = false;
        juce::Colour targetAccent { 0xff34d6c6 };
    };

    struct Dial
    {
        PrecisionSlider slider;
        ParameterDragLabel label;
        std::unique_ptr<SliderAttachment> attachment;
        juce::String help;
        juce::String parameterId;
    };

    class SequencerPanel;
    class MidiLearnOverlay;
    class FolderTreeItem;
    class LookAndFeel final : public juce::LookAndFeel_V4, public templateTheme::PaletteProvider
    {
    public:
        explicit LookAndFeel(bool compactPopupFont = false, bool zoomPopup = false);
        void setThemePalette(const templateTheme::Palette& palette);
        const templateTheme::Palette& getThemePalette() const noexcept override { return *componentPalette; }
        juce::Label* createSliderTextBox(juce::Slider&) override;
        juce::Slider::SliderLayout getSliderLayout(juce::Slider&) override;
        void drawLabel(juce::Graphics&, juce::Label&) override;
        void drawComboBox(juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
        void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
        void drawComboBoxTextWhenNothingSelected(juce::Graphics&, juce::ComboBox&, juce::Label&) override;
        juce::Font getPopupMenuFont() override;
        void getIdealPopupMenuSectionHeaderSizeWithOptions(const juce::String&, int, int&, int&, const juce::PopupMenu::Options&) override;
        juce::Font getComboBoxFont(juce::ComboBox&) override;
        void drawRotarySlider(juce::Graphics&, int, int, int, int,
                              float, float, float, juce::Slider&) override;
        void drawLinearSlider(juce::Graphics&, int, int, int, int,
                              float, float, float,
                              juce::Slider::SliderStyle,
                              juce::Slider&) override;
        void drawToggleButton(juce::Graphics&, juce::ToggleButton&,
                              bool, bool) override;
        void drawPopupMenuItem(juce::Graphics&,
                               const juce::Rectangle<int>&,
                               bool, bool, bool, bool, bool,
                               const juce::String&, const juce::String&,
                               const juce::Drawable*,
                               const juce::Colour*) override;
        void drawPopupMenuBackground(juce::Graphics&, int, int) override;
        void drawPopupMenuSectionHeader(juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
        juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(
            juce::ComboBox&, juce::Label&) override;
        void setPopupBorderColour(juce::Colour colour)
        {
            popupBorderColour = colour;
        }
        void setPopupBorderColourProvider(std::function<juce::Colour()> provider)
        {
            popupBorderColourProvider = std::move(provider);
        }
        juce::Colour getPopupBorderColour() const
        {
            return popupBorderColourProvider ? popupBorderColourProvider() : popupBorderColour;
        }
    private:
        templateTheme::Palette initialPalette = templateTheme::factoryPalette();
        const templateTheme::Palette* componentPalette = &initialPalette;
        juce::Colour popupBorderColour;
        std::function<juce::Colour()> popupBorderColourProvider;
        bool useCompactPopupFont = false;
        bool useZoomPopup = false;
    };

    DynamisAudioProcessor& processor;
    LookAndFeel lookAndFeel;
    LookAndFeel zoomLookAndFeel { false, true };
    juce::Component content;
    juce::ToggleButton componentThemeButton;
    std::unique_ptr<templateTheme::ComponentThemeEditor> componentThemeEditor;
    std::vector<std::unique_ptr<Dial>> dials;
    std::array<Dial*, 6> compressorDials {};
    std::array<Dial*, 3> compAdvancedDials {};
    std::array<Dial*, 3> compCharacterDials {};
    std::array<Dial*, 5> limiterDials {};
    std::array<Dial*, 8> expanderDials {};
    std::array<Dial*, 2> expDetectorDials {};
    std::array<std::array<Dial*, dynamis::bandControls>, dynamis::bandCount> mbBandDials {};
    std::array<Dial*, dynamis::bandCount> mbMixDials {};
    std::array<Dial*, 2> mbCrossDials {};
    std::array<SteppedComboBox, dynamis::bandCount> mbModeBoxes, mbLinkBoxes;
    std::array<std::unique_ptr<dca::SortedChoiceAttachment>, dynamis::bandCount> mbModeAttachments, mbLinkAttachments;
    SteppedComboBox mbSlopeBox, mbHighSlopeBox;
    std::array<dca::compactRadio::LedLabelToggle, dynamis::expanderKneeWidths.size()> expKneeRadios;
    std::array<dca::compactRadio::LedLabelToggle, dynamis::lookaheadTimesMs.size()> limLookaheadRadios;
    std::array<dca::compactRadio::LedLabelToggle, dynamis::limiterOversamplingFactors.size()> limOversamplingRadios;
    juce::Label expKneeHeading, limLookaheadHeading, limOversamplingHeading;
    std::unique_ptr<dca::SortedChoiceAttachment> mbSlopeAttachment, mbHighSlopeAttachment;
    std::unique_ptr<juce::ParameterAttachment> expKneeAttachment, limLookaheadAttachment, limOversamplingAttachment;
    std::array<dca::compactRadio::LedLabelToggle, dynamis::bandCount> mbBandPowerButtons;
    std::array<juce::ToggleButton, dynamis::bandCount> mbSoloButtons, mbRmsButtons, mbAutoReleaseButtons;
    std::array<std::unique_ptr<juce::ParameterAttachment>, dynamis::bandCount> mbBandPowerAttachments;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, dynamis::bandCount> mbSoloAttachments, mbRmsAttachments, mbAutoReleaseAttachments;
    dca::compactRadio::LedLabelToggle compPowerButton, expPowerButton, limPowerButton, mbPowerButton;
    // Only the three caption surfaces initiate order gestures; each power
    // LED is an independent sibling and retains its own button attachment.
    class FxSelectorButton final : public juce::ToggleButton
    {
    public:
        std::function<void(const juce::MouseEvent&, bool)> onOrderDrag;
        std::function<void(const juce::MouseEvent&)> onOrderDrop;
        void mouseDown(const juce::MouseEvent& event) override
        {
            if (onOrderDrag == nullptr) { juce::ToggleButton::mouseDown(event); return; }
            held = isEnabled() && event.mods.isLeftButtonDown();
            dragged = false;
            if (held) setState(juce::Button::buttonDown);
        }
        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (onOrderDrag == nullptr) { juce::ToggleButton::mouseDrag(event); return; }
            if (!held || (!dragged && event.getDistanceFromDragStart() < 4)) return;
            const bool firstMove = !dragged;
            dragged = true;
            onOrderDrag(event, firstMove);
        }
        void mouseUp(const juce::MouseEvent& event) override
        {
            if (onOrderDrag == nullptr) { juce::ToggleButton::mouseUp(event); return; }
            const bool wasHeld = held, wasDragged = dragged;
            held = dragged = false;
            const bool inside = getLocalBounds().contains(event.getPosition());
            setState(inside ? juce::Button::buttonOver : juce::Button::buttonNormal);
            if (!wasHeld) return;
            if (wasDragged)
            {
                if (onOrderDrop != nullptr) onOrderDrop(event);
            }
            else if (inside && isEnabled()) triggerClick();
        }
    private:
        bool held = false, dragged = false;
    };
    FxSelectorButton compViewButton, expViewButton, limViewButton, multibandTabButton;
    juce::ToggleButton expGateButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compPowerAttachment, expPowerAttachment, limPowerAttachment, mbPowerAttachment, expGateAttachment;
    juce::ToggleButton compRmsButton, compAutoButton, compAutoReleaseButton, compExternalButton, limAutoButton, limTruePeakButton, expExternalButton, expRmsButton, expAutoReleaseButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> compRmsAttachment, compAutoAttachment, compAutoReleaseAttachment, compExternalAttachment, limAutoAttachment, limTruePeakAttachment, expExternalAttachment, expRmsAttachment, expAutoReleaseAttachment;
    juce::ToggleButton sidechainListenButton, deltaButton;
    bool graphWasActive = false;
    bool selectedFxDisplayActive() const noexcept
    {
        return bypassButton.getToggleState() && (fxView == FxView::compressor ? compPowerButton.getToggleState()
            : fxView == FxView::expander ? expPowerButton.getToggleState()
            : fxView == FxView::limiter ? limPowerButton.getToggleState() : mbPowerButton.getToggleState());
    }
    static constexpr int fxSelectorStart = 340, fxSelectorWidth = 58, fxSelectorPitch = 72;
    static juce::Rectangle<int> fxSelectorSlot(int slot) noexcept
    {
        return { fxSelectorStart + slot * fxSelectorPitch, 13, fxSelectorWidth, 26 };
    }
    int currentFxOrder() const noexcept;
    void layoutFxSelectors();
    void moveFxOrderDrag(const juce::MouseEvent&, dynamis::FxStage, bool firstMove);
    void finishFxOrderDrag(const juce::MouseEvent&);
    void cancelFxOrderDrag();
    int fxOrderShown = -1, fxDragChoice = -1, fxDragFrom = -1, fxDragTo = -1;
    juce::Point<int> fxDragPoint;
    juce::Image fxDragImage;
    using FxView = DynamisAudioProcessor::FxView;
    FxView fxView = FxView::compressor;
    void selectFxView(FxView view);
    Dial* mixDial = nullptr;
    Dial* outputDial = nullptr;
    Dial* themeDial = nullptr;
    Dial* browserMixDial = nullptr;
    std::unique_ptr<juce::Drawable> logoDrawable;
    juce::Rectangle<float> logoVisibleFraction { 0.0f, 0.0f, 1.0f, 1.0f };
    juce::Image backgroundImage;
    juce::Label versionLabel;
    juce::Label logoHitArea;
    // Keep the larger paint bounds for the glow, but only the visible power
    // circle is interactive. Use the same diameter property as the renderer.
    class BypassToggle final : public juce::ToggleButton
    {
    public:
        bool hitTest(int x, int y) override
        {
            if (!juce::ToggleButton::hitTest(x, y))
                return false;
            const auto centre = getLocalBounds().toFloat().getCentre();
            const float radius = 0.5f * static_cast<float>(
                getProperties().getWithDefault("ledDiameter", 24.0f));
            const float dx = static_cast<float>(x) - centre.x;
            const float dy = static_cast<float>(y) - centre.y;
            return dx * dx + dy * dy <= radius * radius;
        }
    };
    BypassToggle bypassButton;
    std::unique_ptr<juce::ParameterAttachment> bypassAttachment;
    juce::ToggleButton mixLockButton;
    juce::ToggleButton presetBrowserButton;
    juce::ToggleButton previousPresetButton;
    juce::ToggleButton nextPresetButton;
    PresetDisplayLabel currentPresetLabel;
    juce::TreeView presetFolderTree;
    PresetListBox presetList { "Preset list", this };
    juce::Label presetFolderLabel;
    juce::Label presetListLabel;
    juce::ToggleButton presetSaveButton;
    juce::ToggleButton presetSaveAsButton;
    juce::ToggleButton presetOpenFolderButton;
    juce::ToggleButton midiLearnButton;
    juce::ToggleButton randomButton { "!!!" };
    juce::ToggleButton sequencerButton { "SEQ" };
    juce::ToggleButton sequencerPowerButton;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sequencerPowerAttachment;
    std::array<std::unique_ptr<SequencerPanel>, templatefx::sequencer::bankCount> sequencerPanels;
    SequencerPanel* sequencerPanel = nullptr;
    std::unique_ptr<MidiLearnOverlay> midiLearnOverlay;
    void setMidiLearnOpen(bool);
    std::unique_ptr<FolderTreeItem> presetFolderRoot;
    std::unique_ptr<juce::FileChooser> presetFileChooser;
    std::unique_ptr<juce::AlertWindow> presetFolderNameWindow;
    std::unique_ptr<juce::AlertWindow> presetOverwriteWindow;
    std::unique_ptr<juce::AlertWindow> presetDeleteWindow;
    juce::Array<juce::File> visiblePresetFiles;
    juce::File selectedPresetFolder;
    juce::File currentPresetFile;
    juce::File copiedPresetFile;
    juce::StringArray favouritePresetPaths;
    juce::Label information;

    static constexpr int designWidth = 926;
    static constexpr int collapsedDesignHeight = 276;
    static constexpr int expandedDesignHeight = 530;
    int activeDesignHeight() const noexcept
    {
        return sequencerOpen ? expandedDesignHeight : collapsedDesignHeight;
    }

    Dial* addDial(const char*, const char*, const char*,
                  bool attachToParameter = true);
    bool restoreDialFromSavedState(Dial&);
    void updateContextSensitiveHelp();
    juce::Colour themeAccent() const;
    juce::Colour colourBarColour() const;
    void refreshComponentTheme();
    void paintPanelSurround(juce::Graphics&, juce::Rectangle<float>, float globalY) const;
    void setPresetBrowserOpen(bool);
    void updatePresetBrowserVisibility();
    void rebuildPresetFolderTree();
    void selectPresetFolder(const juce::File&);
    void selectFavouritePresets();
    void refreshPresetList();
    void updatePresetNavigationDisplay();
    void setSequencerOpen(bool);
    void showZoomMenu();
    void setZoomPercent(int);
    void updateZoomLimits();
    void updateSequencerTargetHighlights();
    void updateAnimatedParameterDisplays();
    void randomiseEffectParameters();
    bool handlePresetCursorKey(int direction);
    void stepPreset(int direction);
    void showPresetQuickMenu();
    void loadPresetFile(const juce::File&);
    void loadPresetAtBrowserCell(int row, int column);
    void showPresetContextMenu(const juce::File&, juce::Point<int>);
    void confirmDeletePreset(const juce::File&);
    void showPresetFolderContextMenu(const juce::File&, bool,
                                     juce::Point<int>);
    void copyPreset(const juce::File&);
    void pastePresetIntoFolder(const juce::File&);
    void showCreatePresetFolderDialog(const juce::File&);
    void confirmDeletePresetFolder(const juce::File&);
    juce::Array<juce::File> favouritePresetFiles() const;
    juce::Array<juce::File> navigationPresetFiles() const;
    bool isPresetFavourite(const juce::File&) const;
    void togglePresetFavourite(const juce::File&);
    void loadFavouritePresets();
    void saveFavouritePresets() const;
    void saveCurrentPreset();
    void requestPresetSave(const juce::File&, bool saveAs);
    void writePresetFile(const juce::File&, bool saveAs, bool overwriteConfirmed);
    void showPresetSaveAs();
    int getNumRows() override;
    void paintListBoxItem(int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked(int, const juce::MouseEvent&) override;
    void returnKeyPressed(int) override;
    void selectedRowsChanged(int) override;
    void timerCallback() override;
    void saveInterfaceSettings() const;

    bool zoomReady = false, zoomMenuOpen = false, closingEditor = false;
    bool presetChooserActive = false;
    int observedEditorWidth = designWidth;
    std::uint64_t observedThemeRevision = 0;
    int stableSettingsTicks = 0;
    bool settingsDirty = false;
    bool restoringLockedMix = false;
    double lockedMixValue = 35.0;
    bool presetBrowserOpen = false;
    bool favouritesViewSelected = false;
    bool sequencerOpen = false;
    bool previousPresetKeyDown = false;
    bool nextPresetKeyDown = false;
    int selectedPresetBrowserColumn = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DynamisAudioProcessorEditor)
};
