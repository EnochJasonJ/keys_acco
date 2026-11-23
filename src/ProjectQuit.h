#pragma once

namespace keys
{
// Message-thread state for one native quit request and its asynchronous save.
class ProjectQuit
{
public:
    enum class Action { wait, confirm, save, quit };
    enum class Choice { cancel, discard, save };

    void modified() noexcept { dirty = true; }
    void markClean() noexcept { dirty = false; }
    bool hasChanges() const noexcept { return dirty; }

    Action request(bool fileDialogOpen) noexcept
    {
        if (phase != Phase::idle || fileDialogOpen)
            return Action::wait;
        if (!dirty)
            return approve();
        phase = Phase::confirming;
        return Action::confirm;
    }

    Action choose(Choice choice) noexcept
    {
        if (phase != Phase::confirming)
            return Action::wait;
        if (choice == Choice::discard)
            return approve();
        phase = choice == Choice::save ? Phase::saving : Phase::idle;
        return choice == Choice::save ? Action::save : Action::wait;
    }

    Action saved(bool succeeded) noexcept
    {
        if (phase != Phase::saving)
            return Action::wait;
        if (succeeded && !dirty)
            return approve();
        phase = Phase::idle;
        return Action::wait;
    }

    void resetRequest() noexcept { phase = Phase::idle; }

    bool pending() const noexcept { return phase != Phase::idle; }

private:
    enum class Phase { idle, confirming, saving, approved };
    Action approve() noexcept
    {
        phase = Phase::approved;
        return Action::quit;
    }
    Phase phase = Phase::idle;
    bool dirty = false;
};
}
