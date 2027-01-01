#include "pch.h"
#include "VFSHelper.h"
#include <set>

#if XSCRIPT_HAS_VFS
#ifndef _WIN32
#include "spkcompat.h"   // libspk portability shims (from libspk/src)
#endif
#include "File.h"
#include "File_IO.h"
#include "CatFile.h"
#include "VirtualFileSystem.h"
#else
#include <zlib.h>
#endif

#if XSCRIPT_HAS_VFS
// VFSHelper.cpp — VirtualFileSystem wrapper
// Include only what we actually need from libspk, not the full spk.h umbrella.
// spk.h pulls in Packages.h which references unrar — we don't need that.


static SPK::CVirtualFileSystem* s_vfs = nullptr;
static std::set<int> s_loadedTextPages; // track which text pages have been loaded
static std::vector<std::pair<int, int>> s_loadedRanges; // page ranges loaded together by VFSHelper_PreloadTextPages
static int s_language = 0;
static std::wstring s_tempDir; // custom temp directory (empty = use CPackages default)
static VFSLogCallback s_vfsLog; // optional verbose logging callback

void VFSHelper_SetLogCallback(VFSLogCallback cb)
{
	s_vfsLog = cb;
}

void VFSHelper_SetTempDir(const wchar_t* tempDir)
{
	s_tempDir = tempDir ? tempDir : L"";
}

void VFSHelper_SetDir(const wchar_t* dir, const wchar_t* mod)
{
	if (!s_vfs)
		s_vfs = new SPK::CVirtualFileSystem();

	// Apply custom temp dir before loading so all extractions go there
	if (!s_tempDir.empty())
		s_vfs->setTempDir(Utils::WString(s_tempDir.c_str()));

	if (s_vfs->LoadFilesystem(Utils::WString(dir)))
	{
		s_loadedTextPages.clear(); // reset page cache for new filesystem
		s_loadedRanges.clear();
		if (mod && mod[0])
			s_vfs->loadMod(Utils::WString(mod));
	}
}

void VFSHelper_SetAddon(const wchar_t* addon)
{
	if (s_vfs && addon)   // an empty name turns the addon folder off
		s_vfs->setAddon(Utils::WString(addon));
}

bool VFSHelper_IsLoaded()
{
	return s_vfs != nullptr;
}

bool VFSHelper_HasReader() { return true; }

std::wstring VFSHelper_ExtractFile(const wchar_t* vfsPath, const wchar_t* tempPath)
{
	if (!s_vfs) return L"";
	Utils::WString result = s_vfs->extractGameFile(
		Utils::WString(vfsPath),
		Utils::WString(tempPath));
	if (result.empty()) return L"";
	return result.toStdWString();
}

// Ensure the text page is loaded into the VFS TextDB before lookup.
// updateTexts() is expensive so we only call it once per page.
static bool _pageLoaded(int page)
{
	if (s_loadedTextPages.find(page) != s_loadedTextPages.end()) return true;
	for (const auto& r : s_loadedRanges) if (page >= r.first && page <= r.second) return true;
	return false;
}

void VFSHelper_SetLanguage(int lang)
{
	if (!s_vfs) return;
	if (lang < 0) lang = 0;
	if (lang != s_language)
	{
		s_language = lang;
		s_loadedTextPages.clear();   // the pages have to be read again for the new language
		s_loadedRanges.clear();
	}
	s_vfs->setLanguage(lang);
}

void VFSHelper_PreloadTextPages(const std::vector<int>& pagesIn, const std::function<void(size_t, size_t)>& progress)
{
	if (!s_vfs) return;
	std::set<int> pages;
	for (int p : pagesIn) if (p > 0 && !_pageLoaded(p)) pages.insert(p);
	if (pages.empty()) return;
	// group the pages that are close to each other: one pass over the text files for each group
	std::vector<std::pair<int, int>> groups;
	for (int p : pages)
	{
		if (!groups.empty() && p - groups.back().second <= 100) groups.back().second = p;
		else groups.push_back({ p, p });
	}
	for (size_t i = 0; i < groups.size(); ++i)
	{
		if (s_vfsLog)
			s_vfsLog(L"VFS: loading text pages " + std::to_wstring(groups[i].first) + L" to " + std::to_wstring(groups[i].second));
		s_vfs->updateTexts(groups[i].first, groups[i].second);
		s_loadedRanges.push_back(groups[i]);
		if (progress) progress(i + 1, groups.size());
	}
}

static void _ensureTextPage(int page)
{
	if (!s_vfs) return;
	if (!_pageLoaded(page))
	{
		if (s_vfsLog)
		{
			std::wstring msg = L"VFS: loading text page " + std::to_wstring(page);
			s_vfsLog(msg);
		}
		s_vfs->updateTexts(page);
		s_loadedTextPages.insert(page);
	}
}

