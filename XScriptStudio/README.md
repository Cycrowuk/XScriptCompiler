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

- Choose the **package type** (SPK or ZIP) below the extra files; the SPK options (extra SPK lines, spktool) are only shown for SPK. The **Package** button makes the selected type from the options. With ZIP it writes `<name>-<version>.zip` with those folders, ready to unpack into the game folder.
- With SPK, ticking **Also create a zip** adds `ExportZip: $SAVEDIR/$AUTOSAVE` to the script, so spktool writes a zip next to the SPK (an imported script with `ExportZip:` ticks it).
- With SPK it writes `<name>-<version>.sps` for spktool. Its `$STAGEDIR` points at the `stage` folder (and `$PROJECTDIR` at the project folder), so building it
  with spktool packs exactly the files in the zip. The script information (name, author, version, description, website, game, plugin/script type, forum link, update address, email, dependencies) comes from the General tab. The text file is added as
  `Text:` (language number as `-L*`); packing it into a `.pck` is done by the compiler, according to the project settings. `$GAMEDIR` is the game folder from the project settings, so a script can also take files straight from the game.

### Readme, extra files and extra SPK lines

- **Readmes** are in the script list, in a *Readme* group next to Scripts and Libraries. They are the files in the project's `Readme` folder (created with every new project) and are packaged as `PluginManager/Readme/<path>`, each listed in the SPK script as `Readme: GAME <id> $STAGEDIR/PluginManager/Readme/<path>`. Right-click the group (or a folder in it): *Create > Empty*, *Create > Generated* (a file made from the project information: name, version, author, links, requirements, an editable *Information* section, the file list, a Changes section; the game is written with its full name from the package lists), *Create > Folder*, *Add Existing...* (copies the file into the folder). Files also have Open, Rename and Delete, and a generated readme has *Regenerate*: it is made again from the project information and keeps the text of its Information section.
- **Extra files**: a list of files or folders, each with a destination inside the game folder layout (a destination ending in `/` is a folder; a folder keeps its layout below it), whether it goes in the zip, the SPK script or both, and its **file type** (Script, Text, Readme, Map, Mod, Uninstall, Sound, Extra, Screen, Advert, Mission; *none* = copied to the stage folder but no SPK line). The type is the keyword of the SPK line. `config.json` (`packager.fileTypes`, a name and a `dest` folder per type) sets the folder each type goes to in the package: scripts, t, PluginManager/Readme, maps, mods, PluginManager/Uninstall, s (sound; files that are not .wav go to soundtrack), PluginManager/Extras, loadscr, PluginManager/Graphics (Advert) and director (Mission). When a type has a folder the destination is only a sub-folder or name below it. In the SPK script, an extra file whose source is inside the project's game folder is written as `$GAMEDIR/<path>` and one inside the project folder as `$PROJECTDIR/<path>` (both variables are defined at the top of the script, so moving either folder only needs the variable changed); any other file is taken from the staged copy (`$STAGEDIR`). An extra file with the name of a file already in the package (a compiled script or the text file of the project, in `scripts/` and `t/` whatever the extension, or an earlier extra file) is skipped and logged; Studio then asks whether to remove the skipped entries from the list.
- **Extra SPK lines**: raw lines added to the packager script before its saving section, for anything else (options, other sections).

### Import SPK script

**Import SPK script...** (bottom of the Package tab, or `--importspk script.sps` with a project) reads an existing packager script into the project:

- the package information: name, author, version, description, game, website, forum link, update address, email, dependencies, plugin and script type (Studio asks whether to replace the existing values or only fill the blank ones; a value that is still the default of a new project - version 1.0, game X3FL 1.3, plugin type Mod, script type Normal - counts as blank; dependencies are added; `--importspk` fills blanks only, `--import-replace` replaces)
- files of the file types (Map, Mod, Sound, ...): added to the extra files list with their file type; the paths are resolved with the script's `Variable:` lines (`$PATH` = the script's folder). The project's game folder is taken from `$GAMEDIR` when it has none yet
- Readme files: copied into the project's `Readme` folder
- lines Studio does not know (options, patterns such as `*` in a path, files that are not found): kept in the extra SPK lines
- `Script:` and `Text:` lines are skipped, as are `Variable:`, `FileType:`, `Date:` and `AutoSave:`: the compiler, the text settings and the packager write those themselves

The report is written to the compile output.

