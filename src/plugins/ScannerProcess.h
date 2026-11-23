#pragma once

#include "ScannerProtocol.h"
#include <chrono>
#include <stop_token>

namespace keys::plugins
{
juce::var runScanner(const juce::File& executable, const juce::StringArray& arguments,
                     std::chrono::milliseconds timeout, std::stop_token stop = {});
}
