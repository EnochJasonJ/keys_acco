#include "plugins/PluginLifecycle.h"
#include "plugins/PluginIdentity.h"
#include "plugins/HostedInstrument.h"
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
    Fixture(Counters& stats, bool shouldFail, bool render = false)
        : juce::AudioPluginInstance(BusesProperties().withOutput("Out", juce::AudioChannelSet::mono(), true)),
          calls(stats), fail(shouldFail), renderTest(render) {}
    ~Fixture() override
    {
        CHECK(getActiveEditor() == nullptr);
        ++calls.destroy;
    }
    void fillInPluginDescription(juce::PluginDescription&) const override {}
    const juce::String getName() const override { return "Fixture"; }
    void prepareToPlay(double rate, int frames) override
    {
        CHECK(rate == 48000 && frames == 256);
        ++calls.prepare;
        if (fail) throw std::runtime_error("prepare failed");
    }
    void releaseResources() override { ++calls.release; }
    void processBlock(juce::AudioBuffer<float>& audio, juce::MidiBuffer& midi) override
    {
        CHECK(renderTest);
        int cursor = 0;
        for (const auto message : midi)
        {
            const auto frame = message.samplePosition;
            CHECK(frame >= cursor && frame < audio.getNumSamples());
            audio.clear(cursor, frame - cursor);
            for (int i = cursor; i < frame; ++i) audio.setSample(0, i, level * gain.load(std::memory_order_relaxed));
            cursor = frame;
            const auto event = message.getMessage();
            if (event.isNoteOn())
            {
                CHECK(event.getChannel() == 3);
                level = event.getFloatVelocity();
                ++attacks;
            }
            if (event.isNoteOff()) { level = 0; ++releases; }
        }
        for (int i = cursor; i < audio.getNumSamples(); ++i) audio.setSample(0, i, level * gain.load(std::memory_order_relaxed));
    }
    int attacks = 0, releases = 0;
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    class Editor final : public juce::AudioProcessorEditor
    {
    public:
        explicit Editor(Fixture& owner) : AudioProcessorEditor(owner), fixture(owner) { setSize(200, 100); }
        void setGain(float value) { fixture.gain.store(value, std::memory_order_relaxed); }

    private:
        Fixture& fixture;
    };

    juce::AudioProcessorEditor* createEditor() override { return new Editor(*this); }
    bool hasEditor() const override { return true; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
private:
    Counters& calls;
    bool fail, renderTest;
    std::atomic<float> gain {1.0f};
    float level = 0;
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

    Counters playback;
    auto voice = std::make_unique<Fixture>(playback, false, true);
    const auto* tracked = voice.get();
    auto prepared = prepareCreatedPlugin(std::move(voice), {}, 48000, 256);
    CHECK(prepared.lease);
    HostedInstrument instrument(std::move(prepared.lease), 48000, 256);
    CHECK(instrument.matches(48000, 256) && !instrument.matches(44100, 256));
    CHECK(!instrument.matches(48000, 128));
    keys::editing::MidiBlock block;
    using keys::engine::EventKind;
    block.storage[0] = {0, {EventKind::replaceClip, {}, 0, 1}};
    block.storage[1] = {10, {EventKind::clipOn, {}, 0, 1, 1, 3, 60, 100}};
    block.storage[2] = {20, {EventKind::clipOff, {}, 0, 1, 1, 3, 60, 0}};
    block.storage[3] = {31, {EventKind::clipOn, {}, 0, 1, 2, 3, 61, 90}};
    block.count = 4;
    float left[256]{}, right[256]{};
    CHECK(instrument.render(left, right, 64, block, 0.5f));
    CHECK(left[9] == 0 && left[10] > 0 && left[19] > 0 && left[20] == 0 && left[31] > 0);
    CHECK(std::equal(left, left + 64, right));
    CHECK(tracked->attacks == 2 && tracked->releases == 1);
    block.storage[0] = {8, {EventKind::replaceClip, {}, 0, 2}};
    block.storage[1] = {8, {EventKind::clipOn, {}, 0, 2, 3, 3, 61, 85}};
    block.storage[2] = {10, {EventKind::clipOff, {}, 0, 1, 2, 3, 61}};
    block.count = 3;
    CHECK(instrument.render(left, right, 32, block, 1.0f));
    CHECK(left[10] > 0 && tracked->attacks == 3 && tracked->releases == 2);
    instrument.flushAfterDetach();
    CHECK(tracked->releases == 3);

    block.storage[0] = {0, {EventKind::replaceClip, {}, 0, 1}};
    block.storage[1] = {0, {EventKind::clipOn, {}, 0, 1, 4, 3, 61, 100}};
    block.count = 2;
    CHECK(instrument.render(left, right, 256, block, 1.0f));
    CHECK(left[255] > 0);
    block.overflow = true;
    CHECK(!instrument.render(left, right, 256, block, 1.0f));
    CHECK(left[0] == 0 && left[255] == 0 && tracked->releases == 4);
    CHECK(!instrument.render(left, right, 257, block, 1.0f));

    // Keep rendering a held note across editor creation, parameter updates and
    // repeated close/reopen cycles. Also start a fresh note with an open editor.
    Counters editorCalls;
    auto editorLease = prepareCreatedPlugin(std::make_unique<Fixture>(editorCalls, false, true), {}, 48000, 256);
    HostedInstrument editable(std::move(editorLease.lease), 48000, 256);
    auto& processor = editable.processor();
    block.overflow = false;
    CHECK(editable.render(left, right, 64, block, 1.0f));
    const auto fullLevel = left[63];
    CHECK(fullLevel > 0);
    block.count = 0;
    for (int cycle = 0; cycle < 3; ++cycle)
    {
        auto editor = editable.createEditor();
        auto* controls = dynamic_cast<Fixture::Editor*>(editor.get());
        CHECK(controls && processor.getActiveEditor() == controls);
        controls->setGain(0.5f);
        CHECK(editable.render(left, right, 64, block, 1.0f));
        CHECK(left[0] == fullLevel * 0.5f);
        editor.reset();
        CHECK(editable.render(left, right, 64, block, 1.0f));
        CHECK(left[0] == fullLevel * 0.5f);
    }
    editable.flushAfterDetach();
    auto editor = editable.createEditor();
    block.count = 2;
    CHECK(editable.render(left, right, 64, block, 1.0f));
    CHECK(left[0] == fullLevel * 0.5f);
    auto* controls = dynamic_cast<Fixture::Editor*>(editor.get());
    CHECK(controls && processor.getActiveEditor() == controls);
    controls->setGain(0.25f);
    block.count = 0;
    CHECK(editable.render(left, right, 64, block, 1.0f));
    CHECK(left[0] == fullLevel * 0.25f);
    editable.flushAfterDetach();
    editor.reset();
    CHECK(editable.render(left, right, 64, block, 1.0f));
    CHECK(left[0] == 0 && editorCalls.prepare == 1 && editorCalls.release == 0);

}
