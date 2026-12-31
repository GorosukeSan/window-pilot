#include "uia/uia.h"

#include <algorithm>
#include <format>
#include <set>
#include <utility>

#include <oleauto.h>

#include "core/error.h"
#include "core/text.h"
#include "windows/responsiveness.h"
#include "windows/window_info.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr std::pair<CONTROLTYPEID, const wchar_t*> kTypeNames[] = {
    {UIA_ButtonControlTypeId, L"button"},           {UIA_CalendarControlTypeId, L"calendar"},
    {UIA_CheckBoxControlTypeId, L"checkbox"},       {UIA_ComboBoxControlTypeId, L"combobox"},
    {UIA_CustomControlTypeId, L"custom"},           {UIA_DataGridControlTypeId, L"datagrid"},
    {UIA_DataItemControlTypeId, L"dataitem"},       {UIA_DocumentControlTypeId, L"document"},
    {UIA_EditControlTypeId, L"edit"},               {UIA_GroupControlTypeId, L"group"},
    {UIA_HeaderControlTypeId, L"header"},           {UIA_HeaderItemControlTypeId, L"headeritem"},
    {UIA_HyperlinkControlTypeId, L"link"},          {UIA_ImageControlTypeId, L"image"},
    {UIA_ListControlTypeId, L"list"},               {UIA_ListItemControlTypeId, L"listitem"},
    {UIA_MenuBarControlTypeId, L"menubar"},         {UIA_MenuControlTypeId, L"menu"},
    {UIA_MenuItemControlTypeId, L"menuitem"},       {UIA_PaneControlTypeId, L"pane"},
    {UIA_ProgressBarControlTypeId, L"progressbar"}, {UIA_RadioButtonControlTypeId, L"radio"},
    {UIA_ScrollBarControlTypeId, L"scrollbar"},     {UIA_SeparatorControlTypeId, L"separator"},
    {UIA_SliderControlTypeId, L"slider"},           {UIA_SpinnerControlTypeId, L"spinner"},
    {UIA_SplitButtonControlTypeId, L"splitbutton"}, {UIA_StatusBarControlTypeId, L"statusbar"},
    {UIA_TabControlTypeId, L"tab"},                 {UIA_TabItemControlTypeId, L"tabitem"},
    {UIA_TableControlTypeId, L"table"},             {UIA_TextControlTypeId, L"text"},
    {UIA_ThumbControlTypeId, L"thumb"},             {UIA_TitleBarControlTypeId, L"titlebar"},
    {UIA_ToolBarControlTypeId, L"toolbar"},         {UIA_ToolTipControlTypeId, L"tooltip"},
    {UIA_TreeControlTypeId, L"tree"},               {UIA_TreeItemControlTypeId, L"treeitem"},
    {UIA_WindowControlTypeId, L"window"},
};

constexpr std::pair<PATTERNID, const char*> kPatternNames[] = {
    {UIA_InvokePatternId, "invoke"},        {UIA_TogglePatternId, "toggle"},         {UIA_ValuePatternId, "value"},
    {UIA_SelectionItemPatternId, "select"}, {UIA_ExpandCollapsePatternId, "expand"}, {UIA_ScrollPatternId, "scroll"},
    {UIA_TextPatternId, "text"},
};

ComPtr<IUIAutomation> createAutomation() {
    ComPtr<IUIAutomation> automation;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&automation))))
        fail("UI Automation is not available");
    return automation;
}

ComPtr<IUIAutomationElement> rootElement(IUIAutomation* automation, HWND window) {
    ComPtr<IUIAutomationElement> root;
    if (FAILED(automation->ElementFromHandle(window, &root)) || !root) fail("UI Automation cannot read this window");
    return root;
}

