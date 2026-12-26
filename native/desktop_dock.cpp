// Desktop Dock: the Windows side. Plain C++ against Godot's C interface, no godot-cpp needed.
// Used by addons/desktop_dock/desktop_dock.gd; build it with native/build.ps1.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "gdextension_interface.h"

namespace {

// Godot 4.7.2 x86_64 ABI opaque storages (verified against extension_api.json)
struct GDStringName {
    uint64_t opaque = 0;
};
struct GDString {
    uint64_t opaque = 0;
};
struct GDVariant {
    uint8_t opaque[24]{};
};
struct GDRect2i {
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
};

static_assert(sizeof(GDStringName) == 8, "GDStringName size mismatch");
static_assert(sizeof(GDString) == 8, "GDString size mismatch");
static_assert(sizeof(GDVariant) == 24, "GDVariant size mismatch");
static_assert(sizeof(GDRect2i) == 16, "GDRect2i size mismatch");

struct GodotApi {
    GDExtensionInterfaceStringNameNewWithUtf8Chars string_name_new = nullptr;
    GDExtensionInterfaceStringNewWithUtf8Chars string_new = nullptr;
    GDExtensionInterfaceVariantGetPtrDestructor variant_get_ptr_destructor = nullptr;
    GDExtensionInterfaceVariantGetType variant_get_type = nullptr;
    GDExtensionInterfaceVariantNewNil variant_new_nil = nullptr;
    GDExtensionInterfaceGetVariantFromTypeConstructor get_variant_from_type = nullptr;
    GDExtensionInterfaceGetVariantToTypeConstructor get_type_from_variant = nullptr;

    GDExtensionInterfaceClassdbRegisterExtensionClass6 register_class6 = nullptr;
    GDExtensionInterfaceClassdbUnregisterExtensionClass unregister_class = nullptr;
    GDExtensionInterfaceClassdbRegisterExtensionClassMethod register_method = nullptr;
    GDExtensionInterfaceClassdbConstructObject3 construct_object3 = nullptr;
    GDExtensionInterfaceClassdbGetMethodBind get_method_bind = nullptr;
    GDExtensionInterfaceObjectSetInstance object_set_instance = nullptr;
    GDExtensionInterfaceObjectSetInstanceBinding object_set_instance_binding = nullptr;
    GDExtensionInterfaceObjectMethodBindPtrcall object_method_bind_ptrcall = nullptr;
    GDExtensionInterfacePrintError print_error = nullptr;

    GDExtensionPtrDestructor destroy_string_name = nullptr;
    GDExtensionPtrDestructor destroy_string = nullptr;

    GDExtensionVariantFromTypeConstructorFunc variant_from_bool = nullptr;
    GDExtensionVariantFromTypeConstructorFunc variant_from_int = nullptr;
    GDExtensionVariantFromTypeConstructorFunc variant_from_rect2i = nullptr;

    GDExtensionTypeFromVariantConstructorFunc bool_from_variant = nullptr;
    GDExtensionTypeFromVariantConstructorFunc int_from_variant = nullptr;
    GDExtensionTypeFromVariantConstructorFunc float_from_variant = nullptr;

    GDExtensionMethodBindPtr object_notification_bind = nullptr;
};

GodotApi g_api{};
GDExtensionClassLibraryPtr g_library = nullptr;
GDStringName g_sn_class_name{};
GDStringName g_sn_parent_name{};
bool g_class_registered = false;

constexpr UINT kAppBarCallbackMsg = WM_APP + 1;
constexpr int kHotkeyId = 1;
constexpr wchar_t kCallbackWindowClass[] = L"GodotDesktopDock_Callback";

HMODULE g_hmodule = nullptr;
ATOM g_wnd_class_atom = 0;

// Global registry of active AppBar HWNDs so DLL_PROCESS_DETACH can guarantee idempotent cleanup.
std::mutex g_appbar_mutex;
std::vector<HWND> g_active_appbar_hwnds;

void track_appbar_hwnd(HWND hwnd) {
    if (!hwnd) return;
    std::lock_guard<std::mutex> lock(g_appbar_mutex);
    if (std::find(g_active_appbar_hwnds.begin(), g_active_appbar_hwnds.end(), hwnd) == g_active_appbar_hwnds.end()) {
        g_active_appbar_hwnds.push_back(hwnd);
    }
}

void remove_appbar_for_hwnd(HWND hwnd) {
    if (!hwnd) return;
    bool should_remove = false;
    {
        std::lock_guard<std::mutex> lock(g_appbar_mutex);
        auto it = std::find(g_active_appbar_hwnds.begin(), g_active_appbar_hwnds.end(), hwnd);
        if (it != g_active_appbar_hwnds.end()) {
            g_active_appbar_hwnds.erase(it);
            should_remove = true;
        }
    }
    if (should_remove) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(APPBARDATA);
        abd.hWnd = hwnd;
        SHAppBarMessage(ABM_REMOVE, &abd);
    }
}

void cleanup_all_appbars() {
    std::vector<HWND> to_remove;
    {
        std::lock_guard<std::mutex> lock(g_appbar_mutex);
        to_remove.swap(g_active_appbar_hwnds);
    }
    for (HWND hwnd : to_remove) {
        if (hwnd) {
            APPBARDATA abd{};
            abd.cbSize = sizeof(APPBARDATA);
            abd.hWnd = hwnd;
            SHAppBarMessage(ABM_REMOVE, &abd);
        }
    }
}

struct MonitorEntry {
    HMONITOR hmon = nullptr;
    RECT rc_monitor{};
    RECT rc_work{};
    bool is_primary = false;
};

BOOL CALLBACK enum_monitors_proc(HMONITOR hmon, HDC /*hdc*/, LPRECT /*lprc*/, LPARAM lparam) {
    auto *list = reinterpret_cast<std::vector<MonitorEntry> *>(lparam);
    MONITORINFO mi{};
    mi.cbSize = sizeof(MONITORINFO);
    if (GetMonitorInfoW(hmon, &mi)) {
        MonitorEntry entry;
        entry.hmon = hmon;
        entry.rc_monitor = mi.rcMonitor;
        entry.rc_work = mi.rcWork;
        entry.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        list->push_back(entry);
    }
    return TRUE;
}

std::vector<MonitorEntry> enumerate_monitors() {
    std::vector<MonitorEntry> monitors;
    EnumDisplayMonitors(nullptr, nullptr, enum_monitors_proc, reinterpret_cast<LPARAM>(&monitors));
    // Place the primary monitor first (index 0) to align with typical primary-first indexing,
    // while preserving OS relative ordering for secondary displays.
    std::stable_sort(monitors.begin(), monitors.end(), [](const MonitorEntry &a, const MonitorEntry &b) {
        return a.is_primary && !b.is_primary;
    });
    if (monitors.empty()) {
        MonitorEntry fallback;
        fallback.rc_monitor = RECT{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
        if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &fallback.rc_work, 0)) {
            fallback.rc_work = fallback.rc_monitor;
        }
        fallback.is_primary = true;
        monitors.push_back(fallback);
    }
    return monitors;
}

