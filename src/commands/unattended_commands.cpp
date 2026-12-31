#include <algorithm>
#include <format>
#include <functional>
#include <map>
#include <set>

#include "capture/capture.h"
#include "commands/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/output.h"
#include "core/text.h"
#include "input/post_input.h"
#include "uia/uia.h"
#include "windows/responsiveness.h"
#include "windows/selector.h"
#include "windows/window_info.h"

namespace {

// ---- wait ------------------------------------------------------------------------------------------------

// Time that a single question to the window may take. Never zero, so that a timeout of 0 still asks once.
DWORD remainingMs(ULONGLONG deadline) {
    const ULONGLONG now = GetTickCount64();
    return static_cast<DWORD>(std::clamp<ULONGLONG>(deadline > now ? deadline - now : 0, 250, 2000));
}

// A condition returns true once it is met. It is asked at least once, even with a timeout of 0.
using Condition = std::function<bool()>;

Condition appears(const Selector& selector, bool wanted, Json& result) {
    return [&selector, wanted, &result] {
        auto found = findWindows(selector);
        std::erase_if(found, [&](HWND window) { return !selector.includeHidden && !IsWindowVisible(window); });
        const bool exists = selector.index < static_cast<int>(found.size());
        if (exists && wanted) result.set("window", windowJson(found[selector.index]));
        return exists == wanted;
    };
}

// Takes one picture after another in the same way, so that a switch of method never looks like a change.
class PictureSource {
public:
    PictureSource(HWND window, bool fromScreen, ULONGLONG deadline)
        : window_(window), method_(fromScreen ? CaptureMethod::Screen : CaptureMethod::Auto), deadline_(deadline) {}

    // Nullopt while there is no picture to be had, for example because the window is hanging.
    std::optional<Image> next() {
        std::optional<WindowShot> shot;
        try {
            shot = captureWindow(window_, CaptureArea::Client, method_, remainingMs(deadline_));
        } catch (const NotResponding&) {
        }
        // Checked afterwards: a window that closes meanwhile leaves an empty picture.
        if (!IsWindow(window_)) fail("the window closed while waiting");
        if (IsIconic(window_)) fail("the window is minimized; use restore first");
        if (!shot) return std::nullopt;
        method_ = shot->fromScreen ? CaptureMethod::Screen : CaptureMethod::Window;
        return std::move(shot->image);
    }

private:
    HWND window_;
    CaptureMethod method_;
    ULONGLONG deadline_;
};

Condition pictureChanges(PictureSource source) {
    // Being asked for a picture makes some windows repaint, and a picture taken during that lacks a few controls.
    // So the start has to be seen twice, and a change has to last. That also rules out a window that goes blank
    // while it closes.
    constexpr DWORD kPauseMs = 50;
    return [=, first = std::optional<Image>(), isSettled = false]() mutable {
        for (int attempt = 0; attempt < 5 && !isSettled; ++attempt) {
            if (attempt) Sleep(kPauseMs);
            auto current = source.next();
            if (!current) return false;
            isSettled = first && !looksDifferent(*first, *current);
            first = std::move(current);
        }
        isSettled = true; // or the window never stands still, and any picture is as good as another
        for (int look = 0; look < 4; ++look) {
            if (look) Sleep(kPauseMs);
            const auto current = source.next();
            if (!current || !looksDifferent(*first, *current)) return false;
        }
        return true;
    };
}

Condition pictureIsStable(PictureSource source, int stableMs) {
    return [=, last = std::optional<Image>(), since = 0ULL]() mutable {
        auto current = source.next();
        if (!current || !last || looksDifferent(*last, *current)) {
            last = std::move(current); // while the window hangs, its picture says nothing
            since = GetTickCount64();
        }
        return last && GetTickCount64() - since >= static_cast<ULONGLONG>(stableMs);
    };
}

// ---- watch -----------------------------------------------------------------------------------------------

struct WatchAction {
    enum class Kind { None, Close, Invoke, Keys } kind = Kind::None;
    std::string text = "none";
    std::wstring title; // only windows with this text in the title are touched
    std::wstring elementName;
    std::vector<KeyStroke> keys;
};

WatchAction watchActionOf(const Args& args) {
    WatchAction action;
    if (args.has("action")) {
        const std::wstring text = args.text("action");
        const std::wstring lower = toLower(text);
        action.text = toUtf8(text);
        if (lower == L"close") {
            action.kind = WatchAction::Kind::Close;
        } else if (lower.starts_with(L"invoke:") && text.size() > 7) {
            action.kind = WatchAction::Kind::Invoke;
            action.elementName = text.substr(7);
        } else if (lower.starts_with(L"key:")) {
            action.kind = WatchAction::Kind::Keys;
            action.keys = parseKeys(text.substr(4));
        } else if (lower != L"none") {
            fail(std::format("--action must be none, close, invoke:NAME or key:KEYS, got \"{}\"", action.text));
        }
    }
    action.title = args.text("action-title");
    if (action.kind != WatchAction::Kind::None && action.title.empty())
        fail("--action needs --action-title with text from the title of the dialog, so that no other window is touched");
    return action;
}

// Throws NotResponding only when nothing was sent yet, so that trying again never acts twice.
void apply(const WatchAction& action, HWND window, DWORD maxMs, Json& event) {
    switch (action.kind) {
    case WatchAction::Kind::None: return;
    case WatchAction::Kind::Close:
        if (!PostMessageW(window, WM_CLOSE, 0, 0)) fail("Windows did not deliver the close request (administrator window?)");
        Sleep(500);
        event.set("closed", !IsWindow(window) || !IsWindowVisible(window));
        break;
    case WatchAction::Kind::Invoke: {
        // Nobody is looking, so only the full name counts: "OK" must not press "Look up".
        const auto element = findElement(window, {.name = action.elementName, .exactName = true}, maxMs);
        event.set("invoked", element && element->enabled && pressElement(window, *element) != PressResult::NoAction);
        break;
    }
    case WatchAction::Kind::Keys: postKeys(keyboardReceiver(window).window, action.keys, 30); break;
    }
    event.set("done", action.text);
}

class Watcher {
public:
    explicit Watcher(const Args& args)
        : args_(args), selector_(Selector::fromArgs(args)), action_(watchActionOf(args)) {
        if (selector_.isEmpty()) fail("watch needs to know what to watch, usually --process");
        if (args.has("log")) log_ = openLog(absolutePath(args.text("log")), true);
        if (args.has("shots")) shotFolder_ = absolutePath(args.text("shots"));
    }

