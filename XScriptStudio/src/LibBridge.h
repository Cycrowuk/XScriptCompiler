#pragma once
// Thin, Qt-free wrapper around XScriptLib. Keeping every XScriptLib call in LibBridge.cpp stops the
// library's headers (pch.h, windows.h on Windows) from leaking into the Qt code.
#include <atomic>
#include <functional>
#include <memory>
#include <map>
#include <string>
#include <vector>

namespace bridge
{
	// receives one line of library output (no trailing newline)
	using LineSink = std::function<void(const std::wstring&)>;

	struct BuildRequest
	{
		std::wstring gameXml;                 // the game data xml (--builddata)
		std::wstring output;                  // the .dat to write (--out)
		std::wstring gameDir;                 // optional: X3 install directory (--gamedir)
		std::wstring gameMod;                 // optional: mod folder inside it (--gamemod)
		bool scanScripts = false;             // --scan_scripts
		std::vector<std::wstring> scanDirs;   // --working (several allowed)
		std::vector<std::wstring> excludes;   // --exclude: script files (library scripts) not to scan
		bool verbose = false;                 // --verbose
		std::wstring languageFile;            // --language:<file.json>: its compiler texts are put into the data file (they replace the xml's)
	};

	// Builds the data file in-process, exactly like `XScriptCompiler --builddata`. Everything the library prints
	// is sent to the sink. Only one build/view can run at a time (the library keeps global state).
	// The steps of a build and how far each has got. Every step is announced first (Waiting), then Running with a fraction, then Done or Failed.
	struct BuildProgress
	{
		enum State { Waiting, Running, Done, Failed };
		std::wstring id;        // game, read, write, scan, rewrite; read.0, read.1 ... are the parts of the read step
		std::wstring parent;    // the step this one is a part of (empty for a main step)
		std::wstring title;     // e.g. "Reading the game XML"
		State state = Waiting;
		std::wstring detail;    // what is being worked on now (a section name, a script file)
		double fraction = 0;    // 0..1 within the step; < 0 = not known (the game directory is loaded in one go)
	};
	using BuildProgressFn = std::function<void(const BuildProgress&)>;
	bool runBuild(const BuildRequest& req, const LineSink& sink, const BuildProgressFn& progress = nullptr);

	struct CompileText { long page = 0, id = 0; std::wstring text, file; int line = 0; };   // a text exported with --text (page as written in the script)
	struct CompileRequest
	{
		std::wstring dataFile;                 // the .dat to compile against
		std::vector<std::wstring> files;       // the .xs files to compile
		std::map<std::wstring, std::wstring> outExt;   // script file -> output extension ("xml" / "pck"); missing = xml
		std::wstring outDir;                   // compiled .xml files are written here (created when missing)
		std::vector<std::wstring> scanDirs;    // script folders scanned (in memory) so call() can be type-checked
		std::vector<std::wstring> excludes;    // library files the scan skips
		std::vector<std::wstring> defines;     // --define symbols
		std::vector<std::wstring> includes;    // --include files, added to every script
		std::vector<std::wstring> includeDirs; // --includedir folders searched for #include files
		std::vector<std::wstring> errorWarnings;   // --error:<warning>: these warnings stop the compile (number, name or all)
		std::vector<std::wstring> ignoreWarnings;  // --ignoreWarning:<warning>: these warnings are not reported
		std::vector<CompileText> extraTexts;   // additional texts written to textFile after the scripts
		std::shared_ptr<std::atomic<bool>> cancel;   // set to true (from any thread) to stop after the file being compiled
		std::wstring textFile;                 // --text: game text file (.xml / .pck) the default texts are written to; empty = none
	};
	// what the compiler said about one file
	struct CompileMessage
	{
		bool error = false;
		std::wstring text;               // the message with its location, then any source line / caret lines after a '\n'
		int code = 0;                    // the [#N] number
		std::wstring file, message;      // where (as the compiler printed it) and the message alone
		int line = 0, column = 0;        // 1-based; 0 = not given
	};
	struct CompileFileResult { bool ok = false; int errors = 0, warnings = 0; std::vector<CompileMessage> messages; std::vector<CompileText> texts; std::vector<std::wstring> includedFiles; };
	// progress: (index starting at 0, total, file, false before the file / true afterwards, the result - only meaningful when done). Called from the calling thread.
	using CompileProgress = std::function<void(int index, int total, const std::wstring& file, bool done, const CompileFileResult& result)>;
	// Compiles the files in-process like `--load_data <dat> --compile <files> --outdir <dir>`. Returns the number of failed files, or -1 when
	// the data file could not be loaded. Library output goes to the sink.
	int runCompile(const CompileRequest& req, const LineSink& sink, const CompileProgress& progress);

