#pragma once
// Thin OpenGL helper layer: shader/program compilation with error logging, and
// small convenience wrappers. Runtime GLSL errors are printed to stderr (the
// only way to see them, since shaders compile on the GPU at run time).
#include "platform/gl_loader.h"
#include "core/math.h"

namespace se {

// Compile + link a vertex/fragment program. Logs errors and returns 0 on
// failure. Caller owns the returned program (glDeleteProgram).
GLuint buildProgram(const char* vsSrc, const char* fsSrc);

void checkGL(const char* where);   // logs any pending GL error with context

// Convenience wrapper around a linked program with uniform setters.
struct Program {
    GLuint id = 0;

    bool build(const char* vsSrc, const char* fsSrc){ id = buildProgram(vsSrc, fsSrc); return id != 0; }
    void use() const { glUseProgram(id); }
    void destroy(){ if(id){ glDeleteProgram(id); id = 0; } }
    GLint loc(const char* name) const { return glGetUniformLocation(id, name); }

    void set(const char* n, int v)         const { glUniform1i(loc(n), v); }
    void set(const char* n, float v)       const { glUniform1f(loc(n), v); }
    void set(const char* n, const vec3& v) const { glUniform3f(loc(n), v.x, v.y, v.z); }
    void set(const char* n, const vec4& v) const { glUniform4f(loc(n), v.x, v.y, v.z, v.w); }
    void set(const char* n, const mat4& m) const { glUniformMatrix4fv(loc(n), 1, GL_FALSE, m.m); }
};

} // namespace se
