// UI Automation provider over the ui::Context widget tree (see Win32Accessibility.h).
#include "ideX/platform/win32/Win32Accessibility.h"

#include "ideX/ui/Context.h"

#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>
#include <ole2.h>
#include <uiautomation.h>

#include <memory>
#include <unordered_map>
#include <vector>

#if defined(_MSC_VER)
#pragma comment(lib, "uiautomationcore.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#endif

namespace ideX::win32 {
namespace {

using ui::AccessibleRole;
using ui::Widget;

class UiaBridge;

long UiaControlType(AccessibleRole role) {
    switch (role) {
    case AccessibleRole::Text: return UIA_TextControlTypeId;
    case AccessibleRole::Button: return UIA_ButtonControlTypeId;
    case AccessibleRole::CheckBox: return UIA_CheckBoxControlTypeId;
    case AccessibleRole::RadioButton: return UIA_RadioButtonControlTypeId;
    case AccessibleRole::Slider: return UIA_SliderControlTypeId;
    case AccessibleRole::Spinner: return UIA_SpinnerControlTypeId;
    case AccessibleRole::Edit: return UIA_EditControlTypeId;
    case AccessibleRole::ComboBox: return UIA_ComboBoxControlTypeId;
    case AccessibleRole::List: return UIA_ListControlTypeId;
    case AccessibleRole::Tree: return UIA_TreeControlTypeId;
    case AccessibleRole::Table: return UIA_TableControlTypeId;
    case AccessibleRole::Tab: return UIA_TabControlTypeId;
    case AccessibleRole::MenuBar: return UIA_MenuBarControlTypeId;
    case AccessibleRole::Menu: return UIA_MenuControlTypeId;
    case AccessibleRole::Window: return UIA_WindowControlTypeId;
    case AccessibleRole::Dialog: return UIA_WindowControlTypeId;
    case AccessibleRole::ProgressBar: return UIA_ProgressBarControlTypeId;
    case AccessibleRole::Image: return UIA_ImageControlTypeId;
    case AccessibleRole::Pane: return UIA_PaneControlTypeId;
    case AccessibleRole::Group:
    case AccessibleRole::None:
    default: return UIA_GroupControlTypeId;
    }
}

BSTR ToBstr(std::string_view utf8) {
    std::wstring w = Utf8ToWide(utf8);
    return SysAllocStringLen(w.data(), (UINT)w.size());
}

// One UIA element: the window root (widget == nullptr) or an accessible widget.
class UiaElement final : public IRawElementProviderSimple,
                         public IRawElementProviderFragment,
                         public IRawElementProviderFragmentRoot,
                         public IInvokeProvider,
                         public IToggleProvider,
                         public IValueProvider,
                         public IRangeValueProvider {
public:
    UiaElement(UiaBridge* bridge, Widget* widget, int id) : bridge_(bridge), widget_(widget), id_(id) {}

    void Detach() {
        bridge_ = nullptr;
        widget_ = nullptr;
    }
    bool IsRoot() const { return widget_ == nullptr; }
    Widget* GetWidget() const { return widget_; }

    // --- IUnknown ----------------------------------------------------------------------
    IFACEMETHODIMP_(ULONG) AddRef() override { return (ULONG)InterlockedIncrement(&refs_); }
    IFACEMETHODIMP_(ULONG) Release() override {
        LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return (ULONG)n;
    }
    IFACEMETHODIMP QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_INVALIDARG;
        *out = nullptr;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
            *out = static_cast<IRawElementProviderSimple*>(this);
        else if (riid == __uuidof(IRawElementProviderFragment)) *out = static_cast<IRawElementProviderFragment*>(this);
        else if (riid == __uuidof(IRawElementProviderFragmentRoot) && IsRoot())
            *out = static_cast<IRawElementProviderFragmentRoot*>(this);
        else if (riid == __uuidof(IInvokeProvider)) *out = static_cast<IInvokeProvider*>(this);
        else if (riid == __uuidof(IToggleProvider)) *out = static_cast<IToggleProvider*>(this);
        else if (riid == __uuidof(IValueProvider)) *out = static_cast<IValueProvider*>(this);
        else if (riid == __uuidof(IRangeValueProvider)) *out = static_cast<IRangeValueProvider*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }

