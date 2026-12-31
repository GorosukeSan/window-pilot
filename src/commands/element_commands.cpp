#include <format>

#include "commands/commands.h"
#include "core/error.h"
#include "core/output.h"
#include "core/text.h"
#include "uia/uia.h"
#include "windows/selector.h"
#include "windows/window_info.h"

int runText(const Args& args) {
    const HWND window = requireWindow(args);
    Json result = Json::object().set("ok", true).set("hwnd", handleJson(window));
    printLine(result.merge(readableTextJson(window)));
    return 0;
}

int runUia(const Args& args) {
    const HWND window = requireWindow(args);
    Json result = Json::object().set("ok", true).set("hwnd", handleJson(window));
    printLine(result.merge(elementTreeJson(window, args.integer("depth", 8), args.integer("max", 400))));
    return 0;
}

int runInvoke(const Args& args) {
    if (!args.has("name")) fail("invoke needs --name: the text of the button, or its automation id");
    const HWND window = requireWindow(args);
    const auto element = findElement(window, {args.text("name"), args.text("type"), args.has("exact")});
    if (!element)
        fail(std::format("no UI element is named \"{}\" (uia lists the names; apps that draw their own UI have none, so use shot and mouse)",
                         toUtf8(args.text("name"))));
    if (isModalBlocked(window)) fail("this window is disabled by a dialog of its app; look at dialogs first");
    if (!element->enabled) fail(std::format("the {} \"{}\" is disabled", toUtf8(element->type), toUtf8(element->name)));

    const POINT center = toClient(window, element->center());
    const PressResult outcome = pressElement(window, *element);
    const bool pressed = outcome != PressResult::NoAction;
    Json result = Json::object().set("ok", pressed).set("name", element->name).set("type", element->type).set("center_client", pointJson(center));
    if (!pressed)
        result.set("error", std::format("the element has no action of its own; click it with: mouse click --x {} --y {}", center.x, center.y));
    if (outcome == PressResult::Unfinished)
        result.set("note", "the app is still busy with it; it may have opened a dialog, so look at dialogs");
    printLine(result);
    return pressed ? 0 : 1;
}
