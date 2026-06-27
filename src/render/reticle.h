#pragma once
// A minimal screen-space crosshair drawn in NDC (no projection). The richer
// telemetry HUD is rendered into the window title by the main loop.
#include "gfx/gl.h"

namespace se {

class Reticle {
public:
    bool init();
    void render(int screenW, int screenH);
    void destroy();

private:
    Program prog_;
    GLuint  vao_ = 0, vbo_ = 0;
    int     count_ = 0;
};

} // namespace se