    // --- IRawElementProviderSimple ------------------------------------------------------
    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* ret) override {
        if (!ret) return E_INVALIDARG;
        *ret = (ProviderOptions)(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);
        return S_OK;
    }
    IFACEMETHODIMP GetPatternProvider(PATTERNID patternId, IUnknown** ret) override;
    IFACEMETHODIMP GetPropertyValue(PROPERTYID propertyId, VARIANT* ret) override;
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** ret) override;

    // --- IRawElementProviderFragment ----------------------------------------------------
    IFACEMETHODIMP Navigate(NavigateDirection direction, IRawElementProviderFragment** ret) override;
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** ret) override;
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* ret) override;
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** ret) override {
        if (!ret) return E_INVALIDARG;
        *ret = nullptr;
        return S_OK;
    }
    IFACEMETHODIMP SetFocus() override;
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** ret) override;

    // --- IRawElementProviderFragmentRoot (root only) ---------------------------------------
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** ret) override;
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** ret) override;

    // --- Patterns -----------------------------------------------------------------------------
    IFACEMETHODIMP Invoke() override;
    IFACEMETHODIMP Toggle() override;
    IFACEMETHODIMP get_ToggleState(ToggleState* ret) override;
    IFACEMETHODIMP SetValue(LPCWSTR value) override;
    IFACEMETHODIMP get_Value(BSTR* ret) override;
    IFACEMETHODIMP get_IsReadOnly(BOOL* ret) override;
    IFACEMETHODIMP SetValue(double value) override;
    IFACEMETHODIMP get_Value(double* ret) override;
    IFACEMETHODIMP get_Maximum(double* ret) override;
    IFACEMETHODIMP get_Minimum(double* ret) override;
    IFACEMETHODIMP get_LargeChange(double* ret) override;
    IFACEMETHODIMP get_SmallChange(double* ret) override;

private:
    ~UiaElement() = default;
    bool Alive() const;
    bool Range(ui::AccessibleRange& r) const { return widget_ && widget_->GetAccessibleRange(r); }

    LONG refs_ = 1;
    UiaBridge* bridge_;
    Widget* widget_;
    int id_;
};

// Per-window state: the root element, an element per exposed widget, and the context hooks.
class UiaBridge final : public ui::ContextObserver {
public:
    UiaBridge(ui::Context& ctx, HWND hwnd) : ctx_(&ctx), hwnd_(hwnd) {
        root_ = new UiaElement(this, nullptr, 0);
        ctx.AddObserver(this);
    }
    ~UiaBridge() override {
        if (ctx_) ctx_->RemoveObserver(this);
        Disconnect();
    }

    ui::Context* Ctx() const { return ctx_; }
    HWND Hwnd() const { return hwnd_; }
    UiaElement* Root() const { return root_; }

    void Disconnect() {
        if (!root_) return;
        UiaDisconnectProvider(static_cast<IRawElementProviderSimple*>(root_));
        for (auto& [w, e] : elements_) {
            e->Detach();
            e->Release();
        }
        elements_.clear();
        root_->Detach();
        root_->Release();
        root_ = nullptr;
    }

    static bool Exposed(const Widget* w) { return w->visible && !w->IsRemoved() && w->GetAccessibleRole() != AccessibleRole::None; }

