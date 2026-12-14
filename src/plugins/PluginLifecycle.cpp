#include "PluginLifecycle.h"
#include "PluginIdentity.h"
#include <cmath>
#include <deque>
#include <stdexcept>
#if KEYS_PLUGIN_INSTANTIATION_TRACE
#include <cstdio>
#define KEYS_TRACE_PLUGIN_STAGE(s) do { \
    std::fprintf(stderr, "loader_stage=" s " monotonic_ms=%.3f\n", juce::Time::getMillisecondCounterHiRes()); \
    std::fflush(stderr); \
} while (false)
#else
#define KEYS_TRACE_PLUGIN_STAGE(s) do {} while (false)
#endif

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
        instance->setRateAndBufferSizeDetails(rate, frames);
        KEYS_TRACE_PLUGIN_STAGE("prepare_begin");
        instance->prepareToPlay(rate, frames);
        KEYS_TRACE_PLUGIN_STAGE("prepare_return");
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
    try { instance->releaseResources(); }
    catch (...) { jassertfalse; }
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

static void loadPluginNow(PluginLoadRequest request, std::function<void(PluginLoadResult)> completion)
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
    if (request.instrumentOnly && !request.installed->isInstrument)
    {
        completion({PluginLoadStatus::preparationFailed, "Select a software instrument", {}});
        return;
    }
    if (request.effectOnly && request.installed->isInstrument)
    {
        completion({PluginLoadStatus::preparationFailed, "Select a stereo audio effect", {}});
        return;
    }
    auto manager = std::make_shared<juce::AudioPluginFormatManager>();
    juce::addDefaultFormatsToManager(*manager);
    const auto description = *request.installed;
    KEYS_TRACE_PLUGIN_STAGE("instantiate_begin");
    manager->createPluginInstanceAsync(description, rate, frames,
        [manager, rate, frames, request = std::move(request), completion = std::move(completion)]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            if (instance)
                KEYS_TRACE_PLUGIN_STAGE("instantiate_return");
            else
                KEYS_TRACE_PLUGIN_STAGE("instantiate_failed");
            if (instance && request.instrumentOnly)
            {
                try
                {
                    if (!request.state.isEmpty())
                        instance->setStateInformation(request.state.getData(), static_cast<int>(request.state.getSize()));
                    auto layout = instance->getBusesLayout();
                    for (auto& bus : layout.inputBuses) bus = juce::AudioChannelSet::disabled();
                    for (auto& bus : layout.outputBuses) bus = juce::AudioChannelSet::disabled();
                    bool compatible = false;
                    if (instance->acceptsMidi() && !layout.outputBuses.isEmpty())
                        for (const auto& channels : {juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono()})
                        {
                            layout.outputBuses.set(0, channels);
                            if (instance->setBusesLayout(layout))
                            {
                                compatible = true;
                                break;
                            }
                        }
                    if (!compatible && !(instance->acceptsMidi() && supportedInstrumentLayout(*instance)))
                    {
                        completion({PluginLoadStatus::preparationFailed, "Instrument requires an unsupported MIDI or bus layout", {}});
                        return;
                    }
                }
                catch (...)
                {
                    completion({PluginLoadStatus::preparationFailed, "Instrument state or layout could not be restored", {}});
                    return;
                }
            }
            if (instance && request.effectOnly)
            {
                KEYS_TRACE_PLUGIN_STAGE("effect_layout_begin");
                try
                {
                    if (!request.state.isEmpty())
                        instance->setStateInformation(request.state.getData(), static_cast<int>(request.state.getSize()));
                    auto layout = instance->getBusesLayout();
#if KEYS_PLUGIN_INSTANTIATION_TRACE
                    std::fprintf(stderr, "effect_io midi_in=%d midi_out=%d input_buses=%d output_buses=%d\n",
                                 instance->acceptsMidi(), instance->producesMidi(),
                                 layout.inputBuses.size(), layout.outputBuses.size());
#endif
                    for (auto& bus : layout.inputBuses) bus = juce::AudioChannelSet::disabled();
                    for (auto& bus : layout.outputBuses) bus = juce::AudioChannelSet::disabled();
                    const auto stereo = juce::AudioChannelSet::stereo();
                    if (instance->acceptsMidi() || instance->producesMidi() || layout.inputBuses.isEmpty()
                        || layout.outputBuses.isEmpty())
                    {
                        completion({PluginLoadStatus::preparationFailed, "Effect requires unsupported audio or MIDI I/O", {}});
                        return;
                    }
                    layout.inputBuses.set(0, stereo);
                    layout.outputBuses.set(0, stereo);
                    if (layout != instance->getBusesLayout() && !instance->setBusesLayout(layout))
                    {
                        completion({PluginLoadStatus::preparationFailed, "Effect does not support stereo I/O without sidechains", {}});
                        return;
                    }
                }
                catch (...)
                {
                    completion({PluginLoadStatus::preparationFailed, "Effect state or layout could not be restored", {}});
                    return;
                }
                KEYS_TRACE_PLUGIN_STAGE("effect_layout_return");
            }
            completion(prepareCreatedPlugin(std::move(instance), error, rate, frames, manager));
        });
}

namespace
{
struct CreationQueue
{
    using Completion = std::function<void(PluginLoadResult)>;
    std::deque<std::pair<PluginLoadRequest, Completion>> pending;
    bool busy = false;

    void pump()
    {
        if (busy || pending.empty())
            return;
        busy = true;
        auto [request, completion] = std::move(pending.front());
        pending.pop_front();
        loadPluginNow(std::move(request), [this, completion = std::move(completion)](PluginLoadResult result)
        {
            completion(std::move(result));
            busy = false;
            juce::MessageManager::callAsync([this] { pump(); });
        });
    }
};
}

void loadPlugin(PluginLoadRequest request, std::function<void(PluginLoadResult)> completion)
{
    jassert(juce::MessageManager::existsAndIsCurrentThread());
    static CreationQueue queue;
    queue.pending.emplace_back(std::move(request), std::move(completion));
    queue.pump();
}

}
