#pragma once

#include "Arranger.h"
#include <cmath>

namespace keys
{
// Register once with AudioDeviceManager. Control-side changes use the manager's
// existing callback lock, also held by JUCE during process and device notifications.
class DeviceRender final : public juce::AudioIODeviceCallback
{
public:
    DeviceRender(juce::CriticalSection& callbackLock, LiveControls& controls)
        : lock(callbackLock), live(controls) {}

    // Returning after detach guarantees that the old callback is quiescent.
    void setArranger(juce::AudioIODeviceCallback* next)
    {
        const juce::ScopedLock guard(lock);
        setWhileLocked(arranger, next);
    }

    void setPreview(juce::AudioIODeviceCallback* next)
    {
        const juce::ScopedLock guard(lock);
        if (next && next != preview && arranger && !legacyActive())
            arranger->audioDeviceStopped();
        previewInterrupted = false;
        setWhileLocked(preview, next);
    }

    unsigned sampleRate() const noexcept { return rate.load(std::memory_order_acquire); }

    void audioDeviceAboutToStart(juce::AudioIODevice* next) override
    {
        const auto deviceRate = next ? next->getCurrentSampleRate() : 0.0;
        device = deviceRate >= 8000 && deviceRate <= 384000 && next->getCurrentBufferSizeSamples() > 0
            ? next : nullptr;
        if (device && arranger)
            arranger->audioDeviceAboutToStart(device);
        if (preview)
        {
            if (device)
                preview->audioDeviceAboutToStart(device);
            else
                preview->audioDeviceStopped();
        }
        previewInterrupted = false;
        rate.store(device ? static_cast<unsigned>(std::lround(deviceRate)) : 0u, std::memory_order_release);
    }

    void audioDeviceStopped() override
    {
        if (arranger)
            arranger->audioDeviceStopped();
        if (preview)
            preview->audioDeviceStopped();
        device = nullptr;
        rate.store(0, std::memory_order_release);
    }

    void audioDeviceIOCallbackWithContext(const float* const* inputs, int numInputs, float* const* outputs,
                                          int channels, int frames, const juce::AudioIODeviceCallbackContext& context) override
    {
        if (frames <= 0)
            return;
        auto* renderer = arranger;
        if (device && preview && !previewInterrupted)
        {
            if (legacyActive())
            {
                previewInterrupted = true;
                preview->audioDeviceStopped();
            }
            else
                renderer = preview;
        }
        if (device && renderer)
            renderer->audioDeviceIOCallbackWithContext(inputs, numInputs, outputs, channels, frames, context);
        else
            for (int channel = 0; channel < channels; ++channel)
                if (outputs[channel])
                    std::fill_n(outputs[channel], frames, 0.0f);
    }

private:
    bool legacyActive() const noexcept
    {
        return live.isPlaying() || live.recording.load(std::memory_order_acquire) != 0;
    }

    void setWhileLocked(juce::AudioIODeviceCallback*& slot, juce::AudioIODeviceCallback* next)
    {
        if (slot && slot != next)
            slot->audioDeviceStopped();
        if (next && next != slot && device)
            next->audioDeviceAboutToStart(device);
        slot = next;
    }

    juce::CriticalSection& lock;
    LiveControls& live;
    juce::AudioIODevice* device = nullptr;
    juce::AudioIODeviceCallback* arranger = nullptr;
    juce::AudioIODeviceCallback* preview = nullptr;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::atomic<unsigned> rate {0};
    bool previewInterrupted = false;
};
}
