#include "WorkerProtocol.h"
#include "plugins/HostedEffect.h"
#include "plugins/PluginIdentity.h"
#include <CoreFoundation/CoreFoundation.h>
#include <csignal>
#include <charconv>
#include <cstring>
#include <thread>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/thread_policy.h>
#include <pthread.h>
#include <poll.h>

namespace
{
using namespace keys::insert;
using namespace keys::plugins;
using namespace std::chrono_literals;

class EditorWindow final : public juce::DocumentWindow, private juce::Timer
{
public:
    explicit EditorWindow(juce::AudioProcessorEditor* editor)
        : DocumentWindow("Keys isolated insert", juce::Colours::black, closeButton)
    {
        setUsingNativeTitleBar(true);
        setContentOwned(editor, true);
        centreAroundComponent(nullptr, getWidth(), getHeight());
        setVisible(true);
        if (std::getenv("KEYS_INSERT_ACTIVE_EDITOR"))
            startTimerHz(30);
    }

    void closeButtonPressed() override { setVisible(false); }

private:
    void timerCallback() override
    {
        if (auto* content = getContentComponent())
            content->repaint();
    }
};

class Worker
{
public:
    explicit Worker(Mapping& mapping)
        : shared(mapping), cadencePoll(std::getenv("KEYS_INSERT_CADENCE_POLL") != nullptr),
          adaptive(std::getenv("KEYS_INSERT_ADAPTIVE") != nullptr),
          timeConstraint(std::getenv("KEYS_INSERT_MACH") != nullptr),
          eventWake(std::getenv("KEYS_INSERT_EXPERIMENT_WAKE") != nullptr) {}

    bool load(const char* descriptor)
    {
        const auto xml = juce::parseXML(juce::File(descriptor));
        juce::PluginDescription description;
        if (!xml || !description.loadFromXml(*xml))
            return false;
        const auto format = description.pluginFormatName == "AudioUnit" ? "AU" : "VST3";
        bool done = false, loaded = false;
        loadPlugin({{format, stableIdentifier(description)}, description, double(shared.rate),
                    static_cast<int>(shared.frames), false, {}, true},
            [&](PluginLoadResult result) {
                if (result.lease && result.status == PluginLoadStatus::prepared)
                {
                    auto effect = std::make_unique<HostedEffect>(std::move(result.lease), shared.rate, shared.frames);
                    if (chain.append(*effect))
                    {
                        effects[count++] = std::move(effect);
                        loaded = true;
                    }
                }
                std::printf("load_complete status=%d admitted=%d\n", int(result.status), int(loaded));
                done = true;
            });
        while (!done)
            dispatch();
        return loaded;
    }

    int run()
    {
        shared.latency = chain.latencySamples();
        shared.tail = chain.tailSamples();
        shared.status.store(Status::ready, std::memory_order_release);
        bool quit = false;
        while (!quit)
        {
            const auto requestedReset = resetRequest.load(std::memory_order_acquire);
            shared.mainHeartbeat.fetch_add(1, std::memory_order_relaxed);
            if (requestedReset != resetReply.load(std::memory_order_relaxed))
            {
                shared.mainStage.store(MainStage::reset, std::memory_order_release);
                auto fault = Fault::resetHang;
                if (shared.fault.compare_exchange_strong(fault, Fault::none, std::memory_order_relaxed))
                    for (;;) pause();
                chain.resetAfterDetach();
                resetReply.store(requestedReset, std::memory_order_release);
            }
            auto& c = shared.control;
            const auto request = c.request.load(std::memory_order_acquire);
            if (request != handled)
            {
                shared.mainStage.store(MainStage::control, std::memory_order_release);
                c.result = c.requestGeneration == shared.generation && request == handled + 1
                    ? control(c, quit) : Reply::invalid;
                c.responseGeneration = shared.generation;
                c.response.store(request, std::memory_order_release);
                handled = request;
            }
            if (!quit)
            {
                shared.mainStage.store(MainStage::dispatch, std::memory_order_release);
                dispatch();
            }
        }
        shared.status.store(Status::stopped, std::memory_order_release);
        return 0;
    }

private:
    static void dispatch() { CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.002, true); }

