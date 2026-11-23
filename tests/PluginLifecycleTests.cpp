#include "plugins/PluginLifecycle.h"
#include "plugins/PluginIdentity.h"
#include <cstdlib>
#include <stdexcept>

using namespace keys::plugins;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #x); std::exit(1); } } while (false)

namespace
{
struct Counters { int prepare = 0, release = 0, destroy = 0; };

class Fixture final : public juce::AudioPluginInstance
{
public:
    Fixture(Counters& stats, bool shouldFail) : calls(stats), fail(shouldFail) {}
    ~Fixture() override { ++calls.destroy; }
    void fillInPluginDescription(juce::PluginDescription&) const override {}
    const juce::String getName() const override { return "Fixture"; }
    void prepareToPlay(double rate, int frames) override
    {
        CHECK(rate == 48000 && frames == 256);
        ++calls.prepare;
        if (fail) throw std::runtime_error("prepare failed");
    }
    void releaseResources() override { ++calls.release; }
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override { std::abort(); }
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
private:
    Counters& calls;
    bool fail;
};
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    Counters success;
    auto result = prepareCreatedPlugin(std::make_unique<Fixture>(success, false), {}, 48000, 256);
    CHECK(result.status == PluginLoadStatus::prepared && result.lease);
    CHECK(success.prepare == 1 && success.release == 0 && success.destroy == 0);
    auto moved = std::move(result.lease);
    CHECK(!result.lease && moved->processor().getName() == "Fixture");
    moved.reset();
    CHECK(success.release == 1 && success.destroy == 1);

    Counters failure;
    CHECK(prepareCreatedPlugin(std::make_unique<Fixture>(failure, true), {}, 48000, 256).status
          == PluginLoadStatus::preparationFailed);
    CHECK(failure.prepare == 1 && failure.release == 1 && failure.destroy == 1);
    CHECK(prepareCreatedPlugin({}, "fixture creation failed", 48000, 256).status == PluginLoadStatus::creationFailed);
    bool answered = false;
    loadPlugin({{"VST3", "missing"}, {}, 48000, 256}, [&](auto reply)
    {
        CHECK(reply.status == PluginLoadStatus::missing && !reply.lease);
        answered = true;
    });
    CHECK(answered);

    juce::PluginDescription description;
    description.pluginFormatName = "VST3";
    description.manufacturerName = "Vendor";
    description.uniqueId = 42;
    description.fileOrIdentifier = "/original.vst3";
    const auto identity = stableIdentifier(description);
    description.fileOrIdentifier = "/moved.vst3";
    CHECK(stableIdentifier(description) == identity);
    ++description.uniqueId;
    CHECK(stableIdentifier(description) != identity);
}
