// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "app_view/app_view_export.h"

#include <QByteArray>
#include <QSurfaceFormat>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <string>

#ifdef _MSC_VER
#include <crtdbg.h>
#include <stdlib.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dbghelp.h>
#include <GL/gl.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "opengl32.lib")
#endif

namespace construe::app {

#ifdef _MSC_VER
inline void printStackTrace();
#endif

inline void installTerminateReporter() {
    std::set_terminate([] {
        if (auto e = std::current_exception()) {
            try {
                std::rethrow_exception(e);
            } catch (const std::exception& ex) {
                std::fprintf(stderr, "construe: unhandled exception: %s\n", ex.what());
            } catch (...) {
                std::fprintf(stderr, "construe: unhandled non-standard exception\n");
            }
        }
#ifdef _MSC_VER
        printStackTrace();
#endif
        std::fflush(stderr);
        std::abort();
    });
}

#ifdef _MSC_VER
inline void printStackTrace() {
    HANDLE proc = GetCurrentProcess();
    static bool init = false;
    if (!init) {
        SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME);
        SymInitialize(proc, nullptr, TRUE);
        init = true;
    }
    void* frames[48];
    const USHORT n = CaptureStackBackTrace(0, 48, frames, nullptr);
    alignas(SYMBOL_INFO) char buf[sizeof(SYMBOL_INFO) + 256];
    auto* sym = reinterpret_cast<SYMBOL_INFO*>(buf);
    for (USHORT i = 0; i < n; ++i) {
        sym->SizeOfStruct = sizeof(SYMBOL_INFO);
        sym->MaxNameLen = 255;
        DWORD64 disp = 0;
        IMAGEHLP_LINE64 line{};
        line.SizeOfStruct = sizeof(line);
        DWORD ldisp = 0;
        const DWORD64 addr = reinterpret_cast<DWORD64>(frames[i]);
        const char* name = SymFromAddr(proc, addr, &disp, sym) ? sym->Name : "?";
        if (SymGetLineFromAddr64(proc, addr, &ldisp, &line)) std::fprintf(stderr, "  #%u %s  %s:%lu\n", i, name, line.FileName, line.LineNumber);
        else std::fprintf(stderr, "  #%u %s\n", i, name);
    }
    std::fflush(stderr);
}
#endif

CONSTRUE_APP_VIEW_API bool glVersionNeedsSoftware(const char* glVersion) {
    if (!glVersion) return false;
    const char* p = glVersion;
    if (std::strncmp(p, "OpenGL ES ", 10) == 0) p += 10;
    int major = 0, digits = 0;
    while (*p >= '0' && *p <= '9' && digits < 4) major = major * 10 + (*p++ - '0'), ++digits;
    if (digits == 0 || *p != '.') return false;
    return major < 3;
}

CONSTRUE_APP_VIEW_API bool shouldAutoSwitchToSoftwareGl(bool testMode, bool qtOpenGlSet, const char* probedVersion) {
    return !testMode && !qtOpenGlSet && glVersionNeedsSoftware(probedVersion);
}

namespace {

std::string g_autoSoftwareVersion;
std::string g_probed;

}

#ifdef _MSC_VER
CONSTRUE_APP_VIEW_API const char* probeDesktopGlVersion() {
    std::string& out = g_probed;
    out.clear();
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = inst;
    wc.lpszClassName = L"construe_gl_probe";
    RegisterClassW(&wc);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW, 0, 0, 1, 1, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return out.c_str();
    HDC dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{};
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cDepthBits = 24;
    pfd.iLayerType = PFD_MAIN_PLANE;
    const int pf = dc ? ChoosePixelFormat(dc, &pfd) : 0;
    if (pf && SetPixelFormat(dc, pf, &pfd)) {
        if (HGLRC rc = wglCreateContext(dc)) {
            if (wglMakeCurrent(dc, rc)) {
                if (const auto* v = reinterpret_cast<const char*>(glGetString(GL_VERSION))) out = v;
                wglMakeCurrent(nullptr, nullptr);
            }
            wglDeleteContext(rc);
        }
    }
    if (dc) ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    UnregisterClassW(wc.lpszClassName, inst);
    return out.c_str();
}
#else
CONSTRUE_APP_VIEW_API const char* probeDesktopGlVersion() { return ""; }
#endif

CONSTRUE_APP_VIEW_API const char* glAutoSoftwareVersion() { return g_autoSoftwareVersion.c_str(); }

CONSTRUE_APP_VIEW_API void configureBeforeApplication(bool testMode) {
    installTerminateReporter();
    QSurfaceFormat f;
    if (qEnvironmentVariableIsEmpty("CONSTRUE_GL_COMPAT")) {
        f.setVersion(3, 3);
        f.setProfile(QSurfaceFormat::CoreProfile);
    } else {
        f.setVersion(3, 0);
        f.setProfile(QSurfaceFormat::CompatibilityProfile);
        f.setOption(QSurfaceFormat::DeprecatedFunctions);
    }
    f.setDepthBufferSize(24);
    f.setSamples(testMode ? 0 : 4);
    QSurfaceFormat::setDefaultFormat(f);
    if (testMode) {
#ifdef _MSC_VER
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        for (int t : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
            _CrtSetReportMode(t, _CRTDBG_MODE_FILE);
            _CrtSetReportFile(t, _CRTDBG_FILE_STDERR);
        }
        if (!qEnvironmentVariableIsEmpty("CONSTRUE_HEAPCHECK"))
            _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG) | _CRTDBG_CHECK_ALWAYS_DF);
        _CrtSetReportHook2(_CRT_RPTHOOK_INSTALL, [](int type, char* msg, int*) -> int {
            if (type != _CRT_WARN) {
                std::fprintf(stderr, "construe: %s", msg ? msg : "");
                printStackTrace();
            }
            return FALSE;
        });
#endif
        qputenv("QT_SCALE_FACTOR", "1");
        qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
#ifdef _WIN32
        qputenv("QT_FONT_DPI", "96");
#endif
        if (qgetenv("QT_OPENGL").isEmpty()) qputenv("QT_OPENGL", "software");
    }
#ifdef _MSC_VER
    if (!testMode && qgetenv("QT_OPENGL").isEmpty()) {
        const std::string v = probeDesktopGlVersion();
        if (shouldAutoSwitchToSoftwareGl(testMode, false, v.c_str())) {
            g_autoSoftwareVersion = v;
            qputenv("QT_OPENGL", "software");
        }
    }
#endif
}

}
