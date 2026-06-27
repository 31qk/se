#pragma once
// ---------------------------------------------------------------------------
// Modern OpenGL function loader for Windows.
//
// On Windows, opengl32.dll only exports OpenGL 1.1 entry points. Everything
// newer (VAOs, shaders, FBOs, instancing, ...) must be fetched at runtime via
// wglGetProcAddress. We declare the function pointers via an X-macro list so
// adding a new GL function is a one-line edit.
//
// GL 1.1 functions (glClear, glDrawArrays, glEnable, glGenTextures, ...) are
// used directly from <GL/gl.h> and are NOT listed here.
//
// To use a GL function not yet listed: add one X(...) line below, then it is
// available everywhere that includes this header.
// ---------------------------------------------------------------------------
#include <windows.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>

#define SE_GL_FUNCTIONS(X) \
    X(PFNGLGENBUFFERSPROC,               glGenBuffers) \
    X(PFNGLBINDBUFFERPROC,               glBindBuffer) \
    X(PFNGLBUFFERDATAPROC,               glBufferData) \
    X(PFNGLBUFFERSUBDATAPROC,            glBufferSubData) \
    X(PFNGLDELETEBUFFERSPROC,            glDeleteBuffers) \
    X(PFNGLGENVERTEXARRAYSPROC,          glGenVertexArrays) \
    X(PFNGLBINDVERTEXARRAYPROC,          glBindVertexArray) \
    X(PFNGLDELETEVERTEXARRAYSPROC,       glDeleteVertexArrays) \
    X(PFNGLENABLEVERTEXATTRIBARRAYPROC,  glEnableVertexAttribArray) \
    X(PFNGLDISABLEVERTEXATTRIBARRAYPROC, glDisableVertexAttribArray) \
    X(PFNGLVERTEXATTRIBPOINTERPROC,      glVertexAttribPointer) \
    X(PFNGLVERTEXATTRIBIPOINTERPROC,     glVertexAttribIPointer) \
    X(PFNGLVERTEXATTRIBDIVISORPROC,      glVertexAttribDivisor) \
    X(PFNGLCREATESHADERPROC,             glCreateShader) \
    X(PFNGLSHADERSOURCEPROC,             glShaderSource) \
    X(PFNGLCOMPILESHADERPROC,            glCompileShader) \
    X(PFNGLGETSHADERIVPROC,              glGetShaderiv) \
    X(PFNGLGETSHADERINFOLOGPROC,         glGetShaderInfoLog) \
    X(PFNGLDELETESHADERPROC,             glDeleteShader) \
    X(PFNGLCREATEPROGRAMPROC,            glCreateProgram) \
    X(PFNGLATTACHSHADERPROC,             glAttachShader) \
    X(PFNGLLINKPROGRAMPROC,              glLinkProgram) \
    X(PFNGLGETPROGRAMIVPROC,             glGetProgramiv) \
    X(PFNGLGETPROGRAMINFOLOGPROC,        glGetProgramInfoLog) \
    X(PFNGLUSEPROGRAMPROC,               glUseProgram) \
    X(PFNGLDELETEPROGRAMPROC,            glDeleteProgram) \
    X(PFNGLGETUNIFORMLOCATIONPROC,       glGetUniformLocation) \
    X(PFNGLUNIFORM1IPROC,                glUniform1i) \
    X(PFNGLUNIFORM1FPROC,                glUniform1f) \
    X(PFNGLUNIFORM2FPROC,                glUniform2f) \
    X(PFNGLUNIFORM3FPROC,                glUniform3f) \
    X(PFNGLUNIFORM4FPROC,                glUniform4f) \
    X(PFNGLUNIFORM1FVPROC,               glUniform1fv) \
    X(PFNGLUNIFORM3FVPROC,               glUniform3fv) \
    X(PFNGLUNIFORM4FVPROC,               glUniform4fv) \
    X(PFNGLUNIFORMMATRIX4FVPROC,         glUniformMatrix4fv) \
    X(PFNGLGETATTRIBLOCATIONPROC,        glGetAttribLocation) \
    X(PFNGLBINDATTRIBLOCATIONPROC,       glBindAttribLocation) \
    X(PFNGLACTIVETEXTUREPROC,            glActiveTexture) \
    X(PFNGLGENFRAMEBUFFERSPROC,          glGenFramebuffers) \
    X(PFNGLBINDFRAMEBUFFERPROC,          glBindFramebuffer) \
    X(PFNGLFRAMEBUFFERTEXTURE2DPROC,     glFramebufferTexture2D) \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC,   glCheckFramebufferStatus) \
    X(PFNGLDELETEFRAMEBUFFERSPROC,       glDeleteFramebuffers) \
    X(PFNGLGENRENDERBUFFERSPROC,         glGenRenderbuffers) \
    X(PFNGLBINDRENDERBUFFERPROC,         glBindRenderbuffer) \
    X(PFNGLRENDERBUFFERSTORAGEPROC,      glRenderbufferStorage) \
    X(PFNGLFRAMEBUFFERRENDERBUFFERPROC,  glFramebufferRenderbuffer) \
    X(PFNGLDRAWARRAYSINSTANCEDPROC,      glDrawArraysInstanced) \
    X(PFNGLDRAWELEMENTSINSTANCEDPROC,    glDrawElementsInstanced) \
    X(PFNGLMULTIDRAWARRAYSPROC,          glMultiDrawArrays) \
    X(PFNGLGENERATEMIPMAPPROC,           glGenerateMipmap) \
    X(PFNGLBLENDEQUATIONPROC,            glBlendEquation) \
    X(PFNGLBLENDFUNCSEPARATEPROC,        glBlendFuncSeparate) \
    X(PFNGLTEXIMAGE3DPROC,               glTexImage3D)

// Declare the function pointers (defined in gl_loader.cpp).
#define X(type, name) extern type name;
SE_GL_FUNCTIONS(X)
#undef X

// Must be called once after a core GL context is current. Returns false if any
// required function could not be resolved (names are logged to stderr).
bool loadGLFunctions();
