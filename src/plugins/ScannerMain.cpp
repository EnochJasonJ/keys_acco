#include "ScannerProtocol.h"
#include "PluginIdentity.h"
#include <cstdio>
#include <unistd.h>

using namespace keys::plugins;

namespace
{
juce::var scan(int argc, char** argv)
{
    if ((argc != 4 && argc != 5) || juce::String(argv[1]) != "1" || !supported(argv[3]))
        return envelope(false, juce::Array<juce::var>{}, "Invalid scanner request");
    const juce::String operation(argv[2]), format(argv[3]);
    const juce::String candidate(argc == 5 ? argv[4] : "");
    if (!(operation == "enumerate" && argc == 4)
        && !(operation == "inspect" && argc == 5 && validCandidate(format, candidate)))
        return envelope(false, juce::Array<juce::var>{}, "Invalid scanner candidate");
    if (format == "VST3" && operation == "inspect" && !juce::File(candidate).exists())
        return envelope(false, juce::Array<juce::var>{}, "VST3 bundle is missing");

    juce::ScopedJuceInitialiser_GUI juceInit;
    juce::AudioPluginFormatManager manager;
    juce::addHeadlessDefaultFormatsToManager(manager);
    for (auto* implementation : manager.getFormats())
    {
        if (implementation->getName() != (format == "AU" ? "AudioUnit" : "VST3"))
            continue;
        juce::Array<juce::var> items;
        if (operation == "enumerate")
        {
            for (const auto& path : implementation->searchPathsForPlugins(
                     implementation->getDefaultLocationsToSearch(), true, false))
            {
                if (validCandidate(format, path) && items.size() < maxItems)
                    items.add(path);
            }
            return envelope(true, items);
        }

        juce::OwnedArray<juce::PluginDescription> descriptions;
        implementation->findAllTypesForFile(descriptions, candidate);
        for (const auto* description : descriptions)
        {
            auto item = object({{"format", format}, {"id", stableIdentifier(*description)},
                {"name", description->name}, {"vendor", description->manufacturerName},
                {"location", candidate}, {"instrument", description->isInstrument},
                {"description", description->createXml()->toString(juce::XmlElement::TextFormat().singleLine())}});
            if (validMetadata(item) && items.size() < maxItems)
                items.add(std::move(item));
        }
        return items.isEmpty() ? envelope(false, items, "No compatible plugin classes found") : envelope(true, items);
    }
    return envelope(false, juce::Array<juce::var>{}, "Plugin format is unavailable");
}
}

int main(int argc, char** argv)
{
    // Keep the protocol descriptor private from ordinary vendor stdout logging.
    const auto reply = dup(STDOUT_FILENO);
    if (reply < 0)
        return 2;
    fflush(stdout);
    if (dup2(STDERR_FILENO, STDOUT_FILENO) < 0)
    {
        close(reply);
        return 2;
    }
    auto result = juce::JSON::toString(scan(argc, argv), true);
    if (result.getNumBytesAsUTF8() > maxReplyBytes)
        result = juce::JSON::toString(envelope(false, juce::Array<juce::var>{}, "Scanner result exceeds the limit"), true);
    const auto* bytes = result.toRawUTF8();
    auto remaining = result.getNumBytesAsUTF8();
    while (remaining > 0)
    {
        const auto sent = write(reply, bytes, remaining);
        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            break;
        bytes += sent;
        remaining -= static_cast<size_t>(sent);
    }
    close(reply);
    return remaining == 0 ? 0 : 2;
}
