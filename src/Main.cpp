#include <juce_gui_basics/juce_gui_basics.h>
#include "MidiInput.h"
#include "MappingKeyboard.h"
#include "MidiTake.h"
#include "StyleFile.h"
#include "TimelineGrid.h"
#include "PianoRoll.h"
#include "DeviceRender.h"
#if KEYS_PLUGIN_HOSTING
#include "plugins/PluginRegistry.h"
#if KEYS_WEB_UI
#include "StyleInstrumentOwner.h"
#endif
#endif
#include <deque>
#if KEYS_BUILD_KEYSUI
#include "keysui/Workspace.h"
#endif
#if KEYS_WEB_UI
#include "WebTransport.h"
#include "Composition.h"
#include "project/ArrangerPartEdits.h"
#endif

namespace
{
constexpr std::size_t transportActionIndex = 7;

constexpr std::array actions {
    "INTRO", "MAIN_A", "MAIN_B", "MAIN_C", "FILL", "BREAK", "ENDING",
    "START_STOP", "TEMPO_UP", "TEMPO_DOWN"
};

constexpr std::array commands {
    LiveControls::intro, LiveControls::mainA, LiveControls::mainB, LiveControls::mainC,
    LiveControls::fill, LiveControls::breakBar, LiveControls::ending,
    LiveControls::startStop, LiveControls::tempoUp, LiveControls::tempoDown
};
constexpr std::array defaultShortcuts { 'I', '1', '2', '3', 'F', 'B', 'E', ' ', '=', '-' };

constexpr int normalizeShortcut(int code)
{
    return code >= 'a' && code <= 'z' ? code - 'a' + 'A' : code;
}

constexpr bool isShortcut(int code)
{
    return code >= ' ' && code <= '~';
}

juce::String shortcutSetting(std::size_t index)
{
    return "shortcut." + juce::String(actions[index]);
}

juce::PropertiesFile::Options settingsOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "MIDI Arranger";
    options.filenameSuffix = "settings";
    options.folderName = "MIDI Arranger";
    options.osxLibrarySubFolder = "Application Support";
    options.millisecondsBeforeSaving = -1;
    return options;
}

juce::String describe(const MidiEvent& event)
{
    const auto length = std::min(event.size, static_cast<int>(event.bytes.size()));
    const auto hex = juce::String::toHexString(event.bytes.data(), length, 1).toUpperCase();
    const int status = event.bytes[0];
    const auto channel = "  Ch " + juce::String((status & 15) + 1);
    juce::String name;
    switch (status & 0xf0)
    {
        case 0x80: name = "Note Off" + channel; break;
        case 0x90: name = (event.bytes[2] == 0 ? "Note Off" : "Note On") + channel; break;
        case 0xa0: name = "Poly Pressure" + channel; break;
        case 0xb0: name = "Control Change" + channel; break;
        case 0xc0: name = "Program Change" + channel; break;
        case 0xd0: name = "Channel Pressure" + channel; break;
        case 0xe0: name = "Pitch Bend" + channel; break;
        default:
            switch (status)
            {
                case 0xf0: name = "SysEx"; break;
                case 0xf8: name = "Clock"; break;
                case 0xfa: name = "Start"; break;
                case 0xfb: name = "Continue"; break;
                case 0xfc: name = "Stop"; break;
                case 0xfe: name = "Active Sensing"; break;
                default: name = "System"; break;
            }
            break;
    }

    return name + "    " + hex
        + (event.size > length ? " ... (" + juce::String(event.size) + " bytes)" : juce::String());
}

class StudioLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    StudioLookAndFeel()
    {
        setColour(juce::TextButton::buttonColourId, juce::Colour(0xff3a3b3e));
        setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff685648));
        setColour(juce::TextButton::textColourOffId, juce::Colour(0xffedeae7));
        setColour(juce::TextButton::textColourOnId, juce::Colours::white);
        setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff303134));
        setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff505154));
        setColour(juce::ComboBox::textColourId, juce::Colour(0xffedeae7));
        setColour(juce::ScrollBar::thumbColourId, juce::Colour(0xff777572));
    }

    void drawButtonBackground(juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                              bool over, bool down) override
    {
        auto fill = down ? colour.brighter(0.25f) : over ? colour.brighter(0.12f) : colour;
        if (!button.isEnabled())
            fill = fill.withAlpha(0.40f);
        const auto bounds = button.getLocalBounds().toFloat().reduced(0.5f);
        g.setColour(fill);
        g.fillRoundedRectangle(bounds, 2.0f);
        if (button.hasKeyboardFocus(true))
        {
            g.setColour(juce::Colour(0xffefb986));
            g.drawRoundedRectangle(bounds, 2.0f, 1.0f);
        }
    }
};

class MainView final : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit MainView(bool enhancedParts)
    {
#if !KEYS_WEB_UI || !KEYS_PLUGIN_HOSTING
        juce::ignoreUnused(enhancedParts);
#endif
        setLookAndFeel(&studioTheme);
        setWantsKeyboardFocus(true);
        for (std::size_t i = 0; i < actions.size(); ++i)
        {
            const auto key = normalizeShortcut(settings.getIntValue(shortcutSetting(i), defaultShortcuts[i]));
            if (isShortcut(key) && std::find(shortcuts.begin(), shortcuts.end(), key) == shortcuts.end())
                shortcuts[i] = key;
            action.addItem(actions[i], static_cast<int>(i) + 1);
            const auto stored = settings.getIntValue(actions[i], -1);
            if (stored >= 0 && MidiTrigger::valid(stored >> 8, stored & 0xff)
                && (stored >> 8 != MidiTrigger::transportStatus || i == transportActionIndex))
                bindings[i] = MidiTrigger { stored >> 8, stored & 0xff };
        }

        syncPlaybackBindings();
        title.setText("Keys", juce::dontSendNotification);
        title.setFont(juce::Font(juce::FontOptions(18.0f, juce::Font::bold)));
        inputLabel.setText("MIDI input", juce::dontSendNotification);
        inputLabel.setColour(juce::Label::textColourId, juce::Colour(0xffb6b2aa));
        learnLabel.setText("MIDI Learn", juce::dontSendNotification);
        learnLabel.attachToComponent(&action, false);
        mappingTitle.setText("Key mappings", juce::dontSendNotification);
        emptyMappings.setText("Learn an action to see its mapping here.", juce::dontSendNotification);
        shortcutLabel.setColour(juce::Label::textColourId, juce::Colour(0xffe8e5df));
        configureTimeline();
        monitorLabel.setText("Incoming MIDI", juce::dontSendNotification);
        device.setTitle("MIDI input");
        action.setTitle("Arranger action");
        showTiming.setButtonText("Show clock and sensing");
        monitor.setTitle("Incoming MIDI events");
        monitor.setRowHeight(25);
        monitor.setColour(juce::ListBox::backgroundColourId, juce::Colour(0xff27282a));
        for (auto* label : { &title, &inputLabel, &inputStatus, &learnLabel, &binding, &activity, &monitorLabel, &playback, &harmony, &mappingTitle, &emptyMappings, &beatLabel })
            label->setColour(juce::Label::textColourId, juce::Colour(0xffe8e5df));
        action.setSelectedId(1, juce::dontSendNotification);
        for (auto* component : std::array<juce::Component*, 34> {
                 &title, &inputLabel, &device, &inputStatus, &learnLabel, &action, &learn,
                 &remove, &binding, &activity, &monitorLabel, &clear, &monitor,
                 &transport, &introButton, &variationA, &variationB, &fillButton, &endingButton,
                 &playback, &harmony, &mappingTitle, &emptyMappings, &keyboard, &rangeButton,
                 &variationC, &breakButton, &tempoDown, &tempoUp, &beatLabel, &showTiming,
                 &shortcutLabel, &assignShortcut, &removeShortcut })
            addAndMakeVisible(component);

        const auto selectMapping = [this](std::size_t index)
        {
            action.setSelectedId(static_cast<int>(index) + 1, juce::dontSendNotification);
            capturingShortcut = false;
            cancelLearn();
            updateBinding();
        };
        keyboard.onSelect = selectMapping;
        for (std::size_t i = 0; i < mappingButtons.size(); ++i)
        {
            auto& button = mappingButtons[i];
            button.setColour(juce::TextButton::buttonColourId, mappingColour(i));
            button.setColour(juce::TextButton::textColourOffId, juce::Colour(0xff18212e));
            button.onClick = [selectMapping, i] { selectMapping(i); };
            addChildComponent(button);
        }
        refreshMappingView();

        for (std::size_t i = 0; i < playbackButtons.size(); ++i)
        {
            playbackButtons[i]->onClick = [this, i] { performAction(i); };
        }

        for (auto* button : { &tempoDown, &tempoUp })
        {
            button->setTriggeredOnMouseDown(true);
            button->setRepeatSpeed(350, 90);
        }

        assignShortcut.onClick = [this]
        {
            capturingShortcut = !capturingShortcut;
            cancelLearn();
            if (capturingShortcut)
                grabKeyboardFocus();
            updateBinding();
        };
        removeShortcut.onClick = [this]
        {
            capturingShortcut = false;
            shortcuts[actionIndex()] = 0;
            saveShortcuts();
        };

        rangeButton.onClick = [this]
        {
            capturingShortcut = false;
            if (capturingRange)
                capturingRange = false;
            else
            {
                timerCallback();
                capturingRange = true;
                capturedLow.reset();
            }
            cancelLearn();
            updateRangeView();
            updateBinding();
        };
        updateRangeView();

        device.onChange = [this] { selectDevice(); };
        action.onChange = [this]
        {
            capturingShortcut = false;
            cancelLearn();
            updateBinding();
        };
        learn.onClick = [this]
        {
            capturingShortcut = false;
            if (armed)
                cancelLearn();
            else
            {
                timerCallback();
                live.learning.store(1, std::memory_order_release);
                armed = actionIndex();
            }
            updateBinding();
        };
        remove.onClick = [this]
        {
            bindings[actionIndex()].reset();
            syncPlaybackBindings();
            cancelLearn();
            saveBindings();
            updateBinding();
        };
        clear.onClick = [this]
        {
            rows.clear();
            dropped = 0;
            monitor.updateContent();
            updateMonitorLabel();
        };

        for (auto* label : { &playback, &beatLabel, &harmony })
        {
            label->setFont(juce::Font(juce::FontOptions(12.0f)));
            label->setColour(juce::Label::textColourId, juce::Colour(0xffe7d4b1));
        }
        beatLabel.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        beatLabel.setJustificationType(juce::Justification::centred);
        tempoDown.setTitle("Decrease tempo");
        tempoUp.setTitle("Increase tempo");
        addAndMakeVisible(arrangeTab);
        addAndMakeVisible(midiTab);
        arrangeTab.onClick = [this]
        {
#if KEYS_WEB_UI
            if (webTransport != nullptr)
                return;
#endif
            showNativeWorkspace(true);
        };
        midiTab.onClick = [this] { showNativeWorkspace(false); };
#if KEYS_WEB_UI
        addAndMakeVisible(webToggle);
        webToggle.onClick = [this] { setWebTransportEnabled(webTransport == nullptr); };
#endif
        showWorkspace(true);

#if KEYS_WEB_UI
#if KEYS_PLUGIN_HOSTING
        if (enhancedParts)
        {
            styleInstruments = std::make_unique<keys::StyleInstrumentOwner>(deviceRender, arranger, live, style,
                [this](const auto& format, const auto& identifier) { return plugins().descriptionFor(format, identifier); });
            styleInstruments->setEnabled(true);
        }
        composition.setPluginLookup([this](const auto& format, const auto& identifier)
        {
            return plugins().descriptionFor(format, identifier);
        });
        composition.setEffectLookup([this](const auto& format, const auto& identifier)
        {
            return plugins().descriptionFor(format, identifier, false);
        });
        composition.setInstrumentCatalogue([this](bool scan)
        {
            auto& registry = plugins();
            if (scan)
                registry.startScan();
            return registry.status();
        });
#endif
        composition.setStyleAssignment([this](const auto& request, const auto* snapshot)
        {
            return assignmentRequest(request, snapshot);
        });
#endif
        refreshDevices();
        updateBinding();
        deviceChanges = juce::MidiDeviceListConnection::make([this] { refreshDevices(); });
        updatePlayback();
        setSize(1200, 750);
        updateRoll(true);
    }

    ~MainView() override
    {
        stopTimer();
#if KEYS_WEB_UI
        composition.stop();
        webTransport.reset();
#endif
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        styleInstruments.reset();
#endif
        deviceChanges = {};
        input.close();
        audio.removeAudioCallback(&deviceRender);
        audio.closeAudioDevice();
        monitor.setModel(nullptr);
        timelineViewport.onScroll = nullptr;
        pianoViewport.onScroll = nullptr;
        timelineViewport.setViewedComponent(nullptr);
        pianoViewport.setViewedComponent(nullptr);
        setLookAndFeel(nullptr);
    }

    void requestQuit(std::function<void()> cancelled = {})
    {
        if (quitting || styleChooser || styleDecisionPending)
        {
            if (cancelled)
                cancelled();
            return;
        }
        if (take)
        {
            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::InfoIcon,
                "Recording in progress", "Stop recording before closing Keys.", "OK", this);
            if (cancelled)
                cancelled();
            return;
        }
        quitting = true;
        confirmStyleChanges([this, cancelled = std::move(cancelled)](bool approved)
        {
            if (!approved)
            {
                quitting = false;
                if (cancelled)
                    cancelled();
                return;
            }
#if KEYS_WEB_UI
            composition.requestQuit(*this, [this, cancelled](bool close)
            {
                if (close)
                    juce::JUCEApplicationBase::quit();
                else
                {
                    quitting = false;
                    if (cancelled)
                        cancelled();
                }
            });
#else
            juce::JUCEApplicationBase::quit();
#endif
        });
    }

