// UI Automation provider test: a real window with a ui::Context runs on a UI thread; the main
// thread is a UIA client (IUIAutomation) that walks the element tree and drives the patterns,
// as Narrator or Inspect.exe would.
#include "ideX/ideX.h"
#include "ideX/platform/win32/Win32Platform.h"
#include "TestRunner.h"

#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

using namespace ideX;
using namespace ideX::ui;

namespace {

// State shared with the UI thread (written there, read by the client).
struct Shared {
    std::atomic<HWND> hwnd{nullptr};
    std::atomic<bool> quit{false};
    std::atomic<int> clicks{0};
    std::atomic<bool> checked{false};
    std::atomic<float> sliderValue{0.0f};
    std::atomic<int> textChanges{0};
    std::string text;  // last TextBox text (read after textChanges changed; guarded by the atomic)
};

void UiThread(Shared& s) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    {
        win32::WindowDesc wd;
        wd.title = "ideX UIA test";
        wd.size = {520.0f, 420.0f};
        wd.quitOnClose = false;
        win32::Window window(wd);
        Context ctx;
        win32::PlatformServices services(window.Handle());
        ctx.SetPlatformServices(&services);
        ctx.SetViewport(window.SizeDip(), window.DpiScale());
        window.SetInputTarget(ctx);

        Widget* root = ctx.Root();
        root->layout.padding = EdgeInsets(12.0f);
        root->layout.gap = 8.0f;
        root->Add<Label>("Hello label");
        auto* panel = root->Add<Panel>();  // no role: flattened away
        auto* apply = panel->Add<Button>("Apply", ButtonVariant::Primary);
        apply->id = "apply";
        apply->onClick = [&s] { ++s.clicks; };
        auto* check = panel->Add<Checkbox>("Remember me");
        check->onChange = [&s](bool on) { s.checked = on; };
        auto* slider = root->Add<Slider>(0.0f, 10.0f, 2.0f);
        slider->accessibleName = "Volume";
        slider->onChange = [&s](float v) { s.sliderValue = v; };
        auto* box = root->Add<TextBox>("", "Search...");
        box->onChange = [&s](const std::string& t) {
            s.text = t;
            ++s.textChanges;
        };
        auto* secret = root->Add<TextBox>("hunter2", "Password");
        secret->password = true;
        auto* disabled = root->Add<Button>("Disabled");
        disabled->enabled = false;
        for (int i = 0; i < 3; ++i) ctx.Update(1.0f / 60.0f);

        s.hwnd = window.Handle();
        while (!s.quit) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            ctx.Update(1.0f / 60.0f);
            ctx.Render();
        }
    }
    CoUninitialize();
}

template <class T>
struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

struct Node {
    std::string name;
    CONTROLTYPEID type = 0;
    int depth = 0;
};

std::string Utf8(BSTR b) {
    if (!b) return {};
    std::string s = win32::WideToUtf8(std::wstring_view(b, SysStringLen(b)));
    SysFreeString(b);
    return s;
}

void Walk(IUIAutomationTreeWalker* walker, IUIAutomationElement* e, int depth, std::vector<Node>& out) {
    Com<IUIAutomationElement> child;
    walker->GetFirstChildElement(e, &child.p);
    while (child) {
        Node n;
        BSTR name = nullptr;
        child->get_CurrentName(&name);
        n.name = Utf8(name);
        child->get_CurrentControlType(&n.type);
        n.depth = depth;
        out.push_back(n);
        Walk(walker, child.p, depth + 1, out);
        IUIAutomationElement* next = nullptr;
        walker->GetNextSiblingElement(child.p, &next);
        child.p->Release();
        child.p = next;
    }
}

// Finds a descendant of the window by name.
bool Find(IUIAutomation* uia, IUIAutomationElement* window, const wchar_t* name, IUIAutomationElement** out) {
    VARIANT v;
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(name);
    Com<IUIAutomationCondition> cond;
    uia->CreatePropertyCondition(UIA_NamePropertyId, v, &cond.p);
    VariantClear(&v);
    return SUCCEEDED(window->FindFirst(TreeScope_Descendants, cond.p, out)) && *out;
}