    // Accessible children: exposed descendants with no exposed widget in between.
    static void CollectChildren(const Widget* w, std::vector<Widget*>& out) {
        for (auto& c : w->Children()) {
            if (!c->visible || c->IsRemoved()) continue;
            if (Exposed(c.get())) out.push_back(c.get());
            else CollectChildren(c.get(), out);
        }
    }
    void ChildrenOf(const Widget* w, std::vector<Widget*>& out) const {
        out.clear();
        if (!ctx_) return;
        if (w) {
            CollectChildren(w, out);
        } else {
            CollectChildren(ctx_->Root(), out);
            CollectChildren(ctx_->Overlay(), out);
        }
    }
    // Nearest exposed ancestor (nullptr = the window root).
    static Widget* AccessibleParent(const Widget* w) {
        for (Widget* p = w->Parent(); p; p = p->Parent())
            if (Exposed(p)) return p;
        return nullptr;
    }
    // Nearest exposed widget at or above `w`.
    static Widget* ExposedSelfOrAncestor(Widget* w) {
        for (; w; w = w->Parent())
            if (Exposed(w)) return w;
        return nullptr;
    }

    UiaElement* ElementFor(Widget* w) {
        if (!w) return root_;
        auto it = elements_.find(w);
        if (it != elements_.end()) return it->second;
        auto* e = new UiaElement(this, w, ++nextId_);
        elements_.emplace(w, e);
        return e;
    }

    // Client DIPs -> screen pixels.
    UiaRect ToScreen(const Rect& r) const {
        float s = DpiScale(hwnd_);
        POINT origin{0, 0};
        ClientToScreen(hwnd_, &origin);
        return UiaRect{origin.x + r.x * s, origin.y + r.y * s, r.w * s, r.h * s};
    }

    // ContextObserver
    void OnWidgetDestroyed(Widget* w) override {
        auto it = elements_.find(w);
        if (it == elements_.end()) return;
        it->second->Detach();
        it->second->Release();
        elements_.erase(it);
    }
    void OnFocusChanged(Widget* focused) override {
        if (!focused || !UiaClientsAreListening()) return;
        if (Widget* w = ExposedSelfOrAncestor(focused))
            UiaRaiseAutomationEvent(static_cast<IRawElementProviderSimple*>(ElementFor(w)), UIA_AutomationFocusChangedEventId);
    }
    void OnContextDestroyed() override {
        ctx_ = nullptr;
        Disconnect();
    }

private:
    ui::Context* ctx_;
    HWND hwnd_;
    UiaElement* root_ = nullptr;
    std::unordered_map<Widget*, UiaElement*> elements_;
    int nextId_ = 0;
};

std::unordered_map<HWND, std::unique_ptr<UiaBridge>>& Bridges() {
    static std::unordered_map<HWND, std::unique_ptr<UiaBridge>> bridges;
    return bridges;
}

// ===========================================================================
// UiaElement
// ===========================================================================
bool UiaElement::Alive() const {
    if (!bridge_ || !bridge_->Ctx()) return false;
    return IsRoot() || (widget_ && widget_->IsVisibleInTree());
}

IFACEMETHODIMP UiaElement::GetPatternProvider(PATTERNID patternId, IUnknown** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive() || IsRoot()) return S_OK;
    AccessibleRole role = widget_->GetAccessibleRole();
    ui::AccessibleToggle toggle;
    std::string value;
    ui::AccessibleRange range;
    bool supported = false;
    switch (patternId) {
    case UIA_InvokePatternId: supported = role == AccessibleRole::Button || role == AccessibleRole::RadioButton; break;
    case UIA_TogglePatternId: supported = role == AccessibleRole::CheckBox && widget_->GetAccessibleToggle(toggle); break;
    case UIA_ValuePatternId: supported = role == AccessibleRole::Edit || widget_->GetAccessibleValue(value); break;
    case UIA_RangeValuePatternId: supported = widget_->GetAccessibleRange(range); break;
    default: break;
    }
    if (supported) {
        *ret = static_cast<IRawElementProviderSimple*>(this);
        AddRef();
    }
    return S_OK;
}

