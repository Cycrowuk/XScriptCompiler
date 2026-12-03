#pragma once
// linux_wfile.h - Linux compatibility for wide-string file paths
#ifndef _WIN32
#include <fstream>
#include <locale>
#include <codecvt>
#include <string>

namespace _xscompat {
    inline std::string narrow(const std::wstring& ws) {
        if (ws.empty()) return {};
        std::wstring_convert<std::codecvt_utf8<wchar_t>> c;
        try { return c.to_bytes(ws); } catch (...) { return {}; }
    }
    // Opens a wifstream from a wstring path (Linux compat)
    // Imbues UTF-8 locale so it can read UTF-8 / ASCII files correctly.
    inline void wopen(std::wifstream& f, const std::wstring& path) {
        f.open(narrow(path));
        if (f.is_open())
            f.imbue(std::locale(std::locale(), new std::codecvt_utf8<wchar_t>));
    }
    inline void wopen(std::wofstream& f, const std::wstring& path) {
        f.open(narrow(path));
        if (f.is_open())
            f.imbue(std::locale(std::locale(), new std::codecvt_utf8<wchar_t>));
    }
}
#define WIFSTREAM_OPEN(var, path) std::wifstream var; _xscompat::wopen(var, path)
#define WOFSTREAM_OPEN(var, path) std::wofstream var; _xscompat::wopen(var, path)
#else
#define WIFSTREAM_OPEN(var, path) std::wifstream var(path)
#define WOFSTREAM_OPEN(var, path) std::wofstream var(path)
#endif
