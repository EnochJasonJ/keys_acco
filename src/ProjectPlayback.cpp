#include "ProjectPlayback.h"
#include <cmath>

namespace keys
{
using namespace engine;
using namespace project;

ProjectPlayback::ProjectPlayback(std::unique_ptr<editing::ProjectTimeline> scheduler, unsigned sampleRate,
                                 unsigned bpm, unsigned frames)
    : playhead(sampleRate, bpm), timeline(std::move(scheduler)), engine(sampleRate), rate(sampleRate), capacity(frames),
      blocks(timeline->trackCount()), routes(timeline->trackCount())
{
}

ProjectPlayback::Preparation ProjectPlayback::prepare(const ProjectDocument& document, unsigned rate, unsigned bpm,
                                                        unsigned capacity, std::span<const Binding> bindings)
{
    auto result = editing::ProjectTimeline::prepare(document, rate, bpm);
    if (!result.timeline)
        return {{}, result.error};
    if (bindings.size() > maxTracks)
        return {{}, "Too many hosted instrument bindings"};
    std::vector<HostedSourceLayout> layouts;
    for (const auto& binding : bindings)
    {
        const auto* track = findById(document.tracks, binding.track);
        const auto* instrument = binding.instrument;
        if (!track || track->instrument != Instrument::plugin || !instrument
            || (track->instrumentSlot && track->instrumentSlot->bypass)
            || !instrument->matches(rate, capacity) || !binding.instrument->layoutMatches()
            || binding.instrument->processor().getPlayHead() != nullptr
            || std::count_if(bindings.begin(), bindings.end(),
                [&](const auto& other) { return other.track == binding.track || other.instrument == instrument; }) != 1)
            return {{}, "Invalid, incompatible or duplicate hosted instrument binding"};
        // JUCE's AU wrapper can replace the input MidiBuffer storage when
        // a processor produces MIDI. Keep the Arrangement input reserve intact.
        if (binding.instrument->processor().producesMidi())
            return {{}, "Arrangement instruments with MIDI output are not supported"};
        layouts.push_back({binding.track, instrument->outputChannels(), 0.5f});
    }

    PrepareOptions options;
    options.sampleRate = rate;
    options.blockCapacity = capacity;
    options.hostedSources = layouts;
    auto prepared = RenderPlan::prepare(document, options);
    if (!prepared.plan)
        return {{}, prepared.error};

    auto playback = std::unique_ptr<ProjectPlayback>(new ProjectPlayback(std::move(result.timeline), rate, bpm, capacity));
    const auto ids = prepared.plan->trackIds();
    playback->trackCount = ids.size();
    std::copy(ids.begin(), ids.end(), playback->ids.begin());
    for (const auto& binding : bindings)
        playback->instruments[*prepared.plan->trackIndex(binding.track)] = binding.instrument;

    for (std::size_t i = 0; i < playback->routes.size(); ++i)
    {
        const auto id = playback->timeline->trackId(i);
        const auto dense = *prepared.plan->trackIndex(id);
        const auto* track = findById(document.tracks, id);
        playback->routes[i] = {playback->instruments[dense],
            track->instrument == Instrument::bass || track->instrument == Instrument::drums,
            prepared.plan->trackAudible(dense), false, false, dense};
    }
    if (playback->engine.publish(prepared.plan) != PublishResult::accepted)
        return {{}, "Could not publish initial project render plan"};
    for (auto* instrument : playback->instruments)
        if (instrument)
            instrument->processor().setPlayHead(&playback->playhead);
    return {std::move(playback), {}, result.unsupportedPlacements};
}

ProjectPlayback::~ProjectPlayback()
{
    stop();
    for (auto* instrument : instruments)
        if (instrument && instrument->processor().getPlayHead() == &playhead)
            instrument->processor().setPlayHead(nullptr);
}

bool ProjectPlayback::start() noexcept
{
    if (interrupted || timeline->playing() || timeline->needsCleanup())
        return false;
    stop(); // Reset previous natural-end tails and mixer state, while detached.
    if (!timeline->start())
        return false;
    for (auto& route : routes)
        route.quarantined = false;
    builtInQuarantined = false;
    if (engine.post({EventKind::resume}) != PostResult::accepted)
    {
        stop();
        return false;
    }
    return true;
}

void ProjectPlayback::stop() noexcept
{
    timeline->stop();
    if (timeline->needsCleanup())
        timeline->render(1, blocks);
    playhead.update(timeline->nextChunk(1).projectSample, false);
    for (auto& route : routes)
        if (route.hasProcessed)
        {
            route.instrument->flushAfterDetach();
            route.hasProcessed = false;
        }
    engine.requestStop();
    engine.process({nullptr, nullptr, 0});
    interrupted = false;
}

bool ProjectPlayback::seek(std::uint32_t tick) noexcept
{
    if (!timeline->seek(tick))
        return false;
    playhead.update(timeline->samplePosition(), false);
    return true;
}

bool ProjectPlayback::setLoop(std::uint32_t begin, std::uint32_t end) noexcept
{
    if (!timeline->setLoop(begin, end))
        return false;
    playhead.setLoop(begin, end);
    return true;
}

bool ProjectPlayback::clearLoop() noexcept
{
    if (!timeline->clearLoop())
        return false;
    playhead.setLoop(0, 0);
    return true;
}

std::size_t ProjectPlayback::mergeBuiltIn(RenderReport& report) noexcept
{
    if (builtInQuarantined)
        return 0;
    // Copy event streams with their original ordinals for stable same-track ties.
    std::array<unsigned, AudioEngine::timedCapacity> indices;
    std::size_t count = 0;
    for (std::size_t i = 0; i < routes.size(); ++i)
    {
        if (!routes[i].builtIn || !routes[i].audible)
            continue;
        if (blocks[i].midi.count > merged.size() - count)
        {
            report.builtInOverflow = builtInQuarantined = true;
            count = 0;
            for (std::size_t j = 0; j < routes.size(); ++j)
                if (routes[j].builtIn)
                    merged[count++] = {0, {EventKind::replaceClip, blocks[j].track}};
            return count;
        }
        for (const auto& event : blocks[i].midi.events())
        {
            indices[count] = static_cast<unsigned>(count);
            mergeScratch[count++] = event;
        }
    }
    std::sort(indices.begin(), indices.begin() + count, [&](unsigned a, unsigned b)
    {
        return mergeScratch[a].frame != mergeScratch[b].frame ? mergeScratch[a].frame < mergeScratch[b].frame : a < b;
    });
    for (std::size_t i = 0; i < count; ++i)
        merged[i] = mergeScratch[indices[i]];
    return count;
}

void ProjectPlayback::silence(float* left, float* right, unsigned frames) noexcept
{
    if (left) std::fill_n(left, frames, 0.0f);
    if (right) std::fill_n(right, frames, 0.0f);
}

ProjectPlayback::RenderReport ProjectPlayback::render(float* left, float* right, unsigned frames) noexcept
{
    RenderReport report;
    for (unsigned at = 0; at < frames;)
    {
        auto* outLeft = left ? left + at : nullptr;
        auto* outRight = right ? right + at : nullptr;
        if (interrupted || (!timeline->playing() && !timeline->needsCleanup()))
        {
            silence(outLeft, outRight, frames - at);
            break;
        }
        const auto chunk = timeline->nextChunk(std::min(frames - at, capacity));
        const auto result = timeline->render(chunk.frames, blocks);
        report.clockLimit |= result == editing::ProjectTimeline::RenderResult::clockLimit;
        playhead.update(chunk.projectSample, chunk.playing);
        std::fill_n(sources.begin(), trackCount, HostedSourceBlock{});
        for (std::size_t i = 0; i < routes.size(); ++i)
        {
            auto& route = routes[i];
            const auto& block = blocks[i];
            const auto bit = std::uint32_t{1} << route.dense;
            if (block.midi.overflow)
                report.overflowRoutes |= bit;
            if (!route.instrument || !route.audible || route.quarantined)
                continue;
            std::uint64_t initialGeneration = 0;
            if (!route.hasProcessed)
            {
                const auto events = block.midi.events();
                const auto attack = std::find_if(events.begin(), events.end(),
                    [](const auto& event) { return event.event.kind == EventKind::clipOn; });
                if (attack == events.end())
                    continue;
                initialGeneration = attack->event.generation;
            }
            route.hasProcessed = true;
            if (route.instrument->renderSource(static_cast<int>(chunk.frames), block.midi, initialGeneration)
                && !block.midi.overflow)
            {
                if (chunk.playing)
                    sources[route.dense] = route.instrument->sourceBlock(block.track, chunk.frames);
            }
            else
            {
                route.quarantined = true;
                if (!block.midi.overflow || route.instrument->playbackFailed())
                    report.failedRoutes |= bit;
            }
        }
        const auto count = mergeBuiltIn(report);
        const auto mixed = engine.process({outLeft, outRight, chunk.frames, {}, std::span(sources).first(trackCount)},
                                           std::span(merged).first(count));
        if (mixed != ProcessResult::ok)
            report.engineRejected = true;
        at += chunk.frames;
    }
    return report;
}

void ProjectPlayback::audioDeviceAboutToStart(juce::AudioIODevice* device)
{
    // Restart is a control-side decision after detach and cleanup.
    if (deviceReady)
        audioDeviceStopped();
    deviceReady = device && !interrupted && device->getCurrentSampleRate() == rate
        && device->getCurrentBufferSizeSamples() > 0;
    if (!deviceReady)
        audioDeviceStopped();
}

void ProjectPlayback::audioDeviceStopped()
{
    deviceReady = false;
    interrupted = true;
    timeline->stop();
    playhead.update(timeline->nextChunk(1).projectSample, false);
}

void ProjectPlayback::audioDeviceIOCallbackWithContext(const float* const*, int, float* const* out,
                                                       int channels, int frames,
                                                       const juce::AudioIODeviceCallbackContext&)
{
    if (frames <= 0)
        return;
    auto* left = channels > 0 ? out[0] : nullptr;
    auto* right = channels > 1 ? out[1] : nullptr;
    if (deviceReady)
        render(left, right, static_cast<unsigned>(frames));
    else
        silence(left, right, static_cast<unsigned>(frames));
    for (int i = 2; i < channels; ++i)
        if (out[i]) std::fill_n(out[i], frames, 0.0f);
}

void ProjectPlayback::Playhead::update(std::uint64_t sample, bool playing) noexcept
{
    transport.store((sample << 1) | static_cast<unsigned>(playing), std::memory_order_relaxed);
}

void ProjectPlayback::Playhead::setLoop(std::uint32_t begin, std::uint32_t end) noexcept
{
    loop.store((std::uint64_t{begin} << 32) | end, std::memory_order_relaxed);
}

juce::Optional<juce::AudioPlayHead::PositionInfo> ProjectPlayback::Playhead::getPosition() const
{
    const auto state = transport.load(std::memory_order_relaxed);
    const auto bounds = loop.load(std::memory_order_relaxed);
    const auto sample = static_cast<std::int64_t>(state >> 1);
    const double ppq = static_cast<double>(sample) * bpm / (60.0 * sampleRate);
    PositionInfo position;
    position.setTimeInSamples(sample);
    position.setTimeInSeconds(static_cast<double>(sample) / sampleRate);
    position.setPpqPosition(ppq);
    position.setBpm(bpm);
    position.setTimeSignature(TimeSignature{4, 4});
    position.setPpqPositionOfLastBarStart(std::floor(ppq / 4.0) * 4.0);
    position.setIsPlaying((state & 1) != 0);
    position.setIsLooping(bounds != 0);
    if (bounds != 0)
        position.setLoopPoints(LoopPoints{static_cast<double>(bounds >> 32) / 960.0,
                                        static_cast<double>(static_cast<std::uint32_t>(bounds)) / 960.0});
    return position;
}
}