IFACEMETHODIMP UiaElement::GetPropertyValue(PROPERTYID id, VARIANT* ret) {
    if (!ret) return E_INVALIDARG;
    VariantInit(ret);
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (IsRoot()) {
        // The window's host provider supplies name, bounds and type; add the framework.
        if (id == UIA_FrameworkIdPropertyId) {
            ret->vt = VT_BSTR;
            ret->bstrVal = SysAllocString(L"ideX");
        }
        return S_OK;
    }
    const Widget* w = widget_;
    auto boolean = [ret](bool b) {
        ret->vt = VT_BOOL;
        ret->boolVal = b ? VARIANT_TRUE : VARIANT_FALSE;
    };
    switch (id) {
    case UIA_ControlTypePropertyId:
        ret->vt = VT_I4;
        ret->lVal = UiaControlType(w->GetAccessibleRole());
        break;
    case UIA_NamePropertyId: {
        std::string name = w->GetAccessibleName();
        if (!name.empty()) {
            ret->vt = VT_BSTR;
            ret->bstrVal = ToBstr(name);
        }
        break;
    }
    case UIA_AutomationIdPropertyId:
        if (!w->id.empty()) {
            ret->vt = VT_BSTR;
            ret->bstrVal = ToBstr(w->id);
        }
        break;
    case UIA_ClassNamePropertyId:
        ret->vt = VT_BSTR;
        ret->bstrVal = ToBstr(w->TypeName());
        break;
    case UIA_FrameworkIdPropertyId:
        ret->vt = VT_BSTR;
        ret->bstrVal = SysAllocString(L"ideX");
        break;
    case UIA_HelpTextPropertyId:
        if (!w->tooltip.empty() && w->tooltip != w->GetAccessibleName()) {
            ret->vt = VT_BSTR;
            ret->bstrVal = ToBstr(w->tooltip);
        }
        break;
    case UIA_IsKeyboardFocusablePropertyId: boolean(w->focusable && w->IsEnabled()); break;
    case UIA_HasKeyboardFocusPropertyId: boolean(w->IsFocused()); break;
    case UIA_IsEnabledPropertyId: boolean(w->IsEnabled()); break;
    case UIA_IsPasswordPropertyId: boolean(w->IsAccessiblePassword()); break;
    case UIA_IsControlElementPropertyId:
    case UIA_IsContentElementPropertyId: boolean(true); break;
    case UIA_IsOffscreenPropertyId: {
        Rect sb = w->ScreenBounds();
        Vec2 vp = bridge_->Ctx()->ViewportSize();
        boolean(sb.Right() <= 0.0f || sb.Bottom() <= 0.0f || sb.x >= vp.x || sb.y >= vp.y || w->opacity <= 0.0f);
        break;
    }
    default: break;
    }
    return S_OK;
}

IFACEMETHODIMP UiaElement::get_HostRawElementProvider(IRawElementProviderSimple** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (IsRoot() && bridge_) return UiaHostProviderFromHwnd(bridge_->Hwnd(), ret);
    return S_OK;
}

IFACEMETHODIMP UiaElement::Navigate(NavigateDirection direction, IRawElementProviderFragment** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    std::vector<Widget*> list;
    UiaElement* target = nullptr;
    switch (direction) {
    case NavigateDirection_Parent:
        if (!IsRoot()) target = bridge_->ElementFor(UiaBridge::AccessibleParent(widget_));
        break;
    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        bridge_->ChildrenOf(widget_, list);
        if (!list.empty()) target = bridge_->ElementFor(direction == NavigateDirection_FirstChild ? list.front() : list.back());
        break;
    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling: {
        if (IsRoot()) break;
        bridge_->ChildrenOf(UiaBridge::AccessibleParent(widget_), list);
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i] != widget_) continue;
            if (direction == NavigateDirection_NextSibling && i + 1 < list.size()) target = bridge_->ElementFor(list[i + 1]);
            if (direction == NavigateDirection_PreviousSibling && i > 0) target = bridge_->ElementFor(list[i - 1]);
            break;
        }
        break;
    }
    }
    if (target) {
        *ret = static_cast<IRawElementProviderFragment*>(target);
        target->AddRef();
    }
    return S_OK;
}