#if KEYS_BUILD_KEYSUI
    keys::Composition& midiProject() noexcept { return composition; }
    keys::ui::AudioTelemetry previewTelemetry() const noexcept
    {
        const auto config = deviceRender.configuration();
        return {audio.getCpuUsage(), config.rate, config.frames};
    }
#endif

    void paint(juce::Graphics& g) override
    {
        g.fillAll(juce::Colour(0xff292a2c));
        g.setColour(juce::Colour(0xff363638));
        g.fillRect(getLocalBounds().removeFromTop(44));
        g.setColour(juce::Colour(0xff535257));
        g.drawHorizontalLine(43, 0.0f, static_cast<float>(getWidth()));
#if KEYS_WEB_UI
        if (webTransport != nullptr)
            return;
#endif
        g.setColour(juce::Colour(0xff1d2120));
        g.fillRoundedRectangle(transportDisplay.toFloat(), 3.0f);
        g.setColour(juce::Colour(0xff555b54));
        g.drawRoundedRectangle(transportDisplay.toFloat().reduced(0.5f), 3.0f, 1.0f);
        for (auto* label : { &beatLabel, &harmony })
            g.drawVerticalLine(label == &beatLabel ? label->getRight() : label->getX() - 3,
                               static_cast<float>(transportDisplay.getY() + 5),
                               static_cast<float>(transportDisplay.getBottom() - 5));
        if (!arranging)
            return;

        for (const auto& panel : { trackSidebar, inspectorBounds, editorHeader })
        {
            if (!panel.isEmpty())
            {
                g.setColour(juce::Colour(0xff333436));
                g.fillRect(panel);
                g.setColour(juce::Colour(0xff525255));
                g.drawRect(panel);
            }
        }
        g.setFont(11.0f);
        g.setColour(juce::Colour(0xffd3cfca));
        g.drawText("Tracks", trackSidebar.withHeight(timelineGrid.trackTop()).reduced(9, 0),
                   juce::Justification::centredLeft);
        for (int track = 0; track < trackCount; ++track)
        {
            const int y = trackSidebar.getY() + timelineGrid.trackTop() + track * TimelineGrid::laneHeight;
            g.setColour(juce::Colour(0xff555558));
            g.drawHorizontalLine(y, static_cast<float>(trackSidebar.getX()), static_cast<float>(trackSidebar.getRight()));
            const auto colour = juce::Colour(studio::trackColours[static_cast<std::size_t>(track)]);
            g.setColour(colour);
            const int x = trackSidebar.getX() + 9;
            g.fillRect(x - 4, y + 8, 2, 46);
            if (track == drumsTrack)
            {
                for (int i = 0; i < 4; ++i)
                    g.fillRect(x + 3 + (i % 2) * 5, y + 16 + (i / 2) * 5, 3, 3);
            }
            else
            {
                g.fillEllipse(static_cast<float>(x + 4), static_cast<float>(y + 21), 9, 6);
                g.drawVerticalLine(x + 12, static_cast<float>(y + 13), static_cast<float>(y + 25));
            }
            g.setColour(juce::Colour(0xffb7b2ab));
            g.drawText(track == drumsTrack ? "Built-in kit" : "Built-in bass",
                       x + 19, y + 32, trackSidebar.getWidth() - 33, 16, juce::Justification::centredLeft);
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced(8, 5);
        auto toolbar = area.removeFromTop(38);
        title.setBounds(toolbar.removeFromLeft(58));
        arrangeTab.setBounds(toolbar.removeFromLeft(66).reduced(1, 6));
        midiTab.setBounds(toolbar.removeFromLeft(82).reduced(1, 6));
        toolbar.removeFromLeft(8);
#if KEYS_WEB_UI
        webToggle.setBounds(toolbar.removeFromRight(108).reduced(1, 6));
        toolbar.removeFromRight(5);
#endif
        auto midi = toolbar.removeFromRight(206).reduced(1, 6);
        inputLabel.setBounds(midi.removeFromLeft(65));
        device.setBounds(midi);
#if KEYS_WEB_UI
        if (webTransport != nullptr)
        {
            webTransport->setBounds(getLocalBounds().withTrimmedTop(44));
            return;
        }
#endif
        if (arranging)
            recordButton.setBounds(toolbar.removeFromLeft(34).reduced(2, 6));
        transport.setBounds(toolbar.removeFromLeft(36).reduced(2, 6));
        toolbar.removeFromLeft(5);

        auto tempo = toolbar.removeFromRight(64).reduced(0, 6);
        tempoUp.setBounds(tempo.removeFromRight(30));
        tempoDown.setBounds(tempo.removeFromLeft(30));
        toolbar.removeFromRight(5);
        transportDisplay = toolbar.reduced(0, 3);
        auto lcd = transportDisplay.reduced(5, 2);
        beatLabel.setBounds(lcd.removeFromLeft(57));
        harmony.setBounds(lcd.removeFromRight(std::min(180, lcd.getWidth() * 2 / 5)).withTrimmedLeft(6));
        playback.setBounds(lcd.withTrimmedLeft(6));

        area.removeFromTop(6);
        auto sections = area.removeFromTop(30);
        for (auto* button : { &introButton, &variationA, &variationB, &variationC, &fillButton, &breakButton, &endingButton })
            button->setBounds(sections.removeFromLeft(80).reduced(2, 3));
        if (arranging)
            inputStatus.setBounds(sections.removeFromRight(150));
        area.removeFromTop(4);

        if (arranging)
            layoutStudio(area);
        else
            layoutMidi(area);
    }

#if KEYS_WEB_UI
    void setWebTransportEnabled(bool enabled)
    {
        if (enabled == (webTransport != nullptr))
            return;
        resetPressedShortcuts();
        if (enabled)
        {
            capturingShortcut = false;
            capturingRange = false;
            cancelLearn();
            updateRangeView();
            updateBinding();
            webTransport = std::make_unique<keys::WebTransport>(
                [this](const auto& request, auto& browser) { return handleWebRequest(request, browser); });
            for (auto* component : getChildren())
            {
                if (component == &title || component == &arrangeTab || component == &midiTab
                    || component == &inputLabel || component == &device || component == &webToggle
                    || !component->isVisible())
                    continue;
                hiddenForWeb.emplace_back(component);
                component->setVisible(false);
            }
            arrangeTab.setToggleState(true, juce::dontSendNotification);
            midiTab.setToggleState(false, juce::dontSendNotification);
            webToggle.setButtonText("Native UI");
            addAndMakeVisible(*webTransport);
            resized();
            webTransport->open();
        }
        else
        {
            composition.stop();
            webTransport.reset();
            for (const auto& component : hiddenForWeb)
                if (component != nullptr)
                    component->setVisible(true);
            hiddenForWeb.clear();
            webToggle.setButtonText("React UI");
            showWorkspace(arranging);
            updatePlayback();
            grabKeyboardFocus();
        }
        repaint();
    }
#endif

    void resetPressedShortcuts() noexcept { pressed.fill(ShortcutPress::up); }

    bool keyPressed(const juce::KeyPress& key) override
    {
        for (auto* focused = getCurrentlyFocusedComponent(); focused != nullptr;
             focused = focused->getParentComponent())
            if (dynamic_cast<juce::TextEditor*>(focused) != nullptr)
                return false;

        const auto code = normalizeShortcut(key.getKeyCode());
        if (capturingShortcut && code == juce::KeyPress::escapeKey)
        {
            capturingShortcut = false;
            updateBinding();
            return true;
        }
        if (!isShortcut(code) || key.getModifiers().isAnyModifierKeyDown() || armed || capturingRange)
            return false;

        const auto slot = std::find(shortcuts.begin(), shortcuts.end(), code);
        const bool mapped = slot != shortcuts.end();
        auto& down = pressed[static_cast<std::size_t>(code)];
        if (down != ShortcutPress::up)
        {
            if (down == ShortcutPress::repeatingTempo && mapped && !capturingShortcut
                && isTempoCommand(commands[static_cast<std::size_t>(slot - shortcuts.begin())]))
                performAction(static_cast<std::size_t>(slot - shortcuts.begin()));
            return capturingShortcut || mapped;
        }
        down = ShortcutPress::down;

        if (capturingShortcut)
        {
            if (mapped)
                *slot = 0;
            shortcuts[actionIndex()] = code;
            capturingShortcut = false;
            saveShortcuts();
            return true;
        }
        if (!mapped)
            return false;

        const auto index = static_cast<std::size_t>(slot - shortcuts.begin());
        bool available = playbackButtons[index]->isEnabled();
#if KEYS_WEB_UI
        if (webTransport != nullptr)
            available = webActionAvailable(index);
#endif
        if (available)
        {
            if (isTempoCommand(commands[index]))
                down = ShortcutPress::repeatingTempo;
            performAction(index);
        }
        return true;
    }

    bool keyStateChanged(bool isKeyDown) override
    {
        if (!isKeyDown)
            for (std::size_t i = 0; i < pressed.size(); ++i)
                if (pressed[i] != ShortcutPress::up && !juce::KeyPress::isKeyCurrentlyDown(static_cast<int>(i)))
                    pressed[i] = ShortcutPress::up;
        return false;
    }

private:
    void showNativeWorkspace(bool arrangement)
    {
#if KEYS_WEB_UI
        setWebTransportEnabled(false);
#endif
        showWorkspace(arrangement);
    }

#if KEYS_WEB_UI
    keys::TransportSnapshot webState() const
    {
        const bool playing = live.isPlaying();
        const bool recording = take.has_value();
        const int tick = playing || recording ? arranger.timelineTick() : -1;
        const auto queued = live.queuedSection();
        return { playing, recording, recording && arranger.isCountingIn(), live.bpm(),
                 tick >= 0 ? tick / StyleTimeline::ticksPerBar + 1 : 0,
                 playing || recording ? arranger.currentBeat() : 0,
                 playing ? arranger.activeSection() : -1, live.requested.load(std::memory_order_relaxed),
                 playing && queued != 0 ? queued : -1, audioError, shortcuts };
    }

    keys::EditorSnapshot webEditorState() const
    {
        return { barSelection.first + 1, barSelection.last + 1, recordTrack.getSelectedId() - 1,
                 targetSection.getSelectedId() - 1, styleDirty, activeId.isNotEmpty(), styleName,
                 recordStatus.getText(), webFileStatus };
    }

    juce::var webArrangementRequest(const juce::var& request, const juce::String& type,
                                    keys::WebTransport& browser)
    {
        if (type == "getArrangement")
        {
            auto reply = keys::transportResult(true, {}, browser.arrangement(webStyle()));
            reply.getDynamicObject()->setProperty("editor", browser.initialEditor(webEditorState()));
            return reply;
        }

        if (type == "record")
        {
            if (!take && (live.isPlaying() || activeId.isEmpty() || capturingRange))
                return keys::transportResult(false, "Stop playback and select a MIDI input before recording");
            recordButton.onClick();
            return keys::transportResult(true);
        }
        if (take)
            return keys::transportResult(false, "Stop recording before changing the arrangement");

        if (type == "selectRange")
        {
            const auto first = request.getProperty("first", {});
            const auto last = request.getProperty("last", {});
            if (!first.isInt() || !last.isInt() || static_cast<int>(first) < 1
                || static_cast<int>(last) < static_cast<int>(first)
                || static_cast<int>(last) > static_cast<int>(style.bars.size()))
                return keys::transportResult(false, "Invalid bar range");
            selectBars({ static_cast<int>(first) - 1, static_cast<int>(last) - 1 });
        }
        else if (type == "armTrack")
        {
            const auto track = request.getProperty("track", {});
            if (!track.isInt() || !juce::isPositiveAndBelow(static_cast<int>(track), trackCount))
                return keys::transportResult(false, "Unknown MIDI track");
            trackArm[static_cast<std::size_t>(static_cast<int>(track))].onClick();
        }
        else if (type == "selectSection")
        {
            const auto value = request.getProperty("section", {}).toString();
            const auto found = std::find_if(sectionIds.begin(), sectionIds.end(), [&](auto id) { return value == id; });
            if (found == sectionIds.end())
                return keys::transportResult(false, "Unknown arranger section");
            targetSection.setSelectedId(static_cast<int>(found - sectionIds.begin()) + 1, juce::dontSendNotification);
            const auto showRange = request.getProperty("showRange", false);
            if (showRange.isBool() && static_cast<bool>(showRange))
                selectBars(style.assignments[static_cast<std::size_t>(found - sectionIds.begin())]);
            else
                updateTimelineStatus();
        }
        else if (type == "assignRange")
            assignBars.onClick();
        else if (type == "addBar")
        {
            if (live.isPlaying() || style.bars.size() >= StyleTimeline::maxBars)
                return keys::transportResult(false, "Cannot add a bar during playback or beyond the style limit");
            addBarButton.onClick();
        }
        else if (type == "openStyle" || type == "saveStyle" || type == "saveStyleAs")
        {
            if (type == "openStyle" && live.isPlaying())
                return keys::transportResult(false, "Stop playback before opening a style");
            webFileStatus.clear();
            chooseStyleFile(type != "openStyle", type == "saveStyleAs");
        }
        else
            return keys::transportResult(false, "Unknown arranger request");

        browser.publishEditor(webEditorState());
        return keys::transportResult(true);
    }

    bool webActionAvailable(std::size_t index) const
    {
        if (take)
            return index == transportActionIndex;
        if (commands[index] == LiveControls::fill || commands[index] == LiveControls::breakBar
            || commands[index] == LiveControls::ending)
            return live.isPlaying() && arranger.activeSection() != endingSection;
        return true;
    }

#if KEYS_PLUGIN_HOSTING
    keys::plugins::PluginRegistry& plugins()
    {
        if (!pluginRegistry)
        {
            const auto helper = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                .getParentDirectory().getSiblingFile("Helpers").getChildFile("KeysPluginScanner");
            const auto cache = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                .getChildFile("Keys").getChildFile("PluginCatalog-v1.json");
            pluginRegistry = std::make_unique<keys::plugins::PluginRegistry>(helper, cache);
        }
        return *pluginRegistry;
    }
#endif

    juce::var handleWebRequest(const juce::var& request, keys::WebTransport& browser)
    {
        if (&browser != webTransport.get())
            return keys::transportResult(false, "React view is inactive");
        const auto type = request.getProperty("type", {}).toString();
        if (type == "plugins")
        {
#if KEYS_PLUGIN_HOSTING
            const auto action = request["action"].toString();
            if (!request["version"].isInt() || static_cast<int>(request["version"]) != keys::plugins::protocolVersion
                || (action != "status" && action != "scan"))
                return keys::transportResult(false, "Invalid plugin browser request");
            auto& registry = plugins();
            if (action == "scan")
                registry.startScan();
            return registry.status();
#else
            return keys::transportResult(false, "Plugin discovery is unavailable in this build");
#endif
        }
        if (type == "composition")
            return composition.request(request);
        if (quitting || styleDecisionPending || styleChooser)
            return keys::transportResult(false, "Finish the current file dialog first");
        if (type == "arrangerParts")
            return partRequest(request);
        if (type == "getState")
            return keys::transportResult(true, {}, browser.initial(webState()));

        if (type != "command" && type != "shortcut")
            return webArrangementRequest(request, type, browser);

        std::size_t index = commands.size();
        if (type == "command")
        {
            const auto command = request.getProperty("command", {});
            if (command.isString())
                for (std::size_t i = 0; i < keys::commandIds.size(); ++i)
                    if (command.toString() == keys::commandIds[i])
                    {
                        index = i;
                        break;
                    }
        }
        else if (type == "shortcut")
        {
            const auto value = request.getProperty("keyCode", {});
            const auto repeat = request.getProperty("repeat", {});
            const auto code = normalizeShortcut(static_cast<int>(value));
            if (!value.isInt() || !repeat.isBool() || !isShortcut(code))
                return keys::transportResult(false, "Invalid shortcut");
            const auto found = std::find(shortcuts.begin(), shortcuts.end(), code);
            if (found == shortcuts.end() || armed || capturingRange || capturingShortcut)
                return keys::transportResult(true);
            index = static_cast<std::size_t>(found - shortcuts.begin());
            if (static_cast<bool>(repeat) && !isTempoCommand(commands[index]))
                return keys::transportResult(true);
        }

        if (index == commands.size())
            return keys::transportResult(false, "Unknown transport request");
        if (webActionAvailable(index))
            performAction(index);
        return keys::transportResult(true);
    }
#endif

    void showWorkspace(bool arrangement)
    {
        arranging = arrangement;
        arrangeTab.setToggleState(arranging, juce::dontSendNotification);
        midiTab.setToggleState(!arranging, juce::dontSendNotification);

        for (auto* component : std::array<juce::Component*, 17> {
                 &timelineTitle, &timelineStatus, &timelineViewport, &openStyleButton, &saveStyleButton, &saveStyleAsButton,
                 &firstBar, &lastBar, &targetSection, &assignBars, &recordButton, &recordStatus, &addBarButton,
                 &trackHeaders[0], &trackHeaders[1], &drumKeyGuide, &selectionLabel })
            component->setVisible(arranging);
        drumKeyGuide.setVisible(arranging && recordTrack.getSelectedId() == drumsTrack + 1);
        for (auto* component : std::array<juce::Component*, 6> {
                 &inspectorButton, &editorButton, &zoomOut, &zoomIn, &trackArm[0], &trackArm[1] })
            component->setVisible(arranging);
        for (auto* component : std::array<juce::Component*, 3> { &inspectorTrack, &inspectorInstrument, &sectionLabel })
            component->setVisible(arranging && inspectorOpen);
        for (auto* component : std::array<juce::Component*, 4> { &pianoTitle, &pianoViewport, &pianoKeys, &pianoRuler })
            component->setVisible(arranging && editorOpen);

        for (auto* component : std::array<juce::Component*, 17> {
                 &learnLabel, &action, &learn, &remove, &binding, &assignShortcut, &removeShortcut,
                 &shortcutLabel, &activity, &mappingTitle, &rangeButton, &keyboard, &monitorLabel, &monitor,
                 &showTiming, &clear, &midiSetupTitle })
            component->setVisible(!arranging);
        for (std::size_t i = 0; i < mappingButtons.size(); ++i)
            mappingButtons[i].setVisible(!arranging && bindings[i].has_value());
        emptyMappings.setVisible(!arranging && std::none_of(bindings.begin(), bindings.end(),
                                                            [](const auto& item) { return item.has_value(); }));
        resized();
        repaint();
    }

    void layoutStudio(juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop(28);
        inspectorButton.setToggleState(inspectorOpen, juce::dontSendNotification);
        editorButton.setToggleState(editorOpen, juce::dontSendNotification);
        inspectorButton.setBounds(top.removeFromLeft(78).reduced(1, 2));
        editorButton.setBounds(top.removeFromLeft(88).reduced(1, 2));
        zoomIn.setBounds(top.removeFromRight(31).reduced(1, 2));
        zoomOut.setBounds(top.removeFromRight(31).reduced(1, 2));
        addBarButton.setBounds(top.removeFromRight(61).reduced(1, 2));
        saveStyleAsButton.setBounds(top.removeFromRight(100).reduced(1, 2));
        saveStyleButton.setBounds(top.removeFromRight(78).reduced(1, 2));
        openStyleButton.setBounds(top.removeFromRight(78).reduced(1, 2));
        timelineTitle.setBounds(top.withTrimmedLeft(6));
        area.removeFromTop(3);

        auto footer = area.removeFromBottom(26);
        recordStatus.setBounds(footer.removeFromLeft(192));
        drumKeyGuide.setBounds(footer);
        if (!inspectorOpen)
        {
            auto strip = area.removeFromBottom(30);
            selectionLabel.setBounds(strip.removeFromLeft(70));
            firstBar.setBounds(strip.removeFromLeft(76).reduced(1, 3));
            lastBar.setBounds(strip.removeFromLeft(76).reduced(1, 3));
            targetSection.setBounds(strip.removeFromLeft(92).reduced(1, 3));
            assignBars.setBounds(strip.removeFromLeft(85).reduced(1, 3));
            timelineStatus.setBounds(strip.withTrimmedLeft(4));
            inspectorBounds = {};
        }
        else
        {
            inspectorBounds = area.removeFromLeft(180);
            area.removeFromLeft(4);
            auto inside = inspectorBounds.reduced(9);
            inspectorTrack.setBounds(inside.removeFromTop(27));
            inspectorInstrument.setBounds(inside.removeFromTop(20));
            inside.removeFromTop(15);
            selectionLabel.setBounds(inside.removeFromTop(21));
            auto bounds = inside.removeFromTop(27);
            firstBar.setBounds(bounds.removeFromLeft(bounds.getWidth() / 2).reduced(1));
            lastBar.setBounds(bounds.reduced(1));
            inside.removeFromTop(9);
            sectionLabel.setBounds(inside.removeFromTop(21));
            targetSection.setBounds(inside.removeFromTop(26).reduced(1));
            timelineStatus.setBounds(inside.removeFromTop(23));
            assignBars.setBounds(inside.removeFromTop(27).reduced(1));
        }

        if (editorOpen)
        {
            auto editor = area.removeFromBottom(std::clamp(area.getHeight() * 2 / 5, 134, 280));
            area.removeFromBottom(4);
            editorHeader = editor.removeFromTop(23);
            auto label = editorHeader;
            pianoTitle.setBounds(label);
            auto ruler = editor.removeFromTop(19);
            ruler.removeFromLeft(trackHeaderWidth);
            pianoRuler.setBounds(ruler.withTrimmedRight(scrollbarSize));
            auto keys = editor.removeFromLeft(trackHeaderWidth);
            pianoKeys.setBounds(keys.withTrimmedBottom(scrollbarSize));
            pianoViewport.setBounds(editor);
        }
        else
            editorHeader = {};

        trackSidebar = area.removeFromLeft(trackHeaderWidth);
        timelineViewport.setBounds(area.withTrimmedRight(scrollbarSize));
        resizeTimelineGrid();
        for (int track = 0; track < trackCount; ++track)
        {
            const int y = trackSidebar.getY() + timelineGrid.trackTop() + track * TimelineGrid::laneHeight;
            const auto idx = static_cast<std::size_t>(track);
            trackHeaders[idx].setBounds(trackSidebar.getX() + 23, y + 9, trackHeaderWidth - 53, 22);
            trackArm[idx].setBounds(trackSidebar.getRight() - 27, y + 9, 20, 22);
        }
    }

    void layoutMidi(juce::Rectangle<int> area)
    {
        auto heading = area.removeFromTop(38);
        inputStatus.setBounds(heading.removeFromRight(220));
        midiSetupTitle.setBounds(heading);
        area.removeFromTop(19);
        auto controls = area.removeFromTop(32);
        action.setBounds(controls.removeFromLeft(145));
        controls.removeFromLeft(8);
        learn.setBounds(controls.removeFromLeft(110));
        controls.removeFromLeft(8);
        remove.setBounds(controls.removeFromLeft(74));
        binding.setBounds(controls.withTrimmedLeft(9));
        area.removeFromTop(6);
        auto shortcutRow = area.removeFromTop(28);
        assignShortcut.setBounds(shortcutRow.removeFromLeft(145));
        shortcutRow.removeFromLeft(8);
        removeShortcut.setBounds(shortcutRow.removeFromLeft(112));
        shortcutLabel.setBounds(shortcutRow.withTrimmedLeft(8));
        activity.setBounds(area.removeFromTop(24));

        auto mappingHeader = area.removeFromTop(28);
        rangeButton.setBounds(mappingHeader.removeFromRight(110).withTrimmedBottom(3));
        mappingTitle.setBounds(mappingHeader);
        keyboard.setBounds(area.removeFromTop(64));
        area.removeFromTop(5);
        if (emptyMappings.isVisible())
            emptyMappings.setBounds(area.removeFromTop(23));
        else
        {
            juce::Rectangle<int> row;
            int column = 0;
            for (auto& button : mappingButtons)
            {
                if (!button.isVisible())
                    continue;
                if (column == 0)
                    row = area.removeFromTop(25).withTrimmedBottom(4);
                const auto width = row.getWidth() / (2 - column);
                button.setBounds(row.removeFromLeft(width).withTrimmedRight(column == 0 ? 7 : 0));
                column = (column + 1) % 2;
            }
        }
        area.removeFromTop(6);
        auto monitorHeader = area.removeFromTop(29);
        clear.setBounds(monitorHeader.removeFromRight(76));
        showTiming.setBounds(monitorHeader.removeFromRight(184).withTrimmedRight(8));
        monitorLabel.setBounds(monitorHeader);
        area.removeFromTop(5);
        monitor.setBounds(area);
    }

    void updateTrackHeaders()
    {
        const auto selected = recordTrack.getSelectedId() - 1;
        for (int track = 0; track < trackCount; ++track)
        {
            const auto idx = static_cast<std::size_t>(track);
            trackHeaders[idx].setToggleState(track == selected, juce::dontSendNotification);
            trackArm[idx].setToggleState(track == selected, juce::dontSendNotification);
        }
        inspectorTrack.setText(selected == drumsTrack ? "Drums" : "Bass", juce::dontSendNotification);
        inspectorInstrument.setText(selected == drumsTrack ? "Built-in kit" : "Built-in monophonic bass",
                                    juce::dontSendNotification);
        drumKeyGuide.setVisible(arranging && selected == drumsTrack);
        updateRoll(true);
    }

    void updateRoll(bool centre)
    {
        const int track = recordTrack.getSelectedId() == bassTrack + 1 ? bassTrack : drumsTrack;
        pianoRoll.showTrack(track, barSelection);
        const int start = barSelection.first * StyleTimeline::ticksPerBar;
        const int end = (barSelection.last + 1) * StyleTimeline::ticksPerBar;
        const bool hasNotes = std::any_of(style.notes.begin(), style.notes.end(), [&](const auto& note)
        {
            return note.track == track && note.tick < end && note.tick + note.length > start;
        });
        pianoTitle.setText(juce::String("Piano Roll  |  ") + (track == drumsTrack ? "Drums" : "Bass")
                           + "  |  Bars " + juce::String(barSelection.first + 1) + "-" + juce::String(barSelection.last + 1)
                           + (hasNotes ? "  |  Read-only" : "  |  No recorded notes in range"),
                           juce::dontSendNotification);
        if (centre && editorOpen)
            pianoViewport.setViewPosition(timelineViewport.getViewPositionX(),
                studio::Scale::pitchY(pianoRoll.centrePitch()) - pianoViewport.getHeight() / 2);
    }

    void configureEditor()
    {
        for (auto* label : { &inspectorTrack, &inspectorInstrument, &sectionLabel, &pianoTitle })
        {
            label->setColour(juce::Label::textColourId, juce::Colour(0xffd9d3cb));
            addAndMakeVisible(label);
        }
        inspectorTrack.setFont(juce::Font(juce::FontOptions(15.0f, juce::Font::bold)));
        sectionLabel.setText("Arranger section", juce::dontSendNotification);
        selectionLabel.setText("Bar range", juce::dontSendNotification);
        for (auto* component : std::array<juce::Component*, 9> {
                 &inspectorButton, &editorButton, &zoomIn, &zoomOut, &pianoViewport, &pianoKeys, &pianoRuler,
                 &trackArm[0], &trackArm[1] })
            addAndMakeVisible(component);
        pianoViewport.setViewedComponent(&pianoRoll, false);
        pianoViewport.setScrollBarsShown(true, true);
        pianoViewport.setScrollBarThickness(scrollbarSize);
        timelineViewport.setScrollBarThickness(scrollbarSize);

        timelineViewport.onScroll = [this](juce::Rectangle<int> bounds)
        {
            if (editorOpen && !synchronizingScroll)
            {
                const juce::ScopedValueSetter<bool> guard(synchronizingScroll, true);
                pianoViewport.setViewPosition(bounds.getX(), pianoViewport.getViewPositionY());
                pianoRuler.setScale(timelineGrid.getWidth(), bounds.getX());
            }
        };
        pianoViewport.onScroll = [this](juce::Rectangle<int> bounds)
        {
            pianoKeys.setScrollY(bounds.getY());
            pianoRuler.setScale(timelineGrid.getWidth(), bounds.getX());
            if (!synchronizingScroll && editorOpen)
            {
                const juce::ScopedValueSetter<bool> guard(synchronizingScroll, true);
                timelineViewport.setViewPosition(bounds.getX(), 0);
            }
        };
        inspectorButton.onClick = [this] { inspectorOpen = !inspectorOpen; showWorkspace(true); };
        editorButton.onClick = [this]
        {
            editorOpen = !editorOpen;
            showWorkspace(true);
            updateRoll(true);
        };
        zoomOut.onClick = [this] { changeZoom(-22); };
        zoomIn.onClick = [this] { changeZoom(22); };
        recordButton.setTitle("Record MIDI");
        transport.setTitle("Play / Stop");
    }

    void changeZoom(int amount)
    {
        const int oldWidth = timelineGrid.getWidth();
        const int oldX = timelineViewport.getViewPositionX();
        zoom = juce::jlimit(66, 260, zoom + amount);
        resizeTimelineGrid();
        timelineViewport.setViewPosition(oldWidth > 0 ? oldX * timelineGrid.getWidth() / oldWidth : 0, 0);
    }

    void configureTimeline()
    {
        for (auto* label : { &timelineTitle, &timelineStatus, &recordStatus, &drumKeyGuide })
            label->setColour(juce::Label::textColourId, juce::Colour(0xffe8e5df));
        for (auto* component : std::array<juce::Component*, 15> {
                 &timelineTitle, &timelineStatus, &timelineViewport, &openStyleButton, &saveStyleButton, &saveStyleAsButton,
                 &firstBar, &lastBar, &targetSection, &assignBars, &recordTrack, &recordButton, &recordStatus, &addBarButton, &drumKeyGuide })
            addAndMakeVisible(component);

        timelineViewport.setViewedComponent(&timelineGrid, false);
        timelineViewport.setScrollBarsShown(false, true);
        timelineViewport.setScrollBarThickness(12);
        firstBar.setTitle("First bar");
        lastBar.setTitle("Last bar");
        targetSection.setTitle("Section to assign");
        for (int i = 0; i < sectionCount; ++i)
            targetSection.addItem(sectionNames[static_cast<std::size_t>(i)], i + 1);
        targetSection.setSelectedId(mainASection + 1, juce::dontSendNotification);
        targetSection.onChange = [this] { updateTimelineStatus(); };
        timelineGrid.onSelection = [this](BarRange range) { selectBars(range); };
        timelineGrid.onSection = [this](int section)
        {
            targetSection.setSelectedId(section + 1, juce::dontSendNotification);
            selectBars(style.assignments[static_cast<std::size_t>(section)]);
        };
        firstBar.onChange = [this]
        {
            const int first = firstBar.getSelectedId() - 1;
            selectBars({ first, std::max(first, barSelection.last) });
        };
        lastBar.onChange = [this]
        {
            const int last = lastBar.getSelectedId() - 1;
            selectBars({ std::min(last, barSelection.first), last });
        };

        assignBars.onClick = [this]
        {
            if (quitting || styleDecisionPending || styleChooser)
                return;
            const auto index = static_cast<std::size_t>(targetSection.getSelectedId() - 1);
            style.assignments[index] = barSelection;
            arranger.setRange(index, barSelection);
            styleModified();
            timelineGrid.refresh();
            resized();
            updateTimelineStatus();
            publishWebArrangement();
        };
        openStyleButton.onClick = [this] { chooseStyleFile(false); };
        saveStyleButton.onClick = [this] { chooseStyleFile(true); };
        saveStyleAsButton.onClick = [this] { chooseStyleFile(true, true); };
        recordTrack.addItem("Drums", drumsTrack + 1);
        recordTrack.addItem("Bass", bassTrack + 1);
        recordTrack.setSelectedId(drumsTrack + 1, juce::dontSendNotification);
        recordTrack.setTitle("Track to record");
        recordTrack.setVisible(false);
        const auto noteLabel = [](int pitch)
        {
            return midiNoteName(pitch) + " (" + juce::String(pitch) + ")";
        };
        drumKeyGuide.setText("Kick " + noteLabel(kickNotes[0]) + " / " + noteLabel(kickNotes[1])
                             + "   |   Snare " + noteLabel(snareNotes[0]) + " / " + noteLabel(snareNotes[1])
                             + "   |   Hi-hat " + noteLabel(standardHatNote) + " or any other key",
                             juce::dontSendNotification);
        selectionLabel.setText("Bar range", juce::dontSendNotification);
        selectionLabel.setColour(juce::Label::textColourId, juce::Colour(0xffb6b2aa));
        midiSetupTitle.setText("MIDI Setup", juce::dontSendNotification);
        midiSetupTitle.setFont(juce::Font(juce::FontOptions(20.0f, juce::Font::bold)));
        midiSetupTitle.setColour(juce::Label::textColourId, juce::Colour(0xffedf2fa));
        for (auto* label : { &midiSetupTitle, &selectionLabel })
            addAndMakeVisible(label);
        timelineTitle.setFont(juce::Font(juce::FontOptions(16.0f, juce::Font::bold)));
        recordButton.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff963c55));
        for (int track = 0; track < trackCount; ++track)
        {
            auto& button = trackHeaders[static_cast<std::size_t>(track)];
            button.setButtonText(track == drumsTrack ? "Drums" : "Bass");
            button.setTitle(track == drumsTrack ? "Select drums track" : "Select bass track");
            button.setColour(juce::TextButton::buttonColourId, juce::Colour(0xff3d3e40));
            button.setColour(juce::TextButton::buttonOnColourId,
                             juce::Colour(studio::trackColours[static_cast<std::size_t>(track)]).overlaidWith(
                                 juce::Colour(0xff363637).withAlpha(0.68f)));
            button.onClick = [this, track]
            {
                recordTrack.setSelectedId(track + 1, juce::dontSendNotification);
                updateTrackHeaders();
            };
            auto& arm = trackArm[static_cast<std::size_t>(track)];
            arm.setButtonText("R");
            arm.setTitle(track == drumsTrack ? "Arm drums" : "Arm bass");
            arm.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffa14e43));
            arm.onClick = button.onClick;
            addAndMakeVisible(button);
        }
        configureEditor();
        updateTrackHeaders();
        recordButton.onClick = [this]
        {
            if (take)
                stopRecording();
            else
                startRecording();
        };
        addBarButton.onClick = [this]
        {
            if (quitting || styleDecisionPending || styleChooser || take || live.isPlaying()
                || style.bars.size() >= StyleTimeline::maxBars)
                return;
            style.bars.push_back({ 0, 0, 0, 0 });
            replaceEngineStyle();
            styleModified();
            populateBarSelectors();
            const auto last = static_cast<int>(style.bars.size()) - 1;
            selectBars({ last, last });
            timelineViewport.setViewPosition(timelineGrid.getWidth(), 0);
            publishWebArrangement();
            updatePlayback();
        };
        populateBarSelectors();
    }

    void resizeTimelineGrid()
    {
        const auto width = std::max(static_cast<int>(style.bars.size()) * zoom, timelineViewport.getWidth());
        const bool scrolling = width > timelineViewport.getWidth();
        const auto height = timelineViewport.getHeight() - (scrolling ? scrollbarSize : 0);
        timelineGrid.setSize(width, std::max(height, timelineGrid.trackTop() + trackCount * TimelineGrid::laneHeight));
        pianoRoll.setSize(width, PianoRoll::noteHeight);
        pianoRuler.setScale(width, timelineViewport.getViewPositionX());
    }

    void populateBarSelectors()
    {
        for (auto* selector : { &firstBar, &lastBar })
        {
            selector->clear(juce::dontSendNotification);
            for (int i = 1; i <= static_cast<int>(style.bars.size()); ++i)
                selector->addItem(juce::String(selector == &firstBar ? "From " : "To ") + juce::String(i), i);
        }
        timelineGrid.refresh();
        selectBars(style.assignments[static_cast<std::size_t>(targetSection.getSelectedId() - 1)]);
        resized();
        resizeTimelineGrid();
        timelineViewport.setViewPosition(0, 0);
    }

    void selectBars(BarRange range)
    {
        if (take)
            return;
        barSelection = range;
        firstBar.setSelectedId(range.first + 1, juce::dontSendNotification);
        lastBar.setSelectedId(range.last + 1, juce::dontSendNotification);
        timelineGrid.showSelection(range);
        updateRoll(true);
        updateTimelineStatus();
    }

    void updateTimelineStatus()
    {
        timelineTitle.setText("Style timeline  |  " + styleName + (styleDirty ? " *" : ""), juce::dontSendNotification);
        const auto section = targetSection.getSelectedId() - 1;
        timelineGrid.showAssignedSection(section);
        const auto assigned = style.assignments[static_cast<std::size_t>(section)];
        timelineStatus.setText("Assigned: " + juce::String(assigned.first + 1) + "-"
                                   + juce::String(assigned.last + 1),
                               juce::dontSendNotification);
    }

    void publishWebArrangement()
    {
#if KEYS_WEB_UI
        if (webTransport != nullptr)
            webTransport->emitEventIfBrowserIsVisible(keys::arrangementEvent,
                webTransport->arrangement(webStyle()));
#endif
    }

    void showStyleError(const juce::String& error)
    {
        timelineStatus.setText(error, juce::dontSendNotification);
#if KEYS_WEB_UI
        webFileStatus = error;
        if (webTransport != nullptr)
            webTransport->publishEditor(webEditorState());
#endif
    }

    using StyleCompletion = std::function<void(bool)>;

    void styleModified()
    {
        styleDirty = true;
        ++styleGeneration;
#if KEYS_WEB_UI
        assignmentHistory.reset();
#endif
    }

    void confirmStyleChanges(StyleCompletion completion)
    {
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments && styleInstruments->edited())
            styleDirty = true;
