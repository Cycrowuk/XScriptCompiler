# XScript Studio

Qt 6 desktop front end for XScriptLib (Windows and Linux). It links the library directly, so nothing is
launched as a separate process.

**This release:** *Build Data* page - builds the XScript data file (`--builddata`) with a live log, the
equivalent command line, saved build profiles (`.xsbuild`) and a summary of the finished `.dat`.
Planned: data viewer, XML data editor, built-in documentation.

## Build

Needs Qt 6 (Widgets), CMake 3.16+ and a C++17 compiler (Qt 6 requires C++17; XScriptLib itself stays C++14-compatible).

```
# from the main source tree
cmake -S . -B build -DXSCRIPT_BUILD_STUDIO=ON -DCMAKE_PREFIX_PATH=<Qt kit>
cmake --build build --config Release

# or only the Studio
cmake -S XScriptStudio -B build-studio -DCMAKE_PREFIX_PATH=<Qt kit>
```

Windows (Visual Studio, folder opened as CMake project):
- `<Qt kit>` is e.g. `C:/Qt/6.7.0/msvc2019_64`. Set it via *Manage Configurations > CMake command arguments*
  (`-DCMAKE_PREFIX_PATH=C:/Qt/6.7.0/msvc2019_64`) or the `CMAKE_PREFIX_PATH` environment variable.
- RapidXML is found in `<solution>/packages/rapidxml.1.13/build/native/include` (the NuGet package; build `XScript.sln`
  once to restore it) or via `-DRAPIDXML_DIR=<dir containing rapidxml/>`.
- libspk is picked up from `<solution>/libspk` (`include/` and `lib/Debug|Release/libspk64.lib`, like the solution);
  override with `-DXSCRIPT_LIBSPK_DIR=...`. Without it the *Game installation* section is disabled.
- A post-build step runs `windeployqt`, so the exe runs straight from Visual Studio.

Library options (`RAPIDXML_DIR`, `XSCRIPT_USE_VFS`, `XSCRIPT_SPK_DIR`, `XSCRIPT_LIBSPK_DIR`) live in `cmake/XScriptLib.cmake`,
shared with the compiler's `CMakeLists.txt`.

## Visual Studio project (no CMake needed)

`XScriptStudio/XScriptStudio.vcxproj` is part of `XScript.sln` (x64 only, depends on XScriptLib). It does not need the
Qt VS Tools extension: moc/rcc run as custom build steps and `windeployqt` runs after the build.
Set the Qt kit in `XScriptStudio/QtPath.props` (`QtDir`, e.g. `C:\Qt\6.8.1\msvc2022_64`) or via the `QTDIR` environment variable.

## Command line

```
XScriptStudio [profile.xsbuild] [--build [--grab shot.png [--tab log|summary]]]
```
`--build` builds straight away and exits with 0 (built) or 1 (failed).

## Notes
- The library keeps global state: one build at a time, and a game directory that was loaded cannot be unloaded
  until Studio is restarted (the log warns about this).
- Cancelling a running build is not possible yet (the library has no cancel hook).

## View Data page

Opens any `.dat` (File picker, or automatically after a successful build) and lists commands (with the in-game category tree, direct members only), constants, properties, scripts (with the `.xs` flag and a show/hide `!` filter), data types, wares, parameter types and macros, each with a search box and a detail pane.
It reads the file with `CScriptData` through new read-only accessors added to `XScriptLib/CScriptData.h` (copy that header over yours).
CLI: `XScriptStudio --view file.dat [--tab commands|scripts|constants|...] [--search text] [--grab shot.png]`.

## XML Editor page

Tree editor for the game data XML (`x3fl.xml` etc.): edit attributes and text, add child/sibling (copies the usual attributes from a sibling), duplicate, delete, move up/down, undo/redo (40 steps), filter box. **Check** runs the library's loader on the edited data without touching your file (a temporary copy is written next to it and removed).
Comments are kept; the file is re-indented with tabs on save. The editor opens the XML from the build profile on start.
CLI: `XScriptStudio --xml file.xml [--select Functions/Function[3]] [--search text] [--check] [--grab shot.png]`.

