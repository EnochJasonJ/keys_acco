#include "Composition.h"

namespace keys
{
using namespace project;
using juce::Result;

Result Composition::execute(const application::PlayArrangement& command, application::ArrangementStartTimings* timing)
{
    if (const auto error = requestError(command.epoch))
        return Result::fail(error->error);
    if (legacy.isPlaying() || legacy.recording.load(std::memory_order_acquire))
        return Result::fail("Stop the Live Arranger before playing the Arrangement");
    if (!ensureAudio())
        return Result::fail("Audio output is unavailable");
    const auto config = audio.configuration();
    if (!config.rate || !config.frames || config.frames > engine::maxFrames)
        return Result::fail("The audio device must use a block size from 1 to 1024 frames");

    stop();
    const auto began = timing ? juce::Time::getMillisecondCounterHiRes() : 0.0;
    std::vector<ProjectPlayback::Binding> ready;
    std::vector<ProjectPlayback::InsertBinding> inserts;
    juce::StringArray skipped;
    juce::StringArray dryEffects;
    for (const auto& track : document.tracks)
    {
#if KEYS_PLUGIN_HOSTING
        if (track.kind == TrackKind::midi && !track.inserts.empty())
        {
            auto chain = preparedEffects(track, config, dryEffects);
            if (!chain.empty())
                inserts.push_back({track.id, std::move(chain)});
        }
#endif
        if (track.kind != TrackKind::midi || track.instrument == Instrument::bass || track.instrument == Instrument::drums
            || !std::ranges::any_of(document.arrangement, [&](const Placement& item) { return item.track == track.id; }))
            continue;
#if KEYS_PLUGIN_HOSTING
        if (track.instrumentSlot && !track.instrumentSlot->bypass)
            if (const auto found = instruments.find(track.id); found != instruments.end())
            {
                const auto& entry = found->second;
                if (!entry.loading && entry.processor && entry.device == config && entry.processor->layoutMatches()
                    && entry.processor->matches(config.rate, config.frames)
                    && !entry.processor->processor().producesMidi() && !entry.processor->playbackFailed())
                {
                    ready.push_back({track.id, entry.processor.get()});
                    continue;
                }
                if (!entry.loading && entry.processor && entry.device != config)
                    enqueueInstrument(track.id, track.instrumentSlot->format, track.instrumentSlot->identifier, true);
            }
#endif
        skipped.add(track.name);
    }
    auto prepared = ProjectPlayback::prepare(document, config.rate, command.bpm, config.frames, ready, inserts);
    if (!prepared.playback)
        return Result::fail(prepared.error);
    auto& candidate = *prepared.playback;
    if (!candidate.hasAudibleNotes())
        return Result::fail(!skipped.isEmpty() ? "No audible MIDI notes. Check missing, loading or unsupported instruments."
                                    : "No audible MIDI notes in the Arrangement");
    if (command.loop && !candidate.setLoop(command.loop->first, command.loop->second))
        return Result::fail("Set a loop inside the project and at least 1024 samples long");
    if (!candidate.seek(command.tick) || !candidate.start())
        return Result::fail("Choose a playback position before the end of the Arrangement");
    const auto attaching = timing ? juce::Time::getMillisecondCounterHiRes() : 0.0;
    if (!audio.attachArrangement(candidate, config))
        return Result::fail("The audio device or Live Arranger changed. Start Arrangement again.");
    if (timing)
        *timing = {attaching - began, juce::Time::getMillisecondCounterHiRes() - attaching};

    arrangementDevice = config;
    arrangementRun = command;
    juce::StringArray notice;
    if (!skipped.isEmpty())
        notice.add(juce::String(skipped.size()) + " silent tracks: " + skipped.joinIntoString(", "));
    if (!dryEffects.isEmpty())
        notice.add("Effects skipped: " + dryEffects.joinIntoString(", "));
    if (prepared.unsupportedPlacements)
        notice.add(juce::String(prepared.unsupportedPlacements) + " unsupported placements");
    if (prepared.unsupportedControllers)
        notice.add("Stored MIDI controllers are unavailable during Arrangement playback");
    arrangementTransport = {command.tick, true, notice.isEmpty() ? juce::String("Arrangement playing")
                                                                  : notice.joinIntoString(". ")};
    projectPlayback = std::move(prepared.playback);
    startTimerHz(30);
    return Result::ok();
}

Result Composition::seekArrangement(application::ProjectEpoch epoch, std::uint32_t tick)
{
    if (const auto error = requestError(epoch))
        return Result::fail(error->error);
    if (!projectPlayback)
    {
        arrangementTransport.tick = tick;
        return Result::ok();
    }
    // Preserve the old run if the requested location is invalid.
    if (tick >= projectPlayback->endTick())
        return Result::fail("Choose a playback position before the end of the Arrangement");
    auto resume = arrangementRun;
    resume.tick = tick;
    return execute(resume);
}

application::ArrangementPlaybackState Composition::arrangementPlayback() const
{
    auto result = arrangementTransport;
    if (projectPlayback)
    {
        const auto actual = projectPlayback->transport();
        result.tick = actual.tick;
        result.playing = actual.status == ProjectPlayback::Status::playing;
        if (actual.failedRoutes || actual.overflowRoutes)
            result.status = "A track was silenced after plug-in failure or MIDI overflow";
    }
    return result;
}

void Composition::pollArrangement()
{
    const auto state = projectPlayback->transport();
    const bool deviceChanged = audio.configuration() != arrangementDevice;
    if (!deviceChanged && state.status == ProjectPlayback::Status::playing)
        return;
    stopArrangement();
    if (deviceChanged || state.status == ProjectPlayback::Status::interrupted)
        arrangementTransport.status = "Arrangement interrupted. Press Play Arrangement to restart.";
    else if (state.status == ProjectPlayback::Status::fault)
        arrangementTransport.status = "Arrangement stopped after a render or clock fault";
    else
        arrangementTransport.status = "End of Arrangement";
}
}
