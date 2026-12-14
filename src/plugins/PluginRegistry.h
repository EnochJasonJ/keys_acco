#pragma once

#include "ScannerProcess.h"
#include <mutex>
#include <thread>

namespace keys::plugins
{
class PluginRegistry
{
public:
    PluginRegistry(juce::File scanner, juce::File cache);
    ~PluginRegistry();
    // Called by the message-thread owner.
    bool startScan();
    juce::var status() const;
    juce::String descriptionFor(const juce::String& format, const juce::String& id, bool instrument = true) const;

private:
    void run(std::stop_token);
    juce::File scanner, cache;
    mutable std::mutex mutex;
    juce::Array<juce::var> plugins, displayItems, failures;
    juce::String candidate, cacheError;
    int completed = 0, total = 0, revision = 0;
    bool running = false, cached = false;
    std::jthread worker;
};
}
