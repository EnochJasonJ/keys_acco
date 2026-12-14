// Standalone arm64/macOS feasibility fixture. No device, vendor, or application code.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <libproc.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace
{
constexpr unsigned rate = 48000, maxFrames = 512, maxRoutes = 16, slotsPerRoute = 3;
constexpr int workerFd = 37;
enum SlotState : unsigned { empty, input, output };
enum Fault : unsigned { healthy, slow, crash, stale };
enum Control : unsigned { noRequest, closeEditor };
static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);

struct Midi { unsigned offset = 0, velocity = 0; };
struct alignas(64) Slot
{
    std::atomic<unsigned> state{empty};
    unsigned sequence = 0, generation = 0, frames = 0, stages = 0;
    Midi midi;
    float gain = 1;
    std::uint64_t submitted = 0, finished = 0;
    std::array<float, 2 * maxFrames> audio{};
};
struct alignas(64) Route
{
    std::atomic<unsigned> fault{healthy};
    std::array<Slot, slotsPerRoute> slots;
};
struct alignas(64) WorkerState
{
    std::atomic<unsigned> ready{}, quit{}, command{}, commandGeneration{}, replyGeneration{}, editorOpen{1};
};
struct Layout
{
    std::array<Route, maxRoutes> routes;
    std::array<WorkerState, maxRoutes> workers;
};

[[noreturn]] void fail(const char* message)
{
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
}
void require(bool ok, const char* message) { if (!ok) fail(message); }

class Mapping
{
public:
    Mapping()
    {
        char name[] = "/tmp/keys-plugin-process.XXXXXX";
        fd = mkstemp(name);
        require(fd >= 0, "mkstemp failed");
        require(unlink(name) == 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == 0, "private backing file failed");
        require(ftruncate(fd, sizeof(Layout)) == 0, "mapping resize failed");
        data = ::new (map(fd)) Layout;
    }
    ~Mapping() { data->~Layout(); munmap(data, sizeof(Layout)); close(fd); }
    static void* map(int fd)
    {
        auto* address = mmap(nullptr, sizeof(Layout), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        require(address != MAP_FAILED, "mmap failed");
        return address;
    }
    int fd;
    Layout* data;
};

std::uint64_t nowNs()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
}

void dsp(float* audio, unsigned frames, Midi midi, float gain, unsigned stages)
{
    for (unsigned stage = 0; stage < stages; ++stage)
        for (unsigned ch = 0; ch < 2; ++ch)
            for (unsigned i = 0; i < frames; ++i)
            {
                auto& sample = audio[ch * maxFrames + i];
                const float eventGain = i < midi.offset ? 1.0f : 1.0f - float(midi.velocity) / 256.0f;
                sample = std::clamp(sample * gain * eventGain, -0.75f, 0.75f);
            }
}

int worker(unsigned index, unsigned first, unsigned count, bool initHang)
{
    auto* data = static_cast<Layout*>(Mapping::map(workerFd));
    close(workerFd);
    if (initHang)
        for (;;) pause();
    auto& status = data->workers[index];
    status.ready.store(1, std::memory_order_release);
    while (!status.quit.load(std::memory_order_acquire))
    {
        if (status.command.exchange(noRequest, std::memory_order_acquire) == closeEditor)
        {
            status.editorOpen.store(0, std::memory_order_relaxed);
            status.replyGeneration.store(status.commandGeneration.load(std::memory_order_relaxed), std::memory_order_release);
        }
        bool didWork = false;
        for (unsigned r = first; r < first + count; ++r)
        {
            auto& route = data->routes[r];
            Slot* next = nullptr;
            for (auto& slot : route.slots)
                if (slot.state.load(std::memory_order_acquire) == input && (!next || slot.sequence < next->sequence))
                    next = &slot;
            if (!next)
                continue;
            auto& job = *next;
            const auto fault = route.fault.exchange(healthy, std::memory_order_relaxed);
            if (fault == crash)
                raise(SIGABRT);
            if (fault == slow)
                std::this_thread::sleep_for(15ms);
            if (fault == stale)
                --job.generation;
            dsp(job.audio.data(), job.frames, job.midi, job.gain, job.stages);
            job.finished = nowNs();
            job.state.store(output, std::memory_order_release);
            didWork = true;
        }
        if (!didWork)
            std::this_thread::sleep_for(50us);
    }
    munmap(data, sizeof(Layout));
    return 0;
}

double seconds(timeval time) { return double(time.tv_sec) + double(time.tv_usec) * 1.0e-6; }
double cpu(const rusage& usage) { return seconds(usage.ru_utime) + seconds(usage.ru_stime); }