#endif
        if (!styleDirty)
        {
            completion(true);
            return;
        }
        styleDecisionPending = true;
        juce::AlertWindow::showYesNoCancelBox(juce::MessageBoxIconType::WarningIcon,
            "Save changes to Live Arranger style?", "Save Style keeps the arranger patterns in a separate file.",
            "Save Style", "Discard", "Cancel", this, juce::ModalCallbackFunction::create(
            [safe = juce::Component::SafePointer<MainView>(this), completion = std::move(completion)](int button)
            {
                if (!safe)
                    return;
                if (button == 1)
                {
                    safe->saveStyle(false, [safe, completion](bool saved)
                    {
                        if (!safe)
                            return;
                        safe->styleDecisionPending = false;
                        if (!saved && safe->styleSaveError.isNotEmpty())
                            juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                                "Could not save style", safe->styleSaveError, "OK", safe.getComponent());
                        completion(saved);
                    });
                    return;
                }
                safe->styleDecisionPending = false;
                completion(button == 2);
            }));
    }

    void chooseStyleFile(bool saving, bool saveAs = false)
    {
        if (styleChooser || styleDecisionPending || quitting || take)
            return;
        if (saving)
        {
            saveStyle(saveAs, [](bool) {});
            return;
        }
        if (live.isPlaying())
        {
            showStyleError("Stop playback before opening a style");
            return;
        }
        confirmStyleChanges([this](bool approved)
        {
            if (approved)
                launchStyleChooser(false, [this](const juce::File& file)
                {
                    if (file != juce::File{})
                        useStyleFile(file, false);
                });
        });
    }

    void saveStyle(bool saveAs, StyleCompletion completion)
    {
        styleSaveError.clear();
        if (!saveAs && styleFile != juce::File{})
        {
            completion(useStyleFile(styleFile, true));
            return;
        }
        launchStyleChooser(true, [this, completion = std::move(completion)](const juce::File& file)
        {
            completion(file != juce::File{} && useStyleFile(file, true));
        });
    }

    void launchStyleChooser(bool saving, std::function<void(const juce::File&)> completion)
    {
        styleChooser = std::make_unique<juce::FileChooser>(saving ? "Save style" : "Open style",
                                                           styleFile, "*.keysstyle");
        const auto flags = juce::FileBrowserComponent::canSelectFiles
            | (saving ? juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting
                      : juce::FileBrowserComponent::openMode);
        styleChooser->launchAsync(flags,
            [safe = juce::Component::SafePointer<MainView>(this), completion = std::move(completion)](const auto& chooser)
            {
                if (!safe)
                    return;
                const auto file = chooser.getResult();
                auto completedChooser = std::move(safe->styleChooser);
                completion(file);
            });
    }

    bool useStyleFile(juce::File file, bool saving)
    {
        if (take)
        {
            styleSaveError = "Stop recording before changing style files";
            showStyleError(styleSaveError);
            return false;
        }
        if (saving)
        {
            if (file.getFileExtension().isEmpty())
            {
                file = file.withFileExtension(".keysstyle");
                if (file.exists())
                {
                    styleSaveError = "Choose the existing .keysstyle file explicitly to overwrite it";
                    showStyleError(styleSaveError);
                    return false;
                }
            }
            if (!file.hasFileExtension("keysstyle"))
            {
                styleSaveError = "Use a .keysstyle file for Live Arranger";
                showStyleError(styleSaveError);
                return false;
            }
            auto candidate = style;
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
            if (styleInstruments)
            {
                try
                {
                    if (const auto captured = styleInstruments->capture(candidate); captured.failed())
                    {
                        styleSaveError = captured.getErrorMessage();
                        showStyleError(styleSaveError);
                        return false;
                    }
                }
                catch (...)
                {
                    styleSaveError = "Could not capture arranger instrument state";
                    showStyleError(styleSaveError);
                    return false;
                }
            }
#endif
            if (const auto saved = keys::style::saveStyle(file, candidate); saved.failed())
            {
                styleSaveError = saved.getErrorMessage();
                showStyleError(styleSaveError);
                return false;
            }
            style.parts = std::move(candidate.parts);
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
            if (styleInstruments)
                styleInstruments->markSaved();
#endif
        }
        else
        {
            auto parsed = keys::style::loadStyle(file);
            if (!parsed)
            {
                showStyleError("Invalid style file");
                return false;
            }
            if (!installStyle(*parsed))
            {
                showStyleError("Stop playback before opening a style");
                return false;
            }
            styleModified();
#if KEYS_WEB_UI
            ++styleEpoch;
#endif
            populateBarSelectors();
            publishWebArrangement();
        }
        styleFile = file;
        styleName = file.getFileNameWithoutExtension();
        styleDirty = false;
        updateTimelineStatus();
#if KEYS_WEB_UI
        webFileStatus.clear();
        if (webTransport != nullptr)
            webTransport->publishEditor(webEditorState());
#endif
        if (!saving && style.parts.enhanced())
        {
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
            if (styleInstruments && styleInstruments->enabled())
            {
                showStyleError("Preparing enhanced parts. Wait or select legacy-only playback.");
                updatePlayback();
            }
            else
#endif
                showStyleError("Enhanced parts are preserved. Legacy Drums and Bass playback is active.");
        }
        return true;
    }

    bool installStyle(StyleTimeline& next, bool retainParts = false, PartId replaced = {})
    {
        auto prepared = Arranger::prepareTimeline(next);
        if (take || !live.beginStyleEdit())
            return false;
        if (audioReady)
            deviceRender.setArranger(nullptr);
        arranger.swapTimeline(prepared);
        std::swap(style, next);
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments)
            styleInstruments->refresh(retainParts ? &next : nullptr, replaced);