Every script must have been compiled first (a script changed after its compile gives a warning). `--package zip|sps` does the same from the command line.

### Compile warnings

The **Warnings** table on the Compile tab lists every compiler warning (number, name, what it means) with a **Handling** drop-down: **Warning** (the default: reported, the compile goes on), **Error** (the warning stops the compile, the `--error:<name>` option of the compiler) or **Ignore** (not reported at all, like `#pragma warning disable` for the whole compile, `--ignoreWarning:<name>`). The choice is saved in the project.

### Building the SPK with spktool

Tick "Build the SPK with spktool" on the Package tab and the tool is run on the packager script right after it is created (working folder = the package folder).
The tool itself is an **application setting** (the same for every project): **Tools > Settings...** (Ctrl+,), or the Settings... button in the spktool box of the Package tab.
Choose it with **Built-in** (`tools/spktool` or `tools/spktool/spktool` next to XScript Studio, `.exe` on Windows) or **Manual** (Browse...).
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

## Output format (xml / pck)

The Compile tab has an **Output format** box: the project default for compiled scripts, `.xml` or packed `.pck`. A single script can override it:
right-click it in the scripts list > **Output format** > Project default / XML / Packed (works on a multi-selection). The **Output** column of the list shows
the format of each script, with a `*` when it is overridden. The overrides are saved in the project (`scriptFormats`). Packaging uses the format each script was compiled with.
Changing the format does not delete the file of the other format from the compile folder; only the current format is packaged.

## Relative paths in the Build Data page

Paths in a project's Build Data page (game XML, output file, game directory, ...) can be relative to the project folder and are saved that way.
For a project inside the game folder, enter `../..` (or whatever leads to the game directory) as the *Game directory*; it is resolved against the project
folder when the data is built, and is kept as typed. A folder picked with Browse is stored relative to the project folder when it is on the same drive.

## Automatic data building

A project that builds its data file from the game XML keeps track of the XML it was built from (size and modified time, saved in the project as `dataStamp`).
When the XML changes (or the data file is missing), the data file is rebuilt automatically before the commands that need it: compiling (also `--compile`) and opening VS Code.
The Data tab shows "Out of date" when a rebuild is due. Untick **Build the data file automatically when the game XML has changed** on the Data tab to turn this off;
the data is then only built with Build now. A failed automatic build stops the command. Projects that use an existing data file are never rebuilt.

## Patching the game XML

Set a **patch file** on the Data tab (or create one with **New...**, which writes a commented example) to keep your changes to the base game XML separate from it.
Whenever the data is built, Studio applies the patch to the base XML and writes the result to the *Patched XML* file (default `<data output folder>/<game XML name>_patched.xml`);
the data is built from that file. The patched file is regenerated when the base XML or the patch changes (and before an automatic data build), and the automatic data build then notices
the new patched file, so updating the base game XML is all that is needed. **Apply patch now** forces it.

A patch is an XML file:

    <XScriptPatch>
      <set path="Races/Race[@id=15]" code="Guilds" name="Guilds"/>          <!-- set attributes; text="..." sets the element text -->
      <add path="Races"><Race id="20" code="X" name="X" description=""/></add>   <!-- append; where="start|end|before|after" -->
      <add path="Races/Race[@id=19]" where="after"><Race .../></add>
      <replace path="Races/Race[@id=16]"><Race .../></replace>
      <remove path="Races/Race[@id=17]"/>
    </XScriptPatch>

A path is `/`-separated element names starting below the root element; a step can be `Name`, `Name[@attr=value]` (several allowed), `Name[n]` (n-th match) or `*`.
Operations are applied in order. One that finds nothing is reported as a warning in the build log and skipped. The patched file is written by Studio's XML writer
(tab indented, the same as the XML Editor), so it is not byte-for-byte the base file with edits.

### Building a patch from a modified XML

