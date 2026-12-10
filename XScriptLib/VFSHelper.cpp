// VFSHelper.cpp — VirtualFileSystem wrapper
// Include only what we actually need from libspk, not the full spk.h umbrella.
// spk.h pulls in Packages.h which references unrar — we don't need that.

#include "pch.h"
#include "File.h"
#include "File_IO.h"
#include "CatFile.h"
#include "VirtualFileSystem.h"
#include "VFSHelper.h"
#include <set>

static SPK::CVirtualFileSystem* s_vfs = nullptr;
static std::set<int> s_loadedTextPages; // track which text pages have been loaded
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
		if (mod && mod[0])
			s_vfs->loadMod(Utils::WString(mod));
	}
}

void VFSHelper_SetAddon(const wchar_t* addon)
{
	if (s_vfs && addon && addon[0])
		s_vfs->setAddon(Utils::WString(addon));
}

bool VFSHelper_IsLoaded()
{
	return s_vfs != nullptr;
}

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
static void _ensureTextPage(int page)
{
	if (!s_vfs) return;
	if (s_loadedTextPages.find(page) == s_loadedTextPages.end())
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

bool VFSHelper_ReadFile(const wchar_t* path, std::vector<wchar_t>& outBuffer)
{
	// Read the raw bytes and detect PCK by content (PCK files are gzip, magic 1F 8B)
	// rather than by file extension, so relative paths / odd names can't defeat it.
	std::vector<unsigned char> raw;
	{
		std::ifstream in(std::wstring(path), std::ios::binary | std::ios::ate);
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

		// Trim trailing NUL padding, skip a UTF-8 BOM if present
		size_t begin = 0;
		while (unpackedSize > 0 && unpacked[unpackedSize - 1] == 0)
			unpackedSize--;
		if (unpackedSize >= 3 && unpacked[0] == 0xEF && unpacked[1] == 0xBB && unpacked[2] == 0xBF)
			begin = 3;

		// Is the content valid UTF-8? If so decode it, otherwise widen byte-by-byte (Latin-1)
		bool validUtf8 = true;
		for (size_t i = begin; i < unpackedSize && validUtf8; )
		{
			unsigned char c = unpacked[i];
			size_t n = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : ((c & 0xF8) == 0xF0) ? 4 : 0;
			if (n == 0 || i + n > unpackedSize) { validUtf8 = false; break; }
			for (size_t k = 1; k < n; k++)
				if ((unpacked[i + k] & 0xC0) != 0x80) { validUtf8 = false; break; }
			i += n;
		}

		outBuffer.clear();
		outBuffer.reserve(unpackedSize - begin + 1);
		for (size_t i = begin; i < unpackedSize; )
		{
			unsigned char c = unpacked[i];
			if (!validUtf8 || c < 0x80) { outBuffer.push_back(static_cast<wchar_t>(c)); i++; continue; }
			size_t n = ((c & 0xE0) == 0xC0) ? 2 : ((c & 0xF0) == 0xE0) ? 3 : 4;
			unsigned int cp = c & (0xFF >> (n + 1));
			for (size_t k = 1; k < n; k++)
				cp = (cp << 6) | (unpacked[i + k] & 0x3F);
			i += n;
			if (cp > 0xFFFF) // surrogate pair (wchar_t is 16-bit on Windows)
			{
				cp -= 0x10000;
				outBuffer.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
				outBuffer.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
			}
			else
				outBuffer.push_back(static_cast<wchar_t>(cp));
		}
		outBuffer.push_back(L'\0');
		delete[] unpacked;
	}
	else
	{
		// Plain XML — read as wide string via standard stream
		std::wifstream in(path);
		if (!in) return false;
		outBuffer.assign(std::istreambuf_iterator<wchar_t>(in), std::istreambuf_iterator<wchar_t>());
		outBuffer.push_back(L'\0');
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
		std::ifstream in(p, std::ios::binary | std::ios::ate);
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
		std::ofstream out(p, std::ios::binary | std::ios::trunc);
		if (out.is_open())
		{
			out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(newSize));
			ok = out.good();
		}
	}
	delete[] data;
	return ok;
}
