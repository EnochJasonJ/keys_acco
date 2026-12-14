#include "RenderPlan.h"
#include <cmath>
#include <type_traits>

namespace keys::engine
{
namespace
{
using namespace project;
constexpr std::uint32_t maxLatency = 8192;

Stereo mixGain(const Mixer& mix, bool mono)
{
    const auto gain = static_cast<float>(mix.gain);
    const auto pan = static_cast<float>(mix.pan);
    if (mono)
        return { gain * std::sqrt((1.0f - pan) * 0.5f), gain * std::sqrt((1.0f + pan) * 0.5f) };
    return { gain * std::sqrt(1.0f - std::max(0.0f, pan)), gain * std::sqrt(1.0f + std::min(0.0f, pan)) };
}

unsigned depth(const ProjectDocument& document, const Bus& bus)
{
    unsigned result = 0;
    for (const auto* current = &bus; current->output != BusId{}; ++result)
        current = findById(document.buses, current->output);
    return result;
}

template <typename Entry, typename Delay>
bool validDelays(const std::vector<Entry>& entries, std::span<const Delay> delays)
{
    for (std::size_t i = 0; i < delays.size(); ++i)
    {
        const auto id = [&]
        {
            if constexpr (std::is_same_v<Delay, TrackDelay>)
                return delays[i].track;
            else
                return delays[i].bus;
        }();
        if (!findById(entries, id) || delays[i].samples > maxLatency)
            return false;
        for (std::size_t j = 0; j < i; ++j)
        {
            if constexpr (std::is_same_v<Delay, TrackDelay>)
            {
                if (delays[j].track == id)
                    return false;
            }
            else if (delays[j].bus == id)
                return false;
        }
    }
    return true;
}
}

std::optional<std::size_t> RenderPlan::trackIndex(project::TrackId id) const noexcept
{
    const auto entries = trackIds();
    const auto found = std::lower_bound(entries.begin(), entries.end(), id);
    if (found == entries.end() || *found != id)
        return {};
    return static_cast<std::size_t>(found - entries.begin());
}

PlanPreparation RenderPlan::prepare(const project::ProjectDocument& document, const PrepareOptions& options)
{
    if (document.tracks.size() > maxTracks || document.buses.size() > maxBuses
        || options.sampleRate < 8000 || options.sampleRate > 384000
        || options.blockCapacity == 0 || options.blockCapacity > maxFrames || options.inputChannels > 32)
        return {{}, "Render plan exceeds engine limits"};
    if (const auto valid = document.validate(); valid.failed())
        return {{}, valid.getErrorMessage()};
    if (!validDelays(document.tracks, options.testTrackLatency) || !validDelays(document.buses, options.testBusLatency))
        return {{}, "Invalid test latency declaration"};

    if (options.hostedSources.size() > document.tracks.size())
        return {{}, "Too many hosted source layouts"};
    for (std::size_t i = 0; i < options.hostedSources.size(); ++i)
    {
        const auto& source = options.hostedSources[i];
        const auto* track = findById(document.tracks, source.track);
        if (!track || track->kind != TrackKind::midi || track->instrument != Instrument::plugin
            || (source.channels != 1 && source.channels != 2) || !std::isfinite(source.trim)
            || source.trim < 0 || source.trim > 1
            || std::any_of(options.hostedSources.begin(), options.hostedSources.begin() + i,
                [&](const auto& previous) { return previous.track == source.track; }))
            return {{}, "Invalid or duplicate hosted source layout"};
    }
    if (options.trackInserts.size() > document.tracks.size())
        return {{}, "Too many prepared track insert chains"};
    for (std::size_t i = 0; i < options.trackInserts.size(); ++i)
    {
        const auto& insert = options.trackInserts[i];
        const auto* track = findById(document.tracks, insert.track);
        if (!track || track->kind != TrackKind::midi || !insert.processor || insert.intrinsicLatency > maxLatency
            || (track->instrument != Instrument::bass && track->instrument != Instrument::drums
                && track->instrument != Instrument::plugin)
            || std::any_of(options.trackInserts.begin(), options.trackInserts.begin() + i,
                [&](const auto& previous) { return previous.track == insert.track || previous.processor == insert.processor; })
            || std::any_of(options.testTrackLatency.begin(), options.testTrackLatency.end(),
                [&](const auto& test) { return test.track == insert.track; }))
            return {{}, "Invalid, over-budget or duplicate prepared track inserts"};
    }

    for (std::size_t i = 0; i < options.midiPorts.size(); ++i)
    {
        const auto& binding = options.midiPorts[i];
        if (binding.name.isEmpty() || binding.id == 0)
            return {{}, "Invalid MIDI port binding"};
        for (std::size_t j = 0; j < i; ++j)
            if (binding.name == options.midiPorts[j].name || binding.id == options.midiPorts[j].id)
                return {{}, "Duplicate MIDI port binding"};
    }
    const auto portFor = [&](const juce::String& name)
    {
        for (const auto& binding : options.midiPorts)
            if (binding.name == name)
                return binding.id;
        return MidiPort{};
    };

    auto plan = std::unique_ptr<RenderPlan>(new RenderPlan);
    plan->sampleRate = options.sampleRate;
    plan->capacity = options.blockCapacity;
    plan->rampFrames = std::max(1u, options.sampleRate / 200);
    const auto rate = static_cast<float>(options.sampleRate);
    for (std::size_t pitch = 0; pitch < plan->pitchSteps.size(); ++pitch)
        plan->pitchSteps[pitch] = 440.0f * std::pow(2.0f, (static_cast<float>(pitch) - 69.0f) / 12.0f) / rate;
    plan->kickStep = 56.0f / rate;
    plan->kickDecay = std::exp(-1.0f / (0.15f * rate));
    plan->snareDecay = std::exp(-1.0f / (0.045f * rate));
    plan->hatDecay = std::exp(-1.0f / (0.012f * rate));

    std::vector<const Bus*> orderedBuses;
    for (const auto& bus : document.buses)
        orderedBuses.push_back(&bus);
    std::sort(orderedBuses.begin(), orderedBuses.end(), [&](const auto* a, const auto* b)
    {
        const auto aDepth = depth(document, *a);
        const auto bDepth = depth(document, *b);
        return aDepth == bDepth ? a->id < b->id : aDepth > bDepth;
    });
    const auto busIndex = [&](BusId id)
    {
        const auto found = std::find_if(orderedBuses.begin(), orderedBuses.end(), [id](const Bus* bus) { return bus->id == id; });
        return static_cast<std::size_t>(found - orderedBuses.begin());
    };
    for (const auto* bus : orderedBuses)
    {
        if (bus->mixer.gain > 16.0)
            return {{}, "Bus gain exceeds render range"};
        plan->buses.push_back({bus->id, busIndex(bus->output), bus->channels, bus->mixer.mute,
                               mixGain(bus->mixer, false), {}, std::vector<Stereo>(options.blockCapacity)});
        for (const auto delay : options.testBusLatency)
            if (delay.bus == bus->id)
                plan->latencyPlan.buses[plan->buses.size() - 1].intrinsic = delay.samples;
    }

    const bool anySolo = std::any_of(document.tracks.begin(), document.tracks.end(), [](const Track& track) { return track.mixer.solo; })
                      || std::any_of(document.buses.begin(), document.buses.end(), [](const Bus& bus) { return bus.mixer.solo; });
    std::vector<const Track*> orderedTracks;
    for (const auto& track : document.tracks)
        orderedTracks.push_back(&track);
    std::sort(orderedTracks.begin(), orderedTracks.end(), [](const auto* a, const auto* b) { return a->id < b->id; });
    for (const auto* track : orderedTracks)
    {
        if (track->mixer.gain > 16.0)
            return {{}, "Track gain exceeds render range"};
        const auto in = portFor(track->midiInput);
        const auto out = portFor(track->midiOutput);
        if ((track->midiInput.isNotEmpty() && in == 0)
            || (track->instrument == Instrument::externalMidi && out == 0))
            return {{}, "Unbound MIDI route on track " + track->name};
        if (track->kind == TrackKind::audio && track->audioInput > 0
            && static_cast<std::uint64_t>(track->audioInput - 1) + static_cast<unsigned>(track->audioChannels) > options.inputChannels)
            return {{}, "Invalid device audio input on track " + track->name};

        bool muted = track->mixer.mute;
        bool soloed = track->mixer.solo;
        for (auto route = findById(document.buses, track->output); route; route = findById(document.buses, route->output))
        {
            muted = muted || route->mixer.mute;
            soloed = soloed || route->mixer.solo;
        }
        const auto monitor = track->monitoring == MonitorMode::on || (track->monitoring == MonitorMode::armed && track->armed);
        const auto index = plan->tracks.size();
        plan->ids[index] = track->id;
        const auto hosted = std::find_if(options.hostedSources.begin(), options.hostedSources.end(),
            [&](const auto& source) { return source.track == track->id; });
        const auto channels = hosted != options.hostedSources.end() ? hosted->channels : 0;
        auto gain = mixGain(track->mixer, channels != 0 ? channels == 1
            : track->kind == TrackKind::midi || track->audioChannels == 1);
        if (channels != 0)
        {
            gain.left *= hosted->trim;
            gain.right *= hosted->trim;
        }
        plan->tracks.push_back({track->id, track->instrument, track->chord, in, out, track->midiChannel,
                               track->kind == TrackKind::audio ? track->audioInput - 1 : -1,
                               track->kind == TrackKind::audio ? track->audioChannels : 0,
                               busIndex(track->output), monitor, !muted && (!anySolo || soloed), channels, gain, {}, nullptr, {}});
        for (const auto delay : options.testTrackLatency)
            if (delay.track == track->id)
                plan->latencyPlan.tracks[index].intrinsic = delay.samples;
        const auto insert = std::ranges::find(options.trackInserts, track->id, &PreparedTrackInserts::track);
        if (insert != options.trackInserts.end())
        {
            auto& path = plan->tracks.back();
            path.inserts = insert->processor;
            path.insertScratch.resize(std::size_t{2} * options.blockCapacity);
            plan->latencyPlan.tracks[index].intrinsic = insert->intrinsicLatency;
            plan->hasTrackInserts = true;
        }
    }

    // The topological bus order is upstream first. Delay shorter inputs to the
    // longest arrival at each summing point, then propagate that bus's latency.
    std::array<std::uint32_t, maxBuses> arrival {};
    std::array<std::uint32_t, maxBuses> departure {};
    auto& latency = plan->latencyPlan;
    for (std::size_t i = 0; i < plan->tracks.size(); ++i)
    {
        auto& target = arrival[plan->tracks[i].bus];
        target = std::max(target, latency.tracks[i].intrinsic);
    }
    for (std::size_t i = 0; i < plan->buses.size(); ++i)
    {
        departure[i] = arrival[i] + latency.buses[i].intrinsic;
        if (departure[i] > maxLatency)
            return {{}, "Route exceeds the 8192-sample latency budget"};
        const auto output = plan->buses[i].output;
        if (output < plan->buses.size())
            arrival[output] = std::max(arrival[output], departure[i]);
    }
    latency.outputSamples = departure[plan->buses.size() - 1];
    for (std::size_t i = 0; i < plan->tracks.size(); ++i)
    {
        const auto total = arrival[plan->tracks[i].bus];
        latency.tracks[i].compensation = total - latency.tracks[i].intrinsic;
        plan->tracks[i].delay.samples.resize(plan->tracks[i].inserts ? latency.tracks[i].compensation : total);
    }
    for (std::size_t i = 0; i < plan->buses.size(); ++i)
    {
        const auto parent = plan->buses[i].output;
        const auto compensation = parent < plan->buses.size() ? arrival[parent] - departure[i] : 0;
        latency.buses[i].compensation = compensation;
        plan->buses[i].delay.samples.resize(latency.buses[i].intrinsic + compensation);
    }
    return {std::move(plan), {}};
}
}