    void render(std::stop_token stop)
    {
        const auto quantumNs = 1'000'000'000ull * shared.frames / shared.rate;
        if (timeConstraint)
        {
            mach_timebase_info_data_t base {};
            mach_timebase_info(&base);
            const auto ticks = [&](std::uint64_t ns) { return std::uint32_t(ns * base.denom / base.numer); };
            thread_time_constraint_policy_data_t policy {
                ticks(quantumNs), ticks(quantumNs / 10), ticks(quantumNs * 3 / 4), true};
            const auto result = thread_policy_set(pthread_mach_thread_np(pthread_self()),
                THREAD_TIME_CONSTRAINT_POLICY, reinterpret_cast<thread_policy_t>(&policy),
                THREAD_TIME_CONSTRAINT_POLICY_COUNT);
            shared.schedulerResult.store(1 + unsigned(result), std::memory_order_release);
        }
        std::uint64_t expectedInput = 0;
        while (!stop.stop_requested())
        {
            Slot* next = nextInput();
            if (!next)
            {
                const auto now = nowNs();
                // At most one 20 us spin window for a predicted arrival. When
                // idle or after that window, sleep rather than spinning again.
                if (adaptive && expectedInput && now >= expectedInput - 20'000 && now < expectedInput)
                {
                    do { next = nextInput(); } while (!next && nowNs() < expectedInput);
                }
                if (!next)
                {
                    if (eventWake)
                    {
                        // Timeout remains bounded so stop does not depend on a
                        // signal. The host's notification syscall is experimental.
                        pollfd wake {38, POLLIN, 0};
                        if (poll(&wake, 1, 5) > 0 && (wake.revents & POLLIN))
                        {
                            char tokens[64];
                            (void)read(wake.fd, tokens, sizeof(tokens));
                        }
                        continue;
                    }
                    const auto delay = (cadencePoll || adaptive) && expectedInput > now + 200'000
                        ? expectedInput - now - 200'000 : adaptive ? 40'000ull : 25'000ull;
                    std::this_thread::sleep_for(std::chrono::nanoseconds(delay));
                    continue;
                }
            }

            next->pickedUp = nowNs();
            shared.dspSequence.store(next->sequence, std::memory_order_relaxed);
            shared.dspStage.store(DspStage::pickup, std::memory_order_release);
            auto fault = shared.fault.load(std::memory_order_relaxed);
            if (fault == Fault::resetHang || !shared.fault.compare_exchange_strong(fault, Fault::none, std::memory_order_relaxed))
                fault = Fault::none;
            if (fault == Fault::processHang)
            {
                shared.dspStage.store(DspStage::processing, std::memory_order_release);
                for (;;) pause();
            }
            if (fault == Fault::crash)
                raise(SIGABRT);
            if (fault == Fault::late)
                std::this_thread::sleep_for(15ms);
            expectedInput = next->submitted + quantumNs;
            next->expired = next->sequence <= shared.consumedThrough.load(std::memory_order_acquire);
            next->reset = false;
            next->success = false;
            if (!next->expired && validJob(shared, *next) && next->sequence > lastSequence)
            {
                // VST3 reset can deactivate/reactivate a processor. The child
                // message thread performs it while DSP is quiescent. The host
                // does not wait and keeps the one-quantum presentation schedule.
                if (next->sequence != lastSequence + 1 && historyDirty)
                {
                    shared.dspStage.store(DspStage::resetWait, std::memory_order_release);
                    const auto request = resetRequest.fetch_add(1, std::memory_order_release) + 1;
                    while (resetReply.load(std::memory_order_acquire) != request && !stop.stop_requested())
                        std::this_thread::sleep_for(50us);
                    if (!stop.stop_requested())
                    {
                        historyDirty = false;
                        next->reset = true;
                    }
                }
                next->expired = next->sequence <= shared.consumedThrough.load(std::memory_order_acquire);
                if (!next->expired && !stop.stop_requested())
                {
                    shared.dspStage.store(DspStage::processing, std::memory_order_release);
                    next->started = nowNs();
                    next->success = chain.process(next->samples.data(), next->samples.data() + maxFrames, next->frames);
                    historyDirty = true;
                    if (next->success)
                        lastSequence = next->sequence;
                    next->finished = nowNs();
                }
            }
            if (fault == Fault::stale)
                --next->generation;
            next->published = nowNs();
            next->state.store(SlotState::output, std::memory_order_release);
            shared.dspStage.store(DspStage::idle, std::memory_order_release);
            shared.dspHeartbeat.fetch_add(1, std::memory_order_release);
        }
    }

    Slot* nextInput()
    {
        Slot* next = nullptr;
        for (auto& slot : shared.audio)
            if (slot.state.load(std::memory_order_acquire) == SlotState::input
                && (!next || slot.sequence < next->sequence))
                next = &slot;
        return next;
    }

    void stop()
    {
        if (dsp.joinable())
        {
            dsp.request_stop();
            dsp.join();
            chain.resetAfterDetach();
        }
        lastSequence = 0;
        historyDirty = false;
        resetReply.store(resetRequest.load(std::memory_order_relaxed), std::memory_order_relaxed);
    }

    Reply control(Control& c, bool& quit)
    {
        switch (c.command)
        {
            case Command::start:
                if (dsp.joinable() || stateInvalid || std::ranges::any_of(shared.audio, [](const Slot& slot) {
                        return slot.state.load(std::memory_order_acquire) != SlotState::empty;
                    }))
                    return Reply::invalid;
                // Pause/start is a new stream with no borrowed slots.
                shared.consumedThrough.store(0, std::memory_order_relaxed);
                dsp = std::jthread([this](std::stop_token stop) { render(stop); });
                return Reply::ok;
            case Command::pause:
                stop();
                return Reply::ok;
            case Command::shutdown:
                stop();
                for (auto& editor : editors) editor.reset();
                for (auto& effect : effects) effect.reset();
                quit = true;
                return Reply::ok;
            default: break;
        }

        if (c.effect >= count || dsp.joinable())
            return Reply::invalid;
        auto& processor = effects[c.effect]->processor();
        auto& editor = editors[c.effect];
        if (shared.fault.load(std::memory_order_relaxed) == Fault::editorHang
            && (c.command == Command::openEditor || c.command == Command::closeEditor))
            for (;;) pause();
        try
        {
            switch (c.command)
            {
                case Command::capture:
                {
                    juce::MemoryBlock bytes;
                    processor.getStateInformation(bytes);
                    if (bytes.getSize() > c.bytes.size())
                        return Reply::unavailable;
                    c.size = static_cast<std::uint32_t>(bytes.getSize());
                    if (c.size)
                        std::memcpy(c.bytes.data(), bytes.getData(), c.size);
                    return Reply::ok;
                }
                case Command::restore:
                {
                    if (c.size > c.bytes.size())
                        return Reply::invalid;
                    stateInvalid = true;
                    if (c.size)
                        processor.setStateInformation(c.bytes.data(), static_cast<int>(c.size));
                    unsigned latency = 0, tail = 0;
                    if (!effects[c.effect]->readTiming(latency, tail))
                        return Reply::failed;
                    EffectChain replacement;
                    for (unsigned i = 0; i < count; ++i)
                        if (!replacement.append(*effects[i]))
                            return Reply::failed;
                    if (replacement.latencySamples() != chain.latencySamples()
                        || replacement.tailSamples() != chain.tailSamples())
                        return Reply::failed;
                    chain = replacement;
                    stateInvalid = false;
                    return Reply::ok;
                }
                case Command::openEditor:
                    if (!editor)
                        if (auto* view = processor.hasEditor() ? processor.createEditorIfNeeded() : nullptr)
                            editor = std::make_unique<EditorWindow>(view);
                    if (!editor)
                        return Reply::unavailable;
                    editor->setVisible(true);
                    editor->toFront(true);
                    return Reply::ok;
                case Command::closeEditor:
                    editor.reset();
                    return Reply::ok;
                default: return Reply::invalid;
            }
        }
        catch (...) { return Reply::failed; }
    }

    Mapping& shared;
    const bool cadencePoll, adaptive, timeConstraint, eventWake;
    std::array<std::unique_ptr<HostedEffect>, maxEffects> effects;
    std::array<std::unique_ptr<EditorWindow>, maxEffects> editors;
    EffectChain chain;
    std::jthread dsp;
    unsigned count = 0, handled = 0;
    bool stateInvalid = false, historyDirty = false;
    std::atomic<unsigned> resetRequest {}, resetReply {};
    std::uint64_t lastSequence = 0;
};
}

