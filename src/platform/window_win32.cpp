#include "platform/window_win32.h"
#include "platform/gl_loader.h"
#include <GL/wglext.h>
#include <cstdio>

// WGL extension entry points (resolved via a throwaway dummy context).
static PFNWGLCHOOSEPIXELFORMATARBPROC    wglChoosePixelFormatARB    = nullptr;
static PFNWGLCREATECONTEXTATTRIBSARBPROC wglCreateContextAttribsARB = nullptr;
static PFNWGLSWAPINTERVALEXTPROC         wglSwapIntervalEXT         = nullptr;

static const char* kClassName = "SpaceEngineWindowClass";

// A modern WGL pixel format and context require functions that themselves need
// a current GL context to resolve. The standard workaround: spin up a hidden
// dummy window + legacy context, fetch the ARB entry points, then tear it down.
static bool bootstrapWGL(HINSTANCE inst){
    WNDCLASSA wc = {};
    wc.lpfnWndProc   = DefWindowProcA;
    wc.hInstance     = inst;
    wc.lpszClassName = "SEDummyWGL";
    if(!RegisterClassA(&wc)) return false;

    HWND dummy = CreateWindowExA(0, wc.lpszClassName, "dummy", 0,
                                 CW_USEDEFAULT, CW_USEDEFAULT, 1, 1,
                                 nullptr, nullptr, inst, nullptr);
    if(!dummy) return false;
    HDC dc = GetDC(dummy);

    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize        = sizeof(pfd);
    pfd.nVersion     = 1;
    pfd.dwFlags      = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType   = PFD_TYPE_RGBA;
    pfd.cColorBits   = 32;
    pfd.cDepthBits   = 24;
    pfd.cStencilBits = 8;
    pfd.iLayerType   = PFD_MAIN_PLANE;
    int pf = ChoosePixelFormat(dc, &pfd);
    SetPixelFormat(dc, pf, &pfd);

    HGLRC rc = wglCreateContext(dc);
    wglMakeCurrent(dc, rc);

    // Same sentinel handling as gl_loader: some drivers return 1/2/3/-1 (not
    // just null) for unsupported entry points, and those would pass a plain
    // null check only to crash when called.
    auto getWGL = [](const char* name) -> void* {
        void* p = (void*)wglGetProcAddress(name);
        intptr_t ip = (intptr_t)p;
        return (ip == 0 || ip == 1 || ip == 2 || ip == 3 || ip == -1) ? nullptr : p;
    };
    wglChoosePixelFormatARB    = (PFNWGLCHOOSEPIXELFORMATARBPROC)   getWGL("wglChoosePixelFormatARB");
    wglCreateContextAttribsARB = (PFNWGLCREATECONTEXTATTRIBSARBPROC)getWGL("wglCreateContextAttribsARB");
    wglSwapIntervalEXT         = (PFNWGLSWAPINTERVALEXTPROC)        getWGL("wglSwapIntervalEXT");

    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(rc);
    ReleaseDC(dummy, dc);
    DestroyWindow(dummy);
    UnregisterClassA("SEDummyWGL", inst);

    return wglChoosePixelFormatARB && wglCreateContextAttribsARB;
}

