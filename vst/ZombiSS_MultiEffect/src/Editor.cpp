// Win32 host window for the software-rendered rehearsal-room editor.
#include "Controller.hpp"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include "ui/Scene.hpp"

namespace zombi {
namespace {
HINSTANCE moduleHandle() {
    HMODULE m = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCSTR>(&moduleHandle), &m);
    return m;
}
const char* kClass = "ZombiSS2EditorWindow";

class Editor final : public IPlugView, public IPlugViewContentScaleSupport {
    Controller* ctl;
    IPlugFrame* frame = nullptr;
    HWND hwnd = nullptr;
    zui::Scene scene;
    float scale = 1.f;
    bool hostScale = false, tracking = false;
    int hoverCtl = -1;
    DWORD clipUntil = 0;
    int namSeen = -1;

    static std::string toUtf8(const wchar_t* w) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
        if (n <= 1) return {};
        std::string s(size_t(n - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
        return s;
    }
    static std::wstring toWide(const std::string& s) {
        const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        if (n <= 1) return {};
        std::wstring w(size_t(n - 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], n);
        return w;
    }
    void syncNam() {
        const int seq = ctl->namSeq.load();
        if (seq == namSeen) return;
        namSeen = seq;
        const auto st = ctl->namStatus();
        if (st.path.empty()) { scene.setNamText("NO MODEL LOADED", "LOAD a .nam capture (WaveNet)", false); return; }
        const bool failed = st.detail.rfind("LOAD FAILED", 0) == 0;
        if (!st.ok && !failed) {   // preset refers to a model that could not be loaded here
            const size_t slash = st.path.find_last_of("/\\");
            scene.setNamText("MISSING: " + st.path.substr(slash == std::string::npos ? 0 : slash + 1), st.detail, true);
            return;
        }
        std::string d = st.detail;
        if (st.latency > 0 && !failed) d += (d.empty() ? "" : " - ") + std::to_string(st.latency) + " smp latency";
        scene.setNamText(st.name.empty() ? "(unnamed model)" : st.name, d, failed);
    }
    void browseNam() {
        std::wstring file(32768, L'\0');
        std::wstring dir;
        { const auto st = ctl->namStatus();
          const size_t slash = st.path.find_last_of("/\\");
          if (slash != std::string::npos) dir = toWide(st.path.substr(0, slash)); }
        OPENFILENAMEW of{}; of.lStructSize = sizeof of; of.hwndOwner = hwnd;
        of.lpstrFilter = L"Neural Amp Modeler (*.nam)\0*.nam\0All files\0*.*\0";
        of.lpstrFile = &file[0]; of.nMaxFile = DWORD(file.size());
        of.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
        of.lpstrTitle = L"Load a NAM capture";
        of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
        if (!GetOpenFileNameW(&of)) return;
        const std::string path = toUtf8(file.c_str());
        scene.setNamText("LOADING...", path, false);
        refresh();
        if (!ctl->requestNamLoad(path)) scene.setNamText("NOT CONNECTED", "host did not connect editor and processor", true);
        // a load runs synchronously in the processor's notify(); the status arrives via namSeq
    }

    void syncFromController() {
        for (int i = 0; i < StateCount; ++i) scene.setValue(i, ctl->values[i].load());
        const DWORD now = GetTickCount();
        if (ctl->values[InputPeak].load() > 0.89f) clipUntil = now + 500;
        scene.setMeter(int(clipUntil - now) > 0 ? 1.f : 0.f);
        syncNam();
    }
    void refresh() {
        const zui::IRect r = scene.update();
        if (!r.empty() && hwnd) { RECT rc{r.x0, r.y0, r.x1, r.y1}; InvalidateRect(hwnd, &rc, FALSE); }
    }
    void applyScale(float s) {
        scale = std::clamp(s, 1.f, 4.f);
        scene.setScale(scale);
        if (hwnd) {
            SetWindowPos(hwnd, nullptr, 0, 0, scene.width(), scene.height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        if (frame) { ViewRect vr(0, 0, scene.width(), scene.height()); frame->resizeView(this, &vr); }
    }
    float lx(LPARAM l) const { return GET_X_LPARAM(l) / scale; }
    float ly(LPARAM l) const { return GET_Y_LPARAM(l) / scale; }

    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
        auto* e = reinterpret_cast<Editor*>(GetWindowLongPtrA(h, GWLP_USERDATA));
        if (!e) return DefWindowProcA(h, msg, w, l);
        zui::Scene& s = e->scene;
        switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
            BITMAPINFO bi{}; bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = s.width(); bi.bmiHeader.biHeight = -s.height();
            bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
            SetDIBitsToDevice(dc, 0, 0, s.width(), s.height(), 0, 0, 0, s.height(), s.pixels(), &bi, DIB_RGB_COLORS);
            EndPaint(h, &ps); return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_TIMER: e->syncFromController(); e->refresh(); return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            SetCapture(h);
            s.mouseDown(e->lx(l), e->ly(l), (w & (MK_SHIFT | MK_CONTROL)) != 0, msg == WM_LBUTTONDBLCLK);
            e->refresh(); return 0;
        case WM_MOUSEMOVE:
            if (!e->tracking) { TRACKMOUSEEVENT t{sizeof t, TME_LEAVE, h, 0}; TrackMouseEvent(&t); e->tracking = true; }
            s.mouseMove(e->lx(l), e->ly(l), (w & (MK_SHIFT | MK_CONTROL)) != 0);
            e->hoverCtl = s.hit({e->lx(l), e->ly(l)});
            e->refresh(); return 0;
        case WM_LBUTTONUP:
            if (GetCapture() == h) ReleaseCapture();
            s.mouseUp(); e->refresh(); return 0;
        case WM_CAPTURECHANGED:
            if (s.dragging()) { s.mouseUp(); e->refresh(); }
            return 0;
        case WM_MOUSELEAVE: e->tracking = false; e->hoverCtl = -1; s.mouseLeave(); e->refresh(); return 0;
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)}; ScreenToClient(h, &p);
            if (s.wheel(p.x / e->scale, p.y / e->scale, GET_WHEEL_DELTA_WPARAM(w) / float(WHEEL_DELTA))) { e->refresh(); return 0; }
            break;
        }
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) { SetCursor(LoadCursor(nullptr, e->hoverCtl >= 0 || s.dragging() ? IDC_HAND : IDC_ARROW)); return TRUE; }
            break;
        case WM_DESTROY: KillTimer(h, 1); break;
        }
        return DefWindowProcA(h, msg, w, l);
    }
    static bool registerClass() {
        static bool done = false;
        if (done) return true;
        WNDCLASSEXA wc{}; wc.cbSize = sizeof wc; wc.style = CS_DBLCLKS; wc.lpfnWndProc = proc;
        wc.hInstance = moduleHandle(); wc.hCursor = LoadCursor(nullptr, IDC_ARROW); wc.lpszClassName = kClass;
        done = RegisterClassExA(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
        return done;
    }
public:
    explicit Editor(Controller* c) : ctl(c) {
        c->addRef();
        scene.beginEdit = [this](int id) { ctl->begin(id); };
        scene.performEdit = [this](int id, float v) { ctl->perform(id, v); };
        scene.endEdit = [this](int id) { ctl->end(id); };
        scene.onButton = [this](int id) {
            if (id == zui::BtnLoad) browseNam();
            else if (id == zui::BtnEject && !ctl->requestNamLoad(std::string())) scene.setNamText("NOT CONNECTED", "host did not connect editor and processor", true);
        };
        for (int i = 0; i < StateCount; ++i) scene.values[i] = ctl->values[i].load();
    }
    ~Editor() { removed(); if (frame) frame->release(); ctl->release(); }
    ZOMBI_REFS
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        if (same(iid, IPlugViewContentScaleSupport_iid)) return provide(obj, static_cast<IPlugViewContentScaleSupport*>(this));
        if (same(iid, IPlugView_iid) || same(iid, FUnknown_iid)) return provide(obj, static_cast<IPlugView*>(this));
        return provide(obj, nullptr);
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString t) override { return t && !std::strcmp(t, kPlatformTypeHWND) ? kResultOk : kResultFalse; }
    tresult PLUGIN_API attached(void* parent, FIDString t) override {
        if (!parent || hwnd || isPlatformTypeSupported(t) != kResultOk || !registerClass()) return kResultFalse;
        if (!hostScale) {   // per-monitor DPI-aware hosts that don't send a scale factor
            using Fn = UINT(WINAPI*)(HWND);
            if (auto f = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("user32.dll"), "GetDpiForWindow"))))
                if (UINT dpi = f(static_cast<HWND>(parent))) scale = dpi / 96.f;
        }
        scene.setScale(scale);
        hwnd = CreateWindowExA(0, kClass, "ZOMBI SS", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, scene.width(), scene.height(),
                               static_cast<HWND>(parent), nullptr, moduleHandle(), nullptr);
        if (!hwnd) return kResultFalse;
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        syncFromController(); refresh();
        SetTimer(hwnd, 1, 33, nullptr);
        if (frame && std::fabs(scale - 1.f) > 1e-3f) { ViewRect vr(0, 0, scene.width(), scene.height()); frame->resizeView(this, &vr); }
        return kResultOk;
    }
    tresult PLUGIN_API removed() override {
        if (hwnd) { SetWindowLongPtrA(hwnd, GWLP_USERDATA, 0); KillTimer(hwnd, 1); DestroyWindow(hwnd); hwnd = nullptr; }
        return kResultOk;
    }
    tresult PLUGIN_API onWheel(float) override { return kResultFalse; }
    tresult PLUGIN_API onKeyDown(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API onKeyUp(char16, int16, int16) override { return kResultFalse; }
    tresult PLUGIN_API getSize(ViewRect* r) override {
        if (!r) return kInvalidArgument;
        *r = ViewRect(0, 0, zui::Canvas::devSize(zui::Scene::LW, scale), zui::Canvas::devSize(zui::Scene::LH, scale));
        return kResultOk;
    }
    tresult PLUGIN_API onSize(ViewRect* r) override {
        if (!r) return kInvalidArgument;
        if (hwnd) SetWindowPos(hwnd, nullptr, 0, 0, r->getWidth(), r->getHeight(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        return kResultOk;
    }
    tresult PLUGIN_API onFocus(TBool) override { return kResultOk; }
    tresult PLUGIN_API setFrame(IPlugFrame* f) override {
        if (f) f->addRef();
        if (frame) frame->release();
        frame = f; return kResultOk;
    }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override {
        if (!r) return kInvalidArgument;
        r->right = r->left + zui::Canvas::devSize(zui::Scene::LW, scale); r->bottom = r->top + zui::Canvas::devSize(zui::Scene::LH, scale);
        return kResultOk;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) override {
        if (!std::isfinite(f) || f <= 0) return kResultFalse;
        hostScale = true;
        if (std::fabs(f - scale) > 1e-3f) { if (hwnd) applyScale(f); else scale = std::clamp(float(f), 1.f, 4.f); }
        return kResultOk;
    }
};
} // namespace
IPlugView* Controller::createView(FIDString name) {
    return name && !std::strcmp(name, ViewType::kEditor) ? new Editor(this) : nullptr;
}
} // namespace zombi
#else
namespace zombi { IPlugView* Controller::createView(FIDString) { return nullptr; } }
#endif
namespace zombi { IEditController* newController() { return new Controller; } }