MonitorEntry get_monitor_clamped(int64_t monitor_index) {
    std::vector<MonitorEntry> monitors = enumerate_monitors();
    if (monitor_index < 0) {
        monitor_index = 0;
    } else if (static_cast<size_t>(monitor_index) >= monitors.size()) {
        monitor_index = static_cast<int64_t>(monitors.size() - 1);
    }
    return monitors[static_cast<size_t>(monitor_index)];
}

GDRect2i rect_to_gdrect2i(const RECT &r) {
    return GDRect2i{
        static_cast<int32_t>(r.left),
        static_cast<int32_t>(r.top),
        static_cast<int32_t>(r.right - r.left),
        static_cast<int32_t>(r.bottom - r.top),
    };
}

class DesktopDockNative {
public:
    explicit DesktopDockNative(GDExtensionObjectPtr owner) : owner_(owner) {}

    ~DesktopDockNative() {
        unregister_appbar();
        unregister_hotkey();
        destroy_callback_window();
    }

    GDRect2i set_appbar_edge(int64_t edge, int64_t thickness_px, int64_t monitor_index) {
        // 0 = NONE, 1 = BOTTOM, 2 = LEFT, 3 = RIGHT, 4 = TOP
        if (edge <= 0 || edge > 4 || thickness_px <= 0) {
            unregister_appbar();
            return get_monitor_work_rect(monitor_index);
        }

        // Remove any prior registration so GetMonitorInfoW reflects clean work area.
        unregister_appbar();

        MonitorEntry mon = get_monitor_clamped(monitor_index);
        RECT work = mon.rc_work;
        int32_t work_w = std::max<int32_t>(1, work.right - work.left);
        int32_t work_h = std::max<int32_t>(1, work.bottom - work.top);

        UINT u_edge = ABE_BOTTOM;
        int32_t clamped_thickness = static_cast<int32_t>(thickness_px);
        if (edge == 1) {
            u_edge = ABE_BOTTOM;
            clamped_thickness = std::min<int32_t>(clamped_thickness, work_h);
        } else if (edge == 2) {
            u_edge = ABE_LEFT;
            clamped_thickness = std::min<int32_t>(clamped_thickness, work_w);
        } else if (edge == 3) {
            u_edge = ABE_RIGHT;
            clamped_thickness = std::min<int32_t>(clamped_thickness, work_w);
        } else if (edge == 4) {
            u_edge = ABE_TOP;
            clamped_thickness = std::min<int32_t>(clamped_thickness, work_h);
        }

        HWND hwnd = ensure_callback_window();
        if (!hwnd) {
            RECT fallback = compute_edge_rect(work, u_edge, clamped_thickness);
            return rect_to_gdrect2i(fallback);
        }

        APPBARDATA abd{};
        abd.cbSize = sizeof(APPBARDATA);
        abd.hWnd = hwnd;
        abd.uCallbackMessage = kAppBarCallbackMsg;

        if (!SHAppBarMessage(ABM_NEW, &abd)) {
            RECT fallback = compute_edge_rect(work, u_edge, clamped_thickness);
            return rect_to_gdrect2i(fallback);
        }

        appbar_registered_ = true;
        appbar_edge_ = u_edge;
        appbar_thickness_ = clamped_thickness;
        appbar_monitor_index_ = monitor_index;
        track_appbar_hwnd(hwnd);

        abd.uEdge = u_edge;
        abd.rc = compute_edge_rect(work, u_edge, clamped_thickness);
        SHAppBarMessage(ABM_QUERYPOS, &abd);

        // Enforce requested thickness from the shell-adjusted outer edge.
        switch (u_edge) {
            case ABE_BOTTOM:
                abd.rc.top = abd.rc.bottom - clamped_thickness;
                break;
            case ABE_TOP:
                abd.rc.bottom = abd.rc.top + clamped_thickness;
                break;
            case ABE_LEFT:
                abd.rc.right = abd.rc.left + clamped_thickness;
                break;
            case ABE_RIGHT:
                abd.rc.left = abd.rc.right - clamped_thickness;
                break;
            default:
                break;
        }

        SHAppBarMessage(ABM_SETPOS, &abd);
        last_appbar_rect_ = abd.rc;
        return rect_to_gdrect2i(abd.rc);
    }

    void unregister_appbar() {
        bool was_registered = appbar_registered_.exchange(false);
        if (was_registered && callback_hwnd_) {
            remove_appbar_for_hwnd(callback_hwnd_);
        }
    }

    GDRect2i get_monitor_work_rect(int64_t monitor_index) const {
        MonitorEntry mon = get_monitor_clamped(monitor_index);
        return rect_to_gdrect2i(mon.rc_work);
    }

    bool register_hotkey(int64_t modifiers, int64_t vk_code) {
        HWND hwnd = ensure_callback_window();
        if (!hwnd) {
            return false;
        }
        unregister_hotkey();
        hotkey_pressed_.store(false);
        UINT mods = static_cast<UINT>(modifiers) | MOD_NOREPEAT;
        UINT vk = static_cast<UINT>(vk_code);
        if (RegisterHotKey(hwnd, kHotkeyId, mods, vk)) {
            hotkey_registered_ = true;
            return true;
        }
        return false;
    }

    void unregister_hotkey() {
        if (hotkey_registered_ && callback_hwnd_) {
            UnregisterHotKey(callback_hwnd_, kHotkeyId);
            hotkey_registered_ = false;
        }
        hotkey_pressed_.store(false);
    }

