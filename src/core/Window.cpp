#include "core/Window.hpp"

// Windows 10 or later, whatever the compiler assumes.
#undef WINVER
#undef _WIN32_WINNT
#define WINVER 0x0A00
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>

#include <GL/glew.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace gravity {
namespace {

constexpr LONG_PTR kFrame = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
constexpr wchar_t kProperty[] = L"GravityWindow";
constexpr UINT_PTR kTimer = 0x6771;

bool within(const glm::vec4& r, float x, float y) { return x >= r.x && y >= r.y && x < r.z && y < r.w; }

RECT workArea(HWND window) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
    // A taskbar that hides itself only comes back if one row of pixels stays free for it.
    for (const UINT edge : {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM}) {
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        bar.uEdge = edge;
        bar.rc = info.rcMonitor;
        if (!SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar)) continue;
        if (edge == ABE_LEFT) ++info.rcWork.left;
        if (edge == ABE_TOP) ++info.rcWork.top;
        if (edge == ABE_RIGHT) --info.rcWork.right;
        if (edge == ABE_BOTTOM) --info.rcWork.bottom;
    }
    return info.rcWork;
}

}

struct Window::Native {
    Window& owner;
    HWND window = nullptr;
    WNDPROC next = nullptr;  // GLFW's
    WINDOWPLACEMENT before{};  // it filled the screen
    bool fullscreen = false, polling = false, dragging = false, drawing = false, captionPressed = false, overMaximize = false;

    // GLFW thinks that the window has no frame, so its sizes stay right. Windows thinks that it has one,
    // so it snaps, animates and casts a shadow. WM_NCCALCSIZE below makes that frame nothing.
    void attach() {
        SetPropW(window, kProperty, this);
        next = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&handle)));
        setFrame(true);
        const MARGINS shadow{0, 0, 0, 1};
        DwmExtendFrameIntoClientArea(window, &shadow);
    }
    void detach() {
        SetWindowLongPtrW(window, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(next));
        RemovePropW(window, kProperty);
    }
    void setFrame(bool on) {
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_STYLE);
        SetWindowLongPtrW(window, GWL_STYLE, on ? (style & ~static_cast<LONG_PTR>(WS_POPUP)) | kFrame : (style & ~kFrame) | static_cast<LONG_PTR>(WS_POPUP));
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }

    LRESULT hitTest(LPARAM where) const {
        if (fullscreen) return HTCLIENT;
        POINT p{GET_X_LPARAM(where), GET_Y_LPARAM(where)};
        ScreenToClient(window, &p);  // a maximized window reaches a little beyond the screen, its content does not
        RECT r;
        GetClientRect(window, &r);
        const int x = p.x, y = p.y, width = r.right, height = r.bottom;
        const int edge = MulDiv(6, static_cast<int>(GetDpiForWindow(window)), 96), corner = 2 * edge;
        if (!IsZoomed(window)) {
            const bool top = y < edge, bottom = y >= height - edge, left = x < edge, right = x >= width - edge;
            if ((top && x < corner) || (left && y < corner)) return HTTOPLEFT;
            if ((top && x >= width - corner) || (right && y < corner)) return HTTOPRIGHT;
            if ((bottom && x < corner) || (left && y >= height - corner)) return HTBOTTOMLEFT;
            if ((bottom && x >= width - corner) || (right && y >= height - corner)) return HTBOTTOMRIGHT;
            if (top) return HTTOP;
            if (bottom) return HTBOTTOM;
            if (left) return HTLEFT;
            if (right) return HTRIGHT;
        }
        const Caption& c = owner.caption_;
        const float fx = static_cast<float>(x), fy = static_cast<float>(y);
        if (within(c.maximize, fx, fy)) return HTMAXBUTTON;
        if (fy >= c.height || std::any_of(c.controls.begin(), c.controls.end(), [&](const glm::vec4& r) { return within(r, fx, fy); })) return HTCLIENT;
        return HTCAPTION;
    }

    void draw() {
        if (!polling || !dragging || drawing || !owner.whileDragged) return;
        drawing = true;
        owner.whileDragged();
        drawing = false;
    }

    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM w, LPARAM l) {
        Native& self = *static_cast<Native*>(GetPropW(window, kProperty));
        const auto pass = [&](UINT as, WPARAM keys) {  // the maximize button is ours to draw, so its events have to reach the program
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(window, &p);
            CallWindowProcW(self.next, window, as, keys, MAKELPARAM(p.x, p.y));
        };
        switch (message) {
            case WM_NCCALCSIZE:
                if (!w) break;
                if (IsZoomed(window) && !self.fullscreen) reinterpret_cast<NCCALCSIZE_PARAMS*>(l)->rgrc[0] = workArea(window);
                return 0;
            case WM_NCHITTEST: return self.hitTest(l);
            case WM_NCMOUSEMOVE:
                self.overMaximize = w == HTMAXBUTTON;
                if (!self.overMaximize) break;
                {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0};
                    TrackMouseEvent(&track);
                }
                pass(WM_MOUSEMOVE, 0);
                break;  // Windows shows the snap layouts from here
            case WM_NCMOUSELEAVE:
                if (self.overMaximize) CallWindowProcW(self.next, window, WM_MOUSELEAVE, 0, 0);
                self.overMaximize = false;
                break;
            case WM_MOUSELEAVE:
                if (self.overMaximize) return 0;  // only to that button
                break;
            case WM_MOUSEMOVE: self.overMaximize = false; break;
            case WM_NCLBUTTONDOWN:
            case WM_NCLBUTTONDBLCLK:
                self.captionPressed = true;
                if (w != HTMAXBUTTON) break;
                pass(WM_LBUTTONDOWN, MK_LBUTTON);
                return 0;
            case WM_NCLBUTTONUP:
                if (w != HTMAXBUTTON) break;
                pass(WM_LBUTTONUP, 0);
                return 0;
            case WM_ENTERSIZEMOVE:
                self.dragging = true;
                SetTimer(window, kTimer, USER_TIMER_MINIMUM, nullptr);
                break;
            case WM_EXITSIZEMOVE:
                self.dragging = false;
                KillTimer(window, kTimer);
                break;
            case WM_TIMER:
                if (w != kTimer) break;
                self.draw();
                return 0;
            case WM_SIZE: {
                const LRESULT result = CallWindowProcW(self.next, window, message, w, l);
                self.draw();  // at the new size, before Windows shows it
                return result;
            }
            default: break;
        }
        return CallWindowProcW(self.next, window, message, w, l);
    }
};

