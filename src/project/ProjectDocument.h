#pragma once

#include "StyleTimeline.h"
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

namespace keys::project
{
enum class TrackId : std::uint32_t {};
enum class BusId : std::uint32_t {};
enum class ContentId : std::uint32_t {};
enum class RevisionId : std::uint32_t {};
enum class InstanceId : std::uint32_t {};
enum class PlacementId : std::uint32_t {};
enum class SceneId : std::uint32_t {};
enum class PluginId : std::uint32_t {};
enum class PluginStateId : std::uint32_t {};
enum class AssetId : std::uint32_t {};

enum class TrackKind { midi, audio };
enum class Instrument { none, drums, bass, plugin, externalMidi };
enum class ChordMode { fixed, legacyBass };
enum class MonitorMode { off, armed, on };
enum class LegacyLane { drums, bass };

struct Mixer
{
    double gain = 1.0;
    double pan = 0.0;
    bool mute = false;
    bool solo = false;
};

struct PluginSlot
{
    PluginId id {};
    juce::String format, identifier, version;
    PluginStateId state {};
    bool bypass = false;
    juce::String name, vendor;
    bool previewDrums = false;
};

struct PluginState
{
    PluginStateId id {};
    juce::MemoryBlock bytes;
};

struct Track
{
    TrackId id {};
    juce::String name;
    TrackKind kind = TrackKind::midi;
    Instrument instrument = Instrument::none;
    ChordMode chord = ChordMode::fixed;
    BusId output {};
    Mixer mixer;
    juce::String midiInput, midiOutput;
    int midiChannel = 0; // 0 means any input channel.
    int audioInput = 0;  // 0 means no input. Otherwise the first input channel, one-based.
    int audioChannels = 0;
    std::optional<PluginSlot> instrumentSlot;
    std::vector<PluginSlot> inserts;
    MonitorMode monitoring = MonitorMode::off;
    bool armed = false;
};

struct Bus
{
    BusId id {};
    juce::String name;
    BusId output {}; // Empty only for the master.
    int channels = 2;
    Mixer mixer;
    std::vector<PluginSlot> inserts;
};

struct MidiNote
{
    std::uint32_t id = 0;
    std::uint32_t tick = 0, length = 0;
    int channel = 1, pitch = 60, velocity = 100;
};

struct MidiChannelEvent
{
    std::uint32_t id = 0, tick = 0;
    int status = 0, data1 = 0, data2 = 0;
};

struct MidiSource
{
    std::vector<MidiNote> notes;
    std::vector<MidiChannelEvent> events {}; // Non-note MIDI 1.0 channel messages.
};
struct AudioSource { AssetId asset {}; };
struct LegacySource { LegacyLane lane; };
using ClipData = std::variant<MidiSource, AudioSource, LegacySource>;

struct AudioAsset
{
    AssetId id {};
    juce::String mediaReference;
    std::uint32_t frames = 0, sampleRate = 0;
    int channels = 0;
};

struct ClipRevision
{
    const RevisionId id;
    const std::uint32_t length;
    const std::shared_ptr<const ClipData> data;

    ClipRevision(RevisionId revision, std::uint32_t sourceLength, ClipData payload);
    ClipRevision(RevisionId revision, const ClipRevision& sharedSource);
};

struct ClipContent
{
    ContentId id {};
    juce::String name;
    RevisionId current {};
    std::vector<std::shared_ptr<const ClipRevision>> revisions;
    std::uint32_t midiIdHighWater = 0;
};

struct ClipInstance
{
    InstanceId id {};
    ContentId content {};
    std::uint32_t offset = 0, length = 0; // Ticks for MIDI/legacy, source frames for audio.
    bool loop = true;
};

class ClipLibrary
{
public:
    std::vector<ClipContent> contents;
    std::vector<ClipInstance> instances;

    const ClipContent* find(ContentId id) const noexcept;
    const ClipInstance* find(InstanceId id) const noexcept;
    std::shared_ptr<const ClipRevision> current(ContentId id) const noexcept;
    std::uint32_t midiIdHighWater(ContentId id) const noexcept;
    juce::Result appendRevision(ContentId content, std::shared_ptr<const ClipRevision> revision);
    juce::Result duplicateContent(ContentId source, ContentId destination);
};

enum class Timebase { ticks, samples };

struct Placement
{
    PlacementId id {};
    TrackId track {};
    InstanceId instance {};
    std::uint32_t start = 0;
    Timebase timebase = Timebase::ticks;
};

struct PlayClip { InstanceId instance; };
struct Continue {};
struct Stop {};
struct Inherit {};
using SlotAction = std::variant<PlayClip, Continue, Stop, Inherit>;

struct SceneSlot
{
    TrackId track {};
    SlotAction action;
};

enum class SceneRole { main, intro, fill, breakSection, ending };
enum class Quantization { immediate, bar, beat, sceneEnd };

struct Scene
{
    SceneId id {};
    juce::String name;
    SceneRole role = SceneRole::main;
    Quantization quantization = Quantization::bar;
    std::uint32_t lengthTicks = 0;
    SceneId parent {};
    std::optional<Section> legacySection;
    std::vector<SceneSlot> slots; // An absent track entry is unassigned.
};

struct LegacyPattern
{
    const std::vector<StyleBar> bars;
    const std::vector<StyleNote> notes;
};

struct ProjectDocument
{
    static constexpr int schemaVersion = 1;

    std::vector<Track> tracks; // Persistent display order, independent of IDs.
    std::vector<Bus> buses;
    BusId master {};
    std::vector<PluginState> pluginStates;
    std::vector<AudioAsset> assets;
    ClipLibrary clips;
    std::vector<Placement> arrangement;
    std::vector<Scene> scenes;
    std::shared_ptr<const LegacyPattern> legacy;
    // Retired IDs remain reserved. Older schema-1 projects derive these from their live IDs.
    std::uint32_t trackIdHighWater = 0, pluginIdHighWater = 0, placementIdHighWater = 0;

    juce::Result validate() const;
    std::shared_ptr<const ProjectDocument> snapshot() const;
};

template <typename Entries, typename Id>
auto findById(const Entries& entries, Id id) noexcept -> const typename Entries::value_type*
{
    const auto found = std::find_if(entries.begin(), entries.end(), [id](const auto& entry) { return entry.id == id; });
    return found == entries.end() ? nullptr : &*found;
}
}