#endif
        if (audioReady)
            deviceRender.setArranger(arrangerEndpoint());
        live.endStyleEdit();
        return true;
    }

#if KEYS_WEB_UI
    static constexpr std::array sectionIds { "MAIN_A", "MAIN_B", "INTRO", "FILL", "ENDING", "MAIN_C", "BREAK" };

    static juce::String partInstrumentName(const StylePart& part)
    {
        return part.instrument == PartInstrument::hosted ? juce::String(part.pluginName) + " · " + juce::String(part.format)
            : part.instrument == PartInstrument::drums ? "Built-in Drums" : "Built-in Bass";
    }

    juce::var webStyle() const
    {
        auto result = encodeLegacyStyle(style);
        juce::Array<juce::var> parts;
        juce::var legacyIds(new juce::DynamicObject);
        for (unsigned section = 0; section < sectionCount; ++section)
        {
            juce::Array<juce::var> ids;
            for (unsigned lane = 0; lane < trackCount; ++lane)
                ids.add(static_cast<int>(keys::style::Parts::legacyId(section, lane)));
            legacyIds.getDynamicObject()->setProperty(sectionIds[section], std::move(ids));
            for (const auto& part : style.parts.sections[section])
            {
                juce::var row(new juce::DynamicObject);
                auto* fields = row.getDynamicObject();
                const auto id = static_cast<std::uint32_t>(part.id);
                fields->setProperty("id", juce::int64(id));
                fields->setProperty("section", sectionIds[section]);
                fields->setProperty("name", juce::String(part.name));
                fields->setProperty("instrument", partInstrumentName(part));
                fields->setProperty("length", juce::int64(part.length));
                fields->setProperty("repeat", part.repeat);
                parts.add(std::move(row));
            }
        }
        result.getDynamicObject()->setProperty("parts", std::move(parts));
        result.getDynamicObject()->setProperty("legacyIds", std::move(legacyIds));
        result.getDynamicObject()->setProperty("styleEpoch", styleEpoch);
        return result;
    }

    juce::Array<juce::var> partRows(unsigned section) const
    {
        juce::Array<juce::var> rows;
        const auto& entries = style.parts.sections[section];
        const auto add = [&](PartId id, const StylePart* part, int lane)
        {
            const auto mix = part ? part->mixer : style.parts.legacyMix[section][lane].value_or(StylePartMixer{});
            auto row = juce::var(new juce::DynamicObject);
            auto* object = row.getDynamicObject();
            object->setProperty("id", juce::int64(static_cast<std::uint32_t>(id)));
            object->setProperty("name", part ? juce::String(part->name) : lane == drumsTrack ? "Drums" : "Bass");
            object->setProperty("instrument", part ? partInstrumentName(*part) : lane == drumsTrack ? "Built-in Drums" : "Built-in Bass");
            if (lane >= 0)
                object->setProperty("legacyLane", lane);
            object->setProperty("hosted", part && part->instrument == PartInstrument::hosted);
            object->setProperty("removable", part != nullptr);
            object->setProperty("gain", mix.gain);
            object->setProperty("pan", mix.pan);
            object->setProperty("mute", mix.mute);
            object->setProperty("solo", mix.solo);
            object->setProperty("repeat", part && part->repeat);
            object->setProperty("chordFollow", part && part->chordFollow);
            object->setProperty("sourceRoot", part ? part->sourceRoot : 0);
            rows.add(std::move(row));
        };
        for (unsigned lane = 0; lane < trackCount; ++lane)
        {
            const auto id = keys::style::Parts::legacyId(section, lane);
            const auto found = std::find_if(entries.begin(), entries.end(), [id](const auto& part) { return part.id == id; });
            add(id, found == entries.end() ? nullptr : &*found, lane);
        }
        for (const auto& part : entries)
            if (static_cast<unsigned>(part.id) > keys::style::Parts::reserved)
                add(part.id, &part, -1);
        return rows;
    }

    juce::var partRequest(const juce::var& request)
    {
        const auto operation = request["action"].toString();
        const auto section = int(request["section"]);
        const auto failure = [](const juce::String& error) { return keys::transportResult(false, error); };
        if (!request["section"].isInt() || section < 0 || section >= sectionCount)
            return failure("Choose a valid section");
        const auto status = [&]
        {
            juce::var value(new juce::DynamicObject);
#if KEYS_PLUGIN_HOSTING
            if (styleInstruments) value = styleInstruments->status();
            value.getDynamicObject()->setProperty("capable", styleInstruments != nullptr);
#endif
            auto* object = value.getDynamicObject();
            object->setProperty("styleGeneration", styleGeneration);
            object->setProperty("styleEpoch", styleEpoch);
            object->setProperty("rows", partRows(section));
            object->setProperty("canUndo", assignmentHistory.has_value() && assignmentApplied);
            object->setProperty("canRedo", assignmentHistory.has_value() && !assignmentApplied);
            return keys::transportResult(true, {}, value);
        };
        if (operation == "status")
            return status();

        const auto generation = request["styleGeneration"];
        if (!(generation.isInt() || generation.isInt64()) || juce::int64(generation) != styleGeneration)
            return failure("The style changed. Refresh the part inspector.");
        const auto raw = request["id"];
        const auto id = juce::int64(raw);
        const auto target = PartId{static_cast<std::uint32_t>(id)};
        auto& entries = style.parts.sections[section];
        const auto found = std::find_if(entries.begin(), entries.end(), [target](const auto& part) { return part.id == target; });
        const int lane = id > 0 && id <= keys::style::Parts::reserved && (id - 1) / trackCount == section
            ? int((id - 1) % trackCount) : -1;
        const bool validTarget = (raw.isInt() || raw.isInt64()) && id > 0
            && id <= std::numeric_limits<std::uint32_t>::max() && (lane >= 0 || found != entries.end());

#if KEYS_PLUGIN_HOSTING
        if (operation == "editor" || operation == "enable" || operation == "legacy" || operation == "retry")
        {
            if (!styleInstruments)
                return failure("Launch Keys with --arranger-parts to enable hosted playback");
            if (operation == "editor")
            {
                if (!validTarget || found == entries.end())
                    return failure("That instrument is no longer in this section");
                const auto opened = styleInstruments->editor(target);
                if (opened.failed()) return failure(opened.getErrorMessage());
                styleDirty = true;
                return status();
            }
            if (take || !live.beginStyleEdit())
                return failure("Stop Live Arranger first");
            auto result = juce::Result::ok();
            if (operation == "retry")
                result = validTarget ? styleInstruments->retry(target) : juce::Result::fail("Choose an instrument");
            else
                styleInstruments->setEnabled(operation != "legacy");
            live.endStyleEdit();
            if (result.failed()) return failure(result.getErrorMessage());
            updatePlayback();
            return status();
        }
#endif
        if (operation == "undo" || operation == "redo")
        {
            auto command = juce::var(new juce::DynamicObject);
            command.getDynamicObject()->setProperty("action", operation == "undo" ? "styleAssignmentUndo" : "styleAssignmentRedo");
            command.getDynamicObject()->setProperty("generation", generation);
            const auto result = assignmentRequest(command, nullptr);
            return bool(result["ok"]) ? status() : result;
        }
        if (!validTarget)
            return failure("That part is no longer in this section");
        if (operation == "mix")
        {
            if (take) return failure("Stop recording before changing the part mix");
            const auto field = request["field"].toString();
            const auto value = request["value"];
            auto settings = found != entries.end() ? found->mixer
                : style.parts.legacyMix[section][lane].value_or(StylePartMixer{});
            if (field == "gain" && (value.isDouble() || value.isInt())) settings.gain = double(value);
            else if (field == "pan" && (value.isDouble() || value.isInt())) settings.pan = double(value);
            else if (field == "mute" && value.isBool()) settings.mute = bool(value);
            else if (field == "solo" && value.isBool()) settings.solo = bool(value);
            else return failure("Invalid mixer control");
            if (!keys::style::validMixer(settings)) return failure("Invalid mixer value");
            if (found != entries.end()) found->mixer = settings;
            else style.parts.legacyMix[section][lane] = settings;
#if KEYS_PLUGIN_HOSTING
            if (styleInstruments) styleInstruments->setMix(section, target, settings);
#endif
            styleModified();
            updatePlayback();
            return status();
        }
        if (take || live.isPlaying())
            return failure("Stop Live Arranger before changing parts");
        const bool removing = operation == "remove" || operation == "restore";
        if (removing && section != targetSection.getSelectedId() - 1)
            return failure("The selected arranger section changed. Select the part again.");
        auto candidate = style;
        if (removing)
        {
            keys::project::ArrangerPartEdits edits(candidate);
            using Removal = keys::project::ArrangerPartEdits::Removal;
            const auto action = operation == "restore" ? Removal::legacyOverride : Removal::addedPart;
            const auto result = edits.remove(static_cast<Section>(section), target, action);
            if (result.failed()) return failure(result.getErrorMessage());
        }
        else if (operation == "policy" && found != entries.end())
        {
            const auto field = request["field"].toString();
            const auto value = request["value"];
            auto& part = candidate.parts.sections[section][static_cast<std::size_t>(found - entries.begin())];
            if (field == "repeat" && value.isBool()) part.repeat = bool(value);
            else if (field == "chordFollow" && value.isBool()) part.chordFollow = bool(value);
            else if (field == "sourceRoot" && value.isInt() && int(value) >= 0 && int(value) <= 11)
                part.sourceRoot = int(value);
            else return failure("Invalid playback policy");
        }
        else return failure("Unknown part action");
        if (const auto result = installPartChange(std::move(candidate), removing ? target : PartId{}); result.failed())
            return failure(result.getErrorMessage());
        return status();
    }

    void publishPartChange()
    {
        styleDirty = true;
        ++styleGeneration;
        publishWebArrangement();
        updatePlayback();
    }

    juce::Result installPartChange(StyleTimeline candidate, PartId replaced = {})
    {
#if KEYS_PLUGIN_HOSTING
        if (styleInstruments)
        {
            auto previous = style;
            if (const auto captured = styleInstruments->capture(previous); captured.failed())
                return captured;
            // The edit candidate already carries replacements. Update only unchanged slots.
            for (unsigned section = 0; section < sectionCount; ++section)
                for (auto& part : candidate.parts.sections[section])
                {
                    if (part.id == replaced || part.instrument != PartInstrument::hosted)
                        continue;
                    const auto& prior = previous.parts.sections[section];
                    const auto found = std::find_if(prior.begin(), prior.end(), [&](const auto& old)
                    {
                        return old.id == part.id && old.format == part.format && old.identifier == part.identifier;
                    });
                    if (found == prior.end()) continue;
                    std::erase_if(candidate.parts.states, [&](const auto& entry) { return entry.id == part.id; });
                    part.state = found->state;
                    if (part.state != PartId{})
                        if (const auto bytes = std::find_if(previous.parts.states.begin(), previous.parts.states.end(),
                                [&](const auto& entry) { return entry.id == part.state; });
                            bytes != previous.parts.states.end())
                            candidate.parts.states.push_back(*bytes);
                }
            style.parts = std::move(previous.parts);
        }
#endif
        if (const auto valid = keys::style::validateParts(candidate.parts); valid.failed())
            return valid;
        if (!installStyle(candidate, true, replaced))
            return juce::Result::fail("Stop Live Arranger before changing parts");
        assignmentHistory = std::move(candidate);
        assignmentApplied = true;
        publishPartChange();
        return juce::Result::ok();
    }

    juce::var assignmentRequest(const juce::var& request, const keys::project::PartSnapshot* snapshot)
    {
        const auto reply = [&](const juce::String& error, const juce::String& message = {}, int section = -1)
        {
            auto result = keys::transportResult(error.isEmpty(), error);
            auto* state = result.getDynamicObject();
            state->setProperty("generation", styleGeneration);
            state->setProperty("style", styleName);
            state->setProperty("canUndo", assignmentHistory.has_value() && assignmentApplied);
            state->setProperty("canRedo", assignmentHistory.has_value() && !assignmentApplied);
            state->setProperty("message", message);
            if (section >= 0)
            {
                const auto range = style.assignments[section];
                state->setProperty("first", range.first + 1);
                state->setProperty("last", range.last + 1);
                state->setProperty("sectionTicks", (range.last - range.first + 1) * StyleTimeline::ticksPerBar);
                state->setProperty("parts", partRows(section));
                if (snapshot)
                {
                    const auto& part = snapshot->part;
                    state->setProperty("clipTicks", juce::int64(part.length));
                    state->setProperty("instrument", part.instrument == PartInstrument::hosted
                        ? juce::String(part.pluginName) + " · " + juce::String(part.format)
                        : part.instrument == PartInstrument::drums ? "Built-in Drums" : "Built-in Bass");
                    state->setProperty("compatibility", part.instrument != PartInstrument::hosted ? "Built-in instrument"
                        : part.bypass ? "Instrument is bypassed"
#if KEYS_PLUGIN_HOSTING
                        : plugins().descriptionFor(juce::String(part.format), juce::String(part.identifier)).isEmpty()
                            ? "Plugin is missing from the catalogue. Its preset will be preserved."
#endif
                            : "Independent plugin instance. Compatibility is checked when loaded.");
                }
            }
            return result;
        };
        const auto action = request["action"].toString();
        if (action == "styleAssignmentStatus")
            return reply({});
        if (quitting || styleChooser || styleDecisionPending || take || live.isPlaying())
            return reply("Stop Live Arranger playback and recording before changing parts");
        const auto generation = request["generation"];
        const bool current = (generation.isInt() || generation.isInt64()) && juce::int64(generation) == styleGeneration;
        if (action == "styleAssignmentUndo" || action == "styleAssignmentRedo")
        {
            if (!current || !assignmentHistory || assignmentApplied != (action == "styleAssignmentUndo"))
                return reply("There is no matching part edit to restore");
            const auto highWater = std::max(style.parts.highWater, assignmentHistory->parts.highWater);
            assignmentHistory->parts.highWater = highWater;
#if KEYS_PLUGIN_HOSTING
            if (styleInstruments)
            {
                auto current = style;
                if (const auto captured = styleInstruments->capture(current); captured.failed())
                    return reply(captured.getErrorMessage());
                style.parts = std::move(current.parts);
            }
#endif
            if (!installStyle(*assignmentHistory, true))
                return reply("Stop Live Arranger and try again");
            assignmentHistory->parts.highWater = highWater;
            assignmentApplied = !assignmentApplied;
            publishPartChange();
            return reply({}, "Part edit restored. Save Style to keep this change.");
        }

        const auto section = int(request["section"]);
        if (!request["section"].isInt() || section < 0 || section >= sectionCount || !snapshot)
            return reply("Select a valid arranger section and MIDI clip");
        if (action == "styleAssignmentInspect")
            return reply({}, {}, section);
        const auto target = request["replacePart"];
        const auto id = juce::int64(target);
        if (!current || (!target.isVoid() && (!(target.isInt() || target.isInt64()) || id <= 0
            || id > std::numeric_limits<std::uint32_t>::max() || !request["confirmed"].isBool()
            || !bool(request["confirmed"]))))
            return reply("Inspect the destination again and confirm any replacement");
        auto candidate = style;
        keys::project::ArrangerPartEdits edits(candidate);
        if (const auto result = edits.assign(static_cast<Section>(section), *snapshot, PartId{static_cast<std::uint32_t>(id)}); result.failed())
            return reply(result.getErrorMessage());
        if (const auto result = installPartChange(std::move(candidate), PartId{static_cast<std::uint32_t>(id)}); result.failed())
            return reply(result.getErrorMessage());
        return reply({}, "Assigned to " + juce::String(sectionNames[section]) + ". Save Style to keep this change.");
    }
