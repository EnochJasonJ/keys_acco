#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "KeysWebAssets.h"
#include <array>
#include <cstring>
#include <functional>

namespace keys
{
inline constexpr int bridgeVersion = 1;
inline constexpr auto stateEvent = "keys.transport.v1";
inline constexpr auto arrangementEvent = "keys.arrangement.v1";
inline constexpr auto editorEvent = "keys.editor.v1";
inline constexpr std::array commandIds {
    "INTRO", "MAIN_A", "MAIN_B", "MAIN_C", "FILL", "BREAK", "ENDING", "START_STOP", "TEMPO_UP", "TEMPO_DOWN"
};

struct TransportSnapshot
{
    bool playing = false, recording = false, countingIn = false;
    int bpm = 108, bar = 0, beat = 0;
    int active = -1, selected = 0, queued = -1;
    juce::String error;
    std::array<int, commandIds.size()> shortcuts {};
    bool operator==(const TransportSnapshot&) const = default;
};

struct EditorSnapshot
{
    int first = 1, last = 1, track = 0, section = 0;
    bool dirty = false, hasMidi = false;
    juce::String name, recordStatus, fileStatus;
    bool operator==(const EditorSnapshot&) const = default;
};

inline juce::var transportResult(bool ok, const juce::String& error = {}, juce::var state = {})
{
    juce::var result(new juce::DynamicObject());
    result.getDynamicObject()->setProperty("ok", ok);
    if (!ok)
        result.getDynamicObject()->setProperty("error", error);
    if (!state.isVoid())
        result.getDynamicObject()->setProperty("state", state);
    return result;
}

class WebTransport final : public juce::WebBrowserComponent
{
public:
    using Request = std::function<juce::var(const juce::var&, WebTransport&)>;

    explicit WebTransport(Request handle)
        : WebBrowserComponent(options(std::move(handle), *this))
    {
        setTitle("React transport");
    }

    void open() { goToURL(getResourceProviderRoot()); }

    juce::var initial(const TransportSnapshot& state)
    {
        remember(state);
        return payload();
    }

    void publish(const TransportSnapshot& state)
    {
        if (remember(state))
            emitEventIfBrowserIsVisible(stateEvent, payload());
    }

    juce::var arrangement(juce::var style)
    {
        juce::var result(new juce::DynamicObject());
        result.getDynamicObject()->setProperty("revision", ++arrangementRevision);
        result.getDynamicObject()->setProperty("style", std::move(style));
        return result;
    }

    juce::var initialEditor(const EditorSnapshot& state)
    {
        rememberEditor(state);
        return editorPayload();
    }

    void publishEditor(const EditorSnapshot& next)
    {
        if (rememberEditor(next))
            emitEventIfBrowserIsVisible(editorEvent, editorPayload());
    }

private:
    bool rememberEditor(const EditorSnapshot& next)
    {
        if (editorRevision != 0 && editor == next)
            return false;
        editor = next;
        ++editorRevision;
        return true;
    }

    juce::var editorPayload() const
    {
        juce::var result(new juce::DynamicObject());
        auto& obj = *result.getDynamicObject();
        obj.setProperty("revision", editorRevision);
        obj.setProperty("first", editor.first);
        obj.setProperty("last", editor.last);
        obj.setProperty("track", editor.track);
        obj.setProperty("section", section(editor.section));
        obj.setProperty("dirty", editor.dirty);
        obj.setProperty("hasMidi", editor.hasMidi);
        obj.setProperty("name", editor.name);
        obj.setProperty("recordStatus", editor.recordStatus);
        obj.setProperty("fileStatus", editor.fileStatus);
        return result;
    }

    bool pageAboutToLoad(const juce::String& url) override
    {
        return url == getResourceProviderRoot() || url == getResourceProviderRoot() + "index.html";
    }

    template <std::size_t N>
    static Resource asset(const char (&bytes)[N], const char* mime)
    {
        Resource result { std::vector<std::byte>(N - 1), mime };
        std::memcpy(result.data.data(), bytes, N - 1);
        return result;
    }

    static Options options(Request handle, WebTransport& owner)
    {
        return Options{}
            .withNativeIntegrationEnabled()
            .withResourceProvider([](const juce::String& path) -> std::optional<Resource>
            {
                if (path == "/" || path == "/index.html")
                    return asset(assets::html, "text/html; charset=utf-8");
                if (path == "/keys.js")
                    return asset(assets::script, "text/javascript; charset=utf-8");
                if (path == "/keys.css")
                    return asset(assets::css, "text/css; charset=utf-8");
                return std::nullopt;
            })
            .withNativeFunction("keysRequest", [handle = std::move(handle), &owner](const auto& args, auto done)
            {
                if (args.size() != 2 || !args[0].isInt() || static_cast<int>(args[0]) != bridgeVersion
                    || args[1].getDynamicObject() == nullptr)
                {
                    done(transportResult(false, "Invalid bridge version or request"));
                    return;
                }
                done(handle(args[1], owner));
            });
    }

    bool remember(const TransportSnapshot& next)
    {
        if (snapshot == next && revision != 0)
            return false;
        snapshot = next;
        ++revision;
        return true;
    }

    static juce::var section(int index)
    {
        constexpr std::array sectionIds { "MAIN_A", "MAIN_B", "INTRO", "FILL", "ENDING", "MAIN_C", "BREAK" };
        return juce::isPositiveAndBelow(index, static_cast<int>(sectionIds.size()))
            ? juce::var(sectionIds[static_cast<std::size_t>(index)]) : juce::var();
    }

    juce::var payload() const
    {
        juce::var result(new juce::DynamicObject());
        auto* object = result.getDynamicObject();
        object->setProperty("version", bridgeVersion);
        object->setProperty("revision", revision);
        object->setProperty("playing", snapshot.playing);
        object->setProperty("recording", snapshot.recording);
        object->setProperty("countingIn", snapshot.countingIn);
        object->setProperty("bpm", snapshot.bpm);
        object->setProperty("bar", snapshot.bar);
        object->setProperty("beat", snapshot.beat);
        object->setProperty("active", section(snapshot.active));
        object->setProperty("selected", section(snapshot.selected));
        object->setProperty("queued", section(snapshot.queued));
        object->setProperty("error", snapshot.error);
        juce::var mapped(new juce::DynamicObject());
        for (std::size_t i = 0; i < commandIds.size(); ++i)
            mapped.getDynamicObject()->setProperty(commandIds[i], snapshot.shortcuts[i]);
        object->setProperty("shortcuts", mapped);
        return result;
    }

    TransportSnapshot snapshot;
    EditorSnapshot editor;
    int revision = 0, editorRevision = 0, arrangementRevision = 0;
};
}