IFACEMETHODIMP UiaElement::GetRuntimeId(SAFEARRAY** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (IsRoot()) return S_OK;  // the host provider supplies the window's id
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    int ids[2] = {UiaAppendRuntimeId, id_};
    SAFEARRAY* sa = SafeArrayCreateVector(VT_I4, 0, 2);
    if (!sa) return E_OUTOFMEMORY;
    for (LONG i = 0; i < 2; ++i) SafeArrayPutElement(sa, &i, &ids[i]);
    *ret = sa;
    return S_OK;
}

IFACEMETHODIMP UiaElement::get_BoundingRectangle(UiaRect* ret) {
    if (!ret) return E_INVALIDARG;
    *ret = UiaRect{0, 0, 0, 0};
    if (IsRoot()) return S_OK;  // the host provider supplies the window rectangle
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    *ret = bridge_->ToScreen(widget_->ScreenBounds());
    return S_OK;
}

IFACEMETHODIMP UiaElement::SetFocus() {
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsRoot() && widget_->focusable) bridge_->Ctx()->SetFocus(widget_, true);
    return S_OK;
}

IFACEMETHODIMP UiaElement::get_FragmentRoot(IRawElementProviderFragmentRoot** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    UiaElement* root = bridge_->Root();
    *ret = static_cast<IRawElementProviderFragmentRoot*>(root);
    root->AddRef();
    return S_OK;
}

IFACEMETHODIMP UiaElement::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    POINT p{(LONG)x, (LONG)y};
    ScreenToClient(bridge_->Hwnd(), &p);
    float s = DpiScale(bridge_->Hwnd());
    Widget* hit = UiaBridge::ExposedSelfOrAncestor(bridge_->Ctx()->HitTest(Vec2{(float)p.x / s, (float)p.y / s}));
    if (hit) {
        UiaElement* e = bridge_->ElementFor(hit);
        *ret = static_cast<IRawElementProviderFragment*>(e);
        e->AddRef();
    }
    return S_OK;
}

IFACEMETHODIMP UiaElement::GetFocus(IRawElementProviderFragment** ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (Widget* w = UiaBridge::ExposedSelfOrAncestor(bridge_->Ctx()->Focused())) {
        UiaElement* e = bridge_->ElementFor(w);
        *ret = static_cast<IRawElementProviderFragment*>(e);
        e->AddRef();
    }
    return S_OK;
}

// Patterns change widgets: run like input (animations on the context's animator, redraw).
#define IDEX_UIA_ACTION(expr)                                   \
    do {                                                        \
        if (!Alive() || IsRoot()) return UIA_E_ELEMENTNOTAVAILABLE; \
        ui::Context* ctx = bridge_->Ctx();                      \
        Animator::Scope scope(ctx->GetAnimator());              \
        bool ok = (expr);                                       \
        ctx->Invalidate();                                      \
        if (!ok) return UIA_E_INVALIDOPERATION;                 \
        return S_OK;                                            \
    } while (0)

IFACEMETHODIMP UiaElement::Invoke() {
    if (Alive() && !IsRoot() && !widget_->IsEnabled()) return UIA_E_ELEMENTNOTENABLED;
    IDEX_UIA_ACTION(widget_->AccessibleInvoke());
}

IFACEMETHODIMP UiaElement::Toggle() {
    if (Alive() && !IsRoot() && !widget_->IsEnabled()) return UIA_E_ELEMENTNOTENABLED;
    IDEX_UIA_ACTION(widget_->AccessibleToggleNext());
}

IFACEMETHODIMP UiaElement::get_ToggleState(ToggleState* ret) {
    if (!ret) return E_INVALIDARG;
    if (!Alive() || IsRoot()) return UIA_E_ELEMENTNOTAVAILABLE;
    ui::AccessibleToggle t = ui::AccessibleToggle::Off;
    widget_->GetAccessibleToggle(t);
    *ret = t == ui::AccessibleToggle::On ? ToggleState_On : t == ui::AccessibleToggle::Off ? ToggleState_Off : ToggleState_Indeterminate;
    return S_OK;
}

