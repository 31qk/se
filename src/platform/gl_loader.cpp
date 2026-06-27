#include "platform/gl_loader.h"
#include <cstdio>

// Define storage for each function pointer.
#define X(type, name) type name = nullptr;
SE_GL_FUNCTIONS(X)
#undef X

// wglGetProcAddress can return small sentinel values (0, 1, 2, 3, -1) on
// failure for some drivers; treat those as failure and fall back to the
// opengl32.dll export table (for any 1.1-era symbol that slipped into the list).
static void* getGLProc(const char* name){
    void* p = (void*)wglGetProcAddress(name);
    intptr_t ip = (intptr_t)p;
    if(ip == 0 || ip == 1 || ip == 2 || ip == 3 || ip == -1){
        HMODULE m = GetModuleHandleA("opengl32.dll");
        if(m) p = (void*)GetProcAddress(m, name);
        else  p = nullptr;
    }
    return p;
}

bool loadGLFunctions(){
    bool ok = true;
    #define X(type, name) \
        name = (type)getGLProc(#name); \
        if(!name){ std::fprintf(stderr, "[gl_loader] could not load: %s\n", #name); ok = false; }
    SE_GL_FUNCTIONS(X)
    #undef X
    return ok;
}
