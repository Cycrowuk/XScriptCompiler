#pragma once
// Thin, Qt-free wrapper around XScriptLib. Keeping every XScriptLib call in LibBridge.cpp stops the
// library's headers (pch.h, windows.h on Windows) from leaking into the Qt code.
#include <functional>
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
	};

	// Builds the data file in-process, exactly like `XScriptCompiler --builddata`. Everything the library prints
	// is sent to the sink. Only one build/view can run at a time (the library keeps global state).
	bool runBuild(const BuildRequest& req, const LineSink& sink);

	// The library's --viewdata summary of a .dat file (sections and counts)
	bool viewData(const std::wstring& datFile, const LineSink& sink);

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
