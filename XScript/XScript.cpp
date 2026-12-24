// XScript.cpp : This file contains the 'main' function. Program execution begins and ends there.
//

#include <iostream>
#include <sstream>
#include <cerrno>
#ifdef _WIN32
#include <windows.h>
#endif
#include "../XScriptLib/XScriptCompat.h"
#ifndef _WIN32
#include <sys/stat.h>
#endif

#include "../XScriptLib/XScriptLib.h"
#ifdef _WIN32
#include <BaseParse.cpp>
#else
#include <BaseParse.h>
#endif

#pragma warning(disable:4996)

// --outdir helpers ---------------------------------------------------------------------------

static bool isAbsolutePath(const std::string& p)
{
    if (p.empty())
        return false;
    if (p[0] == '/' || p[0] == '\\')
        return true;
    return p.size() > 1 && p[1] == ':'; // C:\...
}

// Creates the directory and any missing parents, returns false if it could not be created
static bool makeDirectories(const std::string& dir)
{
    std::string path;
    for (size_t i = 0; i <= dir.size(); ++i)
    {
        if (i == dir.size() || dir[i] == '/' || dir[i] == '\\')
        {
            if (!path.empty() && path != "." && path != ".." && !(path.size() == 2 && path[1] == ':'))
            {
#ifdef _WIN32
                if (!CreateDirectoryA(path.c_str(), NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
                    return false;
#else
                if (mkdir(path.c_str(), 0777) != 0 && errno != EEXIST)
                    return false;
#endif
            }
        }
        if (i < dir.size())
            path += dir[i];
    }
    return true;
}

int main(int argc, char *argv[])
{
    std::cout << "XScript Compiler V" << XSCRIPT_VERSION;
#ifdef XSCRIPT_BETA
    std::cout << " (BETA)";
#endif
    std::cout << std::endl;

    std::map<std::string, std::string> commands;
    std::vector<std::string> workingDirs; // collected separately — --working may appear multiple times
    std::vector<std::string> includeFiles; // collected separately — --include may appear multiple times
    std::vector<std::string> dataFilters; // collected separately — --data: may appear multiple times

    std::string currentCmd;
    std::stringstream currentRest;
    for (int i = 1; i < argc; i++)
    {
        std::string str(argv[i]);

        if (str.substr(0, 2) == "--")
        {
            if (!currentCmd.empty())
            {
                // Flush previous command — multi-value flags handled separately
                if (currentCmd == "working")
                {
                    std::string val = currentRest.str();
                    if (!val.empty())
                        workingDirs.push_back(val);
                }
                else if (currentCmd == "include")
                {
                    std::string val = currentRest.str();
                    if (!val.empty())
                        includeFiles.push_back(val);
                }
                else if (currentCmd.substr(0, 5) == "data:")
                {
                    // already captured at parse time — nothing to flush
                }
                else
                    commands[currentCmd] = currentRest.str();
            }
            currentCmd = str.substr(2);
            currentRest.str(std::string());

            // --data:SECTION captured immediately (value is the suffix, no separate arg)
            if (currentCmd.substr(0, 5) == "data:")
            {
                std::string section = currentCmd.substr(5);
                if (!section.empty())
                    dataFilters.push_back(section);
                currentCmd.clear();
            }
        }
        else if (!currentCmd.empty())
        {
            if (!currentRest.str().empty())
                currentRest << " ";
            currentRest << str;
        }
        else
        {
            std::cout << "Syntax error: " << str << std::endl;
            return 1;
        }
    }

    if (!currentCmd.empty())
    {
        if (currentCmd == "working")
        {
            std::string val = currentRest.str();
            if (!val.empty())
                workingDirs.push_back(val);
        }
        else if (currentCmd == "include")
        {
            std::string val = currentRest.str();
            if (!val.empty())
                includeFiles.push_back(val);
        }
        else
            commands[currentCmd] = currentRest.str();
    }

    std::string exe = argv[0];
    auto pos = exe.find_last_of('\\');
    if (pos != std::string::npos)
        exe = exe.substr(pos + 1);

    if (commands.empty() && dataFilters.empty())
    {
        std::cout << "Syntax:" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> [--out <my.script.xml>] [--outdir <dir>]" << std::endl;
        std::cout << "\t\t - --out is optional: without it the input name with the extension changed (.xml / .xs) is saved in the current directory" << std::endl;
        std::cout << "\t\t - --outdir <dir> is the destination directory (created if missing); used together with --out the two are combined" << std::endl;
        std::cout << "\t\t - Compiles an XScript file into a game script" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <my.script.xml> --define:MYSYMBOL" << std::endl;
        std::cout << "\t\t - Compiles with a pre-defined symbol (multiple --define:NAME arguments supported)" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --decompile <my.script.xml> [--out <out.XScript>]" << std::endl;
        std::cout << "\t\t - Decompiles a game script file into an XScript file" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --decompile <my.script.xml> --out <out.XScript> --usenamespace" << std::endl;
        std::cout << "\t\t - Decompiles using namespace syntax (e.g. Utils::random instead of random, race::Argon instead of Argon)" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <my.script.xml> --multitype first" << std::endl;
        std::cout << "\t\t - For 'function main(Integer|String $x)': MSCI allows one type per argument, so the script is written" << std::endl;
        std::cout << "\t\t   with VALUE (default, --multitype value) or with the first listed type (--multitype first)" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat>" << std::endl;
        std::cout << "\t\t - Builds a game data file from an xml reference" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --gamedir <path>" << std::endl;
        std::cout << "\t\t - Loads game data directly from the X3 installation directory" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --gamedir <path> --gamemod <mod>" << std::endl;
        std::cout << "\t\t - Loads game data from the installation directory with a mod applied" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --scan_scripts" << std::endl;
        std::cout << "\t\t - Builds data file and scans script files for argument/return type definitions" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --gamedir <path> --scan_scripts" << std::endl;
        std::cout << "\t\t - Also scans gamedir/scripts automatically (current directory always included)" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --scan_scripts --working <dir> [--working <dir2> ...]" << std::endl;
        std::cout << "\t\t - Also scans each specified directory (current directory always included with --scan_scripts)" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> [--gamedir <path>] --verbose" << std::endl;
        std::cout << "\t\t - Prints verbose output: files used, section counts, commandText stats" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <out.xml> --include <lib.xs> [--include <lib2.xs> ...]" << std::endl;
        std::cout << "\t\t - Includes the file in every compiled script, as if each script started with #include \"<lib.xs>\"" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <my.XScript> --out <out.xml> --text <0001-L044.xml|.pck>" << std::endl;
        std::cout << "\t\t - Writes the default texts of T(page, id, \"text\", ...) calls into the text file (created if missing, entries added or replaced)" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --exportudl" << std::endl;
        std::cout << "\t\t - Exports notepad++ User Defined Language file" << std::endl;
        std::cout << "\t" << exe << " --viewdata <data.dat>" << std::endl;
        std::cout << "\t\t - Dumps the contents of a data file in human-readable form" << std::endl;
        std::cout << "\t" << exe << " --viewdata <data.dat> --data:SECTION [--data:SECTION ...]" << std::endl;
        std::cout << "\t\t - Dumps only the specified section(s). Raw names: GAMEDATA, DATATYPE, PARDEF," << std::endl;
        std::cout << "\t\t   WARES, CONSTGROUP, CONSTANTNS, CONSTANTS, OBJCMDS, GFUNC, GALIAS, NSFUNC," << std::endl;
        std::cout << "\t\t   OFUNC, SFUNC, SPECIALKEY, OTFUNC, RACES, PROPERTIES, CUSTOM, MACRO, SCRIPTS, CATEGORY" << std::endl;
        std::cout << "\t\t   Aliases: functions, datatypes, constants, constgroups, pardefs," << std::endl;
        std::cout << "\t\t            properties, macros, scripts, wares, races, gamedata" << std::endl;
        std::cout << "\t" << exe << " --viewdata <data.dat> --data:scripts --verbose" << std::endl;
        std::cout << "\t\t - Scripts list shows names only; --verbose adds return types and arguments" << std::endl;
        return 0;
    }

    //--load_data XScript_X3FL.dat --out decompile.XScript --decompile d:/x/x3 Terran Conflict/addon2/scripts/plugin.property.menu.xml
    //--load_data XScript_X3FL.dat --compile decompile.XScript --out d:/test.xml
    //--load_data Data/XScript_X3FL.dat --compile script.XScript --out compiled.xml
    try
    {
        enum class CommandType
        {
            None,
            Compile,
            Decompile,
            BuildData,
            ExportUDL,
            ViewData,
        };

        bool outputNeeded = false;
        std::string output;
        std::string outputDir;  // --outdir: destination directory, combined with --out
        std::string file;
        std::string data = "default_data.dat";
        // workingDirs collected above from --working (may appear multiple times)
        std::string gameDir;    // --gamedir: X3 game installation directory
        std::string gameMod;    // --gamemod: mod to load into the VFS
        bool scanScripts = false; // --scan_scripts: enable script file scanning in builddata
        bool verbose = false;    // --verbose: detailed output (builddata progress, viewdata script details)
        CommandType type = CommandType::None;
        CommandType setType = CommandType::None;
        std::vector<std::string> defines;
        bool useNamespace = false;
        bool multiTypeFirst = false; // --multitype first|value: how "Integer|String $x" arguments are written

        for (auto itr = commands.begin(); itr != commands.end(); itr++)
        {
            if (itr->first == "load_data")
                data = itr->second;
            else if (itr->first == "out")
                output = itr->second;
            else if (itr->first == "outdir")
                outputDir = itr->second;
            else if (itr->first == "gamedir")
                gameDir = itr->second;
            else if (itr->first == "gamemod")
                gameMod = itr->second;
            else if (itr->first == "text")
                setTextExportFile(itr->second);
            else if (itr->first == "include")
                ; // collected above
            else if (itr->first == "scan_scripts")
                scanScripts = true;
            else if (itr->first == "verbose")
                verbose = true;
            else if (itr->first.substr(0, 7) == "define:")
            {
                // --define:NAME  — pre-define a symbol for #ifdef use
                std::string defineName = itr->first.substr(7);
                if (!defineName.empty())
                    defines.push_back(defineName);
                else
                    std::cout << "Warning: --define: requires a symbol name, e.g. --define:MYSYMBOL" << std::endl;
            }
            else if (itr->first == "compile")
            {
                outputNeeded = true;
                setType = CommandType::Compile;
                file = itr->second;
            }
            else if (itr->first == "usenamespace")
            {
                useNamespace = true;
            }
            else if (itr->first == "multitype")
            {
                if (itr->second == "first")
                    multiTypeFirst = true;
                else if (itr->second == "value" || itr->second.empty())
                    multiTypeFirst = false;
                else
                    std::cout << "Warning: --multitype expects 'first' or 'value', got '" << itr->second << "' - using value" << std::endl;
            }
            else if (itr->first == "decompile")
            {
                outputNeeded = true;
                setType = CommandType::Decompile;
                file = itr->second;
            }
            else if (itr->first == "builddata")
            {
                outputNeeded = true;
                setType = CommandType::BuildData;
                file = itr->second;
            }
            else if (itr->first == "exportudl")
            {
                outputNeeded = false;
                setType = CommandType::ExportUDL;
                file = itr->second;
            }
            else if (itr->first == "viewdata")
            {
                outputNeeded = false;
                setType = CommandType::ViewData;
                file = itr->second;
            }

            if (setType != CommandType::None)
            {
                if (type != CommandType::None)
                {
                    std::cout << "Syntax Error, command mistach '--" << itr->first << ", command type already specificed" << std::endl;
                    return 1;
                }
                type = setType;
                setType = CommandType::None;
            }
        }

        if (type == CommandType::None)
        {
            std::cout << "Syntax Error: missing command type" << std::endl;
            return 1;
        }
        setMultiTypeUsesFirst(multiTypeFirst);
        // --out is optional for --compile / --decompile: the input's file name with the extension
        // changed (.xml when compiling, .xs when decompiling), saved in the current directory
        if ((type == CommandType::Compile || type == CommandType::Decompile) && output.empty() && !file.empty())
        {
            std::string name = file;
            size_t slash = name.find_last_of("/\\");
            if (slash != std::string::npos)
                name = name.substr(slash + 1);
            size_t dot = name.find_last_of('.');
            if (dot != std::string::npos && dot > 0)
                name = name.substr(0, dot);
            output = name + (type == CommandType::Compile ? ".xml" : ".xs");
            // saved in the --outdir directory when given, the current directory otherwise (joined below)

            if (outputDir.empty() && output == file)
            {
                std::cout << "Syntax Error, the default output file would overwrite the input file, use --out <filename>" << std::endl;
                return 1;
            }
        }
        // --outdir: the output goes in that directory (created when missing). With --out as well the
        // two are combined: --outdir build --out sub/a.xml writes build/sub/a.xml
        if (!outputDir.empty() && !output.empty() && outputNeeded)
        {
            if (isAbsolutePath(output))
            {
                std::cout << "Warning: --out '" << output << "' is an absolute path, --outdir is ignored" << std::endl;
            }
            else
            {
                char last = outputDir[outputDir.size() - 1];
                if (last != '/' && last != '\\')
                    outputDir += '/';
                output = outputDir + output;
            }
        }
        else if (!outputDir.empty() && output.empty() && outputNeeded)
        {
            std::cout << "Syntax Error, --outdir needs a file name, use --out <filename>" << std::endl;
            return 1;
        }
        if (outputNeeded && !output.empty() && !outputDir.empty())
        {
            size_t slash = output.find_last_of("/\\");
            if (slash != std::string::npos && !makeDirectories(output.substr(0, slash)))
            {
                std::cout << "Error: could not create the output directory '" << output.substr(0, slash) << "'" << std::endl;
                return 1;
            }
        }
        if (outputNeeded && output.empty())
        {
            std::cout << "Syntax Error, missing output file, use --out <filename>" << std::endl;
            return 1;
        }

#ifdef _DEBUG
       //loadXmlData("XML/x3fl_up.xml", data);
#endif
        if (type != CommandType::BuildData && type != CommandType::ViewData)
        {
            std::cout << "Loading data file: " << data << "...  ";
            if (!loadData(data))
            {
                std::cout << "FAILED" << std::endl;
                std::cout << "  Note: if the data file was built with an older version of XScriptCompiler," << std::endl;
                std::cout << "  please rebuild it using: --builddata <x3fl.xml> --out <data.dat>" << std::endl;
                return 1;
            }
            std::cout << "OK" << std::endl;

            // For compile, scan scripts in the same directory as the source file
            // (memory-only — no re-save of the .dat) so call() type-checking works.
            if (type == CommandType::Compile && !file.empty())
            {
                std::string scriptDir = file;
                size_t sep = scriptDir.find_last_of("/\\");
                if (sep != std::string::npos)
                    scriptDir = scriptDir.substr(0, sep + 1);
                else
                    scriptDir = "";

                std::wstring wscanDir(scriptDir.begin(), scriptDir.end());
                scanScriptFiles(wscanDir, L""); // empty output = memory-only, no re-save
            }
        }

        for (const auto& inc : includeFiles)
            addGlobalInclude(inc);

        switch (type)
        {
        case CommandType::Compile:
            std::cout << "Compiling script: " << file << "...  ";
            if (!compileScriptFile(file, output, defines))
            {
#ifdef _DEBUG
                if (BaseParse::_DEBUG_COUNT != 0)
                {
                    int debug = 1;
                }
#endif
                std::cout << "FAILED" << std::endl;
                return 1;
            }
            std::cout << "OK" << std::endl;
            std::cout << "\tScript file: " << output << " has been written" << std::endl;
#ifdef _DEBUG
            if (BaseParse::_DEBUG_COUNT != 0)
            {
                int debug = 1;
            }
#endif
            break;
        case CommandType::Decompile:
            std::cout << "Decompiling script: " << file << "...  ";
            if (!decompileScriptFile(file, output, useNamespace))
            {
                std::cout << "FAILED" << std::endl;
                return 1;
            }
            std::cout << "OK" << std::endl;
            std::cout << "\tXScript file: " << output << " has been written" << std::endl;
            break;
        case CommandType::BuildData:
            std::cout << "Building new data file: " << file << "...  ";

            // Set up verbose logging callback before any work begins
            if (verbose)
            {
                setLogCallback([](const std::wstring& msg)
                {
                    std::wcout << L"\t" << msg << std::endl;
                });
                std::cout << std::endl; // start verbose output on its own line
            }

            // If a game directory is provided, initialise the VirtualFileSystem
            // so ScriptDataReader can extract game data files directly from it
#if !XSCRIPT_HAS_VFS
            if (!gameDir.empty())
            {
                std::cout << std::endl << "\tWarning: --gamedir/--gamemod are not supported in this build (no game archive reader)." << std::endl
                          << "\t         Game data will be read from a Data folder next to the data XML instead." << std::endl;
                gameDir.clear();
                gameMod.clear();
            }
#endif
            if (!gameDir.empty())
            {
                // Resolve to an absolute path so libspk's VFS always gets an
                // unambiguous base directory regardless of the caller's CWD.
                char absGameDir[MAX_PATH];
                if (_fullpath(absGameDir, gameDir.c_str(), MAX_PATH))
                    gameDir = absGameDir;

                std::wstring wgameDir(gameDir.begin(), gameDir.end());
                std::wstring wgameMod(gameMod.begin(), gameMod.end());
                setGameDir(wgameDir, wgameMod);
                std::cout << std::endl << "\tGame directory: " << gameDir << std::endl;
                if (!gameMod.empty())
                    std::cout << "\tGame mod: " << gameMod << std::endl;
            }

            if (!loadXmlData(file, output))
            {
                std::cout << "FAILED" << std::endl;
                return 1;
            }
            std::cout << "OK" << std::endl;
            std::cout << "\tData file: " << output << " has been written" << std::endl;

            // Scan script files for argument/return type information
            // Only runs when --scan_scripts is specified.
            // Always includes the current directory; --working adds extra directories.
            // If --gamedir was provided, also scans gamedir/scripts automatically.
            if (scanScripts)
            {
                // Build the directory list: current dir (L"") first, then each --working dir
                std::vector<std::wstring> scanDirs;
                scanDirs.push_back(L""); // current directory
                for (const auto& d : workingDirs)
                    scanDirs.push_back(std::wstring(d.begin(), d.end()));

                // If a game directory was specified, automatically include gamedir/scripts
                std::string gameDirScripts;
                if (!gameDir.empty())
                {
                    gameDirScripts = gameDir;
                    if (gameDirScripts.back() != '/' && gameDirScripts.back() != '\\')
                        gameDirScripts += '/';
                    gameDirScripts += "scripts";
                    scanDirs.push_back(std::wstring(gameDirScripts.begin(), gameDirScripts.end()));
                }

                std::wstring woutput(output.begin(), output.end());

                std::cout << "Scanning script files in: current directory";
                for (const auto& d : workingDirs)
                    std::cout << ", " << d;
                if (!gameDirScripts.empty())
                    std::cout << ", " << gameDirScripts;
                std::cout << "..." << std::endl;

                if (!scanScriptFiles(scanDirs, woutput))
                    std::cout << "\tWarning: script scan failed or no scripts found." << std::endl;
                else
                    std::cout << "\tScript definitions written to: " << output << std::endl;
            }
            break;
        case CommandType::ExportUDL:
            std::cout << "Building new notepad++ User Defined Language file: " << file << "...  ";
            if (!exportUDL("XScript_UDL.xml", "xscript.xml"))
            {
                std::cout << "FAILED" << std::endl;
                return 1;
            }
            std::cout << "OK" << std::endl;
            std::cout << "\tAutocomplete file: xscript.xml written." << std::endl;
            std::cout << "\tUser Defined Language file: xscript_UDL.xml written." << std::endl;
            break;
        case CommandType::ViewData:
            if (file.empty())
            {
                std::cout << "Syntax Error: --viewdata requires a data file path, e.g. --viewdata data.dat" << std::endl;
                return 1;
            }
            if (!viewData(file, dataFilters, verbose))
            {
                std::cout << "FAILED" << std::endl;
                return 1;
            }
            break;

        default:
            std::cout << "Syntax Error: missing command type" << std::endl;
            return 1;
        }
    }
    catch (const std::exception& e)
    {
        std::cout << "Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