#endif

    void replaceEngineStyle()
    {
        auto prepared = Arranger::prepareTimeline(style);
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments)
            styleInstruments->detach();
#endif
        if (audioReady)
            deviceRender.setArranger(nullptr);
        arranger.swapTimeline(prepared);
        if (audioReady)
            deviceRender.setArranger(arrangerEndpoint());
    }

    void startRecording()
    {
        if (quitting || styleDecisionPending || styleChooser || activeId.isEmpty() || live.isPlaying() || take || capturingRange)
            return;
        timerCallback();
        cancelLearn();
        capturingShortcut = false;
        live.learning.store(1, std::memory_order_release);
        if (!ensureAudio())
        {
            live.learning.store(0, std::memory_order_release);
            updatePlayback();
            return;
        }

        const int track = recordTrack.getSelectedId() - 1;
        recordingRange = barSelection;
        take.emplace(recordingRange, track, live.bpm());
        recordOverflow = false;
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments)
            styleInstruments->detach();
#endif
        deviceRender.setArranger(nullptr);
        arranger.prepareRecording(recordingRange, track);
        live.recording.store(1, std::memory_order_release);
        deviceRender.setArranger(arrangerEndpoint());
        updateRangeView();
        recordStatus.setText("Count-in", juce::dontSendNotification);
        updateBinding();
        updatePlayback();
    }

    void stopRecording()
    {
        const double stopped = juce::Time::getMillisecondCounterHiRes();
        timerCallback();
        if (take)
            finishRecording(stopped);
    }

    void finishRecording(double stopped)
    {
        const double epoch = arranger.recordingEpoch();
        const int last = (recordingRange.last + 1) * StyleTimeline::ticksPerBar;
        const int stopTick = arranger.recordingEnded() ? last : take->tickAt(stopped, epoch);
        live.recording.store(0, std::memory_order_release);

        if (!recordOverflow && epoch > 0 && take->apply(style, stopTick))
        {
            replaceEngineStyle();
            styleModified();
            updateTimelineStatus();
            updateRoll(true);
            publishWebArrangement();
            recordStatus.setText("Take recorded", juce::dontSendNotification);
        }
        else
            recordStatus.setText(recordOverflow ? "MIDI overflow. Take discarded."
                                                 : stopped < epoch || epoch == 0 ? "Count-in cancelled"
                                                                                : "No take saved",
                                 juce::dontSendNotification);

        take.reset();
        updateRangeView();
        cancelLearn();
        updateBinding();
        updatePlayback();
    }

    void cancelLearn()
    {
        armed.reset();
        live.learning.store(capturingRange || take ? 1 : 0, std::memory_order_release);
    }

    void syncPlaybackBindings()
    {
        for (std::size_t i = 0; i < commands.size(); ++i)
            live.setBinding(commands[i], bindings[i]);
    }

    static bool isTempoCommand(LiveControls::Command command)
    {
        return command == LiveControls::tempoUp || command == LiveControls::tempoDown;
    }

    void performAction(std::size_t index)
    {
        if (take)
        {
            if (index == transportActionIndex)
                stopRecording();
            return;
        }
        live.command(commands[index]);
        updatePlayback();
    }

    static juce::String shortcutName(int code)
    {
        return code == ' ' ? juce::String("Space")
                           : juce::String::charToString(static_cast<juce::juce_wchar>(code));
    }

    void saveShortcuts()
    {
        for (std::size_t i = 0; i < shortcuts.size(); ++i)
            settings.setValue(shortcutSetting(i), shortcuts[i]);
        if (!settings.saveIfNeeded())
            activity.setText("Could not save laptop shortcuts", juce::dontSendNotification);
        updateBinding();
        updatePlayback();
    }

    juce::AudioIODeviceCallback* arrangerEndpoint() noexcept
    {
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments)
            return styleInstruments->endpoint();
