#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

class TestDevice final : public juce::AudioIODevice
{
public:
    TestDevice(unsigned sampleRate = 48000, unsigned blockSize = 256)
        : AudioIODevice("test", "test"), rate(sampleRate), frames(blockSize) {}
    juce::StringArray getOutputChannelNames() override { return {}; }
    juce::StringArray getInputChannelNames() override { return {}; }
    juce::Array<double> getAvailableSampleRates() override { return { static_cast<double>(rate) }; }
    juce::Array<int> getAvailableBufferSizes() override { return { static_cast<int>(frames) }; }
    int getDefaultBufferSize() override { return frames; }
    juce::String open(const juce::BigInteger&, const juce::BigInteger&, double, int) override { return {}; }
    void close() override {}
    bool isOpen() override { return true; }
    void start(juce::AudioIODeviceCallback*) override {}
    void stop() override {}
    bool isPlaying() override { return true; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return frames; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 32; }
    juce::BigInteger getActiveOutputChannels() const override { return {}; }
    juce::BigInteger getActiveInputChannels() const override { return {}; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
private:
    unsigned rate, frames;
};
