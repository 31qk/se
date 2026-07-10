#pragma once
// Frame input snapshot, shared between the platform layer (which fills it) and
// the camera/sim (which read it). Kept platform-independent so gameplay code
// does not depend on <windows.h>. Key codes are Win32 virtual-key codes.
#include <cstring>

// The virtual-key codes gameplay code uses, with the values from <winuser.h>,
// so that non-platform code — and the headless tests on non-Windows hosts —
// never need <windows.h>. Guarded so coexisting with windows.h is harmless.
#ifndef VK_LBUTTON
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#endif
#ifndef VK_TAB
#define VK_TAB     0x09
#endif
#ifndef VK_SHIFT
#define VK_SHIFT   0x10
#define VK_CONTROL 0x11
#endif
#ifndef VK_ESCAPE
#define VK_ESCAPE  0x1B
#endif
#ifndef VK_SPACE
#define VK_SPACE   0x20
#endif

struct InputState {
    bool keys[256]    = {};   // held state, indexed by Win32 VK code
    bool pressed[256] = {};   // down-EDGE latched during this frame's message pump
    double mouseDX = 0.0;     // mouse delta this frame (pixels), only when captured
    double mouseDY = 0.0;
    double wheel   = 0.0;     // accumulated wheel notches this frame

    bool keyDown(int vk)    const { return keys[vk & 0xFF]; }
    // True exactly once per physical press. The edge is latched in the window
    // proc (ignoring auto-repeat), so a down+up that both arrive within a single
    // frame's message batch is still reported — unlike end-of-frame diffing.
    bool keyPressed(int vk) const { return pressed[vk & 0xFF]; }

    // Called at the top of pollEvents, BEFORE the message pump, so down-edges
    // arriving during the pump are reported on the following keyPressed query.
    void beginFrame(){
        std::memset(pressed, 0, sizeof(pressed));
        mouseDX = mouseDY = wheel = 0.0;
    }

    // Drop all held/latched keys. Called on focus loss: the matching key-ups
    // will be delivered to another window, so keeping the state would leave
    // keys stuck down until they are pressed again in this window.
    void clearHeld(){
        std::memset(keys,    0, sizeof(keys));
        std::memset(pressed, 0, sizeof(pressed));
    }
};
