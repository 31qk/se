// Diagnostic: create a legacy GL context and report version/renderer + whether
// the ARB context-creation extensions exist. Used to determine if this machine
// has a hardware OpenGL driver.
//
// Build:  g++ -std=c++20 -O2 tools/diag_gl.cpp -o diag_gl.exe -lopengl32 -lgdi32 -luser32
#include <windows.h>
#include <GL/gl.h>
#include <cstdio>

int main(){
    HINSTANCE inst = GetModuleHandleA(nullptr);
    WNDCLASSA wc = {};
    wc.lpfnWndProc = DefWindowProcA; wc.hInstance = inst; wc.lpszClassName = "SEDiag";
    RegisterClassA(&wc);
    HWND w = CreateWindowExA(0, "SEDiag", "diag", 0, 0,0,1,1, nullptr,nullptr,inst,nullptr);
    HDC dc = GetDC(w);
    PIXELFORMATDESCRIPTOR pfd = {};
    pfd.nSize = sizeof(pfd); pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA; pfd.cColorBits = 32; pfd.cDepthBits = 24;
    int pf = ChoosePixelFormat(dc, &pfd);
    printf("ChoosePixelFormat -> %d\n", pf);
    SetPixelFormat(dc, pf, &pfd);
    HGLRC rc = wglCreateContext(dc);
    printf("wglCreateContext  -> %p\n", (void*)rc);
    if(rc){
        wglMakeCurrent(dc, rc);
        printf("GL_VERSION  : %s\n", (const char*)glGetString(GL_VERSION));
        printf("GL_RENDERER : %s\n", (const char*)glGetString(GL_RENDERER));
        printf("GL_VENDOR   : %s\n", (const char*)glGetString(GL_VENDOR));
        printf("wglChoosePixelFormatARB    : %p\n", (void*)wglGetProcAddress("wglChoosePixelFormatARB"));
        printf("wglCreateContextAttribsARB : %p\n", (void*)wglGetProcAddress("wglCreateContextAttribsARB"));
        const char* ext = nullptr;
        typedef const char* (WINAPI *PFNWGLGETEXTSTRARB)(HDC);
        auto getExt = (PFNWGLGETEXTSTRARB)wglGetProcAddress("wglGetExtensionsStringARB");
        if(getExt) ext = getExt(dc);
        printf("WGL extensions present: %s\n", ext ? "yes" : "no");
    }
    return 0;
}
