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
#include <glob.h>
#endif
#include <algorithm>
#include <fstream>
#include <set>
#ifdef _WIN32
#include <io.h>
#define XS_ISATTY(f) _isatty(_fileno(f))
#else
#include <unistd.h>
#define XS_ISATTY(f) isatty(fileno(f))
#endif

#include "../XScriptLib/XScriptLib.h"
#include "../XScriptLib/Messages.h"
#ifdef _WIN32
#include <BaseParse.cpp>
#else
#include <BaseParse.h>
#endif

#pragma warning(disable:4996)

// --progress ---------------------------------------------------------------------------------
// Shows how far --builddata has got: on a terminal one line that is redrawn (a bar, the percentage and what is being worked on),
// otherwise (redirected output, or with --verbose) one line when each step starts and when the task is done.

static bool g_progressInPlace = false;     // redraw one line instead of printing a line per step
static size_t g_progressWidth = 0;         // length of the line drawn last, to wipe it
static bool g_progressStarted = false;

static std::string progressNarrow(const std::wstring& w)
{
    std::string r;
    for (wchar_t c : w) r += (c > 0 && c < 128) ? (char)c : '?';
    return r;
}

static void progressWipe()
{
    if (g_progressWidth) std::cout << "\r" << std::string(g_progressWidth, ' ') << "\r";
    g_progressWidth = 0;
}

static void showProgress(const ProgressInfo& p)
{
    const char* label = p.task == L"read-xml" ? "Reading the game XML" : p.task == L"write-data" ? "Writing the data file" : p.task == L"scan-scripts" ? "Scanning script files" : "Working";
    const double within = p.total ? (double)(p.current < p.total ? p.current : p.total) / (double)p.total : 0.0;
    const double f = p.finished ? 1.0 : (p.stepCount ? ((double)p.stepIndex + within) / (double)p.stepCount : within);
    const int pct = (int)(f * 100.0 + 0.0001);
    if (!g_progressStarted) { std::cout << std::endl; g_progressStarted = true; }   // the "Building new data file" line has no end yet
    if (g_progressInPlace)
    {
        if (p.finished)
        {
            progressWipe();
            std::cout << "\t" << label << " ... done" << std::endl;
            return;
        }
        const int cells = 24, filled = pct * cells / 100;
        std::string line = std::string("\t") + label + " [" + std::string(filled, '#') + std::string(cells - filled, '-') + "] " + std::to_string(pct) + "%";
        if (p.stepCount > 1) line += "  (" + std::to_string(p.stepIndex + 1) + "/" + std::to_string(p.stepCount) + ")";
        const std::string detail = progressNarrow(p.detail);
        if (!detail.empty()) line += "  " + detail;
        if (line.size() > 78) line.resize(78);
        std::cout << "\r" << line;
        if (line.size() < g_progressWidth) std::cout << std::string(g_progressWidth - line.size(), ' ') << "\r" << line;
        g_progressWidth = line.size();
        std::cout.flush();
        return;
    }
    // one line per step
    static std::wstring lastKey;
    if (p.finished) { std::cout << "\t" << label << " ... done" << std::endl; lastKey.clear(); return; }
    // writing the data file has 22 sections: one line for the whole task
    const std::wstring key = p.task == L"write-data" ? p.task : p.task + L"/" + std::to_wstring(p.stepIndex);
    if (key == lastKey) return;
    lastKey = key;
    std::cout << "\t" << label;
    if (p.stepCount > 1 && p.task != L"write-data") std::cout << " (" << (p.stepIndex + 1) << "/" << p.stepCount << ")";
    if (!p.detail.empty() && p.task != L"write-data") std::cout << ": " << progressNarrow(p.detail);
    std::cout << std::endl;
}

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

static bool fileExists(const std::string& name)
{
    std::ifstream f(name.c_str(), std::ios::binary);
    return f.good();
}

static std::string toLower(std::string s)
{
    for (auto& c : s)
        c = (char)tolower((unsigned char)c);
    return s;
}