LRESULT CALLBACK Window::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp){
    Window* self = (Window*)GetWindowLongPtrA(hwnd, GWLP_USERDATA);
    switch(msg){
        case WM_CLOSE:
            if(self) self->closed_ = true;
            return 0;
        case WM_DESTROY:
            return 0;
        case WM_SIZE:
            if(self){
                self->width_ = LOWORD(lp); self->height_ = HIWORD(lp);
                self->updateCursorClip();   // keep the clip rect tracking the client area
            }
            return 0;
        case WM_MOVE:
            if(self) self->updateCursorClip();
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
            if(self && wp < 256){
                if(!((lp >> 30) & 1)) self->input.pressed[wp] = true;  // ignore auto-repeat
                self->input.keys[wp] = true;
            }
            // SYS keys must reach DefWindowProc or Alt+F4 / Alt+Space stop working.
            if(msg == WM_SYSKEYDOWN) break;
            return 0;
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if(self && wp < 256) self->input.keys[wp] = false;
            if(msg == WM_SYSKEYUP) break;
            return 0;
        case WM_MOUSEWHEEL:
            if(self) self->input.wheel += (double)GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
            return 0;
        case WM_LBUTTONDOWN: if(self){ self->input.keys[VK_LBUTTON]=true; self->input.pressed[VK_LBUTTON]=true; } return 0;
        case WM_LBUTTONUP:   if(self) self->input.keys[VK_LBUTTON] = false; return 0;
        case WM_RBUTTONDOWN: if(self){ self->input.keys[VK_RBUTTON]=true; self->input.pressed[VK_RBUTTON]=true; } return 0;
        case WM_RBUTTONUP:   if(self) self->input.keys[VK_RBUTTON] = false; return 0;
        case WM_SETFOCUS:
            if(self && self->captured_){
                self->setCursorHidden(true);
                self->recenterCursor();
                self->updateCursorClip();
            }
            return 0;
        case WM_KILLFOCUS:
            if(self){
                self->setCursorHidden(false);   // release cursor while away
                ClipCursor(nullptr);
                // Key-ups now go to whoever took focus, so anything held would
                // stay latched forever (the classic Win32 stuck-key bug) — with
                // W held, an Alt+Tab would fly the camera away unattended.
                self->input.clearHeld();
            }
            return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

bool Window::create(int width, int height, const char* title){
    width_ = width; height_ = height;
    HINSTANCE inst = GetModuleHandleA(nullptr);

    // Opt out of DWM bitmap scaling on high-DPI displays (most modern laptops),
    // which would render at a reduced size and stretch the frame to a blur.
    // Vista+ API, so it also works on the supported Win7 SP1 target.
    SetProcessDPIAware();

    if(!bootstrapWGL(inst)){
        std::fprintf(stderr, "[window] failed to bootstrap WGL extensions\n");
        return false;
    }

    WNDCLASSA wc = {};
    wc.style         = CS_OWNDC;
    wc.lpfnWndProc   = Window::wndProc;
    wc.hInstance     = inst;
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    if(!RegisterClassA(&wc)){
        std::fprintf(stderr, "[window] RegisterClass failed\n");
        return false;
    }

    RECT rect = {0, 0, width, height};
    AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
    hwnd_ = CreateWindowExA(0, kClassName, title, WS_OVERLAPPEDWINDOW,
                            CW_USEDEFAULT, CW_USEDEFAULT,
                            rect.right - rect.left, rect.bottom - rect.top,
                            nullptr, nullptr, inst, nullptr);
    if(!hwnd_){ std::fprintf(stderr, "[window] CreateWindow failed\n"); return false; }
    SetWindowLongPtrA(hwnd_, GWLP_USERDATA, (LONG_PTR)this);
    hdc_ = GetDC(hwnd_);

    // Choose a modern pixel format (sRGB-capable, 24-bit depth, 8-bit stencil).
    const int pfAttribs[] = {
        WGL_DRAW_TO_WINDOW_ARB, GL_TRUE,
        WGL_SUPPORT_OPENGL_ARB, GL_TRUE,
        WGL_DOUBLE_BUFFER_ARB,  GL_TRUE,
        WGL_PIXEL_TYPE_ARB,     WGL_TYPE_RGBA_ARB,
        WGL_COLOR_BITS_ARB,     32,
        WGL_DEPTH_BITS_ARB,     24,
        WGL_STENCIL_BITS_ARB,   8,
        0
    };
    int pf; UINT numFormats;
    if(!wglChoosePixelFormatARB(hdc_, pfAttribs, nullptr, 1, &pf, &numFormats) || numFormats == 0){
        std::fprintf(stderr, "[window] wglChoosePixelFormatARB failed\n");
        return false;
    }
    PIXELFORMATDESCRIPTOR pfd = {};
    DescribePixelFormat(hdc_, pf, sizeof(pfd), &pfd);
    SetPixelFormat(hdc_, pf, &pfd);

    // Request an OpenGL 4.5 core profile, falling back to 3.3 if unavailable.
    const int tries[][2] = {{4,5},{4,3},{4,1},{3,3}};
    for(auto& v : tries){
        const int ctxAttribs[] = {
            WGL_CONTEXT_MAJOR_VERSION_ARB, v[0],
            WGL_CONTEXT_MINOR_VERSION_ARB, v[1],
            WGL_CONTEXT_PROFILE_MASK_ARB,  WGL_CONTEXT_CORE_PROFILE_BIT_ARB,
            0
        };
        hglrc_ = wglCreateContextAttribsARB(hdc_, nullptr, ctxAttribs);
        if(hglrc_) break;
    }
    if(!hglrc_){
        std::fprintf(stderr, "[window] failed to create a core GL context\n");
        return false;
    }
    wglMakeCurrent(hdc_, hglrc_);
    if(wglSwapIntervalEXT) wglSwapIntervalEXT(1); // vsync on

    ShowWindow(hwnd_, SW_SHOW);
    SetForegroundWindow(hwnd_);
    SetFocus(hwnd_);
    return true;
}

void Window::recenterCursor(){
    RECT r; GetClientRect(hwnd_, &r);
    POINT c = { (r.right - r.left) / 2, (r.bottom - r.top) / 2 };
    ClientToScreen(hwnd_, &c);
    SetCursorPos(c.x, c.y);
}

void Window::setCursorHidden(bool hide){
    if(hide == cursorHidden_) return;   // ShowCursor is a counter; keep it balanced
    cursorHidden_ = hide;
    ShowCursor(hide ? FALSE : TRUE);
}

// Confine the cursor to the client area while captured and focused, so fast
// flicks or a wheel scroll near the edge can't drop clicks into another window
// between the per-frame recenters. Cleared on focus loss / uncapture.
void Window::updateCursorClip(){
    if(captured_ && GetForegroundWindow() == hwnd_ && !IsIconic(hwnd_)){
        RECT r; GetClientRect(hwnd_, &r);
        POINT tl{ r.left, r.top }, br{ r.right, r.bottom };
        ClientToScreen(hwnd_, &tl); ClientToScreen(hwnd_, &br);
        RECT clip{ tl.x, tl.y, br.x, br.y };
        ClipCursor(&clip);
    } else {
        ClipCursor(nullptr);
    }
}

void Window::setCaptureMouse(bool capture){
    captured_ = capture;
    bool focused = (GetForegroundWindow() == hwnd_) && !IsIconic(hwnd_);
    setCursorHidden(capture && focused);
    if(capture && focused) recenterCursor();
    updateCursorClip();
}

void Window::pollEvents(){
    // Snapshot keys for edge detection, reset per-frame deltas.
    input.beginFrame();

    MSG msg;
    while(PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)){
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    // Only recenter while we actually own focus and are not minimized; otherwise
    // we'd fight the cursor in other apps and spin the camera on bogus deltas.
    if(captured_ && GetForegroundWindow() == hwnd_ && !IsIconic(hwnd_)){
        POINT p; GetCursorPos(&p);
        RECT r; GetClientRect(hwnd_, &r);
        POINT c = { (r.right - r.left) / 2, (r.bottom - r.top) / 2 };
        ClientToScreen(hwnd_, &c);
        input.mouseDX = (double)(p.x - c.x);
        input.mouseDY = (double)(p.y - c.y);
        if(input.mouseDX != 0 || input.mouseDY != 0) SetCursorPos(c.x, c.y);
    }
}

void Window::swapBuffers(){
    SwapBuffers(hdc_);
}

void Window::destroy(){
    ClipCursor(nullptr);
    if(hglrc_){ wglMakeCurrent(nullptr, nullptr); wglDeleteContext(hglrc_); hglrc_ = nullptr; }
    if(hdc_ && hwnd_){ ReleaseDC(hwnd_, hdc_); hdc_ = nullptr; }
    if(hwnd_){ DestroyWindow(hwnd_); hwnd_ = nullptr; }
    UnregisterClassA(kClassName, GetModuleHandleA(nullptr));
}