int main(int argc, char** argv)
{
    using namespace keys::insert;
    if (argc < 3 || argc > 2 + int(maxEffects))
        return 2;
    int owner = 0;
    const auto end = argv[1] + std::strlen(argv[1]);
    const auto [parsed, error] = std::from_chars(argv[1], end, owner);
    if (error != std::errc{} || parsed != end || owner <= 1 || owner != getppid())
        return 2;
    struct stat info {};
    if (fstat(mappingFd, &info) != 0 || info.st_size != sizeof(Mapping))
        return 2;
    auto* storage = mmap(nullptr, sizeof(Mapping), PROT_READ | PROT_WRITE, MAP_SHARED, mappingFd, 0);
    close(mappingFd);
    if (storage == MAP_FAILED)
        return 2;
    auto& shared = *static_cast<Mapping*>(storage);
    if (!validConfiguration(shared))
        return 2;
    std::jthread ownerWatch([owner](std::stop_token stop) {
        while (!stop.stop_requested())
        {
            if (getppid() != owner)
                _exit(4);
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    });
    if (shared.fault.load(std::memory_order_relaxed) == Fault::initHang)
        for (;;) pause();
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    shared.status.store(Status::loading, std::memory_order_release);
    juce::ScopedJuceInitialiser_GUI gui;
    Worker worker(shared);
    for (int i = 2; i < argc; ++i)
        if (!worker.load(argv[i]))
        {
            shared.status.store(Status::rejected, std::memory_order_release);
            return 3;
        }
    return worker.run();
}