// Expands * and ? in a file name (the Windows command line does not do it for us).
// Returns the matching files, sorted; a name without wildcards is returned as it is.
static std::vector<std::string> expandWildcard(const std::string& pattern)
{
    std::vector<std::string> out;
    if (pattern.find_first_of("*?") == std::string::npos)
    {
        out.push_back(pattern);
        return out;
    }
#ifdef _WIN32
    std::string dir;
    size_t slash = pattern.find_last_of("/\\");
    if (slash != std::string::npos)
        dir = pattern.substr(0, slash + 1);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                out.push_back(dir + fd.cFileName);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#else
    glob_t g;
    if (glob(pattern.c_str(), 0, nullptr, &g) == 0)
    {
        for (size_t i = 0; i < g.gl_pathc; ++i)
        {
            struct stat st;
            if (stat(g.gl_pathv[i], &st) == 0 && !S_ISDIR(st.st_mode))
                out.push_back(g.gl_pathv[i]);
        }
    }
    globfree(&g);
#endif
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return toLower(a) < toLower(b); });
    return out;
}

// Works out the output file of one input: --out as given (a single file only), else the input's name with the
// extension changed (.xml compiling, .xs decompiling) in the current directory; --outdir is put in front.
// Creates the output directory when --outdir is used. Returns false (after printing why) on an error.
static bool resolveOutput(const std::string& input, const std::string& userOut, std::string outDir,
                          const char* defaultExt, std::string& result)
{
    result = userOut;
    if (result.empty() && defaultExt)
    {
        std::string name = input;
        size_t slash = name.find_last_of("/\\");
        if (slash != std::string::npos)
            name = name.substr(slash + 1);
        size_t dot = name.find_last_of('.');
        if (dot != std::string::npos && dot > 0)
            name = name.substr(0, dot);
        result = name + defaultExt;

        if (outDir.empty() && result == input)
        {
            std::cout << "Syntax Error, the default output file would overwrite the input file, use --out <filename>" << std::endl;
            return false;
        }
    }

    if (!outDir.empty())
    {
        if (result.empty())
        {
            std::cout << "Syntax Error, --outdir needs a file name, use --out <filename>" << std::endl;
            return false;
        }
        if (isAbsolutePath(result))
        {
            std::cout << "Warning: --out '" << result << "' is an absolute path, --outdir is ignored" << std::endl;
        }
        else
        {
            char last = outDir[outDir.size() - 1];
            if (last != '/' && last != '\\')
                outDir += '/';
            result = outDir + result;
        }
        size_t slash = result.find_last_of("/\\");
        if (slash != std::string::npos && !makeDirectories(result.substr(0, slash)))
        {
            std::cout << "Error: could not create the output directory '" << result.substr(0, slash) << "'" << std::endl;
            return false;
        }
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
    std::vector<std::string> includeDirs; // collected separately — --includedir may appear multiple times
    std::vector<std::string> excludeFiles; // collected separately — --exclude may appear multiple times (library scripts skipped by --scan_scripts)
    std::vector<std::string> dataFilters; // collected separately — --data: may appear multiple times

    std::vector<std::string> currentTokens; // the values of the current flag, one per command line argument
    std::map<std::string, std::vector<std::string>> inputLists; // --compile / --decompile may be given several times
    // Stores the values of --compile / --decompile; the first one goes in 'commands' (selects the command)
    auto flushInputs = [&](const std::string& cmd, const std::string& joined, const std::vector<std::string>& tokens)
    {
        std::vector<std::string>& list = inputLists[cmd];
        // an unquoted name with spaces (--compile my script.xs) arrives as several arguments
        if (tokens.size() > 1 && fileExists(joined))
            list.push_back(joined);
        else
            list.insert(list.end(), tokens.begin(), tokens.end());
        if (commands.find(cmd) == commands.end())
            commands[cmd] = list.empty() ? std::string() : list.front();
    };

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
                else if (currentCmd == "includedir")
                {
                    std::string val = currentRest.str();
                    if (!val.empty())
                        includeDirs.push_back(val);
                }
                else if (currentCmd == "exclude")
                {
                    std::string val = currentRest.str();
                    if (!val.empty())
                        excludeFiles.push_back(val);
                }
                else if (currentCmd.substr(0, 5) == "data:")
                {
                    // already captured at parse time — nothing to flush
                }
                else if (currentCmd == "compile" || currentCmd == "decompile")
                    flushInputs(currentCmd, currentRest.str(), currentTokens);
                else
                    commands[currentCmd] = currentRest.str();
            }
            currentCmd = str.substr(2);
            currentRest.str(std::string());
            currentTokens.clear();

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
            currentTokens.push_back(str);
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
        else if (currentCmd == "includedir")
        {
            std::string val = currentRest.str();
            if (!val.empty())
                includeDirs.push_back(val);
        }
        else if (currentCmd == "exclude")
        {
            std::string val = currentRest.str();
            if (!val.empty())
                excludeFiles.push_back(val);
        }
        else if (currentCmd == "compile" || currentCmd == "decompile")
            flushInputs(currentCmd, currentRest.str(), currentTokens);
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
        std::cout << "\t\t - --compile / --decompile can be repeated and accept wildcards (--compile src/*.xs); with several files use --outdir instead of --out" << std::endl;
        std::cout << "\t\t - Compiles an XScript file into a game script" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <my.script.xml> --define:MYSYMBOL" << std::endl;
        std::cout << "\t\t - Compiles with a pre-defined symbol (multiple --define:NAME arguments supported)" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <my.script.xml> --error:<warning>" << std::endl;
        std::cout << "\t\t - Makes a warning an error that stops the compile: its number (the # in 'Compile Warning [#9]'), its name (UnusedVariable) or all" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <my.script.xml> --ignoreWarning:<warning>" << std::endl;
        std::cout << "\t\t - The warning (number, name or all) is not reported in the whole compile, like #pragma warning disable; can be repeated" << std::endl;
        std::cout << "\t\t - e.g. --error:UnknownWare (a _WARE_<id> ware that is not in the data file); can be repeated" << std::endl;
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
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --scan_scripts --exclude <file.xs> [--exclude <file2.xs> ...]" << std::endl;
        std::cout << "\t\t - Skips these script files (or whole folders, when the name ends in / or \\) while scanning, e.g. library files that are only #included" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> [--gamedir <path>] --verbose" << std::endl;
        std::cout << "\t\t - Prints verbose output: files used, section counts, commandText stats" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> [--scan_scripts] --progress" << std::endl;
        std::cout << "\t\t - Shows the progress of each step: reading the game XML (by section), writing the data file, scanning the script files" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <out.xml> --include <lib.xs> [--include <lib2.xs> ...]" << std::endl;
        std::cout << "\t\t - Includes the file in every compiled script, as if each script started with #include \"<lib.xs>\"" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --out <out.xml> --includedir <folder> [--includedir <folder2> ...]" << std::endl;
        std::cout << "\t\t - Folders searched for #include files: next to the including file first, then as written, then each folder in order" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <my.XScript> --out <out.xml> --text <0001-L044.xml|.pck>" << std::endl;
        std::cout << "\t\t - Writes the default texts of T(page, id, \"text\", ...) calls into the text file (created if missing, entries added or replaced)" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --exportudl" << std::endl;
        std::cout << "\t\t - Exports notepad++ User Defined Language file" << std::endl;
        std::cout << "\t" << exe << " --load_data <datafile> --compile <script.XScript> --language:<file.json>" << std::endl;
        std::cout << "\t\t - Shows the errors and warnings in the texts of a language file (without it, a language.json next to the program or in the current folder is used)" << std::endl;
        std::cout << "\t" << exe << " --builddata <game.xml> --out <data.dat> --language:<file.json>" << std::endl;
        std::cout << "\t\t - Puts the texts of the language file into the data file; they replace the ones in the xml's <Messages>" << std::endl;
        std::cout << "\t" << exe << " --exportlanguage <file.json>" << std::endl;
        std::cout << "\t\t - Writes every text with its English text, to translate; set \"override\": true on a text to use it instead of the data file's" << std::endl;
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
            ExportLanguage,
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
        bool progress = false;   // --progress: show the progress of --builddata
        bool verbose = false;    // --verbose: detailed output (builddata progress, viewdata script details)
        CommandType type = CommandType::None;
        CommandType setType = CommandType::None;
        std::vector<std::string> defines;
        std::vector<std::string> warningErrors, warningsIgnored;
        bool useNamespace = false;
        std::string languageFile;   // --language:<file.json>: a language file with localised compiler texts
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
            else if (itr->first == "include" || itr->first == "includedir")
                ; // collected above
            else if (itr->first == "scan_scripts")
                scanScripts = true;
            else if (itr->first == "verbose")
                verbose = true;
            else if (itr->first == "progress")
                progress = true;
            else if (itr->first.size() > 14 && toLower(itr->first.substr(0, 14)) == "ignorewarning:")
            {
                // --ignoreWarning:<warning>  — the warning is not reported (like #pragma warning disable, for the whole compile)
                warningsIgnored.push_back(itr->first.substr(14));
            }
            else if (itr->first.substr(0, 6) == "error:")
            {
                // --error:<warning>  — a warning (number, name or "all") stops the compile
                warningErrors.push_back(itr->first.substr(6));
            }
            else if (itr->first.substr(0, 9) == "language:")
            {
                languageFile = itr->first.substr(9);
                if (languageFile.empty())
                    std::cout << "Warning: --language: requires a file name, e.g. --language:german.json" << std::endl;
            }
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
            else if (itr->first == "exportlanguage")
            {
                outputNeeded = false;
                setType = CommandType::ExportLanguage;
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
        // localised compiler texts: --language:<file> or, without it, a language.json next to the program / in the current folder
        if (type != CommandType::ExportLanguage)
        {
            std::string langError;
            if (!languageFile.empty())
            {
                if (!XScript::messages::loadLanguageFile(languageFile, &langError))
                {
                    std::cout << "Error: " << langError << std::endl;
                    return 1;
                }
            }
            else
            {
                std::string programDir = argv[0];
                const size_t sep = programDir.find_last_of("/\\");
                programDir = sep == std::string::npos ? std::string() : programDir.substr(0, sep);
                XScript::messages::loadDefaultLanguageFile(programDir);
            }
        }
        setMultiTypeUsesFirst(multiTypeFirst);
        // The input files of --compile / --decompile: several flags and wildcards (*.xs) are allowed
        std::vector<std::string> inputs;
        std::vector<std::string> outputs;
        if (type == CommandType::Compile || type == CommandType::Decompile)
        {
            const char* cmdName = type == CommandType::Compile ? "compile" : "decompile";
            std::set<std::string> seen;
            for (const auto& pattern : inputLists[cmdName])
            {
                std::vector<std::string> matches = expandWildcard(pattern);
                if (matches.empty())
                {
                    std::cout << "Error: no files match '" << pattern << "'" << std::endl;
                    return 1;
                }
                for (const auto& m : matches)
                    if (seen.insert(toLower(m)).second)
                        inputs.push_back(m);
            }
            if (inputs.empty())
            {
                std::cout << "Syntax Error, missing input file, use --" << cmdName << " <filename>" << std::endl;
                return 1;
            }
            if (inputs.size() > 1 && !output.empty())
            {
                std::cout << "Syntax Error, --out can only be used with a single file, use --outdir <dir> for several files" << std::endl;
                return 1;
            }

            // --out is optional: the input's name with the extension changed (.xml / .xs), saved in the
            // current directory, or in --outdir
            std::set<std::string> used;
            for (const auto& in : inputs)
            {
                std::string out;
                if (!resolveOutput(in, output, outputDir, type == CommandType::Compile ? ".xml" : ".xs", out))
                    return 1;
                if (!used.insert(toLower(out)).second)
                {
                    std::cout << "Error: more than one input would be written to '" << out << "' ("
                              << in << "), use --outdir or compile them separately" << std::endl;
                    return 1;
                }
                outputs.push_back(out);
            }
            file = inputs.front();
            output = outputs.front();
        }
        else if (outputNeeded)
        {
            if (output.empty())
            {
                std::cout << "Syntax Error, missing output file, use --out <filename>" << std::endl;
                return 1;
            }
            std::string out;
            if (!resolveOutput(file, output, outputDir, nullptr, out))
                return 1;
            output = out;
        }

#ifdef _DEBUG
       //loadXmlData("XML/x3fl_up.xml", data);
#endif
        if (type != CommandType::BuildData && type != CommandType::ViewData && type != CommandType::ExportLanguage)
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
            if (type == CommandType::Compile)
            {
                std::set<std::string> scanned;
                for (const auto& in : inputs)
                {
                    std::string scriptDir = in;
                    size_t sep = scriptDir.find_last_of("/\\");
                    if (sep != std::string::npos)
                        scriptDir = scriptDir.substr(0, sep + 1);
                    else
                        scriptDir = "";

                    if (!scanned.insert(toLower(scriptDir)).second)
                        continue;
                    std::wstring wscanDir(scriptDir.begin(), scriptDir.end());
                    scanScriptFiles(wscanDir, L""); // empty output = memory-only, no re-save
                }
            }
        }

        for (const auto& inc : includeFiles)
            addGlobalInclude(inc);
        for (const auto& dir : includeDirs)
            addIncludeDir(dir);
        clearIgnoredWarnings();
        for (const auto& w : warningsIgnored)
            if (!addIgnoredWarning(w))
                std::cout << "Warning: --ignoreWarning:" << w << " is not a known warning (use its number, its name or all)" << std::endl;
        clearWarningsAsErrors();
        for (const auto& w : warningErrors)
            if (!setWarningAsError(w))
                std::cout << "Warning: --error:" << w << " is not a known warning (use its number, its name or all)" << std::endl;

        switch (type)
        {
        case CommandType::Compile:
        case CommandType::Decompile:
        {
            const bool compiling = type == CommandType::Compile;
            int failed = 0;
            for (size_t i = 0; i < inputs.size(); ++i)
            {
                std::cout << (compiling ? "Compiling script: " : "Decompiling script: ") << inputs[i] << "...  ";
                bool ok = compiling ? compileScriptFile(inputs[i], outputs[i], defines)
                                    : decompileScriptFile(inputs[i], outputs[i], useNamespace);
                if (!ok)
                {
                    std::cout << "FAILED" << std::endl;
                    ++failed;
                    continue;
                }
                std::cout << "OK" << std::endl;
                std::cout << (compiling ? "\tScript file: " : "\tXScript file: ") << outputs[i] << " has been written" << std::endl;
            }
            if (inputs.size() > 1)
            {
                std::cout << std::endl << (inputs.size() - failed) << " of " << inputs.size() << " files "
                          << (compiling ? "compiled" : "decompiled");
                if (failed)
                    std::cout << ", " << failed << " failed";
                std::cout << std::endl;
            }
            if (failed)
                return 1;
            break;
        }
        case CommandType::BuildData:
            XScript::messages::setBuildTexts(languageFile.empty() ? std::map<std::string, std::string>() : XScript::messages::languageTexts());
            std::cout << "Building new data file: " << file << "...  ";

            if (progress)
            {
                g_progressInPlace = !verbose && XS_ISATTY(stdout);
                setProgressCallback(showProgress);
            }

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

                std::vector<std::wstring> excludes;
                for (const auto& e : excludeFiles)
                    excludes.push_back(std::wstring(e.begin(), e.end()));
                setScanExcludes(excludes);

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
        case CommandType::ExportLanguage:
        {
            if (file.empty())
            {
                std::cout << "Syntax Error, missing output file, use --exportlanguage <file.json>" << std::endl;
                return 1;
            }
            std::string err;
            if (!XScript::messages::exportLanguageFile(file, &err))
            {
                std::cout << "Error: " << err << std::endl;
                return 1;
            }
            std::cout << "Language file written: " << file << " (" << XScript::messages::catalogue().size() << " texts)" << std::endl;
            return 0;
        }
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
