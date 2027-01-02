#pragma once

#include "pch.h"
#include <functional>

#define XSCRIPT_VERSION		"1.3.0"
#define XSCRIPT_VERSION_W	L"1.3.0"
//#define XSCRIPT_BETA

// Callback type for verbose logging. Set via setLogCallback().
// Called with a single wide-string message (no newline); the caller decides how to display it.
using LogCallback = std::function<void(const std::wstring&)>;

// Set the logging callback used by XScriptLib and the VFS helper.
// Pass a null/empty function to disable logging.
void setLogCallback(LogCallback cb);

// Scripts whose main() arguments list several types ("Integer|String $x") can only be written with one:
// false (default) = VALUE, true = the first listed type.
void setMultiTypeUsesFirst(bool useFirst);

// Progress of the long operations (reading the game XML, writing the data file, scanning script files), for programs that show it.
// task: "read-xml", "write-data" or "scan-scripts". The task is made of stepCount steps; stepIndex is the one in progress and current/total
// count the items done within it (total 0 = not known). detail names what is being worked on now. finished is set once when the task is complete.
// Called on the thread doing the work; keep the callback quick.
struct ProgressInfo
{
	std::wstring task;
	std::wstring detail;
	unsigned long stepIndex = 0, stepCount = 0;
	unsigned long current = 0, total = 0;
	bool finished = false;
};
using ProgressCallback = std::function<void(const ProgressInfo&)>;
std::vector<std::wstring> readXmlPhases();         // the names of the steps of the "read-xml" task, in order (stepIndex is the position in this list)
void setProgressCallback(ProgressCallback cb);      // an empty function turns it off
void xscriptLibProgress(const std::wstring& task, const std::wstring& detail, unsigned long stepIndex, unsigned long stepCount,
	unsigned long current = 0, unsigned long total = 0, bool finished = false);

// Internal helper — fires the current log callback with a message.
// Available to other translation units (e.g. ScriptDataReader) that
// want to emit verbose output without holding their own callback copy.
void xscriptLibLog(const std::wstring& msg);

// Sets the text file (.xml or .pck) that default texts from T(page, id, "text", ...) are written to
void setTextExportFile(const std::string& file);
void setTextExportFile(const std::wstring& file);   // an empty name turns the text export off

// Texts of the --text export, for programs that manage them (XScript Studio)
struct TextEntryInfo
{
	long page = 0;               // as written in the script (before the game's text prefix is added)
	long id = 0;
	std::wstring text;
	std::wstring file;           // where the compiler found it (T() call or #text line); empty for texts added with addExtraText
	int line = 0;
};
void clearCompiledTexts();                                  // forget the texts collected by the compiles so far
const std::vector<TextEntryInfo>& compiledTexts();          // the T() / #text texts exported by the compiles since clearCompiledTexts(), in compile order
void clearExtraTexts();
void addExtraText(long page, long id, const std::wstring& text);   // an additional text, written by exportExtraTexts()
bool exportExtraTexts();                                    // writes the additional texts to the --text file like the script texts (does nothing without one)
void addGlobalInclude(const std::string& file); // --include: file included at the start of every compiled script
void addGlobalInclude(const std::wstring& file);
const std::vector<std::wstring>& includedFiles();   // the files #included by the last compileScriptFile (resolved paths)
void clearGlobalIncludes();                     // forget all --include files (for programs that compile several times)
void addIncludeDir(const std::string& dir);      // --includedir: a folder searched for #include files, after the including file's folder and the working directory
void addIncludeDir(const std::wstring& dir);
bool setWarningAsError(const std::string& warning);   // --error:<warning>: a warning (number, name or "all") stops the compile; false for an unknown warning
bool setWarningAsError(const std::wstring& warning);
void clearWarningsAsErrors();
bool addIgnoredWarning(const std::string& warning);   // --ignoreWarning:<warning>: the warning (number, name or "all") is not reported in the whole compile, like #pragma warning disable
bool addIgnoredWarning(const std::wstring& warning);
void clearIgnoredWarnings();
void clearIncludeDirs();                        // forget all --includedir folders
// Every text of the game's text files (t/*.xml, .pck, in the .cat archives and extracted), for browsing. lang 0 = all languages loaded.
// dir is the game folder as for setGameDir() (with the addon folder when there is one), addon the addon folder's name ("" = none).
struct GameTextInfo
{
	int lang = 0;
	int page = 0;                // without the game's prefix, as written in scripts
	int id = 0;
	std::wstring text;           // as stored: {page,id} references are not resolved
	std::wstring comment;        // the (comments) taken out of the text
};
std::wstring extractGameFile(const std::wstring& dir, const std::wstring& addon, const std::wstring& vfsPath, const std::wstring& outPath);   // one file of the game archives (.cat/.dat) written to outPath; "" when it is not there
bool hasGameFileReader();   // true when this build can read the game's .cat/.dat files
bool loadGameTexts(const std::wstring& dir, const std::wstring& addon, int lang, std::vector<GameTextInfo>& out);   // false = no game archive reader or no texts
bool compileScriptFile(const std::string& filename, const std::string& out);
bool compileScriptFile(const std::wstring& filename, const std::wstring& out);
bool compileScriptFile(const std::string& filename, const std::string& out, const std::vector<std::string>& defines);
bool compileScriptFile(const std::wstring& filename, const std::wstring& out, const std::vector<std::wstring>& defines);