    bool poll_hotkey_pressed() {
        if (callback_hwnd_) {
            MSG msg{};
            while (PeekMessageW(&msg, callback_hwnd_, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_HOTKEY && msg.wParam == kHotkeyId) {
                    hotkey_pressed_.store(true);
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        return hotkey_pressed_.exchange(false);
    }


    // The app window in the foreground on this monitor: not our own, not the desktop or a taskbar. nullptr otherwise.
    HWND foreground_app(const MonitorEntry &mon, int64_t ignore_hwnd) const {
        HWND fg = GetForegroundWindow();
        if (!fg || !IsWindow(fg) || !IsWindowVisible(fg)) {
            return nullptr;
        }

        HWND ignore_h = reinterpret_cast<HWND>(static_cast<uintptr_t>(ignore_hwnd));
        if (fg == ignore_h || fg == callback_hwnd_ || fg == GetDesktopWindow() || fg == GetShellWindow()) {
            return nullptr;
        }

        wchar_t class_name[64]{};
        if (GetClassNameW(fg, class_name, 64) > 0) {
            if (wcscmp(class_name, L"Progman") == 0 ||
                wcscmp(class_name, L"WorkerW") == 0 ||
                wcscmp(class_name, L"Shell_TrayWnd") == 0 ||
                wcscmp(class_name, L"Shell_SecondaryTrayWnd") == 0) {
                return nullptr;
            }
        }

        if (mon.hmon && MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) != mon.hmon) {
            return nullptr;
        }
        return fg;
    }

    static bool covers(HWND hwnd, const MonitorEntry &mon) {
        RECT wr{};
        if (!GetWindowRect(hwnd, &wr)) {
            return false;
        }
        const RECT &mr = mon.rc_monitor;
        return wr.left <= mr.left && wr.top <= mr.top && wr.right >= mr.right && wr.bottom >= mr.bottom;
    }

    // Hidden by Windows itself (another virtual desktop, a suspended store app). dwmapi is loaded on demand.
    static bool is_cloaked(HWND hwnd) {
        using Fn = HRESULT(WINAPI *)(HWND, DWORD, PVOID, DWORD);
        static Fn fn = []() -> Fn {
            HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
            return dwm ? reinterpret_cast<Fn>(reinterpret_cast<void *>(GetProcAddress(dwm, "DwmGetWindowAttribute"))) : nullptr;
        }();
        DWORD cloaked = 0;
        return fn && SUCCEEDED(fn(hwnd, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof(cloaked))) && cloaked != 0;
    }

    // The fullscreen app in the foreground on this monitor (its HWND), or 0.
    int64_t get_fullscreen_window(int64_t monitor_index, int64_t ignore_hwnd) const {
        MonitorEntry mon = get_monitor_clamped(monitor_index);
        HWND fg = foreground_app(mon, ignore_hwnd);
        if (!fg || !covers(fg, mon)) {
            return 0;
        }

        // Distinguish a normal maximized desktop window (with WS_CAPTION) from borderless/exclusive fullscreen,
        // unless Windows explicitly reports D3D fullscreen / presentation mode.
        LONG_PTR style = GetWindowLongPtrW(fg, GWL_STYLE);
        if (IsZoomed(fg) && ((style & WS_CAPTION) == WS_CAPTION)) {
            QUERY_USER_NOTIFICATION_STATE quns = QUNS_ACCEPTS_NOTIFICATIONS;
            if (!SUCCEEDED(SHQueryUserNotificationState(&quns)) ||
                (quns != QUNS_RUNNING_D3D_FULL_SCREEN && quns != QUNS_PRESENTATION_MODE)) {
                return 0;
            }
        }

        return static_cast<int64_t>(reinterpret_cast<uintptr_t>(fg));
    }

    bool is_fullscreen_app_active(int64_t monitor_index, int64_t ignore_hwnd) const {
        return get_fullscreen_window(monitor_index, ignore_hwnd) != 0;
    }

    // Is that window still on screen and covering the monitor, whether or not it has the focus?
    bool window_covers_monitor(int64_t window, int64_t monitor_index) const {
        HWND hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(window));
        if (!hwnd || !IsWindow(hwnd) || !IsWindowVisible(hwnd) || IsIconic(hwnd) || is_cloaked(hwnd)) {
            return false;
        }
        return covers(hwnd, get_monitor_clamped(monitor_index));
    }

    bool foreground_app_on_monitor(int64_t monitor_index, int64_t ignore_hwnd) const {
        return foreground_app(get_monitor_clamped(monitor_index), ignore_hwnd) != nullptr;
    }

    // False when the shell refused the registration (or Explorer restarted and dropped it).
    bool is_appbar_registered() const {
        return appbar_registered_.load();
    }

    bool poll_taskbar_restarted() {
        return taskbar_restarted_.exchange(false);
    }

    void set_window_tool_style(int64_t godot_hwnd, bool tool_window) const {
        HWND target = reinterpret_cast<HWND>(static_cast<uintptr_t>(godot_hwnd));
        if (!target || !IsWindow(target)) {
            return;
        }
        const LONG_PTR before = GetWindowLongPtrW(target, GWL_EXSTYLE);
        LONG_PTR ex_style = before;
        if (tool_window) {
            ex_style = (ex_style | WS_EX_TOOLWINDOW) & ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
        } else {
            ex_style = (ex_style & ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW)) | WS_EX_APPWINDOW;
        }
        if (ex_style == before) {
            return;
        }
        // The taskbar only looks at this style when a window appears, so a visible window is hidden and shown again.
        const bool visible = IsWindowVisible(target) != 0;
        if (visible) ShowWindow(target, SW_HIDE);
        SetWindowLongPtrW(target, GWL_EXSTYLE, ex_style);
        SetWindowPos(target, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        if (visible) ShowWindow(target, SW_SHOWNOACTIVATE);
    }

    // Godot's own mouse passthrough flag does not reach windows of other programs, this style does.
    void set_click_through(int64_t godot_hwnd, bool enabled) const {
        HWND target = reinterpret_cast<HWND>(static_cast<uintptr_t>(godot_hwnd));
        if (!target || !IsWindow(target)) {
            return;
        }
        LONG_PTR ex_style = GetWindowLongPtrW(target, GWL_EXSTYLE);
        LONG_PTR next_style = enabled
            ? (ex_style | WS_EX_LAYERED | WS_EX_TRANSPARENT)
            : (ex_style & ~static_cast<LONG_PTR>(WS_EX_TRANSPARENT));
        if (next_style != ex_style) {
            SetWindowLongPtrW(target, GWL_EXSTYLE, next_style);
        }
    }

    // Godot cannot hide its own main window, so it is hidden here. Showing never takes the focus.
    void set_window_visible(int64_t godot_hwnd, bool shown) const {
        HWND target = reinterpret_cast<HWND>(static_cast<uintptr_t>(godot_hwnd));
        if (!target || !IsWindow(target)) {
            return;
        }
        ShowWindow(target, shown ? SW_SHOWNOACTIVATE : SW_HIDE);
    }

private:
    static RECT compute_edge_rect(const RECT &work, UINT u_edge, int32_t thickness) {
        RECT r = work;
        switch (u_edge) {
            case ABE_BOTTOM:
                r.top = std::max<LONG>(work.top, work.bottom - thickness);
                break;
            case ABE_TOP:
                r.bottom = std::min<LONG>(work.bottom, work.top + thickness);
                break;
            case ABE_LEFT:
                r.right = std::min<LONG>(work.right, work.left + thickness);
                break;
            case ABE_RIGHT:
                r.left = std::max<LONG>(work.left, work.right - thickness);
                break;
            default:
                break;
        }
        return r;
    }

    HWND ensure_callback_window() {
        if (callback_hwnd_ && IsWindow(callback_hwnd_)) {
            return callback_hwnd_;
        }
        HINSTANCE hinst = g_hmodule ? g_hmodule : GetModuleHandleW(nullptr);
        if (!g_wnd_class_atom) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(WNDCLASSEXW);
            wc.lpfnWndProc = &DesktopDockNative::wnd_proc;
            wc.hInstance = hinst;
            wc.lpszClassName = kCallbackWindowClass;
            g_wnd_class_atom = RegisterClassExW(&wc);
            if (!g_wnd_class_atom && GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
                g_wnd_class_atom = 1;
            }
        }
        callback_hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kCallbackWindowClass,
            L"GodotDesktopDockCallback",
            WS_POPUP,
            0, 0, 0, 0,
            nullptr,
            nullptr,
            hinst,
            this);
        return callback_hwnd_;
    }

    void destroy_callback_window() {
        if (callback_hwnd_) {
            HWND hwnd = callback_hwnd_;
            callback_hwnd_ = nullptr;
            if (IsWindow(hwnd)) {
                DestroyWindow(hwnd);
            } else {
                remove_appbar_for_hwnd(hwnd);
            }
        }
    }

    void handle_appbar_callback(WPARAM wparam) {
        if (!appbar_registered_.load() || !callback_hwnd_) {
            return;
        }
        if (wparam == ABN_POSCHANGED) {
            MonitorEntry mon = get_monitor_clamped(appbar_monitor_index_);
            RECT base = mon.rc_work;
            if (appbar_edge_ == ABE_BOTTOM || appbar_edge_ == ABE_TOP) {
                base.top = mon.rc_monitor.top;
                base.bottom = mon.rc_monitor.bottom;
            } else {
                base.left = mon.rc_monitor.left;
                base.right = mon.rc_monitor.right;
            }
            APPBARDATA abd{};
            abd.cbSize = sizeof(APPBARDATA);
            abd.hWnd = callback_hwnd_;
            abd.uEdge = appbar_edge_;
            abd.rc = compute_edge_rect(base, appbar_edge_, appbar_thickness_);
            SHAppBarMessage(ABM_QUERYPOS, &abd);
            switch (appbar_edge_) {
                case ABE_BOTTOM:
                    abd.rc.top = abd.rc.bottom - appbar_thickness_;
                    break;
                case ABE_TOP:
                    abd.rc.bottom = abd.rc.top + appbar_thickness_;
                    break;
                case ABE_LEFT:
                    abd.rc.right = abd.rc.left + appbar_thickness_;
                    break;
                case ABE_RIGHT:
                    abd.rc.left = abd.rc.right - appbar_thickness_;
                    break;
                default:
                    break;
            }
            SHAppBarMessage(ABM_SETPOS, &abd);
            last_appbar_rect_ = abd.rc;
        }
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        DesktopDockNative *self = nullptr;
        if (msg == WM_NCCREATE) {
            auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
            self = reinterpret_cast<DesktopDockNative *>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<DesktopDockNative *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }

        if (msg == WM_HOTKEY && wparam == kHotkeyId) {
            if (self) {
                self->hotkey_pressed_.store(true);
            }
            return 0;
        }
        // Explorer restarted: the new taskbar knows nothing of our reserved band. Forget it so the DesktopDock node asks again.
        static const UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
        if (taskbar_created != 0 && msg == taskbar_created) {
            if (self) {
                self->unregister_appbar();
                self->taskbar_restarted_.store(true);
            }
            return 0;
        }
        if (msg == kAppBarCallbackMsg) {
            if (self) {
                self->handle_appbar_callback(wparam);
            }
            return 0;
        }
        if (msg == WM_DESTROY) {
            if (self) {
                if (self->hotkey_registered_) {
                    UnregisterHotKey(hwnd, kHotkeyId);
                    self->hotkey_registered_ = false;
                }
                self->appbar_registered_.store(false);
                if (self->callback_hwnd_ == hwnd) {
                    self->callback_hwnd_ = nullptr;
                }
            }
            remove_appbar_for_hwnd(hwnd);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    GDExtensionObjectPtr owner_ = nullptr;
    HWND callback_hwnd_ = nullptr;
    std::atomic<bool> appbar_registered_{false};
    UINT appbar_edge_ = ABE_BOTTOM;
    int32_t appbar_thickness_ = 0;
    int64_t appbar_monitor_index_ = 0;
    RECT last_appbar_rect_{};

    bool hotkey_registered_ = false;
    std::atomic<bool> hotkey_pressed_{false};
    std::atomic<bool> taskbar_restarted_{false};
};

// Instance binding callbacks (minimal no-op since class lifecycle is via create/free_instance)
void *binding_create(void * /*p_token*/, void * /*p_instance*/) { return nullptr; }
void binding_free(void * /*p_token*/, void * /*p_instance*/, void * /*p_binding*/) {}
GDExtensionBool binding_reference(void * /*p_token*/, void * /*p_binding*/, GDExtensionBool /*p_reference*/) { return 1; }

const GDExtensionInstanceBindingCallbacks kBindingCallbacks = {
    &binding_create,
    &binding_free,
    &binding_reference,
};

GDExtensionObjectPtr class_create_instance(void * /*p_userdata*/, GDExtensionBool p_notify_postinitialize) {
    GDExtensionObjectPtr obj = g_api.construct_object3(&g_sn_parent_name);
    auto *inst = new DesktopDockNative(obj);
    g_api.object_set_instance(obj, &g_sn_class_name, inst);
    g_api.object_set_instance_binding(obj, g_library, inst, &kBindingCallbacks);
    if (p_notify_postinitialize && g_api.object_notification_bind) {
        GDExtensionInt what = 0; // Object::NOTIFICATION_POSTINITIALIZE
        GDExtensionBool reversed = 0;
        const GDExtensionConstTypePtr args[2] = {&what, &reversed};
        g_api.object_method_bind_ptrcall(g_api.object_notification_bind, obj, args, nullptr);
    }
    return obj;
}

void class_free_instance(void * /*p_userdata*/, GDExtensionClassInstancePtr p_instance) {
    delete static_cast<DesktopDockNative *>(p_instance);
}

// Variant extraction helpers
bool extract_int(GDExtensionConstVariantPtr v, int64_t &out, int32_t arg_idx, GDExtensionCallError *err) {
    GDExtensionVariantType t = g_api.variant_get_type(v);
    if (t == GDEXTENSION_VARIANT_TYPE_INT) {
        GDExtensionInt val = 0;
        g_api.int_from_variant(&val, const_cast<GDExtensionVariantPtr>(v));
        out = static_cast<int64_t>(val);
        return true;
    }
    if (t == GDEXTENSION_VARIANT_TYPE_FLOAT) {
        double val = 0.0;
        g_api.float_from_variant(&val, const_cast<GDExtensionVariantPtr>(v));
        out = static_cast<int64_t>(val);
        return true;
    }
    if (err) {
        err->error = GDEXTENSION_CALL_ERROR_INVALID_ARGUMENT;
        err->argument = arg_idx;
        err->expected = GDEXTENSION_VARIANT_TYPE_INT;
    }
    return false;
}

bool extract_bool(GDExtensionConstVariantPtr v, bool &out, int32_t arg_idx, GDExtensionCallError *err) {
    GDExtensionVariantType t = g_api.variant_get_type(v);
    if (t == GDEXTENSION_VARIANT_TYPE_BOOL) {
        GDExtensionBool val = 0;
        g_api.bool_from_variant(&val, const_cast<GDExtensionVariantPtr>(v));
        out = val != 0;
        return true;
    }
    if (t == GDEXTENSION_VARIANT_TYPE_INT) {
        GDExtensionInt val = 0;
        g_api.int_from_variant(&val, const_cast<GDExtensionVariantPtr>(v));
        out = val != 0;
        return true;
    }
    if (err) {
        err->error = GDEXTENSION_CALL_ERROR_INVALID_ARGUMENT;
        err->argument = arg_idx;
        err->expected = GDEXTENSION_VARIANT_TYPE_BOOL;
    }
    return false;
}

bool check_argc(GDExtensionInt got, GDExtensionInt expected, GDExtensionCallError *err) {
    if (got < expected) {
        if (err) {
            err->error = GDEXTENSION_CALL_ERROR_TOO_FEW_ARGUMENTS;
            err->argument = static_cast<int32_t>(expected);
        }
        return false;
    }
    if (got > expected) {
        if (err) {
            err->error = GDEXTENSION_CALL_ERROR_TOO_MANY_ARGUMENTS;
            err->argument = static_cast<int32_t>(expected);
        }
        return false;
    }
    return true;
}

// set_appbar_edge(edge: int, thickness_px: int, monitor_index: int) -> Rect2i
void call_set_appbar_edge(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                          GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 3, r_error)) return;
    int64_t edge = 0, thickness = 0, mon = 0;
    if (!extract_int(p_args[0], edge, 0, r_error) ||
        !extract_int(p_args[1], thickness, 1, r_error) ||
        !extract_int(p_args[2], mon, 2, r_error)) {
        return;
    }
    GDRect2i rect = static_cast<DesktopDockNative *>(p_instance)->set_appbar_edge(edge, thickness, mon);
    g_api.variant_from_rect2i(r_return, &rect);
}

