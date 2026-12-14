#include "plugins/HostedEffect.h"
#include <CoreFoundation/CoreFoundation.h>
#include <array>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <string_view>

namespace
{
bool number(std::string_view text, unsigned& result)
{
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), result);
    return error == std::errc{} && end == text.data() + text.size();
}
}

int main(int argc, char** argv)
{
    if (argc != 6)
    {
        std::fprintf(stderr, "Usage: KeysPluginInstantiationProbe AU|VST3 id description.xml rate frames\n");
        return 2;
    }
    unsigned rate = 0, frames = 0;
    if (!number(argv[4], rate) || rate < 8000 || rate > 384000 || !number(argv[5], frames)
        || frames == 0 || frames > keys::engine::maxFrames)
        return 2;

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::setvbuf(stderr, nullptr, _IOLBF, 0);
    std::puts("probe_stage=gui_init_begin");
    juce::ScopedJuceInitialiser_GUI init;
    std::puts("probe_stage=gui_init_return");
    juce::PluginDescription description;
    const auto xml = juce::parseXML(juce::File(argv[3]));
    if (!xml || !description.loadFromXml(*xml))
        return 2;

    const auto* fixedHome = std::getenv("CFFIXED_USER_HOME");
    const auto* shellHome = std::getenv("HOME");
    const auto home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const auto matchesHome = [&](const char* path) {
        std::error_code error;
        return path && std::filesystem::equivalent(home.getFullPathName().toStdString(), path, error);
    };
    std::printf("juce=%d.%d.%d rate=%u frames=%u fixed_home_requested=%d juce_home_matches_fixed=%d juce_home_matches_home=%d\n",
                JUCE_MAJOR_VERSION, JUCE_MINOR_VERSION, JUCE_BUILDNUMBER, rate, frames,
                fixedHome != nullptr, matchesHome(fixedHome), matchesHome(shellHome));

    using namespace keys::plugins;
    int result = -1;
    const auto begin = juce::Time::getMillisecondCounterHiRes();
    loadPlugin({{argv[1], argv[2]}, description, double(rate), static_cast<int>(frames), false, {}, true},
        [&](PluginLoadResult loaded)
        {
            std::printf("probe_stage=load_complete status=%d duration_ms=%.3f error=%s\n", int(loaded.status),
                        juce::Time::getMillisecondCounterHiRes() - begin, loaded.error.toRawUTF8());
            if (!loaded.lease || loaded.status != PluginLoadStatus::prepared)
            {
                result = 3;
                return;
            }
            {
                HostedEffect effect(std::move(loaded.lease), rate, frames);
                unsigned latency = 0, tail = 0;
                std::puts("probe_stage=effect_timing_begin");
                if (!effect.readTiming(latency, tail))
                {
                    std::puts("probe_stage=effect_timing_rejected");
                    result = 4;
                    return;
                }
                std::printf("probe_stage=effect_timing_return latency_samples=%u tail_samples=%u\n", latency, tail);
                std::puts("probe_stage=process_begin");
                std::array<float, keys::engine::maxFrames> left{}, right{};
                double inputEnergy = 0, outputEnergy = 0, difference = 0;
                const auto started = juce::Time::getMillisecondCounterHiRes();
                for (unsigned block = 0; block < 32; ++block)
                {
                    for (unsigned i = 0; i < frames; ++i)
                    {
                        left[i] = 0.125f * std::sin(0.19 * (block * frames + i));
                        right[i] = 0.0625f * std::sin(0.57 * (block * frames + i));
                        inputEnergy += left[i] * left[i] + right[i] * right[i];
                    }
                    const auto dryLeft = left, dryRight = right;
                    if (!effect.process(left.data(), right.data(), frames))
                    {
                        std::puts("probe_stage=process_failed");
                        result = 5;
                        return;
                    }
                    for (unsigned i = 0; i < frames; ++i)
                    {
                        outputEnergy += left[i] * left[i] + right[i] * right[i];
                        const auto dl = left[i] - dryLeft[i], dr = right[i] - dryRight[i];
                        difference += dl * dl + dr * dr;
                    }
                }
                const auto ratio = outputEnergy / inputEnergy;
                std::printf("probe_stage=process_return blocks=32 duration_ms=%.3f input_energy=%.9g "
                            "output_energy=%.9g difference_energy=%.9g energy_ratio=%.9g\n",
                            juce::Time::getMillisecondCounterHiRes() - started, inputEnergy, outputEnergy, difference, ratio);
                if (description.name == "Keys Effect Probe Fixture" && std::abs(ratio - 0.0625) > 1.0e-7)
                {
                    std::puts("probe_stage=fixture_oracle_failed");
                    result = 5;
                    return;
                }
                std::puts("probe_stage=reset_begin");
                effect.resetAfterDetach();
                if (effect.playbackFailed())
                {
                    result = 5;
                    return;
                }
                std::puts("probe_stage=release_begin");
            }
            std::puts("probe_stage=release_return");
            result = 0;
        });

    // The supervising process supplies the wall-clock timeout. Do not attempt
    // to interrupt an in-flight JUCE call from another thread.
    while (result == -1)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, true);
    return result;
}