#endif
        return &arranger;
    }

    bool ensureAudio()
    {
        if (audioReady)
            return deviceRender.sampleRate() > 0;

        audioError = audio.initialiseWithDefaultDevices(0, 2);
        if (audioError.isNotEmpty() || audio.getCurrentAudioDevice() == nullptr)
        {
            if (audioError.isEmpty())
                audioError = "No audio output available";
            return false;
        }
        deviceRender.setArranger(arrangerEndpoint());
        audio.addAudioCallback(&deviceRender);
        audioReady = true;
        const bool valid = deviceRender.sampleRate() > 0;
        if (!valid)
            audioError = "Unsupported audio device configuration";
        return valid;
    }

    void updatePlayback()
    {
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
        if (styleInstruments && styleInstruments->enabled())
        {
            if (!take && !quitting && !live.isPlaying())
                ensureAudio();
            styleInstruments->service();
            const auto status = styleInstruments->status();
            const auto pending = static_cast<int>(status["pending"]);
            int unavailable = 0;
            const auto* parts = status["parts"].getArray();
            for (const auto& part : *parts)
                if (part["state"].toString() == "unavailable" || part["state"].toString() == "failed" || part["state"].toString() == "incompatible")
                    ++unavailable;
            const auto label = pending > 0 ? juce::String(pending) + " parts pending · wait or select legacy-only playback"
                : !static_cast<bool>(status["attached"]) ? juce::String("Enhanced playback unavailable · select legacy-only playback")
                : unavailable ? juce::String(unavailable) + " unavailable or failed parts"
                              : juce::String("Enhanced arranger parts ready");
            if (style.parts.enhanced() && label != partStatus)
            {
                partStatus = label;
                showStyleError(label);
            }
        }
#endif
        if (live.isPlaying() && !ensureAudio())
            live.stop();

        const bool playing = live.isPlaying();
        const bool recording = take.has_value();
        updatePlaybackTimer(playing, recording);
#if KEYS_WEB_UI
        if (webTransport != nullptr)
        {
            webTransport->publish(webState());
            webTransport->publishEditor(webEditorState());
            return;
        }
#endif
        openStyleButton.setEnabled(!playing && !recording);
        saveStyleButton.setEnabled(!recording);
        saveStyleAsButton.setEnabled(!recording);
        addBarButton.setEnabled(!playing && !recording && style.bars.size() < StyleTimeline::maxBars);
        recordTrack.setEnabled(!recording);
        recordButton.setEnabled(recording || (!playing && activeId.isNotEmpty() && !capturingRange));
        recordButton.setButtonText(juce::String::fromUTF8(recording ? "■" : "●"));
        recordButton.setTooltip(recording ? "Stop recording" : "Record MIDI");
        assignBars.setEnabled(!recording);
        firstBar.setEnabled(!recording);
        lastBar.setEnabled(!recording);
        for (auto& button : trackHeaders)
            button.setEnabled(!recording);
        for (auto& button : trackArm)
            button.setEnabled(!recording);
        const int timelineTick = playing || recording ? arranger.timelineTick() : -1;
        timelineGrid.showPlayhead(timelineTick);
        if (editorOpen)
            pianoRoll.showPlayhead(timelineTick);
        const auto selected = live.requested.load(std::memory_order_relaxed);
        const auto active = arranger.activeSection();
        const auto queued = live.queuedSection();
        const auto sectionName = [](int section) { return sectionNames[static_cast<std::size_t>(section)]; };
        constexpr std::array buttonNames { "Intro", "Main A", "Main B", "Main C", "Fill", "Break",
                                           "Ending", "Play", "BPM +", "BPM -" };
        for (std::size_t i = 0; i < playbackButtons.size(); ++i)
        {
            juce::String text = i == transportActionIndex && (playing || recording) ? "Stop" : buttonNames[i];
            if (shortcuts[i] != 0)
                text += " [" + shortcutName(shortcuts[i]) + "]";
            if (i == transportActionIndex)
            {
                playbackButtons[i]->setButtonText(juce::String::fromUTF8(playing || recording ? "■" : "▶"));
                playbackButtons[i]->setTooltip(text);
            }
            else if (i == 8 || i == 9)
            {
                playbackButtons[i]->setButtonText(i == 8 ? "+" : "-");
                playbackButtons[i]->setTooltip(text);
            }
            else
            {
                playbackButtons[i]->setButtonText(text);
                const auto section = i == 0 ? introSection : i == 1 ? mainASection : i == 2 ? mainBSection
                    : i == 3 ? mainCSection : i == 4 ? fillSection : i == 5 ? breakSection : i == 6 ? endingSection : -1;
                const bool effective = playing && section >= 0 && section == active;
                const auto next = queued != 0 ? queued : selected;
                const bool pending = playing && section >= 0 && section == next && section != active;
                playbackButtons[i]->setColour(juce::TextButton::buttonColourId,
                    juce::Colour(effective ? 0xff477063 : pending ? 0xff896a4b : 0xff3a3b3e));
            }
            playbackButtons[i]->setEnabled(!recording || i == transportActionIndex);
        }
        fillButton.setEnabled(!recording && playing && active != endingSection);
        endingButton.setEnabled(!recording && playing && active != endingSection);
        breakButton.setEnabled(!recording && playing && active != endingSection);
        const auto beat = arranger.currentBeat();
        const bool countingIn = recording && arranger.isCountingIn();
        if (recording)
            recordStatus.setText(countingIn && beat != 0 ? "Count-in  " + juce::String(beat) + " / 4"
                               : countingIn ? juce::String("Count-in") : juce::String("Recording with metronome"),
                                 juce::dontSendNotification);
        const int bar = timelineTick >= 0 ? timelineTick / StyleTimeline::ticksPerBar + 1 : 0;
        beatLabel.setText((playing || recording) && beat != 0
                              ? (bar > 0 ? " " + juce::String(bar) + " . " : "Beat ") + juce::String(beat)
                              : juce::String(" 1 . 1"),
                          juce::dontSendNotification);
        juce::String playbackText = juce::String(live.bpm()) + " BPM  |  ";
        if (audioError.isNotEmpty())
            playbackText = audioError;
        else if (recording)
            playbackText += countingIn ? "Count-in" : "Recording MIDI";
        else if (!playing)
            playbackText += "Stopped  |  " + juce::String(sectionName(selected));
        else if (active < 0)
            playbackText += "Starting";
        else
        {
            playbackText += juce::String(sectionName(active));
            if (active != endingSection)
            {
                if (queued != 0)
                {
                    playbackText += "  |  Queued " + juce::String(sectionName(queued));
                    if (queued != endingSection)
                        playbackText += " then " + juce::String(sectionName(selected));
                }
                else if (active != selected)
                    playbackText += "  |  Next " + juce::String(sectionName(selected));
            }
        }
        playback.setText(playbackText, juce::dontSendNotification);

        const auto chord = live.chord.load(std::memory_order_relaxed);
        constexpr std::array qualities { " major", " minor", "7", "m7", "maj7", "sus2", "sus4", "dim", "aug" };
        harmony.setText(chord < 0 ? juce::String("Full Keyboard  |  Play a chord")
                                  : "Full Keyboard  |  " + juce::String(midiNoteNames[static_cast<std::size_t>(chord % 12)])
                                      + qualities[static_cast<std::size_t>(chord / 12)],
                        juce::dontSendNotification);

    }

    void updatePlaybackTimer(bool playing, bool recording)
    {
        if (playing || recording || activeId.isNotEmpty()
#if KEYS_WEB_UI && KEYS_PLUGIN_HOSTING
            || (styleInstruments && styleInstruments->enabled() && style.parts.enhanced())
#endif
            )
        {
            if (!isTimerRunning())
                startTimerHz(30);
        }
        else
            stopTimer();
    }

    void refreshDevices()
    {
        devices = juce::MidiInput::getAvailableDevices();
        device.clear(juce::dontSendNotification);
        device.addItem("Off", 1);
        int selection = 1;
        for (int i = 0; i < devices.size(); ++i)
        {
            device.addItem(devices[i].name, i + 2);
            if (devices[i].identifier == activeId)
                selection = i + 2;
        }
        device.setSelectedId(selection, juce::dontSendNotification);
        if (selection == 1 && activeId.isNotEmpty())
        {
            selectDevice();
            inputStatus.setText("Input disconnected", juce::dontSendNotification);
        }
        else if (selection == 1)
            inputStatus.setText(devices.isEmpty() ? "No MIDI inputs found" : "Select a MIDI input",
                                juce::dontSendNotification);
    }

    void updateRangeView()
    {
        rangeButton.setEnabled(activeId.isNotEmpty() && !take);
        rangeButton.setButtonText(capturingRange ? "Cancel range" : "Set range");
        juce::String label = "Key mappings";
        if (capturingRange)
            label += capturedLow ? "  |  Play the highest key" : "  |  Play the lowest key";
        else if (activeId.isNotEmpty() && !rangeKnown)
            label += "  |  Full MIDI range";
        else if (rangeKnown)
            label += "  |  " + juce::String(lastKey - firstKey + 1) + " keys  |  "
                     + midiNoteName(firstKey) + " to " + midiNoteName(lastKey);
        mappingTitle.setText(label, juce::dontSendNotification);
    }

    juce::String rangeSetting() const { return "keyboardRange." + activeId; }

    void loadRange(const juce::String& deviceName)
    {
        const auto stored = activeId.isNotEmpty() ? settings.getIntValue(rangeSetting(), -1) : -1;
        const auto model = deviceName.toUpperCase().retainCharacters("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
        const auto low = stored >> 8;
        const auto high = stored & 0xff;
        const bool valid = stored >= 0 && low < high && high < 128;
        const bool psrI500 = model.contains("PSRI500");
        rangeKnown = valid || psrI500;
        firstKey = valid ? low : psrI500 ? 36 : 0;
        lastKey = valid ? high : psrI500 ? 96 : 127;
        keyboard.setRange(firstKey, lastKey);
        updateRangeView();
    }

    void captureRangeNote(int note)
    {
        if (!capturedLow)
            capturedLow = note;
        else if (note > *capturedLow)
        {
            firstKey = *capturedLow;
            lastKey = note;
            rangeKnown = true;
            capturingRange = false;
            settings.setValue(rangeSetting(), (firstKey << 8) | lastKey);
            if (!settings.saveIfNeeded())
                activity.setText("Could not save keyboard range", juce::dontSendNotification);
            keyboard.setRange(firstKey, lastKey);
            cancelLearn();
            updateBinding();
        }
        updateRangeView();
    }

    void selectDevice()
    {
        if (take)
            stopRecording();
        keyboard.setListening(false);
        input.close();
        activeId.clear();
        capturingRange = false;
        cancelLearn();
        const auto index = device.getSelectedId() - 2;
        if (juce::isPositiveAndBelow(index, devices.size()))
        {
            if (input.open(devices[index].identifier))
            {
                activeId = devices[index].identifier;
                inputStatus.setText("Listening", juce::dontSendNotification);
                timeOrigin.reset();
            }
            else
            {
                device.setSelectedId(1, juce::dontSendNotification);
                inputStatus.setText("Could not open input", juce::dontSendNotification);
            }
        }
        else
            inputStatus.setText(devices.isEmpty() ? "No MIDI inputs found" : "Input off",
                                juce::dontSendNotification);
        loadRange(activeId.isNotEmpty() ? devices[index].name : juce::String());
        keyboard.setListening(activeId.isNotEmpty());
        updateBinding();
        updatePlayback();
    }

    std::size_t actionIndex() const { return static_cast<std::size_t>(action.getSelectedId() - 1); }

    void updateBinding()
    {
        const auto index = actionIndex();
        const auto& current = bindings[index];
        keyboard.select(index);
        assignShortcut.setEnabled(!capturingRange && !take);
        assignShortcut.setButtonText(capturingShortcut ? "Cancel shortcut" : "Set laptop shortcut");
        removeShortcut.setEnabled(!capturingShortcut && shortcuts[index] != 0);
        shortcutLabel.setText(capturingShortcut ? "Press a key for " + juce::String(actions[index])
                                                : shortcuts[index] == 0 ? juce::String("Laptop shortcut unassigned")
                                                                       : "Laptop shortcut  |  " + shortcutName(shortcuts[index]),
                              juce::dontSendNotification);
        learn.setButtonText(armed ? "Cancel" : "Learn");
        learn.setEnabled(activeId.isNotEmpty() && !capturingRange && !take);
        remove.setEnabled(current.has_value());
        binding.setText(armed ? "Press a button, move a control, or play a note"
                              : current ? current->description() : "Unmapped",
                        juce::dontSendNotification);
    }

    void refreshMappingView()
    {
        bool hasMappings = false;
        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            const auto& trigger = bindings[i];
            auto& button = mappingButtons[i];
            if (trigger)
            {
                const auto kind = trigger->status & 0xf0;
                juce::String message = trigger->isTransport() ? trigger->description() : kind == 0x90
                    ? midiNoteName(trigger->number) + " (MIDI " + juce::String(trigger->number) + ")"
                    : juce::String(kind == 0xb0 ? "CC " : "Program ") + juce::String(trigger->number);
                button.setButtonText(juce::String(actions[i]) + "  |  " + message
                                     + (trigger->isTransport() ? juce::String()
                                                               : "  |  Ch " + juce::String((trigger->status & 15) + 1)));
                hasMappings = true;
            }
            button.setVisible(!arranging && trigger.has_value());
        }
        emptyMappings.setVisible(!arranging && !hasMappings);
        keyboard.repaint();
        resized();
    }

    void saveBindings()
    {
        refreshMappingView();
        for (std::size_t i = 0; i < actions.size(); ++i)
        {
            if (const auto& trigger = bindings[i])
                settings.setValue(actions[i], (trigger->status << 8) | trigger->number);
            else
                settings.removeValue(actions[i]);
        }
        if (!settings.saveIfNeeded())
            activity.setText("Could not save MIDI mappings", juce::dontSendNotification);
    }

    void timerCallback() override
    {
        bool changed = false;
        int lastAction = -1;
        bool learned = false;
        const bool captureBatch = capturingRange;
        input.drain([&](const MidiEvent& event)
        {
            if (take)
                take->capture(event, arranger.recordingEpoch());
            if (event.size == 1 && (event.bytes[0] == 0xf8 || event.bytes[0] == 0xfe)
                && !showTiming.getToggleState())
                return;
            if (!timeOrigin)
                timeOrigin = event.time;
            if (rows.size() == 256)
                rows.pop_front();
            rows.push_back(event);
            rows.back().time -= *timeOrigin;
            changed = true;
            if (take)
                return;
            if (const auto trigger = MidiTrigger::from(event))
            {
                if (captureBatch)
                {
                    if (capturingRange && (trigger->status & 0xf0) == 0x90)
                        captureRangeNote(trigger->number);
                    return;
                }
                if (armed)
                {
                    if (trigger->isTransport() && *armed != transportActionIndex)
                        return;
                    for (auto& existing : bindings)
                        if (existing == trigger)
                            existing.reset();
                    bindings[*armed] = trigger;
                    armed.reset();
                    learned = true;
                }
                else
                {
                    for (std::size_t i = 0; i < bindings.size(); ++i)
                        if (bindings[i] == trigger)
                            lastAction = static_cast<int>(i);
                }
            }
        });
        if (lastAction >= 0)
            activity.setText("Triggered " + juce::String(actions[static_cast<std::size_t>(lastAction)]),
                             juce::dontSendNotification);
        if (learned)
        {
            syncPlaybackBindings();
            live.learning.store(0, std::memory_order_release);
            updateBinding();
            saveBindings();
        }
        if (changed)
        {
            monitor.updateContent();
            monitor.scrollToEnsureRowIsOnscreen(getNumRows() - 1);
            monitor.repaint();
        }
        if (const auto lost = input.takeDropped(); lost != 0)
        {
            dropped += lost;
            if (take)
                recordOverflow = true;
            updateMonitorLabel();
        }
        if (take && arranger.recordingEnded())
            finishRecording(juce::Time::getMillisecondCounterHiRes());
        else
            updatePlayback();
    }

    void updateMonitorLabel()
    {
        monitorLabel.setText(dropped == 0 ? juce::String("Incoming MIDI")
            : "Incoming MIDI  |  " + juce::String(dropped) + " dropped", juce::dontSendNotification);
    }

    int getNumRows() override { return static_cast<int>(rows.size()); }

    void paintListBoxItem(int row, juce::Graphics& graphics, int width, int height, bool) override
    {
        if (!juce::isPositiveAndBelow(row, getNumRows()))
            return;
        if (row % 2 == 0)
            graphics.fillAll(juce::Colour(0xff323337));
        graphics.setColour(juce::Colour(0xffe8e5df));
        const auto& event = rows[static_cast<std::size_t>(row)];
        const auto text = juce::String(event.time * 1000.0, 1) + " ms    " + describe(event);
        graphics.drawText(text, 10, 0, width - 20, height, juce::Justification::centredLeft, true);
    }

    StudioLookAndFeel studioTheme;
    static constexpr int trackHeaderWidth = 144;
    static constexpr int scrollbarSize = 11;
    bool arranging = true, inspectorOpen = true, editorOpen = true, synchronizingScroll = false;
    int zoom = TimelineGrid::minimumBarWidth;
    juce::Rectangle<int> trackSidebar, inspectorBounds, editorHeader, transportDisplay;
    juce::TextButton arrangeTab { "Arrange" }, midiTab { "MIDI Setup" };
    juce::TextButton inspectorButton { "Inspector" }, editorButton { "Piano Roll" }, zoomOut { "-" }, zoomIn { "+" };
    std::array<juce::TextButton, trackCount> trackHeaders, trackArm;
    juce::Label selectionLabel, midiSetupTitle, inspectorTrack, inspectorInstrument, sectionLabel, pianoTitle;

    StyleTimeline style = StyleTimeline::starter();
    BarRange barSelection { 0, 0 };
    juce::String styleName { "Starter" };
    juce::File styleFile;
    bool styleDirty = false;
    bool quitting = false, styleDecisionPending = false;
    juce::String styleSaveError;
    juce::int64 styleGeneration = 0;
