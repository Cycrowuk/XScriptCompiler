#pragma once
// spkcompat.h - portability shims for building libspk on Linux / macOS.
// Force-included (-include spkcompat.h) by the Makefile; Windows builds never see it.
#ifndef _WIN32

#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <cstdarg>
#include <cwchar>
#include <cwctype>
#include <ctime>
#include <climits>
#include <cstdint>
#include <string>
#include <algorithm>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <utime.h>

#ifndef MAX_PATH
#define MAX_PATH PATH_MAX
#endif

// ---- Windows types used in headers (zip/unzip are Win32 only and are not built here) ----
typedef uint32_t DWORD;
typedef void* HANDLE;
typedef wchar_t TCHAR;
struct FILETIME { uint32_t dwLowDateTime; uint32_t dwHighDateTime; };
#define DECLARE_HANDLE(name) typedef struct name##__ { int unused; } *name

// ---- MSVC "secure" CRT ----
#define vswprintf_s(buf, n, fmt, ap) vswprintf((buf), (n), (fmt), (ap))
#define swprintf_s(buf, n, ...)      swprintf((buf), (n), __VA_ARGS__)
#define vsprintf_s(buf, n, fmt, ap)  vsnprintf((buf), (n), (fmt), (ap))
#define sprintf_s(buf, n, ...)       snprintf((buf), (n), __VA_ARGS__)
#define strcpy_s(d, n, s)            std::strncpy((d), (s), (n))
#define wcscpy_s(d, n, s)            std::wcsncpy((d), (s), (n))
#define _stricmp  strcasecmp
#define _strnicmp strncasecmp
#define _wcsicmp  wcscasecmp
#define _wcsnicmp wcsncasecmp
#define stricmp   strcasecmp
#define strnicmp  strncasecmp
#define wcsicmp   wcscasecmp
#define wcsnicmp  wcsncasecmp

// ---- low level file i/o ----
#ifndef O_BINARY
#define O_BINARY 0
#endif
#define _O_BINARY O_BINARY
#define _O_RDONLY O_RDONLY
#define _O_WRONLY O_WRONLY
#define _O_CREAT  O_CREAT
#define _O_TRUNC  O_TRUNC
#define _S_IWRITE S_IWUSR
#define _S_IREAD  S_IRUSR
#define _open  open
#define _close close
#define _read  read
#define _write write
#define _stat  stat

namespace spkcompat
{
	// Game folders come from Windows, where names aren't case sensitive ("T/" vs "t/", "PluginManager.dat"
	// vs "pluginmanager.dat"). When a path doesn't exist as written, each part is matched against the
	// existing entries ignoring (ASCII) case. Parts that don't exist yet are kept as given, so the same
	// lookup works for files about to be created. Set SPK_CASE_SENSITIVE=1 to turn this off.
	inline std::string resolveCase(const std::string& path)
	{
		if (path.empty() || access(path.c_str(), F_OK) == 0)
			return path;
		static const bool disabled = [] { const char* e = std::getenv("SPK_CASE_SENSITIVE"); return e && *e && *e != '0'; }();
		if (disabled)
			return path;

		const bool rooted = path[0] == '/';
		std::string result = rooted ? "/" : "";
		size_t pos = rooted ? 1 : 0;
		bool matching = true;
		while (pos <= path.size())
		{
			size_t next = path.find('/', pos);
			if (next == std::string::npos) next = path.size();
			std::string part = path.substr(pos, next - pos);
			pos = next + 1;
			if (part.empty())
				continue;

			std::string candidate = result + part;
			if (matching && part != "." && part != ".." && access(candidate.c_str(), F_OK) != 0)
			{
				matching = false;
				if (DIR* d = opendir(result.empty() ? "." : result.c_str()))
				{
					while (dirent* e = readdir(d))
					{
						if (strcasecmp(e->d_name, part.c_str()) == 0)
						{
							candidate = result + e->d_name;
							matching = true;
							break;
						}
					}
					closedir(d);
				}
			}
			result = candidate;
			if (pos <= path.size())
				result += "/";
		}
		return result;
	}

	// UTF-8 path from a wide path; '\' is treated as a separator, and the case is matched to existing files
	inline std::string narrow(const wchar_t* ws)
	{
		std::string out;
		if (!ws) return out;
		for (; *ws; ++ws)
		{
			unsigned long c = static_cast<unsigned long>(*ws);
			if (c == L'\\') c = L'/';
			if (c < 0x80) out += static_cast<char>(c);
			else if (c < 0x800) { out += static_cast<char>(0xC0 | (c >> 6)); out += static_cast<char>(0x80 | (c & 0x3F)); }
			else if (c < 0x10000) { out += static_cast<char>(0xE0 | (c >> 12)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
			else { out += static_cast<char>(0xF0 | (c >> 18)); out += static_cast<char>(0x80 | ((c >> 12) & 0x3F)); out += static_cast<char>(0x80 | ((c >> 6) & 0x3F)); out += static_cast<char>(0x80 | (c & 0x3F)); }
		}
		return resolveCase(out);
	}
	inline std::string narrow(const std::wstring& ws) { return narrow(ws.c_str()); }
}

inline int _waccess(const wchar_t* p, int mode) { return access(spkcompat::narrow(p).c_str(), mode); }
inline int waccess(const wchar_t* p, int mode) { return _waccess(p, mode); }
inline int _wstat(const wchar_t* p, struct stat* st) { return stat(spkcompat::narrow(p).c_str(), st); }
inline int _wmkdir(const wchar_t* p) { return mkdir(spkcompat::narrow(p).c_str(), 0755); }
inline int _wrmdir(const wchar_t* p) { return rmdir(spkcompat::narrow(p).c_str()); }
inline int _wrename(const wchar_t* a, const wchar_t* b) { return std::rename(spkcompat::narrow(a).c_str(), spkcompat::narrow(b).c_str()); }
#ifndef XSCRIPT_HAS_WREMOVE   // also provided by XScriptCompat.h when used from XScriptCompiler
inline int _wremove(const wchar_t* p) { return std::remove(spkcompat::narrow(p).c_str()); }
#endif
inline FILE* _wfopen(const wchar_t* p, const wchar_t* mode)
{
	std::string m;
	for (; *mode; ++mode) m += static_cast<char>(*mode);
	return std::fopen(spkcompat::narrow(p).c_str(), m.c_str());
}
inline int _wopen(const wchar_t* p, int flags, int perm = 0644) { return open(spkcompat::narrow(p).c_str(), flags, perm); }

#ifndef FILE_ATTRIBUTE_DIRECTORY
#define FILE_ATTRIBUTE_DIRECTORY 0x00000010
#endif
#ifndef FILE_ATTRIBUTE_ARCHIVE
#define FILE_ATTRIBUTE_ARCHIVE 0x00000020
#endif

#endif // !_WIN32