struct Child
{
    Child(const char* executable, Mapping& map, unsigned workerIndex, unsigned first, unsigned count, bool hang = false)
        : state(map.data->workers[workerIndex])
    {
        posix_spawn_file_actions_t actions;
        require(posix_spawn_file_actions_init(&actions) == 0, "spawn actions failed");
        require(posix_spawn_file_actions_adddup2(&actions, map.fd, workerFd) == 0, "worker FD transfer failed");
        auto i = std::to_string(workerIndex), r = std::to_string(first), n = std::to_string(count);
        char* args[] {const_cast<char*>(executable), const_cast<char*>("--worker"), i.data(), r.data(), n.data(),
                       const_cast<char*>(hang ? "hang" : "ready"), nullptr};
        const auto result = posix_spawn(&pid, executable, &actions, nullptr, args, environ);
        posix_spawn_file_actions_destroy(&actions);
        require(result == 0, "worker spawn failed");
    }
    ~Child() { if (pid != 0) finish(true); }
    Child(const Child&) = delete;
    Child& operator=(const Child&) = delete;
    bool ready() const { return state.ready.load(std::memory_order_acquire) != 0; }
    bool poll()
    {
        if (pid != 0 && wait4(pid, &status, WNOHANG, &usage) == pid)
            pid = 0;
        return pid == 0;
    }
    void finish(bool killFirst)
    {
        if (poll())
            return;
        if (killFirst)
            kill(pid, SIGKILL);
        else
            state.quit.store(1, std::memory_order_release);
        const auto limit = Clock::now() + 250ms;
        while (!poll() && Clock::now() < limit)
            std::this_thread::sleep_for(200us);
        if (pid != 0 && !killFirst)
            finish(true);
        require(pid == 0, "worker did not reap before control deadline");
    }
    pid_t pid = 0;
    int status = 0;
    rusage usage{};
    WorkerState& state;
};

template<class Predicate>
bool await(Predicate check, std::chrono::milliseconds timeout)
{
    const auto deadline = Clock::now() + timeout;
    while (!check() && Clock::now() < deadline)
        std::this_thread::sleep_for(100us);
    return check();
}

Midi midiFor(unsigned sequence, unsigned frames) { return {sequence % frames, sequence % 127}; }
float inputFor(unsigned sequence) { return sequence % 2 ? 0.5f : 0.25f; }
float expectedFor(unsigned sequence, unsigned frames, unsigned stages)
{
    const auto midi = midiFor(sequence, frames);
    float contribution = inputFor(sequence);
    for (unsigned stage = 0; stage < stages; ++stage)
        contribution *= 0.5f * (midi.offset == 0 ? 1.0f - float(midi.velocity) / 256.0f : 1.0f);
    return contribution;
}

struct Endpoint
{
    std::array<float, 2 * maxFrames> destination{};
    std::array<float, 2 * maxFrames> source{};
    unsigned generation = 1, late = 0, drops = 0, staleCount = 0, received = 0, wrong = 0;
    std::uint64_t roundTrip = 0, delivery = 0;

    // Simulated callback. Exactly one non-blocking look at the expected prior
    // output, no retry. Late slots are discarded only after the producer releases them.
    void step(Route* route, unsigned sequence, unsigned frames, unsigned stages)
    {
        source.fill(inputFor(sequence));
        if (!route)
        {
            destination = source;
            dsp(destination.data(), frames, midiFor(sequence, frames), 0.5f, stages);
            wrong += std::abs(destination[0] - expectedFor(sequence, frames, stages)) > 1.0e-6f;
            return;
        }
        roundTrip = 0;
        delivery = 0;
        if (sequence != 0)
        {
            auto& previous = route->slots[(sequence - 1) % slotsPerRoute];
            if (previous.state.load(std::memory_order_acquire) == output
                && previous.sequence == sequence - 1 && previous.generation == generation)
            {
                for (unsigned ch = 0; ch < 2; ++ch)
                    std::copy_n(previous.audio.data() + ch * maxFrames, frames, destination.data() + ch * maxFrames);
                roundTrip = previous.finished - previous.submitted;
                delivery = nowNs() - previous.submitted;
                ++received;
                wrong += std::abs(destination[0] - expectedFor(sequence - 1, frames, stages)) > 1.0e-6f;
                previous.state.store(empty, std::memory_order_release);
            }
            else
            {
                destination.fill(0);
                ++late;
                if (previous.state.load(std::memory_order_acquire) == output && previous.sequence == sequence - 1)
                {
                    ++staleCount;
                    previous.state.store(empty, std::memory_order_release);
                }
            }
        }

        auto& next = route->slots[sequence % slotsPerRoute];
        const auto status = next.state.load(std::memory_order_acquire);
        if (status == input)
        {
            ++drops;
            return;
        }
        next.sequence = sequence;
        next.generation = generation;
        next.frames = frames;
        next.stages = stages;
        next.midi = midiFor(sequence, frames);
        next.gain = 0.5f;
        for (unsigned ch = 0; ch < 2; ++ch)
            std::copy_n(source.data() + ch * maxFrames, frames, next.audio.data() + ch * maxFrames);
        next.submitted = nowNs(); // Measurement only. No telemetry clock is required by the protocol.
        next.state.store(input, std::memory_order_release);
    }
};