void ptrcall_set_appbar_edge(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                             GDExtensionTypePtr r_ret) {
    int64_t edge = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t thickness = *static_cast<const GDExtensionInt *>(p_args[1]);
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[2]);
    GDRect2i rect = static_cast<DesktopDockNative *>(p_instance)->set_appbar_edge(edge, thickness, mon);
    *static_cast<GDRect2i *>(r_ret) = rect;
}

// unregister_appbar() -> void
void call_unregister_appbar(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *,
                            GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 0, r_error)) return;
    static_cast<DesktopDockNative *>(p_instance)->unregister_appbar();
    if (r_return) g_api.variant_new_nil(r_return);
}

void ptrcall_unregister_appbar(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *,
                               GDExtensionTypePtr) {
    static_cast<DesktopDockNative *>(p_instance)->unregister_appbar();
}

void call_unregister_hotkey(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *,
                            GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 0, r_error)) return;
    static_cast<DesktopDockNative *>(p_instance)->unregister_hotkey();
    if (r_return) g_api.variant_new_nil(r_return);
}

void ptrcall_unregister_hotkey(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *,
                               GDExtensionTypePtr) {
    static_cast<DesktopDockNative *>(p_instance)->unregister_hotkey();
}

// get_monitor_work_rect(monitor_index: int) -> Rect2i
void call_get_monitor_work_rect(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 1, r_error)) return;
    int64_t mon = 0;
    if (!extract_int(p_args[0], mon, 0, r_error)) return;
    GDRect2i rect = static_cast<DesktopDockNative *>(p_instance)->get_monitor_work_rect(mon);
    g_api.variant_from_rect2i(r_return, &rect);
}

