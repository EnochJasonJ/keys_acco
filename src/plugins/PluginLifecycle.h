#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace keys::plugins
{
// A hosted instrument may require fixed auxiliary stereo outputs.
inline bool supportedInstrumentLayout(const juce::AudioPluginInstance& processor)
{
    const auto channels = processor.getTotalNumOutputChannels();
    if (processor.getTotalNumInputChannels() != 0 || channels < 1 || channels > 30)
        return false;
    if (channels <= 2)
        return true;
    const auto layout = processor.getBusesLayout();
    return layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && std::all_of(layout.outputBuses.begin(), layout.outputBuses.end(), [](const auto& bus)
            { return bus.isDisabled() || bus == juce::AudioChannelSet::stereo(); });
}

struct PluginIdentity
{
    juce::String format, identifier;
};

struct PluginLoadRequest
{
    PluginIdentity identity;
    std::optional<juce::PluginDescription> installed;
    double sampleRate = 0;
    int maximumFrames = 0;
    bool instrumentOnly = false;
    juce::MemoryBlock state;
    bool effectOnly = false;
};

enum class PluginLoadStatus { missing, creationFailed, preparationFailed, prepared };

// Owned by the message thread. Future render plans may borrow the processor only
// while the owner retains this lease. Release is allowed after render quiescence.
class PreparedPlugin
{
public:
    PreparedPlugin(std::unique_ptr<juce::AudioPluginInstance>, double sampleRate, int maximumFrames,
                   std::shared_ptr<juce::AudioPluginFormatManager> formats = {});
    ~PreparedPlugin();
    juce::AudioPluginInstance& processor() const noexcept { return *instance; }

    PreparedPlugin(const PreparedPlugin&) = delete;
    PreparedPlugin& operator=(const PreparedPlugin&) = delete;

private:
    std::shared_ptr<juce::AudioPluginFormatManager> formats;
    std::unique_ptr<juce::AudioPluginInstance> instance;
};

struct PluginLoadResult
{
    PluginLoadStatus status;
    juce::String error;
    std::unique_ptr<PreparedPlugin> lease;
};

// The caller checks stopped transport and owns cancellation/generation policy.
// Instances are returned detached. Stage 6A exposes no UI load command.
PluginLoadResult prepareCreatedPlugin(std::unique_ptr<juce::AudioPluginInstance>, const juce::String& creationError,
                                      double rate, int frames,
                                      std::shared_ptr<juce::AudioPluginFormatManager> formats = {});
void loadPlugin(PluginLoadRequest request, std::function<void(PluginLoadResult)> completion);
}
