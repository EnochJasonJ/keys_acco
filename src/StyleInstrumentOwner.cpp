#include "StyleInstrumentOwner.h"
#include "StylePartsFile.h"
#include "plugins/PluginIdentity.h"

namespace keys
{
namespace
{
class PartEditor final : public juce::DocumentWindow
{
public:
    PartEditor(const juce::String& title, plugins::HostedInstrument::Editor content)
        : DocumentWindow(title, juce::Colours::darkgrey, closeButton), editor(std::move(content))
    {
        setUsingNativeTitleBar(true);
        setContentNonOwned(editor.get(), true);
        centreWithSize(getWidth(), getHeight());
    }
    ~PartEditor() override { clearContentComponent(); }
    void closeButtonPressed() override { setVisible(false); }
private:
    plugins::HostedInstrument::Editor editor;
};
}

StyleInstrumentOwner::StyleInstrumentOwner(DeviceRender& output, Arranger& source, LiveControls& controls,
    const StyleTimeline& document, Lookup find)
    : device(output), arranger(source), live(controls), style(document), lookup(std::move(find)) {}

StyleInstrumentOwner::~StyleInstrumentOwner()
{
    lifetime.reset();
    detach();
    live.waitForArrangerParts.store(false, std::memory_order_release);
}

void StyleInstrumentOwner::detach()
{
    if (!renderer)
        return;
    live.waitForArrangerParts.store(optedIn && style.parts.enhanced(), std::memory_order_release);
    device.setArranger(&arranger);
    renderer.reset();
}

void StyleInstrumentOwner::refresh(const StyleTimeline* previous, PartId replaced)
{
    detach();
    ++generation;
    auto oldSlots = std::move(slots);
    slots.clear();
    config = device.configuration();
    planRejected = false;
    live.waitForArrangerParts.store(optedIn && style.parts.enhanced(), std::memory_order_release);
    const auto preset = [](const StyleTimeline& data, PartId id) -> std::span<const std::uint8_t>
    {
        const auto entry = std::find_if(data.parts.states.begin(), data.parts.states.end(),
            [id](const auto& value) { return id == value.id; });
        return entry == data.parts.states.end() ? std::span<const std::uint8_t>{} : std::span(entry->bytes);
    };
    for (unsigned section = 0; section < sectionCount; ++section)
        for (const auto& part : style.parts.sections[section])
            if (part.instrument == PartInstrument::hosted)
            {
                if (previous && part.id != replaced)
                {
                    auto old = oldSlots.find(part.id);
                    const auto& entries = previous->parts.sections[section];
                    const auto prior = std::find_if(entries.begin(), entries.end(),
                        [&](const auto& entry) { return entry.id == part.id; });
                    if (old != oldSlots.end() && prior != entries.end() && old->second.instrument
                        && old->second.device == config && prior->format == part.format
                        && prior->identifier == part.identifier && prior->bypass == part.bypass
                        && std::ranges::equal(preset(*previous, part.id), preset(style, part.id)))
                    {
                        slots.insert(oldSlots.extract(old));
                        continue;
                    }
                }
                auto& slot = slots[part.id];
                if (part.bypass)
                    slot.state = "bypassed";
            }
}

void StyleInstrumentOwner::setEnabled(bool enabled)
{
    if (!enabled)
    {
        optedIn = false;
        detach();
        live.waitForArrangerParts.store(false, std::memory_order_release);
        return;
    }
    optedIn = true;
    if (slots.empty())
    {
        refresh();
        return;
    }
    live.waitForArrangerParts.store(style.parts.enhanced(), std::memory_order_release);
    detach();
    planRejected = false;
    for (auto& [id, slot] : slots)
    {
        if (slot.instrument && slot.instrument->playbackFailed())
        {
            slot.retire();
            slot.state = "pending";
        }
        if (slot.state == "unavailable" || slot.state == "failed" || slot.state == "incompatible")
            slot.state = "pending";
        if (slot.state == "pending")
            slot.error.clear();
    }
}

juce::Result StyleInstrumentOwner::retry(PartId id)
{
    const auto found = slots.find(id);
    if (found == slots.end())
        return juce::Result::fail("This instrument is no longer in the style");
    auto& slot = found->second;
    if (slot.state != "unavailable" && slot.state != "incompatible" && slot.state != "failed"
        && !(renderer && renderer->failed(id)))
        return juce::Result::fail("This instrument does not need a retry");
    detach();
    slot.retire();
    slot.state = "pending";
    slot.error.clear();
    planRejected = false;
    return juce::Result::ok();
}

int StyleInstrumentOwner::pending() const
{
    return static_cast<int>(std::count_if(slots.begin(), slots.end(), [](const auto& item)
    { return item.second.state == "pending"; }));
}

void StyleInstrumentOwner::service()
{
    if (!optedIn || live.isPlaying() || live.recording.load(std::memory_order_acquire))
        return;
    if (config != device.configuration())
    {
        if (!live.beginStyleEdit())
            return;
        detach();
        for (auto& [id, slot] : slots)
        {
            if (slot.instrument)
            {
                try
                {
                    juce::MemoryBlock current;
                    slot.instrument->processor().getStateInformation(current);
                    if (current.getSize() <= style::maxStateBytes)
                        slot.reprepareState = std::move(current);
                }
                catch (...) {} // The saved state is still available.
                slot.retire();
            }
            if (slot.state != "bypassed")
            {
                slot.state = "pending";
                slot.error.clear();
            }
        }
        ++generation;
        config = device.configuration();
        planRejected = false;
        live.endStyleEdit();
    }
    if (!config.rate || !config.frames || loading || renderer || planRejected)
        return;

    for (const auto& section : style.parts.sections)
        for (const auto& part : section)
        {
            if (part.instrument != PartInstrument::hosted)
                continue;
            auto& slot = slots.at(part.id);
            if (slot.state != "pending")
                continue;
            const juce::String format(part.format), id(part.identifier);
            juce::PluginDescription description;
            const auto xml = juce::parseXML(lookup(format, id));
            if (!xml || !description.loadFromXml(*xml) || !description.isInstrument
                || description.pluginFormatName != (format == "AU" ? "AudioUnit" : "VST3")
                || plugins::stableIdentifier(description) != id)
            {
                slot.state = "unavailable";
                continue;
            }

            const auto saved = std::find_if(style.parts.states.begin(), style.parts.states.end(),
                [&](const auto& item) { return item.id == part.state; });
            const auto state = slot.reprepareState ? *slot.reprepareState : saved == style.parts.states.end()
                ? juce::MemoryBlock{} : juce::MemoryBlock(saved->bytes.data(), saved->bytes.size());
            const auto capacity = std::min(config.frames, unsigned(engine::maxFrames));
            loading = true;
            plugins::loadPlugin({{format, id}, description, double(config.rate), int(capacity), true, state},
                [this, weak = std::weak_ptr<bool>(lifetime), ticket = generation, preparedDevice = config,
                 partId = part.id, capacity](plugins::PluginLoadResult result)
                {
                    if (weak.expired())
                        return;
                    loading = false;
                    if (ticket != generation || preparedDevice != device.configuration())
                        return;
                    auto& destination = slots.at(partId);
                    if (!result.lease)
                    {
                        destination.state = result.status == plugins::PluginLoadStatus::missing ? "unavailable" : "failed";
                        destination.error = result.error;
                        return;
                    }
                    const auto& processor = result.lease->processor();
                    const auto channels = processor.getTotalNumOutputChannels();
                    if (processor.producesMidi() || processor.getTotalNumInputChannels() != 0 || (channels != 1 && channels != 2))
                    {
                        destination.state = "incompatible";
                        destination.error = "Unsupported instrument layout or MIDI output";
                        return;
                    }
                    try
                    {
                        destination.instrument = std::make_unique<plugins::HostedInstrument>(
                            std::move(result.lease), preparedDevice.rate, capacity);
                        destination.instrument->processor().addListener(&destination);
                        destination.device = preparedDevice;
                        destination.state = "ready";
                        destination.reprepareState.reset();
                    }
                    catch (...)
                    {
                        destination.state = "failed";
                        destination.error = "Could not prepare instrument buffers";
                    }
                });
            return;
        }

    std::vector<engine::ArrangerPartRenderer::Binding> bindings;
    for (const auto& [id, slot] : slots)
        if (slot.instrument)
            bindings.push_back({id, slot.instrument.get()});
    auto prepared = engine::ArrangerPartRenderer::prepare(arranger, live, style, config.rate, config.frames, bindings);
    if (!prepared)
    {
        planRejected = true;
        return;
    }
    if (!live.beginStyleEdit())
        return;
    renderer = std::move(prepared);
    device.setArranger(renderer.get());
    live.waitForArrangerParts.store(false, std::memory_order_release);
    live.endStyleEdit();
}

juce::var StyleInstrumentOwner::status() const
{
    juce::var result(new juce::DynamicObject);
    juce::Array<juce::var> entries;
    for (const auto& [id, slot] : slots)
    {
        juce::var entry(new juce::DynamicObject);
        entry.getDynamicObject()->setProperty("id", static_cast<juce::int64>(id));
        entry.getDynamicObject()->setProperty("state", renderer && renderer->failed(id) ? "failed" : slot.state);
        entry.getDynamicObject()->setProperty("error", slot.error);
        entries.add(std::move(entry));
    }
    auto* object = result.getDynamicObject();
    object->setProperty("enabled", optedIn);
    object->setProperty("attached", renderer != nullptr && config == device.configuration());
    object->setProperty("pending", pending());
    object->setProperty("planRejected", planRejected);
    object->setProperty("parts", entries);
    return result;
}

juce::Result StyleInstrumentOwner::editor(PartId id)
{
    const auto found = slots.find(id);
    if (found == slots.end() || !found->second.instrument)
        return juce::Result::fail("Instrument is unavailable");
    auto& slot = found->second;
    try
    {
        if (!slot.editor)
            slot.editor = std::make_unique<PartEditor>(slot.instrument->processor().getName(), slot.instrument->createEditor());
        slot.editor->setVisible(true);
        slot.editor->toFront(true);
        return juce::Result::ok();
    }
    catch (...)
    {
        return juce::Result::fail("Could not open instrument editor");
    }
}

bool StyleInstrumentOwner::edited() const noexcept
{
    return std::any_of(slots.begin(), slots.end(), [](const auto& item)
    {
        const auto& slot = item.second;
        return slot.revision.load(std::memory_order_relaxed) != slot.savedRevision;
    });
}

void StyleInstrumentOwner::markSaved() noexcept
{
    for (auto& [id, slot] : slots)
        if (slot.instrument && !slot.instrument->playbackFailed())
            slot.savedRevision = slot.snapshotRevision;
}

juce::Result StyleInstrumentOwner::capture(StyleTimeline& candidate)
{
    if (slots.empty())
        return juce::Result::ok();
    if (!live.beginStyleEdit())
        return juce::Result::fail("Stop Live Arranger before saving hosted state");
    detach();
    live.endStyleEdit();
    for (auto& [id, slot] : slots)
    {
        if (!slot.instrument || slot.instrument->playbackFailed())
            continue;
        slot.snapshotRevision = slot.revision.load(std::memory_order_relaxed);
        juce::MemoryBlock bytes;
        try
        {
            slot.instrument->processor().getStateInformation(bytes);
        }
        catch (...)
        {
            return juce::Result::fail("Could not capture instrument state");
        }
        if (bytes.getSize() > style::maxStateBytes)
            return juce::Result::fail("Instrument state exceeds 4 MiB");
        for (auto& section : candidate.parts.sections)
            for (auto& part : section)
                if (part.id == id)
                {
                    std::erase_if(candidate.parts.states, [id](const auto& saved) { return saved.id == id; });
                    part.state = {};
                    if (!bytes.isEmpty())
                    {
                        const auto* data = static_cast<const std::uint8_t*>(bytes.getData());
                        candidate.parts.states.push_back({id, {data, data + bytes.getSize()}});
                        part.state = id;
                    }
                }
    }
    return juce::Result::ok();
}
}