    int run() {
        const auto existing = findWindows(selector_);
        if (!args_.has("include-existing")) known_.insert(existing.begin(), existing.end());
        emit(Json::object().set("event", "start").set("existing", existing.size()).set("action", action_.text));

        const double duration = args_.real("duration", 0);
        const int maxEvents = args_.integer("max-events", 0), interval = args_.integer("interval-ms", 500);
        const ULONGLONG start = GetTickCount64();
        int events = 0;
        const auto end = [&](const char* reason) {
            emit(Json::object().set("event", "end").set("reason", reason).set("events", events));
            return 0;
        };
        for (;;) {
            // Without a reader or a log nobody would learn what happened, so nothing more may happen.
            if (!log_.is_open() && isOutputAbandoned()) return 1;
            const auto found = findWindows(selector_);
            const auto isFound = [&](HWND window) { return std::ranges::find(found, window) != found.end(); };
            for (const HWND window : found)
                if (known_.insert(window).second) {
                    const ULONGLONG readyAt = GetTickCount64() + args_.integer("settle-ms", 300); // lets the dialog finish drawing
                    pending_.emplace(window, NewWindow{.readyAt = readyAt, .giveUpAt = readyAt + kMaxWaitMs});
                }

            const bool isOver = duration > 0 && static_cast<double>(GetTickCount64() - start) >= duration * 1000;
            for (auto it = pending_.begin(); it != pending_.end();) {
                auto& [window, news] = *it;
                const ULONGLONG now = GetTickCount64();
                bool isReported = true;
                if (!isFound(window)) {
                    known_.erase(window); // nothing was done to it, so it counts as new when it comes back
                    isReported = news.wasTried;
                    if (isReported) news.addError("window", "it closed before it answered");
                } else if ((now < news.readyAt && !isOver) || !examine(window, news, isOver || now >= news.giveUpAt)) {
                    ++it;
                    continue;
                }
                const Json event = std::move(news.event);
                it = pending_.erase(it);
                if (!isReported) continue;
                emit(event);
                if (++events == maxEvents) return end("max-events");
            }
            if (isOver) return end("duration");
            // Apps like to hide a dialog and show it again later, and Windows reuses handles. Both count as new.
            std::erase_if(known_, [&](HWND window) { return !IsWindow(window) || (!IsWindowVisible(window) && !isFound(window)); });
            Sleep(pending_.empty() ? interval : std::min(interval, 100));
        }
    }

private:
    static constexpr DWORD kMaxAnswerMs = 3000;      // for one question, because other windows wait meanwhile
    static constexpr ULONGLONG kMaxWaitMs = 30'000;  // for a new window that does not respond