	// decompiling: compiled scripts (.xml / .pck) back to .xs source, written to outDir as <name>.xs
	struct DecompileRequest
	{
		std::wstring dataFile;                 // the .dat the scripts were made for
		std::vector<std::wstring> files;       // the compiled scripts
		std::wstring outDir;                   // must exist
		bool useNamespace = false;             // --usenamespace
	};
	struct DecompileFileResult { bool ok = false; std::wstring output, message; };   // message: why it failed (the library's output)
	using DecompileProgress = std::function<void(int index, int total, const std::wstring& file, bool done, const DecompileFileResult& result)>;
	int runDecompile(const DecompileRequest& req, const LineSink& sink, const DecompileProgress& progress);   // number of failures, -1 = could not start

	// Reads a compiled script (.xml, or a gzip-packed .pck) as text; false when it cannot be read
	std::wstring extractGameFile(const std::wstring& gameDir, const std::wstring& addon, const std::wstring& vfsPath, const std::wstring& outPath);   // "" when it is not in the game
	bool compressPck(const std::wstring& file);   // packs a plain file ending in .pck (gzip); a file that is already packed is left alone
	bool readCompiledScript(const std::wstring& file, std::wstring& text);

	// The library's --viewdata summary of a .dat file (sections and counts)
	bool viewData(const std::wstring& datFile, const LineSink& sink);

	// Every text of the game's text files (the Game Texts page); text and comment are UTF-8
	struct GameText { int lang = 0, page = 0, id = 0; std::string text, comment; };
	struct GameTextsRequest { std::wstring gameDir; std::wstring addon; int language = 0; };   // language 0 = all
	bool loadGameTexts(const GameTextsRequest& req, std::vector<GameText>& out, std::string& error, const LineSink& sink);

	// ── Data file snapshot (View Data page) ─────────────────────────────────────────────────────────
	// A plain copy of what is in a .dat file, with all text converted to UTF-8, so the Qt code never touches the library's types.
	struct ArgInfo { std::string pardef, pardefName, description, constGroup; bool scriptCheck = false; };
	struct CommandInfo
	{
		unsigned id = 0;
		std::string name, kind /*global|object*/, group, signature, description, example, commandText, returns, returnStyle, refTypes;
		std::vector<ArgInfo> args;
		std::vector<std::string> aliases;
		std::vector<unsigned> categories;
	};
	struct CategoryInfo { unsigned id = 0, parent = 0; std::string name; int count = 0, total = 0; };   // count = direct commands, total = with sub-categories
	struct ConstantInfo { std::string name, group, groupDesc, value, type, description, source; };
	struct PropertyInfo { std::string name, type, getter, setter, description; unsigned getterId = 0, setterId = 0; };
	struct ScriptArgInfo { std::string name, type, description; };
	struct ScriptInfo { std::string name, description, returns; bool fromXs = false; std::vector<ScriptArgInfo> args; };
	struct DataTypeInfo { std::string code, name, description, prefix; bool isObject = false; };
	struct WareInfo { std::string code, name, description; };
	struct ParDefInfo { std::string code, name, description, accepts; };
	struct MacroInfo { std::string name, args; bool hasBlock = false; };
	struct DataSnapshot
	{
		std::string gameId, gameName, gameDir;
		std::vector<CommandInfo> commands;
		std::vector<CategoryInfo> categories;
		std::vector<ConstantInfo> constants;
		std::vector<PropertyInfo> properties;
		std::vector<ScriptInfo> scripts;
		std::vector<DataTypeInfo> dataTypes;
		std::vector<WareInfo> wares;
		std::vector<ParDefInfo> parDefs;
		std::vector<MacroInfo> macros;
	};
	// Loads a .dat into `out`. On failure returns false and fills `error`. Library output goes to the sink.
	bool loadSnapshot(const std::wstring& datFile, DataSnapshot& out, std::string& error, const LineSink& sink);

	bool hasGameArchiveSupport();             // true when built with libspk (--gamedir / --gamemod usable)
	std::string libraryVersion();
}