void ptrcall_get_monitor_work_rect(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                   GDExtensionTypePtr r_ret) {
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[0]);
    *static_cast<GDRect2i *>(r_ret) = static_cast<DesktopDockNative *>(p_instance)->get_monitor_work_rect(mon);
}

// register_hotkey(modifiers: int, vk_code: int) -> bool
void call_register_hotkey(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                          GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t mods = 0, vk = 0;
    if (!extract_int(p_args[0], mods, 0, r_error) || !extract_int(p_args[1], vk, 1, r_error)) return;
    GDExtensionBool ok = static_cast<DesktopDockNative *>(p_instance)->register_hotkey(mods, vk) ? 1 : 0;
    g_api.variant_from_bool(r_return, &ok);
}

void ptrcall_register_hotkey(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                             GDExtensionTypePtr r_ret) {
    int64_t mods = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t vk = *static_cast<const GDExtensionInt *>(p_args[1]);
    *static_cast<GDExtensionBool *>(r_ret) = static_cast<DesktopDockNative *>(p_instance)->register_hotkey(mods, vk) ? 1 : 0;
}

// poll_hotkey_pressed() -> bool
void call_poll_hotkey_pressed(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *,
                              GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 0, r_error)) return;
    GDExtensionBool pressed = static_cast<DesktopDockNative *>(p_instance)->poll_hotkey_pressed() ? 1 : 0;
    g_api.variant_from_bool(r_return, &pressed);
}

void ptrcall_poll_hotkey_pressed(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *,
                                 GDExtensionTypePtr r_ret) {
    *static_cast<GDExtensionBool *>(r_ret) = static_cast<DesktopDockNative *>(p_instance)->poll_hotkey_pressed() ? 1 : 0;
}

// is_fullscreen_app_active(monitor_index: int, ignore_hwnd: int) -> bool
void call_is_fullscreen_app_active(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                   GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t mon = 0, ignore_hwnd = 0;
    if (!extract_int(p_args[0], mon, 0, r_error) || !extract_int(p_args[1], ignore_hwnd, 1, r_error)) return;
    GDExtensionBool active = static_cast<DesktopDockNative *>(p_instance)->is_fullscreen_app_active(mon, ignore_hwnd) ? 1 : 0;
    g_api.variant_from_bool(r_return, &active);
}

void ptrcall_is_fullscreen_app_active(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                      GDExtensionTypePtr r_ret) {
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t ignore_hwnd = *static_cast<const GDExtensionInt *>(p_args[1]);
    *static_cast<GDExtensionBool *>(r_ret) =
        static_cast<DesktopDockNative *>(p_instance)->is_fullscreen_app_active(mon, ignore_hwnd) ? 1 : 0;
}

// is_appbar_registered() -> bool
void call_is_appbar_registered(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *,
                              GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 0, r_error)) return;
    GDExtensionBool v = static_cast<DesktopDockNative *>(p_instance)->is_appbar_registered() ? 1 : 0;
    g_api.variant_from_bool(r_return, &v);
}

