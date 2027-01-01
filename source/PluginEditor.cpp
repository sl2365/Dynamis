#include "PluginEditor.h"
#include "ThemeBackdrop.h"
#include "MidiLearnIcon.h"
#include "CompactRadioStyle.h"
#include "SharedHeaderLayout.h"
#include <BinaryData.h>
#include <algorithm>
#include <cmath>
#include <iterator>

namespace
{
const juce::Colour knobTrackColour(0xff343940);
const juce::Colour knobBodyColour(0xff2b3036);
const juce::Colour knobLabelColour(0xff8d949e);
const juce::Colour knobValueColour(knobLabelColour.brighter(0.18f));
const juce::Colour controlAccentColour(0xff65cbb9);
const juce::Colour knobIndicatorColour(0xffd2b84f);
const juce::Colour bipolarLedColour(0xffd96b72);
const juce::Colour unipolarNegativeLedColour(0xff8f68cf);
const juce::Colour powerLedColour(0xff82d16a);
const juce::Colour presetAccentColour(0xff72b9a9);
// One disabled text shade for all sequencer captions and values, including
// JUCE's internal slider/combobox labels. Keep geometry opacity separate.
constexpr float sequencerDisabledOpacity = 0.48f;
bool sequencerDimmed(juce::Component& component)
{
    for (auto* current = &component; current != nullptr; current = current->getParentComponent())
        if (static_cast<bool>(current->getProperties().getWithDefault("sequencerDimmed", false)))
            return true;
    return false;
}
juce::Colour sequencerDisabledText(juce::Component& component)
{
    const auto& palette = templateTheme::getPalette(component.getLookAndFeel());
    return templateTheme::colour(palette, templateTheme::sequencerPanelBackground).interpolatedWith(
        templateTheme::colour(palette, templateTheme::text), sequencerDisabledOpacity);
}
struct ScopedSequencerGraphicsDim
{
    juce::Graphics& graphics;
    bool dim;
    ScopedSequencerGraphicsDim(juce::Graphics& g, juce::Component& component)
        : graphics(g), dim(sequencerDimmed(component))
    { if (dim) graphics.beginTransparencyLayer(sequencerDisabledOpacity); }
    ~ScopedSequencerGraphicsDim() { if (dim) graphics.endTransparencyLayer(); }
};
// Shared discrete LED renderer. Index zero is the first illuminated cell:
// bottom for signal peaks, top for vertical GR, left for horizontal GR.
// Cells occupy the same dB scale as the former continuous meter.
void paintDynamicsMeter(juce::Graphics& g, const templateTheme::Palette& palette,
                        juce::Rectangle<float> bounds, float fraction,
                        bool gainReduction, bool horizontal = false,
                        bool overload = false, bool enabled = true, float heldFraction = 0.0f,
                        bool boost = false, bool heldBoost = false)
{
    const int count = horizontal ? 18 : 30;
    const float extent = horizontal ? bounds.getWidth() : bounds.getHeight();
    const float pitch = extent / static_cast<float>(count);
    constexpr float gap = 1.2f;
    const int lit = std::isfinite(fraction)
        ? static_cast<int>(std::ceil(juce::jlimit(0.0f, 1.0f, fraction)
                                     * static_cast<float>(count))) : 0;
    const int heldCell = enabled && std::isfinite(heldFraction) && heldFraction > 0.0f
        ? juce::jlimit(0, count - 1, static_cast<int>(std::ceil(juce::jlimit(0.0f, 1.0f, heldFraction)
                                    * static_cast<float>(count))) - 1) : -1;
    const auto background = templateTheme::colour(palette, templateTheme::meterBackground);
    const auto signal = templateTheme::colour(palette, templateTheme::meterSignal);
    const auto warning = templateTheme::colour(palette, templateTheme::meterWarning);
    const auto clip = templateTheme::colour(palette, templateTheme::meterClip);
    const auto reduction = templateTheme::colour(palette, templateTheme::meterReduction);
    const auto holdHighlight = templateTheme::colour(palette, templateTheme::meterHoldHighlight);
    g.setColour(background);
    g.fillRect(bounds);
    for (int i = 0; i < count; ++i)
    {
        const float index = static_cast<float>(i);
        auto colour = gainReduction ? (boost ? signal : reduction)
            : signal.interpolatedWith(warning, juce::jlimit(0.0f, 1.0f,
                  (index / static_cast<float>(count) - 0.7f) / 0.2f));
        const bool clippedCell = !gainReduction && i == count - 1 && (overload || heldFraction > 1.0f);
        if (clippedCell) colour = clip;
        const float intensity = i < lit && enabled ? 1.0f : enabled ? 0.15f : 0.07f;
        const auto marker = gainReduction ? (heldBoost ? signal : reduction) : colour;
        g.setColour(i == heldCell
            ? (clippedCell ? clip.brighter(0.25f)
                           : marker.interpolatedWith(holdHighlight, 0.65f))
            : background.interpolatedWith(colour, intensity));
        const float position = index * pitch + gap * 0.5f;
        if (horizontal)
            g.fillRect(bounds.getX() + position, bounds.getY(),
                       pitch - gap, bounds.getHeight());
        else
            g.fillRect(bounds.getX(), gainReduction ? bounds.getY() + position
                       : bounds.getBottom() - position - (pitch - gap),
                       bounds.getWidth(), pitch - gap);
    }
}

constexpr auto presetFileExtension = ".dynamispreset";
constexpr auto sequencerTargetDragPrefix = "dynamis-sequencer-target:";

class CircularTextToggle final : public juce::ToggleButton
{
public:
    bool hitTest(int x, int y) override
    {
        if (!juce::ToggleButton::hitTest(x, y)) return false;
        const auto centre = getLocalBounds().toFloat().getCentre();
        const float dx = static_cast<float>(x) - centre.x;
        const float dy = static_cast<float>(y) - centre.y;
        const float radius = 0.5f * static_cast<float>(juce::jmin(getWidth(), getHeight()));
        return dx * dx + dy * dy <= radius * radius;
    }
};

// Horizontal chain ends, with a separate floating centre link.
void drawLinkGlyph(juce::Graphics& g, juce::Rectangle<float> bounds, bool linked)
{
    const auto c = bounds.getCentre();
    const float scale = juce::jmin(bounds.getWidth(), bounds.getHeight()) / 18.0f;
    juce::Path sides;
    sides.startNewSubPath(c.x - 2.5f * scale, c.y - 3.8f * scale);
    sides.lineTo(c.x - 4.0f * scale, c.y - 3.8f * scale);
    sides.cubicTo(c.x - 8.5f * scale, c.y - 3.8f * scale,
                  c.x - 8.5f * scale, c.y + 3.8f * scale,
                  c.x - 4.0f * scale, c.y + 3.8f * scale);
    sides.lineTo(c.x - 2.5f * scale, c.y + 3.8f * scale);
    sides.startNewSubPath(c.x + 2.5f * scale, c.y - 3.8f * scale);
    sides.lineTo(c.x + 4.0f * scale, c.y - 3.8f * scale);
    sides.cubicTo(c.x + 8.5f * scale, c.y - 3.8f * scale,
                  c.x + 8.5f * scale, c.y + 3.8f * scale,
                  c.x + 4.0f * scale, c.y + 3.8f * scale);
    sides.lineTo(c.x + 2.5f * scale, c.y + 3.8f * scale);
    g.strokePath(sides, juce::PathStrokeType(1.6f * scale,
        juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    if (linked)
    {
        juce::Path middle;
        middle.startNewSubPath(c.x - 2.0f * scale, c.y);
        middle.lineTo(c.x + 2.0f * scale, c.y);
        g.strokePath(middle, juce::PathStrokeType(1.6f * scale,
            juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

// Match Afterglow v1.98.6 circular Link artwork and themed button colours.
void paintCircularLinkButton(juce::Graphics& g, juce::ToggleButton& button,
                         bool active, bool enabled, bool highlighted, bool down)
{
    auto& lf = button.getLookAndFeel();
    const auto bounds = button.getLocalBounds().toFloat();
    const auto circle = bounds.reduced(0.5f);
    auto fill = templateTheme::ink(lf, active && enabled
        ? juce::Colour(0xff47432c) : juce::Colour(0xff242a30));
    if (highlighted && enabled) fill = fill.brighter(0.10f);
    if (down && enabled) fill = fill.darker(0.15f);
    g.setColour(fill);
    g.fillEllipse(circle);
    g.setColour(templateTheme::ink(lf, active && enabled
        ? knobIndicatorColour : (highlighted ? knobLabelColour : juce::Colour(0xff59616a))));
    g.drawEllipse(circle, 1.0f);
    g.setColour(templateTheme::ink(lf, enabled
        ? (active ? knobIndicatorColour : knobValueColour)
        : knobLabelColour).withAlpha(enabled ? 1.0f : 0.5f));
    drawLinkGlyph(g, bounds.reduced(2.5f), active);
}

juce::String parameterHelp(const juce::String& title,
                           const juce::String& description)
{
    // Use a single line where possible; let the existing two-line fitted
    // label handle longer descriptions. Normalize embedded line breaks.
    return title.toUpperCase() + " | "
        + description.replaceCharacters("\r\n", "  ").trim();
}

juce::Array<juce::File> presetFilesInFolder(const juce::File& folder)
{
    juce::Array<juce::File> files;
    if (! folder.isDirectory())
        return files;

    folder.findChildFiles(files, juce::File::findFiles, false);
    files.removeIf([](const juce::File& file)
    {
        return ! file.hasFileExtension(presetFileExtension);
    });
    std::sort(files.begin(), files.end(),
              [](const juce::File& first, const juce::File& second)
              {
                  return first.getFileNameWithoutExtension().compareNatural(
                             second.getFileNameWithoutExtension(), true) < 0;
              });
    return files;
}

juce::Path makeStarPath(juce::Rectangle<float> bounds)
{
    juce::Path path;
    const auto centre = bounds.getCentre();
    const float outerRadius = 0.5f * juce::jmin(bounds.getWidth(),
                                                bounds.getHeight());
    const float innerRadius = outerRadius * 0.43f;
    for (int point = 0; point < 10; ++point)
    {
        const float radius = (point % 2 == 0) ? outerRadius : innerRadius;
        const float angle = -juce::MathConstants<float>::halfPi
            + static_cast<float>(point)
                * juce::MathConstants<float>::pi / 5.0f;
        const juce::Point<float> position(
            centre.x + std::cos(angle) * radius,
            centre.y + std::sin(angle) * radius);
        if (point == 0)
            path.startNewSubPath(position);
        else
            path.lineTo(position);
    }
    path.closeSubPath();
    return path;
}

struct InterfaceSettings
{
    bool sequencerOpen = false;
    bool sequencerAnimate = false;
};

InterfaceSettings loadInterfaceSettings()
{
    InterfaceSettings settings;
    const auto file = DynamisAudioProcessor::getSettingsDirectory()
        .getChildFile("Settings.ini");
    if (! file.existsAsFile())
        return settings;

    juce::StringArray lines;
    lines.addLines(file.loadFileAsString());
    bool inGuiSection = false;
    for (auto line : lines)
    {
        line = line.trim();
        if (line.startsWithChar('['))
        {
            inGuiSection = line.equalsIgnoreCase("[GUI]");
            continue;
        }
        if (! inGuiSection)
            continue;

        const int separator = line.indexOfChar('=');
        if (separator <= 0)
            continue;
        const auto key = line.substring(0, separator).trim();
        const auto value = line.substring(separator + 1).trim();
        if (key.equalsIgnoreCase("SequencerOpen"))
            settings.sequencerOpen = value.getIntValue() != 0;
        else if (key.equalsIgnoreCase("SequencerAnimate"))
            settings.sequencerAnimate = value.getIntValue() != 0;
    }
    return settings;
}

class PresetPopupList final : public juce::PopupMenu::CustomComponent,
                              private juce::ListBoxModel
{
public:
    PresetPopupList(juce::Array<juce::File> filesToUse,
                    const juce::File& currentFile,
                    const templateTheme::Palette& paletteToUse,
                    std::function<void(const juce::File&)> selectionCallback)
        : juce::PopupMenu::CustomComponent(false),
          files(std::move(filesToUse)),
          palette(paletteToUse),
          onSelected(std::move(selectionCallback)),
          list("Preset quick list", this)
    {
        list.setRowHeight(rowHeight);
        list.setColour(juce::ListBox::backgroundColourId,
                       templateTheme::colour(palette,templateTheme::menuBackground));
        list.setColour(juce::ListBox::outlineColourId,
                       juce::Colours::transparentBlack);
        list.setOutlineThickness(0);
        addAndMakeVisible(list);
        list.updateContent();

        const int currentRow = files.indexOf(currentFile);
        if (currentRow >= 0)
        {
            list.selectRow(currentRow, false, false);
            rowToReveal = currentRow;
        }
    }

    void getIdealSize(int& idealWidth, int& idealHeight) override
    {
        idealWidth = 224;
        idealHeight = juce::jmax(1, juce::jmin(maximumVisibleRows,
                                               files.size())) * rowHeight + 4;
    }

    void resized() override
    {
        // Leave the same two-pixel frame visible as the Mode and Type menus.
        list.setBounds(getLocalBounds().reduced(2));
        if (rowToReveal >= 0)
        {
            list.scrollToEnsureRowIsOnscreen(rowToReveal);
            rowToReveal = -1;
        }
    }

private:
    int getNumRows() override
    {
        return files.size();
    }

    void paintListBoxItem(int row, juce::Graphics& g, int width, int height,
                          bool rowIsSelected) override
    {
        if (! juce::isPositiveAndBelow(row, files.size()))
            return;

        if (rowIsSelected)
        {
            g.setColour(templateTheme::mapColour(palette, juce::Colour(0xff2a3037)));
            g.fillRoundedRectangle(3.0f, 1.0f,
                                   static_cast<float>(width - 6),
                                   static_cast<float>(height - 2), 2.0f);
        }

        g.setColour(rowIsSelected
            ? templateTheme::mapColour(palette, knobIndicatorColour).brighter(0.28f)
            : templateTheme::mapColour(palette, knobValueColour));
        g.setFont(getLookAndFeel().getPopupMenuFont());
        g.drawFittedText(files.getReference(row).getFileNameWithoutExtension(),
                         8, 0, juce::jmax(0, width - 16), height,
                         juce::Justification::centredLeft, 1, 0.75f);
    }

    void listBoxItemClicked(int row, const juce::MouseEvent&) override
    {
        chooseRow(row);
    }

    void returnKeyPressed(int row) override
    {
        chooseRow(row);
    }

    void chooseRow(int row)
    {
        if (! juce::isPositiveAndBelow(row, files.size()))
            return;

        if (onSelected)
            onSelected(files.getReference(row));
        triggerMenuItem();
    }

    static constexpr int rowHeight = 20;
    static constexpr int maximumVisibleRows = 20;
    juce::Array<juce::File> files;
    const templateTheme::Palette& palette;
    std::function<void(const juce::File&)> onSelected;
    juce::ListBox list;
    int rowToReveal = -1;
};
}

class DynamisAudioProcessorEditor::FolderTreeItem final
    : public juce::TreeViewItem
{
public:
    FolderTreeItem(juce::File directoryToUse,
                   std::function<void(const juce::File&, bool)>
                       selectionCallback,
                   std::function<void(const juce::File&, bool,
                                      juce::Point<int>)> contextCallback,
                   bool favouriteItem = false,
                   int depth = 0)
        : directory(std::move(directoryToUse)),
          onSelected(std::move(selectionCallback)),
          onContext(std::move(contextCallback)),
          isFavouriteItem(favouriteItem)
    {
        if (isFavouriteItem || depth >= 32)
            return;

        if (depth == 0)
            addSubItem(new FolderTreeItem(
                directory, onSelected, onContext, true, depth + 1));

        juce::Array<juce::File> childDirectories;
        directory.findChildFiles(childDirectories, juce::File::findDirectories,
                                 false);
        std::sort(childDirectories.begin(), childDirectories.end(),
                  [](const juce::File& first, const juce::File& second)
                  {
                      return first.getFileName().compareNatural(
                                 second.getFileName(), true) < 0;
                  });
        for (const auto& child : childDirectories)
            if (! child.isSymbolicLink())
                addSubItem(new FolderTreeItem(
                    child, onSelected, onContext, false, depth + 1));
    }

    bool mightContainSubItems() override
    {
        return getNumSubItems() > 0;
    }

    juce::String getUniqueName() const override
    {
        return isFavouriteItem
            ? directory.getFullPathName() + "::Favourites"
            : directory.getFullPathName();
    }

    int getItemHeight() const override
    {
        return 22;
    }

    void paintItem(juce::Graphics& g, int width, int height) override
    {
        if (isSelected())
        {
            g.setColour(templateTheme::ink(*this, presetAccentColour).withAlpha(0.30f));
            g.fillRoundedRectangle(0.0f, 1.0f, static_cast<float>(width),
                                   static_cast<float>(height - 2), 3.0f);
        }

        if (isFavouriteItem)
        {
            g.setColour(isSelected() ? templateTheme::ink(*this, knobIndicatorColour)
                                     : templateTheme::ink(*this, knobLabelColour).brighter(0.12f));
            g.fillPath(makeStarPath({ 2.0f,
                static_cast<float>(height) * 0.5f - 6.0f,
                12.0f, 12.0f }));
        }
        else
        {
            const auto folderBounds = juce::Rectangle<float>(
                2.0f, static_cast<float>(height) * 0.5f - 5.0f,
                13.0f, 10.0f);
            g.setColour(isSelected() ? templateTheme::ink(*this, knobIndicatorColour)
                                     : templateTheme::ink(*this, knobLabelColour).brighter(0.12f));
            g.fillRoundedRectangle(folderBounds, 1.5f);
            g.fillRect(folderBounds.getX() + 1.5f,
                       folderBounds.getY() - 2.0f, 5.0f, 3.0f);
        }
        g.setColour(isSelected() ? juce::Colours::white
                                 : templateTheme::ink(*this, knobValueColour));
        g.setFont(juce::Font(juce::FontOptions(11.0f)));
        g.drawFittedText(isFavouriteItem ? "Favourites"
                                         : directory.getFileName(),
                         21, 0, juce::jmax(0, width - 24), height,
                         juce::Justification::centredLeft, 1);
    }

    void itemSelectionChanged(bool isNowSelected) override
    {
        if (isNowSelected && onSelected)
            onSelected(directory, isFavouriteItem);
        repaintItem();
    }

    void itemClicked(const juce::MouseEvent& event) override
    {
        if (event.mods.isPopupMenu() && onContext)
            onContext(directory, isFavouriteItem,
                      event.getScreenPosition());
    }

    FolderTreeItem* findItemForDirectory(const juce::File& target,
                                         bool findFavourites = false)
    {
        if (isFavouriteItem == findFavourites
            && (findFavourites || directory == target))
            return this;

        for (int index = 0; index < getNumSubItems(); ++index)
            if (auto* child = dynamic_cast<FolderTreeItem*>(getSubItem(index)))
                if (auto* match = child->findItemForDirectory(
                        target, findFavourites))
                    return match;
        return nullptr;
    }

private:
    juce::File directory;
    std::function<void(const juce::File&, bool)> onSelected;
    std::function<void(const juce::File&, bool, juce::Point<int>)> onContext;
    bool isFavouriteItem = false;
};

namespace
{
void setParameterActualValue(juce::RangedAudioParameter* parameter,
                             float actualValue)
{
    if (parameter == nullptr)
        return;
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost(parameter->convertTo0to1(actualValue));
    parameter->endChangeGesture();
}
}

class DynamisAudioProcessorEditor::SequencerPanel final
    : public juce::Component
{
public:
    class StepGrid final : public juce::Component,
                           public juce::SettableTooltipClient
    {
    public:
        StepGrid(DynamisAudioProcessor& audioProcessor,
                 LookAndFeel& sharedLookAndFeelToUse,
                 LookAndFeel& compactLookAndFeelToUse,
                 std::function<void(const juce::String&)> helpCallback, int bank)
            : processor(audioProcessor), bankIndex(bank),
              sharedPopupLookAndFeel(sharedLookAndFeelToUse),
              compactPopupLookAndFeel(compactLookAndFeelToUse), stepHelp(std::move(helpCallback))
        {
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                steps[static_cast<size_t>(step)]
                    = processor.parameters.getParameter(
                        templatefx::sequencer::stepParameterId(step, bankIndex));
                gateSteps[static_cast<size_t>(step)]
                    = processor.parameters.getParameter(
                        templatefx::sequencer::gateStepParameterId(step));
            }
            masterPower = processor.parameters.getRawParameterValue("sequencerMasterEnabled");
            bankPower = processor.parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerEnabled", bankIndex));
            gateModeValue = processor.parameters.getRawParameterValue("sequencerGateMode");
            start = processor.parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerStart", bankIndex));
            end = processor.parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerEnd", bankIndex));
            peak = processor.parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerPeak", bankIndex));
            move = processor.parameters.getRawParameterValue(templatefx::sequencer::bankId("sequencerMove", bankIndex));
            attack = processor.parameters.getRawParameterValue(
                templatefx::sequencer::bankId("sequencerAttack", bankIndex));
            release = processor.parameters.getRawParameterValue(
                templatefx::sequencer::bankId("sequencerRelease", bankIndex));
            setMouseCursor(juce::MouseCursor::NormalCursor);
            setTooltip("Click or drag vertically to set the sequencer steps; scroll to adjust; hold Shift before dragging or scrolling for fine adjustment");
        }

        void setAccent(juce::Colour colour)
        {
            accent = colour;
            repaint();
        }

        void setPolarityMode(int newMode)
        {
            newMode = juce::jlimit(0, 2, newMode);
            if (polarityMode == newMode)
                return;

            polarityMode = newMode;
            repaint();
        }

        void paint(juce::Graphics& graphics) override
        {
            const auto whole = getLocalBounds().toFloat();
            graphics.setColour(templateTheme::ink(*this, juce::Colour(0xff10151a)));
            graphics.fillRoundedRectangle(whole, 5.0f);
            const auto graph = graphBounds();
            const float columnWidth = graph.getWidth()
                                    / templatefx::sequencer::stepCount;
            const bool isBipolar = polarityMode == 1;
            const bool isNegative = polarityMode == 2;
            const int first = juce::jlimit(0, 30,
                juce::roundToInt(start != nullptr ? start->load() : 1.0f) - 1);
            const int last = juce::jlimit(first + 1, 31,
                juce::roundToInt(end != nullptr ? end->load() : 32.0f) - 1);
            // The shared gate row must remain independently visible and editable.
            const bool masterOn = masterPower != nullptr && masterPower->load() >= 0.5f;
            const bool bankOn = masterOn && bankPower != nullptr && bankPower->load() >= 0.5f;
            // Gate processing uses SEQ 1's clock and is bypassed in OFF mode.
            const bool gateOn = gateModeValue != nullptr && juce::roundToInt(gateModeValue->load()) != 3;
            const auto displaySteps = processor.getSequencerDisplaySteps(bankIndex);
            const int active = bankOn ? displaySteps.sequence : -1;
            if (! bankOn)
                graphics.beginTransparencyLayer(0.48f);

            std::array<float, templatefx::sequencer::stepCount> values {};
            float patternMinimum = 1.0f;
            float patternMaximum = 0.0f;
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                const auto index = static_cast<size_t>(step);
                values[index] = steps[index] != nullptr
                    ? steps[index]->convertFrom0to1(steps[index]->getValue())
                    : 1.0f;
                patternMinimum = juce::jmin(patternMinimum, values[index]);
                patternMaximum = juce::jmax(patternMaximum, values[index]);
            }
            const float peakValue = peak != nullptr ? peak->load() : 0.0f;
            const float moveValue = move != nullptr ? move->load() : 0.0f;
            for (auto& value : values)
                value = templatefx::sequencer::applyDepthOffset(
                    value, patternMinimum, patternMaximum,
                    peakValue, moveValue, isBipolar);

            const auto displayedMagnitude = [isBipolar](float canonical)
            {
                return isBipolar ? juce::jlimit(0.0f, 1.0f, canonical)
                    : juce::jlimit(0.0f, 1.0f, 2.0f * canonical - 1.0f);
            };
            const auto displayY = [graph, isBipolar, isNegative,
                                   &displayedMagnitude](float canonical)
            {
                const float displayed = displayedMagnitude(canonical);
                if (isBipolar)
                    return graph.getBottom() - graph.getHeight() * displayed;
                return isNegative ? graph.getY()
                                      + graph.getHeight() * displayed
                                  : graph.getBottom()
                                      - graph.getHeight() * displayed;
            };
            if (isBipolar)
            {
                graphics.setColour(accent.withAlpha(0.22f));
                graphics.drawHorizontalLine(
                    juce::roundToInt(graph.getCentreY()), graph.getX(),
                    graph.getRight());
            }

            graphics.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                const float x = graph.getX() + columnWidth * step;
                const auto cell = juce::Rectangle<float>(
                    x, graph.getY(), columnWidth, graph.getHeight());
                if ((step / 4) % 2 != 0)
                {
                    graphics.setColour(templateTheme::ink(*this, juce::Colour(0x0dffffff)));
                    graphics.fillRect(cell);
                }
                if (step == active)
                {
                    graphics.setColour(accent.withAlpha(0.22f));
                    graphics.fillRect(cell);
                }
                const float displayed = displayedMagnitude(
                    values[static_cast<size_t>(step)]);
                graphics.setColour(accent.withAlpha(
                    step == active ? 0.95f : 0.68f));
                if (isBipolar)
                {
                    const float y = graph.getBottom()
                                  - graph.getHeight() * displayed;
                    graphics.fillRect(x + 1.0f,
                        juce::jmin(y, graph.getCentreY()),
                        juce::jmax(1.0f, columnWidth - 2.0f),
                        std::abs(y - graph.getCentreY()));
                }
                else
                {
                    const float y = displayY(values[static_cast<size_t>(step)]);
                    graphics.fillRect(x + 1.0f,
                        isNegative ? graph.getY() : y,
                        juce::jmax(1.0f, columnWidth - 2.0f),
                        juce::jmax(0.0f, graph.getHeight() * displayed));
                }
                graphics.setColour(templateTheme::ink(*this, juce::Colour(0x553b4650)));
                graphics.drawVerticalLine(juce::roundToInt(x + columnWidth),
                                           graph.getY(), graph.getBottom());
            }

            const float attackValue = juce::jlimit(
                0.0f, 1.0f, attack != nullptr ? attack->load() : 0.0f);
            const float releaseValue = juce::jlimit(
                0.0f, 1.0f, release != nullptr ? release->load() : 0.0f);
            juce::Path envelope;
            constexpr int pointsPerStep = 16;
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                const int previous = (step - 1
                    + templatefx::sequencer::stepCount)
                    % templatefx::sequencer::stepCount;
                for (int point = 0; point <= pointsPerStep; ++point)
                {
                    const float position = static_cast<float>(point)
                                         / static_cast<float>(pointsPerStep);
                    const float value = templatefx::sequencer::transition(
                        values[static_cast<size_t>(previous)],
                        values[static_cast<size_t>(step)], position,
                        attackValue, releaseValue);
                    const float x = graph.getX() + columnWidth
                        * (static_cast<float>(step) + position);
                    const float y = displayY(value);
                    if (step == 0 && point == 0)
                        envelope.startNewSubPath(x, y);
                    else
                        envelope.lineTo(x, y);
                }
            }
            graphics.setColour(templateTheme::ink(*this, juce::Colour(0xb0000000)));
            graphics.strokePath(envelope, juce::PathStrokeType(3.2f));
            graphics.setColour(accent.brighter(0.50f));
            graphics.strokePath(envelope, juce::PathStrokeType(1.35f));
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                if (step >= first && step <= last)
                    continue;
                const float x = graph.getX() + columnWidth * step;
                graphics.setColour(templateTheme::ink(*this, juce::Colour(0xb0101419)));
                graphics.fillRect(x, graph.getY(), columnWidth,
                                  graph.getHeight());
            }
            graphics.setColour(accent.withAlpha(0.72f));
            graphics.drawRoundedRectangle(graph, 4.0f, 1.1f);
            if (! bankOn)
                graphics.endTransparencyLayer();
            graphics.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            graphics.setColour(bankOn ? templateTheme::ink(*this, knobLabelColour)
                                      : sequencerDisabledText(*this));
            for (int step = 0; step < templatefx::sequencer::stepCount; step += 4)
                graphics.drawText(juce::String(step + 1),
                    juce::roundToInt(graph.getX() + columnWidth * step), 0,
                    juce::roundToInt(columnWidth * 4.0f), 12,
                    juce::Justification::centredLeft);

            if (! gateOn)
                graphics.beginTransparencyLayer(0.48f);
            const auto gateColour = processor.sequencerColour(0);
            const int gateActive = gateOn ? displaySteps.gate : -1;
            const int gateFirst = juce::jlimit(0, 30, juce::roundToInt(processor.parameters.getRawParameterValue("sequencerStart")->load()) - 1);
            const int gateLast = juce::jlimit(gateFirst + 1, 31, juce::roundToInt(processor.parameters.getRawParameterValue("sequencerEnd")->load()) - 1);
            const auto gateRow = gateBounds();
            const float gateColumnWidth = gateRow.getWidth()
                                        / templatefx::sequencer::stepCount;
            for (int step = 0; step < templatefx::sequencer::stepCount; ++step)
            {
                const auto index = static_cast<size_t>(step);
                const float x = gateRow.getX() + gateColumnWidth * step;
                const auto cell = juce::Rectangle<float>(
                    x + 1.0f, gateRow.getY(),
                    juce::jmax(1.0f, gateColumnWidth - 2.0f),
                    gateRow.getHeight());
                const auto mode = gateSteps[index] != nullptr
                    ? templatefx::sequencer::gateStepModeFromChoice(
                        gateSteps[index]->convertFrom0to1(
                            gateSteps[index]->getValue()))
                    : templatefx::sequencer::GateStepMode::rest;
                const auto cellAccent = gateColour.withAlpha(
                    step == gateActive ? 0.95f : 0.72f);

                graphics.setColour(templateTheme::ink(*this, juce::Colour(0xff111820)));
                graphics.fillRoundedRectangle(cell, 2.0f);
                if (mode == templatefx::sequencer::GateStepMode::shortStep)
                {
                    auto fill = cell.reduced(2.0f);
                    fill.setWidth(fill.getWidth() * 0.5f);
                    graphics.setColour(cellAccent);
                    graphics.fillRoundedRectangle(fill, 1.5f);
                }
                else if (mode == templatefx::sequencer::GateStepMode::longStep
                         || mode == templatefx::sequencer::GateStepMode::rest)
                {
                    graphics.setColour(cellAccent);
                    graphics.fillRoundedRectangle(cell.reduced(2.0f), 1.5f);
                    if (mode == templatefx::sequencer::GateStepMode::rest)
                    {
                        const auto centre = cell.getCentre();
                        const float halfWidth = cell.getWidth() * 0.22f;
                        const float halfHeight = cell.getHeight() * 0.19f;
                        juce::Path arrow;
                        arrow.startNewSubPath(centre.x - halfWidth, centre.y);
                        arrow.lineTo(centre.x + halfWidth, centre.y);
                        arrow.startNewSubPath(centre.x + halfWidth, centre.y);
                        arrow.lineTo(centre.x + halfWidth - halfHeight,
                                     centre.y - halfHeight);
                        arrow.startNewSubPath(centre.x + halfWidth, centre.y);
                        arrow.lineTo(centre.x + halfWidth - halfHeight,
                                     centre.y + halfHeight);
                        graphics.setColour(templateTheme::ink(*this, juce::Colour(0xff10151a))
                                               .withAlpha(0.88f));
                        graphics.strokePath(
                            arrow, juce::PathStrokeType(1.25f));
                    }
                }

                graphics.setColour(
                    mode == templatefx::sequencer::GateStepMode::off
                        ? templateTheme::ink(*this, knobTrackColour) : cellAccent.brighter(0.18f));
                graphics.drawRoundedRectangle(
                    cell, 2.0f, step == gateActive ? 1.4f : 0.8f);
                if (step < gateFirst || step > gateLast)
                {
                    graphics.setColour(templateTheme::ink(*this, juce::Colour(0xb0101419)));
                    graphics.fillRoundedRectangle(cell, 2.0f);
                }
            }
            if (! gateOn)
                graphics.endTransparencyLayer();
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (event.mods.isPopupMenu())
            {
                if (gateBounds().contains(event.position))
                    showGateMenu();
                else
                    showPatternMenu();
                return;
            }
            lastEditedCell = -1;
            fineStepIndex = -1;
            editingGateRow = gateBounds().contains(event.position);
            if (editingGateRow)
            {
                cycleGateMode(event.position);
                return;
            }
            const auto graph = graphBounds();
            if (event.mods.isShiftDown() && graph.contains(event.position))
            {
                const int step = stepAt(event.position, graph);
                if (auto* parameter = steps[static_cast<std::size_t>(step)])
                {
                    fineStepIndex = step;
                    fineStepAnchor = event.position;
                    fineStepStart = parameter->convertFrom0to1(parameter->getValue());
                    updateStepHelp(event.position);
                }
                return;
            }
            editAt(event.position);
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (editingGateRow)
                return;
            if (fineStepIndex >= 0)
            {
                // Relative precision edit of the selected step, without an
                // absolute jump on mouse-down or editing neighbouring steps.
                const float height = juce::jmax(1.0f, graphBounds().getHeight());
                const float direction = polarityMode == 2 ? -1.0f : 1.0f;
                const float span = polarityMode == 1 ? 1.0f : 0.5f;
                const float minimum = polarityMode == 1 ? 0.0f : 0.5f;
                const float delta = direction * span * 0.2f
                    * (fineStepAnchor.y - event.position.y) / height;
                setParameterActualValue(steps[static_cast<std::size_t>(fineStepIndex)],
                    juce::jlimit(minimum, 1.0f, fineStepStart + delta));
                updateStepHelp(fineStepAnchor);
                repaint();
                return;
            }
            editAt(event.position);
        }

        void mouseUp(const juce::MouseEvent&) override
        {
            lastEditedCell = -1;
            fineStepIndex = -1;
            editingGateRow = false;
        }

        void mouseEnter(const juce::MouseEvent& event) override
        {
            updateStepHelp(event.position);
        }

        void mouseMove(const juce::MouseEvent& event) override
        {
            updateStepHelp(event.position);
        }

        void mouseWheelMove(const juce::MouseEvent& event,
                            const juce::MouseWheelDetails& wheel) override
        {
            const auto graph = graphBounds();
            if (! graph.contains(event.position) || wheel.deltaY == 0.0f)
                return;
            const int step = stepAt(event.position, graph);
            auto* parameter = steps[static_cast<std::size_t>(step)];
            if (parameter == nullptr) return;
            const float minimum = polarityMode == 1 ? 0.0f : 0.5f;
            // Wheel movement follows the visible bar edge in every polarity.
            const float direction = polarityMode == 2 ? -1.0f : 1.0f;
            const float delta = direction * (wheel.deltaY > 0.0f ? 1.0f : -1.0f)
                * (event.mods.isShiftDown() ? 0.005f : 0.025f);
            const float value = parameter->convertFrom0to1(parameter->getValue());
            setParameterActualValue(parameter, juce::jlimit(minimum, 1.0f, value + delta));
            updateStepHelp(event.position);
            repaint();
        }

        void nudge(int direction)
        {
            processor.nudgeSequencerPattern(false, direction, bankIndex);
            repaint();
        }

        void nudgeGates(int direction)
        {
            processor.nudgeSequencerPattern(true, direction);
            repaint();
        }

        std::function<void()> onSaveRequested;

    private:
        static int stepAt(juce::Point<float> position, juce::Rectangle<float> graph)
        {
            return juce::jlimit(0, templatefx::sequencer::stepCount - 1,
                static_cast<int>(std::floor((position.x - graph.getX()) / graph.getWidth()
                    * templatefx::sequencer::stepCount)));
        }

        void updateStepHelp(juce::Point<float> position)
        {
            const auto graph = graphBounds();
            juce::String description("Click or drag vertically to set the sequencer steps; scroll to adjust; hold Shift before dragging or scrolling for fine adjustment");
            if (graph.contains(position))
            {
                const int step = stepAt(position, graph);
                if (auto* parameter = steps[static_cast<std::size_t>(step)])
                {
                    const float canonical = parameter->convertFrom0to1(parameter->getValue());
                    const float value = polarityMode == 1 ? (2.0f * canonical - 1.0f)
                        : juce::jmax(0.0f, 2.0f * canonical - 1.0f) * (polarityMode == 2 ? -1.0f : 1.0f);
                    description += " | Step " + juce::String(step + 1) + ": " + juce::String(value * 100.0f, 1) + "%";
                }
            }
            setTooltip(description);
            if (stepHelp != nullptr) stepHelp(parameterHelp("Steps", description));
        }

        juce::Rectangle<float> graphBounds() const
        {
            const auto gate = gateBounds();
            auto graph = getLocalBounds().toFloat().reduced(5.0f)
                .withTrimmedTop(12.0f);
            graph.setBottom(gate.getY() - 4.0f);
            return graph;
        }

        juce::Rectangle<float> gateBounds() const
        {
            const auto inner = getLocalBounds().toFloat().reduced(5.0f);
            const float columnWidth = inner.getWidth()
                                    / templatefx::sequencer::stepCount;
            const float height = juce::jmax(
                8.0f, std::floor(columnWidth * 0.60f));
            return { inner.getX(), inner.getBottom() - height,
                     inner.getWidth(), height };
        }

        void cycleGateMode(juce::Point<float> position)
        {
            const auto row = gateBounds();
            const int step = juce::jlimit(
                0, templatefx::sequencer::stepCount - 1,
                static_cast<int>(std::floor(
                    (position.x - row.getX()) / row.getWidth()
                        * templatefx::sequencer::stepCount)));
            auto* parameter = gateSteps[static_cast<size_t>(step)];
            if (parameter == nullptr)
                return;
            const int current = static_cast<int>(
                templatefx::sequencer::gateStepModeFromChoice(
                    parameter->convertFrom0to1(parameter->getValue())));
            const int next = (current + 1)
                % (static_cast<int>(
                    templatefx::sequencer::GateStepMode::rest) + 1);
            setParameterActualValue(parameter, static_cast<float>(next));
            repaint();
        }

        void editAt(juce::Point<float> position)
        {
            const auto graph = graphBounds();
            if (! graph.contains(position))
                return;
            const float column = (position.x - graph.getX()) / graph.getWidth()
                               * templatefx::sequencer::stepCount;
            const int step = juce::jlimit(0,
                templatefx::sequencer::stepCount - 1,
                static_cast<int>(std::floor(column)));
            const bool isBipolar = polarityMode == 1;
            const bool isNegative = polarityMode == 2;
            const float displayed = isBipolar
                ? juce::jlimit(0.0f, 1.0f,
                    (graph.getBottom() - position.y) / graph.getHeight())
                : juce::jlimit(0.0f, 1.0f,
                    (isNegative ? position.y - graph.getY()
                                : graph.getBottom() - position.y)
                        / graph.getHeight());
            const float canonical = isBipolar
                ? displayed : 0.5f + 0.5f * displayed;
            setParameterActualValue(steps[static_cast<size_t>(step)],
                                    canonical);
            lastEditedCell = step;
            updateStepHelp(position);
            repaint();
        }

        void showPatternMenu()
        {
            compactPopupLookAndFeel.setPopupBorderColour(
                sharedPopupLookAndFeel.getPopupBorderColour());
            juce::PopupMenu menu;
            menu.setLookAndFeel(&compactPopupLookAndFeel);
            menu.addItem(1, "Zero");
            menu.addItem(2, "Max");
            menu.addItem(3, "Min");
            menu.addItem(4, "Random");
            menu.addSeparator();
            menu.addItem(5, "Reset");
            menu.addItem(6, "Save Sequence...");
            menu.addSeparator();
            menu.addItem(7, "Copy");
            menu.addItem(8, "Paste", clipboardValid);
            const juce::Component::SafePointer<StepGrid> safeThis(this);
            menu.showMenuAsync(
                juce::PopupMenu::Options()
                    .withTargetComponent(this)
                    .withMinimumWidth(128)
                    .withStandardItemHeight(20),
                [safeThis](int result)
                {
                    if (safeThis == nullptr || result == 0)
                        return;
                    auto& grid = *safeThis;
                    const bool isBipolar = grid.polarityMode == 1;
                    if (result >= 1 && result <= 4)
                    {
                        juce::Random random;
                        for (auto* parameter : grid.steps)
                        {
                            const float value = result == 1 ? 0.5f
                                : result == 2 ? 1.0f
                                : result == 3 ? (isBipolar ? 0.0f : 0.5f)
                                : (isBipolar ? random.nextFloat()
                                             : 0.5f
                                                 + 0.5f * random.nextFloat());
                            setParameterActualValue(parameter, value);
                        }
                    }
                    else if (result == 5)
                    {
                        for (int step = 0;
                             step < templatefx::sequencer::stepCount; ++step)
                        {
                            auto* parameter = grid.steps[static_cast<size_t>(step)];
                            const auto saved = grid.processor.getSavedParameterValue(
                                templatefx::sequencer::stepParameterId(step, grid.bankIndex));
                            const float value = saved.has_value()
                                ? *saved
                                : parameter->convertFrom0to1(
                                      parameter->getDefaultValue());
                            setParameterActualValue(parameter, value);
                        }
                    }
                    else if (result == 6
                             && grid.onSaveRequested != nullptr)
                    {
                        grid.onSaveRequested();
                    }
                    else if (result == 7)
                    {
                        for (size_t index = 0; index < grid.steps.size(); ++index)
                            clipboard[index]
                                = grid.steps[index]->convertFrom0to1(
                                    grid.steps[index]->getValue());
                        clipboardValid = true;
                    }
                    else if (result == 8 && clipboardValid)
                    {
                        for (size_t index = 0; index < grid.steps.size(); ++index)
                            setParameterActualValue(grid.steps[index],
                                                    clipboard[index]);
                    }
                    grid.repaint();
                });
        }

        void showGateMenu()
        {
            compactPopupLookAndFeel.setPopupBorderColour(
                sharedPopupLookAndFeel.getPopupBorderColour());
            juce::PopupMenu menu;
            menu.setLookAndFeel(&compactPopupLookAndFeel);
            menu.addItem(1, "Short");
            menu.addItem(2, "Long");
            menu.addItem(3, "Rest");
            menu.addItem(4, "Off");
            menu.addItem(5, "Random");
            menu.addSeparator();
            menu.addItem(6, "Reset");
            menu.addSeparator();
            menu.addItem(7, "Copy");
            menu.addItem(8, "Paste", gateClipboardValid);
            const juce::Component::SafePointer<StepGrid> safeThis(this);
            menu.showMenuAsync(
                juce::PopupMenu::Options()
                    .withTargetComponent(this)
                    .withMinimumWidth(128)
                    .withStandardItemHeight(20),
                [safeThis](int result)
                {
                    if (safeThis == nullptr || result == 0)
                        return;
                    auto& grid = *safeThis;
                    if (result >= 1 && result <= 4)
                    {
                        const std::array<templatefx::sequencer::GateStepMode, 4>
                            modes
                            {
                                templatefx::sequencer::GateStepMode::shortStep,
                                templatefx::sequencer::GateStepMode::longStep,
                                templatefx::sequencer::GateStepMode::rest,
                                templatefx::sequencer::GateStepMode::off
                            };
                        const auto mode = modes[static_cast<size_t>(result - 1)];
                        for (auto* parameter : grid.gateSteps)
                            setParameterActualValue(
                                parameter, static_cast<float>(mode));
                    }
                    else if (result == 5)
                    {
                        juce::Random random;
                        for (auto* parameter : grid.gateSteps)
                            setParameterActualValue(parameter,
                                static_cast<float>(random.nextInt(4)));
                    }
                    else if (result == 6)
                    {
                        for (int step = 0;
                             step < templatefx::sequencer::stepCount; ++step)
                        {
                            auto* parameter = grid.gateSteps[
                                static_cast<size_t>(step)];
                            const auto saved = grid.processor
                                .getSavedParameterValue(
                                    templatefx::sequencer::gateStepParameterId(
                                        step));
                            const float value = saved.has_value()
                                ? *saved
                                : parameter->convertFrom0to1(
                                      parameter->getDefaultValue());
                            setParameterActualValue(parameter, value);
                        }
                    }
                    else if (result == 7)
                    {
                        for (size_t index = 0;
                             index < grid.gateSteps.size(); ++index)
                            gateClipboard[index] = grid.gateSteps[index]
                                ->convertFrom0to1(
                                    grid.gateSteps[index]->getValue());
                        gateClipboardValid = true;
                    }
                    else if (result == 8 && gateClipboardValid)
                    {
                        for (size_t index = 0;
                             index < grid.gateSteps.size(); ++index)
                            setParameterActualValue(grid.gateSteps[index],
                                                    gateClipboard[index]);
                    }
                    grid.repaint();
                });
        }

        DynamisAudioProcessor& processor;
        const int bankIndex;
        LookAndFeel& sharedPopupLookAndFeel;
        LookAndFeel& compactPopupLookAndFeel;
        std::function<void(const juce::String&)> stepHelp;
        std::array<juce::RangedAudioParameter*,
                   templatefx::sequencer::stepCount> steps {};
        std::array<juce::RangedAudioParameter*,
                   templatefx::sequencer::stepCount> gateSteps {};
        std::atomic<float>* masterPower = nullptr;
        std::atomic<float>* bankPower = nullptr;
        std::atomic<float>* gateModeValue = nullptr;
        std::atomic<float>* start = nullptr;
        std::atomic<float>* end = nullptr;
        std::atomic<float>* peak = nullptr;
        std::atomic<float>* move = nullptr;
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* release = nullptr;
        juce::Colour accent { controlAccentColour };
        int polarityMode = 0;
        int lastEditedCell = -1;
        int fineStepIndex = -1;
        juce::Point<float> fineStepAnchor;
        float fineStepStart = 0.5f;
        bool editingGateRow = false;
        inline static std::array<float,
                                 templatefx::sequencer::stepCount> clipboard {};
        inline static bool clipboardValid = false;
        inline static std::array<float,
                                 templatefx::sequencer::stepCount>
            gateClipboard {};
        inline static bool gateClipboardValid = false;
    };

    class TargetList final : public juce::Component,
                             public juce::DragAndDropTarget,
                             public juce::SettableTooltipClient
    {
    public:
        TargetList(DynamisAudioProcessor& audioProcessor,
                   std::function<void(const juce::String&)> helpCallback,
                   std::function<juce::Colour()> themeAccentProvider, int bank)
            : processor(audioProcessor), bankIndex(bank), showHelp(std::move(helpCallback)),
              getThemeAccent(std::move(themeAccentProvider))
        {
            for (int slot = 0; slot < templatefx::sequencer::targetSlotCount;
                 ++slot)
            {
                choices[static_cast<size_t>(slot)]
                    = processor.parameters.getParameter(
                        choiceId(slot));
                enabled[static_cast<size_t>(slot)]
                    = processor.parameters.getParameter(
                        enabledId(slot));
                depths[static_cast<size_t>(slot)]
                    = processor.parameters.getParameter(
                        depthId(slot));
                phases[static_cast<size_t>(slot)]
                    = isEnv() ? nullptr : processor.parameters.getParameter(
                        templatefx::sequencer::targetPhaseParameterId(slot, bankIndex));
            }
            setName("Targets");
            setTooltip(isEnv()?"Drop an effect or sequencer/Gate parameter here. Bipolar target Depth.":"Drop a parameter label here. Left dial: Depth; right dial: Phase.");
        }

        void visitMidiTargetDials(const std::function<void(juce::Component&, const juce::String&, juce::Rectangle<int>, bool)>& visit)
        {
            const auto slots = assignedSlots();
            for (int row = 0; row < visibleRowCount() && row + firstVisibleRow < static_cast<int>(slots.size()); ++row)
            {
                const int slot = slots[static_cast<std::size_t>(row + firstVisibleRow)];
                visit(*this, depthId(slot), dialBounds(row, false), true);
                if(isEnv()) visit(*this,enabledId(slot), {8,26+row*rowHeight,6,6},true);
                if (!isEnv()) visit(*this, templatefx::sequencer::targetPhaseParameterId(slot, bankIndex), dialBounds(row, true), true);
            }
        }

        bool isInterestedInDragSource(const SourceDetails& details) override
        {
            const auto description = details.description.toString();
            if (!description.startsWith(sequencerTargetDragPrefix)) return false;
            const int choice=templatefx::sequencer::targetChoiceForParameter(description.fromFirstOccurrenceOf(sequencerTargetDragPrefix,false,false));
            return isEnv() ? templatefx::sequencer::isEnvelopeDestination(choice) : choice>0;
        }

        void itemDragEnter(const SourceDetails&) override
        {
            dragOver = true;
            repaint();
        }

        void itemDragExit(const SourceDetails&) override
        {
            dragOver = false;
            repaint();
        }

        ~TargetList() override
        {
            closingTargetList = true;
            if(draggedDialParameter!=nullptr) draggedDialParameter->endChangeGesture();
            if (targetDialog != nullptr)
            {
                targetDialog->exitModalState(0);
                targetDialog->setLookAndFeel(nullptr);
                targetDialog.reset();
            }
        }

        void itemDropped(const SourceDetails& details) override
        {
            dropChoice(templatefx::sequencer::targetChoiceForParameter(
                details.description.toString().fromFirstOccurrenceOf(sequencerTargetDragPrefix,false,false)));
        }

        void dropChoice(int requested)
        {
            dragOver=false;
            repaint();
            if (targetDialog != nullptr || requested <= 0) return;
            if (isEnv())
            {
                if (!processor.isEnvelopeTargetAssigned(requested) && !processor.addEnvelopeTarget(requested))
                    showTargetNotice("Envelope destination unavailable or all 16 slots are occupied.");
                repaint(); return;
            }
            using dca::targetOwnership::DropKind;
            const auto plan = processor.planSequencerTargetDrop(requested, bankIndex);
            switch (plan.kind)
            {
                case DropKind::unchanged: return;
                case DropKind::full:
                    showTargetNotice("SEQ " + juce::String(bankIndex + 1)
                        + " has no free target slots. No target assignments were changed.");
                    return;
                case DropKind::move: confirmTargetMove(requested, plan.source); return;
                case DropKind::add:
                    if (!processor.commitSequencerTargetDrop(requested, bankIndex, plan.source))
                        showTargetNotice("The target assignments changed. Please drop the parameter again.");
                    repaint();
                    return;
                default:
                    if (requested > 0) showTargetNotice("The target assignments are invalid. No target was changed.");
                    return;
            }
        }

        void paint(juce::Graphics& graphics) override
        {
            const bool bankDimmed = sequencerDimmed(*this);
            const auto dimInk = [bankDimmed](juce::Colour colour)
            { return bankDimmed ? colour.withMultipliedAlpha(sequencerDisabledOpacity) : colour; };
            graphics.setColour(dimInk(templateTheme::ink(*this, juce::Colour(0xff10151a))));
            graphics.fillRoundedRectangle(getLocalBounds().toFloat(), 5.0f);
            graphics.setColour(dimInk(dragOver
                ? listColour().brighter(0.25f)
                : listColour().withAlpha(0.65f)));
            graphics.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f),
                                           5.0f, dragOver ? 2.0f : 1.0f);
            graphics.setColour(bankDimmed ? sequencerDisabledText(*this) : templateTheme::ink(*this, knobLabelColour));
            graphics.setFont(juce::FontOptions(10.5f, juce::Font::bold));
            graphics.drawText(isEnv() ? "ENV TARGETS" : "TARGETS", 5, 3, getWidth() - 10, 14,
                              juce::Justification::centred);
            graphics.setColour(dimInk(templateTheme::ink(*this, knobIndicatorColour)));
            graphics.setFont(juce::FontOptions(12.5f, juce::Font::bold));
            if (!isEnv()) graphics.drawText("!!!", randomButtonBounds(),
                              juce::Justification::centred, false);
            const auto slots = assignedSlots();
            const auto depthColour = getThemeAccent();
            if (slots.empty())
            {
                graphics.setColour(bankDimmed ? sequencerDisabledText(*this) : templateTheme::ink(*this, knobLabelColour).darker(0.25f));
                graphics.setFont(juce::FontOptions(10.5f));
                graphics.drawFittedText("DROP PARAMETER LABELS HERE",
                    8, 28, getWidth() - 16, getHeight() - 36,
                    juce::Justification::centred, 2);
                return;
            }
            const int visibleRows = juce::jmax(1, (getHeight() - 20) / rowHeight);
            const int maximumFirst = juce::jmax(
                0, static_cast<int>(slots.size()) - visibleRows);
            firstVisibleRow = juce::jlimit(0, maximumFirst, firstVisibleRow);
            for (int visibleRow = 0;
                 visibleRow < visibleRows
                    && firstVisibleRow + visibleRow
                        < static_cast<int>(slots.size());
                 ++visibleRow)
            {
                const int slot = slots[static_cast<size_t>(
                    firstVisibleRow + visibleRow)];
                const int y = 20 + visibleRow * rowHeight;
                const bool isEnabled = enabledForSlot(slot);
                graphics.setColour(dimInk(isEnabled
                                             ? listColour().withAlpha(0.18f)
                                             : templateTheme::ink(*this, juce::Colour(0xff171c21))));
                graphics.fillRoundedRectangle(4.0f, static_cast<float>(y),
                    static_cast<float>(getWidth() - 8),
                    static_cast<float>(rowHeight - 2), 2.5f);
                graphics.setColour(dimInk(isEnabled ? listColour()
                                             : templateTheme::ink(*this, knobTrackColour)));
                graphics.fillEllipse(8.0f, static_cast<float>(y + 6), 6.0f, 6.0f);

                const float rowAlpha = isEnabled ? 1.0f : 0.42f;
                for (const bool phaseDial : { false, true })
                {
                    if (isEnv() && phaseDial) continue;
                    const auto knob = dialBounds(visibleRow, phaseDial).toFloat();
                    graphics.setColour(dimInk(templateTheme::ink(*this, juce::Colour(0xff090c0f)).withMultipliedAlpha(
                        rowAlpha)));
                    graphics.fillEllipse(knob);
                    graphics.setColour(dimInk(depthColour.withAlpha(
                        0.42f * rowAlpha)));
                    graphics.drawEllipse(knob.reduced(0.5f), 1.0f);
                    const float amount = dialValue(slot, phaseDial);
                    if (isEnv() ? std::abs(amount-0.5f)>0.0001f : amount > 0.0001f)
                    {
                        constexpr float startAngle =
                            juce::MathConstants<float>::pi * 1.20f;
                        constexpr float arcLength =
                            juce::MathConstants<float>::pi * 1.60f;
                        juce::Path arc;
                        const auto arcBounds = knob.reduced(2.5f);
                        arc.addCentredArc(
                            arcBounds.getCentreX(), arcBounds.getCentreY(),
                            arcBounds.getWidth() * 0.5f,
                            arcBounds.getHeight() * 0.5f, 0.0f,
                            isEnv()?startAngle+arcLength*juce::jmin(0.5f,amount):startAngle,
                            startAngle + arcLength * (isEnv()?juce::jmax(0.5f,amount):amount), true);
                        graphics.setColour(dimInk(depthColour.withAlpha(
                            0.90f * rowAlpha)));
                        graphics.strokePath(
                            arc, juce::PathStrokeType(
                                1.7f, juce::PathStrokeType::curved,
                                juce::PathStrokeType::rounded));
                    }

                }
                graphics.setColour(bankDimmed ? sequencerDisabledText(*this)
                    : (isEnabled ? templateTheme::ink(*this, knobValueColour)
                                 : templateTheme::ink(*this, knobLabelColour).darker(0.35f)));
                graphics.setFont(juce::FontOptions(10.5f,
                    isEnabled ? juce::Font::bold : juce::Font::plain));
                graphics.drawFittedText(templatefx::sequencer::targetName(choiceForSlot(slot)),
                    isEnv()?38:58, y + 1, getWidth() - (isEnv()?61:81),
                    rowHeight - 4, juce::Justification::centredLeft, 1);
                graphics.setColour(dimInk(templateTheme::ink(*this, knobLabelColour)));
                const float closeX = static_cast<float>(getWidth() - 12);
                const float closeY = static_cast<float>(y)
                                   + 0.5f * static_cast<float>(rowHeight - 2);
                graphics.drawLine(closeX - 3.0f, closeY - 3.0f,
                                  closeX + 3.0f, closeY + 3.0f, 1.25f);
                graphics.drawLine(closeX + 3.0f, closeY - 3.0f,
                                  closeX - 3.0f, closeY + 3.0f, 1.25f);
            }
            if (canScrollUp())
            {
                graphics.setColour(dimInk(listColour()));
                const auto bounds = scrollUpBounds().toFloat();
                const auto centre = bounds.getCentre();
                graphics.drawLine(centre.x - 4.0f, centre.y + 2.0f,
                                  centre.x, centre.y - 2.0f, 1.6f);
                graphics.drawLine(centre.x, centre.y - 2.0f,
                                  centre.x + 4.0f, centre.y + 2.0f, 1.6f);
            }
            if (canScrollDown())
            {
                graphics.setColour(dimInk(listColour()));
                const auto bounds = scrollDownBounds().toFloat();
                const auto centre = bounds.getCentre();
                graphics.drawLine(centre.x - 4.0f, centre.y - 2.0f,
                                  centre.x, centre.y + 2.0f, 1.6f);
                graphics.drawLine(centre.x, centre.y + 2.0f,
                                  centre.x + 4.0f, centre.y - 2.0f, 1.6f);
            }
        }

        void mouseDown(const juce::MouseEvent& event) override
        {
            if (event.mods.isMiddleButtonDown())
            {
                resetDial(event, true);
                return;
            }
            if (!event.mods.isLeftButtonDown()) return;
            if (!isEnv() && randomButtonBounds().contains(event.getPosition()))
            {
                randomiseTargets();
                return;
            }
            if (canScrollUp() && scrollUpBounds().contains(event.getPosition()))
            {
                --firstVisibleRow;
                repaint();
                return;
            }
            if (canScrollDown()
                && scrollDownBounds().contains(event.getPosition()))
            {
                ++firstVisibleRow;
                repaint();
                return;
            }
            if (event.y < 20)
                return;
            const int row = (event.y - 20) / rowHeight + firstVisibleRow;
            const auto slots = assignedSlots();
            if (! juce::isPositiveAndBelow(row,
                                           static_cast<int>(slots.size())))
                return;
            const int slot = slots[static_cast<size_t>(row)];
            const int visibleRow = row - firstVisibleRow;
            const int dial = dialAt(visibleRow, event.getPosition());
            if (dial >= 0)
            {
                draggingPhase = dial == 1;
                draggedDialParameter = dialParameter(slot, draggingPhase);
                if (draggedDialParameter != nullptr)
                {
                    dragStartDialValue = dialValue(slot, draggingPhase);
                    dragStartY = event.y;
                    dialDragSensitivity = event.mods.isShiftDown() ? 600.0f : 120.0f;
                    draggedDialParameter->beginChangeGesture();
                }
            }
            else if (dialBounds(visibleRow, false).contains(event.getPosition())
                     || (!isEnv() && dialBounds(visibleRow, true).contains(event.getPosition())))
                return; // Empty corners are neither the knob nor the target row.
            else if (event.x >= getWidth() - 24)
                { if (isEnv()) processor.removeEnvelopeTarget(slot); else processor.removeSequencerTarget(bankIndex, slot); }
            else
                setParameterActualValue(enabled[static_cast<size_t>(slot)],
                                        enabledForSlot(slot) ? 0.0f : 1.0f);
            repaint();
        }

        void mouseDrag(const juce::MouseEvent& event) override
        {
            if (draggedDialParameter == nullptr)
                return;

            float value = juce::jlimit(
                0.0f, 1.0f,
                dragStartDialValue
                    + static_cast<float>(dragStartY - event.y) / dialDragSensitivity);
            if (isEnv())
                value=static_cast<float>(dca::centreDetent::snap(value,0.5,
                    draggedDialParameter->getValue(),value,0.5,
                    dialDragSensitivity>120?dca::centreDetent::Interaction::fineDrag:dca::centreDetent::Interaction::drag));
            draggedDialParameter->setValueNotifyingHost(
                draggedDialParameter->convertTo0to1(value));
            setDialTooltip(draggedDialParameter->convertFrom0to1(draggedDialParameter->getValue()), draggingPhase);
            repaint();
        }

        void mouseUp(const juce::MouseEvent&) override
        {
            if (draggedDialParameter != nullptr)
            {
                draggedDialParameter->endChangeGesture();
                draggedDialParameter = nullptr;
            }
        }

        void mouseDoubleClick(const juce::MouseEvent& event) override
        {
            if (event.mods.isLeftButtonDown() && !event.mods.isMiddleButtonDown() && !event.mods.isRightButtonDown())
                resetDial(event, false);
        }

        void resetDial(const juce::MouseEvent& event, bool init)
        {
            if (! isEnabled())
                return;
            const int row = (event.y - 20) / rowHeight + firstVisibleRow;
            const auto slots = assignedSlots();
            if (event.y < 20
                || ! juce::isPositiveAndBelow(
                    row, static_cast<int>(slots.size())))
                return;

            const int visibleRow = row - firstVisibleRow;
            const int dial = dialAt(visibleRow, event.getPosition());
            if (dial < 0)
                return;
            const bool phaseDial = dial == 1;
            const int slot = slots[static_cast<size_t>(row)];
            auto* parameter = dialParameter(slot, phaseDial);
            if (parameter == nullptr)
                return;
            if (draggedDialParameter != nullptr)
            {
                draggedDialParameter->endChangeGesture();
                draggedDialParameter = nullptr;
            }
            const auto saved = init ? std::optional<float>{}
                : processor.getSavedParameterValue(phaseDial
                    ? templatefx::sequencer::targetPhaseParameterId(slot, bankIndex)
                    : depthId(slot));
            const float value = saved.value_or(parameter->convertFrom0to1(parameter->getDefaultValue()));
            setParameterActualValue(parameter, value);
            setDialTooltip(parameter->convertFrom0to1(
                parameter->getValue()), phaseDial);
            repaint();
        }

        void mouseMove(const juce::MouseEvent& event) override
        {
            if (!isEnv() && randomButtonBounds().contains(event.getPosition()))
            {
                setMouseCursor(juce::MouseCursor::PointingHandCursor);
                const auto tooltip =
                    "Randomise target assignments, enabled states and individual Depths";
                setName("Randomise Targets");
                setTooltip(tooltip);
                if (showHelp != nullptr)
                    showHelp(parameterHelp("Randomise Targets", tooltip));
                return;
            }
            if ((canScrollUp()
                    && scrollUpBounds().contains(event.getPosition()))
                || (canScrollDown()
                    && scrollDownBounds().contains(event.getPosition())))
            {
                setMouseCursor(juce::MouseCursor::PointingHandCursor);
                const bool upwards = scrollUpBounds().contains(
                    event.getPosition());
                const auto tooltip = upwards ? "Show earlier targets"
                                             : "Show later targets";
                setName("Targets");
                setTooltip(tooltip);
                if (showHelp != nullptr)
                    showHelp(parameterHelp("Targets", tooltip));
                return;
            }

            const int row = (event.y - 20) / rowHeight + firstVisibleRow;
            const auto slots = assignedSlots();
            const int visibleRow = row - firstVisibleRow;
            if (event.y >= 20
                && juce::isPositiveAndBelow(
                    row, static_cast<int>(slots.size()))
                && dialAt(visibleRow, event.getPosition()) >= 0)
            {
                setMouseCursor(juce::MouseCursor::UpDownResizeCursor);
                const bool phaseDial = dialAt(visibleRow, event.getPosition()) == 1;
                setDialTooltip(dialValue(slots[static_cast<size_t>(row)], phaseDial), phaseDial);
            }
            else
            {
                setMouseCursor(juce::MouseCursor::NormalCursor);
                setName("Targets");
                setTooltip(isEnv()?"Drop an effect or sequencer/Gate parameter here. Bipolar target Depth.":"Drop a parameter label here. Left dial: Depth; right dial: Phase.");
                if (showHelp != nullptr)
                    showHelp(parameterHelp("Targets", getTooltip()));
            }
        }

        void mouseWheelMove(const juce::MouseEvent& event,
                            const juce::MouseWheelDetails& wheel) override
        {
            const auto slots = assignedSlots();
            const int row = (event.y - 20) / rowHeight + firstVisibleRow;
            const int visibleRow = row - firstVisibleRow;
            if (event.y >= 20
                && juce::isPositiveAndBelow(
                    row, static_cast<int>(slots.size()))
                && dialAt(visibleRow, event.getPosition()) >= 0)
            {
                const bool phaseDial = dialAt(visibleRow, event.getPosition()) == 1;
                auto* parameter = dialParameter(slots[static_cast<size_t>(row)], phaseDial);
                if (parameter != nullptr)
                {
                    float value = juce::jlimit(
                        0.0f, 1.0f,
                        parameter->convertFrom0to1(parameter->getValue())
                            + wheel.deltaY * (event.mods.isShiftDown() ? 0.024f : 0.12f));
                    if (isEnv()) value=static_cast<float>(dca::centreDetent::snap(value,0.5,
                        parameter->getValue(),value,0.5,dca::centreDetent::Interaction::wheel));
                    parameter->beginChangeGesture();
                    parameter->setValueNotifyingHost(
                        parameter->convertTo0to1(value));
                    parameter->endChangeGesture();
                    setDialTooltip(parameter->convertFrom0to1(parameter->getValue()), phaseDial);
                    repaint();
                }
                return;
            }

            const int visibleRows = juce::jmax(1, (getHeight() - 20) / rowHeight);
            const int maximumFirst = juce::jmax(
                0, static_cast<int>(slots.size()) - visibleRows);
            firstVisibleRow = juce::jlimit(
                0, maximumFirst,
                firstVisibleRow + (wheel.deltaY > 0.0f ? -1 : 1));
            repaint();
        }

    private:
        bool isEnv() const noexcept { return bankIndex == templatefx::sequencer::envBank; }
        juce::Colour listColour() const noexcept { return isEnv()?processor.envelopeColour():processor.sequencerColour(bankIndex); }
        juce::String choiceId(int slot) const { return isEnv()?templatefx::sequencer::envTargetId(slot):templatefx::sequencer::targetParameterId(slot,bankIndex); }
        juce::String depthId(int slot) const { return isEnv()?templatefx::sequencer::envTargetDepthId(slot):templatefx::sequencer::targetDepthParameterId(slot,bankIndex); }
        juce::String enabledId(int slot) const { return isEnv()?templatefx::sequencer::envTargetEnabledId(slot):templatefx::sequencer::targetEnabledParameterId(slot,bankIndex); }

        void showTargetNotice(const juce::String& message)
        {
            openTargetDialog(isEnv()?"Envelope Targets":"Sequencer Targets", message, -1, {});
        }

        void confirmTargetMove(int choice, dca::targetOwnership::Location source)
        {
            const auto from = "SEQ " + juce::String(source.bank + 1);
            const auto to = "SEQ " + juce::String(bankIndex + 1);
            openTargetDialog("Move sequencer target?",
                templatefx::sequencer::targetName(choice) + " is already assigned to " + from
                    + ".\n\nWould you like to move it to " + to + "?", choice, source);
        }

        void openTargetDialog(const juce::String& title, const juce::String& message,
                              int choice, dca::targetOwnership::Location source)
        {
            if (closingTargetList || targetDialog != nullptr) return;
            // Anchor the dialog to the entire plugin GUI, not the TARGETS list.
            auto* editor = findParentComponentOfClass<juce::AudioProcessorEditor>();
            auto* anchor = editor != nullptr ? static_cast<juce::Component*>(editor)
                                             : getTopLevelComponent();
            targetDialog = std::make_unique<juce::AlertWindow>(title, message,
                juce::AlertWindow::WarningIcon, anchor);
            targetDialog->setLookAndFeel(&getLookAndFeel());
            if (choice > 0)
            {
                targetDialog->addButton("Keep in SEQ " + juce::String(source.bank + 1), 0,
                    juce::KeyPress(juce::KeyPress::escapeKey, 0, 0),
                    juce::KeyPress(juce::KeyPress::returnKey, 0, 0));
                targetDialog->addButton("Move to SEQ " + juce::String(bankIndex + 1), 1);
            }
            else
                targetDialog->addButton("OK", 0, juce::KeyPress(juce::KeyPress::escapeKey, 0, 0),
                    juce::KeyPress(juce::KeyPress::returnKey, 0, 0));
            // Centre after the message and buttons have established the final size.
            targetDialog->centreAroundComponent(anchor, targetDialog->getWidth(),
                                               targetDialog->getHeight());
            const juce::Component::SafePointer<TargetList> safeThis(this);
            targetDialog->enterModalState(true, juce::ModalCallbackFunction::create(
                [safeThis, choice, source](int result)
                {
                    auto* list = safeThis.getComponent();
                    if (list == nullptr || list->closingTargetList || list->targetDialog == nullptr) return;
                    list->targetDialog->setLookAndFeel(nullptr);
                    list->targetDialog.reset();
                    if (result == 1 && choice > 0)
                    {
                        if (!list->processor.commitSequencerTargetDrop(choice, list->bankIndex, source))
                            list->showTargetNotice("The target assignments changed or the destination is full. No target was moved.");
                        list->repaint();
                    }
                }), false);
        }

        void randomiseTargets()
        {
            processor.randomiseSequencerTargets(bankIndex);
            firstVisibleRow = 0;
            repaint();
            if (showHelp != nullptr)
                showHelp("RANDOMISE TARGETS\nTarget assignments, enabled states and individual Depths were randomised using unassigned parameters.");
        }

        juce::Rectangle<int> randomButtonBounds() const
        {
            return { 0, 2, 24, 16 };
        }

        int choiceForSlot(int slot) const
        {
            auto* parameter = choices[static_cast<size_t>(slot)];
            return parameter != nullptr ? juce::roundToInt(
                parameter->convertFrom0to1(parameter->getValue())) : 0;
        }

        bool enabledForSlot(int slot) const
        {
            auto* parameter = enabled[static_cast<size_t>(slot)];
            return parameter != nullptr
                && parameter->convertFrom0to1(parameter->getValue()) >= 0.5f;
        }

        juce::RangedAudioParameter* dialParameter(int slot, bool phaseDial) const
        {
            return phaseDial ? phases[static_cast<size_t>(slot)] : depths[static_cast<size_t>(slot)];
        }

        float dialValue(int slot, bool phaseDial) const
        {
            auto* parameter = dialParameter(slot, phaseDial);
            return parameter != nullptr
                ? juce::jlimit(0.0f, 1.0f, parameter->convertFrom0to1(parameter->getValue()))
                : (phaseDial ? 0.0f : 1.0f);
        }

        juce::Rectangle<int> dialBounds(int visibleRow, bool phaseDial) const
        {
            return { phaseDial ? 38 : 18, 21 + visibleRow * rowHeight, 16, 16 };
        }

        int dialAt(int visibleRow, juce::Point<int> pos) const
        {
            for (const bool phaseDial : { false, true })
            {
                if (isEnv() && phaseDial) continue;
                const auto delta = pos.toFloat() - dialBounds(visibleRow, phaseDial).toFloat().getCentre();
                if (delta.x * delta.x + delta.y * delta.y <= 64.0f)
                    return phaseDial ? 1 : 0;
            }
            return -1;
        }

        void setDialTooltip(float value, bool phaseDial)
        {
            const auto name = phaseDial ? "Target Phase" : "Target Depth";
            const auto tooltip = phaseDial
                ? "Shift this target's position in the sequence ("
                    + juce::String(juce::roundToInt(value * 360.0f)) + juce::String::fromUTF8("\xc2\xb0") + ")"
                : "Modulation amount (" + juce::String(juce::roundToInt(isEnv()?value*200.0f-100.0f:value*100.0f)) + "%)";
            setName(name);
            setTooltip(tooltip);
            if (showHelp != nullptr)
                showHelp(parameterHelp(name, tooltip));
        }

        std::vector<int> assignedSlots() const
        {
            std::vector<int> result;
            for (int slot = 0; slot < templatefx::sequencer::targetSlotCount;
                 ++slot)
                if (choiceForSlot(slot) > 0)
                    result.push_back(slot);
            return result;
        }

        int visibleRowCount() const
        {
            return juce::jmax(1, (getHeight() - 20) / rowHeight);
        }

        bool canScrollUp() const
        {
            return firstVisibleRow > 0;
        }

        bool canScrollDown() const
        {
            return firstVisibleRow + visibleRowCount()
                < static_cast<int>(assignedSlots().size());
        }

        juce::Rectangle<int> scrollUpBounds() const
        {
            return { getWidth() - 22, 1, 20, 18 };
        }

        juce::Rectangle<int> scrollDownBounds() const
        {
            return { getWidth() - 22, getHeight() - 14, 20, 13 };
        }

        DynamisAudioProcessor& processor;
        const int bankIndex;
        std::function<void(const juce::String&)> showHelp;
        std::function<juce::Colour()> getThemeAccent;
        std::array<juce::RangedAudioParameter*,
                   templatefx::sequencer::targetSlotCount> choices {};
        std::array<juce::RangedAudioParameter*,
                   templatefx::sequencer::targetSlotCount> enabled {};
        std::array<juce::RangedAudioParameter*,
                   templatefx::sequencer::targetSlotCount> depths {}, phases {};
        bool draggingPhase = false;
        juce::RangedAudioParameter* draggedDialParameter = nullptr;
        float dragStartDialValue = 1.0f;
        int dragStartY = 0;
        float dialDragSensitivity = 120.0f;
        bool dragOver = false;
        bool closingTargetList = false;
        std::unique_ptr<juce::AlertWindow> targetDialog;
        int firstVisibleRow = 0;
        static constexpr int rowHeight = 20;
    };

    class EnvelopeGraph final : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit EnvelopeGraph(DynamisAudioProcessor& p):processor(p)
        {
            setName("Envelope display");
            setTooltip("Detector input and smoothed envelope over the last 1.28 seconds (read only)");
            setMouseCursor(juce::MouseCursor::NormalCursor);
        }
        void refresh()
        {
            const auto next = processor.envelopeDisplay();
            const bool active = processor.isEnvelopeEffective();
            const bool missing = processor.isEnvelopeExternalSelected() && !processor.isEnvelopeExternalAvailable();
            if (next == history && active == displayedActive && missing == displayedMissing) return;
            history = next;
            displayedActive = active;
            displayedMissing = missing;
            repaint();
        }
        void paint(juce::Graphics& g) override
        {
            auto area=getLocalBounds().toFloat().reduced(1.0f);
            const auto& palette=processor.componentPalette();
            g.setColour(templateTheme::colour(palette,templateTheme::gridBackground));
            g.fillRoundedRectangle(area,4.0f);
            g.setColour(templateTheme::colour(palette,templateTheme::gridLine).withAlpha(0.55f));
            for(int i=1;i<4;++i) g.drawHorizontalLine(juce::roundToInt(area.getY()+area.getHeight()*i/4.0f),area.getX(),area.getRight());
            for(bool smooth:{false,true})
            {
                juce::Path path;
                for(size_t i=0;i<history.size();++i)
                {
                    const auto word=history[i];
                    const float v=static_cast<float>(smooth?(word&65535u):(word>>16))/65535.0f;
                    const float x=area.getX()+area.getWidth()*static_cast<float>(i)/static_cast<float>(history.size()-1);
                    const float y=area.getBottom()-1.0f-v*(area.getHeight()-2.0f);
                    if(i==0) path.startNewSubPath(x,y); else path.lineTo(x,y);
                }
                g.setColour(templateTheme::colour(palette,smooth?templateTheme::envelopeTrace:templateTheme::envelopeInput));
                g.strokePath(path,juce::PathStrokeType(smooth?1.5f:1.0f));
            }
            if (!displayedActive)
            {
                g.setFont(juce::FontOptions(10.5f));
                g.setColour(templateTheme::colour(palette,templateTheme::text));
                g.drawText(displayedMissing?"NO SIDECHAIN INPUT":"ENV OFF",
                    getLocalBounds(),juce::Justification::centred);
            }
        }
    private:
        DynamisAudioProcessor& processor;
        std::array<std::uint32_t, templatefx::envelope::historySize> history {};
        bool displayedActive = false, displayedMissing = false;
    };

    SequencerPanel(DynamisAudioProcessor& audioProcessor,
                   LookAndFeel& sharedLookAndFeel,
                   std::function<void(juce::Graphics&, juce::Rectangle<float>)> surroundPainter,
                   std::function<void(const juce::String&)> helpCallback,
                   std::function<juce::Colour()> themeAccentProvider, int bank)
        : processor(audioProcessor), bankIndex(bank),
          paintSurround(std::move(surroundPainter)),
          showHelp(std::move(helpCallback)),
          grid(audioProcessor, sharedLookAndFeel, patternMenuLookAndFeel, showHelp, bankIndex),
          targets(audioProcessor, showHelp, themeAccentProvider, bankIndex),
          envTargets(audioProcessor, showHelp, std::move(themeAccentProvider), templatefx::sequencer::envBank),
          envGraph(audioProcessor)
    {
        setLookAndFeel(&sharedLookAndFeel);
        patternMenuLookAndFeel.setThemePalette(sharedLookAndFeel.getThemePalette());
        addMouseListener(this, true);
        addAndMakeVisible(grid);
        addAndMakeVisible(targets);
        addChildComponent(envTargets);
        addChildComponent(envGraph);
        // ENV view selection is independent of the shared ENV power parameter.
        dca::compactRadio::configure(envViewButton);
        envViewButton.getProperties().set("sequencerBankSelector", true);
        envViewButton.setButtonText("ENV");
        envViewButton.setName("Envelope");
        envViewButton.setTooltip("Show the envelope follower; sequencers and Gate continue running");
        envViewButton.setClickingTogglesState(false);
        envViewButton.onClick=[this] { if(onEnvViewChanged) onEnvViewChanged(!envView); };
        addAndMakeVisible(envViewButton);
        envPowerButton.setName("Envelope Power");
        envPowerButton.setTooltip("Enable the signal-driven envelope follower");
        envPowerButton.setClickingTogglesState(true);
        envPowerButton.getProperties().set("statusLedOnly",true);
        envPowerButton.getProperties().set("ledDiameter",8.0f);
        envPowerButton.getProperties().set("sequencerBankPower",true);
        envPowerButton.getProperties().set("activeColour",powerLedColour.toString());
        envPowerButton.getProperties().set("midiLearnId","envEnabled");
        envPowerButton.getProperties().set("envDragId","envEnabled");
        addAndMakeVisible(envPowerButton);
        envPowerAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.parameters,"envEnabled",envPowerButton);
        envSource.setName("Envelope Source");
        envSource.setTooltip("Detect the main input (INT) or external sidechain (EXT)");
        envSource.setClickingTogglesState(true);
        envSource.setButtonText("INT");
        envSource.getProperties().set("standardTextButton",true);
        envSource.getProperties().set("yellowActive",true);
        envSource.getProperties().set("midiLearnId","envExternal");
        envSource.getProperties().set("envDragId","envExternal");
        addChildComponent(envSource);
        envSourceAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(processor.parameters,"envExternal",envSource);
        const std::array<const char*,6> envCaption {"SENS","ATT","REL","HP","LP","DEPTH"};
        const std::array<const char*,6> envNames {"Envelope Sensitivity","Envelope Attack","Envelope Release","Envelope Detection High-Pass","Envelope Detection Low-Pass","Envelope Depth"};
        const std::array<const char*,6> envHelp {"Adjust the detector input level",
            "Time for the envelope to rise","Time for the envelope to fall",
            "Remove low frequency detector content; 20 Hz bypasses",
            "Remove high frequency detector content; 20 kHz bypasses",
            "Bipolar overall modulation strength"};
        for(size_t i=0;i<envKnobs.size();++i)
        {
            const juce::String id=envIds[i];
            auto& k=envKnobs[i]; auto& label=envLabels[i];
            auto* param=processor.parameters.getParameter(id);
            const auto range=param->getNormalisableRange();
            configureKnob(k,range.start,range.end,range.interval);
            k.setTextBoxStyle(juce::Slider::TextBoxBelow,false,59,18);
            k.setName(envNames[i]); k.setTooltip(envHelp[i]);
            label.setName(envNames[i]); label.setText(envCaption[i],juce::dontSendNotification);
            label.setJustificationType(juce::Justification::centred);
            label.setFont(juce::FontOptions(10.5f,juce::Font::bold));
            label.fixedCaptionWidth=true;
            label.parameterIdProvider=[id]{return id;};
            label.setTooltip(envHelp[i]);
            addChildComponent(k); addChildComponent(label);
            envAttachments[i]=makeSliderAttachment(id,k);
            if (i==3 || i==4)
            {
                k.textFromValueFunction=[](double v) { return v>=1000 ? juce::String(v/1000.0, v>=10000?1:2)+" kHz" : juce::String(v,0)+" Hz"; };
                k.valueFromTextFunction=[](const juce::String& text) { return static_cast<double>(text.getFloatValue())*(text.containsIgnoreCase("kHz")?1000.0:1.0); };
                k.updateText();
            }
            configureSavedReset(k,id);
        }
        setEnvView(false);
        for (int choice = 0; choice < 3; ++choice)
        {
            auto& button = bankButtons[static_cast<size_t>(choice)];
            dca::compactRadio::configure(button);
            button.getProperties().set("sequencerBankSelector", true);
            button.setButtonText("SEQ " + juce::String(choice + 1));
            button.setName("Sequencer " + juce::String(choice + 1));
            button.setTooltip("Select the sequencer to edit; enabled sequencers run together. Drop a sequencer, Gate or ENV parameter here to assign it as a target of this bank.");
            button.onTargetDrop=[this,choice](int target) { if(onBankTargetDrop) onBankTargetDrop(choice,target); };
            button.setClickingTogglesState(false);
            button.setToggleState(choice == bankIndex, juce::dontSendNotification);
            button.onClick = [this, choice] { if (onBankSelected != nullptr) onBankSelected(choice); };
            addAndMakeVisible(button);

            auto& power = bankPowerButtons[static_cast<size_t>(choice)];
            power.setButtonText({});
            power.setName("Sequencer " + juce::String(choice + 1) + " Power");
            power.setTooltip("Enable or disable modulation for sequencer " + juce::String(choice + 1));
            power.setClickingTogglesState(true);
            power.getProperties().set("statusLedOnly", true);
            power.getProperties().set("sequencerBankPower", true);
            power.getProperties().set("activeColour", powerLedColour.toString());
            power.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerEnabled", choice));
            addAndMakeVisible(power);
        }
        const std::array<juce::Component*, 37> components
        {{ &hostSync, &bipolarButton,
           &animateButton, &gateModeButtons[0], &gateModeButtons[1],
           &gateModeButtons[2], &gateModeButtons[3],
           &waveformBox, &userSequenceBox, &directionBox, &directionModeBox,
           &rateSlider, &startSlider, &endSlider, &attackSlider,
           &releaseSlider, &peakSlider, &moveSlider,
           &startLabel, &endLabel, &attackLabel, &releaseLabel,
           &peakLabel, &moveLabel, &shortGateLabel, &longGateLabel,
           &nudgeLeft, &nudgeRight, &gateNudgeLeft, &gateNudgeRight,
           &rangeLinkButton,
           &shortGateSlider, &longGateSlider, &gateAttackSlider, &gateReleaseSlider,
           &gateAttackLabel, &gateReleaseLabel }};
        for (auto* component : components)
            addAndMakeVisible(component);

        waveformBox.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerWaveform", bankIndex));
        userSequenceBox.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerUserSequence", bankIndex));
        directionBox.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerDirection", bankIndex));
        directionModeBox.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerDirectionMode", bankIndex));
        hostSync.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerHostSync", bankIndex));
        rangeLinkButton.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerRangeLink", bankIndex));
        hostSync.setButtonText("HOST SYNC");
        bipolarButton.setButtonText("UNIPOLAR +");
        animateButton.setButtonText("ANIMATE");
        hostSync.setName("Host Sync");
        bipolarButton.setName("Sequencer Polarity");
        animateButton.setName("Animate");
        waveformBox.setName("Waveform");
        userSequenceBox.setName("User Sequence");
        directionBox.setName("Direction");
        directionModeBox.setName("Direction Mode");
        directionModeBox.setTooltip("Direction Mode: Normal runs continuously; Played runs from the start while MIDI notes are held; Step advances once per MIDI phrase or chord. Env Played runs while the envelope is active; Env Step advances once per envelope trigger (50% on, 45% rearm).");
        rateSlider.setName("Rate");
        startSlider.setName("Start");
        endSlider.setName("End");
        rangeLinkButton.setName("Start / End Link");
        attackSlider.setName("SQ ATT");
        releaseSlider.setName("SQ REL");
        peakSlider.setName("Depth");
        moveSlider.setName("Offset");
        shortGateSlider.setName("Short");
        longGateSlider.setName("Long");
        gateAttackSlider.setName("GT ATT");
        gateReleaseSlider.setName("GT REL");
        grid.setName("Steps");
        targets.setName("Targets");
        for (auto* button : { &hostSync, &bipolarButton,
                              &animateButton })
        {
            button->setClickingTogglesState(true);
            button->setColour(juce::ToggleButton::textColourId,
                              knobLabelColour);
            button->getProperties().set("activeColour",
                                        controlAccentColour.toString());
            button->getProperties().set("sequencerLabelStyle", true);
        }
        hostSync.getProperties().set("activeColour",
                                     juce::Colour(0xffffad42).toString());
        bipolarButton.setClickingTogglesState(false);
        bipolarButton.setToggleState(true, juce::dontSendNotification);
        for (auto* button : { &hostSync, &animateButton, &bipolarButton })
            button->getProperties().set("smallSequencerLed", true);
        const std::array<juce::String, 4> gateModeNames { "INPUT", "EFFECT", "OUTPUT", "OFF" };
        for (std::size_t i = 0; i < gateModeButtons.size(); ++i)
        {
            auto& button = gateModeButtons[i];
            button.setButtonText(gateModeNames[i]);
            button.setName("Gate Mode: " + gateModeNames[i]);
            dca::compactRadio::configure(button);
            button.setClickingTogglesState(false);
            button.getProperties().set("midiLearnId", "sequencerGateMode");
        }
        nudgeLeft.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerStepNudge", bankIndex));
        nudgeRight.getProperties().set("midiLearnId", templatefx::sequencer::bankId("sequencerStepNudge", bankIndex));
        gateNudgeLeft.getProperties().set("midiLearnId", "sequencerGateNudge");
        gateNudgeRight.getProperties().set("midiLearnId", "sequencerGateNudge");
        nudgeLeft.setName("Nudge pattern left");
        nudgeRight.setName("Nudge pattern right");
        gateNudgeLeft.setName("Nudge Gates left");
        gateNudgeRight.setName("Nudge Gates right");
        for (auto* button : { &nudgeLeft, &nudgeRight,
                              &gateNudgeLeft, &gateNudgeRight })
            button->setClickingTogglesState(false);
        nudgeLeft.getProperties().set("presetArrowDirection", -1);
        nudgeRight.getProperties().set("presetArrowDirection", 1);
        gateNudgeLeft.getProperties().set("presetArrowDirection", -1);
        gateNudgeRight.getProperties().set("presetArrowDirection", 1);
        for (auto* button : { &nudgeLeft, &nudgeRight,
                              &gateNudgeLeft, &gateNudgeRight })
            button->getProperties().set("compactPresetArrow", true);
        rangeLinkButton.setButtonText({});
        rangeLinkButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        rangeLinkButton.setClickingTogglesState(true);
        rangeLinkButton.getProperties().set("rangeLinkIcon", true);
        rangeLinkButton.getProperties().set("yellowActive", true);
        rangeLinkButton.getProperties().set("compactRangeLink", true);
        rangeLinkButton.getProperties().set("activeColour",
                                             controlAccentColour.toString());
        nudgeLeft.onClick = [this] { grid.nudge(-1); };
        nudgeRight.onClick = [this] { grid.nudge(1); };
        gateNudgeLeft.onClick = [this] { grid.nudgeGates(-1); };
        gateNudgeRight.onClick = [this] { grid.nudgeGates(1); };

        hostSync.setTooltip("Synchronise the sequencer clock to the host tempo");
        bipolarButton.setTooltip(
            "Cycle target movement between Unipolar +, Bipolar and Unipolar -");
        animateButton.setTooltip(
            "Animate assigned controls without changing their stored values");
        animateButton.onClick = [this]
        {
            updateAnimatedControls();
            if (onAnimateChanged != nullptr)
                onAnimateChanged();
        };
        waveformBox.setTooltip("Replace the steps with a generated waveform");
        userSequenceBox.setTooltip("Load a saved user sequence");
        rateSlider.setTooltip("Set the sequencer rate");
        startSlider.setTooltip("Set the first step in the playback range");
        rangeLinkButton.setTooltip("Link Start and End so the range moves without changing length");
        endSlider.setTooltip("Set the last step in the playback range");
        directionBox.setTooltip("Direction: Choose how the sequence traverses its selected range (Forward, Reverse, Bounce, Random or Once). Once plays one pass; Step + Once holds the last step.");
        attackSlider.setTooltip("Smooth the rising edge between sequence steps");
        releaseSlider.setTooltip("Smooth the falling edge between sequence steps");
        peakSlider.setTooltip("Move all steps toward neutral or full scale; 0% restores the original curve");
        moveSlider.setTooltip("Offset the complete sequence up or down");
        nudgeLeft.setTooltip("Move the step values one position left");
        nudgeRight.setTooltip("Move the step values one position right");
        gateNudgeLeft.setTooltip("Move the Gate states one position left");
        gateNudgeRight.setTooltip("Move the Gate states one position right");
        shortGateSlider.setTooltip(
            "Set how much of a step remains open in Short Gate mode");
        longGateSlider.setTooltip(
            "Set how much of a step remains open in Long Gate mode");
        gateAttackSlider.setTooltip("Smooth the opening edge of each Gate pulse; 0 ms opens instantly");
        gateReleaseSlider.setTooltip("Smooth the closing edge of each Gate pulse; 0 ms closes instantly");
        gateModeButtons[0].setTooltip("Gate the input signal before the effect");
        gateModeButtons[1].setTooltip("Gate the effect signal only");
        gateModeButtons[2].setTooltip("Gate the complete output signal");
        gateModeButtons[3].setTooltip("Bypass Gate processing");

        // These headings are painted, so give them invisible help hit areas
        // with the same descriptions as their corresponding controls.
        const std::array<juce::Component*, 1> headingControls
        {{ &rateSlider }};
        for (size_t i = 0; i < headingControls.size(); ++i)
        {
            auto& heading = headingHelpAreas[i];
            auto* control = headingControls[i];
            heading.setName(control->getName());
            if (auto* tooltip = dynamic_cast<juce::TooltipClient*>(control))
                heading.setTooltip(tooltip->getTooltip());
            heading.setInterceptsMouseClicks(true, false);
            addAndMakeVisible(heading);
        }

        const auto configureTargetLabel = [](ParameterDragLabel& label,
                                             const juce::String& text,
                                             const juce::String& parameterId)
        {
            label.setText(text, juce::dontSendNotification);
            label.setName(text);
            label.setJustificationType(juce::Justification::centred);
            label.setFont(juce::Font(juce::FontOptions(
                10.5f, juce::Font::bold)));
            label.setColour(juce::Label::textColourId, knobLabelColour);
            label.setInterceptsMouseClicks(true, false);
            label.parameterIdProvider = [parameterId] { return parameterId; };
            label.setTooltip("Drag " + text
                             + " onto a sequencer target slot");
        };
        configureTargetLabel(startLabel, "START", templatefx::sequencer::bankId("sequencerStart", bankIndex));
        configureTargetLabel(endLabel, "END", templatefx::sequencer::bankId("sequencerEnd", bankIndex));
        configureTargetLabel(attackLabel, "SQ ATT", templatefx::sequencer::bankId("sequencerAttack", bankIndex));
        configureTargetLabel(releaseLabel, "SQ REL", templatefx::sequencer::bankId("sequencerRelease", bankIndex));
        configureTargetLabel(peakLabel, "DEPTH", templatefx::sequencer::bankId("sequencerPeak", bankIndex));
        configureTargetLabel(moveLabel, "OFFSET", templatefx::sequencer::bankId("sequencerMove", bankIndex));
        configureTargetLabel(shortGateLabel, "SHORT",
                             "sequencerGateShortLength");
        configureTargetLabel(longGateLabel, "LONG",
                             "sequencerGateLongLength");
        configureTargetLabel(gateAttackLabel, "GT ATT", "sequencerGateAttack");
        configureTargetLabel(gateReleaseLabel, "GT REL", "sequencerGateRelease");
        gateAttackLabel.setTooltip(gateAttackSlider.getTooltip());
        gateReleaseLabel.setTooltip(gateReleaseSlider.getTooltip());
        startLabel.setTooltip(startSlider.getTooltip());
        endLabel.setTooltip(endSlider.getTooltip());
        attackLabel.setTooltip(attackSlider.getTooltip());
        releaseLabel.setTooltip(releaseSlider.getTooltip());
        peakLabel.setTooltip(peakSlider.getTooltip());
        moveLabel.setTooltip(moveSlider.getTooltip());
        shortGateLabel.setTooltip(shortGateSlider.getTooltip());
        longGateLabel.setTooltip(longGateSlider.getTooltip());

        waveformBox.addItem("Saw", 1);
        waveformBox.addItem("Saw Double", 2);
        waveformBox.addItem("Saw Down", 3);
        waveformBox.addItem("Saw Down Double", 4);
        waveformBox.addItem("Sine", 5);
        waveformBox.addItem("Sine Double", 6);
        waveformBox.addItem("Triangle", 7);
        waveformBox.addItem("Triangle Double", 8);
        waveformBox.addItem("Pulse 25", 9);
        waveformBox.addItem("Pulse 25 Double", 10);
        waveformBox.addItem("Square", 11);
        waveformBox.addItem("Square Double", 12);
        waveformBox.addItem("Pulse 75", 13);
        waveformBox.addItem("Pulse 75 Double", 14);
        waveformBox.setTextWhenNothingSelected("WAVEFORM");
        waveformBox.onChange = [this]
        {
            processor.selectWaveform(waveformBox.getSelectedItemIndex(), true, bankIndex);
            displayedWaveform = processor.getSelectedWaveform(bankIndex);
            grid.repaint();
        };
        displayedWaveform = processor.getSelectedWaveform(bankIndex);
        waveformBox.setSelectedItemIndex(displayedWaveform, juce::dontSendNotification);

        directionBox.addItem("Bounce", 2);
        directionBox.addItem("Forward", 1);
        directionBox.addItem("Once", 6);
        directionModeBox.addItem("Env Played", 2);
        directionModeBox.addItem("Env Step", 3);
        directionModeBox.addItem("Normal", 1);
        directionModeBox.addItem("Played", 4);
        directionModeBox.addItem("Step", 5);
        directionBox.addItem("Random", 5);
        directionBox.addItem("Reverse", 3);
        const std::array<juce::ComboBox*, 4> sequenceBoxes { &waveformBox, &userSequenceBox, &directionBox, &directionModeBox };
        for (auto* box : sequenceBoxes)
        {
            box->setJustificationType(juce::Justification::centred);
            box->setColour(juce::ComboBox::backgroundColourId,
                           juce::Colour(0xff19151f));
            box->setColour(juce::ComboBox::textColourId, knobValueColour);
            box->setColour(juce::ComboBox::outlineColourId, knobTrackColour);
            box->setColour(juce::ComboBox::arrowColourId,
                           knobIndicatorColour);
            box->setScrollWheelEnabled(true);
            box->getProperties().set("compactClosedCombo", true);
        }
        directionAttachment = std::make_unique<dca::SortedChoiceAttachment>(
            *processor.parameters.getParameter(templatefx::sequencer::bankId("sequencerDirection", bankIndex)), directionBox, 4, 1);
        directionModeAttachment = std::make_unique<dca::SortedChoiceAttachment>(
            *processor.parameters.getParameter(templatefx::sequencer::bankId("sequencerDirectionMode", bankIndex)), directionModeBox);
        hostSyncAttachment = std::make_unique<
            juce::AudioProcessorValueTreeState::ButtonAttachment>(
                processor.parameters, templatefx::sequencer::bankId("sequencerHostSync", bankIndex), hostSync);
        for (int choice = 0; choice < 3; ++choice)
        {
            const auto index = static_cast<size_t>(choice);
            bankPowerAttachments[index] = std::make_unique<
                juce::AudioProcessorValueTreeState::ButtonAttachment>(
                    processor.parameters, templatefx::sequencer::bankId("sequencerEnabled", choice), bankPowerButtons[index]);
        }
        bankPowerButtons[static_cast<size_t>(bankIndex)].onStateChange = [this]
        {
            updateSequencerControlEnablement();
        };
        updateSequencerControlEnablement();
        auto* bipolarParameter = processor.parameters.getParameter(
            templatefx::sequencer::bankId("sequencerBipolar", bankIndex));
        auto* negativeParameter = processor.parameters.getParameter(
            templatefx::sequencer::bankId("sequencerUnipolarNegative", bankIndex));
        jassert(bipolarParameter != nullptr && negativeParameter != nullptr);
        if (bipolarParameter != nullptr && negativeParameter != nullptr)
        {
            bipolarModeAttachment = std::make_unique<juce::ParameterAttachment>(
                *bipolarParameter,
                [this](float)
                {
                    if (! updatingPolarityParameters)
                        syncPolarityFromParameters();
                }, nullptr);
            negativeModeAttachment = std::make_unique<juce::ParameterAttachment>(
                *negativeParameter,
                [this](float)
                {
                    if (! updatingPolarityParameters)
                        syncPolarityFromParameters();
                }, nullptr);
            bipolarButton.onClick = [this] { cyclePolarityMode(); };
            bipolarModeAttachment->sendInitialUpdate();
            negativeModeAttachment->sendInitialUpdate();
            syncPolarityFromParameters();
        }
        rangeLinkAttachment = std::make_unique<
            juce::AudioProcessorValueTreeState::ButtonAttachment>(
                processor.parameters, templatefx::sequencer::bankId("sequencerRangeLink", bankIndex), rangeLinkButton);
        if (auto* gateModeParameter = processor.parameters.getParameter(
                "sequencerGateMode"))
        {
            gateModeAttachment = std::make_unique<juce::ParameterAttachment>(
                *gateModeParameter,
                [this](float)
                {
                    if (! updatingGateModeParameter)
                        syncGateModeFromParameter();
                }, nullptr);
            for (std::size_t i = 0; i < gateModeButtons.size(); ++i)
                gateModeButtons[i].onClick = [this, i] { selectGateMode(static_cast<int>(i)); };
            gateModeAttachment->sendInitialUpdate();
            syncGateModeFromParameter();
        }

        configureKnob(rateSlider, 0.0, 13.0, 1.0);
        configureKnob(startSlider, 1.0, 31.0, 1.0);
        configureKnob(endSlider, 2.0, 32.0, 1.0);
        configureKnob(attackSlider, 0.0, 1.0, 0.001);
        configureKnob(releaseSlider, 0.0, 1.0, 0.001);
        attackSlider.textFromValueFunction
            = releaseSlider.textFromValueFunction
            = [](double value)
            {
                return juce::String(juce::roundToInt(value * 100.0)) + "%";
            };
        attackSlider.valueFromTextFunction
            = releaseSlider.valueFromTextFunction
            = [](const juce::String& text)
            {
                const double entered = text.getDoubleValue();
                return juce::jlimit(0.0, 1.0,
                                    entered > 1.0 || text.containsChar('%')
                                        ? entered * 0.01 : entered);
            };
        attackSlider.setTextBoxStyle(
            juce::Slider::TextBoxBelow, false, 52, 14);
        releaseSlider.setTextBoxStyle(
            juce::Slider::TextBoxBelow, false, 52, 14);
        configureKnob(shortGateSlider, 0.10, 0.60, 0.01);
        configureKnob(longGateSlider, 0.65, 0.95, 0.01);
        shortGateSlider.setDoubleClickReturnValue(true, 0.50);
        longGateSlider.setDoubleClickReturnValue(true, 0.90);
        for (auto* slider : { &gateAttackSlider, &gateReleaseSlider })
        {
            configureKnob(*slider, 0.0, 100.0, 0.1);
            slider->setDoubleClickReturnValue(true, 2.0);
            slider->textFromValueFunction = [](double value)
            {
                return juce::String(value, std::abs(value - std::round(value)) < 0.0001 ? 0 : 1) + "ms";
            };
            slider->valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        }
        configureKnob(peakSlider, -1.0, 1.0, 0.001);
        configureKnob(moveSlider, -1.0, 1.0, 0.001);
        peakSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 14);
        moveSlider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 56, 14);
        peakSlider.setScrollWheelEnabled(true);
        moveSlider.setScrollWheelEnabled(true);
        peakSlider.setDoubleClickReturnValue(true, 0.0);
        rateAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerRate", bankIndex), rateSlider);
        startAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerStart", bankIndex), startSlider);
        endAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerEnd", bankIndex), endSlider);
        attackAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerAttack", bankIndex), attackSlider);
        releaseAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerRelease", bankIndex), releaseSlider);
        peakAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerPeak", bankIndex), peakSlider);
        moveAttachment = makeSliderAttachment(templatefx::sequencer::bankId("sequencerMove", bankIndex), moveSlider);
        shortGateAttachment = makeSliderAttachment(
            "sequencerGateShortLength", shortGateSlider);
        longGateAttachment = makeSliderAttachment(
            "sequencerGateLongLength", longGateSlider);
        configureSavedReset(rateSlider, templatefx::sequencer::bankId("sequencerRate", bankIndex));
        configureSavedReset(startSlider, templatefx::sequencer::bankId("sequencerStart", bankIndex));
        configureSavedReset(endSlider, templatefx::sequencer::bankId("sequencerEnd", bankIndex));
        configureSavedReset(attackSlider, templatefx::sequencer::bankId("sequencerAttack", bankIndex));
        configureSavedReset(releaseSlider, templatefx::sequencer::bankId("sequencerRelease", bankIndex));
        configureSavedReset(peakSlider, templatefx::sequencer::bankId("sequencerPeak", bankIndex));
        configureSavedReset(moveSlider, templatefx::sequencer::bankId("sequencerMove", bankIndex));
        configureSavedReset(shortGateSlider, "sequencerGateShortLength");
        configureSavedReset(longGateSlider, "sequencerGateLongLength");
        gateAttackAttachment = makeSliderAttachment("sequencerGateAttack", gateAttackSlider);
        gateReleaseAttachment = makeSliderAttachment("sequencerGateRelease", gateReleaseSlider);
        configureSavedReset(gateAttackSlider, "sequencerGateAttack");
        configureSavedReset(gateReleaseSlider, "sequencerGateRelease");
        gateAttackSlider.updateText();
        gateReleaseSlider.updateText();
        linkedRangeLength = juce::jmax(
            1, juce::roundToInt(endSlider.getValue()
                               - startSlider.getValue()));
        rangeLinkButton.onClick = [this]
        {
            if (rangeLinkButton.getToggleState())
                linkedRangeLength = juce::jmax(
                    1, juce::roundToInt(endSlider.getValue()
                                       - startSlider.getValue()));
        };
        startSlider.onValueChange = [this]
        {
            if (! rangeLinkButton.getToggleState() || updatingLinkedRange)
                return;
            const juce::ScopedValueSetter<bool> guard(updatingLinkedRange, true);
            const int startValue = juce::roundToInt(startSlider.getValue());
            const int requestedEnd = startValue + linkedRangeLength;
            if (requestedEnd <= templatefx::sequencer::stepCount)
                endSlider.setValue(requestedEnd, juce::sendNotificationSync);
            else
                startSlider.setValue(templatefx::sequencer::stepCount
                                         - linkedRangeLength,
                                     juce::sendNotificationSync);
        };
        endSlider.onValueChange = [this]
        {
            if (! rangeLinkButton.getToggleState() || updatingLinkedRange)
                return;
            const juce::ScopedValueSetter<bool> guard(updatingLinkedRange, true);
            const int endValue = juce::roundToInt(endSlider.getValue());
            const int requestedStart = endValue - linkedRangeLength;
            if (requestedStart >= 1)
                startSlider.setValue(requestedStart, juce::sendNotificationSync);
            else
                endSlider.setValue(1 + linkedRangeLength,
                                   juce::sendNotificationSync);
        };
        rateSlider.textFromValueFunction = [](double value)
        {
            static const std::array<const char*, 14> names
            { "1/128", "1/64T", "1/64", "1/32T", "1/32", "1/16T",
              "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2T", "1/2", "1/1" };
            return juce::String(names[static_cast<size_t>(juce::jlimit(
                0, 13, juce::roundToInt(value)))]);
        };
        peakSlider.textFromValueFunction = moveSlider.textFromValueFunction
            = [](double value)
            {
                const auto percent = value * 100.0;
                return std::abs(percent) < 0.05
                    ? juce::String("0%")
                    : juce::String(percent, 1) + "%";
            };
        peakSlider.valueFromTextFunction = moveSlider.valueFromTextFunction
            = [](const juce::String& text) { return juce::jlimit(-1.0, 1.0, 0.01 * static_cast<double>(text.getFloatValue())); };
        shortGateSlider.textFromValueFunction
            = longGateSlider.textFromValueFunction
            = [](double value) { return juce::String(value * 100.0, 0) + "%"; };
        attackSlider.updateText();
        releaseSlider.updateText();
        peakSlider.updateText();
        moveSlider.updateText();

        grid.onSaveRequested = [this] { saveUserSequence(); };
        userSequenceBox.setTextWhenNothingSelected("USER");
        userSequenceBox.onChange = [this] { loadSelectedUserSequence(); };
        refreshUserSequences();
        updateAccent();
    }

    ~SequencerPanel() override
    {
        sequenceFileChooser.reset();
        removeMouseListener(this);
        setLookAndFeel(nullptr);
    }

    juce::Colour getAccent() const noexcept { return accent; }
    bool getAnimate() const noexcept
    {
        return animateButton.getToggleState();
    }
    void setAnimate(bool shouldAnimate)
    {
        animateButton.setToggleState(shouldAnimate,
                                     juce::dontSendNotification);
        updateAnimatedControls();
    }
    std::function<void()> onAnimateChanged;
    std::function<void(int)> onBankSelected;
    std::function<void(int,int)> onBankTargetDrop;
    void addBankTarget(int choice) { targets.dropChoice(choice); }
    std::function<void(bool)> onEnvViewChanged;
    void setEnvView(bool enabled)
    {
        envView=enabled;
        envViewButton.setToggleState(enabled,juce::dontSendNotification);
        grid.setVisible(!enabled);
        targets.setEnabled(enabled || sequencerControlsEnabled);
        envTargets.setVisible(enabled); envGraph.setVisible(enabled); envSource.setVisible(enabled);
        for(auto& k:envKnobs) k.setVisible(enabled);
        for(auto& label:envLabels) label.setVisible(enabled);
        if (enabled) envGraph.refresh();
        repaint();
    }
    bool isSequenceChooserActive() const noexcept { return sequenceChooserActive; }

    void refreshComponentTheme(const templateTheme::Palette& palette)
    {
        patternMenuLookAndFeel.setThemePalette(palette);
        updateAccent();
        grid.repaint(); targets.repaint(); envGraph.repaint(); envTargets.repaint(); repaint();
    }

    void updateTargetHighlights()
    {
        const auto update = [this](ParameterDragLabel& label)
        {
            const auto parameterId = label.parameterIdProvider != nullptr
                ? label.parameterIdProvider() : juce::String();
            const int choice=templatefx::sequencer::targetChoiceForParameter(parameterId);
            const int assignedBank = processor.assignedSequencerBank(choice);
            const bool envAssigned=processor.isEnvelopeTargetAssigned(choice);
            label.setTargetAppearance(assignedBank >= 0 || envAssigned, assignedBank >= 0 ? processor.sequencerColour(assignedBank) : envAssigned?processor.envelopeColour():accent);
        };
        update(startLabel);
        update(endLabel);
        update(attackLabel);
        update(releaseLabel);
        update(peakLabel);
        update(moveLabel);
        update(shortGateLabel);
        update(longGateLabel);
        update(gateAttackLabel);
        update(gateReleaseLabel);
        for(auto& label:envLabels) update(label);
    }
    void timerTick()
    {
        if (displayedWaveform != processor.getSelectedWaveform(bankIndex))
        {
            displayedWaveform = processor.getSelectedWaveform(bankIndex);
            waveformBox.setSelectedItemIndex(displayedWaveform, juce::dontSendNotification);
        }
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastUserRefresh >= 500u && !userSequenceBox.isPopupActive())
        {
            lastUserRefresh = now;
            refreshUserSequences();
        }
        if (displayedUserSequence != processor.getSelectedUserSequence(bankIndex))
        {
            displayedUserSequence = processor.getSelectedUserSequence(bankIndex);
            userSequenceBox.setSelectedItemIndex(userSequenceFiles.indexOf(displayedUserSequence), juce::dontSendNotification);
        }
        updateSequencerControlEnablement();
        if (! updatingPolarityParameters)
            syncPolarityFromParameters();
        if (! updatingGateModeParameter)
            syncGateModeFromParameter();
        if (!envView) grid.repaint();
        targets.repaint();
        if (envView) { envTargets.repaint(); envGraph.refresh(); }
        const auto source=processor.getSequencerAnimatedNormalised("envExternal");
        envSource.setButtonText((getAnimate() && source.has_value()?*source>=0.5f:envSource.getToggleState())?"EXT":"INT");
        if(getAnimate() && source.has_value()) envSource.getProperties().set("animatedToggleState",*source>=0.5f);
        else envSource.getProperties().remove("animatedToggleState");
        envSource.repaint();
        auto& props=envPowerButton.getProperties();
        const auto power=processor.getSequencerAnimatedNormalised("envEnabled");
        if(getAnimate() && power.has_value()) props.set("animatedToggleState",*power>=0.5f);
        else props.remove("animatedToggleState");
        envPowerButton.repaint();
        updateAnimatedControls();
    }

    void paint(juce::Graphics& graphics) override
    {
        if (paintSurround != nullptr)
            paintSurround(graphics, getLocalBounds().toFloat());
        const auto panelColour = templateTheme::colour(
            templateTheme::getPalette(getLookAndFeel()), templateTheme::sequencerPanelBackground);
        const auto drawPanel = [this, &graphics, panelColour](juce::Rectangle<float> area)
        {
            graphics.setColour(panelColour);
            graphics.fillRoundedRectangle(area, 8.0f);
            graphics.setColour(templateTheme::ink(*this, knobTrackColour));
            graphics.drawRoundedRectangle(area, 8.0f, 1.0f);
        };
        drawPanel({ 10.0f, 10.0f, static_cast<float>(getWidth() - 20), 68.0f });
        drawPanel({ 10.0f, 84.0f, static_cast<float>(getWidth() - 20), 152.0f });
        if (envView) drawPanel({ 194.0f, 92.0f, 388.0f, 136.0f });
        graphics.setColour(timingControlsEnabled
            ? templateTheme::ink(*this, knobLabelColour) : sequencerDisabledText(*this));
        graphics.setFont(juce::FontOptions(10.5f, juce::Font::bold));
        graphics.drawText("RATE", 301, 11, 52, 13,
                          juce::Justification::centred);
        graphics.setColour(sequencerControlsEnabled
            ? templateTheme::ink(*this, knobLabelColour) : sequencerDisabledText(*this));
        graphics.drawText("STEPS", 12, 190, 58, 13,
                          juce::Justification::centred);
        graphics.setColour(gateControlsEnabled
            ? templateTheme::ink(*this, knobLabelColour) : sequencerDisabledText(*this));
        graphics.drawText("GATE", 70, 190, 62, 13,
                          juce::Justification::centred);
    }

    void resized() override
    {
        for (int choice = 0; choice < 3; ++choice)
        {
            const auto index = static_cast<size_t>(choice);
            bankPowerButtons[index].setBounds(16, 17 + choice * 20, 16, 16);
            bankButtons[index].setBounds(34, 15 + choice * 20, 64, 18);
        }
        envPowerButton.setBounds(100, 17, 16, 16);
        envViewButton.setBounds(118, 15, 80, 18);
        hostSync.setBounds(100, 35, 100, 18);
        animateButton.setBounds(100, 55, 100, 18);
        hostSync.getProperties().set("fixedLedCentreX",8.0f);
        animateButton.getProperties().set("fixedLedCentreX",8.0f);
        waveformBox.setBounds(205, 19, 90, 20);
        userSequenceBox.setBounds(205, 49, 90, 20);
        headingHelpAreas[0].setBounds(301, 11, 52, 13);
        rateSlider.setBounds(305, 26, 44, 48);
        startLabel.setBounds(353, 11, 52, 13);
        startSlider.setBounds(357, 26, 44, 48);
        rangeLinkButton.setBounds(402, 33, 18, 18);
        endLabel.setBounds(419, 11, 52, 13);
        endSlider.setBounds(423, 26, 44, 48);
        directionModeBox.setBounds(477, 19, 90, 20);
        directionBox.setBounds(477, 49, 90, 20);
        shortGateLabel.setBounds(656, 11, 56, 13);
        shortGateSlider.setBounds(662, 26, 44, 48);
        longGateLabel.setBounds(714, 11, 56, 13);
        longGateSlider.setBounds(720, 26, 44, 48);
        gateAttackLabel.setBounds(771, 11, 58, 13);
        gateAttackSlider.setBounds(774, 26, 52, 48);
        gateReleaseLabel.setBounds(829, 11, 58, 13);
        gateReleaseSlider.setBounds(832, 26, 52, 48);
        // Four headerless radio rows before the Gate knobs.
        // The shared 10 px ring and 9 px label stay intact; only row pitch is compacted.
        for (std::size_t i = 0; i < gateModeButtons.size(); ++i)
            gateModeButtons[i].setBounds(586, 12 + static_cast<int>(i) * 16, 68, 16);
        bipolarButton.setBounds(12, 88, 118, 24);
        // Anchor every polarity caption to the centred UNIPOLAR + layout.
        // The LED and text origin must not move as the mode changes.
        const juce::Font polarityFont(juce::FontOptions(10.5f, juce::Font::bold));
        const float polarityCaptionWidth = juce::GlyphArrangement::getStringWidth(
            polarityFont, "UNIPOLAR +");
        const float polarityLedDiameter = dca::compactRadio::labelLedDiameter(bipolarButton);
        const float polarityContentX = static_cast<float>(bipolarButton.getWidth()) * 0.5f
            - (polarityLedDiameter + 5.0f + polarityCaptionWidth) * 0.5f;
        bipolarButton.getProperties().set("fixedLedCentreX",
            polarityContentX + polarityLedDiameter * 0.5f);
        attackLabel.setBounds(12, 118, 58, 13);
        releaseLabel.setBounds(70, 118, 62, 13);
        peakLabel.setBounds(135, 93, 58, 13);
        moveLabel.setBounds(135, 167, 58, 13);
        attackSlider.setBounds(15, 131, 52, 49);
        releaseSlider.setBounds(75, 131, 52, 49);
        peakSlider.setBounds(137, 107, 56, 40);
        moveSlider.setBounds(137, 181, 56, 40);
        nudgeLeft.setBounds(18, 204, 20, 20);
        nudgeRight.setBounds(44, 204, 20, 20);
        gateNudgeLeft.setBounds(78, 204, 20, 20);
        gateNudgeRight.setBounds(104, 204, 20, 20);
        grid.setBounds(194, 92, 554, 136);
        targets.setBounds(754, 92, getWidth() - 772, 136);
        envTargets.setBounds(590,92,158,136);
        envSource.setBounds(198,96,42,18);
        envGraph.setBounds(245,96,333,68);
        for(int i=0;i<static_cast<int>(envKnobs.size());++i)
        {
            int x=198+i*63;
            envLabels[static_cast<size_t>(i)].setBounds(x,164,63,13);
            envKnobs[static_cast<size_t>(i)].setBounds(x+2,177,59,48);
        }
    }

    void visitMidiTargetDials(const std::function<void(juce::Component&, const juce::String&, juce::Rectangle<int>, bool)>& visit)
    { if (targets.isShowing()) targets.visitMidiTargetDials(visit); if(envTargets.isShowing()) envTargets.visitMidiTargetDials(visit); }
private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    void setPolarityMode(int polarityMode)
    {
        polarityMode = juce::jlimit(0, 2, polarityMode);
        displayedPolarityMode = polarityMode;
        grid.setPolarityMode(polarityMode);

        const bool isBipolar = polarityMode == 1;
        const bool isNegative = polarityMode == 2;
        bipolarButton.setButtonText(isBipolar ? "BIPOLAR"
            : (isNegative ? "UNIPOLAR -" : "UNIPOLAR +"));
        bipolarButton.getProperties().set(
            "activeColour",
            (isBipolar ? bipolarLedColour
                       : (isNegative ? unipolarNegativeLedColour
                                     : controlAccentColour)).toString());
        bipolarButton.setToggleState(true, juce::dontSendNotification);
        bipolarButton.repaint();
    }

    void syncPolarityFromParameters()
    {
        const auto* bipolar = processor.parameters.getRawParameterValue(
            templatefx::sequencer::bankId("sequencerBipolar", bankIndex));
        const auto* negative = processor.parameters.getRawParameterValue(
            templatefx::sequencer::bankId("sequencerUnipolarNegative", bankIndex));
        const bool isBipolar = bipolar != nullptr && bipolar->load() >= 0.5f;
        const bool isNegative = ! isBipolar && negative != nullptr
            && negative->load() >= 0.5f;
        const int polarityMode = isBipolar ? 1 : (isNegative ? 2 : 0);
        if (displayedPolarityMode == polarityMode)
            return;
        setPolarityMode(polarityMode);
    }

    void cyclePolarityMode()
    {
        if (bipolarModeAttachment == nullptr
            || negativeModeAttachment == nullptr)
            return;

        const int nextMode = (juce::jlimit(0, 2, displayedPolarityMode) + 1) % 3;

        // Advance the label, LED and grid as one state. The two persisted
        // booleans are then written as a canonical pair without exposing the
        // intermediate pair through either attachment callback.
        setPolarityMode(nextMode);
        const juce::ScopedValueSetter<bool> guard(
            updatingPolarityParameters, true);
        negativeModeAttachment->setValueAsCompleteGesture(
            nextMode == 2 ? 1.0f : 0.0f);
        bipolarModeAttachment->setValueAsCompleteGesture(
            nextMode == 1 ? 1.0f : 0.0f);
    }

    void setGateMode(int gateMode)
    {
        gateMode = juce::jlimit(0, 3, gateMode);
        displayedGateMode = gateMode;
        for (std::size_t i = 0; i < gateModeButtons.size(); ++i)
            gateModeButtons[i].setToggleState(static_cast<int>(i) == gateMode,
                                               juce::dontSendNotification);
        updateSequencerControlEnablement();
    }

    void syncGateModeFromParameter()
    {
        const auto* gateMode = processor.parameters.getRawParameterValue(
            "sequencerGateMode");
        const int mode = gateMode != nullptr
            ? juce::jlimit(0, 3, juce::roundToInt(gateMode->load())) : 0;
        if (displayedGateMode != mode)
            setGateMode(mode);
    }

    void selectGateMode(int nextMode)
    {
        if (gateModeAttachment == nullptr || nextMode == displayedGateMode)
            return;

        setGateMode(nextMode);
        const juce::ScopedValueSetter<bool> guard(
            updatingGateModeParameter, true);
        gateModeAttachment->setValueAsCompleteGesture(
            static_cast<float>(nextMode));
    }

    void mouseEnter(const juce::MouseEvent& event) override
    {
        if (showHelp == nullptr)
            return;

        const auto isWithin = [](juce::Component* component,
                                 const juce::Component& owner)
        {
            for (auto* current = component; current != nullptr;
                 current = current->getParentComponent())
                if (current == &owner)
                    return true;
            return false;
        };
        juce::String controlTitle;
        const std::array<juce::Slider*, 11> sequencerSliders
        {{ &rateSlider, &startSlider, &endSlider,
           &attackSlider, &releaseSlider, &peakSlider,
           &moveSlider, &shortGateSlider, &longGateSlider, &gateAttackSlider, &gateReleaseSlider }};
        for (auto* slider : sequencerSliders)
            if (isWithin(event.eventComponent, *slider))
            {
                controlTitle = slider->getName().trim();
                break;
            }

        for (auto* component = event.eventComponent;
             component != nullptr && component != this;
             component = component->getParentComponent())
        {
            if (auto* tooltipClient = dynamic_cast<juce::TooltipClient*>(component))
            {
                const auto tooltip = tooltipClient->getTooltip();
                if (tooltip.isNotEmpty())
                {
                    auto title = controlTitle.isNotEmpty()
                        ? controlTitle : component->getName().trim();
                    if (title.isEmpty())
                        if (auto* label = dynamic_cast<juce::Label*>(component))
                            title = label->getText().trim();
                    if (title.isEmpty())
                        title = "Sequencer";
                    showHelp(parameterHelp(title, tooltip));
                    return;
                }
            }
        }
    }

    void configureKnob(juce::Slider& slider, double minimum,
                       double maximum, double interval)
    {
        slider.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 72, 18);
        slider.setRange(minimum, maximum, interval);
        slider.setMouseDragSensitivity(80);
        slider.setColour(juce::Slider::rotarySliderFillColourId,
                         knobIndicatorColour);
        slider.setColour(juce::Slider::textBoxTextColourId, knobValueColour);
        slider.setColour(juce::Slider::textBoxBackgroundColourId,
                         juce::Colours::transparentBlack);
        slider.setColour(juce::Slider::textBoxOutlineColourId,
                         juce::Colours::transparentBlack);
    }

    void updateSequencerControlEnablement()
    {
        const auto* master = processor.parameters.getRawParameterValue("sequencerMasterEnabled");
        const auto* bank = processor.parameters.getRawParameterValue(
            templatefx::sequencer::bankId("sequencerEnabled", bankIndex));
        const bool shouldEnable = master != nullptr && master->load() >= 0.5f
            && bank != nullptr && bank->load() >= 0.5f;
        const bool gateOn = displayedGateMode >= 0 && displayedGateMode != 3;
        const bool timingOn = shouldEnable || (bankIndex == 0 && gateOn);
        if (controlEnablementInitialized && sequencerControlsEnabled == shouldEnable
            && timingControlsEnabled == timingOn && gateControlsEnabled == gateOn)
            return;

        controlEnablementInitialized = true;
        sequencerControlsEnabled = shouldEnable;
        timingControlsEnabled = timingOn;
        gateControlsEnabled = gateOn;
        const auto setState = [](juce::Component& control, bool editable, bool lit, bool iconOnly = false)
        {
            control.getProperties().set("sequencerDimmed", ! lit);
            control.setEnabled(editable);
            // Text is drawn with the common disabled ink; only icon-only controls
            // use component opacity. Gate controls remain editable even when dim.
            control.setAlpha(! lit && iconOnly ? sequencerDisabledOpacity : 1.0f);
            control.repaint();
        };
        for (auto* control : std::array<juce::Component*, 9> {{
            &hostSync, &directionBox, &directionModeBox, &rateSlider, &startSlider, &endSlider,
            &startLabel, &endLabel, &rangeLinkButton }})
            setState(*control, timingOn, timingOn, control == &rangeLinkButton);
        for (auto* control : std::array<juce::Component*, 14> {{
            &bipolarButton, &waveformBox, &userSequenceBox,
            &attackSlider, &releaseSlider, &peakSlider, &moveSlider,
            &attackLabel, &releaseLabel, &peakLabel, &moveLabel,
            &nudgeLeft, &nudgeRight, &targets }})
            setState(*control, shouldEnable || (control==&targets && envView), shouldEnable,
                     control == &nudgeLeft || control == &nudgeRight);
        for (auto* control : std::array<juce::Component*, 10> {{
            &gateNudgeLeft, &gateNudgeRight, &shortGateLabel, &longGateLabel,
            &shortGateSlider, &longGateSlider, &gateAttackLabel, &gateReleaseLabel,
            &gateAttackSlider, &gateReleaseSlider }})
            setState(*control, true, gateOn,
                     control == &gateNudgeLeft || control == &gateNudgeRight);
        // The shared grid paints its modulation and Gate rows independently.
        for (auto& button : gateModeButtons)
            setState(button, true, true);
        repaint();
    }

    void configureVerticalSlider(juce::Slider& slider, double minimum,
                                 double maximum, double interval)
    {
        slider.setSliderStyle(juce::Slider::LinearVertical);
        slider.setTextBoxStyle(juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange(minimum, maximum, interval);
        slider.setMouseDragSensitivity(80);
        slider.setColour(juce::Slider::rotarySliderFillColourId,
                         knobIndicatorColour);
    }

    std::unique_ptr<SliderAttachment> makeSliderAttachment(
        const juce::String& id, PrecisionSlider& slider)
    {
        if (processor.isMidiLearnTarget(id))
            slider.getProperties().set("midiLearnId", id);
        auto attachment = std::make_unique<SliderAttachment>(processor.parameters, id, slider);
        if (auto* parameter = processor.parameters.getParameter(id))
            slider.configureSmoothTravel(*parameter);
        slider.configureBipolarDetent();
        return attachment;
    }

    void configureSavedReset(PrecisionSlider& slider, juce::String id)
    {
        if (auto* parameter = processor.parameters.getParameter(id))
        {
            const double initValue = parameter->convertFrom0to1(parameter->getDefaultValue());
            slider.onInitReset = [&slider, initValue]
            {
                slider.setValue(initValue, juce::sendNotificationSync);
            };
        }
        slider.onSavedStateReset = [this, &slider, id = std::move(id)]
        {
            const auto saved = processor.getSavedParameterValue(id);
            if (! saved.has_value())
                return false;
            slider.setValue(*saved, juce::sendNotificationSync);
            return true;
        };
    }

    void updateAccent()
    {
        accent = processor.sequencerColour(bankIndex);
        grid.setAccent(accent);
        updateTargetHighlights();
        repaint();
    }

    void updateAnimatedControls()
    {
        const auto update = [this](PrecisionSlider& slider,
                                   const juce::String& parameterId)
        {
            const auto value = animateButton.getToggleState()
                ? processor.getSequencerAnimatedNormalised(parameterId)
                : std::nullopt;
            auto& sliderProperties = slider.getProperties();
            if (value.has_value())
            {
                const float displayPosition = slider.animationPosition(processor.parameters.getParameter(parameterId), *value);
                const bool changed = ! sliderProperties.contains("animatedNormalised")
                    || std::abs(static_cast<float>(
                           sliderProperties["animatedNormalised"]) - displayPosition)
                           > 0.000001f;
                if (changed)
                {
                    sliderProperties.set("animatedNormalised", displayPosition);
                    slider.repaint();
                }
            }
            else if (sliderProperties.contains("animatedNormalised"))
            {
                sliderProperties.remove("animatedNormalised");
                slider.repaint();
            }
        };
        update(attackSlider, templatefx::sequencer::bankId("sequencerAttack", bankIndex));
        update(releaseSlider, templatefx::sequencer::bankId("sequencerRelease", bankIndex));
        update(peakSlider, templatefx::sequencer::bankId("sequencerPeak", bankIndex));
        update(moveSlider, templatefx::sequencer::bankId("sequencerMove", bankIndex));
        update(startSlider, templatefx::sequencer::bankId("sequencerStart", bankIndex));
        update(endSlider, templatefx::sequencer::bankId("sequencerEnd", bankIndex));
        update(shortGateSlider, "sequencerGateShortLength");
        update(longGateSlider, "sequencerGateLongLength");
        update(gateAttackSlider, "sequencerGateAttack");
        update(gateReleaseSlider, "sequencerGateRelease");
        for(size_t i=0;i<envKnobs.size();++i) update(envKnobs[i],envIds[i]);
    }

    void refreshUserSequences()
    {
        auto files = processor.listUserSequences();
        if (files == userSequenceFiles) return;
        userSequenceFiles = std::move(files);
        userSequenceBox.clear(juce::dontSendNotification);
        for (int index = 0; index < userSequenceFiles.size(); ++index)
            userSequenceBox.addItem(userSequenceFiles[index].getFileNameWithoutExtension(), index + 1);
        userSequenceBox.setTextWhenNothingSelected("USER");
        displayedUserSequence = processor.getSelectedUserSequence(bankIndex);
        userSequenceBox.setSelectedItemIndex(userSequenceFiles.indexOf(displayedUserSequence), juce::dontSendNotification);
    }

    void loadSelectedUserSequence()
    {
        const int index = userSequenceBox.getSelectedItemIndex();
        if (juce::isPositiveAndBelow(index, userSequenceFiles.size()))
            processor.selectUserSequence(userSequenceFiles[index], true, bankIndex);
        displayedUserSequence = processor.getSelectedUserSequence(bankIndex);
        userSequenceBox.setSelectedItemIndex(userSequenceFiles.indexOf(displayedUserSequence), juce::dontSendNotification);
        grid.repaint();
    }

    void saveUserSequence()
    {
        if (sequenceChooserActive) return;
        sequenceChooserActive = true;
        sequenceFileChooser = std::make_unique<juce::FileChooser>(
            "Save Dynamis User Sequence",
            DynamisAudioProcessor::getSequencesDirectory()
                .getChildFile("New Sequence.dynamisseq"), "*.dynamisseq");
        const juce::Component::SafePointer<SequencerPanel> safeThis(this);
        sequenceFileChooser->launchAsync(
            juce::FileBrowserComponent::saveMode
                | juce::FileBrowserComponent::canSelectFiles,
            [safeThis](const juce::FileChooser& chooser)
            {
                const auto chosenFile = chooser.getResult();
                juce::MessageManager::callAsync([safeThis, chosenFile]() mutable
                {
                    if (safeThis == nullptr)
                        return;
                    safeThis->sequenceChooserActive = false;
                    safeThis->sequenceFileChooser.reset();
                    auto file = chosenFile;
                    if (file == juce::File())
                        return;
                    if (! file.hasFileExtension(".dynamisseq"))
                        file = file.withFileExtension(".dynamisseq");
                    auto xml = std::make_unique<juce::XmlElement>(
                        "DynamisSequence");
                    xml->setAttribute("gateShort",
                        safeThis->shortGateSlider.getValue());
                    xml->setAttribute("gateLong",
                        safeThis->longGateSlider.getValue());
                    xml->setAttribute("gateAttack", safeThis->gateAttackSlider.getValue());
                    xml->setAttribute("gateRelease", safeThis->gateReleaseSlider.getValue());
                    for (int step = 0; step < templatefx::sequencer::stepCount;
                         ++step)
                    {
                        auto* element = xml->createNewChildElement("Step");
                        element->setAttribute("index", step);
                        const auto read = [&safeThis](const juce::String& id)
                        {
                            auto* parameter = safeThis->processor.parameters
                                .getParameter(id);
                            return parameter != nullptr
                                ? parameter->convertFrom0to1(parameter->getValue())
                                : 0.0f;
                        };
                        element->setAttribute("value", read(
                            templatefx::sequencer::stepParameterId(step, safeThis->bankIndex)));
                        element->setAttribute("gate", read(
                            templatefx::sequencer::gateStepParameterId(step)));
                    }
                    if (xml->writeTo(file))
                        safeThis->refreshUserSequences();
                });
            });
    }

    DynamisAudioProcessor& processor;
    const int bankIndex;
    std::function<void(juce::Graphics&, juce::Rectangle<float>)> paintSurround;
    std::function<void(const juce::String&)> showHelp;
    LookAndFeel patternMenuLookAndFeel { true };
    StepGrid grid;
    TargetList targets, envTargets;
    EnvelopeGraph envGraph;
    dca::compactRadio::LedLabelToggle envViewButton, envPowerButton;
    juce::ToggleButton envSource;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> envPowerAttachment,envSourceAttachment;
    std::array<PrecisionSlider,6> envKnobs;
    std::array<ParameterDragLabel,6> envLabels;
    std::array<std::unique_ptr<SliderAttachment>,6> envAttachments;
    const std::array<const char*,6> envIds {"envSensitivity","envAttack","envRelease","envHP","envLP","envDepth"};
    bool envView=false;
    dca::compactRadio::LedLabelToggle hostSync;
    dca::compactRadio::LedLabelToggle bipolarButton;
    dca::compactRadio::LedLabelToggle animateButton;
    std::array<dca::compactRadio::LedLabelToggle, 4> gateModeButtons;
    class BankTargetButton final : public dca::compactRadio::LedLabelToggle, public juce::DragAndDropTarget
    {
    public:
        std::function<void(int)> onTargetDrop;
        bool isInterestedInDragSource(const SourceDetails& details) override
        {
            return details.description.toString().startsWith(sequencerTargetDragPrefix)
                && templatefx::sequencer::isModulatorDestination(choice(details));
        }
        void itemDragEnter(const SourceDetails&) override { setState(juce::Button::buttonOver); repaint(); }
        void itemDragExit(const SourceDetails&) override { setState(juce::Button::buttonNormal); repaint(); }
        void itemDropped(const SourceDetails& details) override
        {
            setState(juce::Button::buttonNormal);
            if (isInterestedInDragSource(details) && onTargetDrop) onTargetDrop(choice(details));
        }
    private:
        static int choice(const SourceDetails& details)
        {
            return templatefx::sequencer::targetChoiceForParameter(
                details.description.toString().fromFirstOccurrenceOf(sequencerTargetDragPrefix,false,false));
        }
    };
    std::array<BankTargetButton,3> bankButtons;
    std::array<dca::compactRadio::LedLabelToggle,3> bankPowerButtons;
    CircularTextToggle rangeLinkButton;
    juce::uint32 lastUserRefresh = 0;
    int displayedWaveform = -1;
    juce::File displayedUserSequence;
    SteppedComboBox waveformBox;
    SteppedComboBox userSequenceBox;
    SteppedComboBox directionBox, directionModeBox;
    juce::ToggleButton nudgeLeft;
    juce::ToggleButton nudgeRight;
    juce::ToggleButton gateNudgeLeft;
    juce::ToggleButton gateNudgeRight;
    PrecisionSlider rateSlider;
    PrecisionSlider startSlider;
    PrecisionSlider endSlider;
    PrecisionSlider attackSlider;
    PrecisionSlider releaseSlider;
    PrecisionSlider peakSlider;
    PrecisionSlider moveSlider;
    PrecisionSlider shortGateSlider;
    PrecisionSlider longGateSlider;
    PrecisionSlider gateAttackSlider, gateReleaseSlider;
    std::array<juce::Label, 1> headingHelpAreas;
    ParameterDragLabel startLabel;
    ParameterDragLabel endLabel;
    ParameterDragLabel attackLabel;
    ParameterDragLabel releaseLabel;
    ParameterDragLabel peakLabel;
    ParameterDragLabel moveLabel;
    ParameterDragLabel shortGateLabel;
    ParameterDragLabel longGateLabel;
    ParameterDragLabel gateAttackLabel, gateReleaseLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>
        hostSyncAttachment, rangeLinkAttachment;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>, 3> bankPowerAttachments;
    std::unique_ptr<juce::ParameterAttachment> bipolarModeAttachment,
        negativeModeAttachment, gateModeAttachment;
    std::unique_ptr<dca::SortedChoiceAttachment> directionAttachment, directionModeAttachment;
    std::unique_ptr<SliderAttachment> rateAttachment, startAttachment,
        endAttachment, attackAttachment, releaseAttachment, peakAttachment,
        moveAttachment, shortGateAttachment, longGateAttachment, gateAttackAttachment, gateReleaseAttachment;
    juce::Array<juce::File> userSequenceFiles;
    std::unique_ptr<juce::FileChooser> sequenceFileChooser;
    bool sequenceChooserActive = false;
    juce::Colour accent { 0xff34d6c6 };
    int linkedRangeLength = templatefx::sequencer::stepCount - 1;
    int displayedPolarityMode = -1;
    int displayedGateMode = -1;
    bool updatingPolarityParameters = false;
    bool updatingGateModeParameter = false;
    bool updatingLinkedRange = false;
    bool sequencerControlsEnabled = true;
    bool timingControlsEnabled = true;
    bool gateControlsEnabled = true;
    bool controlEnablementInitialized = false;
};

void DynamisAudioProcessorEditor::PresetDisplayLabel::paint(
    juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(0.5f);
    g.setColour(findColour(juce::Label::backgroundColourId));
    g.fillRoundedRectangle(bounds, 3.0f);
    g.setColour(findColour(juce::Label::outlineColourId));
    g.drawRoundedRectangle(bounds, 3.0f, 1.0f);
    g.setColour(isEnabled()
        ? findColour(juce::Label::textColourId)
        : findColour(juce::Label::textColourId).darker(0.45f));
    g.setFont(getFont());
    g.drawFittedText(getText(), getLocalBounds().reduced(6, 1),
                     getJustificationType(), 1, 0.72f);
}

void DynamisAudioProcessorEditor::PresetDisplayLabel::mouseDown(
    const juce::MouseEvent& event)
{
    if (isEnabled() && event.mods.isLeftButtonDown() && onShowMenu != nullptr)
        onShowMenu();
}

void DynamisAudioProcessorEditor::PresetDisplayLabel::mouseWheelMove(
    const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (! isEnabled() || onStep == nullptr
        || std::abs(wheel.deltaY) < 0.0001f)
        return;

    const int direction = wheel.deltaY > 0.0f ? -1 : 1;
    const auto now = juce::Time::getMillisecondCounter();
    if (direction == lastWheelDirection && now - lastWheelTimeMs < 100u)
        return;

    lastWheelDirection = direction;
    lastWheelTimeMs = now;
    onStep(direction);
}

void DynamisAudioProcessorEditor::ParameterDragLabel::setTargetAppearance(
    bool assigned, juce::Colour accent)
{
    if (targetAssigned == assigned && targetAccent == accent)
        return;

    targetAssigned = assigned;
    targetAccent = accent;
    refreshThemeColour();
    repaint();
}

void DynamisAudioProcessorEditor::ParameterDragLabel::refreshThemeColour()
{
    setColour(juce::Label::textColourId, targetAssigned ? targetAccent : templateTheme::ink(*this,knobLabelColour));
}

void DynamisAudioProcessorEditor::ParameterDragLabel::paint(
    juce::Graphics& graphics)
{
    const auto parameterId = parameterIdProvider != nullptr
        ? parameterIdProvider() : juce::String();
    const bool draggable = templatefx::sequencer::targetChoiceForParameter(
        parameterId) > 0;
    if (! draggable)
    {
        if (! dragHandleOnly)
            juce::Label::paint(graphics);
        return;
    }

    auto colour = targetAssigned ? targetAccent : templateTheme::ink(*this, knobLabelColour);
    if (sequencerDimmed(*this))
        colour = sequencerDisabledText(*this);
    else if (! isEnabled())
        colour = colour.darker(0.42f);

    const auto caption = dragHandleOnly ? juce::String()
                                        : getText().trim();
    graphics.setColour(colour);
    const auto labelFont = getFont();
    graphics.setFont(labelFont);
    if (caption.isEmpty())
    {
        graphics.drawFittedText("::", getLocalBounds(),
                                juce::Justification::centred, 1, 0.72f);
        return;
    }

    // Keep the caption itself centred over its knob.  The drag marker belongs
    // to this same label component, but sits one measured space outside the
    // centred caption so it cannot pull the visible control name sideways.
    if (fixedCaptionWidth || static_cast<bool>(getProperties().getWithDefault("dynamicsReadout", false)))
        graphics.drawText(caption, getLocalBounds(), getJustificationType(), false);
    else
        graphics.drawFittedText(caption, getLocalBounds(), getJustificationType(), 1, 0.72f);
    const float captionWidth = juce::GlyphArrangement::getStringWidth(
        labelFont, caption);
    const float markerAdvance = juce::GlyphArrangement::getStringWidth(
        labelFont, "::");
    const float gap = juce::GlyphArrangement::getStringWidth(labelFont, " ");
    const float captionLeft = static_cast<float>(getWidth()) * 0.5f
                            - captionWidth * 0.5f;
    const float markerX = dragHandleRight
        ? captionLeft + captionWidth + gap
        : captionLeft - gap - markerAdvance;
    // Give the glyphs a little drawing room beyond their typographic advance;
    // otherwise JUCE can clip the outer colon at small GUI scales.
    constexpr float markerPadding = 2.0f;
    const int markerLeft = juce::roundToInt(markerX - markerPadding);
    const int markerWidth = juce::jmax(
        1, juce::roundToInt(markerAdvance + markerPadding * 2.0f));
    graphics.drawText("::", markerLeft, 0, markerWidth, getHeight(),
                      getJustificationType(), false);
}

void DynamisAudioProcessorEditor::ParameterDragLabel::mouseDrag(
    const juce::MouseEvent& event)
{
    if (event.getDistanceFromDragStart() < 4)
        return;
    const auto parameterId = parameterIdProvider != nullptr
        ? parameterIdProvider() : juce::String();
    if (templatefx::sequencer::targetChoiceForParameter(parameterId) <= 0)
        return;
    if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor(this))
        if (! container->isDragAndDropActive())
            container->startDragging(
                juce::var(juce::String(sequencerTargetDragPrefix) + parameterId),
                this);
}

DynamisAudioProcessorEditor::LookAndFeel::LookAndFeel(
    bool compactPopupFont, bool zoomPopup)
    : popupBorderColour(juce::Colour(0xff826caa)),
      useCompactPopupFont(compactPopupFont), useZoomPopup(zoomPopup)
{
    setColour(juce::Slider::textBoxTextColourId, knobValueColour);
    setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff14181d));
    setColour(juce::PopupMenu::textColourId, knobValueColour);
    setColour(juce::PopupMenu::highlightedBackgroundColourId,
              juce::Colour(0xff2a3037));
    setColour(juce::PopupMenu::highlightedTextColourId,
              knobValueColour);
}

void DynamisAudioProcessorEditor::LookAndFeel::setThemePalette(const templateTheme::Palette& palette)
{
    componentPalette = &palette;
    setColour(juce::Slider::textBoxTextColourId, templateTheme::colour(palette,templateTheme::value));
    setColour(juce::PopupMenu::backgroundColourId, templateTheme::colour(palette,templateTheme::menuBackground));
    setColour(juce::PopupMenu::textColourId, templateTheme::colour(palette,templateTheme::value));
    setColour(juce::PopupMenu::highlightedBackgroundColourId, templateTheme::colour(palette,templateTheme::menuHighlight));
    setColour(juce::PopupMenu::highlightedTextColourId, templateTheme::colour(palette,templateTheme::value));
}

juce::Font DynamisAudioProcessorEditor::LookAndFeel::getPopupMenuFont()
{
    auto font = juce::LookAndFeel_V4::getPopupMenuFont();
    if (useCompactPopupFont)
        font.setHeight(juce::jmax(9.0f, font.getHeight() - 1.5f));
    return font;
}

juce::Font DynamisAudioProcessorEditor::LookAndFeel::getComboBoxFont(
    juce::ComboBox& box)
{
    auto font = juce::LookAndFeel_V4::getComboBoxFont(box);
    if (static_cast<bool>(box.getProperties().getWithDefault(
            "compactClosedCombo", false)))
        font.setHeight(font.getHeight() * 0.85f);
    return font;
}

void DynamisAudioProcessorEditor::LookAndFeel::drawComboBoxTextWhenNothingSelected(
    juce::Graphics& g, juce::ComboBox& box, juce::Label& label)
{
    // JUCE paints the empty caption in ComboBox coordinates, whereas a
    // selected value is painted at the child label's actual origin.
    if (box.getName() == "User Sequence"
        && static_cast<bool>(box.getProperties().getWithDefault("compactClosedCombo", false)))
    {
        const juce::Graphics::ScopedSaveState saved(g);
        g.setOrigin(label.getX(), label.getY());
        if (sequencerDimmed(box))
        {
            // Match the selected-value label's disabled ink and text bounds.
            // JUCE's native placeholder uses a different shade, so bypass it
            // only while this USER selector is visually dimmed.
            g.setColour(sequencerDisabledText(label));
            g.setFont(label.getFont());
            g.drawFittedText(box.getTextWhenNothingSelected(),
                             label.getBorderSize().subtractedFrom(label.getLocalBounds()),
                             label.getJustificationType(), 1, label.getMinimumHorizontalScale());
        }
        else
            juce::LookAndFeel_V4::drawComboBoxTextWhenNothingSelected(g, box, label);
        return;
    }
    juce::LookAndFeel_V4::drawComboBoxTextWhenNothingSelected(g, box, label);
}

void DynamisAudioProcessorEditor::LookAndFeel::drawLabel(juce::Graphics& g, juce::Label& label)
{
    if (static_cast<bool>(label.getProperties().getWithDefault("dynamicsReadout", false)) && !label.isBeingEdited())
    {
        g.fillAll(label.findColour(juce::Label::backgroundColourId));
        g.setColour(sequencerDimmed(label) ? sequencerDisabledText(label) : label.findColour(juce::Label::textColourId));
        g.setFont(label.getFont());
        g.drawText(label.getText(), label.getBorderSize().subtractedFrom(label.getLocalBounds()),
                   label.getJustificationType(), false);
        return;
    }
    if (! sequencerDimmed(label) || label.isBeingEdited())
    {
        juce::LookAndFeel_V4::drawLabel(g, label);
        return;
    }
    g.fillAll(label.findColour(juce::Label::backgroundColourId));
    g.setColour(sequencerDisabledText(label));
    g.setFont(label.getFont());
    const auto textBounds = label.getBorderSize().subtractedFrom(label.getLocalBounds());
    if (label.getMinimumHorizontalScale() >= 1.0f)
        g.drawText(label.getText(), textBounds, label.getJustificationType(), false);
    else
        g.drawFittedText(label.getText(), textBounds, label.getJustificationType(), 1, label.getMinimumHorizontalScale());
}

// The compact controls need a much smaller right-hand arrow reservation
// than the native 30 px. Use the same geometry for painting and text layout.
namespace { constexpr int compactComboArrowSpace = 18; }
void DynamisAudioProcessorEditor::LookAndFeel::drawComboBox(
    juce::Graphics& g, int width, int height, bool down, int bx, int by,
    int bw, int bh, juce::ComboBox& box)
{
    const ScopedSequencerGraphicsDim dim(g, box);
    if (!static_cast<bool>(box.getProperties().getWithDefault("compactClosedCombo", false)))
    {
        juce::LookAndFeel_V4::drawComboBox(g,width,height,down,bx,by,bw,bh,box);
        return;
    }
    const juce::Rectangle<float> bounds(0.0f,0.0f,static_cast<float>(width),static_cast<float>(height));
    const float radius = 3.0f;
    g.setColour(box.findColour(juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle(bounds,radius);
    g.setColour(box.findColour(juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle(bounds.reduced(0.5f),radius,1.0f);
    const float x = static_cast<float>(width) - 10.0f, y = static_cast<float>(height) * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath(x-5.5f,y-2.0f);
    chevron.lineTo(x,y+3.0f);
    chevron.lineTo(x+5.5f,y-2.0f);
    g.setColour(box.findColour(juce::ComboBox::arrowColourId).withAlpha(box.isEnabled()?0.9f:0.2f));
    g.strokePath(chevron,juce::PathStrokeType(2.0f));
}

void DynamisAudioProcessorEditor::LookAndFeel::positionComboBoxText(juce::ComboBox& box, juce::Label& label)
{
    if (!static_cast<bool>(box.getProperties().getWithDefault("compactClosedCombo", false)))
    {
        juce::LookAndFeel_V4::positionComboBoxText(box,label);
        return;
    }
    label.setBounds(2,1,juce::jmax(0,box.getWidth()-compactComboArrowSpace-2),juce::jmax(0,box.getHeight()-2));
    label.setBorderSize(juce::BorderSize<int>(0,1,0,1));
    label.setFont(getComboBoxFont(box));
}

juce::Label* DynamisAudioProcessorEditor::LookAndFeel::createSliderTextBox(juce::Slider& slider)
{
    auto* label = juce::LookAndFeel_V4::createSliderTextBox(slider);
    label->setFont(juce::Font(juce::FontOptions(12.5f)));
    if (static_cast<bool>(slider.getProperties().getWithDefault("dynamicsReadout", false)))
    {
        label->getProperties().set("dynamicsReadout", true);
        label->setMinimumHorizontalScale(1.0f);
        label->setBorderSize(juce::BorderSize<int>(0, 2, 0, 2));
    }
    return label;
}

juce::Slider::SliderLayout DynamisAudioProcessorEditor::LookAndFeel::getSliderLayout(juce::Slider& slider)
{
    auto layout = juce::LookAndFeel_V4::getSliderLayout(slider);
    // A wide readout may extend into the empty third MBC lower-row slot.
    // Keep the actual rotary centred on its grid column, including MIDI hit geometry.
    if (slider.getProperties().contains("mbRotaryCentreX"))
    {
        const int centre = static_cast<int>(slider.getProperties()["mbRotaryCentreX"]);
        const int halfWidth = juce::jmax(0, juce::jmin(centre - layout.sliderBounds.getX(),
                                                    layout.sliderBounds.getRight() - centre));
        layout.sliderBounds.setX(centre - halfWidth);
        layout.sliderBounds.setWidth(2 * halfWidth);
    }
    return layout;
}

void DynamisAudioProcessorEditor::LookAndFeel::drawRotarySlider(
    juce::Graphics& g, int x, int y, int width, int height,
    float position, float startAngle, float endAngle, juce::Slider& slider)
{
    const ScopedSequencerGraphicsDim dim(g, slider);
    if (slider.getProperties().contains("animatedNormalised"))
        position = juce::jlimit(0.0f, 1.0f, static_cast<float>(
            slider.getProperties()["animatedNormalised"]));
    const auto knobExtent = static_cast<float>(juce::jmin(width, height));
    const auto standardRadius = knobExtent * 0.40f + 2.0f;
    const auto radius = static_cast<bool>(slider.getProperties().getWithDefault(
        "afterglowTopBarKnob", false))
        ? juce::jmin(standardRadius, knobExtent * 0.5f - 2.0f)
        : standardRadius;
    const auto centre = juce::Point<float>(static_cast<float>(x + width) * 0.5f,
                                           static_cast<float>(y + height) * 0.5f);
    const auto angle = startAngle + position * (endAngle - startAngle);
    // Gate knobs remain editable in OFF but must use the same disabled
    // palette as an inactive modulation sequencer, not dimmed active ink.
    const bool enabled = slider.isEnabled() && ! sequencerDimmed(slider);
    const auto trackColour = enabled ? templateTheme::ink(*this, knobTrackColour) : templateTheme::ink(*this, juce::Colour(0xff25292e));
    const auto bodyColour = enabled ? templateTheme::ink(*this, knobBodyColour) : templateTheme::ink(*this, juce::Colour(0xff202328));
    auto indicatorColour = enabled ? (static_cast<bool>(slider.getProperties().getWithDefault("themeHsl",false))
            ? slider.findColour(juce::Slider::rotarySliderFillColourId)
            : templateTheme::ink(*this, slider.findColour(juce::Slider::rotarySliderFillColourId)))
                                   : templateTheme::ink(*this, juce::Colour(0xff555b63));

    if (enabled && slider.isMouseOverOrDragging())
        indicatorColour = indicatorColour.brighter(0.10f);

    float fillStartAngle = startAngle;
    float fillEndAngle = angle;
    if (static_cast<bool>(slider.getProperties().getWithDefault("hasCentreDetent", false)))
    {
        const double arcOrigin = static_cast<double>(slider.getProperties()
            .getWithDefault("centreDetentValue", 0.0));
        const auto normalisedCentre = static_cast<float>(slider.getNormalisableRange()
            .convertTo0to1(arcOrigin));
        const float centreAngle = startAngle + normalisedCentre * (endAngle - startAngle);
        fillStartAngle = juce::jmin(angle, centreAngle);
        fillEndAngle = juce::jmax(angle, centreAngle);
    }

    constexpr float ringThickness = 2.0f;
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, radius, radius,
                        0.0f, startAngle, endAngle, true);
    g.setColour(trackColour);
    g.strokePath(track, juce::PathStrokeType(ringThickness,
                                              juce::PathStrokeType::curved,
                                              juce::PathStrokeType::rounded));

    if (std::abs(fillEndAngle - fillStartAngle) > 0.0001f)
    {
        juce::Path fill;
        fill.addCentredArc(centre.x, centre.y, radius, radius,
                           0.0f, fillStartAngle, fillEndAngle, true);
        g.setColour(indicatorColour);
        g.strokePath(fill, juce::PathStrokeType(ringThickness,
                                                 juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));
    }

    g.setColour(bodyColour);
    g.fillEllipse(centre.x - radius * 0.72f,
                  centre.y - radius * 0.72f,
                  radius * 1.44f,
                  radius * 1.44f);
    g.setColour(indicatorColour);
    g.drawLine(centre.x, centre.y,
               centre.x + std::sin(angle) * radius * 0.58f,
               centre.y - std::cos(angle) * radius * 0.58f,
               2.0f);
}

void DynamisAudioProcessorEditor::LookAndFeel::drawLinearSlider(
    juce::Graphics& graphics, int x, int y, int width, int height,
    float sliderPosition, float minSliderPosition, float maxSliderPosition,
    juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (slider.getProperties().contains("animatedNormalised"))
    {
        const float animated = juce::jlimit(
            0.0f, 1.0f, static_cast<float>(
                slider.getProperties()["animatedNormalised"]));
        sliderPosition = style == juce::Slider::LinearVertical
            ? static_cast<float>(y + height - 1)
                - animated * static_cast<float>(height - 2)
            : static_cast<float>(x + 1)
                + animated * static_cast<float>(width - 2);
    }
    if (style != juce::Slider::LinearVertical
        && style != juce::Slider::LinearHorizontal)
    {
        juce::LookAndFeel_V4::drawLinearSlider(
            graphics, x, y, width, height, sliderPosition,
            minSliderPosition, maxSliderPosition, style, slider);
        return;
    }

    const bool enabled = slider.isEnabled();
    const auto accent = enabled
        ? (static_cast<bool>(slider.getProperties().getWithDefault("themeHsl",false))
            ? slider.findColour(juce::Slider::rotarySliderFillColourId)
            : templateTheme::ink(*this, slider.findColour(juce::Slider::rotarySliderFillColourId)))
        : templateTheme::ink(*this, juce::Colour(0xff555b63));
    if (style == juce::Slider::LinearHorizontal)
    {
        const float left = static_cast<float>(x + 1);
        const float right = static_cast<float>(x + width - 1);
        const float centreX = 0.5f * (left + right);
        const float centreY = static_cast<float>(y + height / 2);
        graphics.setColour(enabled
            ? templateTheme::ink(*this, juce::Colour(0xffb5bac0)).withAlpha(0.86f)
            : templateTheme::ink(*this, juce::Colour(0xff555b63)).withAlpha(0.58f));
        graphics.drawLine(left, centreY, right, centreY, 1.25f);
        graphics.drawLine(centreX, centreY - 4.0f,
                          centreX, centreY + 4.0f, 1.0f);
        graphics.setColour(accent);
        graphics.fillRoundedRectangle(sliderPosition - 2.0f,
                                      centreY - 6.0f,
                                      4.0f, 12.0f, 1.0f);
        return;
    }

    const float centreX = static_cast<float>(x + width / 2);
    const float top = static_cast<float>(y + 1);
    const float bottom = static_cast<float>(y + height - 1);
    const float centreY = 0.5f * (top + bottom);
    graphics.setColour(enabled
        ? templateTheme::ink(*this, knobTrackColour).withAlpha(0.90f)
        : templateTheme::ink(*this, juce::Colour(0xff555b63)).withAlpha(0.58f));
    graphics.drawLine(centreX, top, centreX, bottom, 1.25f);
    graphics.setColour(accent.withAlpha(enabled ? 0.92f : 0.42f));
    graphics.drawLine(centreX, centreY, centreX, sliderPosition, 2.6f);
    graphics.setColour(enabled
        ? templateTheme::ink(*this, knobTrackColour).withAlpha(0.90f)
        : templateTheme::ink(*this, juce::Colour(0xff555b63)).withAlpha(0.58f));
    graphics.drawLine(centreX - 4.0f, centreY,
                      centreX + 4.0f, centreY, 1.0f);
    graphics.setColour(accent);
    graphics.fillRoundedRectangle(centreX - 6.0f,
                                  sliderPosition - 2.0f,
                                  12.0f, 4.0f, 1.0f);
}

void DynamisAudioProcessorEditor::LookAndFeel::drawToggleButton(
    juce::Graphics& g, juce::ToggleButton& button,
    bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown)
{
    const auto bounds = button.getLocalBounds().toFloat();
    const bool ledOnly = static_cast<bool>(button.getProperties().getWithDefault("ledOnly", false));
    const bool statusLedOnly = static_cast<bool>(
        button.getProperties().getWithDefault("statusLedOnly", false));
    const bool snowflakeIcon = static_cast<bool>(
        button.getProperties().getWithDefault("snowflakeIcon", false));
    const bool listIcon = static_cast<bool>(
        button.getProperties().getWithDefault("listIcon", false));
    const bool themeGearIcon = static_cast<bool>(
        button.getProperties().getWithDefault("themeGearIcon", false));
    const int presetArrowDirection = static_cast<int>(
        button.getProperties().getWithDefault("presetArrowDirection", 0));
    const bool saveIcon = static_cast<bool>(
        button.getProperties().getWithDefault("saveIcon", false));
    const bool saveAsIcon = static_cast<bool>(
        button.getProperties().getWithDefault("saveAsIcon", false));
    const bool folderIcon = static_cast<bool>(
        button.getProperties().getWithDefault("folderIcon", false));
    const bool rangeLinkIcon = static_cast<bool>(
        button.getProperties().getWithDefault("rangeLinkIcon", false));
    const bool randomIcon = static_cast<bool>(
        button.getProperties().getWithDefault("randomIcon", false));
    const bool mixLockIcon = static_cast<bool>(
        button.getProperties().getWithDefault("mixLockIcon", false));
    const bool sequencerLabelStyle = static_cast<bool>(
        button.getProperties().getWithDefault("sequencerLabelStyle", false));
    const bool standardTextButton = static_cast<bool>(
        button.getProperties().getWithDefault("standardTextButton", false));
    const bool gainMatchIcon = static_cast<bool>(
        button.getProperties().getWithDefault("gainMatchIcon", false));
    const bool statisticsResetIcon = static_cast<bool>(
        button.getProperties().getWithDefault("statisticsResetIcon", false));
    const bool midiIcon = static_cast<bool>(button.getProperties().getWithDefault("midiLearnIcon", false));
    const bool yellowActive = static_cast<bool>(button.getProperties().getWithDefault("yellowActive", false));
    const bool active = static_cast<bool>(button.getProperties().getWithDefault(
        "animatedToggleState", button.getToggleState()));
    // Use the visual state for icon colours without disabling Gate editing.
    const bool dimmed = sequencerDimmed(button);
    const bool enabled = button.isEnabled() && ! dimmed;
    if (dimmed)
    {
        shouldDrawButtonAsHighlighted = false;
        shouldDrawButtonAsDown = false;
    }
    if (static_cast<bool>(button.getProperties().getWithDefault("compactRadioToggle", false)))
    {
        dca::compactRadio::draw(g, button, shouldDrawButtonAsHighlighted,
                                shouldDrawButtonAsDown, [this](juce::Colour c) { return templateTheme::ink(*this,c); },
                                dimmed && static_cast<bool>(button.getProperties().getWithDefault("dimChoiceRadio", false)));
        return;
    }
    auto activeColour = ledOnly ? templateTheme::ink(*this, juce::Colour(0xffff9363)) : templateTheme::ink(*this, controlAccentColour);
    const auto configuredColour = button.getProperties()
        .getWithDefault("activeColour", juce::var()).toString();
    if (configuredColour.isNotEmpty())
        activeColour = templateTheme::ink(*this, juce::Colour::fromString(configuredColour));

    if (shouldDrawButtonAsHighlighted)
        activeColour = activeColour.brighter(0.10f);
    if (shouldDrawButtonAsDown)
        activeColour = activeColour.darker(0.15f);

    if (rangeLinkIcon)
    {
        paintCircularLinkButton(g, button, active, enabled, shouldDrawButtonAsHighlighted,
                                shouldDrawButtonAsDown);
        return;
    }

    if (snowflakeIcon || listIcon || themeGearIcon || presetArrowDirection != 0
        || saveIcon || saveAsIcon || folderIcon
        || randomIcon || mixLockIcon || standardTextButton || midiIcon
        || gainMatchIcon || statisticsResetIcon)
    {
        const auto buttonBounds = bounds.reduced(0.5f);
        if (! mixLockIcon)
        {
            g.setColour(active && enabled ? (yellowActive ? templateTheme::ink(*this, juce::Colour(0xff47432c)) : activeColour.darker(0.32f))
                                         : templateTheme::ink(*this, juce::Colour(0xff242a30)));
            g.fillRoundedRectangle(buttonBounds, 3.0f);
            g.setColour(active && enabled ? (yellowActive ? templateTheme::ink(*this, knobIndicatorColour) : activeColour.brighter(0.12f))
                                         : (shouldDrawButtonAsHighlighted
                                                ? templateTheme::ink(*this, knobLabelColour)
                                                : templateTheme::ink(*this, juce::Colour(0xff59616a))));
            g.drawRoundedRectangle(buttonBounds, 3.0f, 1.0f);
        }

        const auto iconColour = mixLockIcon
            ? (active && enabled ? activeColour
                                 : templateTheme::ink(*this, juce::Colour(0xff69717b)))
            : presetArrowDirection != 0
            ? templateTheme::ink(*this, knobIndicatorColour).withAlpha(enabled ? 0.9f : 0.2f)
            : (enabled
                   ? (active ? (yellowActive ? templateTheme::ink(*this, knobIndicatorColour).brighter(0.12f) : juce::Colours::white) : templateTheme::ink(*this, knobValueColour))
                   : templateTheme::ink(*this, knobLabelColour).darker(0.45f));
        g.setColour(iconColour);
        if (mixLockIcon)
        {
            const auto centre = bounds.getCentre();
            const auto body = juce::Rectangle<float>(10.0f, 8.0f)
                .withCentre(centre.translated(0.0f, 2.5f));
            const auto shackle = juce::Rectangle<float>(7.0f, 8.0f)
                .withCentre(centre.translated(0.0f, -2.0f));
            g.drawRoundedRectangle(shackle, 3.5f, 1.5f);
            g.fillRoundedRectangle(body, 1.5f);
            g.setColour(templateTheme::ink(*this, juce::Colour(0xff242a30)));
            g.fillEllipse(centre.x - 1.0f, centre.y + 1.0f,
                          2.0f, 2.0f);
        }
        else if (midiIcon)
        {
            templatefx::artwork::drawMidiLearnIcon(g, bounds, iconColour);
        }
        else if (randomIcon)
        {
            g.setFont(juce::Font(juce::FontOptions(
                15.0f, juce::Font::bold)));
            g.drawText("!!!", button.getLocalBounds(),
                       juce::Justification::centred, false);
        }
        else if (static_cast<bool>(button.getProperties().getWithDefault("deltaIcon", false)))
        {
            juce::GlyphArrangement glyphs;
            glyphs.addLineOfText(juce::Font(juce::FontOptions(17.0f, juce::Font::bold)),
                                 button.getButtonText(), 0.0f, 0.0f);
            juce::Path symbol;
            glyphs.createPath(symbol);
            const auto ink = symbol.getBounds().getCentre();
            const auto centre = bounds.getCentre();
            symbol.applyTransform(juce::AffineTransform::translation(centre.x - ink.x, centre.y - ink.y));
            g.fillPath(symbol);
        }
        else if (gainMatchIcon)
        {
            // Equal levels: a centred equals sign, independent of font glyphs.
            const auto centre = bounds.getCentre();
            for (float offset : { -2.5f, 2.5f })
                g.drawLine(centre.x - 5.5f, centre.y + offset,
                           centre.x + 5.5f, centre.y + offset, 1.8f);
        }
        else if (statisticsResetIcon)
        {
            // Clockwise circular reset arrow sized for the compact square.
            const auto centre = bounds.getCentre();
            constexpr float radius = 5.5f;
            constexpr float end = juce::MathConstants<float>::twoPi + 0.24f;
            juce::Path arc;
            arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f,
                              1.15f, end, true);
            g.strokePath(arc, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                                  juce::PathStrokeType::rounded));
            const juce::Point<float> tangent(std::cos(end), std::sin(end));
            const juce::Point<float> normal(-tangent.y, tangent.x);
            const juce::Point<float> tip(centre.x + radius * std::sin(end),
                                         centre.y - radius * std::cos(end));
            const auto base = tip - tangent * 3.4f;
            juce::Path arrow;
            arrow.startNewSubPath(base + normal * 2.6f);
            arrow.lineTo(tip);
            arrow.lineTo(base - normal * 2.6f);
            g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved,
                                                    juce::PathStrokeType::rounded));
        }
        else if (standardTextButton)
        {
            g.setFont(juce::Font(juce::FontOptions(9.0f, juce::Font::bold)));
            if (static_cast<bool>(button.getProperties().getWithDefault("fxSelector", false)))
                g.drawText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(18).reduced(2, 2),
                           juce::Justification::centred, false);
            else g.drawFittedText(button.getButtonText(),
                             (static_cast<bool>(button.getProperties().getWithDefault("hasSequencerPower", false))
                                 ? button.getLocalBounds().withTrimmedLeft(16)
                                 : button.getLocalBounds()).reduced(5, 2),
                             juce::Justification::centred, 1);
        }
        else if (snowflakeIcon)
        {
            const auto centre = bounds.getCentre();
            const float radius = juce::jmin(bounds.getWidth(), bounds.getHeight())
                               * 0.275f;
            for (int axis = 0; axis < 3; ++axis)
            {
                const float angle = static_cast<float>(axis)
                                  * juce::MathConstants<float>::pi / 3.0f;
                const juce::Point<float> direction(std::cos(angle),
                                                    std::sin(angle));
                g.drawLine(centre.x - direction.x * radius,
                           centre.y - direction.y * radius,
                           centre.x + direction.x * radius,
                           centre.y + direction.y * radius, 1.5f);
            }
            g.fillEllipse(centre.x - 1.25f, centre.y - 1.25f, 2.5f, 2.5f);
        }
        else if (themeGearIcon)
        {
            templateTheme::drawGearIcon(g, bounds);
        }
        else if (listIcon)
        {
            const float left = bounds.getX() + bounds.getWidth() * 0.26f;
            const float lineLeft = bounds.getX() + bounds.getWidth() * 0.43f;
            const float lineRight = bounds.getRight() - bounds.getWidth() * 0.22f;
            for (int row = 0; row < 3; ++row)
            {
                const float y = bounds.getY() + bounds.getHeight()
                              * (0.31f + static_cast<float>(row) * 0.19f);
                g.fillEllipse(left - 1.25f, y - 1.25f, 2.5f, 2.5f);
                g.drawLine(lineLeft, y, lineRight, y, 1.5f);
            }
        }
        else if (presetArrowDirection != 0)
        {
            const auto centre = bounds.getCentre();
            const float arrowScale = static_cast<bool>(
                button.getProperties().getWithDefault(
                    "compactPresetArrow", false)) ? 0.75f : 1.0f;
            const float innerOffset = 2.0f * arrowScale;
            const float pointOffset = 3.0f * arrowScale;
            const float halfHeight = 7.0f * arrowScale;
            juce::Path arrow;
            if (presetArrowDirection < 0)
            {
                arrow.startNewSubPath(centre.x + innerOffset,
                                      centre.y - halfHeight);
                arrow.lineTo(centre.x - pointOffset, centre.y);
                arrow.lineTo(centre.x + innerOffset,
                             centre.y + halfHeight);
            }
            else
            {
                arrow.startNewSubPath(centre.x - innerOffset,
                                      centre.y - halfHeight);
                arrow.lineTo(centre.x + pointOffset, centre.y);
                arrow.lineTo(centre.x - innerOffset,
                             centre.y + halfHeight);
            }
            g.strokePath(arrow, juce::PathStrokeType(2.0f * arrowScale));
        }
        else if (folderIcon)
        {
            const auto icon = juce::Rectangle<float>(14.0f, 10.0f)
                .withCentre(bounds.getCentre().translated(0.0f, 1.0f));
            g.fillRoundedRectangle(icon, 1.5f);
            g.fillRect(icon.getX() + 1.5f, icon.getY() - 2.0f,
                       5.0f, 3.0f);
        }
        else
        {
            const auto icon = bounds.withSizeKeepingCentre(14.0f, 14.0f);

            g.drawRoundedRectangle(icon, 1.5f, 1.4f);
            g.fillRect(icon.getX() + 3.0f, icon.getY(),
                       icon.getWidth() - 6.0f, 5.0f);
            g.setColour(templateTheme::ink(*this, juce::Colour(0xff242a30)));
            g.fillRect(icon.getX() + 5.0f, icon.getY() + 1.0f,
                       icon.getWidth() - 9.0f, 3.0f);
            g.setColour(iconColour);
            g.drawRect(icon.getX() + 3.5f, icon.getBottom() - 7.0f,
                       icon.getWidth() - 7.0f, 5.0f, 1.2f);

            if (saveAsIcon)
            {
                const auto pencilStart = juce::Point<float>(
                    icon.getRight() - 4.0f, icon.getBottom() + 2.5f);
                const auto pencilEnd = juce::Point<float>(
                    icon.getRight() + 3.0f, icon.getBottom() - 4.5f);
                g.drawLine({ pencilStart, pencilEnd }, 2.8f);
                g.fillEllipse(pencilEnd.x - 1.6f, pencilEnd.y - 1.6f,
                              3.2f, 3.2f);
                g.drawLine(pencilStart.x - 1.3f, pencilStart.y + 1.3f,
                           pencilStart.x + 1.3f, pencilStart.y - 1.3f,
                           1.3f);
            }
        }
        return;
    }

    const bool centredLed = ledOnly || statusLedOnly;
    const float configuredLedDiameter = static_cast<float>(
        button.getProperties().getWithDefault("ledDiameter", -1.0f));
    const float diameter = configuredLedDiameter > 0.0f
                         ? configuredLedDiameter
                         : statusLedOnly
                           ? dca::compactRadio::smallSequencerDiameter
                           : ledOnly
                             ? juce::jmin(bounds.getWidth(), bounds.getHeight()) - 6.0f
                             : dca::compactRadio::labelLedDiameter(button);
    const juce::Font toggleFont(sequencerLabelStyle
        ? juce::FontOptions(10.5f, juce::Font::bold)
        : juce::FontOptions(11.0f));
    const float textWidth = statusLedOnly ? 0.0f
        : juce::GlyphArrangement::getStringWidth(toggleFont, button.getButtonText());
    const float contentWidth = diameter + 5.0f + textWidth;
    const float contentX = bounds.getCentreX() - contentWidth * 0.5f;
    const float fixedLedCentreX = static_cast<float>(button.getProperties()
        .getWithDefault("fixedLedCentreX", -1.0f));
    const juce::Point<float> centre = centredLed
        ? bounds.getCentre()
        : juce::Point<float>(fixedLedCentreX >= 0.0f
                                 ? fixedLedCentreX
                                 : contentX + diameter * 0.5f,
                             bounds.getCentreY());
    const auto ledBounds = juce::Rectangle<float>(diameter, diameter).withCentre(centre);
    const bool letteredAutoButton = static_cast<bool>(button.getProperties().getWithDefault("letteredAutoButton", false));
    const bool dimLabelLed = ! centredLed && sequencerLabelStyle && sequencerDimmed(button);
    if (dimLabelLed)
        g.beginTransparencyLayer(sequencerDisabledOpacity);
    if (letteredAutoButton)
    {
        // Match the existing yellow-active rectangular buttons, retaining the
        // original 12 px circular outline and the old unlit status colours.
        // No LED glow: the selected state is conveyed by fill, outline and A.
        const auto onFill = templateTheme::ink(*this, juce::Colour(0xff47432c));
        const auto onBorder = templateTheme::ink(*this, knobIndicatorColour);
        // Retain the chosen A state when its FX sleeps, but never show
        // amber on disabled controls. Distinguish selected/unselected in grey.
        g.setColour(active && enabled ? onFill
            : templateTheme::ink(*this, juce::Colour(enabled || active ? 0xff343940 : 0xff282c31)));
        g.fillEllipse(ledBounds);
        g.setColour(active && enabled ? onBorder
            : templateTheme::ink(*this, juce::Colour(enabled || active ? 0xff596069 : 0xff41474e)));
        g.drawEllipse(ledBounds, 1.0f);
        g.setColour(active && enabled ? onBorder.brighter(0.12f)
            : enabled ? templateTheme::ink(*this, knobValueColour)
            : sequencerDisabledText(button));
        // Centre the visible glyph outline rather than its font line box.
        const juce::Font letterFont(juce::FontOptions(8.0f, juce::Font::bold));
        juce::GlyphArrangement glyphs;
        glyphs.addLineOfText(letterFont, button.getButtonText(), 0.0f, 0.0f);
        juce::Path letter;
        glyphs.createPath(letter);
        const auto inkCentre = letter.getBounds().getCentre();
        letter.applyTransform(juce::AffineTransform::translation(centre.x - inkCentre.x, centre.y - inkCentre.y));
        g.fillPath(letter);
        return;
    }
    if (active && enabled)
    {
        g.setColour(activeColour.withAlpha(0.20f));
        g.fillEllipse(dca::compactRadio::unclippedGlow(ledBounds, bounds));
    }

    if (statusLedOnly)
    {
        const auto disabledActiveColour = activeColour.darker(0.72f);
        g.setColour(enabled
            ? (active ? activeColour : templateTheme::ink(*this, juce::Colour(0xff343940)))
            : (active ? disabledActiveColour : templateTheme::ink(*this, juce::Colour(0xff282c31))));
        g.fillEllipse(ledBounds);
        g.setColour(enabled
            ? (active ? activeColour.brighter(0.30f) : templateTheme::ink(*this, juce::Colour(0xff596069)))
            : (active ? disabledActiveColour.brighter(0.12f)
                      : templateTheme::ink(*this, juce::Colour(0xff41474e))));
        g.drawEllipse(ledBounds, 1.0f);
        if (button.getButtonText().isNotEmpty())
        {
            g.setColour(enabled
                ? (active ? templateTheme::ink(*this, juce::Colour(0xff17201b)) : templateTheme::ink(*this, knobValueColour))
                : templateTheme::ink(*this, knobValueColour).darker(0.45f));
            g.setFont(juce::Font(juce::FontOptions(8.0f, juce::Font::bold)));
            g.drawText(button.getButtonText(), ledBounds.toNearestInt(),
                       juce::Justification::centred, false);
        }
        return;
    }

    if (ledOnly)
    {
        g.setColour(templateTheme::ink(*this, juce::Colour(0xff24282e)));
        g.fillEllipse(ledBounds);
        g.setColour(active ? activeColour : templateTheme::ink(*this, juce::Colour(0xff69717b)));
        g.drawEllipse(ledBounds, 1.0f);

        const float iconRadius = diameter * 0.285f;
        const float gapAngle = juce::MathConstants<float>::pi * 0.23f;
        juce::Path powerRing;
        powerRing.addCentredArc(centre.x, centre.y, iconRadius, iconRadius, 0.0f,
                               gapAngle,
                               juce::MathConstants<float>::twoPi - gapAngle,
                               true);
        g.strokePath(powerRing, juce::PathStrokeType(1.8f,
                                                     juce::PathStrokeType::curved,
                                                     juce::PathStrokeType::rounded));
        g.drawLine(centre.x, centre.y - iconRadius * 0.82f,
                   centre.x, centre.y + iconRadius * 0.10f, 1.8f);
        return;
    }

    g.setColour(active ? activeColour : templateTheme::ink(*this, juce::Colour(0xff343940)));
    g.fillEllipse(ledBounds);
    g.setColour(active ? activeColour.brighter(0.30f) : templateTheme::ink(*this, juce::Colour(0xff596069)));
    g.drawEllipse(ledBounds, 1.0f);

    if (dimLabelLed)
        g.endTransparencyLayer();
    g.setColour(dimLabelLed ? sequencerDisabledText(button)
        : (button.isEnabled() ? button.findColour(juce::ToggleButton::textColourId)
                              : templateTheme::ink(*this, knobLabelColour).darker(0.35f)));
    g.setFont(toggleFont);
    const int textX = juce::roundToInt(fixedLedCentreX >= 0.0f
        ? centre.x + diameter * 0.5f + 5.0f
        : contentX + diameter + 5.0f);
    g.drawFittedText(button.getButtonText(), textX, 0,
                     juce::jmax(0, button.getWidth() - textX), button.getHeight(),
                     juce::Justification::centredLeft, 1);
}

void DynamisAudioProcessorEditor::LookAndFeel::getIdealPopupMenuSectionHeaderSizeWithOptions(
    const juce::String& text, int standardMenuItemHeight,
    int& idealWidth, int& idealHeight, const juce::PopupMenu::Options& options)
{
    if (!useZoomPopup)
    {
        juce::LookAndFeel_V4::getIdealPopupMenuSectionHeaderSizeWithOptions(
            text, standardMenuItemHeight, idealWidth, idealHeight, options);
        return;
    }
    const int rowHeight = options.getStandardItemHeight() > 0
        ? options.getStandardItemHeight() : standardMenuItemHeight;
    getIdealPopupMenuItemSizeWithOptions(
        text, false, rowHeight,
        idealWidth, idealHeight, options);
    if (rowHeight > 0)
        idealHeight = rowHeight;
}

void DynamisAudioProcessorEditor::LookAndFeel::drawPopupMenuItem(
    juce::Graphics& g, const juce::Rectangle<int>& area,
    bool isSeparator, bool isActive, bool isHighlighted, bool isTicked,
    bool hasSubMenu, const juce::String& text,
    const juce::String& shortcutKeyText, const juce::Drawable* icon,
    const juce::Colour* textColour)
{
    const auto insetArea = area.withTrimmedLeft(3).withTrimmedRight(3);
    juce::LookAndFeel_V4::drawPopupMenuItem(
        g, insetArea, isSeparator, isActive, isHighlighted, isTicked,
        hasSubMenu, text, shortcutKeyText, icon, textColour);
}

void DynamisAudioProcessorEditor::LookAndFeel::drawPopupMenuSectionHeader(
    juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& sectionName)
{
    if (!useZoomPopup)
    {
        juce::LookAndFeel_V4::drawPopupMenuSectionHeader(g, area, sectionName);
        return;
    }
    auto font = getPopupMenuFont();
    const auto itemTextBounds = area.reduced(1);
    font.setHeight(juce::jmin(
        font.getHeight(),
        static_cast<float>(itemTextBounds.getHeight()) / 1.3f));
    g.setFont(font.boldened());
    g.setColour(findColour(juce::PopupMenu::headerTextColourId));
    g.drawFittedText(sectionName, area.reduced(12, 0),
                     juce::Justification::centredLeft, 1, 1.0f);
}

void DynamisAudioProcessorEditor::LookAndFeel::drawPopupMenuBackground(
    juce::Graphics& g, int width, int height)
{
    g.fillAll(templateTheme::ink(*this, juce::Colour(0xff14181d)));
    g.setColour(getPopupBorderColour());
    g.drawRect(0, 0, width, height, 2);
}

juce::PopupMenu::Options
DynamisAudioProcessorEditor::LookAndFeel::getOptionsForComboBoxPopupMenu(
    juce::ComboBox& box, juce::Label& label)
{
    return juce::PopupMenu::Options()
        .withTargetComponent(&box)
        .withTargetScreenArea(box.getScreenBounds())
        .withPreferredPopupDirection(
            juce::PopupMenu::Options::PopupDirection::downwards)
        .withMinimumWidth(box.getWidth())
        .withMaximumNumColumns(1)
        .withStandardItemHeight(label.getHeight());
}

class DynamisAudioProcessorEditor::MidiLearnOverlay final : public juce::Component
{
public:
    explicit MidiLearnOverlay(DynamisAudioProcessorEditor& e) : editor(e)
    {
        setMouseCursor(juce::MouseCursor::NormalCursor);
    }
    void refresh()
    {
        std::vector<Target> next;
        const auto add = [&](juce::Component& component, const juce::String& id, juce::Rectangle<int> local, bool circle)
        {
            if (id.isEmpty() || !component.isShowing() || !component.isEnabled()
                || !editor.processor.isMidiLearnTarget(id)) return;
            auto b = getLocalArea(&component, local).toFloat();
            if (b.isEmpty()) return;
            for (auto& t : next)
                // The master and bank power LEDs have distinct parameter IDs.
                // Combine deliberate radio/nudge groups only as before.
                if (t.id == id && id != "sequencerEnabled")
                { t.bounds = t.bounds.getUnion(b); t.circle = false; return; }
            next.push_back({ id, b, circle, editor.processor.getMidiLearnCC(id), editor.processor.getArmedMidiLearn() == id });
        };
        const auto scan = [&](const auto& self, juce::Component& parent) -> void
        {
            for (int i = 0; i < parent.getNumChildComponents(); ++i)
            {
                auto* child = parent.getChildComponent(i);
                if (child == this || !child->isShowing()) continue;
                const auto id = child->getProperties().getWithDefault("midiLearnId", juce::var()).toString();
                if (id.isNotEmpty())
                {
                    if (auto* slider = dynamic_cast<juce::Slider*>(child))
                    {
                        const auto style = slider->getSliderStyle();
                        const bool rotary = style == juce::Slider::Rotary || style == juce::Slider::RotaryHorizontalDrag
                            || style == juce::Slider::RotaryVerticalDrag || style == juce::Slider::RotaryHorizontalVerticalDrag;
                        auto b = slider->getLookAndFeel().getSliderLayout(*slider).sliderBounds;
                        if (rotary)
                        {
                            const auto size = juce::jmin(b.getWidth(), b.getHeight());
                            const int diameter = juce::jmin(size, juce::roundToInt(size * 0.8f + 7.0f));
                            b = juce::Rectangle<int>(diameter, diameter).withCentre(b.getCentre());
                        }
                        add(*child, id, b, rotary);
                    }
                    else if (static_cast<bool>(child->getProperties().getWithDefault("letteredAutoButton", false)))
                        // Match the actual 12 px circular A, including symmetric
                        // room for the MIDI outline in its 19 px hit area.
                        add(*child, id, child->getLocalBounds().reduced(1), true);
                    else if (dynamic_cast<CircularTextToggle*>(child) != nullptr)
                        add(*child, id, child->getLocalBounds(), true);
                    else if (static_cast<bool>(child->getProperties().getWithDefault("sequencerBankPower", false)))
                        add(*child, id, juce::Rectangle<int>(8, 8).withCentre(child->getLocalBounds().getCentre()), true);
                    else add(*child, id, child->getLocalBounds(), false);
                    continue;
                }
                self(self, *child);
            }
        };
        scan(scan, editor.content);
        if (editor.sequencerOpen && editor.sequencerPanel != nullptr) editor.sequencerPanel->visitMidiTargetDials(add);
        if (next != targets)
        {
            targets = std::move(next);
            repaint();
            updateMouseCursor();
        }
    }
    bool hitTest(int, int) override
    {
        // Receive mouse moves across the whole panel so underlying controls
        // cannot show their own hand cursor outside a MIDI target.
        return true;
    }
    juce::MouseCursor getMouseCursor() override
    {
        // JUCE queries this when the mouse moves, including inside a single
        // overlay component. Use the real local outline hit test, not a cached
        // cursor state or the rectangular bounding box of a rotary.
        return juce::MouseCursor(find(getMouseXYRelative().toFloat(), false) != nullptr
            ? juce::MouseCursor::PointingHandCursor
            : juce::MouseCursor::NormalCursor);
    }
    void mouseEnter(const juce::MouseEvent&) override { updateMouseCursor(); }
    void mouseMove(const juce::MouseEvent&) override { updateMouseCursor(); }
    void mouseDrag(const juce::MouseEvent&) override { updateMouseCursor(); }
    void mouseDown(const juce::MouseEvent& event) override
    {
        const auto* target = find(event.position);
        if (target == nullptr) return;
        const auto id = target->id;
        if (event.mods.isRightButtonDown())
        {
            editor.processor.clearMidiLearn(id);
            editor.information.setText("MIDI LEARN | Assignment cleared.", juce::dontSendNotification);
        }
        else if (event.mods.isLeftButtonDown())
        {
            editor.processor.armMidiLearn(id);
            const auto* parameter = editor.processor.parameters.getParameter(id);
            if (templatefx::sequencer::baseId(id) == "sequencerStepNudge" || id == "sequencerGateNudge")
                editor.information.setText("MIDI LEARN | Turn an absolute MIDI CC knob for "
                    + juce::String(id == "sequencerStepNudge" ? "STEPS" : "GATE") + " nudge.",
                    juce::dontSendNotification);
            else
                editor.information.setText("MIDI LEARN | Move a MIDI controller for " + (parameter != nullptr ? parameter->getName(64) : (id == "sequencerWaveform" ? juce::String("WAVEFORM") : juce::String("USER"))) + ".", juce::dontSendNotification);
        }
        refresh();
    }
    void paint(juce::Graphics& g) override
    {
        for (const auto& target : targets)
        {
            const auto colour = target.armed ? templateTheme::ink(*this, juce::Colour(0xffffd46a)) : templateTheme::ink(*this, juce::Colour(0xff69bfff));
            g.setColour(colour.withAlpha(target.cc >= 0 || target.armed ? 1.0f : 0.7f));
            if (target.circle) g.drawEllipse(target.bounds, 1.5f);
            else g.drawRoundedRectangle(target.bounds, 2.0f, 1.3f);
            if (target.cc >= 0)
            {
                const auto badge = juce::Rectangle<float>(22.0f, 12.0f).withCentre(
                    { target.bounds.getCentreX(), target.bounds.getBottom() - 3.0f });
                g.setColour(templateTheme::ink(*this, juce::Colour(0xff316b9f)));
                g.fillRoundedRectangle(badge, 3.0f);
                g.setColour(templateTheme::ink(*this, juce::Colour(0xffa8d8ff)));
                g.drawRoundedRectangle(badge, 3.0f, 0.8f);
                g.setColour(juce::Colours::white);
                g.setFont(juce::FontOptions(9.0f, juce::Font::bold));
                g.drawText(juce::String(target.cc), badge.toNearestInt(), juce::Justification::centred, false);
            }
        }
    }
private:
    struct Target
    {
        juce::String id;
        juce::Rectangle<float> bounds;
        bool circle;
        int cc;
        bool armed;
        bool operator==(const Target& t) const { return id == t.id && bounds == t.bounds && circle == t.circle && cc == t.cc && armed == t.armed; }
    };
    const Target* find(juce::Point<float> point, bool includeBadge = true) const
    {
        for (auto it = targets.rbegin(); it != targets.rend(); ++it)
        {
            bool inside = it->bounds.contains(point);
            if (inside && it->circle)
            {
                const auto centre = it->bounds.getCentre();
                const auto dx = point.x - centre.x;
                const auto dy = point.y - centre.y;
                const auto radius = it->bounds.getWidth() * 0.5f;
                inside = dx * dx + dy * dy <= radius * radius;
            }
            if (inside || (includeBadge && it->cc >= 0
                && juce::Rectangle<float>(22.0f, 12.0f)
                    .withCentre({ it->bounds.getCentreX(),
                                  it->bounds.getBottom() - 3.0f })
                    .contains(point)))
                return &*it;
        }
        return nullptr;
    }
    DynamisAudioProcessorEditor& editor;
    std::vector<Target> targets;
};

void DynamisAudioProcessorEditor::setMidiLearnOpen(bool open)
{
    if (midiLearnOverlay == nullptr) return;
    midiLearnButton.setToggleState(open, juce::dontSendNotification);
    midiLearnOverlay->setVisible(open);
    if (open)
    {
        midiLearnOverlay->setBounds(content.getLocalBounds());
        midiLearnOverlay->toFront(false);
        // Keep the mode switch available above the full-panel overlay.
        midiLearnButton.toFront(false);
        midiLearnOverlay->refresh();
        information.setText("MIDI LEARN | Click a highlighted control, then move a MIDI CC controller. Right-click to clear.", juce::dontSendNotification);
    }
    else processor.cancelMidiLearn();
    // Refresh even if the pointer is stationary when entering/leaving Learn.
    updateMouseCursor();
}

DynamisAudioProcessorEditor::DynamisAudioProcessorEditor(DynamisAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    fxView = processor.getInstanceFxView();
    processor.serviceComponentTheme(true);
    const auto storedSettings = loadInterfaceSettings();
    const auto presetsDirectory = DynamisAudioProcessor::getPresetsDirectory();
    loadFavouritePresets();
    const auto storedPresetFile = processor.getCurrentPresetFile();
    const auto storedPresetFolder = storedPresetFile.getParentDirectory();
    if (storedPresetFile != juce::File()
        && (storedPresetFolder == presetsDirectory
            || storedPresetFolder.isAChildOf(presetsDirectory)))
    {
        currentPresetFile = storedPresetFile;
        selectedPresetFolder = storedPresetFolder;
    }

    const auto decodeSoftwareArtwork = [](const void* data, size_t size)
    {
        const auto decoded = juce::ImageFileFormat::loadFrom(data, size);
        if (!decoded.isValid()) return juce::Image();
        juce::Image software(decoded.getFormat(), decoded.getWidth(), decoded.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics graphics(software);
        graphics.drawImageAt(decoded, 0, 0);
        return software;
    };
    const auto logo = decodeSoftwareArtwork(BinaryData::logo_png, static_cast<size_t>(BinaryData::logo_pngSize));
    if (logo.isValid())
    {
        auto drawable = std::make_unique<juce::DrawableImage>();
        drawable->setImage(logo);
        logoDrawable = std::move(drawable);
    }
    // PNG canvases may include transparent padding. Measure the visible logo once.
    if (const auto* drawableImage = dynamic_cast<const juce::DrawableImage*>(logoDrawable.get()))
    {
        const auto image = drawableImage->getImage();
        if (image.isValid())
        {
            int left = image.getWidth(), right = 0;
            int top = image.getHeight(), bottom = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    if (image.getPixelAt(x, y).getAlpha() != 0)
                    {
                        left = juce::jmin(left, x); right = juce::jmax(right, x + 1);
                        top = juce::jmin(top, y); bottom = juce::jmax(bottom, y + 1);
                    }
            if (right > left && bottom > top)
                logoVisibleFraction = { static_cast<float>(left) / static_cast<float>(image.getWidth()),
                    static_cast<float>(top) / static_cast<float>(image.getHeight()),
                    static_cast<float>(right - left) / static_cast<float>(image.getWidth()),
                    static_cast<float>(bottom - top) / static_cast<float>(image.getHeight()) };
        }
    }
#if defined(DCA_HAS_BACKGROUND_PNG) && DCA_HAS_BACKGROUND_PNG
    backgroundImage = decodeSoftwareArtwork(
        BinaryData::background_png, static_cast<size_t>(BinaryData::background_pngSize));
#elif defined(DCA_HAS_BACKGROUND_JPG) && DCA_HAS_BACKGROUND_JPG
    backgroundImage = decodeSoftwareArtwork(
        BinaryData::background_jpg, static_cast<size_t>(BinaryData::background_jpgSize));
#endif
    lookAndFeel.setThemePalette(processor.componentPalette());
    zoomLookAndFeel.setThemePalette(processor.componentPalette());
    lookAndFeel.setPopupBorderColourProvider([this] { return themeAccent(); });
    zoomLookAndFeel.setPopupBorderColourProvider([this] { return themeAccent(); });
    setLookAndFeel(&lookAndFeel);
    addAndMakeVisible(content);
    content.addMouseListener(this, true);
    content.setInterceptsMouseClicks(false, true);

    logoHitArea.setName("Zoom");
    logoHitArea.setTooltip("Choose the interface zoom percentage");
    logoHitArea.setInterceptsMouseClicks(true, false);
    logoHitArea.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    content.addAndMakeVisible(logoHitArea);

    versionLabel.setText("v" + juce::String(JucePlugin_VersionString),
                         juce::dontSendNotification);
    versionLabel.setJustificationType(juce::Justification::centred);
    versionLabel.setColour(juce::Label::textColourId, knobIndicatorColour);
    versionLabel.setFont(juce::Font(juce::FontOptions(8.5f,
                                                     juce::Font::bold)));
    content.addAndMakeVisible(versionLabel);

    compressorDials[0] = addDial("threshold", "THRESHOLD", "Level above which compression begins.");
    compressorDials[1] = addDial("ratio", "RATIO", "Amount of compression above the threshold.");
    compressorDials[2] = addDial("knee", "KNEE", "Width of the smooth transition around the threshold. 0 dB is a hard knee.");
    compressorDials[3] = addDial("compAttack", "ATTACK", "Time for gain reduction to rise towards its target.");
    compressorDials[4] = addDial("compRelease", "RELEASE", "Time for gain reduction to return towards unity.");
    compressorDials[5] = addDial("makeup", "MAKEUP GAIN", "Adjust compressed signal level before MIX.");
    compAdvancedDials[0] = addDial("compScHP", "SIDECHAIN HIGHPASS", "Reduce low-frequency contribution to compression detection. 0 Hz is Off.");
    compAdvancedDials[1] = addDial("compScLP", "SIDECHAIN LOWPASS", "Reduce high-frequency contribution to compression detection. 20 kHz is Off.");
    compAdvancedDials[2] = addDial("compLink", "STEREO LINK", "0% independent left/right, 100% linked to the stronger channel.");
    compAdvancedDials[0]->label.setText("SC HP", juce::dontSendNotification);
    compAdvancedDials[1]->label.setText("SC LP", juce::dontSendNotification);
    compAdvancedDials[2]->label.setText("LINK", juce::dontSendNotification);
    const auto setupDetectorFrequency = [](Dial* dial, size_t i)
    {
        dial->slider.textFromValueFunction = [i](double value)
        {
            if ((i == 0 && value <= 0.0) || (i == 1 && value >= 20000.0)) return juce::String("Off");
            return value >= 1000.0
                ? juce::String(value / 1000.0, 3).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " kHz"
                : juce::String(value, 0) + " Hz";
        };
        dial->slider.valueFromTextFunction = [i](const juce::String& text)
        {
            if (text.trim().equalsIgnoreCase("off")) return i == 0 ? 0.0 : 20000.0;
            return text.getDoubleValue() * (text.containsIgnoreCase("k") ? 1000.0 : 1.0);
        };
        dial->slider.updateText();
    };
    for (size_t i = 0; i < 2; ++i) setupDetectorFrequency(compAdvancedDials[i], i);
    compCharacterDials[0] = addDial("compDrive", "DRIVE", "Add progressively stronger soft saturation to the compressed path.");
    compCharacterDials[1] = addDial("compPunch", "PUNCH", "Preserve rising transients by momentarily relaxing gain reduction.");
    compCharacterDials[2] = addDial("compBlend", "BLEND", "Blend the compressor wet path with its own input, independently of global MIX.");
    expanderDials[0] = addDial("expThreshold", "THRESHOLD", "Level below which quiet signals are attenuated.");
    expanderDials[1] = addDial("expRatio", "RATIO", "Downward expansion ratio; 1:1 is neutral. Ignored in Gate mode.");
    expanderDials[2] = addDial("expRange", "RANGE", "Maximum attenuation below threshold.");
    expanderDials[3] = addDial("expAttack", "ATTACK", "Time for the expander or noise gate to open.");
    expanderDials[4] = addDial("expHold", "HOLD", "Time the expander remains open after crossing the closing threshold.");
    expanderDials[5] = addDial("expRelease", "RELEASE", "Time for attenuation to increase when closing.");
    expanderDials[6] = addDial("expHysteresis", "HYSTERESIS", "Closing threshold offset below the opening threshold.");
    expanderDials[7] = addDial("expLink", "STEREO LINK", "0% independent left/right expansion or gating; 100% uses the louder filtered key for both channels. Applies to Peak/RMS and Automatic Release.");
    expDetectorDials[0] = addDial("expScHP", "SIDECHAIN HIGHPASS", "Reduces low-frequency contribution to the expander detector. 0 Hz is Off.");
    expDetectorDials[1] = addDial("expScLP", "SIDECHAIN LOWPASS", "Reduces high-frequency contribution to the expander detector. 20 kHz is Off.");
    expDetectorDials[0]->label.setText("SC HP", juce::dontSendNotification);
    expDetectorDials[1]->label.setText("SC LP", juce::dontSendNotification);
    for (size_t i = 0; i < expDetectorDials.size(); ++i) setupDetectorFrequency(expDetectorDials[i], i);
    limiterDials[0] = addDial("limThreshold", "THRESHOLD", "Lower to drive more signal into the limiter.");
    limiterDials[1] = addDial("limCeiling", "CEILING", "Maximum output sample peak; with True Peak enabled, the target reconstructed peak ceiling.");
    limiterDials[2] = addDial("limRelease", "RELEASE", "Recovery time; with AUTO, also sets the scale of programme-dependent release.");
    limiterDials[3] = addDial("limLink", "STEREO LINK", "0% independent left and right limiting; 100% keeps both channels fully linked.");
    limiterDials[4] = addDial("limHold", "HOLD", "Hold gain reduction after a peak before allowing recovery.");
    limiterDials[5] = addDial("limKnee", "KNEE", "Softens the transition into limiting below the ceiling. Zero retains the hard knee.");
    limiterDials[6] = addDial("limTransientShape", "TRANSIENT SHAPE", "Shapes the anticipatory gain ramp: negative is sharper, positive starts attenuation sooner. Requires Lookahead.");
    limiterDials[7] = addDial("limReleaseShape", "RELEASE SHAPE", "Changes recovery shape: negative starts faster, positive starts more gently. Zero retains the original exponential release.");
    ottDials[0]=addDial("mbUpDepth","UPWARD STRENGTH","Scale upward compression gain across the three bands. 0% disables upward lift; 100% retains the full per-band curve.");
    ottDials[1]=addDial("mbDownDepth","DOWNWARD STRENGTH","Scale downward compression gain reduction across the three bands. 0% disables downward reduction; 100% retains the full per-band curve.");
    ottDials[0]->label.setText("UP",juce::dontSendNotification);
    ottDials[1]->label.setText("DOWN",juce::dontSendNotification);
    mbCrossDials[0] = addDial("mbLowCross", "LOW/MID", "Low and mid band crossover frequency.");
    mbCrossDials[1] = addDial("mbHighCross", "MID/HIGH", "Mid and high band crossover frequency.");
    mbCrossDials[0]->label.setText("LO/MID", juce::dontSendNotification);
    mbCrossDials[1]->label.setText("MID/HI", juce::dontSendNotification);
    for (auto* dial : mbCrossDials)
    {
        dial->slider.textFromValueFunction = [](double value) {
            return value >= 1000.0 ? juce::String(value / 1000.0, 3).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " kHz"
                                   : juce::String(value, 0) + " Hz";
        };
        dial->slider.valueFromTextFunction = [](const juce::String& text) {
            return text.getFloatValue() * (text.containsIgnoreCase("k") ? 1000.0 : 1.0);
        };
        dial->slider.updateText();
    }
    const char* mbCaptions[] = { "THRESHOLD", "RATIO", "KNEE", "ATTACK", "RELEASE", "MAKEUP GAIN" };
    const char* mbTips[] = { "Level at which band compression begins.", "Amount of band compression above threshold.",
        "Width of the soft-knee transition.", "Time for band gain reduction to rise.",
        "Time for band gain reduction to recover.", "Gain applied to this band after compression." };
    for (size_t band = 0; band < dynamis::bandCount; ++band)
        for (size_t control = 0; control < dynamis::bandControls; ++control)
            mbBandDials[band][control] = addDial(dynamis::bandIds[band][control], mbCaptions[control], mbTips[control]);
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const auto name = juce::String(dynamis::bandFullNames[band]) + " Mix";
        auto* dial = addDial(dynamis::bandMixIds[band], name.toRawUTF8(),
            "Blend the unprocessed crossover band with its compressed and makeup-adjusted signal. -100% dry, 0% balanced, 100% wet.");
        mbMixDials[band] = dial;
        dial->label.setText("MIX", juce::dontSendNotification);
        dial->slider.setCentreDetent(50.0);
        dial->slider.textFromValueFunction = [](double value)
        {
            const double signedValue = 2.0 * value - 100.0;
            return juce::String(signedValue == 0.0 ? 0.0 : signedValue, 1) + "%";
        };
        dial->slider.valueFromTextFunction = [](const juce::String& text)
        { return juce::jlimit(0.0, 100.0, 50.0 + 0.5 * static_cast<double>(text.getFloatValue())); };
        dial->slider.updateText();
    }
    const char* abbreviated[] = { "THRESH", "RATIO", "KNEE", "ATT", "REL", "GAIN" };
    const auto setUnits = [](Dial* dial, const char* suffix, int precision)
    {
        const juce::String unit(suffix);
        dial->slider.textFromValueFunction = [unit, precision](double value)
        {
            auto number = juce::String(value == 0.0 ? 0.0 : value, precision);
            if (precision > 0) number = number.trimCharactersAtEnd("0").trimCharactersAtEnd(".");
            return number + unit;
        };
        dial->slider.valueFromTextFunction = [](const juce::String& text) { return text.getDoubleValue(); };
        dial->slider.updateText();
    };
    for(auto* dial:ottDials) setUnits(dial,"%",1);
    setUnits(compAdvancedDials[2], "%", 1);
    setUnits(compCharacterDials[0], " dB", 1);
    setUnits(compCharacterDials[1], "%", 1);
    setUnits(compCharacterDials[2], "%", 1);
    const char* units[] = { " dB", ":1", " dB", " ms", " ms", " dB" };
    for (size_t control = 0; control < compressorDials.size(); ++control)
    {
        compressorDials[control]->label.setText(abbreviated[control], juce::dontSendNotification);
        setUnits(compressorDials[control], units[control], 1);
        for (auto& group : mbBandDials)
        {
            group[control]->label.setText(control == 0 ? "THR" : abbreviated[control], juce::dontSendNotification);
            setUnits(group[control], units[control], 1);
        }
    }
    const char* expLabels[] = { "THRESH", "RATIO", "RANGE", "ATT", "HOLD", "REL", "HYST", "LINK" };
    const char* expUnits[] = { " dB", ":1", " dB", " ms", " ms", " ms", " dB", "%" };
    for (size_t i = 0; i < expanderDials.size(); ++i)
    {
        expanderDials[i]->label.setText(expLabels[i], juce::dontSendNotification);
        setUnits(expanderDials[i], expUnits[i], 1);
    }
    limiterDials[0]->label.setText("THRESH", juce::dontSendNotification);
    limiterDials[2]->label.setText("REL", juce::dontSendNotification);
    setUnits(limiterDials[0], " dB", 1);
    setUnits(limiterDials[1], " dB", 1);
    setUnits(limiterDials[2], " ms", 1);
    limiterDials[3]->label.setText("LINK", juce::dontSendNotification);
    setUnits(limiterDials[3], "%", 1);
    setUnits(limiterDials[4], " ms", 1);
    setUnits(limiterDials[5], " dB", 1);
    setUnits(limiterDials[6], "%", 1);
    setUnits(limiterDials[7], "%", 1);
    limiterDials[6]->label.setText("TR SHAPE", juce::dontSendNotification);
    limiterDials[7]->label.setText("REL SHAPE", juce::dontSendNotification);
    const auto setupButton = [this](juce::ToggleButton& button, const juce::String& label, const juce::String& fullName, const juce::String& tip)
    {
        button.setButtonText(label);
        button.setName(fullName);
        button.setTooltip(tip);
        button.setClickingTogglesState(true);
        button.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        button.getProperties().set("standardTextButton", true);
        button.getProperties().set("yellowActive", true);
        content.addAndMakeVisible(button);
    };
    const auto setupAutomaticButton = [&setupButton](juce::ToggleButton& button, const juce::String& fullName,
                                                     const juce::String& tip)
    {
        setupButton(button, "A", fullName, tip);
        auto& properties = button.getProperties();
        properties.remove("standardTextButton");
        properties.set("statusLedOnly", true);
        properties.set("ledDiameter", 12.0f);
        properties.set("letteredAutoButton", true);
        properties.set("activeColour", knobIndicatorColour.toString());
    };
    const auto setupSelector = [this, &setupButton](FxSelectorButton& selector, juce::ToggleButton& power,
                                                   FxView view, const char* caption, const char* fullName, const char* tip)
    {
        setupButton(selector, caption, fullName, tip);
        selector.getProperties().set("fxSelector", true);
        selector.setClickingTogglesState(false);
        selector.onClick = [this, view] { selectFxView(view); };
        selector.setToggleState(view == fxView, juce::dontSendNotification);
        if (view != FxView::limiter)
        {
            const auto stage = view == FxView::compressor ? dynamis::FxStage::compressor
                : view == FxView::expander ? dynamis::FxStage::expander : dynamis::FxStage::multiband;
            selector.setTooltip(juce::String(tip) + " Click to select this effect; drag to another FX slot to swap processing order.");
            selector.onOrderDrag = [this, stage](const juce::MouseEvent& event, bool firstMove) { moveFxOrderDrag(event, stage, firstMove); };
            selector.onOrderDrop = [this](const juce::MouseEvent& event) { finishFxOrderDrag(event); };
        }
        power.setButtonText({});
        power.setName(fullName);
        power.setTooltip(tip);
        power.setClickingTogglesState(true);
        power.setMouseCursor(juce::MouseCursor::PointingHandCursor);
        power.getProperties().set("statusLedOnly", true);
        power.getProperties().set("sequencerBankPower", true);
        power.getProperties().set("activeColour", juce::Colour(0xff42d6ff).toString());
        content.addAndMakeVisible(power);
        power.toFront(false);
    };
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const juce::String bandName(dynamis::bandFullNames[band]);
        auto& box = mbModeBoxes[band];
        // Alphabetical menu, stable mapping to BandMode values.
        box.addItem("Both", 3);
        box.addItem("Down", 1);
        box.addItem("Up", 2);
        box.setName(bandName + " Compression Direction");
        box.setTooltip("Downward reduces loud peaks; Upward lifts quiet detail; Both combines them around the threshold.");
        box.setJustificationType(juce::Justification::centred);
        box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff19151f));
        box.setColour(juce::ComboBox::textColourId, knobValueColour);
        box.setColour(juce::ComboBox::outlineColourId, knobTrackColour);
        box.setColour(juce::ComboBox::arrowColourId, knobIndicatorColour);
        box.setScrollWheelEnabled(true);
        box.getProperties().set("compactClosedCombo", true);
        box.getProperties().set("midiLearnId", dynamis::bandModeIds[band]);
        content.addAndMakeVisible(box);
        mbModeAttachments[band] = std::make_unique<dca::SortedChoiceAttachment>(
            *processor.parameters.getParameter(dynamis::bandModeIds[band]), box);
        auto& link = mbLinkBoxes[band];
        for (int choice = 0; choice < 5; ++choice)
            link.addItem(juce::String(choice * 25) + "%", choice + 1);
        link.setName(bandName + " Stereo Link");
        link.setTooltip("Stereo Link: 0% independent left/right, 100% fully linked. Intermediate values blend independent and shared gain in dB.");
        link.setJustificationType(juce::Justification::centred);
        link.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff19151f));
        link.setColour(juce::ComboBox::textColourId, knobValueColour);
        link.setColour(juce::ComboBox::outlineColourId, knobTrackColour);
        link.setColour(juce::ComboBox::arrowColourId, knobIndicatorColour);
        link.setScrollWheelEnabled(true);
        link.getProperties().set("compactClosedCombo", true);
        link.getProperties().set("midiLearnId", dynamis::bandLinkIds[band]);
        content.addAndMakeVisible(link);
        mbLinkAttachments[band] = std::make_unique<dca::SortedChoiceAttachment>(
            *processor.parameters.getParameter(dynamis::bandLinkIds[band]), link);
        auto& power = mbBandPowerButtons[band];
        power.setButtonText({});
        power.setName(bandName + " Power");
        power.setTooltip("Enables compression and makeup for this band. Off passes the band without processing; Solo temporarily overrides Off.");
        power.setClickingTogglesState(true);
        power.getProperties().set("statusLedOnly", true);
        power.getProperties().set("sequencerBankPower", true);
        power.getProperties().set("activeColour", powerLedColour.toString());
        power.getProperties().set("midiLearnId", dynamis::bandBypassIds[band]);
        content.addAndMakeVisible(power);
        // Keep the original inverted Bypass parameter and automation ID.
        // Existing saved states and MIDI mappings therefore remain valid.
        mbBandPowerAttachments[band] = std::make_unique<juce::ParameterAttachment>(
            *processor.parameters.getParameter(dynamis::bandBypassIds[band]),
            [this, band](float value) {
                mbBandPowerButtons[band].setToggleState(value < 0.5f, juce::dontSendNotification);
            });
        power.onClick = [this, band] {
            mbBandPowerAttachments[band]->setValueAsCompleteGesture(
                mbBandPowerButtons[band].getToggleState() ? 0.0f : 1.0f);
        };
        mbBandPowerAttachments[band]->sendInitialUpdate();
        setupButton(mbSoloButtons[band], "SOLO", bandName + " Solo",
            "Auditions this band in the multiband wet path, temporarily overriding its power-off state. Multiple solos combine.");
        mbSoloButtons[band].getProperties().set("midiLearnId", dynamis::bandSoloIds[band]);
        mbSoloAttachments[band] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, dynamis::bandSoloIds[band], mbSoloButtons[band]);
        setupButton(mbRmsButtons[band], "RMS", bandName + " RMS Detection",
            "Switches this band's stereo-linked detector from Peak to 10 ms RMS for smoother response to sustained signals. Applies to all compression directions.");
        mbRmsButtons[band].getProperties().set("midiLearnId", dynamis::bandRmsIds[band]);
        mbRmsAttachments[band] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, dynamis::bandRmsIds[band], mbRmsButtons[band]);
        setupAutomaticButton(mbAutoReleaseButtons[band], bandName + " Automatic Release",
            "Adapts this band's release to signal demand (approximately 0.35 to 3 times the REL setting). Applies to Peak/RMS, all directions and stereo links.");
        mbAutoReleaseButtons[band].getProperties().set("midiLearnId", dynamis::bandAutoReleaseIds[band]);
        mbAutoReleaseAttachments[band] = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
            processor.parameters, dynamis::bandAutoReleaseIds[band], mbAutoReleaseButtons[band]);
    }
    const auto setupSlope = [this](SteppedComboBox& box, const char* id, const char* name, const char* tip)
    {
        box.setName(name);
        box.setTooltip(tip);
        box.setJustificationType(juce::Justification::centred);
        box.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff19151f));
        box.setColour(juce::ComboBox::textColourId, knobValueColour);
        box.setColour(juce::ComboBox::outlineColourId, knobTrackColour);
        box.setColour(juce::ComboBox::arrowColourId, knobIndicatorColour);
        box.getProperties().set("compactClosedCombo", true);
        box.getProperties().set("midiLearnId", id);
        content.addAndMakeVisible(box);
    };
    const std::array<const char*,4> slopeIds {"compScHPSlope", "compScLPSlope", "expScHPSlope", "expScLPSlope"};
    for (size_t i=0; i<detectorSlopeBoxes.size(); ++i)
    {
        auto& box=detectorSlopeBoxes[i];
        const bool high=(i%2)==0;
        for (int choice=0;choice<5;++choice)
            box.addItem(juce::String(high?"HP ":"LP ") + juce::String(std::array<int,5>{6,12,24,48,72}[static_cast<size_t>(choice)]) + " dB", choice+1);
        setupSlope(box, slopeIds[i], high?"Sidechain Highpass Slope":"Sidechain Lowpass Slope",
            "Select detector filter steepness in dB per octave. 6 dB preserves the original response; 12, 24, 48 and 72 dB/oct use Butterworth filters.");
        detectorSlopeAttachments[i]=std::make_unique<dca::SortedChoiceAttachment>(*processor.parameters.getParameter(slopeIds[i]),box);
    }
    limThresholdCeilingLink=std::make_unique<CircularTextToggle>();
    limThresholdCeilingLink->setName("Link Threshold and Ceiling");
    limThresholdCeilingLink->setTooltip("Link Threshold and Ceiling so manual knob gestures move both by the same dB change, retaining their gain difference. Stops at the first limit.");
    limThresholdCeilingLink->setClickingTogglesState(true);
    auto& linkProperties=limThresholdCeilingLink->getProperties();
    linkProperties.set("rangeLinkIcon",true);
    linkProperties.set("yellowActive",true);
    linkProperties.set("compactRangeLink",true);
    linkProperties.set("activeColour",controlAccentColour.toString());
    linkProperties.set("midiLearnId","limThresholdCeilingLink");
    content.addAndMakeVisible(*limThresholdCeilingLink);
    limThresholdCeilingLinkAttachment=std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters,"limThresholdCeilingLink",*limThresholdCeilingLink);
    // Only link genuine slider gestures; host or preset recall must never
    // overwrite either saved parameter. Other automated values stay independent.
    for (int index=0;index<2;++index)
    {
        auto& slider=limiterDials[static_cast<size_t>(index)]->slider;
        slider.onDragStart=[this,index]
        {
            if (!limThresholdCeilingLink->getToggleState()) return;
            linkedLimiterGesture=index;
            linkedLimiterOffset=limiterDials[1]->slider.getValue()-limiterDials[0]->slider.getValue();
        };
        slider.onDragEnd=[this] { linkedLimiterGesture=-1; };
        const auto old=slider.onValueChange;
        slider.onValueChange=[this,index,old]
        {
            if (old) old();
            if (movingLinkedLimiter || linkedLimiterGesture!=index || !limThresholdCeilingLink->getToggleState()) return;
            const juce::ScopedValueSetter<bool> guard(movingLinkedLimiter,true);
            auto& threshold=limiterDials[0]->slider;
            auto& ceiling=limiterDials[1]->slider;
            const double low=juce::jmax(threshold.getMinimum(),ceiling.getMinimum()-linkedLimiterOffset);
            const double high=juce::jmin(threshold.getMaximum(),ceiling.getMaximum()-linkedLimiterOffset);
            const double t=juce::jlimit(low,high,index==0?threshold.getValue():ceiling.getValue()-linkedLimiterOffset);
            threshold.setValue(t,juce::sendNotificationSync);
            ceiling.setValue(t+linkedLimiterOffset,juce::sendNotificationSync);
        };
    }
    setupButton(ottSetupButton,"SET","OTT-style Multiband Setup",
        "Set the three existing MBC bands to an aggressive upward/downward compression starting point. Only MBC controls are changed; adjust each band afterwards.");
    ottSetupButton.setClickingTogglesState(false);
    ottSetupButton.onClick=[this] { applyOttSetup(); };
    setupButton(ottViewButton,"OTT","OTT Controls","Show independent upward/downward strength knobs and the OTT-style setup button. Does not change the sound.");
    ottView=processor.getInstanceOttView();
    ottViewButton.setToggleState(ottView,juce::dontSendNotification);
    ottViewButton.setClickingTogglesState(true);
    ottViewButton.onClick=[this]
    {
        ottView=ottViewButton.getToggleState();
        processor.setInstanceOttView(ottView);
        ottSetupButton.setVisible(ottView && !presetBrowserOpen && fxView==FxView::multiband);
        for(auto* dial:ottDials)
        {
            dial->label.setVisible(ottSetupButton.isVisible());
            dial->slider.setVisible(ottSetupButton.isVisible());
        }
        repaint();
    };
    compModeBox.addItem("Both", 3);
    compModeBox.addItem("Down", 1);
    compModeBox.addItem("Up", 2);
    setupSlope(compModeBox, "compMode", "Compressor Direction",
        "Downward reduces loud peaks; Upward lifts quiet detail; Both combines them around the threshold.");
    compModeBox.setScrollWheelEnabled(true);
    compModeAttachment = std::make_unique<dca::SortedChoiceAttachment>(
        *processor.parameters.getParameter("compMode"), compModeBox);
    mbSlopeBox.addItem("6 dB", 1);
    mbSlopeBox.addItem("12 dB", 2);
    mbSlopeBox.addItem("24 dB", 3);
    setupSlope(mbSlopeBox, "mbSlope", "Low/Mid Crossover Slope",
        "Selects 6, 12 or 24 dB/octave for the Low/Mid crossover; Mid/High follows this choice when set to LINK.");
    mbSlopeAttachment = std::make_unique<dca::SortedChoiceAttachment>(
        *processor.parameters.getParameter("mbSlope"), mbSlopeBox);
    mbHighSlopeBox.addItem("LINK", 1);
    mbHighSlopeBox.addItem("6 dB", 2);
    mbHighSlopeBox.addItem("12 dB", 3);
    mbHighSlopeBox.addItem("24 dB", 4);
    setupSlope(mbHighSlopeBox, "mbHighSlope", "Mid/High Crossover Slope",
        "LINK follows Low/Mid. Select 6, 12 or 24 dB/octave to set the Mid/High crossover independently.");
    mbHighSlopeAttachment = std::make_unique<dca::SortedChoiceAttachment>(
        *processor.parameters.getParameter("mbHighSlope"), mbHighSlopeBox);
    setupSelector(compViewButton, compPowerButton, FxView::compressor, "COMP", "Compressor", "Reduces dynamic range above the threshold.");
    setupSelector(multibandTabButton, mbPowerButton, FxView::multiband, "MBC", "Multi-Band Compressor", "Compresses low, mid and high frequency bands independently.");
    setupSelector(limViewButton, limPowerButton, FxView::limiter, "LMTR", "Limiter", "Limits output sample peaks to the selected ceiling.");
    setupSelector(expViewButton, expPowerButton, FxView::expander, "EXP", "Expander", "Attenuates signals below the threshold using expansion or noise gating.");
    // Expose each option group in its own vertical radio column. The
    // attachments keep the original choice IDs and actual indices, including
    // existing presets, host automation and grouped MIDI Learn.
    const auto setupChoiceRadios = [this](auto& radios, juce::Label& heading,
        std::unique_ptr<juce::ParameterAttachment>& attachment, const juce::StringArray& captions,
        const char* id, const char* label, const char* fullName, const char* tip)
    {
        dca::compactRadio::configureHeading(heading);
        heading.setText(label, juce::dontSendNotification);
        heading.setName(fullName);
        heading.setTooltip(tip);
        heading.setInterceptsMouseClicks(false, false);
        content.addAndMakeVisible(heading);
        auto* const group = &radios;
        for (size_t i = 0; i < radios.size(); ++i)
        {
            auto& radio = radios[i];
            radio.setButtonText(captions[static_cast<int>(i)]);
            radio.setName(fullName);
            radio.setTooltip(tip);
            dca::compactRadio::configure(radio);
            radio.getProperties().set("dimChoiceRadio", true);
            radio.getProperties().set("midiLearnId", id);
            radio.setClickingTogglesState(false);
            content.addAndMakeVisible(radio);
        }
        if (auto* parameter = processor.parameters.getParameter(id))
        {
            attachment = std::make_unique<juce::ParameterAttachment>(*parameter,
                [group](float value)
                {
                    const int selected = juce::jlimit(0, static_cast<int>(group->size()) - 1, juce::roundToInt(value));
                    for (size_t i = 0; i < group->size(); ++i)
                        (*group)[i].setToggleState(static_cast<int>(i) == selected, juce::dontSendNotification);
                }, nullptr);
            auto* const binding = attachment.get();
            for (size_t i = 0; i < radios.size(); ++i)
                radios[i].onClick = [binding, i] { binding->setValueAsCompleteGesture(static_cast<float>(i)); };
            attachment->sendInitialUpdate();
        }
    };
    juce::StringArray kneeCaptions { "Off" }, lookCaptions { "Off" }, osCaptions { "Off" };
    for (size_t i = 1; i < dynamis::expanderKneeWidths.size(); ++i)
        kneeCaptions.add(juce::String(dynamis::expanderKneeWidth(static_cast<int>(i)), 0) + " dB");
    setupChoiceRadios(expKneeRadios, expKneeHeading, expKneeAttachment, kneeCaptions,
        "expKnee", "KNEE", "Knee",
        "Smooths the expansion curve immediately below the threshold. Off is a hard knee; 3, 6 or 12 dB progressively soften the transition. Ignored in Noise Gate mode.");
    for (size_t i = 1; i < dynamis::lookaheadTimesMs.size(); ++i)
        lookCaptions.add(juce::String(dynamis::lookaheadTimesMs[i], 0) + " ms");
    for (size_t i = 1; i < dynamis::limiterOversamplingFactors.size(); ++i)
        osCaptions.add(juce::String(dynamis::limiterOversamplingFactors[i]) + "x");
    setupChoiceRadios(limLookaheadRadios, limLookaheadHeading, limLookaheadAttachment, lookCaptions,
        "limLookahead", "LOOK", "Limiter Lookahead",
        "Anticipates peaks with a gradual gain attack. Off removes lookahead latency; Oversampling and True Peak may add their own latency. Change with playback stopped for best host compensation.");
    setupChoiceRadios(limOversamplingRadios, limOversamplingHeading, limOversamplingAttachment, osCaptions,
        "limOversampling", "OS", "Limiter Oversampling",
        "Processes limiting at 2, 4 or 8 times the host sample rate using linear-phase filters. Off retains the native sample rate. Changes plugin latency; adjust with playback stopped.");
    setupButton(limTruePeakButton, "TP", "Limiter True Peak",
        "Estimates inter-sample peaks after downsampling and applies conservative protection. Adds latency independently of Oversampling and Lookahead.");
    limTruePeakButton.getProperties().set("midiLearnId", "limTruePeak");
    limTruePeakAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "limTruePeak", limTruePeakButton);
    setupAutomaticButton(limAutoButton, "Automatic Release", "Automatic release: recover faster after short peaks and slower under sustained gain reduction. RELEASE sets the base time.");
    limAutoButton.getProperties().set("midiLearnId", "limAuto");
    limAutoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "limAuto", limAutoButton);
    setupButton(expGateButton, "GATE", "Noise Gate Mode", "Use a noise gate instead of downward expansion; RANGE sets attenuation.");
    expGateButton.getProperties().set("midiLearnId", "expGate");
    setupButton(expExternalButton, "EXT SC", "External Sidechain", "Uses the host sidechain input to trigger expansion or noise gating independently of the compressor. Falls back to internal detection if the host sidechain bus is disabled.");
    expExternalButton.getProperties().set("midiLearnId", "expExternal");
    expExternalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "expExternal", expExternalButton);
    expGateAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "expGate", expGateButton);
    setupButton(expRmsButton, "PEAK", "Peak/RMS Detection",
        "Switch between Peak and 10 ms RMS detection of the filtered sidechain in Expander and Noise Gate modes.");
    expRmsButton.getProperties().set("midiLearnId", "expRms");
    expRmsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "expRms", expRmsButton);
    setupAutomaticButton(expAutoReleaseButton, "Automatic Release",
        "Adapts closing speed to the duration of the active signal: quicker after brief hits, slower after sustained notes. RELEASE sets the base time; ATTACK, HOLD and HYSTERESIS remain independent.");
    expAutoReleaseButton.getProperties().set("midiLearnId", "expAutoRelease");
    expAutoReleaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "expAutoRelease", expAutoReleaseButton);
    expPowerButton.getProperties().set("midiLearnId", "expEnabled");
    expPowerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "expEnabled", expPowerButton);
    mbPowerButton.getProperties().set("midiLearnId", "mbEnabled");
    mbPowerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "mbEnabled", mbPowerButton);
    setupButton(compRmsButton, "PEAK", "Compressor Detection", "Switch between peak and RMS detection.");
    setupAutomaticButton(compAutoButton, "Automatic Makeup", "Automatic static makeup compensation in Down and Both modes; manual MAKEUP remains an offset. Up mode uses manual gain only.");
    setupAutomaticButton(compAutoReleaseButton, "Automatic Release",
        "Program-dependent release: shorter recovery after brief peaks, slower recovery under sustained compression. RELEASE sets the base time.");
    setupButton(compExternalButton, "EXT SC", "External Sidechain", "Use the host sidechain input for the compressor; internal detection if the bus is disabled.");
    compRmsButton.getProperties().set("midiLearnId", "compRms");
    compAutoButton.getProperties().set("midiLearnId", "compAuto");
    compAutoReleaseButton.getProperties().set("midiLearnId", "compAutoRelease");
    compExternalButton.getProperties().set("midiLearnId", "compExternal");
    compRmsAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "compRms", compRmsButton);
    compAutoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "compAuto", compAutoButton);
    compAutoReleaseAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "compAutoRelease", compAutoReleaseButton);
    compExternalAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "compExternal", compExternalButton);
    setupButton(sidechainListenButton, "LISTEN", "Sidechain Listen",
        "Audition the selected internal or external sidechain after its detector filters. Turn off to return to normal audio; OUT and final limiter remain active.");
    sidechainListenButton.onClick = [this]
    {
        const auto source = fxView == FxView::expander ? dynamis::AuditionSource::expander : dynamis::AuditionSource::compressor;
        const bool enabled = bypassButton.getToggleState()
            && (source == dynamis::AuditionSource::expander ? expPowerButton.getToggleState() : compPowerButton.getToggleState());
        const bool wanted = enabled && sidechainListenButton.getToggleState();
        processor.setSidechainAudition(wanted ? source : dynamis::AuditionSource::off);
        sidechainListenButton.setToggleState(wanted, juce::dontSendNotification);
        deltaButton.setToggleState(false, juce::dontSendNotification);
        limMatchButton.setToggleState(false, juce::dontSendNotification);
    };
    setupButton(deltaButton, juce::String::fromUTF8("\xce\x94"), "Delta Monitoring",
        "Audition the latency-aligned input minus the complete processed output. Temporary monitor only; turn off before recording or exporting.");
    deltaButton.onClick = [this]
    {
        const bool wanted = deltaButton.getToggleState() && bypassButton.getToggleState() && !presetBrowserOpen;
        processor.setSidechainAudition(wanted ? dynamis::AuditionSource::delta : dynamis::AuditionSource::off);
        deltaButton.setToggleState(wanted, juce::dontSendNotification);
        sidechainListenButton.setToggleState(false, juce::dontSendNotification);
        limMatchButton.setToggleState(false, juce::dontSendNotification);
    };
    deltaButton.getProperties().set("deltaIcon", true);
    setupButton(limMatchButton, "MATCH", "Gain-Matched Audition",
        "Attenuates the normal limiter output towards its aligned undriven input RMS level. Temporary monitoring only; turn off before recording. Does not boost or change the statistics.");
    limMatchButton.getProperties().set("gainMatchIcon", true);
    limMatchButton.onClick = [this]
    {
        const bool wanted = limMatchButton.getToggleState() && bypassButton.getToggleState()
            && limPowerButton.getToggleState() && fxView == FxView::limiter && !presetBrowserOpen;
        processor.setSidechainAudition(wanted ? dynamis::AuditionSource::match : dynamis::AuditionSource::off);
        limMatchButton.setToggleState(wanted, juce::dontSendNotification);
        sidechainListenButton.setToggleState(false, juce::dontSendNotification);
        deltaButton.setToggleState(false, juce::dontSendNotification);
    };
    setupButton(limStatsResetButton, "RESET", "Reset Mastering Statistics",
        "Clears maximum estimated true peak, gain reduction, clipping count and integrated loudness.");
    limStatsResetButton.getProperties().set("statisticsResetIcon", true);
    limStatsResetButton.setClickingTogglesState(false);
    limStatsResetButton.onClick = [this] { processor.resetMasteringStats(); };
    compPowerButton.getProperties().set("midiLearnId", "compEnabled");
    limPowerButton.getProperties().set("midiLearnId", "limEnabled");
    compPowerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "compEnabled", compPowerButton);
    limPowerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "limEnabled", limPowerButton);
    mixDial = addDial(
        "mix", "MIX",
        "Blend dry and processed audio.");
    mixDial->slider.setCentreDetent(50.0);
    mixDial->slider.setDoubleClickReturnValue(true, 100.0);
    mixDial->slider.textFromValueFunction = [](double value)
    {
        const double signedValue = 2.0 * value - 100.0;
        return juce::String(signedValue, 1) + "%";
    };
    mixDial->slider.valueFromTextFunction = [](const juce::String& text)
    { return juce::jlimit(0.0, 100.0, 50.0 + 0.5 * static_cast<double>(text.getFloatValue())); };
    mixDial->slider.updateText();
    outputDial = addDial(
        "output", "OUT",
        "Adjust the output level before the limiter. 0 dB is unity gain.");
    setUnits(outputDial, " dB", 1);
    outputDial->slider.setDoubleClickReturnValue(true, 0.0);
    themeDial = addDial(
        "", "THEME",
        "Fade between background artwork and the selected colour gradient.",
        false);
    themeDial->label.setJustificationType(juce::Justification::centred);
    themeDial->slider.setRange(0.0, 100.0, 0.1);
    themeDial->slider.setValue(processor.componentPalette().themePercent.value_or(50.0),
                               juce::dontSendNotification);
    themeDial->slider.setDoubleClickReturnValue(true, 50.0);
    themeDial->slider.onInitReset = [this]
    {
        themeDial->slider.setValue(50.0, juce::sendNotificationSync);
    };
    themeDial->slider.setTextBoxStyle(
        juce::Slider::NoTextBox, false, 0, 0);
    themeDial->slider.getProperties().set("afterglowTopBarKnob", true);
    themeDial->slider.onValueChange = [this]
    {
        auto& theme = processor.componentPalette();
        const bool pendingExternalRefresh = observedThemeRevision != processor.componentThemeRevision();
        const auto value = themeDial->slider.getValue();
        if (theme.themePercent != value)
        {
            theme.themePercent = value;
            processor.componentThemeChanged();
        }
        if (pendingExternalRefresh)
        {
            refreshComponentTheme();
            if (componentThemeEditor != nullptr) componentThemeEditor->refresh(true);
        }
        else
            observedThemeRevision = processor.componentThemeRevision();
        information.setText(
            "THEME | Fade from artwork to the selected theme gradient.",
            juce::dontSendNotification);
        repaint();
        if (sequencerPanel != nullptr) sequencerPanel->repaint();
    };

    componentThemeEditor = std::make_unique<templateTheme::ComponentThemeEditor>(*this,
        processor.componentPalette(), processor.componentThemeFile(), processor.componentThemeSettings(),
        [this] { processor.componentThemeChanged(); refreshComponentTheme(); },
        [this](const juce::String& message) { information.setText(message, juce::dontSendNotification); },
        [this](bool visible) { componentThemeButton.setToggleState(visible, juce::dontSendNotification); });
    componentThemeButton.setName("Theme Editor");
    componentThemeButton.setTooltip("Customise and share the component colour palette");
    componentThemeButton.setMouseCursor(juce::MouseCursor::PointingHandCursor);
    componentThemeButton.getProperties().set("themeGearIcon", true);
    componentThemeButton.getProperties().set("yellowActive", true);
    componentThemeButton.getProperties().set("activeColour", presetAccentColour.toString());
    componentThemeButton.setClickingTogglesState(false);
    componentThemeButton.onClick = [this] {
        componentThemeEditor->setZoomScale(juce::jmin(static_cast<float>(getWidth()) / designWidth,
            static_cast<float>(getHeight()) / activeDesignHeight()));
        componentThemeEditor->show(!componentThemeEditor->isVisible());
    };
    content.addAndMakeVisible(componentThemeButton);

    browserMixDial = addDial(
        "mix", "MIX",
        "Adjust the main Mix level while the preset browser is open.");
    browserMixDial->parameterId.clear();
    browserMixDial->slider.onSavedStateReset = [this]
    {
        const auto saved = processor.getSavedParameterValue("mix");
        if (! saved.has_value()) return false;
        browserMixDial->slider.setValue(*saved, juce::sendNotificationSync);
        return true;
    };
    browserMixDial->label.parameterIdProvider = {};
    browserMixDial->label.setInterceptsMouseClicks(true, false);
    browserMixDial->slider.setTextBoxStyle(
        juce::Slider::NoTextBox, false, 0, 0);
    browserMixDial->slider.getProperties().set("afterglowTopBarKnob", true);
    browserMixDial->slider.setCentreDetent(50.0);
    browserMixDial->slider.setDoubleClickReturnValue(true, 100.0);
    browserMixDial->slider.textFromValueFunction = [](double value)
    {
        const double signedValue = 2.0 * value - 100.0;
        return juce::String(signedValue, 1) + "%";
    };
    browserMixDial->slider.valueFromTextFunction = [](const juce::String& text)
    { return juce::jlimit(0.0, 100.0, 50.0 + 0.5 * static_cast<double>(text.getFloatValue())); };
    browserMixDial->slider.updateText();
    browserMixDial->slider.setVisible(false);
    browserMixDial->label.setVisible(false);

    const auto trackLockedMix = [this](Dial& dial)
    {
        const auto existing = dial.slider.onValueChange;
        dial.slider.onValueChange = [this, &dial, existing]
        {
            if (existing != nullptr)
                existing();
            if (mixLockButton.getToggleState() && ! restoringLockedMix)
                lockedMixValue = dial.slider.getValue();
        };
    };
    trackLockedMix(*mixDial);
    trackLockedMix(*browserMixDial);
    mixLockButton.setClickingTogglesState(true);
    mixLockButton.setName("Mix Lock");
    mixLockButton.getProperties().set("mixLockIcon", true);
    mixLockButton.getProperties().set(
        "activeColour", knobIndicatorColour.toString());
    mixLockButton.setTooltip(
        "Lock the current Mix level so loading presets cannot change it");
    mixLockButton.onClick = [this]
    {
        if (mixLockButton.getToggleState() && mixDial != nullptr)
            lockedMixValue = mixDial->slider.getValue();
        information.setText(
            mixLockButton.getToggleState()
                ? "MIX LOCK: ON | Presets retain the current Mix level."
                : "MIX LOCK: OFF | Presets can load their saved Mix level.",
            juce::dontSendNotification);
    };
    content.addAndMakeVisible(mixLockButton);

    bypassButton.getProperties().set("midiLearnId", "bypass");
    bypassButton.setName("Power");
    bypassButton.setTooltip("Switch Dynamis processing on or off");
    bypassButton.getProperties().set("ledOnly", true);
    bypassButton.getProperties().set("ledDiameter", 24.0f);
    bypassButton.getProperties().set(
        "activeColour", powerLedColour.toString());
    content.addAndMakeVisible(bypassButton);
    if (auto* parameter = processor.parameters.getParameter("bypass"))
        bypassAttachment = std::make_unique<juce::ParameterAttachment>(
            *parameter,
            [this](float value)
            {
                bypassButton.setToggleState(
                    value < 0.5f, juce::dontSendNotification);
            });
    bypassButton.onClick = [this]
    {
        // The host parameter is Bypass, while the UI presents Power.
        if (auto* parameter = processor.parameters.getParameter("bypass"))
        {
            parameter->beginChangeGesture();
            parameter->setValueNotifyingHost(
                bypassButton.getToggleState() ? 0.0f : 1.0f);
            parameter->endChangeGesture();
        }
    };
    if (bypassAttachment != nullptr)
        bypassAttachment->sendInitialUpdate();

    presetBrowserButton.setName("Preset Browser");
    presetBrowserButton.setTooltip("Open or close the preset browser");
    presetBrowserButton.getProperties().set("listIcon", true);
    presetBrowserButton.getProperties().set("yellowActive", true);
    presetBrowserButton.getProperties().set(
        "activeColour", presetAccentColour.toString());
    presetBrowserButton.setClickingTogglesState(true);
    presetBrowserButton.onClick = [this]
    {
        setPresetBrowserOpen(presetBrowserButton.getToggleState());
    };
    content.addAndMakeVisible(presetBrowserButton);

    const auto configurePresetStepButton = [this](
        juce::ToggleButton& button, int direction,
        const juce::String& description)
    {
        button.setName(description);
        button.setTooltip(description);
        button.getProperties().set("presetArrowDirection", direction);
        button.setClickingTogglesState(false);
        content.addAndMakeVisible(button);
    };
    configurePresetStepButton(previousPresetButton, -1, "Previous preset");
    configurePresetStepButton(nextPresetButton, 1, "Next preset");
    previousPresetButton.onClick = [this] { stepPreset(-1); };
    nextPresetButton.onClick = [this] { stepPreset(1); };

    currentPresetLabel.setJustificationType(juce::Justification::centred);
    currentPresetLabel.setColour(juce::Label::backgroundColourId,
                                 juce::Colour(0xff14181d));
    currentPresetLabel.setColour(juce::Label::outlineColourId,
                                 knobTrackColour);
    currentPresetLabel.setColour(juce::Label::textColourId,
                                 knobValueColour);
    currentPresetLabel.setFont(juce::Font(
        juce::FontOptions(10.0f, juce::Font::bold)));
    currentPresetLabel.setMinimumHorizontalScale(0.68f);
    currentPresetLabel.setInterceptsMouseClicks(true, false);
    currentPresetLabel.setName("Current Preset");
    currentPresetLabel.onStep = [this](int direction) { stepPreset(direction); };
    currentPresetLabel.onShowMenu = [this] { showPresetQuickMenu(); };
    content.addAndMakeVisible(currentPresetLabel);

    const auto configureBrowserHeading = [this](
        juce::Label& label, const juce::String& text)
    {
        label.setText(text, juce::dontSendNotification);
        label.setJustificationType(juce::Justification::centredLeft);
        label.setColour(juce::Label::textColourId, knobLabelColour);
        label.setFont(juce::Font(juce::FontOptions(
            9.5f, juce::Font::bold)));
        content.addChildComponent(label);
    };
    configureBrowserHeading(presetFolderLabel, "FOLDERS");
    configureBrowserHeading(presetListLabel, "PRESETS");
    presetFolderTree.setRootItemVisible(false);
    presetFolderTree.setDefaultOpenness(false);
    presetFolderTree.setIndentSize(14);
    presetFolderTree.setColour(juce::TreeView::backgroundColourId,
                               juce::Colour(0xff11151a));
    presetFolderTree.setColour(juce::TreeView::linesColourId,
                               knobTrackColour);
    presetFolderTree.setColour(
        juce::TreeView::selectedItemBackgroundColourId,
        juce::Colours::transparentBlack);
    content.addChildComponent(presetFolderTree);
    presetList.setRowHeight(22);
    presetList.setColour(juce::ListBox::backgroundColourId,
                         juce::Colour(0xff11151a));
    presetList.setColour(juce::ListBox::outlineColourId, knobTrackColour);
    presetList.setOutlineThickness(1);
    presetList.onHorizontalStep = [this](int direction)
    {
        return handlePresetCursorKey(direction);
    };
    content.addChildComponent(presetList);

    const auto configureBrowserActionButton = [this](
        juce::ToggleButton& button, const juce::String& name,
        const juce::Identifier& icon)
    {
        button.setName(name);
        button.setTooltip(name);
        button.getProperties().set(icon, true);
        button.getProperties().set(
            "activeColour", presetAccentColour.toString());
        button.setClickingTogglesState(false);
        content.addChildComponent(button);
    };
    configureBrowserActionButton(
        presetSaveButton, "Save preset", juce::Identifier("saveIcon"));
    configureBrowserActionButton(
        presetSaveAsButton, "Save preset as", juce::Identifier("saveAsIcon"));
    configureBrowserActionButton(
        presetOpenFolderButton, "Open current preset folder",
        juce::Identifier("folderIcon"));
    presetSaveButton.onClick = [this] { saveCurrentPreset(); };
    presetSaveAsButton.onClick = [this] { showPresetSaveAs(); };
    presetOpenFolderButton.onClick = [this]
    {
        const auto root = DynamisAudioProcessor::getPresetsDirectory();
        auto folder = selectedPresetFolder;
        if (! folder.isDirectory()
            || (folder != root && ! folder.isAChildOf(root)))
            folder = root;
        if (! folder.startAsProcess())
            information.setText(
                "PRESET FOLDER | The current folder could not be opened.",
                juce::dontSendNotification);
    };

    midiLearnButton.setName("MIDI LEARN");
    midiLearnButton.setTooltip("Click a highlighted control, then move a MIDI CC controller; right-click to clear its assignment.");
    midiLearnButton.setClickingTogglesState(true);
    midiLearnButton.getProperties().set("midiLearnIcon", true);
    midiLearnButton.getProperties().set("yellowActive", true);
    midiLearnButton.onClick = [this] { setMidiLearnOpen(midiLearnButton.getToggleState()); };
    content.addAndMakeVisible(midiLearnButton);

    randomButton.setClickingTogglesState(false);
    randomButton.setName("Randomise");
    randomButton.getProperties().set("randomIcon", true);
    randomButton.getProperties().set(
        "activeColour", knobIndicatorColour.toString());
    randomButton.setTooltip(
        "Randomise useful sound-shaping parameters of the selected effect only. Other effects, master gain/mix, power, routing and modulation stay unchanged.");
    randomButton.onClick = [this] { randomiseEffectParameters(); };
    content.addAndMakeVisible(randomButton);

    information.setText(
        juce::String(JucePlugin_Name).toUpperCase() + " "
            + JucePlugin_VersionString + " | Compressor, expander, multiband and limiter",
        juce::dontSendNotification);
    information.setColour(juce::Label::textColourId,
                          juce::Colours::lightgrey);
    information.setJustificationType(juce::Justification::centredLeft);
    information.setFont(juce::FontOptions(11.5f));
    information.setMinimumHorizontalScale(0.82f);
    content.addAndMakeVisible(information);

    int lowerPanelState = processor.getEditorLowerPanelState();
    if (lowerPanelState < 0)
        lowerPanelState = storedSettings.sequencerOpen ? 1 : 0;
    sequencerOpen = (lowerPanelState & 1) != 0;
    envelopeViewSelected = (lowerPanelState & 2) != 0;
    selectedSequencerBank = lowerPanelState >> 2;
    processor.setEditorLowerPanelState(lowerPanelState);
    for (int bank = 0; bank < templatefx::sequencer::bankCount; ++bank)
    {
        auto& panel = sequencerPanels[static_cast<size_t>(bank)];
        panel = std::make_unique<SequencerPanel>(
            processor, lookAndFeel,
            [this](juce::Graphics& g, juce::Rectangle<float> area)
            {
                paintPanelSurround(g, area, static_cast<float>(collapsedDesignHeight));
            },
            [this](const juce::String& helpText)
            {
                information.setText(helpText, juce::dontSendNotification);
            },
            [this] { return colourBarColour(); }, bank);
        content.addChildComponent(*panel);
        panel->setAnimate(storedSettings.sequencerAnimate);
        panel->setEnvView(envelopeViewSelected);
        panel->onEnvViewChanged=[this](bool enabled)
        {
            envelopeViewSelected = enabled;
            for(auto& other:sequencerPanels) if(other) other->setEnvView(enabled);
            storeLowerPanelState();
            updateSequencerTargetHighlights();
        };

        panel->onBankTargetDrop=[this](int destinationBank,int target)
        {
            if (destinationBank>=0 && destinationBank<static_cast<int>(sequencerPanels.size()))
                if (auto& destination=sequencerPanels[static_cast<size_t>(destinationBank)]) destination->addBankTarget(target);
            updateSequencerTargetHighlights();
        };
        panel->onBankSelected = [this](int choice)
        {
            if (sequencerPanel == sequencerPanels[static_cast<size_t>(choice)].get()) return;
            if (sequencerPanel != nullptr) sequencerPanel->setVisible(false);
            selectedSequencerBank = choice;
            sequencerPanel = sequencerPanels[static_cast<size_t>(choice)].get();
            storeLowerPanelState();
            sequencerPanel->setVisible(sequencerOpen);
            sequencerPanel->timerTick();
            updateSequencerTargetHighlights();
            updateAnimatedParameterDisplays();
        };
        panel->onAnimateChanged = [this]
        {
            if (sequencerPanel == nullptr) return;
            for (auto& other : sequencerPanels) if (other != nullptr) other->setAnimate(sequencerPanel->getAnimate());
            updateAnimatedParameterDisplays();
            saveInterfaceSettings();
        };
    }
    sequencerPanel = sequencerPanels[static_cast<size_t>(selectedSequencerBank)].get();
    sequencerPanel->setVisible(sequencerOpen);

    sequencerButton.setClickingTogglesState(true);
    sequencerButton.setName("Sequencer");
    sequencerButton.setToggleState(sequencerOpen,
                                   juce::dontSendNotification);
    sequencerButton.getProperties().set("standardTextButton", true);
    sequencerButton.getProperties().set("yellowActive", true);
    sequencerButton.getProperties().set(
        "activeColour", controlAccentColour.toString());
    sequencerButton.setTooltip("Show or hide the sequencer");
    sequencerButton.onClick = [this]
    {
        setSequencerOpen(sequencerButton.getToggleState());
    };
    content.addAndMakeVisible(sequencerButton);
    sequencerButton.getProperties().set("hasSequencerPower", true);
    sequencerPowerButton.setName("Sequencer Master On");
    sequencerPowerButton.setTooltip("Enable or disable all three modulation sequencers");
    sequencerPowerButton.setClickingTogglesState(true);
    sequencerPowerButton.getProperties().set("midiLearnId", "sequencerMasterEnabled");
    sequencerPowerButton.getProperties().set("statusLedOnly", true);
    sequencerPowerButton.getProperties().set("activeColour", powerLedColour.toString());
    sequencerButton.addAndMakeVisible(sequencerPowerButton);
    sequencerPowerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.parameters, "sequencerMasterEnabled", sequencerPowerButton);

    midiLearnOverlay = std::make_unique<MidiLearnOverlay>(*this);
    content.addChildComponent(*midiLearnOverlay);
    midiLearnOverlay->setVisible(false);

    updateSequencerTargetHighlights();
    updatePresetNavigationDisplay();
    updatePresetBrowserVisibility();
    refreshComponentTheme();
    setResizable(true, true);
    updateZoomLimits();
    const float scale = static_cast<float>(processor.getInstanceZoom()) * 0.01f;
    setSize(juce::roundToInt(static_cast<float>(designWidth) * scale),
            juce::roundToInt(static_cast<float>(activeDesignHeight()) * scale));
    zoomReady = true;
    observedEditorWidth = getWidth();
    saveInterfaceSettings();
    startTimerHz(30);
}

DynamisAudioProcessorEditor::~DynamisAudioProcessorEditor()
{
    closingEditor = true;
    stopTimer();
    processor.setWaveformMonitoring(false);
    processor.setSidechainAudition(dynamis::AuditionSource::off);
    processor.flushComponentTheme();
    componentThemeEditor.reset();
    juce::PopupMenu::dismissAllActiveMenus();
    presetFileChooser.reset();
    if (presetOverwriteWindow != nullptr)
    {
        presetOverwriteWindow->exitModalState(0);
        presetOverwriteWindow->setLookAndFeel(nullptr);
        presetOverwriteWindow.reset();
    }
    if (presetDeleteWindow != nullptr)
    {
        presetDeleteWindow->exitModalState(0);
        presetDeleteWindow->setLookAndFeel(nullptr);
        presetDeleteWindow.reset();
    }
    processor.cancelMidiLearn();
    midiLearnOverlay.reset();
    saveInterfaceSettings();
    if (presetFolderNameWindow != nullptr)
    {
        presetFolderNameWindow->exitModalState(0);
        presetFolderNameWindow->setLookAndFeel(nullptr);
        presetFolderNameWindow.reset();
    }
    content.removeMouseListener(this);
    presetFolderTree.setRootItem(nullptr);
    presetFolderRoot.reset();
    sequencerPanel = nullptr;
    for (auto& panel : sequencerPanels) panel.reset();
    logoDrawable.reset();
    backgroundImage = juce::Image();
    setLookAndFeel(nullptr);
}

bool DynamisAudioProcessorEditor::keyPressed(const juce::KeyPress& key)
{
    if (key.getKeyCode() == juce::KeyPress::leftKey)
        return handlePresetCursorKey(-1);
    if (key.getKeyCode() == juce::KeyPress::rightKey)
        return handlePresetCursorKey(1);
    return juce::AudioProcessorEditor::keyPressed(key);
}

void DynamisAudioProcessorEditor::mouseDown(const juce::MouseEvent& event)
{
    if (event.eventComponent == &logoHitArea && event.mods.isLeftButtonDown())
    {
        showZoomMenu();
        return;
    }
    if (! presetBrowserOpen || ! event.mods.isPopupMenu())
        return;
    for (auto* component = event.eventComponent; component != nullptr;
         component = component->getParentComponent())
    {
        if (component != &presetList)
            continue;
        const auto relative = event.getEventRelativeTo(&presetList);
        const int row = presetList.getRowContainingPosition(
            juce::roundToInt(relative.position.x),
            juce::roundToInt(relative.position.y));
        if (row < 0)
            showPresetContextMenu({}, event.getScreenPosition());
        return;
    }
}

void DynamisAudioProcessorEditor::mouseDrag(const juce::MouseEvent& event)
{
    // The existing editor listener observes child controls. Start the same
    // target-list drag as a parameter heading, without changing a normal click.
    if (!event.mods.isLeftButtonDown() || event.getDistanceFromDragStart() < 4
        || !sequencerOpen || isDragAndDropActive()
        || (midiLearnOverlay != nullptr && midiLearnOverlay->isVisible()))
        return;

    const auto* source = event.eventComponent;
    juce::String parameterId;
    if (source == &bypassButton) parameterId = "bypass";
    else if (source != nullptr) parameterId=source->getProperties().getWithDefault("envDragId",juce::var()).toString();
    if (parameterId.isEmpty() && source != nullptr)
        for (auto* power : { &compPowerButton, &mbPowerButton, &expPowerButton, &limPowerButton })
            if (source == power) parameterId = power->getProperties()["midiLearnId"].toString();
    if (parameterId.isEmpty() && source != nullptr)
        for (auto& power : mbBandPowerButtons)
            if (source == &power) parameterId = power.getProperties()["midiLearnId"].toString();
    if (templatefx::sequencer::targetChoiceForParameter(parameterId) <= 0)
        return;

    startDragging(juce::var(juce::String(sequencerTargetDragPrefix) + parameterId),
                  event.eventComponent);
}

void DynamisAudioProcessorEditor::mouseEnter(const juce::MouseEvent& event)
{
    const auto isWithin = [](juce::Component* component,
                             const juce::Component& owner)
    {
        for (auto* current = component; current != nullptr;
             current = current->getParentComponent())
            if (current == &owner)
                return true;
        return false;
    };
    for (const auto& dial : dials)
        if (isWithin(event.eventComponent, dial->slider)
            || isWithin(event.eventComponent, dial->label))
        {
            information.setText(
                parameterHelp(dial->slider.getName(), dial->help),
                juce::dontSendNotification);
            return;
        }
    for (auto* box : { &mbSlopeBox, &mbHighSlopeBox, &compModeBox })
        if (isWithin(event.eventComponent, *box))
        {
            information.setText(parameterHelp(box->getName(), box->getTooltip()), juce::dontSendNotification);
            return;
        }
    for (auto* group : { &mbModeBoxes, &mbLinkBoxes })
        for (auto& box : *group)
            if (isWithin(event.eventComponent, box))
            {
                information.setText(parameterHelp(box.getName(), box.getTooltip()), juce::dontSendNotification);
                return;
            }
    if (sequencerPanel != nullptr
        && isWithin(event.eventComponent, *sequencerPanel))
        return;
    for (auto* component = event.eventComponent;
         component != nullptr && component != &content;
         component = component->getParentComponent())
        if (auto* tooltip = dynamic_cast<juce::TooltipClient*>(component))
            if (tooltip->getTooltip().isNotEmpty())
            {
                auto title = component->getName().trim();
                if (title.isEmpty())
                    title = "Control";
                information.setText(
                    parameterHelp(title, tooltip->getTooltip()),
                    juce::dontSendNotification);
                return;
            }
}

DynamisAudioProcessorEditor::Dial* DynamisAudioProcessorEditor::addDial(
    const char* id, const char* caption, const char* description,
    bool attachToParameter)
{
    auto dial = std::make_unique<Dial>();
    dial->help = description;
    dial->parameterId = attachToParameter ? juce::String(id)
                                          : juce::String();
    dial->targetChoice = templatefx::sequencer::targetChoiceForParameter(dial->parameterId);
    if (attachToParameter)
    {
        dial->slider.getProperties().set("dynamicsReadout", true);
        dial->label.getProperties().set("dynamicsReadout", true);
    }
    dial->slider.setSliderStyle(
        juce::Slider::RotaryHorizontalVerticalDrag);
    dial->slider.setTextBoxStyle(
        juce::Slider::TextBoxBelow, false, 72, 18);
    dial->slider.setMouseDragSensitivity(80);
    dial->slider.setColour(
        juce::Slider::rotarySliderFillColourId, knobIndicatorColour);
    dial->slider.setColour(
        juce::Slider::textBoxTextColourId, knobValueColour);
    dial->slider.setColour(juce::Slider::textBoxBackgroundColourId,
                           juce::Colours::transparentBlack);
    dial->slider.setColour(juce::Slider::textBoxOutlineColourId,
                           juce::Colours::transparentBlack);
    dial->label.setText(caption, juce::dontSendNotification);
    auto* pointer = dial.get();
    dial->label.parameterIdProvider = [pointer]
    {
        return pointer->parameterId;
    };
    dial->slider.setName(caption);
    if (attachToParameter) dial->slider.getProperties().set("midiLearnId", id);
    dial->slider.setTooltip(description);
    dial->label.setName(caption);
    dial->label.setTooltip(description);
    dial->label.setJustificationType(juce::Justification::centredTop);
    dial->label.setInterceptsMouseClicks(true, false);
    dial->label.setColour(juce::Label::textColourId, knobLabelColour);
    dial->label.setFont(juce::Font(juce::FontOptions(
        10.5f, juce::Font::bold)));
    content.addAndMakeVisible(dial->slider);
    content.addAndMakeVisible(dial->label);
    if (attachToParameter)
        dial->attachment = std::make_unique<SliderAttachment>(
            processor.parameters, id, dial->slider);
    if (attachToParameter)
    {
        // UI-only offset logarithmic travel. Keep APVTS normalisation,
        // automation, saved values and sequencer modulation unchanged.
        const auto key = juce::String(id);
        double offset = 0.0;
        if (key.endsWithIgnoreCase("Ratio")) offset = 1.5;
        else if (key.endsWithIgnoreCase("Attack")) offset = 2.0;
        else if (key.endsWithIgnoreCase("Release")) offset = 25.0;
        else if (key == "mbLowCross") offset = 40.0;
        else if (key == "mbHighCross") offset = 300.0;
        else if (key == "expHold") offset = 15.0;
        else if (key.endsWith("ScHP")) offset = 40.0;
        else if (key.endsWith("ScLP")) offset = 350.0;
        if (offset > 0.0)
        {
            const auto original = dial->slider.getNormalisableRange();
            juce::NormalisableRange<double> travel(original.start, original.end,
                [offset](double lo, double hi, double proportion)
                { return dynamis::knobValue(lo, hi, offset, proportion); },
                [offset](double lo, double hi, double value)
                { return dynamis::knobPosition(lo, hi, offset, value); },
                [original](double, double, double value)
                { return original.snapToLegalValue(value); });
            travel.interval = original.interval;
            dial->slider.setNormalisableRange(travel);
        }
        else if (auto* parameter = processor.parameters.getParameter(id))
            dial->slider.configureSmoothTravel(*parameter);
        dial->slider.configureBipolarDetent();
        if (auto* parameter = processor.parameters.getParameter(id))
        {
            const double initValue = parameter->convertFrom0to1(parameter->getDefaultValue());
            pointer->slider.onInitReset = [pointer, initValue]
            {
                pointer->slider.setValue(initValue, juce::sendNotificationSync);
            };
        }
        pointer->slider.onSavedStateReset = [this, pointer]
        {
            return restoreDialFromSavedState(*pointer);
        };
    }
    pointer->slider.onValueChange = [this, pointer]
    {
        information.setText(
            parameterHelp(pointer->slider.getName(), pointer->help),
            juce::dontSendNotification);
    };
    dials.push_back(std::move(dial));
    return pointer;
}

bool DynamisAudioProcessorEditor::restoreDialFromSavedState(Dial& dial)
{
    if (dial.parameterId.isEmpty())
        return false;
    const auto saved = processor.getSavedParameterValue(dial.parameterId);
    if (! saved.has_value())
        return false;
    dial.slider.setValue(*saved, juce::sendNotificationSync);
    information.setText(
        "RESTORED: " + dial.label.getText() + " = "
            + dial.slider.getTextFromValue(dial.slider.getValue())
            + "\nReturned to the value stored in the current saved state.",
        juce::dontSendNotification);
    return true;
}

void DynamisAudioProcessorEditor::refreshComponentTheme()
{
    const auto& palette = processor.componentPalette();
    observedThemeRevision = processor.componentThemeRevision();
    if (themeDial != nullptr) themeDial->slider.setValue(palette.themePercent.value_or(50.0), juce::dontSendNotification);
    lookAndFeel.setThemePalette(palette);
    zoomLookAndFeel.setThemePalette(palette);
    for (auto& panel : sequencerPanels) if (panel != nullptr) panel->refreshComponentTheme(palette);
    const auto apply = [&](const auto& self, juce::Component& component) -> void
    {
        const auto update = [&](int id)
        {
            if (!component.isColourSpecified(id)) return;
            const juce::Identifier key("themeFactory_" + juce::String(id));
            auto& properties = component.getProperties();
            if (!properties.contains(key)) properties.set(key, component.findColour(id).toString());
            const auto base = juce::Colour::fromString(properties[key].toString());
            component.setColour(id,templateTheme::mapColour(palette,base));
        };
        if (auto* label = dynamic_cast<ParameterDragLabel*>(&component)) label->refreshThemeColour();
        else if (dynamic_cast<juce::Label*>(&component) != nullptr)
        {
            update(juce::Label::textColourId); update(juce::Label::backgroundColourId); update(juce::Label::outlineColourId);
        }
        if (dynamic_cast<juce::Slider*>(&component) != nullptr)
        {
            update(juce::Slider::textBoxTextColourId); update(juce::Slider::textBoxBackgroundColourId); update(juce::Slider::textBoxOutlineColourId);
        }
        else if (dynamic_cast<juce::ComboBox*>(&component) != nullptr)
        {
            update(juce::ComboBox::backgroundColourId); update(juce::ComboBox::textColourId);
            update(juce::ComboBox::outlineColourId); update(juce::ComboBox::arrowColourId);
        }
        else
        {
            if (dynamic_cast<juce::ToggleButton*>(&component) != nullptr) update(juce::ToggleButton::textColourId);
            if (dynamic_cast<juce::ListBox*>(&component) != nullptr)
            { update(juce::ListBox::backgroundColourId); update(juce::ListBox::outlineColourId); }
            else if (dynamic_cast<juce::TreeView*>(&component) != nullptr)
            { update(juce::TreeView::backgroundColourId); update(juce::TreeView::linesColourId); }
            else
                for (int i=0;i<component.getNumChildComponents();++i) self(self,*component.getChildComponent(i));
        }
        component.repaint();
    };
    apply(apply,content);
    repaint();
}

juce::Colour DynamisAudioProcessorEditor::themeAccent() const
{
    return templateTheme::colour(processor.componentPalette(), templateTheme::effectAccent);
}

juce::Colour DynamisAudioProcessorEditor::colourBarColour() const
{
    // The bar and target depth dials use the exact rightmost gradient top.
    return templateTheme::colour(processor.componentPalette(), templateTheme::effectTop);
}

void DynamisAudioProcessorEditor::paintPanelSurround(
    juce::Graphics& g, juce::Rectangle<float> area, float globalY) const
{
    const float theme = static_cast<float>(processor.componentPalette().themePercent.value_or(50.0));
    templateTheme::paintSurround(g,area,globalY,designWidth,expandedDesignHeight,
                                  backgroundImage,theme,processor.componentPalette());
}

void DynamisAudioProcessorEditor::updateContextSensitiveHelp()
{
    repaint();
}
void DynamisAudioProcessorEditor::setPresetBrowserOpen(bool shouldOpen)
{
    presetBrowserOpen = shouldOpen;
    if (shouldOpen)
    {
        processor.setSidechainAudition(dynamis::AuditionSource::off);
        cancelFxOrderDrag();
    }
    presetBrowserButton.setToggleState(shouldOpen,
                                       juce::dontSendNotification);
    if (shouldOpen)
    {
        const auto root = DynamisAudioProcessor::getPresetsDirectory();
        root.createDirectory();
        if (! selectedPresetFolder.isDirectory()
            || (selectedPresetFolder != root
                && ! selectedPresetFolder.isAChildOf(root)))
            selectedPresetFolder = root;
        rebuildPresetFolderTree();
        information.setText(
            "PRESET BROWSER | Choose a folder, then click a preset to load it.\nSAVE confirms before overwriting; SAVE AS creates a new preset or copy.",
            juce::dontSendNotification);
    }
    updatePresetBrowserVisibility();
}

int DynamisAudioProcessorEditor::currentFxOrder() const noexcept
{
    if (const auto* order = processor.parameters.getRawParameterValue("fxOrder"))
        return dynamis::validFxOrder(juce::roundToInt(order->load(std::memory_order_relaxed)));
    return 0;
}

void DynamisAudioProcessorEditor::layoutFxSelectors()
{
    fxOrderShown = currentFxOrder();
    const auto place = [](juce::ToggleButton& selector, juce::ToggleButton& power, int slot)
    {
        const auto bounds = fxSelectorSlot(slot);
        selector.setBounds(bounds);
        power.setBounds(bounds.getX() + 3, bounds.getY() + 5, 16, 16);
    };
    const auto& order = dynamis::fxOrders[static_cast<size_t>(fxOrderShown)];
    for (int slot = 0; slot < 3; ++slot)
        switch (order[static_cast<size_t>(slot)])
        {
            case dynamis::FxStage::expander: place(expViewButton, expPowerButton, slot); break;
            case dynamis::FxStage::compressor: place(compViewButton, compPowerButton, slot); break;
            case dynamis::FxStage::multiband: place(multibandTabButton, mbPowerButton, slot); break;
        }
    place(limViewButton, limPowerButton, 3);
}

void DynamisAudioProcessorEditor::moveFxOrderDrag(const juce::MouseEvent& event, dynamis::FxStage stage, bool firstMove)
{
    if (presetBrowserOpen || !isShowing() || currentFxOrder() != fxOrderShown)
    {
        cancelFxOrderDrag();
        return;
    }
    if (firstMove)
    {
        cancelFxOrderDrag();
        fxDragChoice = fxOrderShown;
        const auto& order = dynamis::fxOrders[static_cast<size_t>(fxDragChoice)];
        const auto it = std::find(order.begin(), order.end(), stage);
        if (it == order.end()) return;
        fxDragFrom = static_cast<int>(std::distance(order.begin(), it));
        fxDragImage = content.createComponentSnapshot(fxSelectorSlot(fxDragFrom));
    }
    if (fxDragFrom < 0 || currentFxOrder() != fxDragChoice) { cancelFxOrderDrag(); return; }
    fxDragPoint = event.getEventRelativeTo(&content).getPosition();
    fxDragTo = -1;
    for (int slot = 0; slot < 3; ++slot)
        if (fxSelectorSlot(slot).contains(fxDragPoint) && slot != fxDragFrom)
            fxDragTo = slot;
    repaint();
}

void DynamisAudioProcessorEditor::finishFxOrderDrag(const juce::MouseEvent& event)
{
    const int from = fxDragFrom, choice = fxDragChoice;
    const auto point = event.getEventRelativeTo(&content).getPosition();
    int to = -1;
    for (int slot = 0; slot < 3; ++slot)
        if (fxSelectorSlot(slot).contains(point)) to = slot;
    cancelFxOrderDrag();
    if (presetBrowserOpen || from < 0 || to < 0 || choice != currentFxOrder()) return;
    const int next = dynamis::swapFxOrderSlots(choice, from, to);
    if (next == choice) return;
    if (auto* parameter = processor.parameters.getParameter("fxOrder"))
    {
        parameter->beginChangeGesture();
        parameter->setValueNotifyingHost(parameter->convertTo0to1(static_cast<float>(next)));
        parameter->endChangeGesture();
        layoutFxSelectors();
        information.setText("FX PROCESSING ORDER | "
            + juce::String(dynamis::fxOrderNames[static_cast<size_t>(next)])
            + " > LMTR", juce::dontSendNotification);
    }
}

void DynamisAudioProcessorEditor::cancelFxOrderDrag()
{
    if (fxDragFrom < 0) return;
    fxDragChoice = fxDragFrom = fxDragTo = -1;
    fxDragImage = juce::Image();
    repaint();
}

void DynamisAudioProcessorEditor::selectFxView(FxView view)
{
    if (fxView != view && processor.getSidechainAudition() != dynamis::AuditionSource::delta)
        processor.setSidechainAudition(dynamis::AuditionSource::off);
    fxView = view;
    processor.setInstanceFxView(view);
    compViewButton.setToggleState(view == FxView::compressor, juce::dontSendNotification);
    expViewButton.setToggleState(view == FxView::expander, juce::dontSendNotification);
    limViewButton.setToggleState(view == FxView::limiter, juce::dontSendNotification);
    multibandTabButton.setToggleState(view == FxView::multiband, juce::dontSendNotification);
    updatePresetBrowserVisibility();
}

void DynamisAudioProcessorEditor::updatePresetBrowserVisibility()
{
    for (const auto& dial : dials)
    {
        const bool shared = dial.get() == themeDial || dial.get() == mixDial || dial.get() == outputDial;
        const auto& id = dial->parameterId;
        const bool pageVisible = fxView == FxView::multiband ? id.startsWith("mb")
            : fxView == FxView::expander ? id.startsWith("exp")
            : fxView == FxView::limiter ? id.startsWith("lim")
            : id.startsWith("comp") || id == "threshold" || id == "ratio" || id == "knee" || id == "makeup";
        const bool visible = dial.get() == browserMixDial ? presetBrowserOpen
            : !presetBrowserOpen && (shared || pageVisible);
        dial->slider.setVisible(visible);
        dial->label.setVisible(visible);
    }
    for (auto* control : std::array<juce::Component*, 8> {
             &compViewButton, &expViewButton, &limViewButton, &multibandTabButton,
             &compPowerButton, &expPowerButton, &limPowerButton, &mbPowerButton })
        control->setVisible(!presetBrowserOpen);
    const bool mbPage = !presetBrowserOpen && fxView == FxView::multiband;
    mbSlopeBox.setVisible(mbPage);
    ottViewButton.setVisible(mbPage);
    ottSetupButton.setVisible(mbPage && ottView);
    for(auto* dial:ottDials) { dial->label.setVisible(mbPage && ottView); dial->slider.setVisible(mbPage && ottView); }
    mbHighSlopeBox.setVisible(mbPage);
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        mbModeBoxes[band].setVisible(mbPage);
        mbLinkBoxes[band].setVisible(mbPage);
        mbBandPowerButtons[band].setVisible(mbPage);
        mbSoloButtons[band].setVisible(mbPage);
        mbRmsButtons[band].setVisible(mbPage);
        mbAutoReleaseButtons[band].setVisible(mbPage);
    }
    const bool expPage = !presetBrowserOpen && fxView == FxView::expander;
    detectorSlopeBoxes[2].setVisible(expPage); detectorSlopeBoxes[3].setVisible(expPage);
    expGateButton.setVisible(expPage);
    expExternalButton.setVisible(expPage);
    expRmsButton.setVisible(expPage);
    expAutoReleaseButton.setVisible(expPage);
    expKneeHeading.setVisible(expPage);
    for (auto& radio : expKneeRadios) radio.setVisible(expPage);
    limAutoButton.setVisible(!presetBrowserOpen && fxView == FxView::limiter);
    const bool limPage = !presetBrowserOpen && fxView == FxView::limiter;
    limThresholdCeilingLink->setVisible(limPage);
    limLookaheadHeading.setVisible(limPage);
    limOversamplingHeading.setVisible(limPage);
    for (auto& radio : limLookaheadRadios) radio.setVisible(limPage);
    for (auto& radio : limOversamplingRadios) radio.setVisible(limPage);
    limTruePeakButton.setVisible(limPage);
    limMatchButton.setVisible(limPage);
    limStatsResetButton.setVisible(limPage);
    const bool compPage = !presetBrowserOpen && fxView == FxView::compressor;
    detectorSlopeBoxes[0].setVisible(compPage); detectorSlopeBoxes[1].setVisible(compPage);
    compModeBox.setVisible(compPage);
    compRmsButton.setVisible(compPage);
    compAutoButton.setVisible(compPage);
    compAutoReleaseButton.setVisible(compPage);
    compExternalButton.setVisible(compPage);
    sidechainListenButton.setVisible(compPage || expPage);
    sidechainListenButton.setName(expPage ? "Sidechain Listen" : "Compressor Sidechain Listen");
    const auto audition = processor.getSidechainAudition();
    sidechainListenButton.setToggleState(audition == dynamis::AuditionSource::compressor
        || audition == dynamis::AuditionSource::expander, juce::dontSendNotification);
    deltaButton.setVisible(!presetBrowserOpen);
    deltaButton.setToggleState(audition == dynamis::AuditionSource::delta, juce::dontSendNotification);
    limMatchButton.setToggleState(audition == dynamis::AuditionSource::match, juce::dontSendNotification);
    processor.setWaveformMonitoring(fxView == FxView::limiter && !presetBrowserOpen && isShowing());
    information.setVisible(! presetBrowserOpen);
    if (presetBrowserOpen) setMidiLearnOpen(false);
    midiLearnButton.setVisible(!presetBrowserOpen);
    randomButton.setVisible(! presetBrowserOpen);
    mixLockButton.setVisible(! presetBrowserOpen);
    presetFolderLabel.setVisible(presetBrowserOpen);
    presetListLabel.setVisible(presetBrowserOpen);
    presetFolderTree.setVisible(presetBrowserOpen);
    presetList.setVisible(presetBrowserOpen);
    presetSaveButton.setVisible(presetBrowserOpen);
    presetSaveAsButton.setVisible(presetBrowserOpen);
    presetOpenFolderButton.setVisible(presetBrowserOpen);
    resized();
    repaint();
}

void DynamisAudioProcessorEditor::updateZoomLimits()
{
    const auto height = activeDesignHeight();
    if (auto* zoomConstrainer = getConstrainer())
        zoomConstrainer->setFixedAspectRatio(
            static_cast<double>(designWidth) / static_cast<double>(height));
    setResizeLimits(juce::roundToInt(designWidth * 0.75f),
                    juce::roundToInt(height * 0.75f),
                    designWidth * 3, height * 3);
}

void DynamisAudioProcessorEditor::setZoomPercent(int percent)
{
    processor.setInstanceZoom(percent);
    const auto scale = juce::jlimit(75, 300, percent) * 0.01f;
    setSize(juce::roundToInt(designWidth * scale),
            juce::roundToInt(activeDesignHeight() * scale));
    saveInterfaceSettings();
}

void DynamisAudioProcessorEditor::showZoomMenu()
{
    if (zoomMenuOpen) { juce::PopupMenu::dismissAllActiveMenus(); return; }
    zoomMenuOpen = true;
    juce::PopupMenu menu;
    menu.setLookAndFeel(&zoomLookAndFeel);
    const int current = juce::jlimit(
        75, 300, juce::roundToInt(
            100.0f * static_cast<float>(getWidth())
                / static_cast<float>(designWidth)));
    const auto zoomHeading = "GUI Zoom: " + juce::String(current) + "%";
    menu.addSectionHeader(zoomHeading);
    for (int percent = 75; percent <= 300; percent += 25)
        menu.addItem(percent, juce::String(percent) + "%", true,
                     percent == current);
    menu.addSeparator();
    menu.addItem(301, "Set as Default");

    const juce::Component::SafePointer<DynamisAudioProcessorEditor> safeThis(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetComponent(&logoHitArea)
            .withTargetScreenArea(logoHitArea.getScreenBounds())
            .withPreferredPopupDirection(
                juce::PopupMenu::Options::PopupDirection::downwards)
            .withMinimumWidth(75)
            .withMaximumNumColumns(1)
            .withStandardItemHeight(19),
        [safeThis](int result)
        {
            if (safeThis == nullptr || safeThis->closingEditor) return;
            safeThis->zoomMenuOpen = false;
            if (result == 301) safeThis->processor.saveDefaultZoom();
            else if (result >= 75 && result <= 300) safeThis->setZoomPercent(result);
        });
}

void DynamisAudioProcessorEditor::storeLowerPanelState()
{
    const auto state = (selectedSequencerBank << 2) | (envelopeViewSelected ? 2 : 0)
        | (sequencerOpen ? 1 : 0);
    if (processor.getEditorLowerPanelState() != state)
    {
        processor.setEditorLowerPanelState(state);
        processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged(true));
    }
}

void DynamisAudioProcessorEditor::restoreLowerPanelView()
{
    const auto state = processor.getEditorLowerPanelState();
    if (state < 0) return;
    const int bank = state >> 2;
    const bool env = (state & 2) != 0;
    if (env == envelopeViewSelected && bank == selectedSequencerBank
        && sequencerOpen == ((state & 1) != 0)) return;
    if (sequencerPanel != nullptr) sequencerPanel->setVisible(false);
    envelopeViewSelected = env;
    selectedSequencerBank = bank;
    for (auto& panel : sequencerPanels) if (panel) panel->setEnvView(env);
    sequencerPanel = sequencerPanels[static_cast<size_t>(bank)].get();
    setSequencerOpen((state & 1) != 0);
    if (sequencerPanel != nullptr) sequencerPanel->setVisible(sequencerOpen);
    updateSequencerTargetHighlights();
}

void DynamisAudioProcessorEditor::setSequencerOpen(bool shouldOpen)
{
    if (sequencerOpen == shouldOpen)
        return;

    const float scale = juce::jlimit(
        0.75f, 3.0f,
        static_cast<float>(getWidth()) / static_cast<float>(designWidth));
    sequencerOpen = shouldOpen;
    storeLowerPanelState();
    sequencerButton.setToggleState(shouldOpen, juce::dontSendNotification);
    if (sequencerPanel != nullptr)
        sequencerPanel->setVisible(shouldOpen);
    updateZoomLimits();
    setSize(juce::roundToInt(static_cast<float>(designWidth) * scale),
            juce::roundToInt(static_cast<float>(activeDesignHeight()) * scale));
    saveInterfaceSettings();
    resized();
    repaint();
}

void DynamisAudioProcessorEditor::updateSequencerTargetHighlights()
{
    if (sequencerPanel == nullptr)
        return;

    const auto highlights = processor.getTargetHighlights();
    for (const auto& dial : dials)
    {
        const auto choice = dial->label.parameterIdProvider != nullptr ? dial->targetChoice : 0;
        const int bank = highlights.sequencerOwners[static_cast<size_t>(choice)].bank;
        const bool envAssigned = highlights.envelopeOwners[static_cast<size_t>(templatefx::sequencer::canonicalTargetChoice(choice))];
        dial->label.setTargetAppearance(bank >= 0 || envAssigned, bank>=0?processor.sequencerColour(bank):processor.envelopeColour());
    }
    sequencerPanel->updateTargetHighlights();
}

void DynamisAudioProcessorEditor::updateAnimatedParameterDisplays()
{
    const bool animate = sequencerPanel != nullptr
                      && sequencerPanel->getAnimate();
    for (const auto& dial : dials)
    {
        const auto parameterId = dial->label.parameterIdProvider != nullptr
            ? dial->label.parameterIdProvider() : juce::String();
        const auto value = animate && parameterId.isNotEmpty()
            ? processor.getSequencerAnimatedNormalised(parameterId)
            : std::nullopt;
        auto& sliderProperties = dial->slider.getProperties();
        if (value.has_value())
        {
            const auto* parameter = processor.parameters.getParameter(parameterId);
            const float guiPosition = parameter != nullptr
                ? static_cast<float>(dial->slider.getNormalisableRange().convertTo0to1(
                    parameter->convertFrom0to1(*value))) : *value;
            const bool changed = ! sliderProperties.contains("animatedNormalised")
                || std::abs(static_cast<float>(
                       sliderProperties["animatedNormalised"]) - guiPosition)
                       > 0.000001f;
            if (changed)
            {
                sliderProperties.set("animatedNormalised", guiPosition);
                dial->slider.repaint();
            }
        }
        else if (sliderProperties.contains("animatedNormalised"))
        {
            sliderProperties.remove("animatedNormalised");
            dial->slider.repaint();
        }
    }

    const auto liveValue = [this, animate](const juce::String& id) -> std::optional<float>
    {
        return animate ? processor.getSequencerAnimatedNormalised(id) : std::nullopt;
    };
    const auto paintOnly = [](juce::Component& component, const juce::Identifier& key,
                             const juce::var& value)
    {
        auto& animationProperties = component.getProperties();
        if (value.isVoid())
        {
            if (!animationProperties.contains(key)) return;
            animationProperties.remove(key);
        }
        else
        {
            if (animationProperties.contains(key) && animationProperties[key] == value) return;
            animationProperties.set(key, value);
        }
        component.repaint();
    };
    const auto showToggle = [&paintOnly](juce::ToggleButton& button,
                                       std::optional<float> value, bool inverted = false)
    {
        paintOnly(button, "animatedToggleState", value.has_value()
            ? juce::var((*value >= 0.5f) != inverted) : juce::var());
    };
    // The top-bar power LED has the inverse meaning of the Bypass parameter.
    showToggle(bypassButton, liveValue("bypass"), true);
    showToggle(compPowerButton, liveValue("compEnabled"));
    showToggle(mbPowerButton, liveValue("mbEnabled"));
    showToggle(expPowerButton, liveValue("expEnabled"));
    showToggle(limPowerButton, liveValue("limEnabled"));
    for (size_t band = 0; band < mbBandPowerButtons.size(); ++band)
        showToggle(mbBandPowerButtons[band], liveValue(dynamis::bandBypassIds[band]), true);
}

void DynamisAudioProcessorEditor::applyOttSetup()
{
    const auto set=[this](const char* id,float value) {setParameterActualValue(processor.parameters.getParameter(id),value);};
    set("mbLowCross",120); set("mbHighCross",3200);
    set("mbUpDepth",100); set("mbDownDepth",100);
    set("mbSlope",2); set("mbHighSlope",0);
    const std::array<float,3> thresholds {-28,-33,-38}, attacks {8,4,1.5f}, releases {140,90,60};
    for (size_t band=0;band<3;++band)
    {
        const auto& ids=dynamis::bandIds[band];
        set(ids[0],thresholds[band]); set(ids[1],10); set(ids[2],6);
        set(ids[3],attacks[band]); set(ids[4],releases[band]); set(ids[5],0);
        set(dynamis::bandModeIds[band],2); set(dynamis::bandRmsIds[band],1);
        set(dynamis::bandMixIds[band],70); set(dynamis::bandLinkIds[band],4);
        set(dynamis::bandAutoReleaseIds[band],0);
    }
    information.setText("OTT | Aggressive three-band upward/downward compression setup. Fine-tune each band's MIX, ratio, threshold and timing to taste.",juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::randomiseEffectParameters()
{
    juce::Random random;
    const auto set=[this](const char* id,float value) {setParameterActualValue(processor.parameters.getParameter(id),value);};
    const auto range=[&](const char* id,float lo,float hi) {set(id,lo+(hi-lo)*random.nextFloat());};
    juce::String name;
    switch (fxView)
    {
        case FxView::compressor:
            name="Compressor";
            range("threshold",-30,-6); range("ratio",2,8); range("knee",0,12);
            range("compAttack",1,40); range("compRelease",40,400);
            range("compPunch",0,45); range("compDrive",0,6); range("compBlend",50,100);
            break;
        case FxView::multiband:
            name="Multiband";
            range("mbLowCross",100,350); range("mbHighCross",1500,5000);
            for (size_t band=0;band<3;++band)
            {
                const auto& ids=dynamis::bandIds[band];
                range(ids[0],-32,-12); range(ids[1],2,7); range(ids[2],0,12);
                range(ids[3],1,35); range(ids[4],40,350); range(dynamis::bandMixIds[band],50,100);
            }
            break;
        case FxView::expander:
            name="Expander";
            range("expThreshold",-55,-20); range("expRatio",1.5f,5);
            range("expRange",12,45); range("expAttack",1,35); range("expHold",0,60);
            range("expRelease",40,350); range("expHysteresis",0,8);
            break;
        case FxView::limiter:
            name="Limiter";
            if (!limThresholdCeilingLink->getToggleState()) range("limThreshold",-12,-1);
            range("limRelease",40,350); range("limLink",65,100); range("limHold",0,25);
            range("limKnee",0,6); range("limReleaseShape",-40,40); range("limTransientShape",-40,40);
            break;
    }
    information.setText("RANDOMISE | "+name+" sound-shaping controls randomised.\nOther effects, power, routing, output ceiling and modulation are unchanged.",juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::loadFavouritePresets()
{
    favouritePresetPaths.clear();
    const auto file = DynamisAudioProcessor::getSettingsDirectory()
        .getChildFile("Favourites.ini");
    if (! file.existsAsFile())
        return;

    juce::StringArray lines;
    lines.addLines(file.loadFileAsString());
    bool inFavourites = false;
    for (auto line : lines)
    {
        line = line.trim();
        if (line.startsWithChar('['))
        {
            inFavourites = line.equalsIgnoreCase("[Favourites]");
            continue;
        }
        if (! inFavourites || ! line.startsWithIgnoreCase("Preset="))
            continue;

        auto relativePath = line.substring(7).trim()
            .replaceCharacter('\\', '/');
        if (relativePath.isNotEmpty()
            && ! favouritePresetPaths.contains(relativePath, true))
            favouritePresetPaths.add(relativePath);
    }
}

void DynamisAudioProcessorEditor::saveFavouritePresets() const
{
    const auto settingsDirectory =
        DynamisAudioProcessor::getSettingsDirectory();
    settingsDirectory.createDirectory();
    juce::String contents("[Favourites]\r\n");
    for (const auto& relativePath : favouritePresetPaths)
        contents += "Preset=" + relativePath + "\r\n";
    settingsDirectory.getChildFile("Favourites.ini")
        .replaceWithText(contents, false, false, "\r\n");
}

bool DynamisAudioProcessorEditor::isPresetFavourite(
    const juce::File& file) const
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! file.existsAsFile()
        || (file.getParentDirectory() != root
            && ! file.isAChildOf(root)))
        return false;

    const auto relativePath = file.getRelativePathFrom(root)
        .replaceCharacter('\\', '/');
    return favouritePresetPaths.contains(relativePath, true);
}

juce::Array<juce::File>
DynamisAudioProcessorEditor::favouritePresetFiles() const
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    juce::Array<juce::File> files;
    for (const auto& relativePath : favouritePresetPaths)
    {
        const auto file = root.getChildFile(relativePath);
        if (file.existsAsFile() && file.hasFileExtension(presetFileExtension)
            && (file.getParentDirectory() == root || file.isAChildOf(root)))
            files.addIfNotAlreadyThere(file);
    }
    std::sort(files.begin(), files.end(),
              [](const juce::File& first, const juce::File& second)
              {
                  const int nameOrder = first.getFileNameWithoutExtension()
                      .compareNatural(second.getFileNameWithoutExtension(),
                                      true);
                  return nameOrder != 0
                      ? nameOrder < 0
                      : first.getFullPathName().compareNatural(
                            second.getFullPathName(), true) < 0;
              });
    return files;
}

juce::Array<juce::File>
DynamisAudioProcessorEditor::navigationPresetFiles() const
{
    if (favouritesViewSelected)
        return favouritePresetFiles();

    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    auto folder = currentPresetFile.existsAsFile()
        ? currentPresetFile.getParentDirectory()
        : selectedPresetFolder;
    if (! folder.isDirectory()
        || (folder != root && ! folder.isAChildOf(root)))
        folder = root;
    return presetFilesInFolder(folder);
}

void DynamisAudioProcessorEditor::togglePresetFavourite(
    const juce::File& file)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! file.existsAsFile()
        || (file.getParentDirectory() != root && ! file.isAChildOf(root)))
        return;

    const auto relativePath = file.getRelativePathFrom(root)
        .replaceCharacter('\\', '/');
    const int existing = favouritePresetPaths.indexOf(relativePath, true);
    if (existing >= 0)
        favouritePresetPaths.remove(existing);
    else
        favouritePresetPaths.add(relativePath);
    saveFavouritePresets();
    refreshPresetList();
}

void DynamisAudioProcessorEditor::copyPreset(const juce::File& file)
{
    if (! file.existsAsFile() || ! file.hasFileExtension(presetFileExtension))
        return;
    copiedPresetFile = file;
    information.setText(
        "PRESET COPIED: " + file.getFileNameWithoutExtension()
            + "\nRight-click a real preset folder and choose Paste preset here, or right-click the preset list and choose Paste.",
        juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::pastePresetIntoFolder(
    const juce::File& folder)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! copiedPresetFile.existsAsFile() || ! folder.isDirectory()
        || (folder != root && ! folder.isAChildOf(root)))
        return;

    const auto baseName = copiedPresetFile.getFileNameWithoutExtension();
    auto destination = folder.getChildFile(
        baseName + presetFileExtension);
    if (destination.exists())
    {
        destination = folder.getChildFile(
            baseName + " Copy" + presetFileExtension);
        int copyNumber = 2;
        while (destination.exists())
            destination = folder.getChildFile(
                baseName + " Copy " + juce::String(copyNumber++)
                    + presetFileExtension);
    }

    if (! copiedPresetFile.copyFileTo(destination))
    {
        information.setText(
            "PRESET PASTE FAILED | The preset file could not be copied.",
            juce::dontSendNotification);
        return;
    }

    selectedPresetFolder = folder;
    favouritesViewSelected = false;
    rebuildPresetFolderTree();
    information.setText(
        "PRESET PASTED: " + destination.getFileNameWithoutExtension()
            + "\nThe copy is independent of the original and can be edited or saved normally.",
        juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::showPresetContextMenu(
    const juce::File& file, juce::Point<int> position)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    if (file.existsAsFile())
        menu.addItem(1, "Copy");
    menu.addItem(2, "Paste",
                 copiedPresetFile.existsAsFile()
                    && ! favouritesViewSelected
                    && selectedPresetFolder.isDirectory());
    if (file.existsAsFile() && file.hasFileExtension(presetFileExtension))
    {
        menu.addSeparator();
        menu.addItem(3, "Delete");
    }
    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    const auto destinationFolder = selectedPresetFolder;
    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetScreenArea({ position.x, position.y, 1, 1 })
            .withMinimumWidth(150),
        [safeThis, file, destinationFolder](int result)
        {
            if (auto* editor = safeThis.getComponent())
            {
                if (result == 1)
                    editor->copyPreset(file);
                else if (result == 2)
                    editor->pastePresetIntoFolder(destinationFolder);
                else if (result == 3)
                    editor->confirmDeletePreset(file);
            }
        });
}

void DynamisAudioProcessorEditor::confirmDeletePreset(const juce::File& file)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (closingEditor || presetDeleteWindow != nullptr
        || presetOverwriteWindow != nullptr
        || ! file.existsAsFile() || ! file.hasFileExtension(presetFileExtension)
        || ! file.isAChildOf(root))
        return;

    presetDeleteWindow = std::make_unique<juce::AlertWindow>(
        "Delete Preset?",
        "Are you sure you want to delete the preset '" + file.getFileNameWithoutExtension()
            + "'?\n\nThe preset will be moved to the system Recycle Bin or Trash.",
        juce::AlertWindow::WarningIcon, this);
    presetDeleteWindow->setLookAndFeel(&lookAndFeel);
    presetDeleteWindow->addButton("Cancel", 0,
        juce::KeyPress(juce::KeyPress::escapeKey, 0, 0));
    presetDeleteWindow->addButton("Delete", 1);

    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    presetDeleteWindow->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safeThis, file](int result)
            {
                auto* editor = safeThis.getComponent();
                if (editor == nullptr || editor->closingEditor
                    || editor->presetDeleteWindow == nullptr)
                    return;

                editor->presetDeleteWindow->setLookAndFeel(nullptr);
                editor->presetDeleteWindow.reset();
                if (result != 1)
                    return;

                const auto rootDirectory = DynamisAudioProcessor::getPresetsDirectory();
                if (! file.existsAsFile() || ! file.hasFileExtension(presetFileExtension)
                    || ! file.isAChildOf(rootDirectory) || ! file.moveToTrash())
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Preset Deletion Failed",
                        "The preset could not be moved to the system Recycle Bin or Trash.",
                        "OK", editor);
                    return;
                }

                const auto relativePath = file.getRelativePathFrom(rootDirectory)
                    .replaceCharacter('\\', '/');
                const int favouriteIndex = editor->favouritePresetPaths.indexOf(relativePath, true);
                if (favouriteIndex >= 0)
                {
                    editor->favouritePresetPaths.remove(favouriteIndex);
                    editor->saveFavouritePresets();
                }
                if (editor->copiedPresetFile == file)
                    editor->copiedPresetFile = juce::File();
                if (editor->processor.getCurrentPresetFile() == file)
                    editor->processor.parameters.state.removeProperty("currentPresetPath", nullptr);
                if (editor->currentPresetFile == file)
                    editor->currentPresetFile = juce::File();

                editor->refreshPresetList();
                editor->information.setText(
                    "PRESET DELETED: " + file.getFileNameWithoutExtension()
                        + "\nThe preset has been moved to the system Recycle Bin or Trash.",
                    juce::dontSendNotification);
            }),
        false);
}

void DynamisAudioProcessorEditor::showCreatePresetFolderDialog(
    const juce::File& parentFolder)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! parentFolder.isDirectory()
        || (parentFolder != root && ! parentFolder.isAChildOf(root)))
        return;

    presetFolderNameWindow = std::make_unique<juce::AlertWindow>(
        "New Preset Folder",
        "Enter a name for the new folder inside "
            + (parentFolder == root ? juce::String("Presets")
                                    : parentFolder.getFileName()) + ".",
        juce::AlertWindow::NoIcon);
    presetFolderNameWindow->setLookAndFeel(&lookAndFeel);
    presetFolderNameWindow->addTextEditor(
        "folderName", {}, "Folder name:");
    presetFolderNameWindow->addButton(
        "Create", 1,
        juce::KeyPress(juce::KeyPress::returnKey, 0, 0));
    presetFolderNameWindow->addButton(
        "Cancel", 0,
        juce::KeyPress(juce::KeyPress::escapeKey, 0, 0));

    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    presetFolderNameWindow->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safeThis, parentFolder](int result)
            {
                auto* editor = safeThis.getComponent();
                if (editor == nullptr || editor->presetFolderNameWindow == nullptr)
                    return;

                const auto name = editor->presetFolderNameWindow
                    ->getTextEditorContents("folderName").trim();
                editor->presetFolderNameWindow->setLookAndFeel(nullptr);
                editor->presetFolderNameWindow.reset();
                if (result != 1)
                    return;

                if (name.isEmpty() || name == "." || name == ".."
                    || name.containsAnyOf("\\/:*?\"<>|")
                    || name.endsWithChar('.') || name.endsWithChar(' '))
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Invalid Folder Name",
                        "Please use a normal folder name without \\ / : * ? \" < > | or a trailing dot.",
                        "OK", editor);
                    return;
                }

                const auto folder = parentFolder.getChildFile(name);
                if (folder.exists())
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Folder Already Exists",
                        "A file or folder with that name already exists.",
                        "OK", editor);
                    return;
                }

                const auto createResult = folder.createDirectory();
                if (createResult.failed())
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Folder Creation Failed",
                        createResult.getErrorMessage(), "OK", editor);
                    return;
                }

                editor->selectedPresetFolder = folder;
                editor->favouritesViewSelected = false;
                editor->rebuildPresetFolderTree();
            }),
        false);
}

void DynamisAudioProcessorEditor::confirmDeletePresetFolder(
    const juce::File& folder)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! folder.isDirectory() || folder == root
        || ! folder.isAChildOf(root))
        return;

    const bool hasContents = folder.getNumberOfChildFiles(
        juce::File::findFilesAndDirectories) > 0;
    const auto message = hasContents
        ? "Delete the folder '" + folder.getFileName()
            + "' and everything inside it?\n\nThis moves the folder, presets and subfolders to the system Recycle Bin or Trash."
        : "Delete the empty folder '" + folder.getFileName()
            + "'?\n\nThis moves it to the system Recycle Bin or Trash.";
    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    juce::AlertWindow::showOkCancelBox(
        juce::AlertWindow::WarningIcon,
        "Delete Preset Folder", message,
        "Delete", "Cancel", this,
        juce::ModalCallbackFunction::create(
            [safeThis, folder](int result)
            {
                auto* editor = safeThis.getComponent();
                if (editor == nullptr || result != 1)
                    return;

                const bool containedCurrentPreset =
                    editor->currentPresetFile.existsAsFile()
                    && editor->currentPresetFile.isAChildOf(folder);
                const bool containedCopiedPreset =
                    editor->copiedPresetFile.existsAsFile()
                    && editor->copiedPresetFile.isAChildOf(folder);
                if (! folder.moveToTrash())
                {
                    juce::AlertWindow::showMessageBoxAsync(
                        juce::AlertWindow::WarningIcon,
                        "Folder Deletion Failed",
                        "The preset folder could not be moved to the system Recycle Bin or Trash.",
                        "OK", editor);
                    return;
                }

                const auto rootDirectory =
                    DynamisAudioProcessor::getPresetsDirectory();
                bool favouritesChanged = false;
                for (int index = editor->favouritePresetPaths.size();
                     --index >= 0;)
                {
                    const auto favouriteFile = rootDirectory.getChildFile(
                        editor->favouritePresetPaths[index]);
                    if (favouriteFile.isAChildOf(folder))
                    {
                        editor->favouritePresetPaths.remove(index);
                        favouritesChanged = true;
                    }
                }
                if (favouritesChanged)
                    editor->saveFavouritePresets();
                if (containedCopiedPreset)
                    editor->copiedPresetFile = juce::File();
                if (containedCurrentPreset)
                {
                    editor->currentPresetFile = juce::File();
                    editor->processor.parameters.state.removeProperty(
                        "currentPresetPath", nullptr);
                }

                editor->selectedPresetFolder = rootDirectory;
                editor->favouritesViewSelected = false;
                editor->rebuildPresetFolderTree();
                editor->updatePresetNavigationDisplay();
            }));
}

void DynamisAudioProcessorEditor::showPresetFolderContextMenu(
    const juce::File& folder, bool favourites, juce::Point<int> position)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    menu.addItem(1, "New folder...");
    menu.addItem(2, "Delete folder...",
                 ! favourites
                    && folder != DynamisAudioProcessor::getPresetsDirectory()
                    && folder.isDirectory());
    menu.addSeparator();
    menu.addItem(3, "Paste preset here",
                 ! favourites && copiedPresetFile.existsAsFile()
                    && folder.isDirectory());
    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetScreenArea({ position.x, position.y, 1, 1 })
            .withMinimumWidth(150),
        [safeThis, folder, favourites](int result)
        {
            if (auto* editor = safeThis.getComponent())
            {
                if (result == 1)
                    editor->showCreatePresetFolderDialog(
                        favourites
                            ? DynamisAudioProcessor::getPresetsDirectory()
                            : folder);
                else if (result == 2)
                    editor->confirmDeletePresetFolder(folder);
                else if (result == 3)
                    editor->pastePresetIntoFolder(folder);
            }
        });
}

void DynamisAudioProcessorEditor::rebuildPresetFolderTree()
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    root.createDirectory();
    presetFolderTree.setRootItem(nullptr);
    presetFolderRoot.reset();
    presetFolderRoot = std::make_unique<FolderTreeItem>(
        root,
        [this](const juce::File& folder, bool favourites)
        {
            if (favourites)
                selectFavouritePresets();
            else
                selectPresetFolder(folder);
        },
        [this](const juce::File& folder, bool favourites,
               juce::Point<int> position)
        {
            showPresetFolderContextMenu(folder, favourites, position);
        });
    presetFolderTree.setRootItem(presetFolderRoot.get());
    presetFolderRoot->setOpen(true);

    auto target = selectedPresetFolder;
    if (! target.isDirectory()
        || (target != root && ! target.isAChildOf(root)))
        target = root;

    if (auto* item = presetFolderRoot->findItemForDirectory(
            target, favouritesViewSelected))
    {
        for (auto* parent = item->getParentItem(); parent != nullptr;
             parent = parent->getParentItem())
            parent->setOpen(true);
        item->setSelected(true, true, juce::sendNotification);
        presetFolderTree.scrollToKeepItemVisible(item);
    }
    else
    {
        selectedPresetFolder = root;
        presetFolderRoot->setSelected(true, true, juce::sendNotification);
    }
}

void DynamisAudioProcessorEditor::selectPresetFolder(
    const juce::File& folder)
{
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    if (! folder.isDirectory()
        || (folder != root && ! folder.isAChildOf(root)))
        return;

    favouritesViewSelected = false;
    selectedPresetFolder = folder;
    refreshPresetList();
}

void DynamisAudioProcessorEditor::selectFavouritePresets()
{
    favouritesViewSelected = true;
    refreshPresetList();
}

void DynamisAudioProcessorEditor::refreshPresetList()
{
    visiblePresetFiles = favouritesViewSelected
        ? favouritePresetFiles()
        : presetFilesInFolder(selectedPresetFolder);

    presetList.updateContent();
    presetList.deselectAllRows();
    if ((favouritesViewSelected && isPresetFavourite(currentPresetFile))
        || (! favouritesViewSelected
            && currentPresetFile.getParentDirectory() == selectedPresetFolder))
        for (int index = 0; index < visiblePresetFiles.size(); ++index)
            if (visiblePresetFiles[index] == currentPresetFile)
            {
                selectedPresetBrowserColumn = index % 2;
                presetList.selectRow(index / 2);
                break;
            }
    presetList.repaint();
    updatePresetNavigationDisplay();
}

void DynamisAudioProcessorEditor::updatePresetNavigationDisplay()
{
    const auto files = navigationPresetFiles();
    const bool hasPresets = ! files.isEmpty();
    previousPresetButton.setEnabled(hasPresets);
    nextPresetButton.setEnabled(hasPresets);

    if (currentPresetFile != juce::File())
    {
        currentPresetLabel.setText(
            currentPresetFile.getFileNameWithoutExtension(),
            juce::dontSendNotification);
        currentPresetLabel.setTooltip(currentPresetFile.getFullPathName());
    }
    else
    {
        currentPresetLabel.setText("NO PRESET", juce::dontSendNotification);
        currentPresetLabel.setTooltip({});
    }
}

bool DynamisAudioProcessorEditor::handlePresetCursorKey(int direction)
{
    auto& keyDown = direction < 0
        ? previousPresetKeyDown : nextPresetKeyDown;
    if (! keyDown)
        stepPreset(direction);
    keyDown = true;
    return true;
}

void DynamisAudioProcessorEditor::stepPreset(int direction)
{
    const auto files = navigationPresetFiles();
    if (files.isEmpty())
    {
        information.setText(
            "PRESET NAVIGATION | No presets are available in the selected folder.",
            juce::dontSendNotification);
        updatePresetNavigationDisplay();
        return;
    }

    int currentIndex = files.indexOf(currentPresetFile);
    if (currentIndex < 0)
        currentIndex = direction >= 0 ? -1 : 0;
    const int nextIndex = (currentIndex + (direction >= 0 ? 1 : -1)
                           + files.size()) % files.size();
    loadPresetFile(files[nextIndex]);
}

void DynamisAudioProcessorEditor::showPresetQuickMenu()
{
    const auto files = navigationPresetFiles();
    if (files.isEmpty())
    {
        information.setText(
            "PRESET MENU | No presets are available in the current folder.",
            juce::dontSendNotification);
        return;
    }

    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    auto quickList = std::make_unique<PresetPopupList>(
        files, currentPresetFile, processor.componentPalette(),
        [safeThis](const juce::File& file)
        {
            if (auto* editor = safeThis.getComponent())
                editor->loadPresetFile(file);
        });

    juce::PopupMenu menu;
    menu.setLookAndFeel(&lookAndFeel);
    menu.addCustomItem(1, std::move(quickList), nullptr, "Preset list");
    menu.showMenuAsync(
        juce::PopupMenu::Options()
            .withTargetComponent(&currentPresetLabel)
            .withTargetScreenArea(currentPresetLabel.getScreenBounds())
            .withPreferredPopupDirection(
                juce::PopupMenu::Options::PopupDirection::downwards)
            .withMinimumWidth(220)
            .withMaximumNumColumns(1));
}

int DynamisAudioProcessorEditor::getNumRows()
{
    return (visiblePresetFiles.size() + 1) / 2;
}

void DynamisAudioProcessorEditor::paintListBoxItem(
    int row, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    const int firstColumnWidth = width / 2;
    for (int column = 0; column < 2; ++column)
    {
        const int index = row * 2 + column;
        if (! juce::isPositiveAndBelow(index, visiblePresetFiles.size()))
            continue;

        const int cellX = column == 0 ? 0 : firstColumnWidth;
        const int cellWidth = column == 0
            ? firstColumnWidth : width - firstColumnWidth;
        const auto& file = visiblePresetFiles.getReference(index);
        const bool isSelected = rowIsSelected
                             && column == selectedPresetBrowserColumn;
        if (isSelected)
        {
            g.setColour(templateTheme::ink(*this, presetAccentColour).withAlpha(0.30f));
            g.fillRoundedRectangle(static_cast<float>(cellX + 2), 1.0f,
                                   static_cast<float>(cellWidth - 4),
                                   static_cast<float>(height - 2), 3.0f);
        }

        const bool isCurrent = file == currentPresetFile;
        const bool isFavourite = isPresetFavourite(file);
        g.setColour(isFavourite ? templateTheme::ink(*this, knobIndicatorColour)
                                : templateTheme::ink(*this, knobLabelColour).darker(0.25f));
        g.fillPath(makeStarPath({ static_cast<float>(cellX + 7),
                                 static_cast<float>(height) * 0.5f - 5.0f,
                                 10.0f, 10.0f }));
        g.setColour(isCurrent ? templateTheme::ink(*this, knobIndicatorColour) : templateTheme::ink(*this, knobValueColour));
        g.setFont(juce::Font(juce::FontOptions(
            11.0f, isCurrent ? juce::Font::bold : juce::Font::plain)));
        g.drawFittedText(file.getFileNameWithoutExtension(), cellX + 24, 0,
                         juce::jmax(0, cellWidth - 48), height,
                         juce::Justification::centredLeft, 1);
        if (isCurrent)
        {
            g.setColour(templateTheme::ink(*this, knobIndicatorColour));
            g.fillEllipse(static_cast<float>(cellX + cellWidth - 18),
                          static_cast<float>(height) * 0.5f - 3.0f,
                          6.0f, 6.0f);
        }
    }
}

void DynamisAudioProcessorEditor::listBoxItemClicked(
    int row, const juce::MouseEvent& event)
{
    const int eventWidth = event.eventComponent != nullptr
        ? event.eventComponent->getWidth() : presetList.getWidth();
    const int clickedColumn = event.position.x
        >= static_cast<float>(eventWidth) * 0.5f ? 1 : 0;
    const int clickedIndex = row * 2 + clickedColumn;
    if (! juce::isPositiveAndBelow(clickedIndex, visiblePresetFiles.size()))
    {
        if (event.mods.isPopupMenu())
            showPresetContextMenu({}, event.getScreenPosition());
        return;
    }
    selectedPresetBrowserColumn = clickedColumn;
    presetList.repaintRow(row);
    const int index = row * 2 + selectedPresetBrowserColumn;
    if (! juce::isPositiveAndBelow(index, visiblePresetFiles.size()))
        return;

    const int firstColumnWidth = eventWidth / 2;
    const int cellX = selectedPresetBrowserColumn == 0
        ? 0 : firstColumnWidth;
    const float positionInCell = event.position.x
        - static_cast<float>(cellX);
    const auto file = visiblePresetFiles[index];
    if (event.mods.isPopupMenu())
    {
        showPresetContextMenu(file, event.getScreenPosition());
        return;
    }
    if (positionInCell >= 3.0f && positionInCell <= 22.0f)
    {
        togglePresetFavourite(file);
        return;
    }
    loadPresetFile(file);
}

void DynamisAudioProcessorEditor::returnKeyPressed(int row)
{
    loadPresetAtBrowserCell(row, selectedPresetBrowserColumn);
}

void DynamisAudioProcessorEditor::selectedRowsChanged(int row)
{
    if (row < 0)
        return;

    if (! juce::isPositiveAndBelow(
            row * 2 + selectedPresetBrowserColumn,
            visiblePresetFiles.size()))
        selectedPresetBrowserColumn = 0;

    presetList.repaintRow(row);
}

void DynamisAudioProcessorEditor::loadPresetAtBrowserCell(
    int row, int column)
{
    const int index = row * 2 + juce::jlimit(0, 1, column);
    if (! juce::isPositiveAndBelow(index, visiblePresetFiles.size()))
        return;

    loadPresetFile(visiblePresetFiles[index]);
}

void DynamisAudioProcessorEditor::loadPresetFile(const juce::File& file)
{
    const bool preserveMix = mixLockButton.getToggleState();
    const double mixToPreserve = lockedMixValue;
    const juce::ScopedValueSetter<bool> mixRestoreGuard(
        restoringLockedMix, preserveMix);
    const auto result = processor.loadPresetFromFile(file);
    if (result.failed())
    {
        information.setText("PRESET LOAD FAILED | " + result.getErrorMessage(),
                            juce::dontSendNotification);
        return;
    }

    if (preserveMix)
    {
        setParameterActualValue(
            processor.parameters.getParameter("mix"),
            static_cast<float>(mixToPreserve));
        lockedMixValue = mixToPreserve;
    }

    currentPresetFile = file;
    selectedPresetFolder = file.getParentDirectory();
    if (presetBrowserOpen)
        refreshPresetList();
    else
        updatePresetNavigationDisplay();
    information.setText(
        "PRESET LOADED: " + file.getFileNameWithoutExtension()
            + "\nClick another preset to load it, or use the Save As... button to save a copy.",
        juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::saveCurrentPreset()
{
    if (currentPresetFile == juce::File())
    {
        showPresetSaveAs();
        return;
    }

    requestPresetSave(currentPresetFile, false);
}

void DynamisAudioProcessorEditor::requestPresetSave(const juce::File& file, bool saveAs)
{
    if (closingEditor || presetOverwriteWindow != nullptr
        || presetDeleteWindow != nullptr)
        return;

    if (! file.existsAsFile())
    {
        writePresetFile(file, saveAs, false);
        return;
    }

    presetOverwriteWindow = std::make_unique<juce::AlertWindow>(
        "Overwrite Preset?",
        "Are you sure you want to overwrite the preset '" + file.getFileNameWithoutExtension()
            + "'?\n\nThe existing preset will be replaced with the current settings.",
        juce::AlertWindow::WarningIcon, this);
    presetOverwriteWindow->setLookAndFeel(&lookAndFeel);
    presetOverwriteWindow->addButton("Cancel", 0,
        juce::KeyPress(juce::KeyPress::escapeKey, 0, 0));
    presetOverwriteWindow->addButton("Overwrite", 1);

    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    presetOverwriteWindow->enterModalState(
        true,
        juce::ModalCallbackFunction::create(
            [safeThis, file, saveAs](int result)
            {
                auto* editor = safeThis.getComponent();
                if (editor == nullptr || editor->closingEditor
                    || editor->presetOverwriteWindow == nullptr)
                    return;

                editor->presetOverwriteWindow->setLookAndFeel(nullptr);
                editor->presetOverwriteWindow.reset();
                if (result == 1)
                    editor->writePresetFile(file, saveAs, true);
            }),
        false);
}

void DynamisAudioProcessorEditor::writePresetFile(const juce::File& file, bool saveAs,
                                          bool overwriteConfirmed)
{
    // Recheck the destination before writing, in case a new file appeared.
    if (! overwriteConfirmed && file.existsAsFile())
    {
        requestPresetSave(file, saveAs);
        return;
    }

    const auto result = processor.savePresetToFile(file);
    if (result.failed())
    {
        information.setText("PRESET SAVE FAILED | " + result.getErrorMessage(),
                            juce::dontSendNotification);
        return;
    }

    if (saveAs)
    {
        currentPresetFile = file;
        selectedPresetFolder = file.getParentDirectory();
        rebuildPresetFolderTree();
    }
    else
    {
        refreshPresetList();
    }
    updatePresetNavigationDisplay();
    information.setText(
        juce::String(saveAs ? "PRESET SAVED AS: " : "PRESET SAVED: ")
            + file.getFileNameWithoutExtension()
            + (overwriteConfirmed
                ? "\nThe preset file has been overwritten with the latest settings."
                : "\nThe preset has been saved."),
        juce::dontSendNotification);
}

void DynamisAudioProcessorEditor::showPresetSaveAs()
{
    if (presetChooserActive) return;
    const auto root = DynamisAudioProcessor::getPresetsDirectory();
    root.createDirectory();
    auto destinationFolder = selectedPresetFolder;
    if (! destinationFolder.isDirectory()
        || (destinationFolder != root
            && ! destinationFolder.isAChildOf(root)))
        destinationFolder = root;

    const auto suggestedName = currentPresetFile == juce::File()
        ? juce::String("New Preset")
        : currentPresetFile.getFileNameWithoutExtension();
    const auto suggestedFile = destinationFolder.getChildFile(
        suggestedName + presetFileExtension);
    presetChooserActive = true;
    if (componentThemeEditor != nullptr) componentThemeEditor->setExternalDialogActive(true);
    presetFileChooser = std::make_unique<juce::FileChooser>(
        "Save Dynamis Preset As", suggestedFile,
        "*" + juce::String(presetFileExtension), true, false, this);
    const auto safeThis = juce::Component::SafePointer<
        DynamisAudioProcessorEditor>(this);
    presetFileChooser->launchAsync(
        juce::FileBrowserComponent::saveMode
            | juce::FileBrowserComponent::canSelectFiles,
        [safeThis](const juce::FileChooser& chooser)
        {
            const auto chosenFile = chooser.getResult();
            juce::MessageManager::callAsync([safeThis, chosenFile]() mutable
            {
                auto* editor = safeThis.getComponent();
                if (editor == nullptr || editor->closingEditor)
                    return;
                editor->presetChooserActive = false;
                editor->presetFileChooser.reset();
                auto file = chosenFile;
                if (file == juce::File())
                    return;
                if (! file.hasFileExtension(presetFileExtension))
                    file = file.withFileExtension(presetFileExtension);

                const auto rootDirectory =
                    DynamisAudioProcessor::getPresetsDirectory();
                const auto parentDirectory = file.getParentDirectory();
                if (parentDirectory != rootDirectory
                    && ! parentDirectory.isAChildOf(rootDirectory))
                {
                    editor->information.setText(
                        "PRESET SAVE FAILED | Presets must be saved inside the Dynamis Presets folder.",
                        juce::dontSendNotification);
                    return;
                }

                editor->requestPresetSave(file, true);
            });
        });
}

void DynamisAudioProcessorEditor::paint(juce::Graphics& g)
{
    const int designHeight = activeDesignHeight();
    g.fillAll(templateTheme::ink(*this, juce::Colour(0xff1b2026)));
    const float scale = juce::jmin(
        static_cast<float>(getWidth()) / static_cast<float>(designWidth),
        static_cast<float>(getHeight()) / static_cast<float>(designHeight));
    const float offsetX = 0.5f * (static_cast<float>(getWidth())
        - static_cast<float>(designWidth) * scale);
    const float offsetY = 0.5f * (static_cast<float>(getHeight())
        - static_cast<float>(designHeight) * scale);
    g.saveState();
    g.addTransform(
        juce::AffineTransform::scale(scale).translated(offsetX, offsetY));

    paintPanelSurround(g, { 8.0f, 52.0f,
                           static_cast<float>(designWidth - 16), 216.0f }, 0.0f);

    const auto drawControlPanel = [this, &g](float x, float y,
                                       float width, float height, bool displayPanel = false)
    {
        const auto& palette = processor.componentPalette();
        g.setColour(templateTheme::colour(palette, displayPanel ? templateTheme::displayPanelBackground : templateTheme::mainPanelBackground));
        g.fillRoundedRectangle(x, y, width, height, 8.0f);
        g.setColour(displayPanel ? templateTheme::colour(palette, templateTheme::displayPanelOutline)
                                 : templateTheme::ink(*this, knobTrackColour));
        g.drawRoundedRectangle(x, y, width, height, 8.0f, 1.0f);
    };

    if (presetBrowserOpen)
    {
        drawControlPanel(18.0f, 62.0f, 890.0f, 196.0f);
        g.setColour(templateTheme::ink(*this, knobTrackColour));
        g.drawLine(288.0f, 70.0f, 288.0f, 250.0f, 1.0f);
    }
    else if (fxView != FxView::multiband)
    {
        drawControlPanel(18.0f, 62.0f, 344.0f, 170.0f, true);
        drawControlPanel(368.0f, 62.0f, 456.0f, 170.0f);
        drawControlPanel(830.0f, 62.0f, 78.0f, 170.0f);
        const auto& palette = processor.componentPalette();
        const bool expanderView = fxView == FxView::expander;
        const bool waveView = fxView == FxView::limiter;
        const auto graphInk = templateTheme::colour(palette, expanderView ? templateTheme::expanderCurve : templateTheme::compressorCurve);
        const auto thresholdInk = templateTheme::colour(palette, expanderView ? templateTheme::expanderThreshold : templateTheme::compressorThreshold);
        const auto textInk = templateTheme::colour(palette, templateTheme::displayText);
        const auto gridInk = templateTheme::colour(palette, templateTheme::displayGrid);
        const auto waveformInInk = templateTheme::colour(palette, templateTheme::limiterInputWave);
        const auto waveformOutInk = templateTheme::colour(palette, templateTheme::limiterOutputWave);
        const auto ceilingInk = templateTheme::colour(palette, templateTheme::limiterCeiling);
        // LMTR reclaims the former button row and unused left/bottom margins.
        // Keep the other dynamics curves and the shared stereo meters fixed.
        const auto plot = waveView ? juce::Rectangle<float>(35.0f, 72.0f, 171.0f, 115.0f)
                                   : juce::Rectangle<float>(49.0f, 84.0f, 150.0f, 122.0f);
        const auto xAt = [&plot](float db) { return plot.getX() + (db + 60.0f) * plot.getWidth() / 60.0f; };
        const auto yAt = [&plot](float db) { return plot.getBottom() - (db + 60.0f) * plot.getHeight() / 60.0f; };
        g.setColour(templateTheme::colour(palette, templateTheme::displayBackground));
        g.fillRect(plot);
        g.setFont(juce::FontOptions(9.0f));
        const bool graphActive = selectedFxDisplayActive();
        if (graphActive && !waveView)
        {
            for (int db = -60; db <= 0; db += 12)
            {
                const auto level = static_cast<float>(db);
                const float x = xAt(level), y = yAt(level);
                g.setColour(gridInk.withAlpha(0.6f));
                g.drawVerticalLine(juce::roundToInt(x), plot.getY(), plot.getBottom());
                g.drawHorizontalLine(juce::roundToInt(y), plot.getX(), plot.getRight());
                g.setColour(textInk);
                g.drawText(juce::String(db), juce::roundToInt(x) - 15, 207, 30, 12, juce::Justification::centred);
                g.drawText(juce::String(db), 22, juce::roundToInt(y) - 6, 24, 12, juce::Justification::centredRight);
            }
            g.setColour(textInk);
            g.drawText("INPUT", 49, 218, 150, 11, juce::Justification::centred);
            g.setColour(gridInk.brighter(0.4f));
            g.drawLine(plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);
            const auto param = [this](const char* id)
            {
                auto* p = processor.parameters.getParameter(id);
                const auto animated = processor.getSequencerAnimatedNormalised(id);
                return p != nullptr ? p->convertFrom0to1(animated.value_or(p->getValue())) : 0.0f;
            };
            const auto mode = static_cast<dynamis::BandMode>(juce::jlimit(0, 2, juce::roundToInt(param("compMode"))));
            const float threshold = param(expanderView ? "expThreshold" : "threshold");
            const float ratio = param(expanderView ? "expRatio" : "ratio");
            const float expRange = expanderView ? param("expRange") : 0.0f;
            const bool noiseGate = expanderView && expGateButton.getToggleState();
            const float knee = expanderView ? (noiseGate ? 0.0f : dynamis::expanderKneeWidth(juce::roundToInt(param("expKnee")))) : param("knee");
            if (expanderView)
            {
                const float closing = xAt(juce::jlimit(-60.0f, 0.0f, threshold - param("expHysteresis")));
                g.setColour(thresholdInk.withAlpha(0.12f));
                g.fillRect(juce::Rectangle<float>(closing, plot.getY(), xAt(threshold) - closing, plot.getHeight()));
                g.setColour(thresholdInk.withAlpha(0.4f));
                g.drawVerticalLine(juce::roundToInt(closing), plot.getY(), plot.getBottom());
            }
            const float kneeL = xAt(juce::jlimit(-60.0f, 0.0f, threshold - knee * (expanderView ? 1.0f : 0.5f)));
            const float kneeR = xAt(juce::jlimit(-60.0f, 0.0f, threshold + knee * (expanderView ? 0.0f : 0.5f)));
            g.setColour(thresholdInk.withAlpha(0.10f));
            g.fillRect(juce::Rectangle<float>(kneeL, plot.getY(), kneeR - kneeL, plot.getHeight()));
            g.setColour(thresholdInk.withAlpha(0.5f));
            g.drawVerticalLine(juce::roundToInt(xAt(threshold)), plot.getY(), plot.getBottom());
            juce::Path curve;
            const int curveSteps = juce::roundToInt(plot.getWidth());
            for (int i = 0; i <= curveSteps; ++i)
            {
                const float input = -60.0f + 60.0f * static_cast<float>(i) / static_cast<float>(curveSteps);
                const float output = expanderView
                    ? input - dynamis::expansionReductionDb(input, threshold, ratio, expRange, noiseGate, knee)
                    : input + (mode == dynamis::BandMode::downward ? 0.0f : dynamis::upwardBoostDb(input, threshold, ratio, knee))
                            - (mode == dynamis::BandMode::upward ? 0.0f : dynamis::gainReductionDb(input, threshold, ratio, knee));
                const float x = xAt(input), y = yAt(juce::jlimit(-60.0f, 0.0f, output));
                if (i == 0) curve.startNewSubPath(x, y); else curve.lineTo(x, y);
            }
            g.setColour(graphInk);
            g.strokePath(curve, juce::PathStrokeType(1.8f));
        }
        else if (graphActive)
        {
            const auto yAmp = [&plot](float amplitude)
                { return plot.getCentreY() - juce::jlimit(-1.25f, 1.25f, amplitude) * plot.getHeight() / 2.5f; };
            g.setColour(gridInk.withAlpha(0.6f));
            for (int i = 0; i <= 4; ++i)
                g.drawVerticalLine(juce::roundToInt(plot.getX() + plot.getWidth() * static_cast<float>(i) / 4.0f),
                    plot.getY(), plot.getBottom());
            g.drawHorizontalLine(juce::roundToInt(yAmp(0.0f)), plot.getX(), plot.getRight());
            const auto wave = processor.limiterWaveform();
            const float step = plot.getWidth() / static_cast<float>(wave.size());
            for (int layer = 0; layer < 2; ++layer)
            {
                g.setColour(layer == 0 ? waveformInInk.withAlpha(0.28f) : waveformOutInk.withAlpha(0.95f));
                for (size_t i = 0; i < wave.size(); ++i)
                {
                    const float x = plot.getX() + (static_cast<float>(i) + 0.5f) * step;
                    const float top = yAmp(layer == 0 ? wave[i].inHigh : wave[i].outHigh);
                    const float bottom = yAmp(layer == 0 ? wave[i].inLow : wave[i].outLow);
                    g.drawLine(x, top, x, juce::jmax(top + 0.3f, bottom), 0.9f);
                }
            }
            const float ceiling = processor.limiterCeilingAmplitude();
            g.setColour(ceilingInk.withAlpha(0.85f));
            for (float polarity : { -1.0f, 1.0f })
            {
                const float y = yAmp(ceiling * polarity);
                g.drawLine(plot.getX(), y, plot.getRight(), y, 1.0f);
            }
            g.setColour(textInk);
            g.drawText("1", 21, juce::roundToInt(yAmp(1.0f)) - 6, 11, 12, juce::Justification::centredRight);
            g.drawText("0", 21, juce::roundToInt(yAmp(0.0f)) - 6, 11, 12, juce::Justification::centredRight);
            g.drawText("-1", 21, juce::roundToInt(yAmp(-1.0f)) - 6, 11, 12, juce::Justification::centredRight);
            g.setColour(waveformInInk.withAlpha(0.7f));
            g.drawText("IN", 35, 189, 33, 12, juce::Justification::centred);
            g.setColour(waveformOutInk);
            g.drawText("OUT", 68, 189, 33, 12, juce::Justification::centred);
            g.setColour(ceilingInk);
            g.drawText("CEILING", 101, 189, 55, 12, juce::Justification::centred);
            g.setColour(textInk);
            g.drawText("2.56 s", 156, 189, 50, 12, juce::Justification::centred);
        }
        if (waveView)
        {
            const auto stats = processor.masteringSnapshot();
            g.setFont(juce::FontOptions(9.0f));
            g.setColour(graphActive ? textInk : textInk.withAlpha(0.4f));
            const auto tpText = stats.truePeak > 0.0f ? juce::String(dynamis::toDb(stats.truePeak), 1) : juce::String("-inf");
            const auto luText = stats.integrated > -99.0f ? juce::String(stats.integrated, 1) : juce::String("-inf");
            // The wider left column accommodates the full nine-digit clip
            // counter; the right column holds the shorter GR/LUFS readings.
            g.drawText("TP " + tpText + " dBTP", 24, 201, 80, 13, juce::Justification::centredLeft, false);
            g.drawText("GR " + juce::String(stats.reduction, 1) + " dB", 100, 201, 60, 13, juce::Justification::centredLeft, false);
            g.drawText("CLIP " + juce::String(static_cast<juce::int64>(stats.clips)), 24, 214, 80, 13, juce::Justification::centredLeft, false);
            g.drawText("I " + luText + " LUFS", 100, 214, 60, 13, juce::Justification::centredLeft, false);
        }
        // Equal-width meter columns: signal peaks rise from the bottom,
        // while the compressor gain reduction descends from zero at the top.
        const auto drawMeter = [&g, &palette, textInk, gridInk](int column, const char* caption,
                                      float leftReading, float rightReading, float leftHeld, float rightHeld, bool gainReduction, bool magnitudeScale = false)
        {
            constexpr int columnWidth = 45;
            const int left = 217 + column * columnWidth;
            const int rangeDb = gainReduction ? 36 : 60;
            g.setFont(juce::FontOptions(8.5f));
            for (int ch = 0; ch < 2; ++ch)
            {
                const float reading = ch == 0 ? leftReading : rightReading;
                const juce::Rectangle<float> meter(static_cast<float>(left + 3 + ch * 10), 84.0f, 8.0f, 122.0f);
                const float db = gainReduction ? -reading : dynamis::toDb(reading);
                const float fraction = gainReduction ? std::abs(reading) / static_cast<float>(rangeDb)
                    : (db + static_cast<float>(rangeDb)) / static_cast<float>(rangeDb);
                const float signedHeld = ch == 0 ? leftHeld : rightHeld;
                const float held = std::abs(signedHeld) / static_cast<float>(rangeDb);
                paintDynamicsMeter(g, palette, meter, fraction, gainReduction,
                                   false, !gainReduction && reading > 1.0f, true, held,
                                   gainReduction && reading < 0.0f, gainReduction && signedHeld < 0.0f);
                const auto value = !gainReduction && reading <= 0.0f ? juce::String("-inf")
                    : juce::String(std::abs(db) < 0.05f ? 0.0f : db, 1);
                g.setColour(textInk);
                g.drawText(juce::String(ch == 0 ? "L " : "R ") + value, left + 3, 207 + ch * 10,
                    columnWidth - 3, 11, juce::Justification::centredLeft, false);
            }
            for (int tick = 0; tick <= rangeDb; tick += 12)
            {
                const float y = 84.0f + 122.0f * static_cast<float>(tick) / static_cast<float>(rangeDb);
                g.setColour(gridInk);
                g.drawLine(static_cast<float>(left + 22), y, static_cast<float>(left + 25), y);
                g.setColour(textInk);
                g.drawText(juce::String(magnitudeScale ? tick : -tick), left + 26, juce::roundToInt(y) - 5, 19, 10,
                    juce::Justification::centredLeft);
            }
            g.setColour(textInk);
            g.drawText(caption, left, 66, columnWidth, 15, juce::Justification::centred);
        };
        const float reductionL = waveView ? processor.limiterReductionDb(0)
            : expanderView ? processor.expanderReductionDb(0) : processor.compressorReductionDb(0);
        const float reductionR = waveView ? processor.limiterReductionDb(1)
            : expanderView ? processor.expanderReductionDb(1) : processor.compressorReductionDb(1);
        const float heldL = waveView ? processor.limiterHeldDb(0)
            : expanderView ? processor.expanderHeldDb(0) : processor.compressorHeldDb(0);
        const float heldR = waveView ? processor.limiterHeldDb(1)
            : expanderView ? processor.expanderHeldDb(1) : processor.compressorHeldDb(1);
        drawMeter(0, "IN", processor.inputPeak(0), processor.inputPeak(1),
                  processor.inputHeldDb(0), processor.inputHeldDb(1), false);
        const bool compView = !waveView && !expanderView;
        const int compDirection = compModeBox.getSelectedId();
        const bool upwardMeter = compView && (compDirection == 2 || compDirection == 3);
        const char* meterCaption = upwardMeter ? (compDirection == 2 ? "UP" : "GR/UP") : "GR";
        drawMeter(1, meterCaption, graphActive ? reductionL : 0.0f, graphActive ? reductionR : 0.0f,
                  graphActive ? heldL : 0.0f, graphActive ? heldR : 0.0f, true, upwardMeter);
        drawMeter(2, "OUT", processor.outputPeak(0), processor.outputPeak(1),
                  processor.outputHeldDb(0), processor.outputHeldDb(1), false);

    }
    else
    {
        drawControlPanel(18.0f, 62.0f, 146.0f, 170.0f, true);
        for (int band = 0; band < 3; ++band)
            drawControlPanel(170.0f + 220.0f * static_cast<float>(band), 62.0f, 214.0f, 170.0f);
        drawControlPanel(830.0f, 62.0f, 78.0f, 170.0f);
        const auto& palette = processor.componentPalette();
        const std::array<templateTheme::Role, 3> regionRoles {
            templateTheme::crossoverLow, templateTheme::crossoverMid, templateTheme::crossoverHigh };
        const auto textInk = templateTheme::colour(palette, templateTheme::text);
        const auto displayTextInk = templateTheme::colour(palette, templateTheme::displayText);
        const auto displayBackgroundInk = templateTheme::colour(palette, templateTheme::displayBackground);
        // Crossover frequency regions, not a spectral analyser.
        const juce::Rectangle<float> frequencyPlot(27.0f, 86.0f, 128.0f, 57.0f);
        const auto frequencyX = [&frequencyPlot](float hz)
        {
            return frequencyPlot.getX() + frequencyPlot.getWidth()
                * std::log(std::clamp(hz, 20.0f, 20000.0f) / 20.0f) / std::log(1000.0f);
        };
        const auto crossHz = [this](const char* id)
        {
            auto* p = processor.parameters.getParameter(id);
            return p != nullptr ? p->convertFrom0to1(processor.getSequencerAnimatedNormalised(id).value_or(p->getValue())) : 250.0f;
        };
        const bool mbOn = selectedFxDisplayActive();
        const std::array<float, 4> edges = mbOn
            ? std::array<float, 4> { frequencyPlot.getX(), frequencyX(crossHz("mbLowCross")),
                frequencyX(crossHz("mbHighCross")), frequencyPlot.getRight() }
            : std::array<float, 4> {};
        const char* bandNames[] = { "LOW", "MID", "HIGH" };
        const bool anySolo = std::any_of(mbSoloButtons.begin(), mbSoloButtons.end(),
            [](const auto& button) { return button.getToggleState(); });
        g.setColour(displayBackgroundInk);
        if (!ottView) g.fillRect(frequencyPlot);
        g.setFont(juce::FontOptions(9.0f));
        for (size_t band = 0; band < dynamis::bandCount; ++band)
        {
            const bool audible = mbOn && (!anySolo || mbSoloButtons[band].getToggleState());
            const bool processing = audible && (effectivePower(mbBandPowerButtons[band], dynamis::bandBypassIds[band], true) || mbSoloButtons[band].getToggleState());
            const auto bandTextInk = audible ? textInk : sequencerDisabledText(mbPowerButton);
            const juce::Rectangle<float> region(edges[band], frequencyPlot.getY(), edges[band + 1] - edges[band], frequencyPlot.getHeight());
            if (mbOn && !ottView)
            {
                g.setColour(templateTheme::colour(palette, regionRoles[band]).withAlpha(audible ? (band == 1 ? 0.20f : 0.11f) : 0.04f));
                g.fillRect(region);
            }
            const auto meterTextInk = audible ? displayTextInk : displayTextInk.interpolatedWith(displayBackgroundInk, 0.52f);
            g.setColour(meterTextInk);
            if (!ottView && region.getWidth() >= juce::GlyphArrangement::getStringWidth(g.getCurrentFont(), bandNames[band]) + 4.0f)
                g.drawText(bandNames[band], region.toNearestInt().reduced(2), juce::Justification::centred, false);
            if (!ottView && band != 0 && mbOn)
            {
                g.setColour(templateTheme::colour(palette, templateTheme::crossoverLine).withAlpha(0.9f));
                g.drawLine(edges[band], frequencyPlot.getY(), edges[band], frequencyPlot.getBottom(), 1.0f);
            }
            const int panelX = 170 + 220 * static_cast<int>(band);
            g.setFont(juce::Font(juce::FontOptions(11.5f, juce::Font::bold)));
            g.setColour(bandTextInk);
            g.drawText(bandNames[band], panelX + 23, 65, 33, 16, juce::Justification::centredLeft);
            g.setFont(juce::FontOptions(9.0f));
            g.setColour(meterTextInk);
            const float adjustment = processing ? processor.multibandAdjustmentDb(band) : 0.0f;
            const float heldReduction = processing ? processor.multibandHeldDb(band) : 0.0f;
            const float heldUp = processing ? processor.multibandBoostHeldDb(band) : 0.0f;
            const bool boosting = adjustment > 0.0f || (adjustment == 0.0f && mbModeBoxes[band].getSelectedId() == 2);
            g.drawText(boosting ? "UP" : "GR", panelX + 56, 65, 16, 16, juce::Justification::centred);
            const juce::Rectangle<float> gr(static_cast<float>(panelX + 74), 70.0f, 84.0f, 7.0f);
            paintDynamicsMeter(g, palette, gr, std::abs(adjustment) / 36.0f,
                               true, true, false, processing, juce::jmax(heldReduction, heldUp) / 36.0f,
                               boosting, heldUp > heldReduction);
            g.setFont(juce::FontOptions(9.0f));
            g.setColour(meterTextInk);
            g.drawText(juce::String(std::abs(adjustment) < 0.05f ? 0.0f : adjustment, 1) + " dB", panelX + 162, 65, 47, 16,
                juce::Justification::centredRight);
        }
    }

    const juce::Rectangle<float> typeStrip(
        18.0f, 53.0f, static_cast<float>(designWidth - 36), 7.0f);
    templateTheme::paintColourBar(g,typeStrip,processor.componentPalette());

    if (logoDrawable != nullptr)
        logoDrawable->drawWithin(
            g, juce::Rectangle<float>(14.0f, 5.0f, 280.0f, 43.0f),
            juce::RectanglePlacement::xLeft
                | juce::RectanglePlacement::yMid
                | juce::RectanglePlacement::onlyReduceInSize,
            1.0f);
    else
    {
        g.setColour(templateTheme::ink(*this, juce::Colours::lightgrey));
        g.setFont(juce::FontOptions(20.0f, juce::Font::bold));
        g.drawText(juce::String(JucePlugin_Name).toUpperCase(),
                   14, 5, 280, 43, juce::Justification::centredLeft);
    }
    if (!presetBrowserOpen)
    {
        g.setColour(templateTheme::ink(*this, knobLabelColour));
        for (int slot = 0; slot < 3; ++slot)
        {
            const float x = static_cast<float>(fxSelectorSlot(slot).getRight() + (fxSelectorPitch - fxSelectorWidth) / 2);
            constexpr float y = 26.0f;
            juce::Path chevron;
            chevron.startNewSubPath(x - 2.5f, y - 4.0f);
            chevron.lineTo(x + 2.5f, y);
            chevron.lineTo(x - 2.5f, y + 4.0f);
            g.strokePath(chevron, juce::PathStrokeType(1.3f));
        }
    }
    g.restoreState();
}

void DynamisAudioProcessorEditor::paintOverChildren(juce::Graphics& g)
{
    if (fxDragFrom < 0 || presetBrowserOpen) return;
    if (fxDragTo >= 0)
    {
        const auto target = getLocalArea(&content, fxSelectorSlot(fxDragTo)).toFloat();
        g.setColour(templateTheme::ink(*this, knobIndicatorColour));
        g.drawRoundedRectangle(target.reduced(1.0f), 3.0f, 2.0f);
    }
    if (fxDragImage.isValid())
    {
        const auto ghost = getLocalArea(&content, juce::Rectangle<int>(
            fxDragPoint.x - fxSelectorWidth / 2, fxDragPoint.y + 14, fxSelectorWidth, 26));
        g.setOpacity(0.84f);
        g.drawImageWithin(fxDragImage, ghost.getX(), ghost.getY(), ghost.getWidth(), ghost.getHeight(),
                          juce::RectanglePlacement::stretchToFit);
        g.setOpacity(1.0f);
    }
}

void DynamisAudioProcessorEditor::resized()
{
    if (zoomReady)
        processor.setInstanceZoom(juce::roundToInt(100.0f * getWidth() / designWidth));
    const int designHeight = activeDesignHeight();
    content.setTransform(juce::AffineTransform());
    content.setBounds(0, 0, designWidth, designHeight);
    const float scale = juce::jmin(
        static_cast<float>(getWidth()) / static_cast<float>(designWidth),
        static_cast<float>(getHeight()) / static_cast<float>(designHeight));
    const float offsetX = 0.5f * (static_cast<float>(getWidth())
        - static_cast<float>(designWidth) * scale);
    const float offsetY = 0.5f * (static_cast<float>(getHeight())
        - static_cast<float>(designHeight) * scale);
    content.setTransform(
        juce::AffineTransform::scale(scale).translated(offsetX, offsetY));
    if (componentThemeEditor != nullptr) componentThemeEditor->setZoomScale(scale);

    const auto placeDial = [](Dial* dial, int centreX, int labelY, int width, int sliderHeight)
    {
        if (dial == nullptr) return;
        dial->label.setBounds(centreX - width / 2, labelY, width, 13);
        dial->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, width, 18);
        dial->slider.setBounds(centreX - width / 2, labelY + 13, width, sliderHeight);
    };
    // Use the actual caption width, not the knob cell width. All seven A
    // buttons share the same gap, centre line and hit area.
    const auto placeAutomaticButton = [](juce::ToggleButton& button, const Dial* dial)
    {
        const auto header = dial->label.getBounds();
        const float captionWidth = juce::GlyphArrangement::getStringWidth(dial->label.getFont(), dial->label.getText());
        const int left = juce::roundToInt(static_cast<float>(header.getCentreX()) + captionWidth * 0.5f);
        button.setBounds(left, header.getY() - 3, 19, 19);
    };
    layoutFxSelectors();
    deltaButton.setBounds(307, 13, 26, 26);
    constexpr int dynamicsDialWidth = 76, dynamicsDialHeight = 57;
    constexpr int dynamicsColumnPitch = 76, dynamicsRowPitch = 73;
    for (int i = 0; i < 6; ++i)
        placeDial(compressorDials[static_cast<size_t>(i)], 406 + i * dynamicsColumnPitch,
                  84, dynamicsDialWidth, dynamicsDialHeight);
    for (int i = 0; i < 3; ++i)
    {
        placeDial(compAdvancedDials[static_cast<size_t>(i)], 406 + i * dynamicsColumnPitch,
                  84 + dynamicsRowPitch, dynamicsDialWidth, dynamicsDialHeight);
        placeDial(compCharacterDials[static_cast<size_t>(i)], 634 + i * dynamicsColumnPitch,
                  84 + dynamicsRowPitch, dynamicsDialWidth, dynamicsDialHeight);
    }
    compRmsButton.setBounds(377, 65, 60, 17);
    placeAutomaticButton(compAutoButton, compressorDials[5]);
    placeAutomaticButton(compAutoReleaseButton, compressorDials[4]);
    compExternalButton.setBounds(443, 65, 65, 17);
    compModeBox.setBounds(514, 65, 65, 17);
    for (size_t i=0;i<detectorSlopeBoxes.size();++i)
        detectorSlopeBoxes[i].setBounds(585+static_cast<int>(i%2)*100,65,96,17);
    sidechainListenButton.setBounds(49, 65, 150, 16);
    // EXP shares COMP's exact knob grid; the sixth column is reserved for KNEE.
    for (int i = 0; i < static_cast<int>(expanderDials.size()); ++i)
        placeDial(expanderDials[static_cast<size_t>(i)], 406 + (i < 3 ? i : i - 3) * dynamicsColumnPitch,
                  i < 3 ? 84 : 84 + dynamicsRowPitch, dynamicsDialWidth, dynamicsDialHeight);
    for (int i = 0; i < 2; ++i)
        placeDial(expDetectorDials[static_cast<size_t>(i)], 406 + (i + 3) * dynamicsColumnPitch,
                  84, dynamicsDialWidth, dynamicsDialHeight);
    expRmsButton.setBounds(377, 65, 60, 17);
    expExternalButton.setBounds(443, 65, 65, 17);
    expGateButton.setBounds(514, 65, 60, 17);
    placeAutomaticButton(expAutoReleaseButton, expanderDials[5]);
    // Same full-size grid as COMP, translated 20 design pixels right.
    // THRESH / CEILING above REL / LINK / HOLD.
    constexpr int limiterShiftX = 20;
    for (int i = 0; i < 5; ++i)
        placeDial(limiterDials[static_cast<size_t>(i)],
                  406 + limiterShiftX + (i < 2 ? i : i - 2) * dynamicsColumnPitch,
                  84 + (i < 2 ? 0 : dynamicsRowPitch), dynamicsDialWidth, dynamicsDialHeight);
    placeDial(limiterDials[5], 406 + limiterShiftX + 2 * dynamicsColumnPitch, 84, dynamicsDialWidth, dynamicsDialHeight);
    placeDial(limiterDials[6], 406 + limiterShiftX + 3 * dynamicsColumnPitch, 84, dynamicsDialWidth, dynamicsDialHeight);
    placeDial(limiterDials[7], 406 + limiterShiftX + 3 * dynamicsColumnPitch, 84 + dynamicsRowPitch, dynamicsDialWidth, dynamicsDialHeight);
    placeAutomaticButton(limAutoButton, limiterDials[2]);
    limThresholdCeilingLink->setBounds(455,109,18,18);
    limMatchButton.setBounds(160, 203, 22, 22);
    limStatsResetButton.setBounds(184, 203, 22, 22);
    // Radio options must run vertically. Use the established compact radio
    // geometry and align the heading with the visible left edge of each LED.
    constexpr int lookX = 696, osX = 760;
    const auto placeChoiceColumn = [](juce::Label& heading, auto& radios, int x, int width)
    {
        using namespace dca::compactRadio;
        constexpr int qualityY = 84;
        heading.setBounds(x + headingInset, qualityY, width - headingInset, headingHeight);
        for (size_t i = 0; i < radios.size(); ++i)
            radios[i].setBounds(x, qualityY + firstRowOffset + static_cast<int>(i) * rowPitch,
                               width, rowHeight);
    };
    // Centre the visible KNEE group, rather than its empty layout cell, on
    // COMP's sixth knob centre. Keep the LED/captions and heading left-aligned.
    const juce::Font kneeOptionFont(juce::FontOptions(dca::compactRadio::optionFontSize, juce::Font::bold));
    float kneeCaptionWidth = 0.0f;
    for (const auto& radio : expKneeRadios)
        kneeCaptionWidth = juce::jmax(kneeCaptionWidth, juce::GlyphArrangement::getStringWidth(kneeOptionFont, radio.getButtonText()));
    const float kneeVisibleWidth = juce::jmax(dca::compactRadio::diameter + 5.0f + kneeCaptionWidth,
        juce::GlyphArrangement::getStringWidth(expKneeHeading.getFont(), expKneeHeading.getText()));
    const int kneeX = 406 + 5 * dynamicsColumnPitch - juce::roundToInt(kneeVisibleWidth * 0.5f) - dca::compactRadio::headingInset;
    placeChoiceColumn(expKneeHeading, expKneeRadios, kneeX, 824 - kneeX);
    placeChoiceColumn(limLookaheadHeading, limLookaheadRadios, lookX, 64);
    placeChoiceColumn(limOversamplingHeading, limOversamplingRadios, osX, 64);
    limTruePeakButton.setBounds(osX + dca::compactRadio::headingInset, 198, 34, 18);
    mbSlopeBox.setBounds(27, 65, 62, 17);
    ottViewButton.setBounds(27,146,62,15);
    ottSetupButton.setBounds(93,146,62,15);
    placeDial(ottDials[0],56,84,70,48);
    placeDial(ottDials[1],126,84,70,48);
    mbHighSlopeBox.setBounds(93, 65, 62, 17);
    placeDial(mbCrossDials[0], 56, 162, 70, 48);
    placeDial(mbCrossDials[1], 126, 162, 70, 48);
    for (int band = 0; band < 3; ++band)
    {
        const int panelX = 170 + band * 220;
        // Four compact upper-row controls, with matching lower-row centres.
        const auto b = static_cast<size_t>(band);
        const auto placeUpperBandDial = [&placeDial](Dial* dial, int centre, int readoutWidth)
        {
            placeDial(dial, centre, 84, 54, 48);
            // Give signed THR and MIX values a little extra text width.
            // Adjacent fields meet without overlapping; all rotary centres
            // and heights are identical and the full readout font is kept.
            dial->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, readoutWidth, 18);
            dial->slider.setBounds(centre - readoutWidth / 2, 97, readoutWidth, 48);
        };
        for (int control = 0; control < 3; ++control)
            placeUpperBandDial(mbBandDials[b][static_cast<size_t>(control)], panelX + 26 + control * 54, control == 0 ? 56 : 52);
        placeUpperBandDial(mbMixDials[b], panelX + 188, 56);
        // ATT and GAIN sit exactly below THR and MIX. Their full-size text
        // fits the 56/60 px fields without overlapping adjacent bands.
        placeDial(mbBandDials[b][3], panelX + 26, 147, 56, 48);
        placeDial(mbBandDials[b][5], panelX + 188, 147, 60, 48);
        // REL sits exactly below RATIO. Reserve its original 70 px text
        // field to the right of ATT, using the spare space beneath KNEE.
        auto* release = mbBandDials[b][4];
        release->label.setBounds(panelX + 53, 147, 54, 13);
        release->slider.getProperties().set("mbRotaryCentreX", 26);
        release->slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 18);
        release->slider.setBounds(panelX + 54, 160, 70, 48);
        // The circular Automatic Release button occupies the blank space beside REL.
        placeAutomaticButton(mbAutoReleaseButtons[b], mbBandDials[b][4]);
        mbBandPowerButtons[b].setBounds(panelX + 5, 65, 16, 16);
        mbSoloButtons[static_cast<size_t>(band)].setBounds(panelX + 5, 211, 40, 17);
        mbRmsButtons[static_cast<size_t>(band)].setBounds(panelX + 49, 211, 34, 17);
        mbModeBoxes[static_cast<size_t>(band)].setBounds(panelX + 87, 211, 58, 17);
        mbLinkBoxes[static_cast<size_t>(band)].setBounds(panelX + 149, 211, 60, 17);
    }
    placeDial(mixDial, 869, 67, 72, 57);
    placeDial(outputDial, 869, 154, 72, 57);

    // Match the actual fitted drawable, not the full available logo space.
    const juce::Rectangle<float> logoArea(14.0f, 5.0f, 280.0f, 43.0f);
    const juce::RectanglePlacement placement(
        juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid
        | juce::RectanglePlacement::onlyReduceInSize);
    if (logoDrawable != nullptr)
    {
        const auto fitted = placement.appliedTo(logoDrawable->getDrawableBounds(), logoArea);
        logoHitArea.setBounds(juce::Rectangle<float>(
            fitted.getX() + fitted.getWidth() * logoVisibleFraction.getX(),
            fitted.getY() + fitted.getHeight() * logoVisibleFraction.getY(),
            fitted.getWidth() * logoVisibleFraction.getWidth(),
            fitted.getHeight() * logoVisibleFraction.getHeight()).getSmallestIntegerContainer());
    }
    else
    {
        const juce::Font fallbackFont(juce::FontOptions(20.0f, juce::Font::bold));
        const auto width = juce::GlyphArrangement::getStringWidth(fallbackFont, juce::String(JucePlugin_Name).toUpperCase());
        logoHitArea.setBounds(logoArea.withWidth(juce::jmin(logoArea.getWidth(), width)).getSmallestIntegerContainer());
    }
    dca::sharedHeader::layout(currentPresetLabel, previousPresetButton,
        nextPresetButton, presetBrowserButton, componentThemeButton,
        bypassButton, versionLabel,
        themeDial != nullptr ? &themeDial->label : nullptr,
        themeDial != nullptr ? &themeDial->slider : nullptr,
        browserMixDial != nullptr ? &browserMixDial->label : nullptr,
        browserMixDial != nullptr ? &browserMixDial->slider : nullptr);
    mixLockButton.setBounds(891, 66, 14, 14);

    presetFolderLabel.setBounds(28, 66, 252, 14);
    presetListLabel.setBounds(298, 66, 544, 14);
    presetFolderTree.setBounds(26, 82, 256, 168);
    presetList.setBounds(296, 82, 548, 168);
    presetSaveButton.setBounds(870, 85, 26, 26);
    presetSaveAsButton.setBounds(870, 130, 26, 26);
    presetOpenFolderButton.setBounds(870, 175, 26, 26);

    information.setBounds(25, 236, 759, 28);

    midiLearnButton.setBounds(790, 236, 26, 26);
    randomButton.setBounds(826, 236, 26, 26);
    sequencerButton.setBounds(presetBrowserOpen ? 855 : 862,
                              (presetBrowserOpen ? 220 : 236),
                              46, 26);
    sequencerPowerButton.setBounds(2, 3, 16, 20);
    for (auto& panel : sequencerPanels)
        if (panel != nullptr) panel->setBounds(
            8, collapsedDesignHeight, designWidth - 16,
            expandedDesignHeight - collapsedDesignHeight - 8);

    if (midiLearnOverlay != nullptr)
    {
        midiLearnOverlay->setBounds(content.getLocalBounds());
        if (midiLearnOverlay->isVisible()) midiLearnOverlay->refresh();
    }

    if (isShowing() && ! presetBrowserOpen
        && getWidth() != observedEditorWidth)
    {
        const int scalePercent = juce::jlimit(
            75, 300, juce::roundToInt(
                100.0f * static_cast<float>(getWidth())
                    / static_cast<float>(designWidth)));
        information.setText(
            "ZOOM | " + juce::String(scalePercent) + "%",
            juce::dontSendNotification);
    }
}

void DynamisAudioProcessorEditor::timerCallback()
{
    restoreLowerPanelView();
    // A host can restore state while an editor already exists.
    const auto retainedView = processor.getInstanceFxView();
    if (retainedView != fxView) selectFxView(retainedView);
    if (currentFxOrder() != fxOrderShown)
    {
        cancelFxOrderDrag();
        layoutFxSelectors();
    }
    if (!isShowing()) cancelFxOrderDrag();
    processor.setWaveformMonitoring(fxView == FxView::limiter && !presetBrowserOpen && isShowing());
    const auto dimControl = [](juce::Component& control, bool enabled)
    {
        const bool dimmed = static_cast<bool>(control.getProperties().getWithDefault("sequencerDimmed", false));
        if (dimmed == !enabled) return;
        control.getProperties().set("sequencerDimmed", !enabled);
        control.repaint();
        for (int i = 0; i < control.getNumChildComponents(); ++i)
            control.getChildComponent(i)->repaint();
    };
    const auto dimDials = [&dimControl](const auto& group, bool enabled)
    {
        for (auto* dial : group)
        {
            dimControl(dial->slider, enabled);
            dimControl(dial->label, enabled);
        }
    };
    dimDials(compressorDials, effectivePower(compPowerButton, "compEnabled", false));
    dimDials(compAdvancedDials, effectivePower(compPowerButton, "compEnabled", false));
    for (size_t i=0;i<detectorSlopeBoxes.size();++i) dimControl(detectorSlopeBoxes[i], i<2?effectivePower(compPowerButton,"compEnabled"):effectivePower(expPowerButton,"expEnabled"));
    dimDials(compCharacterDials, effectivePower(compPowerButton, "compEnabled", false));
    dimControl(compRmsButton, effectivePower(compPowerButton, "compEnabled", false));
    dimControl(compModeBox, effectivePower(compPowerButton, "compEnabled", false));
    dimControl(compAutoButton, effectivePower(compPowerButton, "compEnabled", false) && compModeBox.getSelectedId() != 2);
    dimControl(compAutoReleaseButton, effectivePower(compPowerButton, "compEnabled", false));
    dimControl(compExternalButton, effectivePower(compPowerButton, "compEnabled", false));
    const auto detectionCaption = compRmsButton.getToggleState() ? "RMS" : "PEAK";
    if (compRmsButton.getButtonText() != detectionCaption) compRmsButton.setButtonText(detectionCaption);
    const bool listenAvailable = !presetBrowserOpen && isShowing() && effectivePower(bypassButton, "bypass", true)
        && ((fxView == FxView::compressor && effectivePower(compPowerButton, "compEnabled", false))
            || (fxView == FxView::expander && effectivePower(expPowerButton, "expEnabled", false)));
    const bool deltaAvailable = !presetBrowserOpen && isShowing() && effectivePower(bypassButton, "bypass", true);
    const bool matchAvailable = deltaAvailable && fxView == FxView::limiter && effectivePower(limPowerButton, "limEnabled", false);
    auto requestedMonitor = processor.getSidechainAudition();
    const bool listening = requestedMonitor == dynamis::AuditionSource::compressor
        || requestedMonitor == dynamis::AuditionSource::expander;
    if ((listening && !listenAvailable) || (requestedMonitor == dynamis::AuditionSource::delta && !deltaAvailable)
        || (requestedMonitor == dynamis::AuditionSource::match && !matchAvailable))
    {
        processor.setSidechainAudition(dynamis::AuditionSource::off);
        requestedMonitor = dynamis::AuditionSource::off;
    }
    sidechainListenButton.setEnabled(listenAvailable);
    sidechainListenButton.setToggleState(listenAvailable && (requestedMonitor == dynamis::AuditionSource::compressor
        || requestedMonitor == dynamis::AuditionSource::expander), juce::dontSendNotification);
    limMatchButton.setEnabled(matchAvailable);
    limMatchButton.setToggleState(matchAvailable && requestedMonitor == dynamis::AuditionSource::match, juce::dontSendNotification);
    deltaButton.setEnabled(deltaAvailable);
    deltaButton.setToggleState(deltaAvailable && requestedMonitor == dynamis::AuditionSource::delta, juce::dontSendNotification);
    for (size_t i = 0; i < expanderDials.size(); ++i)
    {
        const bool lit = effectivePower(expPowerButton, "expEnabled", false) && (i != 1 || !expGateButton.getToggleState());
        dimControl(expanderDials[i]->slider, lit);
        dimControl(expanderDials[i]->label, lit);
    }
    dimControl(expGateButton, effectivePower(expPowerButton, "expEnabled", false));
    dimControl(expExternalButton, effectivePower(expPowerButton, "expEnabled", false));
    dimControl(expRmsButton, effectivePower(expPowerButton, "expEnabled", false));
    dimControl(expAutoReleaseButton, effectivePower(expPowerButton, "expEnabled", false));
    const bool kneeActive = effectivePower(expPowerButton, "expEnabled", false) && !expGateButton.getToggleState();
    dimControl(expKneeHeading, kneeActive);
    for (auto& radio : expKneeRadios) dimControl(radio, kneeActive);
    const auto expDetectionCaption = expRmsButton.getToggleState() ? "RMS" : "PEAK";
    if (expRmsButton.getButtonText() != expDetectionCaption) expRmsButton.setButtonText(expDetectionCaption);
    dimDials(expDetectorDials, effectivePower(expPowerButton, "expEnabled", false));
    dimDials(limiterDials, effectivePower(limPowerButton, "limEnabled", false));
    dimControl(*limThresholdCeilingLink,effectivePower(limPowerButton,"limEnabled"));
    dimControl(limAutoButton, effectivePower(limPowerButton, "limEnabled", false));
    const bool limOn = effectivePower(limPowerButton, "limEnabled", false);
    dimControl(limLookaheadHeading, limOn);
    dimControl(limOversamplingHeading, limOn);
    for (auto& radio : limLookaheadRadios) dimControl(radio, limOn);
    for (auto& radio : limOversamplingRadios) dimControl(radio, limOn);
    dimControl(limTruePeakButton, limOn);
    const auto* lookParameter = processor.parameters.getRawParameterValue("limLookahead");
    const bool transientActive = limOn && lookParameter != nullptr && lookParameter->load(std::memory_order_relaxed) >= 0.5f;
    dimControl(limiterDials[6]->slider, transientActive);
    dimControl(limiterDials[6]->label, transientActive);
    dimDials(mbCrossDials, effectivePower(mbPowerButton, "mbEnabled", false));
    dimDials(ottDials, effectivePower(mbPowerButton, "mbEnabled", false));
    dimDials(ottDials, effectivePower(mbPowerButton,"mbEnabled"));
    dimControl(mbSlopeBox, effectivePower(mbPowerButton, "mbEnabled", false));
    dimControl(mbHighSlopeBox, effectivePower(mbPowerButton, "mbEnabled", false));
    const bool anySolo = std::any_of(mbSoloButtons.begin(), mbSoloButtons.end(),
        [](const auto& button) { return button.getToggleState(); });
    for (size_t band = 0; band < dynamis::bandCount; ++band)
    {
        const bool mbOn = effectivePower(mbPowerButton, "mbEnabled", false);
        const bool soloed = mbSoloButtons[band].getToggleState();
        dimDials(mbBandDials[band], mbOn && (effectivePower(mbBandPowerButtons[band], dynamis::bandBypassIds[band], true) || soloed)
            && (!anySolo || soloed));
        const bool bandProcessing = mbOn && (effectivePower(mbBandPowerButtons[band], dynamis::bandBypassIds[band], true) || soloed) && (!anySolo || soloed);
        dimControl(mbMixDials[band]->slider, bandProcessing);
        dimControl(mbMixDials[band]->label, bandProcessing);
        dimControl(mbModeBoxes[band], bandProcessing);
        dimControl(mbLinkBoxes[band], bandProcessing);
        dimControl(mbRmsButtons[band], bandProcessing);
        dimControl(mbAutoReleaseButtons[band], bandProcessing);
        dimControl(mbBandPowerButtons[band], mbOn);
        dimControl(mbSoloButtons[band], mbOn);
    }
    if (!presetBrowserOpen && isShowing())
    {
        const bool graphActive = selectedFxDisplayActive();
        const bool displayChanged = graphWasActive != graphActive;
        graphWasActive = graphActive;
        if (fxView == FxView::multiband)
        {
            if (graphActive || displayChanged)
            {
                repaint(getLocalArea(&content, juce::Rectangle<int>(18, 62, 146, 90)));
                repaint(getLocalArea(&content, juce::Rectangle<int>(170, 62, 654, 21)));
            }
        }
        else
        {
            // Shared input/output meters continue, but a sleeping effect's
            // plot and reduction display do not need periodic repainting.
            const auto area = graphActive || displayChanged ? juce::Rectangle<int>(18, 62, 344, 170)
                : juce::Rectangle<int>(214, 62, 148, 170);
            repaint(getLocalArea(&content, area));
        }
    }
    processor.serviceComponentTheme();
    if (observedThemeRevision != processor.componentThemeRevision())
    {
        refreshComponentTheme();
        if (componentThemeEditor != nullptr) componentThemeEditor->refresh(true);
    }

    if (componentThemeEditor != nullptr)
        componentThemeEditor->setExternalDialogActive(presetChooserActive || presetOverwriteWindow != nullptr
            || presetDeleteWindow != nullptr || presetFolderNameWindow != nullptr
            || (sequencerPanel != nullptr && sequencerPanel->isSequenceChooserActive()));
    if (zoomReady && processor.getInstanceZoom() != juce::jlimit(75, 300, juce::roundToInt(100.0f * getWidth() / designWidth)))
        setZoomPercent(processor.getInstanceZoom());
    if (midiLearnOverlay != nullptr && midiLearnOverlay->isVisible()) midiLearnOverlay->refresh();
    const bool leftKeyDown = isShowing()
        && juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::leftKey);
    const bool rightKeyDown = isShowing()
        && juce::KeyPress::isKeyCurrentlyDown(juce::KeyPress::rightKey);
    if (leftKeyDown && ! previousPresetKeyDown)
        stepPreset(-1);
    if (rightKeyDown && ! nextPresetKeyDown)
        stepPreset(1);
    previousPresetKeyDown = leftKeyDown;
    nextPresetKeyDown = rightKeyDown;

    if (isShowing())
    {
        updateSequencerTargetHighlights();
        if (sequencerOpen && sequencerPanel != nullptr)
            sequencerPanel->timerTick();
        updateAnimatedParameterDisplays();
    }

    const auto processorPresetFile = processor.getCurrentPresetFile();
    if (processorPresetFile != currentPresetFile)
    {
        const auto root = DynamisAudioProcessor::getPresetsDirectory();
        const auto parent = processorPresetFile.getParentDirectory();
        if (processorPresetFile != juce::File()
            && (parent == root || parent.isAChildOf(root)))
        {
            currentPresetFile = processorPresetFile;
            selectedPresetFolder = parent;
        }
        else
            currentPresetFile = juce::File();
        if (presetBrowserOpen)
            rebuildPresetFolderTree();
        else
            updatePresetNavigationDisplay();
    }

    const int currentWidth = getWidth();
    if (currentWidth != observedEditorWidth)
    {
        observedEditorWidth = currentWidth;
        stableSettingsTicks = 0;
        settingsDirty = true;
    }
    else if (settingsDirty && ++stableSettingsTicks >= 5)
    {
        saveInterfaceSettings();
        stableSettingsTicks = 0;
        settingsDirty = false;
    }
}

void DynamisAudioProcessorEditor::saveInterfaceSettings() const
{
    const auto directory = DynamisAudioProcessor::getSettingsDirectory();
    if (! directory.isDirectory() && directory.createDirectory().failed())
        return;
    juce::String text;
    text << "; Dynamis interface settings\r\n"
         << "[GUI]\r\n"
         << "SequencerOpen=" << (sequencerOpen ? 1 : 0) << "\r\n"
         << "SequencerAnimate="
         << (sequencerPanel != nullptr && sequencerPanel->getAnimate()
                 ? 1 : 0)
         << "\r\n";
    directory.getChildFile("Settings.ini").replaceWithText(text);
}



