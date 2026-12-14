#include "WorkerProtocol.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <memory>
#include <stdexcept>
#include <span>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace
{
using namespace keys::insert;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
constexpr auto controlTimeout = 2s;
constexpr auto loadTimeout = 15s;
constexpr char profile[] = "(version 1)(allow default)(deny file-write*)(deny user-preference-write)(deny network*)";
constexpr unsigned logLimit = 16 * 1024;

void check(bool condition, const char* message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class Descriptor
{
public:
    Descriptor() = default;
    explicit Descriptor(int fd) : value(fd) {}
    ~Descriptor() { reset(); }
    Descriptor(const Descriptor&) = delete;
    void reset(int replacement = -1)
    {
        if (value >= 0)
            close(value);
        value = replacement;
    }
    int value = -1;
};

class Child
{
public:
    Child(const char* worker, unsigned generation, unsigned rate, unsigned frames,
          const std::vector<const char*>& effects, Fault fault = Fault::none, bool invalidVersion = false)
    {
        char name[] = "/tmp/keys-insert.XXXXXX";
        Descriptor fd(mkstemp(name));
        check(fd.value >= 0, "create mapping");
        check(unlink(name) == 0 && fcntl(fd.value, F_SETFD, FD_CLOEXEC) == 0, "protect mapping");
        check(ftruncate(fd.value, sizeof(Mapping)) == 0, "size mapping");

        auto* storage = mmap(nullptr, sizeof(Mapping), PROT_READ | PROT_WRITE, MAP_SHARED, fd.value, 0);
        check(storage != MAP_FAILED, "map worker");
        mapping.reset(new (storage) Mapping);
        mapping->layoutBytes = sizeof(Mapping);
        mapping->generation = generation;
        mapping->rate = rate;
        mapping->frames = frames;
        mapping->fault.store(fault, std::memory_order_relaxed);
        if (invalidVersion)
            ++mapping->protocol;

        int logs[2];
        check(pipe(logs) == 0, "open child log channel");
        log.reset(logs[0]);
        Descriptor writer(logs[1]);
        const bool eventWake = std::getenv("KEYS_INSERT_EXPERIMENT_WAKE") != nullptr;
        Descriptor wakeReader;
        if (eventWake)
        {
            int notification[2];
            check(pipe(notification) == 0, "open diagnostic wake channel");
            wakeReader.reset(notification[0]);
            wakeWriter.reset(notification[1]);
        }
        for (auto* descriptor : {&fd, &writer, &log, &wakeReader, &wakeWriter})
        {
            if (descriptor->value == mappingFd || descriptor->value == 38)
            {
                const auto duplicate = fcntl(descriptor->value, F_DUPFD_CLOEXEC, 39);
                check(duplicate >= 0, "relocate reserved descriptor");
                descriptor->reset(duplicate);
            }
            if (descriptor != &fd && descriptor->value >= 0)
                check(fcntl(descriptor->value, F_SETFL, O_NONBLOCK) == 0
                    && fcntl(descriptor->value, F_SETFD, FD_CLOEXEC) == 0, "configure child pipe");
        }
        if (eventWake)
            check(fcntl(wakeWriter.value, F_SETNOSIGPIPE, 1) == 0, "suppress diagnostic pipe signal");

        const auto owner = std::to_string(getpid());
        std::vector<const char*> args {"/usr/bin/sandbox-exec", "-p", profile, worker, owner.c_str()};
        args.insert(args.end(), effects.begin(), effects.end());
        args.push_back(nullptr);
        posix_spawn_file_actions_t actions;
        check(posix_spawn_file_actions_init(&actions) == 0, "initialise child file actions");
        const int setup = posix_spawn_file_actions_adddup2(&actions, writer.value, STDOUT_FILENO)
            || posix_spawn_file_actions_adddup2(&actions, writer.value, STDERR_FILENO)
            || posix_spawn_file_actions_addclose(&actions, log.value)
            || (writer.value != mappingFd && posix_spawn_file_actions_addclose(&actions, writer.value))
            || posix_spawn_file_actions_adddup2(&actions, fd.value, mappingFd)
            || (eventWake && posix_spawn_file_actions_adddup2(&actions, wakeReader.value, 38));
        started = Clock::now();
        const int error = setup ? setup : posix_spawn(&pid, args[0], &actions, nullptr,
                                                       const_cast<char* const*>(args.data()), environ);
        posix_spawn_file_actions_destroy(&actions);
        if (error)
            pid = -1;
        check(!error, "spawn worker");
    }

    void notifyOutsideCallback()
    {
        if (wakeWriter.value >= 0)
            (void)write(wakeWriter.value, "w", 1);
    }

    ~Child()
    {
        terminate();
    }
    Child(const Child&) = delete;

    void drain()
    {
        char buffer[1024];
        // Limit each supervisor poll even if vendor code floods the channel.
        for (unsigned readCount = 0; readCount < 16; ++readCount)
        {
            const auto count = read(log.value, buffer, sizeof(buffer));
            if (count <= 0)
                break;
            const auto keep = std::min<unsigned>(unsigned(count), logLimit - unsigned(diagnostics.size()));
            diagnostics.append(buffer, keep);
        }
    }

    bool poll()
    {
        drain();
        if (pid < 0)
            return false;
        const auto result = wait4(pid, &exitStatus, WNOHANG, &usage);
        if (result == pid || (result < 0 && errno == ECHILD))
            pid = -1;
        return pid >= 0;
    }

    template <typename Predicate, typename Duration>
    bool wait(Predicate done, Duration timeout)
    {
        const auto deadline = Clock::now() + timeout;
        while (!done())
        {
            if (!poll() || Clock::now() >= deadline)
                return done();
            std::this_thread::sleep_for(1ms);
        }
        return true;
    }

    bool ready(std::chrono::milliseconds timeout)
    {
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
        return wait([&] {
            const auto state = shared().status.load(std::memory_order_acquire);
            return state == Status::ready || state == Status::rejected;
        }, std::max(0ms, timeout - elapsed)) && shared().status.load(std::memory_order_acquire) == Status::ready;
    }

    bool request(Command command, Reply expected = Reply::ok, unsigned effect = 0,
                 bool stale = false, std::span<const std::uint8_t> state = {},
                 std::chrono::milliseconds timeout = controlTimeout)
    {
        auto& c = shared().control;
        if (c.response.load(std::memory_order_acquire) != sent || state.size() > c.bytes.size())
            return false;
        c.command = command;
        c.effect = effect;
        c.size = static_cast<std::uint32_t>(state.size());
        std::copy(state.begin(), state.end(), c.bytes.begin());
        c.requestGeneration = shared().generation - unsigned(stale);
        c.request.store(++sent, std::memory_order_release);
        return wait([&] { return c.response.load(std::memory_order_acquire) == sent; }, timeout)
            && c.responseGeneration == shared().generation && c.result == expected;
    }

    bool supervise()
    {
        const auto now = Clock::now();
        const auto snapshot = [&, this] {
            const auto& m = shared();
            std::uint32_t inputs = 0;
            std::uint64_t oldest = 0;
            for (const auto& slot : m.audio)
                if (slot.state.load(std::memory_order_acquire) == SlotState::input)
                {
                    ++inputs;
                    if (!oldest || slot.submitted < oldest)
                        oldest = slot.submitted;
                }
            return std::pair{inputs, oldest};
        };
        if (!poll())
        {
            std::printf("watchdog generation=%u reason=exit exit_status=%d\n", shared().generation, exitStatus);
            return false;
        }
        const auto heartbeat = shared().dspHeartbeat.load(std::memory_order_acquire);
        const auto [inputs, oldest] = snapshot();
        const auto sampleNs = nowNs();
        const auto elapsed = now - lastProgress;
        const bool unchanged = heartbeat == lastHeartbeat;
        const bool legacyFires = unchanged && inputs && elapsed > 100ms;
        if (!unchanged || !inputs)
            lastProgress = now;
        lastHeartbeat = heartbeat;
        const auto oldestAge = inputs && sampleNs >= oldest ? sampleNs - oldest : 0;
        // Legacy observations can be more than 100 ms apart. A newly
        // submitted job must not inherit an apparently stalled age.
        const bool confirmed = legacyFires && oldestAge > 100'000'000;
        if (legacyFires && !confirmed)
        {
            if (shadowFalsePositive++ < 4)
                logWatchdog("legacy_only", heartbeat, inputs, oldestAge, elapsed);
        }
        if (confirmed)
            logWatchdog("no_progress", heartbeat, inputs, oldestAge, elapsed);
        return !confirmed;
    }

    unsigned legacyOnlyCount() const { return shadowFalsePositive; }

    bool shutdown()
    {
        const bool acknowledged = request(Command::shutdown);
        return acknowledged && wait([&] { return !poll(); }, controlTimeout)
            && WIFEXITED(exitStatus) && WEXITSTATUS(exitStatus) == 0;
    }

    void terminate() noexcept
    {
        if (pid >= 0)
        {
            kill(pid, SIGKILL);
            // Only the supervisor reaps. Bound this even when the kernel has
            // not yet released a killed process. Parent exit also triggers the watchdog.
            const auto deadline = Clock::now() + 500ms;
            for (;;)
            {
                const auto result = wait4(pid, &exitStatus, WNOHANG, &usage);
                if (result == pid || (result < 0 && errno == ECHILD))
                {
                    pid = -1;
                    break;
                }
                if (Clock::now() >= deadline)
                    break;
                std::this_thread::sleep_for(1ms);
            }
        }
    }

    proc_taskinfo resources() const
    {
        proc_taskinfo info {};
        if (pid >= 0)
            proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &info, sizeof(info));
        return info;
    }
    long usagePeak() const { return usage.ru_maxrss; }
    double cpuSeconds() const
    {
        const auto seconds = [](timeval t) { return double(t.tv_sec) + double(t.tv_usec) / 1.e6; };
        return seconds(usage.ru_utime) + seconds(usage.ru_stime);
    }

    Mapping& shared() { return *mapping; }
    Clock::time_point started;
    std::string diagnostics;
    int exitStatus = 0;

private:
    void logWatchdog(const char* reason, unsigned heartbeat, unsigned inputs, std::uint64_t oldestAge,
                     Clock::duration elapsed)
    {
        const auto& m = shared();
        const auto main = m.mainStage.load(std::memory_order_acquire);
        const auto dsp = m.dspStage.load(std::memory_order_acquire);
        std::printf("watchdog generation=%u reason=%s inputs=%u oldest_ms=%.3f observer_age_ms=%.3f "
                    "main_stage=%u main_heartbeat=%u dsp_stage=%u dsp_heartbeat=%u dsp_sequence=%llu\n",
            m.generation, reason, inputs, double(oldestAge) / 1.e6,
            std::chrono::duration<double, std::milli>(elapsed).count(), unsigned(main),
            m.mainHeartbeat.load(std::memory_order_relaxed), unsigned(dsp), heartbeat,
            static_cast<unsigned long long>(m.dspSequence.load(std::memory_order_relaxed)));
        std::fflush(stdout);
    }

    struct Unmap
    {
        void operator()(Mapping* value) const noexcept { munmap(value, sizeof(Mapping)); }
    };
    Descriptor log, wakeWriter;
    std::unique_ptr<Mapping, Unmap> mapping;
    pid_t pid = -1;
    unsigned sent = 0, lastHeartbeat = 0, shadowFalsePositive = 0;
    Clock::time_point lastProgress = Clock::now();
    rusage usage {};
};

struct Trace
{
    std::uint64_t expected = 0, actual = 0, submit = 0, pickup = 0, start = 0, finish = 0, publish = 0, consume = 0;
    unsigned inputs = 0, outputs = 0;
};

struct Endpoint
{
    Mapping* mapping;
    std::array<float, 2 * maxFrames> priorDry{};
    std::array<float, 2 * maxFrames> result{};
    bool alignedDry = false;
    std::uint64_t late = 0, dropped = 0, good = 0, pendingAtRead = 0, rejectedAtRead = 0;
    std::uint64_t stale = 0, expired = 0, resets = 0, missing = 0, episodes = 0;
    std::uint64_t recoveryStart = 0, maxRecovery = 0, recovered = 0;
    unsigned peakInputs = 0, peakOutputs = 0, traceCount = 0;
    std::array<Trace, 12> trace {};

    bool submit(std::uint64_t sequence, const std::array<float, 2 * maxFrames>& input)
    {
        for (auto& slot : mapping->audio)
            if (slot.state.load(std::memory_order_acquire) == SlotState::empty)
            {
                slot.frames = mapping->frames;
                slot.generation = mapping->generation;
                slot.sequence = sequence;
                slot.firstSample = (sequence - 1) * slot.frames;
                std::copy_n(input.begin(), slot.frames, slot.samples.begin());
                std::copy_n(input.begin() + maxFrames, slot.frames, slot.samples.begin() + maxFrames);
                slot.submitted = nowNs();
                slot.state.store(SlotState::input, std::memory_order_release);
                return true;
            }
        ++dropped;
        return false;
    }

    bool collect(std::uint64_t expected, double* dsp = nullptr, double* delivery = nullptr,
                 double* queue = nullptr)
    {
        bool miss = true, pending = false, rejected = false;
        Trace observed;
        observed.expected = expected;
        for (auto& slot : mapping->audio)
        {
            const auto state = slot.state.load(std::memory_order_acquire);
            observed.inputs += state == SlotState::input;
            observed.outputs += state == SlotState::output;
            if (state == SlotState::input && slot.sequence == expected)
            {
                pending = true;
                observed.actual = slot.sequence;
                observed.submit = slot.submitted;
            }
            if (state != SlotState::output || slot.sequence > expected)
                continue;
            stale += slot.sequence < expected || slot.generation != mapping->generation;
            expired += slot.expired;
            resets += slot.reset;
            if (slot.sequence > observed.actual)
            {
                observed.actual = slot.sequence;
                observed.submit = slot.submitted;
                observed.pickup = slot.pickedUp;
                if (slot.success)
                {
                    observed.start = slot.started;
                    observed.finish = slot.finished;
                }
                else
                    observed.start = observed.finish = 0;
                observed.publish = slot.published;
            }
            if (slot.sequence == expected)
            {
                if (slot.success && validJob(*mapping, slot)
                    && slot.pickedUp >= slot.submitted && slot.started >= slot.pickedUp
                    && slot.finished >= slot.started && slot.published >= slot.finished)
                {
                    miss = false;
                    std::copy_n(slot.samples.begin(), slot.frames, result.begin());
                    std::copy_n(slot.samples.begin() + maxFrames, slot.frames, result.begin() + maxFrames);
                    if (dsp) *dsp = double(slot.finished - slot.started) * 0.001;
                    if (delivery) *delivery = double(nowNs() - slot.submitted) * 0.001;
                    if (queue) *queue = double(slot.pickedUp - slot.submitted) * 0.001;
                }
                else
                    rejected = true;
            }
            slot.state.store(SlotState::empty, std::memory_order_release);
        }
        mapping->consumedThrough.store(expected, std::memory_order_release);
        peakInputs = std::max(peakInputs, observed.inputs);
        peakOutputs = std::max(peakOutputs, observed.outputs);
        if (miss)
        {
            ++late;
            pendingAtRead += unsigned(pending);
            rejectedAtRead += unsigned(rejected);
            missing += unsigned(!pending && !rejected);
            if (!recoveryStart)
            {
                ++episodes;
                recoveryStart = expected;
            }
            if (alignedDry)
                result = priorDry;
            else
                result.fill(0);
        }
        else
        {
            ++good;
            if (recoveryStart)
            {
                ++recovered;
                maxRecovery = std::max(maxRecovery, expected - recoveryStart);
                recoveryStart = 0;
            }
        }
        if (traceCount < trace.size() && (miss || observed.outputs > 1 || expected == 1))
        {
            observed.consume = nowNs();
            trace[traceCount++] = observed;
        }
        return !miss;
    }
};

void fill(std::array<float, 2 * maxFrames>& output, unsigned frames, unsigned step)
{
    for (unsigned i = 0; i < frames; ++i)
    {
        output[i] = 0.125f * std::sin(0.19 * (step * frames + i));
        output[i + maxFrames] = 0.0625f * std::sin(0.57 * (step * frames + i));
    }
}

void awaitOutput(Child& child, std::chrono::milliseconds timeout)
{
    const bool output = child.wait([&] {
        for (auto& slot : child.shared().audio)
            if (slot.state.load(std::memory_order_acquire) == SlotState::output)
                return true;
        return false;
    }, timeout);
    check(output, "worker output timeout");
}

void exerciseFaults(const char* exe, const std::vector<const char*>& effects)
{
    unsigned generation = 1;
    Child incumbent(exe, generation++, 48000, 128, effects);
    if (!incumbent.ready(loadTimeout))
    {
        std::fputs(incumbent.diagnostics.c_str(), stderr);
        throw std::runtime_error("incumbent failed to initialise");
    }
    check(incumbent.request(Command::capture), "capture state");
    const auto& c = incumbent.shared().control;
    std::vector<std::uint8_t> state(c.bytes.begin(), c.bytes.begin() + c.size);
    check(incumbent.request(Command::restore, Reply::ok, 0, false, state), "restore state");
    check(incumbent.request(static_cast<Command>(100), Reply::invalid), "invalid command");
    check(incumbent.request(Command::capture, Reply::invalid, 0, true), "stale control rejected");
    check(incumbent.request(Command::start), "start incumbent");
    std::array<float, 2 * maxFrames> input;
    input.fill(0.1f);
    Endpoint route {&incumbent.shared()};
    auto receive = [&](unsigned n) {
        check(route.submit(n, input), "submit incumbent");
        awaitOutput(incumbent, 500ms);
        check(route.collect(n), "incumbent unavailable");
    };
    receive(1);
    {
        Child candidate(exe, generation++, 48000, 128, effects, Fault::initHang);
        check(!candidate.ready(100ms), "initialization unexpectedly returned");
        receive(2);
        candidate.terminate();
        check(WIFSIGNALED(candidate.exitStatus), "candidate not terminated");
        receive(3);
    }
    {
        Child candidate(exe, generation++, 48000, 128, effects, Fault::none, true);
        check(!candidate.ready(1s), "invalid protocol accepted");
        check(WIFEXITED(candidate.exitStatus) && WEXITSTATUS(candidate.exitStatus) == 2, "version check did not exit");
    }
    {
        Child candidate(exe, generation++, 48000, 128, effects);
        check(candidate.ready(loadTimeout), "load fault-test worker");
        auto& shared = candidate.shared();
        check(candidate.request(Command::start), "start fault worker");
        Endpoint faulted {&shared};
        shared.fault.store(Fault::stale, std::memory_order_relaxed);
        check(faulted.submit(1, input), "submit stale");
        awaitOutput(candidate, 500ms);
        check(!faulted.collect(1) && faulted.result[0] == 0, "stale audio accepted");
        shared.fault.store(Fault::late, std::memory_order_relaxed);
        faulted.alignedDry = true;
        faulted.priorDry = input;
        check(faulted.submit(2, input) && !faulted.collect(2) && faulted.result == input, "aligned dry mismatch");
        awaitOutput(candidate, 500ms);
        check(!faulted.collect(3), "late output accepted in next quantum");
        check(faulted.submit(4, input), "submit after consecutive misses");
        awaitOutput(candidate, 500ms);
        check(faulted.collect(4) && faulted.maxRecovery == 3 && faulted.resets == 1,
              "burst did not recover at the next valid deadline");
        check(!faulted.collect(5), "missing input returned audio");
        check(faulted.submit(6, input), "submit after a single gap");
        awaitOutput(candidate, 500ms);
        check(faulted.collect(6) && faulted.recovered == 2 && faulted.resets == 2,
              "single gap did not reinitialize the chain");
        std::printf("recovery=pass burst_blocks=%llu burst_ms=%.3f episodes=%llu resets=%llu stale=%llu\n",
                    (unsigned long long)faulted.maxRecovery, double(faulted.maxRecovery) * 128 / 48,
                    (unsigned long long)faulted.recovered, (unsigned long long)faulted.resets,
                    (unsigned long long)faulted.stale);
        shared.fault.store(Fault::crash, std::memory_order_relaxed);
        check(faulted.submit(7, input), "submit crash");
        check(candidate.wait([&] { return !candidate.poll(); }, 500ms)
            && WIFSIGNALED(candidate.exitStatus), "crash was not contained");
        receive(4);
    }
    {
        Child candidate(exe, generation++, 48000, 64, effects);
        check(candidate.ready(loadTimeout), "load reconfigured worker");
        auto& shared = candidate.shared();
        check(candidate.request(Command::start), "start reconfigured worker");
        Endpoint faulted {&shared};
        check(faulted.submit(1, input), "submit reconfigured block");
        awaitOutput(candidate, 500ms);
        check(faulted.collect(1), "reconfigured worker inactive");
        auto& invalid = shared.audio.front();
        invalid.frames = maxFrames + 1;
        invalid.generation = shared.generation;
        invalid.firstSample = shared.frames;
        invalid.sequence = 2;
        invalid.state.store(SlotState::input, std::memory_order_release);
        awaitOutput(candidate, 500ms);
        check(!faulted.collect(2), "oversized audio accepted");
        shared.fault.store(Fault::processHang, std::memory_order_relaxed);
        check(faulted.submit(3, input), "submit processing hang");
        check(candidate.wait([&] { return !candidate.supervise(); }, 300ms), "processing deadline was not detected");
        check(shared.dspHeartbeat.load() == 2, "process hang returned");
        candidate.terminate();
        receive(5);
    }
    {
        Child candidate(exe, generation++, 48000, 128, effects);
        check(candidate.ready(loadTimeout), "load editor worker");
        candidate.shared().fault.store(Fault::editorHang, std::memory_order_relaxed);
        check(!candidate.request(Command::openEditor, Reply::ok, 0, false, {}, 125ms), "editor hang returned");
        candidate.terminate();
        receive(6);
    }
    {
        Child processing(exe, generation++, 48000, 128, effects);
        Child resetting(exe, generation++, 48000, 128, effects);
        check(processing.ready(loadTimeout) && resetting.ready(loadTimeout), "load simultaneous faults");
        check(processing.request(Command::start) && resetting.request(Command::start), "start simultaneous faults");
        Endpoint p {&processing.shared()}, r {&resetting.shared()};
        check(r.submit(1, input), "prime reset route");
        awaitOutput(resetting, 500ms);
        check(r.collect(1) && !r.collect(2), "prime reset gap");
        processing.shared().fault.store(Fault::processHang);
        resetting.shared().fault.store(Fault::resetHang);
        check(p.submit(1, input) && r.submit(3, input), "submit simultaneous faults");
        receive(7);
        check(processing.wait([&] { return !processing.supervise(); }, 400ms), "DSP fault not contained");
        check(resetting.wait([&] { return !resetting.supervise(); }, 400ms), "reset fault not contained");
        check(processing.shared().dspStage.load() == DspStage::processing
            && resetting.shared().mainStage.load() == MainStage::reset
            && resetting.shared().dspStage.load() == DspStage::resetWait, "fault classification");
        check(!p.collect(1) && !r.collect(3), "hung route returned live samples");
        processing.terminate();
        resetting.terminate();
        check(WIFSIGNALED(processing.exitStatus) && WIFSIGNALED(resetting.exitStatus), "faulted child still alive");
        receive(8);
        std::puts("simultaneous_faults=pass healthy_route_continued=1");
    }
    check(incumbent.shutdown(), "incumbent shutdown");
    std::printf("faults=pass capture_restore_bytes=%zu incumbent_blocks=%llu\n",
                state.size(), static_cast<unsigned long long>(route.good));
}

void desktopProbe(const char* exe, const std::vector<const char*>& effects, bool expectedReject)
{
    Child child(exe, 1, 44100, 512, effects);
    const bool ready = child.ready(loadTimeout);
    child.drain();
    std::fputs(child.diagnostics.c_str(), stdout);
    if (expectedReject)
    {
        check(!ready && child.shared().status.load() == Status::rejected,
              "worker did not report the expected capability rejection");
        check(child.wait([&] { return !child.poll(); }, controlTimeout)
            && WIFEXITED(child.exitStatus) && WEXITSTATUS(child.exitStatus) == 3, "rejected worker failed to exit");
        return;
    }
    check(ready, "worker did not initialise");
    check(child.request(Command::capture), "capture state");
    const auto& c = child.shared().control;
    std::vector<std::uint8_t> state(c.bytes.begin(), c.bytes.begin() + c.size);
    {
        Child restored(exe, 2, 44100, 512, effects);
        check(restored.ready(loadTimeout), "restore worker did not initialise");
        check(restored.request(Command::restore, Reply::ok, 0, false, state), "restore in fresh worker");
        check(restored.shutdown(), "restored worker did not exit");
    }
    const bool editor = child.request(Command::openEditor, Reply::ok);
    if (!editor)
        check(child.shared().control.response.load() == child.shared().control.request.load()
              && child.shared().control.result == Reply::unavailable, "editor operation failed or timed out");
    if (editor)
        std::this_thread::sleep_for(500ms);
    check(child.request(Command::closeEditor), "editor close");
    check(child.request(Command::start), "start worker");
    Endpoint endpoint {&child.shared()};
    std::array<float, 2 * maxFrames> input{};
    double in = 0, out = 0, delta = 0;
    for (unsigned i = 1; i <= 32; ++i)
    {
        fill(input, 512, i);
        check(endpoint.submit(i, input), "submit");
        awaitOutput(child, 500ms);
        check(endpoint.collect(i), "process");
        for (unsigned j = 0; j < input.size(); ++j)
        {
            in += input[j] * input[j];
            out += endpoint.result[j] * endpoint.result[j];
            const double difference = endpoint.result[j] - input[j];
            delta += difference * difference;
        }
    }
    check(child.shutdown(), "shutdown");
    std::printf("probe=pass latency_samples=%u tail_samples=%u editor=%s state_bytes=%zu energy_ratio=%.9f difference=%.9f\n",
        child.shared().latency, child.shared().tail, editor ? "opened_closed" : "unavailable",
        state.size(), out / in, delta);
}

unsigned number(const char* value)
{
    unsigned number{};
    const auto length = std::strlen(value);
    const auto [end, error] = std::from_chars(value, value + length, number);
    check(error == std::errc{} && end == value + length, "expected unsigned integer");
    return number;
}

void runMatrixRow(const char* worker, const std::vector<const char*>& effects, unsigned rate, unsigned frames,
                  unsigned count, unsigned seconds)
{
    check(count == 1 || count == 4 || count == 8 || count == 16, "invalid route count");
    check(seconds > 0 && seconds <= 300, "invalid duration");
    check(rate == 44100 || rate == 48000, "invalid rate");
    check(frames == 64 || frames == 128 || frames == 256 || frames == 512, "invalid frames");
    check(count * effects.size() <= 16, "effect count exceeds project limit");

    std::vector<std::unique_ptr<Child>> children;
    std::vector<Endpoint> endpoints;
    const auto launch = Clock::now();
    for (unsigned i = 0; i < count; ++i)
        children.push_back(std::make_unique<Child>(worker, i + 1, rate, frames, effects));
    const auto blocks = seconds * rate / frames;
    std::vector<double> callbacks(blocks);
    std::vector<double> workerTimes(blocks * count), deliveries(blocks * count), queues(blocks * count);
    for (auto& child : children)
    {
        if (!child->ready(loadTimeout))
        {
            std::fputs(child->diagnostics.c_str(), stderr);
            throw std::runtime_error("matrix worker failed to prepare");
        }
        endpoints.push_back({&child->shared()});
    }
    const auto ready = Clock::now();
    std::size_t steadyRss = 0, maxWorkerRss = 0;
    const bool activeEditor = std::getenv("KEYS_INSERT_ACTIVE_EDITOR") != nullptr;
    if (activeEditor)
        check(children.front()->request(Command::openEditor), "open matrix editor");
    std::vector<proc_taskinfo> resourceBaseline;
    for (auto& child : children)
        check(child->request(Command::start), "start matrix worker");
    for (auto& child : children)
        resourceBaseline.push_back(child->resources());

    if (std::getenv("KEYS_INSERT_MEASURE_IDLE"))
    {
        std::this_thread::sleep_for(2s);
        mach_timebase_info_data_t base {};
        check(mach_timebase_info(&base) == KERN_SUCCESS && base.denom != 0, "read idle CPU timebase");
        double total = 0;
        for (unsigned route = 0; route < count; ++route)
        {
            const auto current = children[route]->resources();
            const auto& initial = resourceBaseline[route];
            if (current.pti_total_user < initial.pti_total_user || current.pti_total_system < initial.pti_total_system)
                continue;
            const auto cpu = double(current.pti_total_user - initial.pti_total_user
                + current.pti_total_system - initial.pti_total_system) * base.numer / base.denom * 5.e-8;
            total += cpu;
            std::printf("idle route=%u cpu_pct=%.2f rss_bytes=%llu\n", route, cpu,
                        static_cast<unsigned long long>(current.pti_resident_size));
        }
        std::printf("idle total_cpu_pct=%.2f\n", total);
        for (unsigned route = 0; route < count; ++route)
            resourceBaseline[route] = children[route]->resources();
    }

    const auto quantum = std::chrono::nanoseconds(1000000000ll * frames / rate);
    const auto epoch = Clock::now() + 5ms;
    const auto hostCpuStarted = std::clock();
    std::array<float, 2 * maxFrames> input {};
    unsigned callbackOverruns = 0, lateWakes = 0;
    std::size_t measurements = 0;
    // The measured endpoint does not call process-control code. This harness
    // schedules an independent, bounded supervisor between simulated callbacks.
    std::vector<bool> active(count, true);
    unsigned workerFailures = 0, firstMissBlock = 0;
    const bool eventWake = std::getenv("KEYS_INSERT_EXPERIMENT_WAKE") != nullptr;
    std::uint64_t notificationMax = 0;
    for (unsigned block = 0; block <= blocks; ++block)
    {
        fill(input, frames, block);
        const auto deadline = epoch + block * quantum;
        std::this_thread::sleep_until(deadline);
        const auto start = nowNs();
        if (Clock::now() > deadline + quantum)
            ++lateWakes;
        for (unsigned route = 0; route < count; ++route)
        {
            auto& endpoint = endpoints[route];
            if (!active[route])
            {
                if (block)
                {
                    ++endpoint.late;
                    endpoint.result.fill(0);
                }
                continue;
            }
            if (block)
            {
                if (endpoint.collect(block, &workerTimes[measurements], &deliveries[measurements], &queues[measurements]))
                    ++measurements;
                else if (!firstMissBlock)
                    firstMissBlock = block;
            }
            if (block < blocks)
                endpoint.submit(block + 1, input);
        }
        if (block)
        {
            const auto elapsed = nowNs() - start;
            callbacks[block - 1] = double(elapsed) * 0.001;
            if (elapsed >= static_cast<std::uint64_t>(quantum.count()))
                ++callbackOverruns;
        }
        if (eventWake && block < blocks)
        {
            const auto notifyStart = nowNs();
            for (auto& child : children)
                child->notifyOutsideCallback();
            notificationMax = std::max(notificationMax, nowNs() - notifyStart);
        }
        if (block % 32 == 31)
            for (unsigned route = 0; route < count; ++route)
                if (active[route] && !children[route]->supervise())
                {
                    active[route] = false;
                    ++workerFailures;
                    // Reap on control after the paced loop. Finish serving healthy routes.

                }
    }
    const auto done = Clock::now();
    const auto hostCpuSeconds = double(std::clock() - hostCpuStarted) / CLOCKS_PER_SEC;
    steadyRss = 0;
    maxWorkerRss = 0;
    mach_timebase_info_data_t timebase {};
    check(mach_timebase_info(&timebase) == KERN_SUCCESS && timebase.denom != 0, "read Mach CPU timebase");
    const double tickSeconds = (double(timebase.numer) / timebase.denom) * 1.e-9;
    double steadyWorkerCpu = 0;
    std::array<double, 16> perWorkerCpu {};
    std::array<std::size_t, 16> perWorkerRss {};
    for (unsigned route = 0; route < count; ++route)
    {
        const auto current = children[route]->resources();
        const auto& initial = resourceBaseline[route];
        const auto rss = static_cast<std::size_t>(current.pti_resident_size);
        steadyRss += rss;
        maxWorkerRss = std::max(rss, maxWorkerRss);
        perWorkerRss[route] = rss;
        if (current.pti_total_user >= initial.pti_total_user && current.pti_total_system >= initial.pti_total_system)
        {
            perWorkerCpu[route] = double(current.pti_total_user - initial.pti_total_user
                + current.pti_total_system - initial.pti_total_system) * tickSeconds;
            steadyWorkerCpu += perWorkerCpu[route];
        }
    }
    const auto shutdown = Clock::now();
    std::uint64_t late = 0, dropped = 0, pending = 0, rejected = 0, stale = 0, expired = 0, resets = 0;
    std::uint64_t missing = 0, episodes = 0, recovered = 0, recoveryMax = 0;
    unsigned peakInputs = 0, peakOutputs = 0, schedulerSuccess = 0, schedulerError = 0, legacyOnly = 0;
    double cpu = 0;
    std::size_t maxRss = 0, peakRssSum = 0;
    for (unsigned route = 0; route < count; ++route)
    {
        auto& child = children[route];
        if (!active[route] || !child->shutdown())
        {
            workerFailures += unsigned(active[route]);
            child->terminate();
        }
        legacyOnly += child->legacyOnlyCount();
        cpu += child->cpuSeconds();
        const auto rss = static_cast<std::size_t>(child->usagePeak());
        maxRss = std::max(maxRss, rss);
        peakRssSum += rss;
    }
    for (auto& endpoint : endpoints)
    {
        late += endpoint.late;
        dropped += endpoint.dropped;
        pending += endpoint.pendingAtRead;
        rejected += endpoint.rejectedAtRead;
        stale += endpoint.stale;
        expired += endpoint.expired;
        resets += endpoint.resets;
        missing += endpoint.missing;
        episodes += endpoint.episodes;
        recovered += endpoint.recovered;
        recoveryMax = std::max(recoveryMax, endpoint.maxRecovery);
        peakInputs = std::max(peakInputs, endpoint.peakInputs);
        peakOutputs = std::max(peakOutputs, endpoint.peakOutputs);
        const auto policy = endpoint.mapping->schedulerResult.load();
        schedulerSuccess += policy == 1;
        if (policy > 1)
            schedulerError = policy - 1;
    }
    workerTimes.resize(measurements);
    deliveries.resize(measurements);
    queues.resize(measurements);
    for (auto* times : {&callbacks, &workerTimes, &deliveries, &queues})
        std::ranges::sort(*times);
    const auto q = [](const std::vector<double>& times, double quantile) {
        if (times.empty()) return 0.0;
        return times[std::min(times.size() - 1, std::size_t(std::ceil(quantile * times.size()) - 1))];
    };
    const auto ms = [](auto duration) { return std::chrono::duration<double, std::milli>(duration).count(); };
    std::printf("rate=%u frames=%u tracks=%u blocks=%u late=%llu dropped=%llu overrun=%u late_wakes=%u worker_failures=%u first_miss_block=%u pending_at_read=%llu rejected_at_read=%llu "
                "host_us_p50=%.3f host_us_p95=%.3f host_us_p99=%.3f host_us_max=%.3f "
                "dsp_us_p99=%.3f dsp_us_max=%.3f delivery_us_p99=%.3f delivery_us_max=%.3f queue_us_p99=%.3f queue_us_max=%.3f "
                "startup_ms=%.2f shutdown_ms=%.2f host_cpu_pct=%.2f worker_cpu_pct_including_lifecycle=%.2f steady_worker_cpu_pct=%.2f "
                "steady_rss_bytes=%zu max_worker_steady_rss_bytes=%zu sum_worker_peak_rss_bytes=%zu max_worker_peak_rss_bytes=%zu "
                "stale=%llu expired=%llu resets=%llu missing=%llu episodes=%llu recovered=%llu recovery_max_blocks=%llu recovery_max_ms=%.3f "
                "peak_inputs=%u peak_outputs=%u mach_success=%u mach_error=%u legacy_only=%u host_us_p999=%.3f dsp_us_p50=%.3f dsp_us_p95=%.3f dsp_us_p999=%.3f "
                "queue_us_p50=%.3f queue_us_p95=%.3f queue_us_p999=%.3f delivery_us_p50=%.3f delivery_us_p95=%.3f delivery_us_p999=%.3f\n",
        rate, frames, count, blocks, (unsigned long long)late, (unsigned long long)dropped, callbackOverruns, lateWakes, workerFailures, firstMissBlock,
        (unsigned long long)pending, (unsigned long long)rejected,
        q(callbacks, 0.50), q(callbacks, 0.95), q(callbacks, 0.99), q(callbacks, 1.0),
        q(workerTimes, 0.99), q(workerTimes, 1.0), q(deliveries, 0.99), q(deliveries, 1.0), q(queues, 0.99), q(queues, 1.0),
        ms(ready - launch), ms(Clock::now() - shutdown), hostCpuSeconds * 100000.0 / ms(done - epoch),
        cpu * 100000.0 / ms(Clock::now() - launch), steadyWorkerCpu * 100000.0 / ms(done - epoch),
        steadyRss, maxWorkerRss, peakRssSum, maxRss,
        (unsigned long long)stale, (unsigned long long)expired, (unsigned long long)resets, (unsigned long long)missing,
        (unsigned long long)episodes, (unsigned long long)recovered, (unsigned long long)recoveryMax,
        1000.0 * recoveryMax * frames / rate, peakInputs, peakOutputs, schedulerSuccess, schedulerError, legacyOnly, q(callbacks, 0.999),
        q(workerTimes, 0.5), q(workerTimes, 0.95), q(workerTimes, 0.999),
        q(queues, 0.5), q(queues, 0.95), q(queues, 0.999),
        q(deliveries, 0.5), q(deliveries, 0.95), q(deliveries, 0.999));
    std::printf("notification max_us=%.3f outside_host_endpoint=%d\n", double(notificationMax) * 0.001, int(eventWake));
    for (unsigned route = 0; route < count; ++route)
        std::printf("resource route=%u steady_cpu_pct=%.2f steady_rss_bytes=%zu\n",
            route, perWorkerCpu[route] * 100000.0 / ms(done - epoch), perWorkerRss[route]);
    for (unsigned route = 0; route < count; ++route)
        for (unsigned i = 0; i < endpoints[route].traceCount; ++i)
        {
            const auto& t = endpoints[route].trace[i];
            std::printf("trace route=%u expected=%llu actual=%llu published_input_ns=%llu wake_pickup_ns=%llu "
                        "dsp_start_ns=%llu dsp_end_ns=%llu published_output_ns=%llu host_consume_ns=%llu inputs=%u outputs=%u\n",
                        route, (unsigned long long)t.expected, (unsigned long long)t.actual, (unsigned long long)t.submit,
                        (unsigned long long)t.pickup, (unsigned long long)t.start, (unsigned long long)t.finish,
                        (unsigned long long)t.publish, (unsigned long long)t.consume, t.inputs, t.outputs);
        }
}
}

int main(int argc, char** argv)
{
    try
    {
        check(argc >= 4, "Usage: supervisor worker probe|reject|faults descriptor... or matrix rate frames count seconds descriptor...");
        const std::string mode = argv[2];
        if (mode == "matrix")
        {
            check(argc >= 8, "matrix arguments");
            runMatrixRow(argv[1], {argv + 7, argv + argc}, number(argv[3]), number(argv[4]), number(argv[5]), number(argv[6]));
        }
        else if (mode == "faults")
            exerciseFaults(argv[1], {argv + 3, argv + argc});
        else
        {
            check(mode == "probe" || mode == "reject", "unknown mode");
            desktopProbe(argv[1], {argv + 3, argv + argc}, mode == "reject");
        }
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "supervisor: %s\n", error.what());
        return 1;
    }
}