std::wstring VFSHelper_FindText(int lang, int page, int id)
{
	if (!s_vfs) return L"";
	_ensureTextPage(page);
	Utils::WString result = s_vfs->findText(lang, page, id);
	return result.empty() ? L"" : result.toStdWString();
}

bool VFSHelper_TextExists(int lang, int page, int id)
{
	if (!s_vfs) return false;
	_ensureTextPage(page);
	return s_vfs->textExists(lang, page, id);
}

bool VFSHelper_LoadAllTexts(int lang, std::vector<VFSTextEntry>& out)
{
	if (!s_vfs) return false;
	if (lang < 0) lang = 0;
	s_vfs->clearMods(true);          // start from empty text lists
	s_vfs->setLanguage(lang);        // other languages are skipped (0 = all)
	if (s_vfsLog) s_vfsLog(L"VFS: loading all texts");
	s_vfs->updateTexts(0, 0);        // page range 0..0 = no page filter
	s_vfs->updateModTexts(0, 0);
	s_vfs->forEachText([&out](int l, int p, int i, const Utils::WString& text, const Utils::WString& comment)
	{
		VFSTextEntry e;
		e.lang = l; e.page = p; e.id = i;
		e.text = text.empty() ? std::wstring() : text.toStdWString();
		e.comment = comment.empty() ? std::wstring() : comment.toStdWString();
		out.push_back(std::move(e));
	});
	// leave the file system as the compiler expects it: its pages are loaded again when they are looked up
	s_vfs->clearMods(true);
	s_loadedTextPages.clear();
	s_loadedRanges.clear();
	s_vfs->setLanguage(s_language);
	return true;
}

#else // !XSCRIPT_HAS_VFS ------------------------------------------------------------------
// No game archive access: --gamedir/--gamemod are unavailable and text lookups find nothing.
// PCK (gzip) reading and writing is done with zlib instead of libspk.

static VFSLogCallback s_vfsLog;
void VFSHelper_SetLogCallback(VFSLogCallback cb) { s_vfsLog = cb; }
void VFSHelper_SetTempDir(const wchar_t*) {}
void VFSHelper_SetDir(const wchar_t*, const wchar_t*) {}
void VFSHelper_SetAddon(const wchar_t*) {}
void VFSHelper_SetLanguage(int) {}
void VFSHelper_PreloadTextPages(const std::vector<int>&, const std::function<void(size_t, size_t)>&) {}
bool VFSHelper_IsLoaded() { return false; }
bool VFSHelper_HasReader() { return false; }
std::wstring VFSHelper_ExtractFile(const wchar_t*, const wchar_t*) { return L""; }
std::wstring VFSHelper_FindText(int, int, int) { return L""; }
bool VFSHelper_TextExists(int, int, int) { return false; }
bool VFSHelper_LoadAllTexts(int, std::vector<VFSTextEntry>&) { return false; }

// gzip data -> newly allocated buffer (delete[]), NULL on failure
static unsigned char* UnPCKData(unsigned char* data, size_t size, size_t* outSize)
{
	*outSize = 0;
	z_stream zs;
	std::memset(&zs, 0, sizeof(zs));
	if (inflateInit2(&zs, 15 + 16) != Z_OK) return nullptr; // gzip header
	std::vector<unsigned char> out;
	unsigned char chunk[16384];
	zs.next_in = data;
	zs.avail_in = static_cast<uInt>(size);
	int rc;
	do
	{
		zs.next_out = chunk;
		zs.avail_out = sizeof(chunk);
		rc = inflate(&zs, Z_NO_FLUSH);
		if (rc != Z_OK && rc != Z_STREAM_END) { inflateEnd(&zs); return nullptr; }
		out.insert(out.end(), chunk, chunk + (sizeof(chunk) - zs.avail_out));
	} while (rc != Z_STREAM_END && zs.avail_in > 0);
	inflateEnd(&zs);
	if (rc != Z_STREAM_END || out.empty()) return nullptr;

	unsigned char* result = new unsigned char[out.size()];
	std::memcpy(result, out.data(), out.size());
	*outSize = out.size();
	return result;
}

