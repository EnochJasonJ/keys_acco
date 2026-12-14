#include "PluginRegistry.h"
#include <algorithm>
#include <set>

namespace keys::plugins
{
namespace
{
juce::Array<juce::var> browserItems(const juce::Array<juce::var>& plugins)
{
    juce::Array<juce::var> result;
    for (const auto& item : plugins)
        result.add(object({{"format", item["format"]}, {"id", item["id"]}, {"name", item["name"]},
            {"vendor", item["vendor"]}, {"instrument", item["instrument"]}, {"location", item["location"]}}));
    return result;
}

bool validFailure(const juce::var& value)
{
    return value["format"].isString() && supported(value["format"].toString())
        && value["candidate"].isString() && value["error"].isString();
}
}
PluginRegistry::PluginRegistry(juce::File helper, juce::File file)
    : scanner(std::move(helper)), cache(std::move(file))
{
    // Cache read is lazy at workspace construction and bounded independently of scanning.
    if (!cache.existsAsFile())
        return;
    if (cache.getSize() <= static_cast<juce::int64>(maxReplyBytes))
        if (const auto parsed = parseReply(cache.loadFileAsString()))
        {
            const auto& items = *(*parsed)["items"].getArray();
            if (static_cast<bool>((*parsed)["ok"]))
            {
                std::set<std::pair<juce::String, juce::String>> identities;
                for (const auto& item : items)
                    if (validMetadata(item) && identities.emplace(item["format"].toString(), item["id"].toString()).second)
                        plugins.add(item);
                if (plugins.size() != items.size())
                    cacheError = "Some invalid or duplicate catalogue entries were skipped.";
                displayItems = browserItems(plugins);
                if (const auto* cachedFailures = (*parsed)["failures"].getArray())
                    if (cachedFailures->size() <= maxItems + 2 && std::all_of(cachedFailures->begin(), cachedFailures->end(), validFailure))
                        failures = *cachedFailures;
                cached = true;
                return;
            }
        }
    cacheError = "The plugin cache is incompatible or invalid. Scan to rebuild it.";
}

PluginRegistry::~PluginRegistry()
{
    worker.request_stop();
    if (worker.joinable())
        worker.join();
}

bool PluginRegistry::startScan()
{
    {
        const std::scoped_lock guard(mutex);
        if (running)
            return false;
        running = true;
        completed = total = 0;
        candidate.clear();
        cacheError.clear();
        failures.clearQuick();
    }
    worker = std::jthread([this](std::stop_token stop) { run(stop); });
    return true;
}

juce::var PluginRegistry::status() const
{
    const std::scoped_lock guard(mutex);
    return object({{"ok", true}, {"version", protocolVersion}, {"running", running}, {"cached", cached},
        {"completed", completed}, {"total", total}, {"candidate", candidate}, {"cacheError", cacheError},
        {"revision", revision}, {"items", displayItems}, {"failures", failures}});
}

juce::String PluginRegistry::descriptionFor(const juce::String& format, const juce::String& id, bool instrument) const
{
    const std::scoped_lock guard(mutex);
    for (const auto& plugin : plugins)
        if (plugin["format"].toString() == format && plugin["id"].toString() == id
            && static_cast<bool>(plugin["instrument"]) == instrument)
            return plugin["description"].toString();
    return {};
}

void PluginRegistry::run(std::stop_token stop)
{
    using namespace std::chrono_literals;
    std::set<std::pair<juce::String, juce::String>> candidates;
    const auto fail = [&](const juce::String& format, const juce::String& path, const juce::String& error)
    {
        const std::scoped_lock guard(mutex);
        failures.add(object({{"format", format}, {"candidate", path}, {"error", error}}));
    };

    std::set<juce::String> unavailableFormats;
    for (const juce::String format : {"VST3", "AU"})
    {
        if (stop.stop_requested())
            break;
        const auto reply = runScanner(scanner, {"1", "enumerate", format}, 15s, stop);
        if (!static_cast<bool>(reply["ok"]))
        {
            unavailableFormats.insert(format);
            fail(format, {}, reply["error"].toString());
            continue;
        }
        for (const auto& path : *reply["items"].getArray())
        {
            if (candidates.size() >= maxItems)
                break;
            if (path.isString() && validCandidate(format, path.toString()))
                candidates.emplace(format, path.toString());
        }
    }
    {
        const std::scoped_lock guard(mutex);
        total = static_cast<int>(candidates.size());
    }

    juce::Array<juce::var> found;
    std::set<std::pair<juce::String, juce::String>> identities;
    size_t metadataBytes = 0;
    for (const auto& [format, path] : candidates)
    {
        if (stop.stop_requested())
            break;
        {
            const std::scoped_lock guard(mutex);
            candidate = path;
        }
        const auto reply = runScanner(scanner, {"1", "inspect", format, path}, 12s, stop);
        const auto& items = *reply["items"].getArray();
        if (!static_cast<bool>(reply["ok"]))
            fail(format, path, reply["error"].toString());
        else if (items.isEmpty() || !std::all_of(items.begin(), items.end(), [&](const auto& item)
                 { return validMetadata(item) && item["format"].toString() == format && item["location"].toString() == path; }))
            fail(format, path, "Invalid plugin metadata");
        else
            for (const auto& item : items)
            {
                const auto bytes = juce::JSON::toString(item, true).getNumBytesAsUTF8();
                if (found.size() < maxItems && bytes + metadataBytes < maxReplyBytes
                    && identities.emplace(format, item["id"].toString()).second)
                {
                    found.add(item);
                    metadataBytes += bytes;
                }
            }
        const std::scoped_lock guard(mutex);
        ++completed;
    }

    if (!stop.stop_requested() && unavailableFormats.size() < 2)
    {
        {
            const std::scoped_lock guard(mutex);
            for (const auto& item : plugins)
                if (found.size() < maxItems && unavailableFormats.contains(item["format"].toString()))
                    found.add(item);
        }
        auto snapshot = envelope(true, found);
        {
            const std::scoped_lock guard(mutex);
            snapshot.getDynamicObject()->setProperty("failures", failures);
        }
        auto display = browserItems(found);
        const auto encoded = juce::JSON::toString(snapshot, true);
        const bool saved = encoded.getNumBytesAsUTF8() <= maxReplyBytes && cache.getParentDirectory().createDirectory().wasOk()
            && cache.replaceWithText(encoded);
        const std::scoped_lock guard(mutex);
        plugins = std::move(found);
        displayItems = std::move(display);
        ++revision;
        cached = saved;
        if (!saved)
            cacheError = "Scan completed, but the plugin cache could not be saved.";
    }
    const std::scoped_lock guard(mutex);
    candidate.clear();
    running = false;
}
}