double quantile(std::vector<double>& values, double fraction)
{
    if (values.empty())
        return 0;
    const auto index = static_cast<std::size_t>(std::ceil(fraction * double(values.size())) - 1);
    std::nth_element(values.begin(), values.begin() + index, values.end());
    return values[index];
}

struct Memory { std::uint64_t rss = 0, footprint = 0; };
Memory memory(pid_t pid)
{
    rusage_info_v4 usage{};
    if (proc_pid_rusage(pid, RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&usage)) != 0)
        return {};
    return {usage.ri_resident_size, usage.ri_phys_footprint};
}

void benchmark(const char* executable, unsigned frames, unsigned routes, unsigned stages, unsigned group, bool ipc)
{
    Mapping mapping;
    auto& shared = *mapping.data;
    std::array<Endpoint, maxRoutes> host;
    std::vector<std::unique_ptr<Child>> children;
    if (ipc)
        for (unsigned first = 0; first < routes; first += group)
            children.push_back(std::make_unique<Child>(executable, mapping, unsigned(children.size()),
                                                      first, std::min(group, routes - first)));
    require(await([&] { return std::ranges::all_of(children, [](const auto& c) { return c->ready(); }); }, 1000ms),
            "benchmark worker did not initialize");

    const auto period = std::chrono::nanoseconds(1'000'000'000ull * frames / rate);
    const unsigned warm = 32, blocks = rate * 2 / frames;
    std::vector<double> callback, workerTime, delivery, wake;
    callback.reserve(blocks);
    workerTime.reserve(blocks * routes);
    delivery.reserve(blocks * routes);
    wake.reserve(blocks);
    auto next = Clock::now();
    rusage hostStart{}, hostEnd{};
    unsigned wakeDeadline = 0, callbackDeadline = 0, baseLate = 0, baseDrops = 0;
    struct Memory sampled{};
    for (unsigned i = 0; i < warm + blocks; ++i)
    {
        if (i == warm / 2)
        {
            // Measure memory before steady timing, then give the pipeline time to settle.
            sampled = memory(getpid());
            for (const auto& child : children)
            {
                const auto extra = memory(child->pid);
                sampled.rss += extra.rss;
                sampled.footprint += extra.footprint;
            }
            next = Clock::now();
        }
        if (i == warm)
        {
            getrusage(RUSAGE_SELF, &hostStart);
            for (unsigned r = 0; r < routes; ++r)
            {
                baseLate += host[r].late;
                baseDrops += host[r].drops;
            }
        }
        std::this_thread::sleep_until(next);
        const auto begin = Clock::now();
        for (unsigned r = 0; r < routes; ++r)
            host[r].step(ipc ? &shared.routes[r] : nullptr, i, frames, stages);
        const auto end = Clock::now();
        if (i >= warm)
        {
            callback.push_back(std::chrono::duration<double, std::micro>(end - begin).count());
            wake.push_back(std::chrono::duration<double, std::micro>(begin - next).count());
            wakeDeadline += begin - next >= period;
            callbackDeadline += end - begin >= period;
            for (unsigned r = 0; r < routes; ++r)
                if (host[r].delivery != 0)
                {
                    workerTime.push_back(double(host[r].roundTrip) / 1000.0);
                    delivery.push_back(double(host[r].delivery) / 1000.0);
                }
        }
        next += period;
    }
    getrusage(RUSAGE_SELF, &hostEnd);
    double workerCpu = 0;
    for (auto& child : children)
    {
        child->finish(false);
        require(WIFEXITED(child->status) && WEXITSTATUS(child->status) == 0, "benchmark worker exit failed");
        workerCpu += cpu(child->usage);
    }
    unsigned late = 0, drops = 0, wrong = 0;
    for (unsigned r = 0; r < routes; ++r)
    {
        late += host[r].late;
        drops += host[r].drops;
        wrong += host[r].wrong;
    }
    require(wrong == 0, "sample sequence or DSP mismatch");
    const auto secondsMeasured = double(blocks * frames) / rate;
    std::printf("%s,%u,%u,%u,%zu,%u,%u,%u,%u,%u,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f,"
                "%.3f,%.3f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f\n",
        ipc ? "ipc" : "local", frames, routes, stages, children.size(), blocks, late - baseLate, drops - baseDrops,
        wakeDeadline, callbackDeadline, quantile(callback, .50), quantile(callback, .95), quantile(callback, .99),
        quantile(callback, 1.0), quantile(workerTime, .50), quantile(workerTime, .95), quantile(workerTime, .99),
        quantile(workerTime, 1.0), quantile(delivery, .50), quantile(delivery, .99), quantile(delivery, 1.0),
        quantile(wake, .99), ipc ? double(frames) / rate * 1000.0 : 0.0,
        100 * (cpu(hostEnd) - cpu(hostStart)) / secondsMeasured, 100 * workerCpu / secondsMeasured,
        double(sampled.rss) / 1048576.0, double(sampled.footprint) / 1048576.0);
}

void failures(const char* executable)
{
    constexpr unsigned frames = 128;
    Mapping active, candidate;
    Child good(executable, active, 0, 0, 1);
    require(await([&] { return good.ready(); }, 1000ms), "healthy route not ready");
    Endpoint keep;
    unsigned sequence = 0;
    const auto tick = [&] { keep.step(&active.data->routes[0], sequence++, frames, 1); };
    {
        Child hang(executable, candidate, 0, 0, 1, true);
        const auto start = Clock::now();
        bool blocked = false;
        std::jthread supervisor([&] {
            std::this_thread::sleep_for(36ms);
            blocked = !hang.ready() && !hang.poll();
            hang.finish(true);
        });
        for (unsigned i = 0; i < 16; ++i)
        {
            tick();
            std::this_thread::sleep_for(3ms);
        }
        supervisor.join();
        require(blocked && keep.received >= 8, "initialization hang interrupted existing route");
        require(WIFSIGNALED(hang.status) && WTERMSIG(hang.status) == SIGKILL, "initialization worker not terminated");
        std::printf("initialization_timeout=pass failed_replacement_kept_old=pass elapsed_ms=%.3f healthy_received=%u\n",
                    std::chrono::duration<double, std::milli>(Clock::now() - start).count(), keep.received);
    }

    Mapping isolated;
    Child other(executable, isolated, 0, 0, 1);
    require(await([&] { return other.ready(); }, 1000ms), "test worker not ready");
    Endpoint faulted;
    auto& route = isolated.data->routes[0];
    route.fault.store(stale);
    faulted.step(&route, 0, frames, 1);
    require(await([&] { return route.slots[0].state.load() == output; }, 100ms), "stale output missing");
    faulted.step(&route, 1, frames, 1);
    require(faulted.staleCount == 1 && faulted.destination[0] == 0, "stale generation was consumed");

    auto& editor = isolated.data->workers[0];
    editor.commandGeneration.store(9);
    editor.command.store(closeEditor, std::memory_order_release);
    require(await([&] { return editor.replyGeneration.load(std::memory_order_acquire) == 9; }, 100ms)
            && editor.editorOpen.load() == 0, "editor close acknowledgement failed");
    editor.commandGeneration.store(8);
    editor.command.store(closeEditor, std::memory_order_release);
    require(await([&] { return editor.replyGeneration.load(std::memory_order_acquire) == 8; }, 100ms)
            && editor.replyGeneration.load() != 9, "stale editor response was not distinguishable");

    route.fault.store(slow);
    faulted.step(&route, 2, frames, 1);
    const auto late = faulted.late;
    const auto priorHealthy = keep.received;
    for (unsigned i = 3; i < 11; ++i)
    {
        tick();
        std::this_thread::sleep_for(2700us);
        faulted.step(&route, i, frames, 1);
    }
    require(faulted.late > late && keep.received > priorHealthy && faulted.wrong == 0,
            "deadline failure contaminated the independent route or replayed late samples");
    route.fault.store(crash);
    for (unsigned i = 11; i < 22 && !other.poll(); ++i)
    {
        faulted.step(&route, i, frames, 1);
        tick();
        std::this_thread::sleep_for(3ms);
    }
    require(await([&] { return other.poll(); }, 100ms) && WIFSIGNALED(other.status)
            && WTERMSIG(other.status) == SIGABRT, "processor crash not observed");
    Mapping replacement;
    Child restarted(executable, replacement, 0, 0, 1);
    require(await([&] { return restarted.ready(); }, 1000ms), "fresh generation did not restart");
    Endpoint clean;
    clean.generation = 2;
    clean.step(&replacement.data->routes[0], 0, frames, 1);
    require(await([&] { return replacement.data->routes[0].slots[0].state.load() == output; }, 100ms),
            "replacement did not render");
    clean.step(&replacement.data->routes[0], 1, frames, 1);
    require(clean.received == 1 && clean.wrong == 0, "replacement output invalid");
    restarted.finish(true);
    clean.step(&replacement.data->routes[0], 2, frames, 1);
    clean.step(&replacement.data->routes[0], 3, frames, 1);
    require(clean.destination[0] == 0 && clean.late != 0, "terminated route did not enter bounded silence");
    tick();
    std::printf("stale_audio=pass stale_editor_ack=pass editor_close_model=pass overrun_late=%u drops=%u "
                "processor_crash_signal=%d worker_kill_signal=%d new_generation=pass unaffected_received=%u\n",
                faulted.late, faulted.drops, WTERMSIG(other.status), WTERMSIG(restarted.status), keep.received);

    Mapping group;
    Child grouped(executable, group, 0, 0, 2);
    require(await([&] { return grouped.ready(); }, 1000ms), "group not ready");
    Endpoint broken, sibling;
    group.data->routes[0].fault.store(crash);
    broken.step(&group.data->routes[0], 0, frames, 1);
    sibling.step(&group.data->routes[1], 0, frames, 1);
    require(await([&] { return grouped.poll(); }, 100ms) && WIFSIGNALED(grouped.status), "group did not crash");
    sibling.step(&group.data->routes[1], 1, frames, 1);
    require(sibling.destination[0] == 0 && sibling.late == 1, "group sibling failure was not visible");
    std::puts("grouped_crash_collateral=pass");

    Mapping serial;
    Child upstream(executable, serial, 0, 0, 1);
    Child downstream(executable, serial, 1, 1, 1);
    require(await([&] { return upstream.ready() && downstream.ready(); }, 1000ms), "serial workers not ready");
    auto& first = serial.data->routes[0].slots[0];
    auto& second = serial.data->routes[1].slots[1];
    first.frames = second.frames = frames;
    first.stages = second.stages = 1;
    first.gain = second.gain = 0.5f;
    first.audio[0] = 1.0f;
    first.state.store(input, std::memory_order_release); // Callback 0.
    require(await([&] { return first.state.load(std::memory_order_acquire) == output; }, 100ms),
            "first serial stage failed");
    second.sequence = 1;
    second.audio = first.audio;
    second.state.store(input, std::memory_order_release); // Callback 1 relays the previous quantum.
    require(await([&] { return second.state.load(std::memory_order_acquire) == output; }, 100ms)
            && second.audio[0] == 0.25f, "second serial stage failed");
    std::puts("serial_worker_impulse=pass consumed_at_callback=2 pipeline_frames=256");
}
}

