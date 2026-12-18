#pragma once
// XScriptCompat.h - small portability layer so the compiler builds on Windows (MSVC) and Linux (GCC/Clang).
//
// On Windows nothing here changes behaviour. On other platforms it provides the handful of
// Windows/MSVC-only facilities the code base uses: wide file paths, directory enumeration
// (_wfindfirst), _fullpath, sprintf_s, OutputDebugString, etc.

#include <string>
#include <stdexcept>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace XScript
{
	// std::exception has no (const char*) constructor outside MSVC, so all internal
	// errors are thrown as this type (still catchable as std::exception).
	class Exception : public std::runtime_error
	{
	public:
		explicit Exception(const char* msg) : std::runtime_error(msg) {}
		explicit Exception(const std::string& msg) : std::runtime_error(msg) {}
	};
}

// The game archive reader (libspk, cat/dat access for --gamedir/--gamemod) is used on every
// platform unless XSCRIPT_NO_VFS is defined (Windows: prebuilt libspk; Linux/macOS: libspk built
// from source with its Makefile.linux). With XSCRIPT_NO_VFS the same interface is provided
// without it: game data is then read from an extracted Data folder.
#if !defined(XSCRIPT_NO_VFS)
#define XSCRIPT_HAS_VFS 1
#else
#define XSCRIPT_HAS_VFS 0
#endif

#ifdef _WIN32

// windows.h is deliberately NOT included here (it is included by BaseParse.h and the
// application as before) so its macros do not leak into every source file.
#include <io.h>

// Path argument for a stream constructor: Windows accepts a wide string directly.
#define XS_PATH(p) (p)

#else // ---------------------------------------------------------------- non-Windows

#include <locale>
#include <codecvt>
#include <algorithm>
#include <map>
#include <vector>
#include <cstdlib>
#include <climits>
#include <dirent.h>
#include <fnmatch.h>
#include <sys/stat.h>

#ifndef MAX_PATH
#define MAX_PATH PATH_MAX
#endif

namespace _xscompat
{
	// UTF-8 version of a wide path; '\' is treated as a directory separator so paths
	// written for Windows (include "common\helpers.xs", scripts\*.xs) keep working.
	inline std::string narrow(const std::wstring& ws)
	{
		if (ws.empty()) return std::string();
		std::string s;
		try { s = std::wstring_convert<std::codecvt_utf8<wchar_t>>().to_bytes(ws); }
		catch (...) { return std::string(); }
		std::replace(s.begin(), s.end(), '\\', '/');
		return s;
	}
	inline std::string narrow(const std::string& s)
	{
		std::string r(s);
		std::replace(r.begin(), r.end(), '\\', '/');
		return r;
	}
	inline void wopen(std::wifstream& f, const std::wstring& path)
	{
		f.imbue(std::locale(std::locale(), new std::codecvt_utf8<wchar_t>));
		f.open(narrow(path));
	}
	inline void wopen(std::wofstream& f, const std::wstring& path)
	{
		f.imbue(std::locale(std::locale(), new std::codecvt_utf8<wchar_t>));
		f.open(narrow(path));
	}
}

#define XS_PATH(p) (_xscompat::narrow(p))

inline void OutputDebugString(const wchar_t*) {}
#define XSCRIPT_HAS_WREMOVE 1
inline int _wremove(const wchar_t* p) { return std::remove(_xscompat::narrow(std::wstring(p)).c_str()); }

// sprintf_s(buf, fmt, ...) with an array buffer
#define sprintf_s(buf, ...) std::snprintf((buf), sizeof(buf), __VA_ARGS__)

inline char* _fullpath(char* absPath, const char* relPath, size_t maxLength)
{
	std::string rel = _xscompat::narrow(std::string(relPath));
	char tmp[PATH_MAX];
	if (!realpath(rel.c_str(), tmp))
	{
		// path does not exist yet: fall back to the path as given
		if (rel.size() >= maxLength) return nullptr;
		std::strncpy(absPath, rel.c_str(), maxLength);
		absPath[maxLength - 1] = '\0';
		return absPath;
	}
	if (std::strlen(tmp) >= maxLength) return nullptr;
	std::strncpy(absPath, tmp, maxLength);
	absPath[maxLength - 1] = '\0';
	return absPath;
}

// ---- directory enumeration (emulates _wfindfirst/_wfindnext/_findclose for "dir/pattern") ----
struct _wfinddata_t
{
	wchar_t name[PATH_MAX];
};

namespace _xscompat
{
	struct FindState { std::vector<std::wstring> names; size_t next; };
	inline std::map<intptr_t, FindState>& findStates() { static std::map<intptr_t, FindState> m; return m; }
	inline intptr_t& findCounter() { static intptr_t c = 0; return c; }
	inline void fillFind(_wfinddata_t* fd, const std::wstring& name)
	{
		size_t n = std::min(name.size(), static_cast<size_t>(PATH_MAX - 1));
		std::copy(name.begin(), name.begin() + n, fd->name);
		fd->name[n] = L'\0';
	}
}

inline intptr_t _wfindfirst(const wchar_t* pattern, _wfinddata_t* fd)
{
	std::string pat = _xscompat::narrow(std::wstring(pattern));
	std::string dir = ".", mask = pat;
	size_t slash = pat.find_last_of('/');
	if (slash != std::string::npos)
	{
		dir = pat.substr(0, slash);
		if (dir.empty()) dir = "/";
		mask = pat.substr(slash + 1);
	}
	DIR* d = opendir(dir.c_str());
	if (!d) return -1;

	_xscompat::FindState st;
	st.next = 0;
	while (dirent* e = readdir(d))
	{
		if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, ".."))
			continue;
		// Windows matching is case-insensitive
		if (fnmatch(mask.c_str(), e->d_name, FNM_CASEFOLD) == 0)
		{
			try { st.names.push_back(std::wstring_convert<std::codecvt_utf8<wchar_t>>().from_bytes(e->d_name)); }
			catch (...) {}
		}
	}
	closedir(d);
	if (st.names.empty()) return -1;
	std::sort(st.names.begin(), st.names.end());

	_xscompat::fillFind(fd, st.names[0]);
	st.next = 1;
	intptr_t h = ++_xscompat::findCounter();
	_xscompat::findStates()[h] = st;
	return h;
}

inline int _wfindnext(intptr_t h, _wfinddata_t* fd)
{
	auto it = _xscompat::findStates().find(h);
	if (it == _xscompat::findStates().end() || it->second.next >= it->second.names.size())
		return -1;
	_xscompat::fillFind(fd, it->second.names[it->second.next++]);
	return 0;
}

inline int _findclose(intptr_t h)
{
	_xscompat::findStates().erase(h);
	return 0;
}

#endif // _WIN32

// Wide-string stream helpers (the stream is imbued with UTF-8 on non-Windows)
#ifdef _WIN32
#define WIFSTREAM_OPEN(var, path) std::wifstream var(path)
#define WOFSTREAM_OPEN(var, path) std::wofstream var(path)
#else
#define WIFSTREAM_OPEN(var, path) std::wifstream var; _xscompat::wopen(var, path)
#define WOFSTREAM_OPEN(var, path) std::wofstream var; _xscompat::wopen(var, path)
#endif
