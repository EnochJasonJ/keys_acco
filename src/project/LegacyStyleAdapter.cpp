#include "LegacyStyleAdapter.h"
#include "StyleFile.h"

namespace keys::project
{
namespace
{
constexpr TrackId drums{1}, bass{2};
constexpr BusId master{1};
constexpr RevisionId initial{1};
constexpr std::array roles { SceneRole::main, SceneRole::main, SceneRole::intro, SceneRole::fill,
                             SceneRole::ending, SceneRole::main, SceneRole::breakSection };

std::shared_ptr<const LegacyPattern> extractPattern(StyleTimeline style)
{
    return std::shared_ptr<const LegacyPattern>(new const LegacyPattern{ std::move(style.bars), std::move(style.notes) });
}

std::optional<BarRange> slotRange(const ProjectDocument& project, const Scene& scene, TrackId track, LegacyLane lane)
{
    for (const auto& slot : scene.slots)
    {
        if (slot.track != track)
            continue;
        const auto* action = std::get_if<PlayClip>(&slot.action);
        const auto* instance = action ? project.clips.find(action->instance) : nullptr;
        if (!instance || !instance->loop || instance->offset % StyleTimeline::ticksPerBar != 0
            || instance->length % StyleTimeline::ticksPerBar != 0 || instance->length != scene.lengthTicks)
            return {};
        const auto revision = project.clips.current(instance->content);
        const auto* source = std::get_if<LegacySource>(revision->data.get());
        if (!source || source->lane != lane)
            return {};
        const auto first = static_cast<int>(instance->offset / StyleTimeline::ticksPerBar);
        return BarRange{ first, first + static_cast<int>(instance->length / StyleTimeline::ticksPerBar) - 1 };
    }
    return {};
}
}

std::optional<ProjectDocument> LegacyStyleAdapter::decode(const juce::var& legacyStyle)
{
    auto style = decodeStyle(legacyStyle);
    if (!style || style->parts.enhanced())
        return {};

    ProjectDocument project;
    project.master = master;
    Bus masterBus;
    masterBus.id = master;
    masterBus.name = "Master";
    project.buses.push_back(std::move(masterBus));

    const auto assignments = style->assignments;
    project.legacy = extractPattern(std::move(*style));
    const auto totalBars = static_cast<int>(project.legacy->bars.size());
    const auto totalTicks = static_cast<std::uint32_t>(totalBars * StyleTimeline::ticksPerBar);

    constexpr std::array trackIds{ drums, bass };
    constexpr std::array contentIds{ ContentId{1}, ContentId{2} };
    constexpr std::array instruments{ Instrument::drums, Instrument::bass };
    constexpr std::array lanes{ LegacyLane::drums, LegacyLane::bass };
    for (std::size_t lane = 0; lane < trackIds.size(); ++lane)
    {
        Track track;
        track.id = trackIds[lane];
        track.name = lane == 0 ? "Drums" : "Bass";
        track.instrument = instruments[lane];
        track.chord = lane == 0 ? ChordMode::fixed : ChordMode::legacyBass;
        track.output = master;
        project.clips.contents.push_back({contentIds[lane], track.name, initial,
            { std::make_shared<const ClipRevision>(initial, totalTicks, LegacySource{lanes[lane]}) }});
        project.tracks.push_back(std::move(track));
    }

    const auto instanceFor = [&](ContentId content, BarRange range)
    {
        const auto offset = static_cast<std::uint32_t>(range.first * StyleTimeline::ticksPerBar);
        const auto length = static_cast<std::uint32_t>((range.last - range.first + 1) * StyleTimeline::ticksPerBar);
        for (const auto& instance : project.clips.instances)
            if (instance.content == content && instance.offset == offset && instance.length == length)
                return instance.id;
        const InstanceId id{static_cast<std::uint32_t>(project.clips.instances.size() + 1)};
        project.clips.instances.push_back({ id, content, offset, length, true });
        return id;
    };

    for (std::size_t lane = 0; lane < trackIds.size(); ++lane)
        project.arrangement.push_back({PlacementId{static_cast<std::uint32_t>(lane + 1)}, trackIds[lane],
                                       instanceFor(contentIds[lane], {0, totalBars - 1})});

    for (std::size_t i = 0; i < assignments.size(); ++i)
    {
        const auto range = assignments[i];
        const auto length = static_cast<std::uint32_t>((range.last - range.first + 1) * StyleTimeline::ticksPerBar);
        Scene scene{ SceneId{static_cast<std::uint32_t>(i + 1)}, sectionNames[i], roles[i],
                     i == fillSection ? Quantization::immediate : Quantization::bar, length, {},
                     static_cast<Section>(i), {} };
        for (std::size_t lane = 0; lane < trackIds.size(); ++lane)
            scene.slots.push_back({ trackIds[lane], PlayClip{instanceFor(contentIds[lane], range)} });
        project.scenes.push_back(std::move(scene));
    }
    return project;
}

std::optional<StyleTimeline> LegacyStyleAdapter::timeline(const ProjectDocument& project)
{
    if (!project.legacy || project.validate().failed())
        return {};
    const auto* drumTrack = findById(project.tracks, drums);
    const auto* bassTrackDef = findById(project.tracks, bass);
    if (!drumTrack || drumTrack->instrument != Instrument::drums || !bassTrackDef
        || bassTrackDef->instrument != Instrument::bass || bassTrackDef->chord != ChordMode::legacyBass)
        return {};

    std::array<BarRange, sectionCount> assignments {};
    std::size_t assigned = 0;
    for (const auto& scene : project.scenes)
    {
        if (!scene.legacySection)
            continue;
        const auto section = static_cast<std::size_t>(*scene.legacySection);
        const auto quantization = section == fillSection ? Quantization::immediate : Quantization::bar;
        if (scene.role != roles[section] || scene.quantization != quantization || scene.slots.size() != 2)
            return {};
        const auto drumRange = slotRange(project, scene, drums, LegacyLane::drums);
        const auto bassRange = slotRange(project, scene, bass, LegacyLane::bass);
        if (!drumRange || drumRange != bassRange)
            return {};
        assignments[section] = *drumRange;
        ++assigned;
    }
    if (assigned != sectionCount)
        return {};
    return StyleTimeline{ project.legacy->bars, assignments, project.legacy->notes };
}

juce::var LegacyStyleAdapter::encodePattern(const LegacyPattern& pattern)
{
    auto value = encodeStyle({pattern.bars, {}, pattern.notes});
    value.getDynamicObject()->removeProperty("version");
    value.getDynamicObject()->removeProperty("sections");
    return value;
}

std::shared_ptr<const LegacyPattern> LegacyStyleAdapter::decodePattern(const juce::var& value)
{
    if (!value.isObject())
        return {};
    // The project owns the actual ranges. Reuse the legacy parser for the payload.
    juce::var sections(new juce::DynamicObject());
    for (const auto* name : sectionNames)
        sections.getDynamicObject()->setProperty(name, juce::Array<juce::var>{1, 1});

    juce::var wrapper(new juce::DynamicObject());
    auto* fields = wrapper.getDynamicObject();
    fields->setProperty("version", 2);
    fields->setProperty("bars", value["bars"]);
    fields->setProperty("notes", value["notes"]);
    fields->setProperty("sections", sections);
    auto style = decodeStyle(wrapper);
    return style ? extractPattern(std::move(*style)) : nullptr;
}
}