template <class Visit>
void forEachDescendant(HWND window, Visit visit) { // visit returns false to stop
    const auto automation = createAutomation();
    const auto root = rootElement(automation.Get(), window);
    ComPtr<IUIAutomationCondition> everything;
    ComPtr<IUIAutomationElementArray> found;
    if (FAILED(automation->CreateTrueCondition(&everything)) ||
        FAILED(root->FindAll(TreeScope_Descendants, everything.Get(), &found)) || !found)
        return;
    int count = 0;
    found->get_Length(&count);
    for (int i = 0; i < count; ++i) {
        ComPtr<IUIAutomationElement> element;
        if (SUCCEEDED(found->GetElement(i, &element)) && element && !visit(element)) return;
    }
}

template <class Interface>
std::wstring readString(Interface* source, HRESULT (STDMETHODCALLTYPE Interface::*getter)(BSTR*)) {
    BSTR raw = nullptr;
    if (FAILED((source->*getter)(&raw)) || !raw) return {};
    const std::wstring text(raw, SysStringLen(raw));
    SysFreeString(raw);
    return text;
}

bool readFlag(IUIAutomationElement* element, HRESULT (STDMETHODCALLTYPE IUIAutomationElement::*getter)(BOOL*), bool fallback) {
    BOOL value = FALSE;
    return SUCCEEDED((element->*getter)(&value)) ? value != FALSE : fallback;
}

std::wstring elementName(IUIAutomationElement* element) { return readString(element, &IUIAutomationElement::get_CurrentName); }

std::wstring elementType(IUIAutomationElement* element) {
    CONTROLTYPEID id = 0;
    element->get_CurrentControlType(&id);
    const auto known = std::ranges::find(kTypeNames, id, [](const auto& entry) { return entry.first; });
    return known == std::end(kTypeNames) ? L"other" : known->second;
}

RECT elementRect(IUIAutomationElement* element) {
    RECT rect{};
    element->get_CurrentBoundingRectangle(&rect);
    return rect;
}

template <class Pattern>
ComPtr<Pattern> patternOf(IUIAutomationElement* element, PATTERNID id) {
    ComPtr<Pattern> pattern;
    element->GetCurrentPatternAs(id, IID_PPV_ARGS(&pattern));
    return pattern;
}

std::wstring elementValue(IUIAutomationElement* element) {
    if (readFlag(element, &IUIAutomationElement::get_CurrentIsPassword, false)) return {}; // never print passwords
    const auto pattern = patternOf<IUIAutomationValuePattern>(element, UIA_ValuePatternId);
    return pattern ? readString(pattern.Get(), &IUIAutomationValuePattern::get_CurrentValue) : std::wstring();
}

Json elementJson(IUIAutomationElement* element, HWND window) {
    constexpr size_t kMaxValueLength = 200;
    Json json = Json::object().set("type", elementType(element));
    const auto setText = [&](const char* key, std::wstring text) {
        if (text.size() > kMaxValueLength) text = text.substr(0, kMaxValueLength) + L"...";
        if (!text.empty()) json.set(key, text);
    };
    setText("name", elementName(element));
    setText("id", readString(element, &IUIAutomationElement::get_CurrentAutomationId));
    setText("class", readString(element, &IUIAutomationElement::get_CurrentClassName));
    setText("value", elementValue(element));

    RECT rect = elementRect(element);
    const POINT origin = toScreen(window, {0, 0});
    OffsetRect(&rect, -origin.x, -origin.y);
    json.set("rect_client", rectJson(rect));
    if (!readFlag(element, &IUIAutomationElement::get_CurrentIsEnabled, true)) json.set("enabled", false);
    if (readFlag(element, &IUIAutomationElement::get_CurrentIsOffscreen, false)) json.set("offscreen", true);

    Json patterns = Json::array();
    for (const auto& [id, name] : kPatternNames) {
        ComPtr<IUnknown> pattern;
        if (SUCCEEDED(element->GetCurrentPattern(id, &pattern)) && pattern) patterns.push(name);
    }
    if (!patterns.empty()) json.set("patterns", std::move(patterns));
    return json;
}