void ptrcall_is_appbar_registered(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *,
                                 GDExtensionTypePtr r_ret) {
    *static_cast<GDExtensionBool *>(r_ret) = static_cast<DesktopDockNative *>(p_instance)->is_appbar_registered() ? 1 : 0;
}

// poll_taskbar_restarted() -> bool
void call_poll_taskbar_restarted(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *,
                              GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 0, r_error)) return;
    GDExtensionBool v = static_cast<DesktopDockNative *>(p_instance)->poll_taskbar_restarted() ? 1 : 0;
    g_api.variant_from_bool(r_return, &v);
}

void ptrcall_poll_taskbar_restarted(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *,
                                 GDExtensionTypePtr r_ret) {
    *static_cast<GDExtensionBool *>(r_ret) = static_cast<DesktopDockNative *>(p_instance)->poll_taskbar_restarted() ? 1 : 0;
}

// get_fullscreen_window(monitor_index: int, ignore_hwnd: int) -> int
void call_get_fullscreen_window(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                   GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t mon = 0, ignore_hwnd = 0;
    if (!extract_int(p_args[0], mon, 0, r_error) || !extract_int(p_args[1], ignore_hwnd, 1, r_error)) return;
    GDExtensionInt active = static_cast<DesktopDockNative *>(p_instance)->get_fullscreen_window(mon, ignore_hwnd);
    g_api.variant_from_int(r_return, &active);
}

void ptrcall_get_fullscreen_window(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                      GDExtensionTypePtr r_ret) {
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t ignore_hwnd = *static_cast<const GDExtensionInt *>(p_args[1]);
    *static_cast<GDExtensionInt *>(r_ret) =
        static_cast<DesktopDockNative *>(p_instance)->get_fullscreen_window(mon, ignore_hwnd);
}

// window_covers_monitor(window: int, monitor_index: int) -> bool
void call_window_covers_monitor(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                   GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t mon = 0, ignore_hwnd = 0;
    if (!extract_int(p_args[0], mon, 0, r_error) || !extract_int(p_args[1], ignore_hwnd, 1, r_error)) return;
    GDExtensionBool active = static_cast<DesktopDockNative *>(p_instance)->window_covers_monitor(mon, ignore_hwnd) ? 1 : 0;
    g_api.variant_from_bool(r_return, &active);
}

void ptrcall_window_covers_monitor(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                      GDExtensionTypePtr r_ret) {
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t ignore_hwnd = *static_cast<const GDExtensionInt *>(p_args[1]);
    *static_cast<GDExtensionBool *>(r_ret) =
        static_cast<DesktopDockNative *>(p_instance)->window_covers_monitor(mon, ignore_hwnd) ? 1 : 0;
}

// foreground_app_on_monitor(monitor_index: int, ignore_hwnd: int) -> bool
void call_foreground_app_on_monitor(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                   GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t mon = 0, ignore_hwnd = 0;
    if (!extract_int(p_args[0], mon, 0, r_error) || !extract_int(p_args[1], ignore_hwnd, 1, r_error)) return;
    GDExtensionBool active = static_cast<DesktopDockNative *>(p_instance)->foreground_app_on_monitor(mon, ignore_hwnd) ? 1 : 0;
    g_api.variant_from_bool(r_return, &active);
}

void ptrcall_foreground_app_on_monitor(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                      GDExtensionTypePtr r_ret) {
    int64_t mon = *static_cast<const GDExtensionInt *>(p_args[0]);
    int64_t ignore_hwnd = *static_cast<const GDExtensionInt *>(p_args[1]);
    *static_cast<GDExtensionBool *>(r_ret) =
        static_cast<DesktopDockNative *>(p_instance)->foreground_app_on_monitor(mon, ignore_hwnd) ? 1 : 0;
}

// set_window_tool_style(godot_hwnd: int, tool_window: bool) -> void
void call_set_window_tool_style(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                                GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t hwnd = 0;
    bool tool_window = false;
    if (!extract_int(p_args[0], hwnd, 0, r_error) || !extract_bool(p_args[1], tool_window, 1, r_error)) return;
    static_cast<DesktopDockNative *>(p_instance)->set_window_tool_style(hwnd, tool_window);
    if (r_return) g_api.variant_new_nil(r_return);
}

void ptrcall_set_window_tool_style(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                   GDExtensionTypePtr) {
    int64_t hwnd = *static_cast<const GDExtensionInt *>(p_args[0]);
    bool tool_window = (*static_cast<const GDExtensionBool *>(p_args[1])) != 0;
    static_cast<DesktopDockNative *>(p_instance)->set_window_tool_style(hwnd, tool_window);
}

// set_click_through(godot_hwnd: int, enabled: bool) -> void
void call_set_click_through(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                            GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t hwnd = 0;
    bool enabled = false;
    if (!extract_int(p_args[0], hwnd, 0, r_error) || !extract_bool(p_args[1], enabled, 1, r_error)) return;
    static_cast<DesktopDockNative *>(p_instance)->set_click_through(hwnd, enabled);
    if (r_return) g_api.variant_new_nil(r_return);
}

void ptrcall_set_click_through(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                               GDExtensionTypePtr) {
    int64_t hwnd = *static_cast<const GDExtensionInt *>(p_args[0]);
    bool enabled = (*static_cast<const GDExtensionBool *>(p_args[1])) != 0;
    static_cast<DesktopDockNative *>(p_instance)->set_click_through(hwnd, enabled);
}

// set_window_visible(godot_hwnd: int, shown: bool) -> void
void call_set_window_visible(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstVariantPtr *p_args,
                             GDExtensionInt p_argument_count, GDExtensionVariantPtr r_return, GDExtensionCallError *r_error) {
    if (r_error) r_error->error = GDEXTENSION_CALL_OK;
    if (!p_instance) {
        if (r_error) r_error->error = GDEXTENSION_CALL_ERROR_INSTANCE_IS_NULL;
        return;
    }
    if (!check_argc(p_argument_count, 2, r_error)) return;
    int64_t hwnd = 0;
    bool shown = false;
    if (!extract_int(p_args[0], hwnd, 0, r_error) || !extract_bool(p_args[1], shown, 1, r_error)) return;
    static_cast<DesktopDockNative *>(p_instance)->set_window_visible(hwnd, shown);
    if (r_return) g_api.variant_new_nil(r_return);
}

void ptrcall_set_window_visible(void *, GDExtensionClassInstancePtr p_instance, const GDExtensionConstTypePtr *p_args,
                                GDExtensionTypePtr) {
    int64_t hwnd = *static_cast<const GDExtensionInt *>(p_args[0]);
    bool shown = (*static_cast<const GDExtensionBool *>(p_args[1])) != 0;
    static_cast<DesktopDockNative *>(p_instance)->set_window_visible(hwnd, shown);
}

struct ArgDesc {
    const char *name;
    GDExtensionVariantType type;
};

