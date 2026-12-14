#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace
{
class FixtureEditor final : public juce::AudioProcessorEditor
{
public:
    explicit FixtureEditor(juce::AudioProcessor& processor) : AudioProcessorEditor(processor)
    {
        entry.setTitle("Fixture text");
        entry.setText("KeysUI editor fixture");
        addAndMakeVisible(entry);
        setResizable(true, true);
        setResizeLimits(220, 96, 640, 400);
        setSize(270, 120);
    }

    void paint(juce::Graphics& graphics) override
    {
        graphics.fillAll(juce::Colour(0xff2c3036));
    }

    void resized() override
    {
        entry.setBounds(getLocalBounds().reduced(16).removeFromTop(30));
    }

private:
    juce::TextEditor entry;
};

class Fixture final : public juce::AudioProcessor
{
public:
#if KEYS_EFFECT_PROBE_FIXTURE
    Fixture() : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true)
                                               .withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "Keys Effect Probe Fixture"; }
    bool acceptsMidi() const override { return false; }
    void processBlock(juce::AudioBuffer<float>& output, juce::MidiBuffer&) override { output.applyGain(0.25f); }
#else
    Fixture() : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)) {}

    const juce::String getName() const override { return "KeysUI Editor Fixture"; }
    bool acceptsMidi() const override { return true; }
    void processBlock(juce::AudioBuffer<float>& output, juce::MidiBuffer&) override { output.clear(); }
#endif
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0; }
    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override { return new FixtureEditor(*this); }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Fixture; }