class TreeReader {
public:
    TreeReader(HWND window, IUIAutomationTreeWalker* walker, int maxDepth, int maxNodes)
        : window_(window), walker_(walker), maxDepth_(maxDepth), maxNodes_(maxNodes) {}

    Json read(IUIAutomationElement* element, int depth = 0) {
        ++count_;
        Json json = elementJson(element, window_);
        if (depth >= maxDepth_) return json;
        Json children = Json::array();
        ComPtr<IUIAutomationElement> child;
        walker_->GetFirstChildElement(element, &child);
        while (child) {
            if (count_ >= maxNodes_) {
                truncated_ = true;
                break;
            }
            children.push(read(child.Get(), depth + 1));
            ComPtr<IUIAutomationElement> next;
            walker_->GetNextSiblingElement(child.Get(), &next);
            child = next;
        }
        if (!children.empty()) json.set("children", std::move(children));
        return json;
    }

    int count() const { return count_; }
    bool truncated() const { return truncated_; }

private:
    HWND window_;
    IUIAutomationTreeWalker* walker_;
    int maxDepth_, maxNodes_, count_ = 0;
    bool truncated_ = false;
};

// Text of a control in another process. Asking with a timeout keeps a hung program from blocking this one.
std::wstring controlText(HWND control) {
    std::wstring text = windowTitle(control);
    if (!text.empty()) return text;
    wchar_t buffer[4096];
    DWORD_PTR length = 0;
    if (SendMessageTimeoutW(control, WM_GETTEXT, std::size(buffer), reinterpret_cast<LPARAM>(buffer), SMTO_ABORTIFHUNG, 300, &length))
        text.assign(buffer, std::min<size_t>(length, std::size(buffer) - 1));
    return text;
}

Json controlTexts(HWND window) {
    Json texts = Json::array();
    EnumChildWindows(
        window,
        [](HWND control, LPARAM list) -> BOOL {
            if (!IsWindowVisible(control)) return TRUE;
            if (const std::wstring text = controlText(control); !text.empty())
                reinterpret_cast<Json*>(list)->push(Json::object().set("class", windowClass(control)).set("text", text));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&texts));
    return texts;
}

struct ElementTexts {
    Json texts = Json::array();
    bool truncated = false;
};

ElementTexts elementTexts(HWND window) {
    constexpr int kMaxElements = 800;
    ElementTexts result;
    std::set<std::pair<std::wstring, std::wstring>> seen; // the same label often appears on several nested elements
    int visited = 0;
    forEachDescendant(window, [&](const ComPtr<IUIAutomationElement>& element) {
        if (++visited > kMaxElements) {
            result.truncated = true;
            return false;
        }
        std::wstring text = elementName(element.Get());
        if (text.empty()) text = elementValue(element.Get());
        const std::wstring type = elementType(element.Get());
        if (!text.empty() && seen.emplace(type, text).second) result.texts.push(Json::object().set("type", type).set("text", text));
        return true;
    });
    return result;
}

std::optional<UiElement> searchElement(HWND window, const ElementQuery& query) {
    const auto hasTypeName = [&](const auto& entry) { return equalsIgnoreCase(entry.second, query.type); };
    if (!query.type.empty() && std::ranges::none_of(kTypeNames, hasTypeName))
        fail("unknown element type \"" + toUtf8(query.type) + "\" (run uia to see the types in this window)");

    std::optional<UiElement> best;
    int bestScore = -1;
    forEachDescendant(window, [&](const ComPtr<IUIAutomationElement>& element) {
        const std::wstring name = elementName(element.Get());
        const bool fullName = equalsIgnoreCase(name, query.name);
        if (!fullName) {
            if (query.exactName) return true;
            const bool sameId = equalsIgnoreCase(readString(element.Get(), &IUIAutomationElement::get_CurrentAutomationId), query.name);
            if (!sameId && !containsIgnoreCase(name, query.name)) return true;
        }
        const std::wstring type = elementType(element.Get());
        if (!query.type.empty() && !equalsIgnoreCase(type, query.type)) return true;
        if (readFlag(element.Get(), &IUIAutomationElement::get_CurrentIsOffscreen, false)) return true;

        const bool enabled = readFlag(element.Get(), &IUIAutomationElement::get_CurrentIsEnabled, true);
        const int score = (fullName ? 4 : 0) + (type == L"button" ? 2 : 0) + (enabled ? 1 : 0);
        if (score > bestScore) {
            bestScore = score;
            best = UiElement{element, name, type, elementRect(element.Get()), enabled};
        }
        return true;
    });
    return best;
}

