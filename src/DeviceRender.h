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

    struct Configuration
    {
        unsigned rate = 0, frames = 0, epoch = 0;
        bool operator==(const Configuration&) const = default;
    };
    // Control-only admission. Test the device and live state under the
    // existing JUCE callback lock before borrowing a prepared delegate.
    bool attachArrangement(juce::AudioIODeviceCallback& prepared, Configuration expected)
    {
        const juce::ScopedLock guard(lock);
        if (!device || preview || legacyActive() || configuration() != expected)
            return false;
        if (arranger)
            arranger->audioDeviceStopped();
        previewInterrupted = false;
        setWhileLocked(preview, &prepared);
        return true;
    }

    Configuration configuration() const noexcept
    {
        const auto value = config.load(std::memory_order_acquire);
        return {static_cast<unsigned>((value >> frameBits) & rateMask),
                static_cast<unsigned>(value & frameMask), static_cast<unsigned>(value >> configBits)};
    }
    unsigned sampleRate() const noexcept { return configuration().rate; }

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
        const auto frames = device ? device->getCurrentBufferSizeSamples() : 0;
        publishConfiguration(device && frames <= 65536 ? static_cast<unsigned>(std::lround(deviceRate)) : 0,
                             device && frames <= 65536 ? static_cast<unsigned>(frames) : 0);
    }

    void audioDeviceStopped() override
    {
        if (arranger)
            arranger->audioDeviceStopped();
        if (preview)
            preview->audioDeviceStopped();
        device = nullptr;
        publishConfiguration(0, 0);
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
    // The existing device owner serializes writers. One atomic provides a
    // coherent snapshot, including same-rate and same-size device restarts.
    static constexpr unsigned frameBits = 17, configBits = frameBits + 19;
    static constexpr std::uint64_t frameMask = (1ull << frameBits) - 1, rateMask = (1ull << 19) - 1;

    void publishConfiguration(unsigned rate, unsigned frames) noexcept
    {
        const auto epoch = (config.load(std::memory_order_relaxed) >> configBits) + 1;
        config.store((epoch << configBits) | (std::uint64_t{rate} << frameBits) | frames,
                     std::memory_order_release);
    }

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
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t> config {0};
    bool previewInterrupted = false;
};
}