void bind_method(const char *method_name,
                 GDExtensionClassMethodCall call_fn,
                 GDExtensionClassMethodPtrCall ptrcall_fn,
                 GDExtensionVariantType ret_type,
                 bool has_ret,
                 const std::vector<ArgDesc> &args) {
    GDStringName sn_method{};
    g_api.string_name_new(&sn_method, method_name);

    GDStringName sn_empty_class{};
    g_api.string_name_new(&sn_empty_class, "");
    GDString s_empty_hint{};
    g_api.string_new(&s_empty_hint, "");

    GDStringName sn_ret_name{};
    g_api.string_name_new(&sn_ret_name, "");

    GDExtensionPropertyInfo ret_info{};
    ret_info.type = ret_type;
    ret_info.name = &sn_ret_name;
    ret_info.class_name = &sn_empty_class;
    ret_info.hint = 0;
    ret_info.hint_string = &s_empty_hint;
    ret_info.usage = 6;

    std::vector<GDStringName> arg_names(args.size());
    std::vector<GDExtensionPropertyInfo> arg_infos(args.size());
    std::vector<GDExtensionClassMethodArgumentMetadata> arg_meta(args.size(), GDEXTENSION_METHOD_ARGUMENT_METADATA_NONE);

    for (size_t i = 0; i < args.size(); ++i) {
        g_api.string_name_new(&arg_names[i], args[i].name);
        arg_infos[i].type = args[i].type;
        arg_infos[i].name = &arg_names[i];
        arg_infos[i].class_name = &sn_empty_class;
        arg_infos[i].hint = 0;
        arg_infos[i].hint_string = &s_empty_hint;
        arg_infos[i].usage = 6;
    }

    GDExtensionClassMethodInfo mi{};
    mi.name = &sn_method;
    mi.method_userdata = nullptr;
    mi.call_func = call_fn;
    mi.ptrcall_func = ptrcall_fn;
    mi.method_flags = GDEXTENSION_METHOD_FLAGS_DEFAULT;
    mi.has_return_value = has_ret ? 1 : 0;
    mi.return_value_info = has_ret ? &ret_info : nullptr;
    mi.return_value_metadata = GDEXTENSION_METHOD_ARGUMENT_METADATA_NONE;
    mi.argument_count = static_cast<uint32_t>(args.size());
    mi.arguments_info = args.empty() ? nullptr : arg_infos.data();
    mi.arguments_metadata = args.empty() ? nullptr : arg_meta.data();
    mi.default_argument_count = 0;
    mi.default_arguments = nullptr;

    g_api.register_method(g_library, &g_sn_class_name, &mi);

    for (auto &an : arg_names) {
        g_api.destroy_string_name(&an);
    }
    g_api.destroy_string_name(&sn_ret_name);
    g_api.destroy_string(&s_empty_hint);
    g_api.destroy_string_name(&sn_empty_class);
    g_api.destroy_string_name(&sn_method);
}