int main(int argc, char** argv)
{
    if (argc == 6 && std::strcmp(argv[1], "--worker") == 0)
        return worker(unsigned(std::atoi(argv[2])), unsigned(std::atoi(argv[3])), unsigned(std::atoi(argv[4])),
                      std::strcmp(argv[5], "hang") == 0);
    const rlimit noCore{0, 0};
    setrlimit(RLIMIT_CORE, &noCore);
    if (argc == 2 && std::strcmp(argv[1], "--failures") == 0)
    {
        failures(argv[0]);
        return 0;
    }

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::puts("mode,frames,routes,effects_per_route,workers,blocks,late_route_blocks,dropped_inputs,late_wakes,"
              "callback_overruns,callback_us_p50,callback_us_p95,callback_us_p99,callback_us_max,"
              "worker_us_p50,worker_us_p95,worker_us_p99,worker_us_max,delivery_us_p50,delivery_us_p99,"
              "delivery_us_max,wake_us_p99,pipeline_ms,"
              "app_cpu_pct,worker_cpu_pct_including_startup,rss_sum_mib,physical_footprint_sum_mib");
    for (unsigned frames : {64u, 128u, 256u, 512u})
        for (unsigned routes : {1u, 4u, 8u})
        {
            const unsigned stages = routes == 1 ? 1 : 2;
            benchmark(argv[0], frames, routes, stages, 1, false);
            benchmark(argv[0], frames, routes, stages, 1, true);
            if (routes > 1)
                benchmark(argv[0], frames, routes, stages, 4, true);
        }
}
