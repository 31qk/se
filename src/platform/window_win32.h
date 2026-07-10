#pragma once
// ---------------------------------------------------------------------------
// Win32 window + OpenGL 4.x core context, no third-party deps.
//
// Usage:
//   Window win;
//   win.create(1280, 720, "title");   // also creates the GL context
//   loadGLFunctions();                // resolve modern GL entry points
//   while(!win.shouldClose()){
//       win.pollEvents();             // pump messages, refresh input state
//       ...render...
//       win.swapBuffers();
//   }
//   win.destroy();
// ---------------------------------------------------------------------------
#include <windows.h>
#include "core/input.h"

class Window {
public:
    bool create(int width, int height, const char* title);
    void destroy();

    void pollEvents();         // pumps the message queue + updates input deltas
    void swapBuffers();

    bool shouldClose() const { return closed_; }
    int  width()  const { return width_; }
    int  height() const { return height_; }

    void setCaptureMouse(bool capture);   // hide cursor + recenter each frame
    bool mouseCaptured() const { return captured_; }

    HWND hwnd() const { return hwnd_; }
    InputState input;

private:
    static LRESULT CALLBACK wndProc(HWND, UINT, WPARAM, LPARAM);
    void recenterCursor();
    void setCursorHidden(bool hide);   // balanced wrapper around ShowCursor
    void updateCursorClip();           // confine the cursor while captured+focused

    HWND  hwnd_  = nullptr;
    HDC   hdc_   = nullptr;
    HGLRC hglrc_ = nullptr;
    int   width_ = 0, height_ = 0;
    bool  closed_       = false;
    bool  captured_     = false;
    bool  cursorHidden_ = false;
};