## Documentation page

A browsable, cross-linked reference: the language guide (the compiler README, bundled as `resources/guide.md` - replace that file to update it) plus the command reference generated from the loaded data file (commands by category, constant groups with links from command arguments, properties, scripts, data types, parameter types, wares, macros). Back/forward, and search across the guide, commands, constants and properties.
CLI: `XScriptStudio --docs xs:cmd/1028 [--search text] [--grab shot.png]` (also `xs:page/overview`, `xs:guide/3`, `xs:cat/<id>`).

## Projects

`Project > New project...` creates a `.xsproj` file (JSON) in the mod's folder; open it again later (the last project reopens on start).

- **General**: mod name, author, version, website, description.
- **Data**: either build the data file from the game XML (game XML, output, game directory, mod and extra working folders are set in the Build Data window; **Build now** runs it), or use an existing `.dat`.
- **Scripts & libraries**: script folders (default: the project folder, searched recursively), library folders and individual library files. Library files are only `#include`d by other scripts: they are ignored when the data file scans scripts (`--exclude` on the command line). In the script list you can right-click scripts to mark or unmark them as libraries.
- Paths inside the project folder are stored relative, so the folder can be moved or shared.

Build Data, View Data and the XML Editor share one "Data Tools" window with a side bar (a single Tools menu / toolbar entry, Ctrl+1); the Documentation has its own window (F1). They follow the project: its game XML in the editor, its data file in the viewer and documentation. Without a project they work as before.
CLI: `XScriptStudio project.xsproj [--grab shot.png] [--tab 0|1|2]`.

### Compiling a project

**Tools > Compile project** (F7, or the Compile toolbar button) compiles every script that is not a library file into a game script `.xml`, using the project's data file (build it first with the Data tab). The output goes to the project's **Compile** tab folder (default `compiled/` in the project folder; one `<script name>.xml` per script), with optional `--define` symbols. Right-click scripts in the list and choose **Compile selected** to compile just those.

The bar along the bottom shows the progress and the result (green when everything compiled, red with the number of failures). The **Compile output** button (or a failed compile) opens a panel with the compiler messages. From a terminal: `XScriptStudio project.xsproj --compile` compiles and exits (exit code 0 = all compiled).

After a compile the scripts list shows the result of each script: a **Status** column ("OK", "1 error", "2 warnings"...) and a row colour - green for compiled, red for errors, orange for warnings. Folders and the Scripts group show the combined result of the files below them. Hover over a script to see its errors and warnings (with the source line) in a popup. A script edited after its last compile shows "Changed since compile" in grey.

**Global includes** (Compile tab) are the `--include` option: files added to the start of every compiled script as if each began with `#include`. They count as library files, so the data scan and the compile skip them, and they show as "Global include" in the scripts list.

### Editing in Visual Studio Code

Right-click scripts and choose **Edit in Visual Studio Code**, double-click a script, or use **Tools > Open project in Visual Studio Code** (Ctrl+E / the *VS Code* toolbar button). Studio opens the project folder (and the script) in VS Code. Before that it writes the project's settings to `.vscode/settings.json` in the project folder so the XScript extension uses the same data file and options: `xscript.dataPath` and `xscript.compiler.dataFile` (the project's data file), `xscript.compiler.outputDir`, `xscript.compiler.defines` and `xscript.compiler.includes`. Other settings already in that file are kept; the five above are refreshed from the project every time. If a `XScriptCompiler` executable sits next to Studio and `xscript.compiler.exePath` is empty, that is filled in too. A settings file that has comments can't be read as plain JSON, so it is left alone (with a warning).

Studio finds VS Code from the `code` command or the usual install folders, and asks once for the location if it can't (remembered afterwards). From a terminal: `XScriptStudio project.xsproj --vscode`.

### Errors and warnings in VS Code

After every compile Studio writes the errors and warnings (file, line, column, code, message) to `.vscode/xscript-diagnostics.json` in the project folder. With **XScript extension 2.3.0** or later, VS Code watches that file and shows them as squiggles in the editor and in the Problems panel, like a compile from VS Code. The results of the scripts you just compiled replace their earlier entries; a file's Studio diagnostics disappear in VS Code when you edit it or compile it there. Errors inside an `#included` library are shown on that library file. Untick **Send errors and warnings to Visual Studio Code** on the Compile tab to stop writing the file, or set `xscript.studio.showDiagnostics` to `false` in VS Code to ignore it.