#if KEYS_WEB_UI
    juce::int64 styleEpoch = 0;
    std::optional<StyleTimeline> assignmentHistory;
    bool assignmentApplied = false;
    int assignmentSection = mainASection;
#endif
    std::optional<MidiTake> take;
    BarRange recordingRange { 0, 0 };
    bool recordOverflow = false;

    LiveControls live;
    Arranger arranger { live };
    juce::AudioDeviceManager audio;
    keys::DeviceRender deviceRender { audio.getAudioCallbackLock(), live };
    bool audioReady = false;
    juce::String audioError;
    MidiInput input { live };
    juce::PropertiesFile settings { settingsOptions() };
    juce::Array<juce::MidiDeviceInfo> devices;
    juce::String activeId;
    juce::MidiDeviceListConnection deviceChanges;
    std::array<std::optional<MidiTrigger>, actions.size()> bindings {};
    std::array<int, actions.size()> shortcuts {};
    enum class ShortcutPress { up, down, repeatingTempo };
    std::array<ShortcutPress, 127> pressed {};
    bool capturingShortcut = false;
    std::optional<std::size_t> armed;
    std::optional<int> capturedLow;
    int firstKey = 0;
    int lastKey = 127;
    bool rangeKnown = false;
    bool capturingRange = false;
    std::optional<double> timeOrigin;
    std::deque<MidiEvent> rows;
    juce::uint64 dropped = 0;

    juce::Label title, inputLabel, inputStatus, learnLabel, binding, activity, monitorLabel, playback, harmony;
    juce::Label mappingTitle, emptyMappings, beatLabel, shortcutLabel;
    MappingKeyboard<actions.size()> keyboard { bindings, actions, live };
    std::array<juce::TextButton, actions.size()> mappingButtons;
    juce::TooltipWindow keyTooltips { this };
    juce::ComboBox device, action;
    juce::TextButton learn { "Learn" }, remove { "Remove" }, clear { "Clear" }, rangeButton { "Set range" };
    juce::TextButton transport { "Play" }, introButton { "Intro" }, variationA { "Main A" },
                     variationB { "Main B" }, variationC { "Main C" }, fillButton { "Fill" },
                     breakButton { "Break" }, endingButton { "Ending" },
                     tempoDown { "BPM -" }, tempoUp { "BPM +" };
    std::array<juce::TextButton*, actions.size()> playbackButtons {
        &introButton, &variationA, &variationB, &variationC, &fillButton, &breakButton,
        &endingButton, &transport, &tempoUp, &tempoDown
    };
    juce::TextButton assignShortcut { "Set laptop shortcut" }, removeShortcut { "Remove shortcut" };
    juce::Label timelineTitle, timelineStatus, recordStatus, drumKeyGuide;
    TimelineGrid timelineGrid { style };
    studio::SyncedViewport timelineViewport, pianoViewport;
    PianoRoll pianoRoll { style };
    PianoRollRuler pianoRuler { style };
    PianoRollKeys pianoKeys;
    juce::ComboBox firstBar, lastBar, targetSection, recordTrack;
    juce::TextButton openStyleButton { "Open style" }, saveStyleButton { "Save style" }, saveStyleAsButton { "Save style as" },
                     assignBars { "Assign bars" }, recordButton { "Record MIDI" }, addBarButton { "+ Bar" };
    std::unique_ptr<juce::FileChooser> styleChooser;
    juce::ToggleButton showTiming;
    juce::ListBox monitor { "Incoming MIDI", this };