bool decompileScriptFile(const std::string& filename, const std::string& output);
bool decompileScriptFile(const std::wstring& filename, const std::wstring& output);
bool decompileScriptFile(const std::string& filename, const std::string& output, bool useNamespace);
bool decompileScriptFile(const std::wstring& filename, const std::wstring& output, bool useNamespace);

bool loadData(const std::wstring& dataFile);
bool loadData(const std::string& dataFile);

bool loadXmlData(const std::string& filename, const std::string& output);
bool loadXmlData(const std::wstring& filename, const std::wstring& output);

// Set the X3 game installation directory — used by --builddata to load
// game data files via the VirtualFileSystem instead of a local Data\ folder.
// Optionally load a mod on top of the base game filesystem.
void setGameDir(const std::wstring& dir, const std::wstring& mod = L"");

// VFS helpers — used by ScriptDataReader without needing spk.h.
std::wstring vfsExtractFile(const std::wstring& vfsPath, const std::wstring& tempPath);
bool vfsIsLoaded();
// Look up a text string by language/page/id from the VFS text database.
std::wstring vfsFindText(int lang, int page, int id);

// Scan a directory for .xs and .xml script files, extract argument/return type
// information from their function main() headers, and register the results in
// the loaded data, then re-save the .dat file. Call AFTER loadXmlData.
// Pass an empty workingDir to scan the current directory.
bool scanScriptFiles(const std::wstring& workingDir, const std::wstring& output);

// Scan multiple directories. Include an empty string to scan the current directory.
// Script names are deduplicated across all directories (.xs takes priority over .xml
// with the same base name, regardless of which directory each came from).
// The .dat is re-saved once after all directories are scanned.
bool scanScriptFiles(const std::vector<std::wstring>& dirs, const std::wstring& output);

// Script files that scanScriptFiles must skip (library scripts that are only #included by other scripts).
// A full path, or a path ending in the given name, matches; an entry ending in / or \ skips a whole folder. Pass an empty list to clear.
void setScanExcludes(const std::vector<std::wstring>& files);

bool exportUDL(const std::wstring& udlFile, const std::wstring& autoFile);
bool exportUDL(const std::string& udlFile, const std::string& autoFile);

// View the contents of a .dat file in human-readable form.
// filters: list of section names to display (raw names e.g. "GFUNC", or aliases
// e.g. "functions"). Empty = display all sections.
// Unknown names produce a warning and are skipped.
bool viewData(const std::wstring& dataFile, const std::vector<std::wstring>& filters = {}, bool verbose = false);
bool viewData(const std::string& dataFile, const std::vector<std::string>& filters = {}, bool verbose = false);