### Text file (--text)

On the **Compile** tab, tick *Write the default texts of T() and #text to a game text file* to compile with `--text`: every default text is written to the text file (created when it does not exist; otherwise only the compiler's own entries are added or replaced). Set the file in one of two ways:

- **Browse...** an existing text file (`.xml` or `.pck`): it is copied into the project folder (`t/`) and used from there, so the original is never touched (a file already inside the project is used where it is).
- **Name from** ID / language / format: enter the file number and the language and the name is generated, e.g. ID 1, language 44 gives `t/0001-L044.xml`. Typing a name like that in the text file box fills the ID and language back in.

Page ids get the game's text prefix automatically (39 for X3FL). The setting is saved in the project and is passed to the VS Code extension as `xscript.compiler.textFile` when you open the project there. A `.pck` file needs a Studio build with game archive support (libspk).

## Texts tab (additional texts)

The **Texts** tab of the project lists every text that goes into the game text file:

- Texts the scripts define with `T(page, id, "default")` or `#text` are shown **locked** (grey, with the script and line). They are
  recorded in the project after each compile and can only be changed in the script.
- Use **Add text** to add your own texts (page, id, text). They are saved in the `.xsproj` and written to the text file after the scripts on every compile.
- An added text with the same page and id as a script text (or another added text) is shown red and skipped - the script text wins.

The text file itself is set on the Compile tab.

## Package tab

Packages the result of a compile. The compiled scripts (and the text file, when it is turned on) are copied to `<package folder>/stage`
in the game's layout (`scripts/` and `t/`), and then:

- **Create zip** writes `<name>-<version>.zip` with those folders, ready to unpack into the game folder.
- **Create SPK packager script** writes `<name>-<version>.sps` for spktool. Its `$GAMEDIR` points at the `stage` folder, so building it
  with spktool packs exactly the files in the zip. The script information (name, author, version, description, website, game, plugin/script type, forum link, update address, email, dependencies) comes from the General tab. An `.xml` text file is added as
  `TextPCK:` (language number as `-L*`), a `.pck` as `Text:`.

Every script must have been compiled first (a script changed after its compile gives a warning). `--package zip|sps` does the same from the command line.

### Building the SPK with spktool

Tick "Build the SPK package with spktool" on the Package tab and the tool is run on the packager script right after it is created (working folder = the package folder).
Choose the tool with **Built-in** (`tools/spktool` or `tools/spktool/spktool` next to XScript Studio, `.exe` on Windows) or **Manual** (Browse...).
The **Arguments** field is the command line; `{sps}` is replaced by the script's path and `{dir}` by the package folder (default `-createscript "{sps}"`, spktool's own command for building a package from a packager script).
The built package is written straight into the package folder; its file name comes from `$AUTOSAVE` (name, author and version). The tool's output goes to the compile output panel. The tool choice is a per-user setting; the on/off switch is saved in the project.

### Game, plugin type and script type lists (config.json)

`config.json` is meant to hold any other settings that should be editable outside the program; the package lists are in its `packager` section.
The Game, Plugin type and Script type drop-downs on the General tab are filled from a JSON file, so they can be extended without rebuilding
(the boxes also accept any typed value). Studio reads, in this order: the user's `config.json` in the application config folder
(`%APPDATA%/XScript/XScriptStudio` on Windows, `~/.config/XScript/XScriptStudio` on Linux), then `config/config.json` next to the program,
then built-in defaults. **Edit lists...** creates the user's copy from the current lists and opens it; **Reload lists** re-reads it.
A sample is in `XScriptStudio/config/config.json`:

    { "packager": { "games": [ { "id": "X3FL", "name": "X3: Farnham's Legacy", "versions": ["1.3"] } ],
      "pluginTypes": ["Mod", "Normal"], "scriptTypes": ["Normal", "Expansion Mod", "Library"] } }