bool press(IUIAutomationElement* element) {
    if (const auto invoke = patternOf<IUIAutomationInvokePattern>(element, UIA_InvokePatternId); invoke && SUCCEEDED(invoke->Invoke()))
        return true;
    if (const auto toggle = patternOf<IUIAutomationTogglePattern>(element, UIA_TogglePatternId); toggle && SUCCEEDED(toggle->Toggle()))
        return true;
    if (const auto item = patternOf<IUIAutomationSelectionItemPattern>(element, UIA_SelectionItemPatternId); item && SUCCEEDED(item->Select()))
        return true;
    // Older controls describe their action only through MSAA. Without a named action there is nothing to do,
    // even though the call would report success.
    const auto legacy = patternOf<IUIAutomationLegacyIAccessiblePattern>(element, UIA_LegacyIAccessiblePatternId);
    return legacy && !readString(legacy.Get(), &IUIAutomationLegacyIAccessiblePattern::get_CurrentDefaultAction).empty() &&
           SUCCEEDED(legacy->DoDefaultAction());
}

Json readTree(HWND window, int maxDepth, int maxNodes) {
    const auto automation = createAutomation();
    const auto root = rootElement(automation.Get(), window);
    ComPtr<IUIAutomationTreeWalker> walker;
    if (FAILED(automation->get_ControlViewWalker(&walker))) fail("UI Automation cannot walk this window");
    TreeReader reader(window, walker.Get(), maxDepth, maxNodes);
    Json tree = reader.read(root.Get());
    Json json = Json::object().set("nodes", reader.count()).set("tree", std::move(tree));
    if (reader.truncated()) json.set("truncated", true);
    else if (reader.count() <= 2 && maxDepth > 0)
        json.set("note", "almost nothing is exposed: this app draws its own UI. Use shot --grid and mouse coordinates.");
    return json;
}

Json readTexts(HWND window) {
    Json json = Json::object().set("title", windowTitle(window));
    Json controls = controlTexts(window);
    ElementTexts elements;
    try {
        elements = elementTexts(window);
    } catch (const std::exception&) {
        // The control texts are still worth reporting when UI Automation cannot read the window.
    }
    if (controls.empty() && elements.texts.empty()) json.set("note", "no text is exposed: this app draws its own UI. Read it from a shot.");
    if (!controls.empty()) json.set("controls", std::move(controls));
    if (!elements.texts.empty()) json.set("uia", std::move(elements.texts));
    if (elements.truncated) json.set("truncated", true);
    return json;
}

} // namespace

std::optional<UiElement> findElement(HWND window, const ElementQuery& query, DWORD maxMs) {
    return requireAnswer(window, [=] { return searchElement(window, query); }, maxMs);
}

PressResult pressElement(HWND window, const UiElement& target) {
    constexpr DWORD kMaxMs = 5000;
    requireResponding(window);
    const auto pressed = callWindow(window, kMaxMs, [element = target.element] { return press(element.Get()); });
    if (!pressed) return PressResult::Unfinished;
    return *pressed ? PressResult::Pressed : PressResult::NoAction;
}

Json elementTreeJson(HWND window, int maxDepth, int maxNodes) {
    return requireAnswer(window, [=] { return readTree(window, maxDepth, maxNodes); });
}

Json readableTextJson(HWND window, DWORD maxMs) {
    return requireAnswer(window, [=] { return readTexts(window); }, maxMs);
}
