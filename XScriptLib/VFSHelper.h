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
std::wstring VFSHelper_ExtractFile(const wchar_t* vfsPath, const wchar_t* tempPath);
std::wstring VFSHelper_FindText(int lang, int page, int id);
bool         VFSHelper_TextExists(int lang, int page, int id);
// Read a file into a wchar_t buffer, unpacking .pck format if needed.
// Returns false on failure. Buffer is null-terminated on success.
bool         VFSHelper_ReadFile(const wchar_t* path, std::vector<wchar_t>& outBuffer);
// Compress a file in-place to .pck format if its path ends in .pck (case-insensitive).
// Returns true if the file was packed, or was not a .pck path (nothing to do).
// Returns false if it is a .pck path but packing failed.
bool         VFSHelper_CompressPck(const wchar_t* path);
