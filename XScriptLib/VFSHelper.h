#pragma once
#include <string>
#include <vector>
#include <functional>

// Plain C++ interface to the VirtualFileSystem — no spk.h dependency.

// Optional logging callback — fires when VFS loads a text page.
// Pass an empty function to disable logging.
using VFSLogCallback = std::function<void(const std::wstring&)>;
void         VFSHelper_SetLogCallback(VFSLogCallback cb);

void         VFSHelper_SetDir(const wchar_t* dir, const wchar_t* mod = nullptr);
void         VFSHelper_SetAddon(const wchar_t* addon); // set the addon subdirectory (e.g. "addon2")
// Set the directory used for temporary extracted files (must exist; trailing separator optional).
// Call before VFSHelper_SetDir. Defaults to CPackages::tempDirectory() if not set.
void         VFSHelper_SetTempDir(const wchar_t* tempDir);
bool         VFSHelper_IsLoaded();
bool         VFSHelper_HasReader();   // true when this build can read the game's .cat/.dat files (libspk linked in)
std::wstring VFSHelper_ExtractFile(const wchar_t* vfsPath, const wchar_t* tempPath);
// Only the texts of this language are loaded from now on (the other languages are skipped, which makes loading a text page much faster).
// 0 = all languages. Call it once the language of the game is known, before the first text lookup.
void         VFSHelper_SetLanguage(int lang);
// Loads the text pages in as few passes over the text files as possible (instead of one pass per page, the first time each page is looked up).
// Pages close to each other are loaded together. progress(done, total) is called after each pass.
void         VFSHelper_PreloadTextPages(const std::vector<int>& pages, const std::function<void(size_t, size_t)>& progress = nullptr);
std::wstring VFSHelper_FindText(int lang, int page, int id);
// Every text of the game's text files (all pages), for the language (0 = all languages loaded). The texts are not kept: the lookups
// done by the compiler afterwards load their pages again. Returns false without a loaded game directory.
struct VFSTextEntry { int lang = 0; int page = 0; int id = 0; std::wstring text; std::wstring comment; };
bool         VFSHelper_LoadAllTexts(int lang, std::vector<VFSTextEntry>& out);
bool         VFSHelper_TextExists(int lang, int page, int id);
// Read a file into a wchar_t buffer, unpacking .pck format if needed.
// Returns false on failure. Buffer is null-terminated on success.
bool         VFSHelper_ReadFile(const wchar_t* path, std::vector<wchar_t>& outBuffer);
// Compress a file in-place to .pck format if its path ends in .pck (case-insensitive).
// Returns true if the file was packed, or was not a .pck path (nothing to do).
// Returns false if it is a .pck path but packing failed.
bool         VFSHelper_CompressPck(const wchar_t* path);
