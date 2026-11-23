#include "PluginLifecycle.h"
#include "PluginIdentity.h"
#include <cmath>
#include <stdexcept>

namespace keys::plugins
{
PreparedPlugin::PreparedPlugin(std::unique_ptr<juce::AudioPluginInstance> processor, double rate, int frames,
                               std::shared_ptr<juce::AudioPluginFormatManager> formatOwner)
    : formats(std::move(formatOwner)), instance(std::move(processor))
{
    if (!juce::MessageManager::existsAndIsCurrentThread() || !instance)
        throw std::logic_error("Plugin preparation requires an instance and the message thread");
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || frames <= 0 || frames > 65536)
        throw std::invalid_argument("Invalid plugin device configuration");
    try
    {
        instance->prepareToPlay(rate, frames);
    }
    catch (...)
    {
        instance->releaseResources();
        throw;
    }
}

PreparedPlugin::~PreparedPlugin()
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    instance->releaseResources();
}

PluginLoadResult prepareCreatedPlugin(std::unique_ptr<juce::AudioPluginInstance> instance,
                                      const juce::String& error, double rate, int frames,
                                      std::shared_ptr<juce::AudioPluginFormatManager> formats)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    if (!instance)
        return {PluginLoadStatus::creationFailed, error, {}};
    try
    {
        return {PluginLoadStatus::prepared, {},
            std::make_unique<PreparedPlugin>(std::move(instance), rate, frames, std::move(formats))};
    }
    catch (...)
    {
        return {PluginLoadStatus::preparationFailed, "Plugin preparation failed", {}};
    }
}

void loadPlugin(PluginLoadRequest request, std::function<void(PluginLoadResult)> completion)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    const auto rate = request.sampleRate;
    const auto frames = request.maximumFrames;
    const bool supported = request.identity.format == "AU" || request.identity.format == "VST3";
    const auto format = request.identity.format == "AU" ? "AudioUnit" : "VST3";
    if (!supported || !request.installed || request.installed->pluginFormatName != format
        || stableIdentifier(*request.installed) != request.identity.identifier)
    {
        completion({PluginLoadStatus::missing, "Plugin is unavailable", {}});
        return;
    }
    if (!std::isfinite(rate) || rate < 8000 || rate > 384000 || frames <= 0 || frames > 65536)
    {
        completion({PluginLoadStatus::preparationFailed, "Invalid plugin device configuration", {}});
        return;
    }
    auto manager = std::make_shared<juce::AudioPluginFormatManager>();
    juce::addDefaultFormatsToManager(*manager);
    manager->createPluginInstanceAsync(*request.installed, rate, frames,
        [manager, rate, frames, completion = std::move(completion)]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            completion(prepareCreatedPlugin(std::move(instance), error, rate, frames, manager));
        });
}
}