// raw data -> newly allocated gzip buffer (delete[]), NULL on failure
static unsigned char* PCKData(unsigned char* data, size_t size, size_t* outSize, bool)
{
	*outSize = 0;
	z_stream zs;
	std::memset(&zs, 0, sizeof(zs));
	if (deflateInit2(&zs, Z_BEST_COMPRESSION, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return nullptr;
	uLong bound = deflateBound(&zs, static_cast<uLong>(size));
	unsigned char* result = new unsigned char[bound];
	zs.next_in = data;
	zs.avail_in = static_cast<uInt>(size);
	zs.next_out = result;
	zs.avail_out = static_cast<uInt>(bound);
	int rc = deflate(&zs, Z_FINISH);
	if (rc != Z_STREAM_END) { deflateEnd(&zs); delete[] result; return nullptr; }
	*outSize = zs.total_out;
	deflateEnd(&zs);
	return result;
}

#endif // XSCRIPT_HAS_VFS

// Text bytes to wide characters: UTF-8 (a BOM is skipped); when the bytes are not valid UTF-8 each byte is widened (Latin-1).
static void VFSDecodeText(const unsigned char* data, size_t size, std::vector<wchar_t>& outBuffer)
{
	size_t begin = 0;
	if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF)
		begin = 3;
	bool validUtf8 = true;
	for (size_t i = begin; i < size && validUtf8; )
	{
		unsigned char c = data[i];
		size_t n = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : ((c & 0xF8) == 0xF0) ? 4 : 0;
		if (n == 0 || i + n > size) { validUtf8 = false; break; }
		for (size_t k = 1; k < n; k++)
			if ((data[i + k] & 0xC0) != 0x80) { validUtf8 = false; break; }
		i += n;
	}
	outBuffer.clear();
	outBuffer.reserve(size - begin + 1);
	for (size_t i = begin; i < size; )
	{
		unsigned char c = data[i];
		if (!validUtf8 || c < 0x80) { outBuffer.push_back(static_cast<wchar_t>(c)); i++; continue; }
		size_t n = ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : 4;
		unsigned int cp = c & (0xFF >> (n + 1));
		for (size_t k = 1; k < n; k++)
			cp = (cp << 6) | (data[i + k] & 0x3F);
		i += n;
		if (cp > 0xFFFF && sizeof(wchar_t) == 2) // surrogate pair (wchar_t is 16-bit on Windows)
		{
			cp -= 0x10000;
			outBuffer.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
			outBuffer.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
		}
		else
			outBuffer.push_back(static_cast<wchar_t>(cp));
	}
	outBuffer.push_back(L'\0');
}

bool VFSHelper_ReadFile(const wchar_t* path, std::vector<wchar_t>& outBuffer)
{
	// Read the raw bytes and detect PCK by content (PCK files are gzip, magic 1F 8B)
	// rather than by file extension, so relative paths / odd names can't defeat it.
	std::vector<unsigned char> raw;
	{
		std::ifstream in(XS_PATH(std::wstring(path)), std::ios::binary | std::ios::ate);
		if (!in.is_open()) return false;
		std::streamsize sz = in.tellg();
		if (sz <= 0) return false;
		in.seekg(0, std::ios::beg);
		raw.resize(static_cast<size_t>(sz));
		if (!in.read(reinterpret_cast<char*>(raw.data()), sz)) return false;
	}

	if (raw.size() >= 2 && raw[0] == 0x1F && raw[1] == 0x8B)
	{
		size_t unpackedSize = 0;
		unsigned char* unpacked = UnPCKData(raw.data(), raw.size(), &unpackedSize);
		if (!unpacked || !unpackedSize) { delete[] unpacked; return false; }

		// Trim trailing NUL padding, then decode (UTF-8, or Latin-1 when it is not valid UTF-8)
		while (unpackedSize > 0 && unpacked[unpackedSize - 1] == 0)
			unpackedSize--;
		VFSDecodeText(unpacked, unpackedSize, outBuffer);
		delete[] unpacked;
	}
	else
	{
		// Plain XML: decode the bytes the same way (a wide stream would use the ANSI code page and garble UTF-8 such as Russian)
		size_t n = raw.size();
		while (n > 0 && raw[n - 1] == 0) n--;
		VFSDecodeText(raw.data(), n, outBuffer);
	}
	return true;
}

bool VFSHelper_CompressPck(const wchar_t* path)
{
	// Only applies to paths ending in .pck (case-insensitive)
	std::wstring p(path);
	if (p.size() < 4) return true;
	std::wstring ext = p.substr(p.size() - 4);
	for (auto& c : ext) c = static_cast<wchar_t>(towlower(c));
	if (ext != L".pck") return true;

	std::vector<unsigned char> raw;
	{
		std::ifstream in(XS_PATH(p), std::ios::binary | std::ios::ate);
		if (!in.is_open()) return false;
		std::streamsize sz = in.tellg();
		if (sz <= 0) return false;
		in.seekg(0, std::ios::beg);
		raw.resize(static_cast<size_t>(sz));
		if (!in.read(reinterpret_cast<char*>(raw.data()), sz)) return false;
	}

	// Already packed (gzip magic) — leave it alone
	if (raw.size() >= 2 && raw[0] == 0x1F && raw[1] == 0x8B)
		return true;

	size_t newSize = 0;
	unsigned char* data = PCKData(raw.data(), raw.size(), &newSize, false);
	if (!data || !newSize) { delete[] data; return false; }

	bool ok = false;
	{
		std::ofstream out(XS_PATH(p), std::ios::binary | std::ios::trunc);
		if (out.is_open())
		{
			out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(newSize));
			ok = out.good();
		}
	}
	delete[] data;
	return ok;
}
