#include "ProjectFile.h"
#include "LegacyStyleAdapter.h"
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace keys::project
{
namespace
{
using juce::String;
using juce::var;
using Fields = std::initializer_list<std::pair<const char*, var>>;

constexpr auto format = "keys-project";
constexpr auto maxDocumentBytes = 32 * 1024 * 1024;
constexpr std::array trackKinds { "midi", "audio" };
constexpr std::array instruments { "none", "drums", "bass", "plugin", "externalMidi" };
constexpr std::array chords { "fixed", "legacyBass" };
constexpr std::array monitoring { "off", "armed", "on" };
constexpr std::array roles { "main", "intro", "fill", "break", "ending" };
constexpr std::array quantizations { "immediate", "bar", "beat", "sceneEnd" };
constexpr std::array timebases { "ticks", "samples" };

var object(Fields fields)
{
    var result(new juce::DynamicObject());
    for (const auto& [key, value] : fields)
        result.getDynamicObject()->setProperty(key, value);
    return result;
}

template <typename T, typename Encode>
var array(const std::vector<T>& entries, Encode encode)
{
    juce::Array<var> result;
    for (const auto& entry : entries)
        result.add(encode(entry));
    return result;
}

template <typename Id>
var number(Id id) { return static_cast<juce::int64>(id); }

template <typename Enum, std::size_t N>
var name(Enum value, const std::array<const char*, N>& names)
{
    return names.at(static_cast<std::size_t>(value));
}

var encodeMixer(const Mixer& mixer)
{
    return object({ {"gain", mixer.gain}, {"pan", mixer.pan}, {"mute", mixer.mute}, {"solo", mixer.solo} });
}

var encodePlugin(const PluginSlot& slot)
{
    return object({ {"id", number(slot.id)}, {"format", slot.format}, {"identifier", slot.identifier},
                    {"version", slot.version}, {"state", number(slot.state)}, {"bypass", slot.bypass},
                    {"name", slot.name}, {"vendor", slot.vendor}, {"previewDrums", slot.previewDrums} });
}

var encodeTrack(const Track& track)
{
    return object({ {"id", number(track.id)}, {"name", track.name}, {"kind", name(track.kind, trackKinds)},
                    {"instrument", name(track.instrument, instruments)}, {"chord", name(track.chord, chords)},
                    {"output", number(track.output)}, {"mixer", encodeMixer(track.mixer)},
                    {"midiInput", track.midiInput}, {"midiOutput", track.midiOutput}, {"midiChannel", track.midiChannel},
                    {"audioInput", track.audioInput}, {"audioChannels", track.audioChannels},
                    {"instrumentSlot", track.instrumentSlot ? encodePlugin(*track.instrumentSlot) : var{}},
                    {"inserts", array(track.inserts, encodePlugin)},
                    {"monitoring", name(track.monitoring, monitoring)}, {"armed", track.armed} });
}

var encodeRevision(const ClipRevision& revision)
{
    var source;
    if (const auto* midi = std::get_if<MidiSource>(revision.data.get()))
    {
        source = object({ {"kind", "midi"}, {"notes", array(midi->notes, [](const MidiNote& note)
        {
            return object({ {"id", number(note.id)}, {"tick", number(note.tick)}, {"length", number(note.length)},
                            {"channel", note.channel}, {"pitch", note.pitch}, {"velocity", note.velocity} });
        })}, {"events", array(midi->events, [](const MidiChannelEvent& event)
        {
            return object({ {"id", number(event.id)}, {"tick", number(event.tick)}, {"status", event.status},
                            {"data1", event.data1}, {"data2", event.data2} });
        })} });
    }
    else if (const auto* audio = std::get_if<AudioSource>(revision.data.get()))
        source = object({ {"kind", "audio"}, {"asset", number(audio->asset)} });
    else
        source = object({ {"kind", "legacy"}, {"lane", std::get<LegacySource>(*revision.data).lane == LegacyLane::drums
                                                                   ? "drums" : "bass"} });
    return object({ {"id", number(revision.id)}, {"length", number(revision.length)}, {"source", source} });
}

var encodeScene(const Scene& scene)
{
    return object({ {"id", number(scene.id)}, {"name", scene.name}, {"role", name(scene.role, roles)},
                    {"quantization", name(scene.quantization, quantizations)}, {"lengthTicks", number(scene.lengthTicks)},
                    {"parent", number(scene.parent)},
                    {"legacySection", scene.legacySection ? var{sectionNames[*scene.legacySection]} : var{}},
                    {"slots", array(scene.slots, [](const SceneSlot& slot)
    {
        auto result = object({ {"track", number(slot.track)} });
        auto& fields = *result.getDynamicObject();
        if (const auto* play = std::get_if<PlayClip>(&slot.action))
        {
            fields.setProperty("action", "PLAY_CLIP");
            fields.setProperty("instance", number(play->instance));
        }
        else if (std::holds_alternative<Continue>(slot.action))
            fields.setProperty("action", "CONTINUE");
        else if (std::holds_alternative<Stop>(slot.action))
            fields.setProperty("action", "STOP");
        else
            fields.setProperty("action", "INHERIT");
        return result;
    })} });
}

var encode(const ProjectDocument& project)
{
    return object({
        {"format", format}, {"version", ProjectDocument::schemaVersion}, {"master", number(project.master)},
        {"trackIdHighWater", number(project.trackIdHighWater)}, {"pluginIdHighWater", number(project.pluginIdHighWater)},
        {"placementIdHighWater", number(project.placementIdHighWater)},
        {"tracks", array(project.tracks, encodeTrack)},
        {"buses", array(project.buses, [](const Bus& bus)
        {
            return object({ {"id", number(bus.id)}, {"name", bus.name}, {"output", number(bus.output)},
                            {"channels", bus.channels}, {"mixer", encodeMixer(bus.mixer)},
                            {"inserts", array(bus.inserts, encodePlugin)} });
        })},
        {"pluginStates", array(project.pluginStates, [](const PluginState& state)
        {
            return object({ {"id", number(state.id)}, {"base64", juce::Base64::toBase64(state.bytes.getData(), state.bytes.getSize())} });
        })},
        {"assets", array(project.assets, [](const AudioAsset& asset)
        {
            return object({ {"id", number(asset.id)}, {"media", asset.mediaReference}, {"frames", number(asset.frames)},
                            {"sampleRate", number(asset.sampleRate)}, {"channels", asset.channels} });
        })},
        {"contents", array(project.clips.contents, [](const ClipContent& content)
        {
            return object({ {"id", number(content.id)}, {"name", content.name}, {"current", number(content.current)}, {"midiIdHighWater", number(content.midiIdHighWater)},
                            {"revisions", array(content.revisions, [](const auto& revision) { return encodeRevision(*revision); })} });
        })},
        {"instances", array(project.clips.instances, [](const ClipInstance& instance)
        {
            return object({ {"id", number(instance.id)}, {"content", number(instance.content)}, {"offset", number(instance.offset)},
                            {"length", number(instance.length)}, {"loop", instance.loop} });
        })},
        {"arrangement", array(project.arrangement, [](const Placement& placement)
        {
            return object({ {"id", number(placement.id)}, {"track", number(placement.track)},
                            {"instance", number(placement.instance)}, {"start", number(placement.start)},
                            {"timebase", name(placement.timebase, timebases)} });
        })},
        {"scenes", array(project.scenes, encodeScene)},
        {"legacyPattern", project.legacy ? LegacyStyleAdapter::encodePattern(*project.legacy) : var{}}
    });
}

[[noreturn]] void malformed(const String& message) { throw std::runtime_error(message.toStdString()); }

class Field
{
public:
    explicit Field(const var& v, String label = "project") : value(v), path(std::move(label)) {}

    Field operator[](const char* key) const
    {
        const auto* fields = value.getDynamicObject();
        if (!fields || !fields->hasProperty(key))
            malformed(path + ": missing field " + key);
        return Field{fields->getProperty(key), path + "." + key};
    }

    bool has(const char* key) const { return value.isObject() && value.getDynamicObject()->hasProperty(key); }

    const var& raw() const { return value; }
    bool isNull() const { return value.isVoid(); }

    String text() const
    {
        if (!value.isString())
            malformed(path + ": expected text");
        return value.toString();
    }

    template <typename T = std::uint32_t>
    T integer() const
    {
        if (!value.isInt() && !value.isInt64())
            malformed(path + ": expected integer");
        const auto result = static_cast<juce::int64>(value);
        constexpr juce::int64 maximum = std::is_same_v<T, int>
            ? static_cast<juce::int64>(std::numeric_limits<int>::max())
            : static_cast<juce::int64>(std::numeric_limits<std::uint32_t>::max());
        if (result < 0 || result > maximum)
            malformed(path + ": integer out of range");
        return static_cast<T>(result);
    }

    double decimal() const
    {
        if (!value.isDouble() && !value.isInt() && !value.isInt64())
            malformed(path + ": expected number");
        return static_cast<double>(value);
    }

    bool flag() const
    {
        if (!value.isBool())
            malformed(path + ": expected boolean");
        return static_cast<bool>(value);
    }

    template <typename Enum, std::size_t N>
    Enum choice(const std::array<const char*, N>& names) const
    {
        const auto label = text();
        for (std::size_t i = 0; i < names.size(); ++i)
            if (label == names[i])
                return static_cast<Enum>(i);
        malformed(path + ": unknown value " + label);
    }

    template <typename Decode>
    auto list(Decode decode) const -> std::vector<decltype(decode(*this))>
    {
        const auto* entries = value.getArray();
        if (!entries)
            malformed(path + ": expected array");
        std::vector<decltype(decode(*this))> result;
        result.reserve(static_cast<std::size_t>(entries->size()));
        for (int i = 0; i < entries->size(); ++i)
            result.push_back(decode(Field{entries->getReference(i), path + "[" + String(i) + "]"}));
        return result;
    }

private:
    const var& value;
    String path;
};

Mixer decodeMixer(const Field& mixer)
{
    return { mixer["gain"].decimal(), mixer["pan"].decimal(), mixer["mute"].flag(), mixer["solo"].flag() };
}

PluginSlot decodePlugin(const Field& slot)
{
    return { slot["id"].integer<PluginId>(), slot["format"].text(), slot["identifier"].text(),
             slot["version"].text(), slot["state"].integer<PluginStateId>(), slot["bypass"].flag(),
             slot.has("name") ? slot["name"].text() : juce::String{},
             slot.has("vendor") ? slot["vendor"].text() : juce::String{},
             slot.has("previewDrums") && slot["previewDrums"].flag() };
}

Track decodeTrack(const Field& field)
{
    Track track;
    track.id = field["id"].integer<TrackId>();
    track.name = field["name"].text();
    track.kind = field["kind"].choice<TrackKind>(trackKinds);
    track.instrument = field["instrument"].choice<Instrument>(instruments);
    track.chord = field["chord"].choice<ChordMode>(chords);
    track.output = field["output"].integer<BusId>();
    track.mixer = decodeMixer(field["mixer"]);
    track.midiInput = field["midiInput"].text();
    track.midiOutput = field["midiOutput"].text();
    track.midiChannel = field["midiChannel"].integer<int>();
    track.audioInput = field["audioInput"].integer<int>();
    track.audioChannels = field["audioChannels"].integer<int>();
    const auto instrument = field["instrumentSlot"];
    if (!instrument.isNull())
        track.instrumentSlot = decodePlugin(instrument);
    track.inserts = field["inserts"].list(decodePlugin);
    if (field.has("monitoring"))
        track.monitoring = field["monitoring"].choice<MonitorMode>(monitoring);
    if (field.has("armed"))
        track.armed = field["armed"].flag();
    return track;
}

std::shared_ptr<const ClipRevision> decodeRevision(const Field& field)
{
    const auto source = field["source"];
    const auto kind = source["kind"].text();
    ClipData data;
    if (kind == "midi")
        data = MidiSource{source["notes"].list([](const Field& note)
        {
            return MidiNote{ note["id"].integer(), note["tick"].integer(), note["length"].integer(),
                             note["channel"].integer<int>(), note["pitch"].integer<int>(), note["velocity"].integer<int>() };
        }), source["events"].list([](const Field& event)
        {
            return MidiChannelEvent{ event["id"].integer(), event["tick"].integer(), event["status"].integer<int>(),
                                     event["data1"].integer<int>(), event["data2"].integer<int>() };
        })};
    else if (kind == "audio")
        data = AudioSource{source["asset"].integer<AssetId>()};
    else if (kind == "legacy")
        data = LegacySource{source["lane"].choice<LegacyLane>(std::array{"drums", "bass"})};
    else
        malformed("Unknown clip source kind: " + kind);
    return std::make_shared<const ClipRevision>(field["id"].integer<RevisionId>(), field["length"].integer(), std::move(data));
}

Scene decodeScene(const Field& field)
{
    Scene scene;
    scene.id = field["id"].integer<SceneId>();
    scene.name = field["name"].text();
    scene.role = field["role"].choice<SceneRole>(roles);
    scene.quantization = field["quantization"].choice<Quantization>(quantizations);
    scene.lengthTicks = field["lengthTicks"].integer();
    scene.parent = field["parent"].integer<SceneId>();
    if (!field["legacySection"].isNull())
        scene.legacySection = field["legacySection"].choice<Section>(sectionNames);
    scene.slots = field["slots"].list([](const Field& slot)
    {
        const auto track = slot["track"].integer<TrackId>();
        const auto action = slot["action"].text();
        if (action == "PLAY_CLIP")
            return SceneSlot{track, PlayClip{slot["instance"].integer<InstanceId>()}};
        if (action == "CONTINUE")
            return SceneSlot{track, Continue{}};
        if (action == "STOP")
            return SceneSlot{track, Stop{}};
        if (action == "INHERIT")
            return SceneSlot{track, Inherit{}};
        malformed("Unknown scene slot action: " + action);
    });
    return scene;
}

ProjectDocument decode(const var& value)
{
    const Field root(value);
    if (root["format"].text() != format || root["version"].integer<int>() != ProjectDocument::schemaVersion)
        malformed("Unsupported Keys project format or version");
    ProjectDocument project;
    project.master = root["master"].integer<BusId>();
    if (root.has("trackIdHighWater"))
        project.trackIdHighWater = root["trackIdHighWater"].integer();
    if (root.has("pluginIdHighWater"))
        project.pluginIdHighWater = root["pluginIdHighWater"].integer();
    if (root.has("placementIdHighWater"))
        project.placementIdHighWater = root["placementIdHighWater"].integer();
    project.tracks = root["tracks"].list(decodeTrack);
    project.buses = root["buses"].list([](const Field& bus)
    {
        return Bus{ bus["id"].integer<BusId>(), bus["name"].text(), bus["output"].integer<BusId>(),
                    bus["channels"].integer<int>(), decodeMixer(bus["mixer"]), bus["inserts"].list(decodePlugin) };
    });
    project.pluginStates = root["pluginStates"].list([](const Field& state)
    {
        juce::MemoryBlock payload;
        juce::MemoryOutputStream output(payload, false);
        if (!juce::Base64::convertFromBase64(output, state["base64"].text()))
            malformed("Malformed plugin state base64");
        output.flush();
        return PluginState{state["id"].integer<PluginStateId>(), std::move(payload)};
    });
    project.assets = root["assets"].list([](const Field& asset)
    {
        return AudioAsset{ asset["id"].integer<AssetId>(), asset["media"].text(), asset["frames"].integer(),
                           asset["sampleRate"].integer(), asset["channels"].integer<int>() };
    });
    project.clips.contents = root["contents"].list([](const Field& content)
    {
        return ClipContent{ content["id"].integer<ContentId>(), content["name"].text(),
                            content["current"].integer<RevisionId>(), content["revisions"].list(decodeRevision),
                            content.has("midiIdHighWater") ? content["midiIdHighWater"].integer() : 0 };
    });
    project.clips.instances = root["instances"].list([](const Field& instance)
    {
        return ClipInstance{ instance["id"].integer<InstanceId>(), instance["content"].integer<ContentId>(),
                             instance["offset"].integer(), instance["length"].integer(), instance["loop"].flag() };
    });
    project.arrangement = root["arrangement"].list([](const Field& placement)
    {
        return Placement{ placement["id"].integer<PlacementId>(), placement["track"].integer<TrackId>(),
                          placement["instance"].integer<InstanceId>(), placement["start"].integer(),
                          placement["timebase"].choice<Timebase>(timebases) };
    });
    project.scenes = root["scenes"].list(decodeScene);
    const auto legacy = root["legacyPattern"];
    if (!legacy.isNull())
    {
        project.legacy = LegacyStyleAdapter::decodePattern(legacy.raw());
        if (!project.legacy)
            malformed("Malformed legacy pattern payload");
    }
    return project;
}

juce::Result checkJsonEnvelope(const String& text)
{
    // JUCE's parser reads one value recursively. Bound its nesting and ensure
    // that it cannot silently accept a second value after the root object.
    auto cursor = text.getCharPointer().findEndOfWhitespace();
    if (*cursor != '{')
        return juce::Result::fail("Expected a JSON object");
    int depth = 0;
    bool quoted = false;
    while (!cursor.isEmpty())
    {
        const auto c = cursor.getAndAdvance();
        if (quoted && c == '\\' && !cursor.isEmpty())
            ++cursor;
        else if (c == '"')
            quoted = !quoted;
        else if (!quoted && (c == '{' || c == '['))
        {
            if (++depth > 64)
                return juce::Result::fail("JSON nesting exceeds 64 levels");
        }
        else if (!quoted && (c == '}' || c == ']'))
        {
            if (--depth == 0)
                return cursor.findEndOfWhitespace().isEmpty() ? juce::Result::ok()
                    : juce::Result::fail("Unexpected data after the JSON object");
        }
    }
    return juce::Result::fail("Incomplete JSON object");
}

juce::Result readJson(const juce::File& file, var& value)
{
    juce::FileInputStream input(file);
    if (!input.openedOk())
        return input.getStatus();
    const auto length = input.getTotalLength();
    if (length <= 0 || length > maxDocumentBytes)
        return juce::Result::fail("Document is empty or exceeds the 32 MiB limit");
    juce::MemoryBlock bytes;
    if (input.readIntoMemoryBlock(bytes, maxDocumentBytes + 1) != static_cast<std::size_t>(length) || input.getStatus().failed())
        return juce::Result::fail("Could not read complete document");
    const auto text = String::createStringFromData(bytes.getData(), static_cast<int>(bytes.getSize()));
    if (const auto envelope = checkJsonEnvelope(text); envelope.failed())
        return envelope;
    return juce::JSON::parse(text, value);
}
}

ProjectLoadResult loadProject(const juce::File& file)
{
    if (!file.hasFileExtension("keysproject"))
        return {{}, "Expected a .keysproject file"};
    var value;
    if (const auto read = readJson(file, value); read.failed())
        return {{}, read.getErrorMessage()};
    try
    {
        auto project = decode(value);
        if (const auto validation = project.validate(); validation.failed())
            return {{}, validation.getErrorMessage()};
        return {std::move(project), {}};
    }
    catch (const std::runtime_error& error)
    {
        return {{}, String::fromUTF8(error.what())};
    }
}

ProjectLoadResult importLegacyStyle(const juce::File& file)
{
    if (!file.hasFileExtension("keysstyle"))
        return {{}, "Expected a .keysstyle file"};
    var value;
    if (const auto read = readJson(file, value); read.failed())
        return {{}, read.getErrorMessage()};
    auto project = LegacyStyleAdapter::decode(value);
    if (!project)
        return {{}, "Invalid legacy style schema, bar data, notes or section assignment"};
    return {std::move(project), {}};
}

juce::Result saveProject(const juce::File& file, const ProjectDocument& project)
{
    if (!file.hasFileExtension("keysproject"))
        return juce::Result::fail("Save requires a .keysproject destination");
    if (!file.getParentDirectory().isDirectory() || file.isDirectory())
        return juce::Result::fail("Project destination must be a file in an existing directory");
    if (const auto validation = project.validate(); validation.failed())
        return validation;

    const auto json = juce::JSON::toString(encode(project));
    if (json.getNumBytesAsUTF8() > maxDocumentBytes)
        return juce::Result::fail("Encoded project exceeds the 32 MiB limit");

    const juce::TemporaryFile temporary(file);
    {
        juce::FileOutputStream output(temporary.getFile());
        if (!output.openedOk())
            return output.getStatus();
        if (!output.write(json.toRawUTF8(), json.getNumBytesAsUTF8()))
            return juce::Result::fail("Could not write temporary project");
        output.flush();
        if (output.getStatus().failed())
            return output.getStatus();
    }
    // The temporary file is beside the target. A rename failure leaves the
    // previous file alone, with no fallback that copies bytes over it.
    const auto utf8Path = [](const juce::File& target)
    {
        const auto& path = target.getFullPathName();
        const auto* utf8 = path.toRawUTF8();
        return std::filesystem::path(std::u8string(utf8, utf8 + path.getNumBytesAsUTF8()));
    };
    std::error_code error;
    std::filesystem::rename(utf8Path(temporary.getFile()), utf8Path(file), error);
    return error ? juce::Result::fail("Could not replace project: " + String(error.message())) : juce::Result::ok();
}
}