    // A window that was found but not reported yet. What is done stays done when the rest has to be tried again.
    struct NewWindow {
        ULONGLONG readyAt = 0, giveUpAt = 0;
        Json event = Json::object().set("event", "window").set("time", timestamp());
        std::string errors;
        bool wasTried = false, isTextDone = false, isShotDone = false;

        void addError(const char* part, const char* message) {
            errors += std::format("{}{}: {}", errors.empty() ? "" : "; ", part, message);
            event.set("error", errors);
        }
    };

    // Reads and answers a new window. False when it does not respond at the moment and has to be tried again.
    bool examine(HWND window, NewWindow& news, bool isLastTry) const {
        if (!news.wasTried) news.event.set("window", windowJson(window));
        news.wasTried = true;
        if (!isResponding(window, 250)) {
            if (isLastTry) news.addError("window", NotResponding().what());
            return isLastTry;
        }
        // One part that fails must not prevent the others, nor end the whole watch.
        const auto finish = [&](const char* part, const auto& work) {
            try {
                work();
            } catch (const NotResponding& error) {
                if (!isLastTry) return false;
                news.addError(part, error.what());
            } catch (const std::exception& error) {
                news.addError(part, error.what());
            }
            return true;
        };
        // The answer comes last: afterwards there may be nothing left to read.
        if (!news.isTextDone) news.isTextDone = finish("text", [&] { news.event.set("text", readableTextJson(window, kMaxAnswerMs)); });
        if (!news.isTextDone) return false;
        if (!news.isShotDone) news.isShotDone = shotFolder_.empty() || finish("shot", [&] { addShot(window, news.event); });
        if (!news.isShotDone) return false;
        if (!containsIgnoreCase(windowTitle(window), action_.title)) return true;
        return finish("action", [&] { apply(action_, window, kMaxAnswerMs, news.event); });
    }

    void addShot(HWND window, Json& event) const {
        auto shot = captureWindow(window, CaptureArea::Frame, CaptureMethod::Auto, kMaxAnswerMs);
        if (!shot) {
            event.set("shot", nullptr);
            return;
        }
        const auto file = shotFolder_ / (timestamp() + L".png");
        savePng(resize(shot->image, limitedScale(shot->image, 1, args_.integer("max", 1280))), file);
        event.set("shot", file.native());
        if (shot->fromScreen) event.set("shot_method", "screen"); // may show what lies in front of the dialog
        if (shot->isUnreadable) event.set("shot_note", kUnreadableNote);
    }

    void emit(const Json& event) {
        printLine(event);
        if (log_.is_open()) log_ << event.dump() << '\n' << std::flush;
    }

    const Args& args_;
    Selector selector_;
    WatchAction action_;
    std::filesystem::path shotFolder_;
    std::ofstream log_;
    std::set<HWND> known_;
    std::map<HWND, NewWindow> pending_; // known, but not reported yet
};

} // namespace

int runWait(const Args& args) {
    if (!args.has("for")) fail("wait needs --for appear, disappear, change, stable or responsive");
    const std::string what = args.choice("for", "");
    const Selector selector = Selector::fromArgs(args);
    if (selector.isEmpty()) fail("wait needs a window: give --hwnd, --pid, --process, --title or --class");

    const double timeout = args.real("timeout", 30);
    const ULONGLONG start = GetTickCount64(), deadline = start + static_cast<ULONGLONG>(timeout * 1000);
    const auto elapsed = [&] { return static_cast<double>(GetTickCount64() - start) / 1000; };
    Json result = Json::object().set("ok", true).set("for", what);

    Condition isMet;
    if (what == "appear" || what == "disappear") {
        isMet = appears(selector, what == "appear", result);
    } else {
        const HWND window = requireWindow(selector);
        const PictureSource source(window, args.has("screen"), deadline);
        if (what == "change") isMet = pictureChanges(source);
        else if (what == "stable") isMet = pictureIsStable(source, args.integer("stable-ms", 1500));
        else isMet = [window, deadline] {
            if (!IsWindow(window)) fail("the window closed while waiting");
            return isResponding(window, remainingMs(deadline));
        };
    }

    bool met = isMet();
    while (!met && elapsed() < timeout) {
        Sleep(args.integer("interval-ms", 250));
        met = isMet();
    }
    result.set("ok", met).set("seconds", roundSeconds(elapsed()));
    if (!met) result.set("timeout", true);
    printLine(result);
    return met ? 0 : 2;
}

int runWatch(const Args& args) { return Watcher(args).run(); }
