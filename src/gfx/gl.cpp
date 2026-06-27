#include "gfx/gl.h"
#include <cstdio>
#include <vector>

namespace se {

static GLuint compileStage(GLenum type, const char* src){
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if(!ok){
        GLint len = 0;
        glGetShaderiv(sh, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len > 1 ? len : 1);
        glGetShaderInfoLog(sh, (GLsizei)log.size(), nullptr, log.data());
        std::fprintf(stderr, "[glsl] %s shader compile error:\n%s\n",
                     type == GL_VERTEX_SHADER ? "vertex" : "fragment", log.data());
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

GLuint buildProgram(const char* vsSrc, const char* fsSrc){
    GLuint vs = compileStage(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileStage(GL_FRAGMENT_SHADER, fsSrc);
    if(!vs || !fs){ if(vs) glDeleteShader(vs); if(fs) glDeleteShader(fs); return 0; }

    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if(!ok){
        GLint len = 0;
        glGetProgramiv(prog, GL_INFO_LOG_LENGTH, &len);
        std::vector<char> log(len > 1 ? len : 1);
        glGetProgramInfoLog(prog, (GLsizei)log.size(), nullptr, log.data());
        std::fprintf(stderr, "[glsl] program link error:\n%s\n", log.data());
        glDeleteProgram(prog);
        prog = 0;
    }
    glDeleteShader(vs);
    glDeleteShader(fs);
    return prog;
}

void checkGL(const char* where){
    GLenum e;
    while((e = glGetError()) != GL_NO_ERROR){
        std::fprintf(stderr, "[gl] error 0x%04x at %s\n", e, where ? where : "?");
    }
}

} // namespace se