bool SystemShowsAnimations() {
    BOOL on = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return on != FALSE;
}

Window::Window(int width, int height, const char* title) {
    glfwSetErrorCallback([](int code, const char* text) {
        std::fprintf(stderr, "GLFW error %d: %s\n", code, text);
    });
    if (!glfwInit()) throw std::runtime_error("Failed to initialize GLFW");

    // The destructor does not run if this constructor throws, so each failure terminates GLFW here.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);

    int x = 0, y = 0, workWidth = 0, workHeight = 0;
    if (GLFWmonitor* monitor = glfwGetPrimaryMonitor()) glfwGetMonitorWorkarea(monitor, &x, &y, &workWidth, &workHeight);
    if (workWidth > 0 && workHeight > 0) {
        width = std::min(width, workWidth);
        height = std::min(height, workHeight);
        glfwWindowHint(GLFW_POSITION_X, x + (workWidth - width) / 2);
        glfwWindowHint(GLFW_POSITION_Y, y + (workHeight - height) / 2);
    }
    window_ = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (!window_) {
        glfwTerminate();
        throw std::runtime_error("Failed to create an OpenGL 3.3 Core window");
    }
    glfwMakeContextCurrent(window_);

    glewExperimental = GL_TRUE;
    if (glewInit() != GLEW_OK) {
        glfwDestroyWindow(window_);
        glfwTerminate();
        throw std::runtime_error("Failed to initialize GLEW");
    }
    glGetError();  // glewInit can leave a harmless GL_INVALID_ENUM on core profiles
    native_ = new Native{*this, glfwGetWin32Window(window_)};
    native_->attach();

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    int fbWidth = 0, fbHeight = 0;
    glfwGetFramebufferSize(window_, &fbWidth, &fbHeight);
    glViewport(0, 0, fbWidth, fbHeight);
    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow*, int w, int h) { glViewport(0, 0, w, h); });
    glClearColor(0.02f, 0.027f, 0.05f, 1.0f);  // dark from the first moment
    glClear(GL_COLOR_BUFFER_BIT);
    swapBuffers();

    setVSync(true);
    std::printf("OpenGL %s\n", reinterpret_cast<const char*>(glGetString(GL_VERSION)));
}

Window::~Window() {
    native_->detach();
    delete native_;
    glfwDestroyWindow(window_);
    glfwTerminate();
}

bool Window::shouldClose() const { return glfwWindowShouldClose(window_); }
void Window::cancelClose() { glfwSetWindowShouldClose(window_, GLFW_FALSE); }
void Window::requestClose() { glfwSetWindowShouldClose(window_, GLFW_TRUE); }
void Window::pollEvents() {
    native_->polling = true;
    glfwPollEvents();
    native_->polling = false;
}
void Window::swapBuffers() { glfwSwapBuffers(window_); }
void Window::setVSync(bool enabled) { glfwSwapInterval(enabled ? 1 : 0); }
// Through the system menu's commands, so that Windows animates them.
void Window::minimize() { PostMessageW(native_->window, WM_SYSCOMMAND, SC_MINIMIZE, 0); }
void Window::toggleMaximized() { PostMessageW(native_->window, WM_SYSCOMMAND, maximized() ? SC_RESTORE : SC_MAXIMIZE, 0); }
bool Window::maximized() const { return IsZoomed(native_->window) != 0; }
bool Window::captionPressed() { return std::exchange(native_->captionPressed, false); }

void Window::setFullscreen(bool on) {
    if (native_->fullscreen == on) return;
    const HWND window = native_->window;
    if (on) {
        native_->before.length = sizeof(WINDOWPLACEMENT);
        GetWindowPlacement(window, &native_->before);
        if (!IsWindowVisible(window)) native_->before.showCmd = SW_HIDE;
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info);
        native_->fullscreen = true;
        native_->setFrame(false);
        const RECT& r = info.rcMonitor;
        SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
    } else {
        native_->fullscreen = false;
        native_->setFrame(true);
        SetWindowPlacement(window, &native_->before);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    }
}

glm::ivec2 Window::framebufferSize() const {
    glm::ivec2 size{0, 0};
    glfwGetFramebufferSize(window_, &size.x, &size.y);
    return size;
}

}
