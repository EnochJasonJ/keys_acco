#pragma once

#include <array>
#include <chrono>
#include <cstddef>

namespace keys::editing
{
// Opt-in control-thread diagnostic. Neither the scope nor the clock is used
// by audio callbacks. A null capture leaves timing disabled.
enum class EditStage : std::size_t
{
    admission, target, copy, selection, adjust, revision, validation, history,
    plan, prepare, playbackIds, playbackSort, publish, nativeSnapshot, nativeIndex,
    reactSnapshot, transaction, count
};

inline constexpr std::array editStageNames{
    "admission", "target", "copy", "selection", "adjust", "revision", "validation", "history",
    "plan", "prepare", "playbackIds", "playbackSort", "publish", "nativeSnapshot", "nativeIndex",
    "reactSnapshot", "transaction"
};
using EditTimes = std::array<double, static_cast<std::size_t>(EditStage::count)>;
static_assert(editStageNames.size() == EditTimes{}.size());
inline thread_local EditTimes* editTimes = nullptr;

class CaptureEditTimes
{
public:
    explicit CaptureEditTimes(EditTimes& result) noexcept : previous(editTimes) { editTimes = &result; }
    ~CaptureEditTimes() { editTimes = previous; }
    CaptureEditTimes(const CaptureEditTimes&) = delete;
    CaptureEditTimes& operator=(const CaptureEditTimes&) = delete;
private:
    EditTimes* const previous;
};

class EditTimer
{
public:
    explicit EditTimer(EditStage stage) noexcept
        : result(editTimes), index(static_cast<std::size_t>(stage)), start(result ? Clock::now() : Clock::time_point{}) {}
    ~EditTimer()
    {
        if (result)
            (*result)[index] += std::chrono::duration<double, std::micro>(Clock::now() - start).count();
    }
    EditTimer(const EditTimer&) = delete;
    EditTimer& operator=(const EditTimer&) = delete;
private:
    using Clock = std::chrono::steady_clock;
    EditTimes* const result;
    const std::size_t index;
    const Clock::time_point start;
};
}
