#pragma once

#include "PluginLifecycle.h"
#include "editing/MidiRevisionPlayer.h"
#include <array>

namespace keys::plugins
{
// The Composition owner keeps this alive until DeviceRender has detached preview.
// Only the attached preview may process it. After detach, control may flush it.
class HostedInstrument
{
public:
    HostedInstrument(std::unique_ptr<PreparedPlugin> prepared, unsigned rate, unsigned frames)
        : lease(std::move(prepared)), sampleRate(rate), capacity(frames),
          channels(lease->processor().getTotalNumOutputChannels()), discardsMidiOutput(processor().producesMidi()), scratch(channels, static_cast<int>(frames))
    {
        // Each accepted note contributes at most an attack and one eventual release.
        // Source cleanup also reserves up to 16 short channel messages per boundary
        // with active notes. JUCE stores a six-byte header per message.
        midi.ensureSize(64 * 1024);
        if (discardsMidiOutput)
        {
            // JUCE's AU wrapper swaps the caller's storage with its incoming
            // MIDI buffer. Reserve both stores while detached.
            pluginMidi.ensureSize(128 * 1024);
            scratch.clear();
            processor().processBlock(scratch, pluginMidi);
            pluginMidi.clear();
            pluginMidi.ensureSize(128 * 1024);
        }
    }

    juce::AudioPluginInstance& processor() noexcept { return lease->processor(); }
    // Editor lifetime belongs to the message thread; opening it leaves the
    // prepared processor attached and never takes the device callback lock.
    struct EditorDeleter
    {
        void operator()(juce::AudioProcessorEditor* editor) const noexcept
        {
            editor->getAudioProcessor()->editorBeingDeleted(editor);
            delete editor;
        }
    };
    using Editor = std::unique_ptr<juce::AudioProcessorEditor, EditorDeleter>;

    Editor createEditor()
    {
        jassert(juce::MessageManager::existsAndIsCurrentThread());
        auto& instance = processor();
        if (instance.hasEditor())
            if (auto* editor = instance.createEditorIfNeeded())
                return Editor(editor);
        return Editor(new juce::GenericAudioProcessorEditor(instance));
    }

    bool matches(unsigned rate, unsigned frames) const noexcept { return rate == sampleRate && frames == capacity; }
    unsigned outputChannels() const noexcept { return static_cast<unsigned>(std::min(channels, 2)); }
    engine::HostedSourceBlock sourceBlock(project::TrackId track, unsigned frames) const noexcept
    {
        if (frames == 0 || frames > capacity)
            return {};
        return {track, {scratch.getReadPointer(0), frames},
                channels >= 2 ? std::span<const float>(scratch.getReadPointer(1), frames) : std::span<const float>{}};
    }
    unsigned maximumFrames() const noexcept { return capacity; }

    bool render(float* left, float* right, int frames, const editing::MidiBlock& block, float gain) noexcept
    {
        if (!renderSource(frames, block))
            return false;
        for (int i = 0; i < frames; ++i)
        {
            if (left) left[i] = scratch.getSample(0, i) * gain;
            if (right) right[i] = scratch.getSample(outputChannels() - 1, i) * gain;
        }
        return !block.overflow;
    }

    bool renderSource(int frames, const editing::MidiBlock& block, std::uint64_t initialGeneration = 0) noexcept
    {
        if (frames <= 0 || static_cast<unsigned>(frames) > capacity)
            return false;
        // A project route may skip the silent chunks before its first attack.
        if (initialGeneration != 0 && heldCount == 0)
            generation = initialGeneration;
        midi.clear();
        if (block.overflow)
        {
            releaseNotes(0);
        }
        else
        {
            for (const auto& timed : block.events())
            {
                const auto& event = timed.event;
                const auto frame = static_cast<int>(timed.frame);
                if (event.kind == engine::EventKind::replaceClip)
                {
                    releaseNotes(frame);
                    generation = event.generation;
                    continue;
                }
                if (generation == 0 || event.generation != generation
                    || event.channel < 1 || event.channel > 16 || event.pitch > 127)
                    continue;
                auto& count = held[event.channel - 1][event.pitch];
                if (event.kind == engine::EventKind::clipOn && event.velocity > 0)
                {
                    if (count == 0)
                        midi.addEvent(juce::MidiMessage::noteOn(event.channel, event.pitch, event.velocity), frame);
                    ++count;
                    ++heldCount;
                }
                else if (event.kind == engine::EventKind::clipOff && count != 0)
                {
                    --heldCount;
                    if (--count == 0)
                        midi.addEvent(juce::MidiMessage::noteOff(event.channel, event.pitch), frame);
                }
            }
        }

        return process(frames, midi);
    }

    // A prepared Arranger route owns its MIDI buffer and note ledger.
    bool renderPreparedMidi(int frames, juce::MidiBuffer& prepared) noexcept
    {
        return frames > 0 && static_cast<unsigned>(frames) <= capacity && process(frames, prepared);
    }

    void flushAfterDetach() noexcept
    {
        midi.clear();
        releaseNotes(0);
        // A detached one-frame flush delivers cleanup even when the device stopped.
        // Reset outside the device callback discards tails and vendor voice state.
        if (!playbackFailed())
            process(1, midi);
        try { processor().reset(); }
        catch (...) { failed.store(true, std::memory_order_relaxed); }
        generation = 0;
    }

    bool playbackFailed() const noexcept { return failed.load(std::memory_order_relaxed); }
    bool layoutMatches() noexcept
    {
        return processor().getTotalNumInputChannels() == 0 && processor().getTotalNumOutputChannels() == channels;
    }

private:
    void releaseNotes(int frame) noexcept
    {
        if (heldCount == 0)
            return;
        heldCount = 0;
        for (int channel = 1; channel <= 16; ++channel)
        {
            bool hadNotes = false;
            for (int pitch = 0; pitch < 128; ++pitch)
            {
                auto& count = held[channel - 1][pitch];
                if (count == 0)
                    continue;
                hadNotes = true;
                count = 0;
                midi.addEvent(juce::MidiMessage::noteOff(channel, pitch), frame);
            }
            if (hadNotes)
                midi.addEvent(juce::MidiMessage::allNotesOff(channel), frame);
        }
    }

    bool process(int frames, juce::MidiBuffer& messages) noexcept
    {
        if (playbackFailed())
            return false;
        scratch.clear(0, frames);
        // The pinned JUCE AudioBuffer uses inline pointer storage for mono/stereo views.
        juce::AudioBuffer<float> view(scratch.getArrayOfWritePointers(), channels, frames);
        try
        {
            if (discardsMidiOutput)
            {
                pluginMidi.clear();
                pluginMidi.addEvents(messages, 0, frames, 0);
                processor().processBlock(view, pluginMidi);
            }
            else
                processor().processBlock(view, messages);
            for (int channel = 2; channel < channels; ++channel)
                view.addFrom(channel % 2, 0, view, channel, 0, frames);
        }
        catch (...) { failed.store(true, std::memory_order_relaxed); }
        return !playbackFailed();
    }

    std::unique_ptr<PreparedPlugin> lease;
    const unsigned sampleRate, capacity;
    const int channels;
    const bool discardsMidiOutput;
    juce::AudioBuffer<float> scratch;
    juce::MidiBuffer midi, pluginMidi;
    std::array<std::array<std::uint32_t, 128>, 16> held {};
    std::uint64_t heldCount = 0;
    std::uint64_t generation = 0;
    static_assert(std::atomic<bool>::is_always_lock_free);
    std::atomic<bool> failed {false};
};
}