If you already have a complete, modified game XML, let Studio work the patch out: **Data Tools > Build Patch**. Choose the base XML (the project's game XML by default) and the modified XML and press *Compare*.
Every difference is listed (changed attributes or text, added entries, removed entries) with a check box; untick what you do not want, and the patch on the right follows. **Save patch...** writes it, and
**Save and use in project...** also sets it as the project's patch file.

Entries are matched by their `id` (or `name`, `code`, ... whichever pairs up the most entries), or by position when there is no such attribute. Entries that were only moved are not reported.
After comparing, Studio applies the whole patch to the base and checks that the result equals the modified file; the line above the list says if it does not (for example after moved entries).
`set` also understands `unset="attr1,attr2"` to remove attributes.
Command line: `XScriptStudio --makepatch modified.xml --base base.xml --patch-out my.xspatch` (exit code 0 = the patch reproduces the modified file, 2 = it does not).

## Game profiles (default data files)

The installation has `xml/` (the game data XML files) and `data/` (the default data files built from them) next to the program, next to `config/config.json`.
The **New project** dialog offers a *Game profile* from the `profiles` list of `config.json`; a profile assigns the XML and the data file and can set package information:

    "profiles": [
      { "id": "x3fl_up", "name": "X3: Farnham's Legacy (Unofficial Patch)", "description": "...",
        "xml": "xml/x3fl_up.xml", "data": "data/x3fl_up.dat",
        "game": "X3FL 1.3", "pluginType": "Mod", "scriptType": "Normal",
        "depends": [ "Unofficial Patch|1.3.20|Cycrow" ],
        "gameDir": "", "compileFormat": "xml" } ]

`xml` and `data` are relative to the program folder (or absolute). A project made from a profile uses the data file straight away (*Use an existing data file*), keeps the XML for the XML Editor and for switching
to *Build the data file*, and stores the paths as `$(APPDIR)/...`, so the project works wherever Studio is installed. `$(APPDIR)` (or `${appdir}`, in any case) can be used in any path of a project.
Profiles in the user's `config.json` are added to (or, with the same `id`, replace) the ones next to the program. Only `id`/`name` are required. The Visual Studio / CMake builds copy `config`, `xml`, `data` and `include` to the output folder.

The `include/` folder next to the program holds include files that come with Studio. Every new project gets `$(APPDIR)/include` in its *Include folders* (Compile tab), so scripts can `#include "file.xs"` by name; older projects can add the folder there.

## New script

**Project > New script...** (Ctrl+Shift+N, or the *New script...* button above the scripts list) creates a script file from a name, version, description, return types and arguments.
The return types are listed from the project's data file (`DATATYPE_*`; ticking only `DATATYPE_NULL` writes `void`), and the argument types are its parameter types (`NUMBER`, `VARSHIP`, ...); an argument type can be edited to allow several (`NUMBER|STRING`).
The result is shown live on the right, e.g.

    #DESCRIPTION "Says hello"
    #VERSION 1

    function main(NUMBER $count "How many", VARSHIP $ship)
    {
        // TODO: the script body
        return(null);
    }

*Library* creates a library file (in one of the project's library folders, or added to the project's library files) whose first function name you choose, instead of `main`.
Without a data file, a built-in list of types is offered.

Script files can be deleted from the scripts list: select them and press Delete, or right-click > *Delete...*. After a confirmation the files go to the recycle bin (or are removed when the system has none), and the project forgets them
(library file, include and output format entries). Compiled output is left alone.

Right-click the **Scripts** or **Libraries** node of the list for *New folder...* (created in the project folder and added to the project's script / library folders); the **Scripts** node also has *Compile all*.
*New folder...* is on folder nodes too, where it creates a sub-folder. Folders without any script yet are shown in the list.

## Decompile

**Data Tools > Decompile** turns compiled scripts (`.xml` or `.pck`) back into `.xs` source. Add several files (or a folder, or drop them on the page), choose the data file they were made for
(the project's by default) and an output folder (default `<project>/decompiled`; with a project open, a drop-down beside it offers the project's script and library folders, and Browse picks any other folder - it also works with no project loaded), and press *Decompile*. Every script is listed as OK or Failed with the reason (e.g. not a script, or an existing
file when *Overwrite existing files* is off); double-click an OK row to open the result. *Use namespaces* is the `--usenamespace` option.
Command line: `XScriptStudio project.xsproj --decompile "a.xml;b.pck" [--data file.dat] [--decompile-out folder]`; the exit code is the number of failures.

## Game Texts

Data Tools, *Game Texts*: a browser for every text of the game's text files (the `t` folder of the .cat archives, plus extracted files), to find an existing text for a script.
It uses the **Game directory** and the addon folder / language from the game XML of Build Data (change them on the page), reads all texts with one *Load texts*, and then shows them as a table of
page, ID and text (with a Language column when *All languages* was loaded).

- Search: type words to find in the texts or their comments, a number for a page or ID, or `page:id` (`17:3`).
- *All pages* shows one page only; *All languages* (when several were loaded) one language only.
- Double-click a row, or use *Copy readText(page, id)* to get the script code that reads the text - `readText(17, 3)`, or `sprintfReadtext(17, 3, $arg1, $arg2)` when the text has `%s` to fill in (only `%s` counts: `%d` and the other formats are used by the game's own code, not by scripts; sprintfReadtext takes up to 5 arguments). *Copy T(page, id, "text")* gives the T() call with the text as its default (with the same `$arg` placeholders), *Copy page, id* or *Copy text*. Links to other texts, `{page,id}` or `{,id}` (same page), are replaced by the texts they point to (nested links too; a missing or circular link stays as written). The *Text* column and the copy buttons use the actual text;
  when any text has links, a *Literal text* column shows it as stored, and selecting such a text shows both boxes below. The `(comments)` the game puts in some texts are shown separately.
- Needs libspk (the game archive reader) with `CTextDB::forEach` / `CVirtualFileSystem::forEachText`; builds without libspk show a message instead.

## Edit details

Right-click a script (or library file) in the tree and choose **Edit details...** to change its `#DESCRIPTION`, `#VERSION`, and the return types, name and arguments of its main function (the first function for a library) in the same dialog as New script.
Only those lines are rewritten; the function body, other directives, comments, line endings (CRLF/LF) and a BOM are kept. A file whose function header cannot be read is reported and left alone.

## Auto version

Tick **Raise #VERSION automatically...** on the Compile tab to have Studio raise a script's `#VERSION` by one whenever the script has changed since it was last compiled (a script with no `#VERSION` gets `#VERSION 1`).
After each successful compile the script's CRC is kept in `<project>.xsver` (next to the `.xsproj`, so it can be committed or ignored); the CRC ignores the `#VERSION` line and line ends, so changing the version by hand or converting CRLF/LF does not count as a change.

Compile (F7) skips scripts that did not change: `<project>.xscache` stores the CRC, size and date of each script and of all files it included, plus a signature of the data file and compile settings. Use Project > Rebuild all (Ctrl+F7) to compile everything. Changes to other scripts' definitions (used by `call` type checks) are not tracked, so use Rebuild all after changing those.
The first compile of a script only starts tracking (its version is kept). If a compile fails, the old version is put back and the CRC is not updated. Scripts only; a changed library or include does not raise the version of the scripts that use it.
Per script: right-click > **Auto version** > Project setting / Always / Never (stored in the `.xsproj` as `scriptAutoVersion`). It also applies to `--compile`.

The dialog (New script and Edit details) also holds the script's **Compile settings**: its *Output format* (project default / XML / packed) and *Auto version* (project setting / always / never), and Edit details can switch the file between Script and Library.
These are stored in the project (not in the script). With several scripts selected, right-click > Output format / Auto version still sets them all at once.

## Build progress

While the data file is built, the Build page shows each step with its own progress bar: loading the game directory, reading the game XML (split into its 14 parts - game data, data types, parameter definitions, constants, categories, functions, loading texts, command texts, object commands, ware types, races, properties, custom entries, macros - each with its own bar; the big ones count their items, and the parts fold away when the read is done), writing the data file, scanning the script files (file by file) and saving the script definitions. A step turns green when done, or red when it failed.
The numbers come from a progress callback in XScriptLib: `setProgressCallback()` in `XScriptLib.h` reports `ProgressInfo` (task `read-xml`, `write-data` or `scan-scripts`, the step x of y, items done of total, what is being worked on, finished). `LibBridge` turns it into the build steps.

On the command line, `XScriptCompiler --builddata <game.xml> --out <data.dat> [--scan_scripts] --progress` shows the same steps: on a terminal one redrawn line with a bar, the percentage and the part being worked on; with redirected output (or `--verbose`) one line per step.


**Append to SPK** (Package type): instead of a packager script, the staged scripts, text, readmes and extra files are added to an existing SPK with spktool (`-append <spk> <type> <file>`), then Name, Author, Version, Date, Description, WebSite, WebAddress and Email are set with `-set`. Choose the SPK with Browse on the Package tab.

**Import from Packager Script** (Project > New project, or the drop-down arrow of the toolbar New button): choose a packager script, the new project folder and the game data file. The package information is copied into the project, readmes go to `Readme/`, all other files to `Extra/` in their package folders (listed as extra files), and the compiled scripts are decompiled into `src/`.