template <class F>
bool WaitFor(F pred, int ms = 2000) {
    for (int t = 0; t < ms; t += 10) {
        if (pred()) return true;
        Sleep(10);
    }
    return pred();
}

} // namespace

TEST(Uia_TreePropertiesAndPatterns) {
    Shared s;
    std::thread ui(UiThread, std::ref(s));
    CHECK(WaitFor([&] { return s.hwnd.load() != nullptr; }, 5000));
    HWND hwnd = s.hwnd.load();
    if (!hwnd) {
        s.quit = true;
        ui.join();
        return;
    }

    Com<IUIAutomation> uia;
    CHECK(SUCCEEDED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation),
                                     reinterpret_cast<void**>(&uia.p))));
    Com<IUIAutomationElement> window;
    CHECK(uia && SUCCEEDED(uia->ElementFromHandle(hwnd, &window.p)) && window);
    if (window) {
        // --- Tree: walk the raw view under the window --------------------------------------
        Com<IUIAutomationTreeWalker> walker;
        uia->get_RawViewWalker(&walker.p);
        std::vector<Node> nodes;
        Walk(walker.p, window.p, 0, nodes);
        std::printf("  UIA tree (%zu elements):\n", nodes.size());
        for (const Node& n : nodes) std::printf("    %*s[%d] %s\n", n.depth * 2, "", int(n.type), n.name.c_str());
        auto has = [&](const char* name, CONTROLTYPEID type) {
            for (const Node& n : nodes)
                if (n.name == name && n.type == type) return true;
            return false;
        };
        CHECK(has("Hello label", UIA_TextControlTypeId));
        CHECK(has("Apply", UIA_ButtonControlTypeId));
        CHECK(has("Remember me", UIA_CheckBoxControlTypeId));
        CHECK(has("Volume", UIA_SliderControlTypeId));
        CHECK(has("Search...", UIA_EditControlTypeId));
        CHECK(has("Password", UIA_EditControlTypeId));
        // The role-less Panel is flattened: the button is a direct child of the window.
        for (const Node& n : nodes)
            if (n.name == "Apply") CHECK(n.depth == 0);

        // --- Properties -------------------------------------------------------------------------
        Com<IUIAutomationElement> apply;
        CHECK(Find(uia.p, window.p, L"Apply", &apply.p));
        if (apply) {
            BSTR id = nullptr, cls = nullptr, fw = nullptr;
            apply->get_CurrentAutomationId(&id);
            apply->get_CurrentClassName(&cls);
            apply->get_CurrentFrameworkId(&fw);
            CHECK(Utf8(id) == "apply");
            CHECK(Utf8(cls) == "Button");
            CHECK(Utf8(fw) == "ideX");
            RECT r{};
            apply->get_CurrentBoundingRectangle(&r);
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            CHECK(r.right > r.left && r.bottom > r.top);
            CHECK(r.left >= wr.left && r.right <= wr.right && r.top >= wr.top && r.bottom <= wr.bottom);
            BOOL focusable = FALSE, enabled = FALSE;
            apply->get_CurrentIsKeyboardFocusable(&focusable);
            apply->get_CurrentIsEnabled(&enabled);
            CHECK(focusable && enabled);
            // Invoke pattern.
            Com<IUIAutomationInvokePattern> invoke;
            apply->GetCurrentPatternAs(UIA_InvokePatternId, __uuidof(IUIAutomationInvokePattern), reinterpret_cast<void**>(&invoke.p));
            CHECK(invoke && SUCCEEDED(invoke->Invoke()));
            CHECK(WaitFor([&] { return s.clicks.load() == 1; }));
            // Focus through UIA, then read it back.
            CHECK(SUCCEEDED(apply->SetFocus()));
            Com<IUIAutomationElement> focused;
            CHECK(WaitFor([&] {
                if (focused) {
                    focused.p->Release();
                    focused.p = nullptr;
                }
                uia->GetFocusedElement(&focused.p);
                BSTR n = nullptr;
                if (focused) focused->get_CurrentName(&n);
                return Utf8(n) == "Apply";
            }));
            // Hit testing: the center of the button.
            Com<IUIAutomationElement> atPoint;
            POINT c{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            uia->ElementFromPoint(c, &atPoint.p);
            BSTR hitName = nullptr;
            if (atPoint) atPoint->get_CurrentName(&hitName);
            CHECK(Utf8(hitName) == "Apply");
        }
        Com<IUIAutomationElement> disabled;
        CHECK(Find(uia.p, window.p, L"Disabled", &disabled.p));
        if (disabled) {
            BOOL enabled = TRUE;
            disabled->get_CurrentIsEnabled(&enabled);
            CHECK(!enabled);
        }

        // --- Toggle pattern ------------------------------------------------------------------------
        Com<IUIAutomationElement> check;
        CHECK(Find(uia.p, window.p, L"Remember me", &check.p));
        if (check) {
            Com<IUIAutomationTogglePattern> toggle;
            check->GetCurrentPatternAs(UIA_TogglePatternId, __uuidof(IUIAutomationTogglePattern), reinterpret_cast<void**>(&toggle.p));
            CHECK(toggle);
            if (toggle) {
                ToggleState st = ToggleState_On;
                toggle->get_CurrentToggleState(&st);
                CHECK(st == ToggleState_Off);
                CHECK(SUCCEEDED(toggle->Toggle()));
                CHECK(WaitFor([&] { return s.checked.load(); }));
                toggle->get_CurrentToggleState(&st);
                CHECK(st == ToggleState_On);
            }
        }

        // --- RangeValue pattern ----------------------------------------------------------------------
        Com<IUIAutomationElement> slider;
        CHECK(Find(uia.p, window.p, L"Volume", &slider.p));
        if (slider) {
            Com<IUIAutomationRangeValuePattern> range;
            slider->GetCurrentPatternAs(UIA_RangeValuePatternId, __uuidof(IUIAutomationRangeValuePattern), reinterpret_cast<void**>(&range.p));
            CHECK(range);
            if (range) {
                double v = -1, mn = -1, mx = -1;
                range->get_CurrentValue(&v);
                range->get_CurrentMinimum(&mn);
                range->get_CurrentMaximum(&mx);
                CHECK(v == 2.0 && mn == 0.0 && mx == 10.0);
                CHECK(SUCCEEDED(range->SetValue(7.0)));
                CHECK(WaitFor([&] { return s.sliderValue.load() == 7.0f; }));
            }
        }

        // --- Value pattern (and password protection) ------------------------------------------------
        Com<IUIAutomationElement> edit;
        CHECK(Find(uia.p, window.p, L"Search...", &edit.p));
        if (edit) {
            Com<IUIAutomationValuePattern> value;
            edit->GetCurrentPatternAs(UIA_ValuePatternId, __uuidof(IUIAutomationValuePattern), reinterpret_cast<void**>(&value.p));
            CHECK(value);
            if (value) {
                BOOL ro = TRUE;
                value->get_CurrentIsReadOnly(&ro);
                CHECK(!ro);
                BSTR text = SysAllocString(L"typed by UIA");
                CHECK(SUCCEEDED(value->SetValue(text)));
                SysFreeString(text);
                CHECK(WaitFor([&] { return s.textChanges.load() == 1; }));
                CHECK(s.text == "typed by UIA");
                BSTR back = nullptr;
                value->get_CurrentValue(&back);
                CHECK(Utf8(back) == "typed by UIA");
            }
        }
        Com<IUIAutomationElement> pwd;
        CHECK(Find(uia.p, window.p, L"Password", &pwd.p));
        if (pwd) {
            BOOL isPassword = FALSE;
            pwd->get_CurrentIsPassword(&isPassword);
            CHECK(isPassword);
            Com<IUIAutomationValuePattern> value;
            pwd->GetCurrentPatternAs(UIA_ValuePatternId, __uuidof(IUIAutomationValuePattern), reinterpret_cast<void**>(&value.p));
            BSTR v = nullptr;
            HRESULT hr = value ? value->get_CurrentValue(&v) : E_FAIL;
            std::string got = Utf8(v);
            CHECK(FAILED(hr) || got.find("hunter2") == std::string::npos);  // never the password itself
        }
    }
    s.quit = true;
    ui.join();
}

int main() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Font::SetDefault(Font::LoadFromMemory({}));
    int r = RunAllTests();
    CoUninitialize();
    return r;
}
