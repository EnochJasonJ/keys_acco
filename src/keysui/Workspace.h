#pragma once

#include <functional>
#include <memory>
#include <string>

namespace keys { class Composition; }
namespace keys::ui
{
// MainWindow owns the workspace. Composition, JUCE callbacks and file dialogs
// retain their existing owner and outlive every window resource below.
struct WorkspaceOptions
{
    bool metrics = false;
    bool replay = false;
    bool replayEdits = false;
    bool arrangement = false;
    bool replayArrangement = false;
    bool replayPlacements = false;
    std::string capture;
};

struct AudioTelemetry
{
    double load = 0;
    unsigned rate = 0, frames = 0;
};

class Workspace
{
public:
    Workspace(Composition&, std::function<void()> quit, std::function<void()> showReact,
              std::function<AudioTelemetry()> audio, WorkspaceOptions);
    ~Workspace();
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;

private:
    class Impl;
    std::unique_ptr<Impl> impl;
};
}