void initialize_module(void * /*p_userdata*/, GDExtensionInitializationLevel p_level) {
    if (p_level != GDEXTENSION_INITIALIZATION_SCENE) {
        return;
    }

    g_api.string_name_new(&g_sn_class_name, "DesktopDockNative");
    g_api.string_name_new(&g_sn_parent_name, "RefCounted");

    GDStringName sn_object{}, sn_notif{};
    g_api.string_name_new(&sn_object, "Object");
    g_api.string_name_new(&sn_notif, "notification");
    g_api.object_notification_bind = g_api.get_method_bind(&sn_object, &sn_notif, 4023243586);
    g_api.destroy_string_name(&sn_notif);
    g_api.destroy_string_name(&sn_object);

    GDExtensionClassCreationInfo6 info{};
    info.is_virtual = 0;
    info.is_abstract = 0;
    info.is_exposed = 1;
    info.is_runtime = 0;
    info.create_instance_func = &class_create_instance;
    info.free_instance_func = &class_free_instance;

    g_api.register_class6(g_library, &g_sn_class_name, &g_sn_parent_name, &info);
    g_class_registered = true;

    bind_method("set_appbar_edge",
                &call_set_appbar_edge,
                &ptrcall_set_appbar_edge,
                GDEXTENSION_VARIANT_TYPE_RECT2I,
                true,
                {{"edge", GDEXTENSION_VARIANT_TYPE_INT},
                 {"thickness_px", GDEXTENSION_VARIANT_TYPE_INT},
                 {"monitor_index", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("unregister_appbar",
                &call_unregister_appbar,
                &ptrcall_unregister_appbar,
                GDEXTENSION_VARIANT_TYPE_NIL,
                false,
                {});

    bind_method("get_monitor_work_rect",
                &call_get_monitor_work_rect,
                &ptrcall_get_monitor_work_rect,
                GDEXTENSION_VARIANT_TYPE_RECT2I,
                true,
                {{"monitor_index", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("register_hotkey",
                &call_register_hotkey,
                &ptrcall_register_hotkey,
                GDEXTENSION_VARIANT_TYPE_BOOL,
                true,
                {{"modifiers", GDEXTENSION_VARIANT_TYPE_INT},
                 {"vk_code", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("unregister_hotkey", &call_unregister_hotkey, &ptrcall_unregister_hotkey,
                GDEXTENSION_VARIANT_TYPE_NIL, false, {});

    bind_method("poll_hotkey_pressed",
                &call_poll_hotkey_pressed,
                &ptrcall_poll_hotkey_pressed,
                GDEXTENSION_VARIANT_TYPE_BOOL,
                true,
                {});

    bind_method("is_fullscreen_app_active",
                &call_is_fullscreen_app_active,
                &ptrcall_is_fullscreen_app_active,
                GDEXTENSION_VARIANT_TYPE_BOOL,
                true,
                {{"monitor_index", GDEXTENSION_VARIANT_TYPE_INT},
                 {"ignore_hwnd", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("set_window_tool_style",
                &call_set_window_tool_style,
                &ptrcall_set_window_tool_style,
                GDEXTENSION_VARIANT_TYPE_NIL,
                false,
                {{"godot_hwnd", GDEXTENSION_VARIANT_TYPE_INT},
                 {"tool_window", GDEXTENSION_VARIANT_TYPE_BOOL}});

    bind_method("set_click_through",
                &call_set_click_through,
                &ptrcall_set_click_through,
                GDEXTENSION_VARIANT_TYPE_NIL,
                false,
                {{"godot_hwnd", GDEXTENSION_VARIANT_TYPE_INT},
                 {"enabled", GDEXTENSION_VARIANT_TYPE_BOOL}});

    bind_method("set_window_visible",
                &call_set_window_visible,
                &ptrcall_set_window_visible,
                GDEXTENSION_VARIANT_TYPE_NIL,
                false,
                {{"godot_hwnd", GDEXTENSION_VARIANT_TYPE_INT},
                 {"shown", GDEXTENSION_VARIANT_TYPE_BOOL}});

    bind_method("is_appbar_registered", &call_is_appbar_registered, &ptrcall_is_appbar_registered,
                GDEXTENSION_VARIANT_TYPE_BOOL, true, {});

    bind_method("poll_taskbar_restarted", &call_poll_taskbar_restarted, &ptrcall_poll_taskbar_restarted,
                GDEXTENSION_VARIANT_TYPE_BOOL, true, {});

    bind_method("get_fullscreen_window", &call_get_fullscreen_window, &ptrcall_get_fullscreen_window,
                GDEXTENSION_VARIANT_TYPE_INT, true,
                {{"monitor_index", GDEXTENSION_VARIANT_TYPE_INT}, {"ignore_hwnd", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("window_covers_monitor", &call_window_covers_monitor, &ptrcall_window_covers_monitor,
                GDEXTENSION_VARIANT_TYPE_BOOL, true,
                {{"window", GDEXTENSION_VARIANT_TYPE_INT}, {"monitor_index", GDEXTENSION_VARIANT_TYPE_INT}});

    bind_method("foreground_app_on_monitor", &call_foreground_app_on_monitor, &ptrcall_foreground_app_on_monitor,
                GDEXTENSION_VARIANT_TYPE_BOOL, true,
                {{"monitor_index", GDEXTENSION_VARIANT_TYPE_INT}, {"ignore_hwnd", GDEXTENSION_VARIANT_TYPE_INT}});
}

void deinitialize_module(void * /*p_userdata*/, GDExtensionInitializationLevel p_level) {
    if (p_level != GDEXTENSION_INITIALIZATION_SCENE) {
        return;
    }
    cleanup_all_appbars();
    if (g_class_registered && g_api.unregister_class) {
        g_api.unregister_class(g_library, &g_sn_class_name);
        g_class_registered = false;
    }
    if (g_api.destroy_string_name) {
        g_api.destroy_string_name(&g_sn_class_name);
        g_api.destroy_string_name(&g_sn_parent_name);
    }
}

template <typename Fn>
Fn load_proc(GDExtensionInterfaceGetProcAddress get_proc, const char *name) {
    return reinterpret_cast<Fn>(reinterpret_cast<void *>(get_proc(name)));
}

} // namespace

extern "C" {

__declspec(dllexport) GDExtensionBool godot_desktop_dock_init(
    GDExtensionInterfaceGetProcAddress p_get_proc_address,
    GDExtensionClassLibraryPtr p_library,
    GDExtensionInitialization *r_initialization) {
    if (!p_get_proc_address || !p_library || !r_initialization) {
        return 0;
    }

    g_library = p_library;

    g_api.string_name_new = load_proc<GDExtensionInterfaceStringNameNewWithUtf8Chars>(p_get_proc_address, "string_name_new_with_utf8_chars");
    g_api.string_new = load_proc<GDExtensionInterfaceStringNewWithUtf8Chars>(p_get_proc_address, "string_new_with_utf8_chars");
    g_api.variant_get_ptr_destructor = load_proc<GDExtensionInterfaceVariantGetPtrDestructor>(p_get_proc_address, "variant_get_ptr_destructor");
    g_api.variant_get_type = load_proc<GDExtensionInterfaceVariantGetType>(p_get_proc_address, "variant_get_type");
    g_api.variant_new_nil = load_proc<GDExtensionInterfaceVariantNewNil>(p_get_proc_address, "variant_new_nil");
    g_api.get_variant_from_type = load_proc<GDExtensionInterfaceGetVariantFromTypeConstructor>(p_get_proc_address, "get_variant_from_type_constructor");
    g_api.get_type_from_variant = load_proc<GDExtensionInterfaceGetVariantToTypeConstructor>(p_get_proc_address, "get_variant_to_type_constructor");

    g_api.register_class6 = load_proc<GDExtensionInterfaceClassdbRegisterExtensionClass6>(p_get_proc_address, "classdb_register_extension_class6");
    g_api.unregister_class = load_proc<GDExtensionInterfaceClassdbUnregisterExtensionClass>(p_get_proc_address, "classdb_unregister_extension_class");
    g_api.register_method = load_proc<GDExtensionInterfaceClassdbRegisterExtensionClassMethod>(p_get_proc_address, "classdb_register_extension_class_method");
    g_api.construct_object3 = load_proc<GDExtensionInterfaceClassdbConstructObject3>(p_get_proc_address, "classdb_construct_object3");
    g_api.get_method_bind = load_proc<GDExtensionInterfaceClassdbGetMethodBind>(p_get_proc_address, "classdb_get_method_bind");
    g_api.object_set_instance = load_proc<GDExtensionInterfaceObjectSetInstance>(p_get_proc_address, "object_set_instance");
    g_api.object_set_instance_binding = load_proc<GDExtensionInterfaceObjectSetInstanceBinding>(p_get_proc_address, "object_set_instance_binding");
    g_api.object_method_bind_ptrcall = load_proc<GDExtensionInterfaceObjectMethodBindPtrcall>(p_get_proc_address, "object_method_bind_ptrcall");
    g_api.print_error = load_proc<GDExtensionInterfacePrintError>(p_get_proc_address, "print_error");

    if (!g_api.string_name_new || !g_api.string_new || !g_api.variant_get_ptr_destructor ||
        !g_api.register_class6 || !g_api.register_method || !g_api.construct_object3 ||
        !g_api.object_set_instance || !g_api.object_set_instance_binding) {
        return 0;
    }

    g_api.destroy_string_name = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_STRING_NAME);
    g_api.destroy_string = g_api.variant_get_ptr_destructor(GDEXTENSION_VARIANT_TYPE_STRING);

    g_api.variant_from_bool = g_api.get_variant_from_type(GDEXTENSION_VARIANT_TYPE_BOOL);
    g_api.variant_from_int = g_api.get_variant_from_type(GDEXTENSION_VARIANT_TYPE_INT);
    g_api.variant_from_rect2i = g_api.get_variant_from_type(GDEXTENSION_VARIANT_TYPE_RECT2I);

    g_api.bool_from_variant = g_api.get_type_from_variant(GDEXTENSION_VARIANT_TYPE_BOOL);
    g_api.int_from_variant = g_api.get_type_from_variant(GDEXTENSION_VARIANT_TYPE_INT);
    g_api.float_from_variant = g_api.get_type_from_variant(GDEXTENSION_VARIANT_TYPE_FLOAT);

    r_initialization->minimum_initialization_level = GDEXTENSION_INITIALIZATION_SCENE;
    r_initialization->userdata = nullptr;
    r_initialization->initialize = &initialize_module;
    r_initialization->deinitialize = &deinitialize_module;

    return 1;
}

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID /*lpvReserved*/) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_hmodule = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
    } else if (fdwReason == DLL_PROCESS_DETACH) {
        cleanup_all_appbars();
    }
    return TRUE;
}

} // extern "C"