IFACEMETHODIMP UiaElement::SetValue(LPCWSTR value) {
    if (Alive() && !IsRoot() && !widget_->IsEnabled()) return UIA_E_ELEMENTNOTENABLED;
    std::string utf8 = value ? WideToUtf8(value) : std::string();
    IDEX_UIA_ACTION(widget_->SetAccessibleValue(utf8));
}

IFACEMETHODIMP UiaElement::get_Value(BSTR* ret) {
    if (!ret) return E_INVALIDARG;
    *ret = nullptr;
    if (!Alive() || IsRoot()) return UIA_E_ELEMENTNOTAVAILABLE;
    if (widget_->IsAccessiblePassword()) return E_ACCESSDENIED;
    std::string v;
    widget_->GetAccessibleValue(v);
    *ret = ToBstr(v);
    return S_OK;
}

IFACEMETHODIMP UiaElement::get_IsReadOnly(BOOL* ret) {
    if (!ret) return E_INVALIDARG;
    if (!Alive() || IsRoot()) return UIA_E_ELEMENTNOTAVAILABLE;
    AccessibleRole role = widget_->GetAccessibleRole();
    if (role == AccessibleRole::Slider || role == AccessibleRole::Spinner) *ret = !widget_->IsEnabled();
    else if (role == AccessibleRole::ProgressBar) *ret = TRUE;
    else *ret = widget_->IsAccessibleValueReadOnly() || !widget_->IsEnabled();
    return S_OK;
}

IFACEMETHODIMP UiaElement::SetValue(double value) {
    if (Alive() && !IsRoot() && !widget_->IsEnabled()) return UIA_E_ELEMENTNOTENABLED;
    IDEX_UIA_ACTION(widget_->SetAccessibleRangeValue(value));
}

#define IDEX_UIA_RANGE_GETTER(Name, field)                       \
    IFACEMETHODIMP UiaElement::Name(double* ret) {               \
        if (!ret) return E_INVALIDARG;                           \
        ui::AccessibleRange r;                                   \
        if (!Alive() || !Range(r)) return UIA_E_ELEMENTNOTAVAILABLE; \
        *ret = r.field;                                          \
        return S_OK;                                             \
    }
IDEX_UIA_RANGE_GETTER(get_Value, value)
IDEX_UIA_RANGE_GETTER(get_Maximum, max)
IDEX_UIA_RANGE_GETTER(get_Minimum, min)
IDEX_UIA_RANGE_GETTER(get_LargeChange, largeStep)
IDEX_UIA_RANGE_GETTER(get_SmallChange, smallStep)
#undef IDEX_UIA_RANGE_GETTER
#undef IDEX_UIA_ACTION

} // namespace

// ===========================================================================
// Public entry points
// ===========================================================================
bool HandleAccessibilityMessage(ui::Context& ctx, HWND__* hwnd, unsigned msg, WParam wp, LParam lp, LResult& result) {
    if (msg == WM_NCDESTROY) {
        ShutdownAccessibility(hwnd);
        return false;
    }
    if (msg != WM_GETOBJECT || (LONG)lp != UiaRootObjectId) return false;
    auto& bridges = Bridges();
    auto it = bridges.find(hwnd);
    if (it == bridges.end() || it->second->Ctx() != &ctx || !it->second->Root()) {
        // Calls are marshalled to this (UI) thread through COM: it must be a single-threaded apartment.
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (it != bridges.end()) bridges.erase(it);
        it = bridges.emplace(hwnd, std::make_unique<UiaBridge>(ctx, hwnd)).first;
    }
    result = UiaReturnRawElementProvider(hwnd, wp, lp, static_cast<IRawElementProviderSimple*>(it->second->Root()));
    return true;
}

void ShutdownAccessibility(HWND__* hwnd) {
    auto& bridges = Bridges();
    auto it = bridges.find(hwnd);
    if (it == bridges.end()) return;
    UiaReturnRawElementProvider(hwnd, 0, 0, nullptr);  // releases UIA's cached references
    bridges.erase(it);
}

} // namespace ideX::win32