#if KEYS_WEB_UI
    juce::TextButton webToggle { "React UI" };
    juce::String webFileStatus;
    std::unique_ptr<keys::WebTransport> webTransport;
#if KEYS_PLUGIN_HOSTING
    std::unique_ptr<keys::plugins::PluginRegistry> pluginRegistry;
    std::unique_ptr<keys::StyleInstrumentOwner> styleInstruments;
    juce::String partStatus;
#endif
    keys::Composition composition { deviceRender, live, [this] { return ensureAudio(); },
        [this](const char* event, juce::var state)
        {
            if (webTransport != nullptr)
                webTransport->emitEventIfBrowserIsVisible(event, state);
        } };
    std::vector<juce::Component::SafePointer<juce::Component>> hiddenForWeb;
#endif
};

class MainWindow final : public juce::DocumentWindow
{
public:
    MainWindow(bool openReact, bool enhancedParts, const juce::StringArray& options)
        : DocumentWindow("MIDI Arranger", juce::Colour(0xff27282b), allButtons)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(new MainView(enhancedParts), true);
        setResizable(true, false);
        setResizeLimits(850, 630, 2000, 1400);
        centreWithSize(getWidth(), getHeight());
#if KEYS_BUILD_KEYSUI
        if (options.contains("--keysui") && !options.contains("--native-ui"))
        {
            juce::File project;
            keys::ui::WorkspaceOptions nativeOptions;
            nativeOptions.metrics = options.contains("--keysui-metrics");
            nativeOptions.replayEdits = options.contains("--keysui-replay-edits");
            nativeOptions.arrangement = options.contains("--keysui-arrangement");
            nativeOptions.replayPlacements = options.contains("--keysui-replay-placement");
            nativeOptions.replayArrangement = nativeOptions.replayPlacements || options.contains("--keysui-replay-arrangement");
            nativeOptions.replay = nativeOptions.replayEdits || nativeOptions.replayArrangement || options.contains("--keysui-replay");
            for (const auto& option : options)
            {
                if (option.startsWith("--keys-project="))
                    project = juce::File::getCurrentWorkingDirectory().getChildFile(option.fromFirstOccurrenceOf("=", false, false));
                if (option.startsWith("--keysui-capture="))
                    nativeOptions.capture = option.fromFirstOccurrenceOf("=", false, false).toStdString();
            }
            if (nativeOptions.metrics || nativeOptions.replay)
                std::setvbuf(stdout, nullptr, _IOLBF, 0);
            auto& main = *static_cast<MainView*>(getContentComponent());
            auto& composition = main.midiProject();
            composition.setBridgeStatePublishing(false);
            const auto openStarted = juce::Time::getMillisecondCounterHiRes();
            const auto opened = project == juce::File{} ? juce::Result::ok() : composition.openFrom(project);
            if (nativeOptions.metrics || nativeOptions.replayArrangement)
                std::printf("keysui_project_open_ms=%.4f opened=%d\n",
                            juce::Time::getMillisecondCounterHiRes() - openStarted, opened.wasOk());
            try
            {
                nativeWorkspace = std::make_unique<keys::ui::Workspace>(composition,
                    [this] { closeButtonPressed(); },
                    [this] { returnToReact(); },
                    [&main] { return main.previewTelemetry(); }, std::move(nativeOptions));
                if (opened.failed())
                    juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                        "Could not open MIDI project", opened.getErrorMessage());
                return;
            }
            catch (const std::exception& error)
            {
                composition.setBridgeStatePublishing(true);
                std::fprintf(stderr, "KeysUI could not start: %s\n", error.what());
                juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon,
                    "KeysUI could not start", juce::String::fromUTF8(error.what()));
                openReact = true;
            }
        }
#else
        juce::ignoreUnused(options);
#endif
        setVisible(true);
        getContentComponent()->grabKeyboardFocus();
#if KEYS_WEB_UI
        if (openReact)
            static_cast<MainView*>(getContentComponent())->setWebTransportEnabled(true);
#else
        juce::ignoreUnused(openReact);
#endif
    }

    void activeWindowStatusChanged() override
    {
        DocumentWindow::activeWindowStatusChanged();
        if (auto* view = static_cast<MainView*>(getContentComponent()))
            view->resetPressedShortcuts();
    }

    void requestApplicationQuit()
    {
        auto& main = *static_cast<MainView*>(getContentComponent());
#if KEYS_BUILD_KEYSUI
        if (nativeWorkspace)
        {
            if (main.midiProject().workspaceSnapshot().dirty)
                setVisible(true);
            main.requestQuit([this] { if (nativeWorkspace) setVisible(false); });
            return;
        }
#endif
        main.requestQuit();
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
#if KEYS_BUILD_KEYSUI
private:
    void returnToReact()
    {
        auto& view = *static_cast<MainView*>(getContentComponent());
        view.midiProject().stop();
        nativeWorkspace.reset();
        view.midiProject().setBridgeStatePublishing(true);
        setVisible(true);
        toFront(true);
        view.setWebTransportEnabled(true);
    }

    std::unique_ptr<keys::ui::Workspace> nativeWorkspace;
#endif
};

class ArrangerApplication final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return "MIDI Arranger"; }
    const juce::String getApplicationVersion() override { return "0.7.0"; }
    bool moreThanOneInstanceAllowed() override { return false; }
    void initialise(const juce::String& arguments) override
    {
        juce::ignoreUnused(arguments);
        const auto options = getCommandLineParameterArray();
        const auto start = juce::Time::getMillisecondCounterHiRes();
        window = std::make_unique<MainWindow>(!options.contains("--native-ui"), options.contains("--arranger-parts"), options);
        if (options.contains("--keysui-metrics") || options.contains("--keysui-replay") || options.contains("--keysui-replay-edits")
            || options.contains("--keysui-replay-arrangement") || options.contains("--keysui-replay-placement"))
            std::printf("keys_application_init_ms=%.4f\n", juce::Time::getMillisecondCounterHiRes() - start);
    }
    void systemRequestedQuit() override
    {
        if (window)
            window->requestApplicationQuit();
        else
            quit();
    }
    void shutdown() override { window.reset(); }

private:
    std::unique_ptr<MainWindow> window;
};
}

START_JUCE_APPLICATION(ArrangerApplication)
