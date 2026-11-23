#include "ScannerProcess.h"
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <crt_externs.h>

namespace keys::plugins
{
juce::var runScanner(const juce::File& executable, const juce::StringArray& arguments,
                     std::chrono::milliseconds timeout, std::stop_token stop)
{
    const auto failure = [](const char* error) { return envelope(false, juce::Array<juce::var>{}, error); };
    if (!executable.existsAsFile())
        return failure("Scanner helper is missing");
    int descriptors[2];
    if (pipe(descriptors) != 0)
        return failure("Could not open scanner pipe");
    const auto reader = descriptors[0], writer = descriptors[1];
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions) != 0)
    {
        close(reader);
        close(writer);
        return failure("Could not configure scanner process");
    }
    const bool ready = fcntl(reader, F_SETFL, O_NONBLOCK) == 0
        && fcntl(reader, F_SETFD, FD_CLOEXEC) == 0
        && fcntl(writer, F_SETFD, FD_CLOEXEC) == 0
        && posix_spawn_file_actions_addclose(&actions, reader) == 0
        && posix_spawn_file_actions_adddup2(&actions, writer, STDOUT_FILENO) == 0
        && posix_spawn_file_actions_addclose(&actions, writer) == 0
        && posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0) == 0
        && posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0) == 0;

    auto argvStrings = arguments;
    argvStrings.insert(0, executable.getFullPathName());
    std::vector<char*> argv;
    for (const auto& value : argvStrings)
        argv.push_back(const_cast<char*>(value.toRawUTF8()));
    argv.push_back(nullptr);
    pid_t child = 0;
    const bool started = ready && posix_spawn(&child, argv[0], &actions, nullptr, argv.data(), *_NSGetEnviron()) == 0;
    posix_spawn_file_actions_destroy(&actions);
    close(writer);
    if (!started)
    {
        close(reader);
        return failure("Could not launch scanner helper");
    }

    const auto deadline = std::chrono::steady_clock::now() + timeout;
    juce::MemoryBlock body;
    std::array<char, 8192> buffer{};
    int status = 0;
    bool eof = false, exited = false;
    const char* error = nullptr;
    while (!exited || !eof)
    {
        if (stop.stop_requested() || std::chrono::steady_clock::now() >= deadline)
        {
            error = stop.stop_requested() ? "Scan cancelled" : "Scanner timed out";
            break;
        }
        if (!eof)
        {
            const auto count = read(reader, buffer.data(), buffer.size());
            if (count > 0)
            {
                if (body.getSize() + static_cast<size_t>(count) > maxReplyBytes)
                {
                    error = "Scanner response exceeds the limit";
                    break;
                }
                body.append(buffer.data(), static_cast<size_t>(count));
                continue;
            }
            eof = count == 0;
            if (count < 0 && errno != EAGAIN && errno != EINTR)
            {
                error = "Could not read scanner response";
                break;
            }
        }
        if (!exited)
        {
            const auto waited = waitpid(child, &status, WNOHANG);
            exited = waited == child;
            if (waited < 0 && errno != EINTR)
            {
                exited = true;
                error = "Scanner process status was unavailable";
                break;
            }
            if (exited && (!WIFEXITED(status) || WEXITSTATUS(status) != 0))
            {
                error = "Scanner crashed or terminated unexpectedly";
                break;
            }
        }
        if (!exited || !eof)
        {
            pollfd fd{eof ? -1 : reader, POLLIN, 0};
            poll(&fd, 1, 20);
        }
    }
    close(reader);
    if (!exited)
    {
        kill(child, SIGKILL);
        while (waitpid(child, &status, 0) < 0 && errno == EINTR) {}
    }
    if (error)
        return failure(error);
    if (body.isEmpty() || std::memchr(body.getData(), 0, body.getSize()) != nullptr
        || !juce::CharPointer_UTF8::isValidString(static_cast<const char*>(body.getData()), static_cast<int>(body.getSize())))
        return failure("Invalid scanner response");
    const auto parsed = parseReply(juce::String::fromUTF8(static_cast<const char*>(body.getData()), static_cast<int>(body.getSize())));
    return parsed.value_or(failure("Invalid scanner response"));
}
}
