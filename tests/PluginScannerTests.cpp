#include "plugins/PluginRegistry.h"
#include "application/InstrumentCatalogue.h"
#include <cstdlib>
#include <iostream>
#include <signal.h>
#include <unistd.h>

using namespace keys::plugins;
using namespace std::chrono_literals;

#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)

namespace
{
juce::var metadata(const juce::String& path)
{
    return object({{"format", "VST3"}, {"id", "fixture-id"}, {"name", "Fixture"}, {"vendor", "Keys"},
                   {"instrument", true}, {"location", path}, {"description", "<PLUGIN/>"}});
}

int fixture(int argc, char** argv)
{
    const juce::String action(argv[2]), format(argv[3]);
    if (action == "crash")
        raise(SIGABRT);
    if (action == "terminate")
        return 7;
    if (action == "hang")
        std::this_thread::sleep_for(10s);
    if (action == "malformed")
    {
        std::cout << "{invalid";
        return 0;
    }
    if (action == "huge")
    {
        std::cout << std::string(maxReplyBytes + 1, 'x');
        return 0;
    }

    juce::Array<juce::var> items;
    if (action == "enumerate")
    {
        if (format == "VST3")
            items = {"/0-crash.vst3", "/1-valid.vst3", "/2-duplicate.vst3", "/1-valid.vst3", "invalid"};
    }
    else if (action == "inspect" && argc == 5)
    {
        if (juce::String(argv[4]) == "/0-crash.vst3")
            raise(SIGABRT);
        items.add(metadata(argv[4]));
    }
    std::cout << juce::JSON::toString(envelope(true, items), true);
    return 0;
}

juce::var waitForScan(PluginRegistry& registry)
{
    const auto deadline = std::chrono::steady_clock::now() + 8s;
    for (;;)
    {
        auto result = registry.status();
        if (!static_cast<bool>(result["running"]))
            return result;
        CHECK(std::chrono::steady_clock::now() < deadline);
        std::this_thread::sleep_for(10ms);
    }
}
}

int main(int argc, char** argv)
{
    if (argc >= 4 && juce::String(argv[1]) == "1")
        return fixture(argc, argv);
    CHECK(argc == 2);
    const auto self = juce::File::getSpecialLocation(juce::File::currentExecutableFile);
    const juce::File helper(argv[1]);
    CHECK(validMetadata(metadata("/fixture.vst3")));
    CHECK(!validCandidate("VST3", "relative.vst3"));
    CHECK(!validCandidate("CLAP", "/fixture.vst3"));
    const juce::String fixtureLabel = "Fixture Synth · Keys Audio · VST3";
    const auto matches = [&fixtureLabel](const juce::String& query)
    {
        return keys::application::matchesInstrumentSearch(fixtureLabel,
            juce::StringArray::fromTokens(query.trim(), true));
    };
    CHECK(matches("") && matches("  SYNTH vst3  ") && matches("keys fixture"));
    CHECK(!matches("keys AU nope") && !matches("drums"));
    CHECK(!parseReply("{\"version\":2,\"ok\":true,\"items\":[],\"error\":\"\"}"));
    CHECK(!parseReply("{\"version\":1,\"ok\":true,\"items\":[],\"error\":\"\"}{}"));
    const std::pair<const char*, const char*> failures[] {
        {"crash", "Scanner crashed or terminated unexpectedly"},
        {"terminate", "Scanner crashed or terminated unexpectedly"},
        {"hang", "Scanner timed out"},
        {"malformed", "Invalid scanner response"},
        {"huge", "Scanner response exceeds the limit"}};
    for (const auto& [mode, error] : failures)
    {
        const auto reply = runScanner(self, {"1", mode, "VST3"}, juce::String(mode) == "hang" ? 150ms : 3s);
        CHECK(!static_cast<bool>(reply["ok"]));
        CHECK(reply["error"].toString() == error);
    }
    CHECK(!static_cast<bool>(runScanner(helper, {"1", "inspect", "VST3", "/does-not-exist.vst3"}, 2s)["ok"]));
    CHECK(!static_cast<bool>(runScanner(helper, {"1", "enumerate", "CLAP"}, 2s)["ok"]));
    CHECK(static_cast<bool>(runScanner(self, {"1", "enumerate", "AU"}, 2s)["ok"]));

    juce::TemporaryFile file(juce::File::getCurrentWorkingDirectory().getNonexistentChildFile("scanner-cache", ".json"));
    CHECK(file.getFile().replaceWithText("{\"version\":2,\"ok\":true,\"items\":[],\"error\":\"\"}"));
    PluginRegistry registry(self, file.getFile());
    CHECK(registry.status()["cacheError"].toString().isNotEmpty());
    CHECK(registry.startScan() && !registry.startScan());
    auto result = waitForScan(registry);
    CHECK(result["items"].getArray()->size() == 1);
    CHECK(result["failures"].getArray()->size() == 1);
    CHECK(static_cast<int>(result["completed"]) == 3);
    CHECK(static_cast<bool>(result["cached"]));
    PluginRegistry reopened(self, file.getFile());
    CHECK(reopened.status()["items"].getArray()->size() == 1);
    CHECK(!static_cast<bool>(reopened.status()["running"]));
    CHECK(reopened.descriptionFor("VST3", "fixture-id") == "<PLUGIN/>");
    CHECK(reopened.descriptionFor("AU", "fixture-id").isEmpty());
    CHECK(reopened.descriptionFor("VST3", "unknown").isEmpty());
    CHECK(reopened.status()["failures"].getArray()->size() == 1);
    CHECK(reopened.startScan());
    CHECK(waitForScan(reopened)["items"].getArray()->size() == 1);

    // Simulate a restart with a damaged, unrelated entry in an otherwise readable cache.
    juce::Array<juce::var> mixed{object({{"format", "VST3"}}), metadata("/fixture.vst3")};
    CHECK(file.getFile().replaceWithText(juce::JSON::toString(envelope(true, mixed), true)));
    PluginRegistry recovered({}, file.getFile());
    CHECK(recovered.status()["cacheError"].toString().isNotEmpty());
    CHECK(recovered.descriptionFor("VST3", "fixture-id") == "<PLUGIN/>");
    CHECK(!static_cast<bool>(recovered.status()["running"]));

    CHECK(file.getFile().replaceWithText(R"({"version":)"));
    PluginRegistry corrupt({}, file.getFile());
    CHECK(corrupt.status()["cacheError"].toString().isNotEmpty());
    CHECK(corrupt.descriptionFor("VST3", "fixture-id").isEmpty());
}
