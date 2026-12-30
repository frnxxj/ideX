#include "ideX/platform/win32/Win32Platform.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <cwchar>
#include <string>
#include <unordered_map>

#if defined(_MSC_VER)
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "uuid.lib")
#endif

namespace ideX::win32 {

namespace {

constexpr DWORD ToOleEffect(DropEffect e) {
    switch (e) {
    case DropEffect::Copy: return DROPEFFECT_COPY;
    case DropEffect::Move: return DROPEFFECT_MOVE;
    case DropEffect::Link: return DROPEFFECT_LINK;
    default: return DROPEFFECT_NONE;
    }
}

// Never report a move to the source when the target requested a copy.
constexpr DWORD AllowedEffect(DropEffect wanted, DWORD allowed) {
    return ToOleEffect(wanted) & allowed;
}
static_assert(AllowedEffect(DropEffect::Copy, DROPEFFECT_MOVE) == DROPEFFECT_NONE);
static_assert(AllowedEffect(DropEffect::Move, DROPEFFECT_COPY | DROPEFFECT_MOVE) == DROPEFFECT_MOVE);

KeyMods ModsFromKeyState(DWORD keys) {
    KeyMods m;
    m.ctrl = (keys & MK_CONTROL) != 0;
    m.shift = (keys & MK_SHIFT) != 0;
    m.alt = (keys & MK_ALT) != 0;
    m.super = (GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0;
    return m;
}

// Files (CF_HDROP) or, without files, Unicode text.
ExternalDragData ReadDragData(IDataObject* data) {
    ExternalDragData out;
    if (!data) return out;
    FORMATETC files{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (SUCCEEDED(data->GetData(&files, &medium))) {
        HDROP drop = static_cast<HDROP>(medium.hGlobal);
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFFu, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT len = DragQueryFileW(drop, i, nullptr, 0);
            std::wstring path(len, L'\0');
            if (len && DragQueryFileW(drop, i, path.data(), len + 1)) out.files.push_back(WideToUtf8(path));
        }
        ReleaseStgMedium(&medium);
    }
    if (!out.files.empty()) return out;
    FORMATETC text{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    if (SUCCEEDED(data->GetData(&text, &medium))) {
        if (auto* chars = static_cast<const wchar_t*>(GlobalLock(medium.hGlobal))) {
            const size_t capacity = GlobalSize(medium.hGlobal) / sizeof(wchar_t);
            out.text = WideToUtf8(std::wstring_view(chars, wcsnlen(chars, capacity)));
            GlobalUnlock(medium.hGlobal);
        }
        ReleaseStgMedium(&medium);
    }
    return out;
}

class DropTarget final : public IDropTarget {
public:
    DropTarget(HWND hwnd, std::function<IInputSink*()> sink) : hwnd_(hwnd), sink_(std::move(sink)) {
        // The Windows drag image (thumbnail + caption) drawn over our window, as in Explorer.
        CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&helper_));
    }

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (!out) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IDropTarget)) {
            *out = static_cast<IDropTarget*>(this);
            AddRef();
            return S_OK;
        }
        *out = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ULONG(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const LONG n = InterlockedDecrement(&refs_);
        if (n == 0) delete this;
        return ULONG(n);
    }

    // IDropTarget
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data, DWORD keys, POINTL pt, DWORD* effect) override {
        if (!effect) return E_INVALIDARG;
        const ExternalDragData d = ReadDragData(data);
        active_ = !d.files.empty() || !d.text.empty();
        IInputSink* sink = active_ ? Sink() : nullptr;
        const DWORD allowed = *effect;
        *effect = sink ? AllowedEffect(sink->OnDragEnter(d, ClientDip(pt), ModsFromKeyState(keys)), allowed)
                       : DROPEFFECT_NONE;
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->DragEnter(hwnd_, data, &p, *effect);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys, POINTL pt, DWORD* effect) override {
        if (!effect) return E_INVALIDARG;
        IInputSink* sink = active_ ? Sink() : nullptr;
        const DWORD allowed = *effect;
        *effect = sink ? AllowedEffect(sink->OnDragOver(ClientDip(pt), ModsFromKeyState(keys)), allowed)
                       : DROPEFFECT_NONE;
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->DragOver(&p, *effect);
        }
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE DragLeave() override {
        if (IInputSink* sink = active_ ? Sink() : nullptr) sink->OnDragLeave();
        active_ = false;
        if (helper_) helper_->DragLeave();
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data, DWORD keys, POINTL pt, DWORD* effect) override {
        if (!effect) return E_INVALIDARG;
        IInputSink* sink = active_ ? Sink() : nullptr;
        const DWORD allowed = *effect;
        const auto pos = ClientDip(pt);
        const auto mods = ModsFromKeyState(keys);
        *effect = DROPEFFECT_NONE;
        if (sink) {
            if (AllowedEffect(sink->OnDragOver(pos, mods), allowed))
                *effect = AllowedEffect(sink->OnDrop(pos, mods), allowed);
            else
                sink->OnDragLeave();
        }
        active_ = false;
        if (helper_) {
            POINT p{pt.x, pt.y};
            helper_->Drop(data, &p, *effect);
        }
        return S_OK;
    }

private:
    IInputSink* Sink() const { return sink_ ? sink_() : nullptr; }

    Vec2 ClientDip(POINTL pt) const {
        POINT p{pt.x, pt.y};
        ScreenToClient(hwnd_, &p);
        float scale = win32::DpiScale(hwnd_);
        if (scale <= 0.0f) scale = 1.0f;
        return Vec2(float(p.x), float(p.y)) / scale;
    }

    LONG refs_ = 1;
    HWND hwnd_;
    std::function<IInputSink*()> sink_;
    Microsoft::WRL::ComPtr<IDropTargetHelper> helper_;
    bool active_ = false;  // the current drag carries files or text
};

std::unordered_map<HWND, DropTarget*>& DropTargets() {
    static std::unordered_map<HWND, DropTarget*> targets;
    return targets;
}

} // namespace

bool RegisterDropTarget(HWND__* hwnd, std::function<IInputSink*()> sink) {
    if (!hwnd || DropTargets().count(hwnd)) return false;
    // OLE drag and drop needs a single-threaded apartment; fails on a thread already initialised as MTA.
    if (FAILED(OleInitialize(nullptr))) return false;
    auto* target = new DropTarget(hwnd, std::move(sink));
    if (FAILED(RegisterDragDrop(hwnd, target))) {
        target->Release();
        OleUninitialize();
        return false;
    }
    DropTargets()[hwnd] = target;
    return true;
}

void RevokeDropTarget(HWND__* hwnd) {
    auto it = DropTargets().find(hwnd);
    if (it == DropTargets().end()) return;
    RevokeDragDrop(hwnd);
    it->second->Release();
    DropTargets().erase(it);
    OleUninitialize();
}

} // namespace ideX::win32
