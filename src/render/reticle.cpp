#include "render/reticle.h"

namespace se {

static const char* kVS = R"(#version 330 core
layout(location=0) in vec2 a_pos;   // pixel-space offsets
uniform vec2 u_scale;               // (2/screenW, 2/screenH)
void main(){ gl_Position = vec4(a_pos * u_scale, 0.0, 1.0); }
)";

static const char* kFS = R"(#version 330 core
out vec4 frag;
void main(){ frag = vec4(1.0, 1.0, 1.0, 0.55); }
)";

bool Reticle::init(){
    if(!prog_.build(kVS, kFS)) return false;
    // A centered cross with a small gap, in pixels.
    const float v[] = {
        -18,0, -6,0,   6,0, 18,0,
        0,-18, 0,-6,   0,6, 0,18,
    };
    count_ = 8;
    glGenVertexArrays(1, &vao_);
    glBindVertexArray(vao_);
    glGenBuffers(1, &vbo_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2*sizeof(float), (void*)0);
    glBindVertexArray(0);
    return true;
}

void Reticle::render(int screenW, int screenH){
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    prog_.use();
    glUniform2f(prog_.loc("u_scale"), 2.0f/(float)screenW, 2.0f/(float)screenH);
    glBindVertexArray(vao_);
    glDrawArrays(GL_LINES, 0, count_);
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
}

void Reticle::destroy(){
    prog_.destroy();
    if(vbo_) glDeleteBuffers(1, &vbo_);
    if(vao_) glDeleteVertexArrays(1, &vao_);
    vao_ = vbo_ = 0;
}

} // namespace se
