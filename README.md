# XScript Compiler
### Version 1.2.0
#### X3 Farnham's Legacy Script Compiler

Website: https://www.xpluginmanager.co.uk/xscript/

---

## Overview

XScript Compiler translates human-readable XScript source files (`.xs`) into the XML script format used by X3 Farnham's Legacy. It provides full type checking, meaningful error messages with source location, and supports the complete XScript language including object methods, conditions, arrays, labels, local-scoped user functions, and mod-added custom commands.

---

## Requirements

- A compiled game data file (`.dat`) — contains all function definitions, constants, and datatypes. Generated from one of the provided XML definition files using the data compiler. Pre-built data files for each supported game are included in the release.

---

## Building on Linux / macOS

The compiler builds with GCC or Clang (C++17). You need zlib and RapidXML 1.13:

```bash
sudo apt install g++ make zlib1g-dev librapidxml-dev   # Debian / Ubuntu
make                       # produces ./XScriptCompiler
# or
cmake -S . -B build && cmake --build build -j
```

If RapidXML is somewhere else, pass the directory that **contains** the `rapidxml` folder: `make RAPIDXML_DIR=/path/to/include`. `make DEBUG=1` builds with debug info, `make install PREFIX=/usr/local` installs the binary.

Differences from the Windows build:

- `--gamedir` / `--gamemod` need the game archive reader (libspk). Build it from source by pointing the build at the libspk `src` folder (the one containing `Makefile.linux`):

  ```bash
  make SPK_DIR=/path/to/libspk/src
  # or
  cmake -S . -B build -DXSCRIPT_USE_VFS=ON -DXSCRIPT_SPK_DIR=/path/to/libspk/src && cmake --build build -j
  ```

  libspk on Linux covers reading game `.cat`/`.dat` archives (including mod archives and `.pck` files inside them). Package creation/installation, zip/rar handling and BOB/BOD model conversion are Windows only and are stubbed out. Without `SPK_DIR` the compiler builds without archive support: `--gamedir` prints a warning and game data is read from a `Data` folder instead. `.dat` files are identical on both platforms and can be shared.
- `.pck` files are read and written with zlib (standard gzip).
- Paths may use `\` or `/`; file lookups are case sensitive on Linux (except script scanning, which matches `*.xs`, `*.xml` and `*.pck` case-insensitively).
- Text files are read and written as UTF-8.

---

## Usage

```
XScriptCompiler.exe --load_data <datafile> --compile <input.xs> [--out <output.xml>] [--outdir <dir>]
XScriptCompiler.exe --load_data <datafile> --compile <input.xs> --out <output.xml> --define:MYSYMBOL
XScriptCompiler.exe --load_data <datafile> --compile <input.xs> --out <output.xml> --include src/libs/lib.datahints.xs
XScriptCompiler.exe --load_data <datafile> --compile src/*.xs --outdir build
XScriptCompiler.exe --load_data <datafile> --decompile a.xml --decompile b.xml --outdir decompiled
XScriptCompiler.exe --builddata <x3fl.xml> --out <output.dat>
XScriptCompiler.exe --builddata <x3fl.xml> --out <output.dat> --gamedir <x3fl_dir> --scan_scripts --working <scripts_dir>
XScriptCompiler.exe --load_data <datafile> --decompile <input.xml> [--out <output.xs>]
XScriptCompiler.exe --viewdata <datafile>
XScriptCompiler.exe --viewdata <datafile> --data:SECTION [--data:SECTION ...] [--verbose]
```

### Compile a script

```
XScriptCompiler.exe --load_data default_data.dat --compile myscript.xs --out myscript.xml
```

**Arguments:**

| Argument | Description |
|----------|-------------|
| `--load_data <file>` | Path to the compiled game data file |
| `--compile <file>` | Path to the XScript source file (`.xs`) to compile. Can be given several times and accepts wildcards (`*`, `?`), e.g. `--compile src/*.xs`. See *Several files* below |
| `--out <file>` | Output file. Optional for `--compile` / `--decompile`: when left out, the input file name with the extension changed (`.xml` when compiling, `.xs` when decompiling) is saved in the **current directory**, not next to the source. Required for `--builddata` |
| `--outdir <dir>` | Destination directory for the output (created if it does not exist). Together with `--out` the two are combined: `--outdir build --out sub/a.xml` writes `build/sub/a.xml`. Without `--out` the default name (see above) is saved in this directory instead of the current one. An absolute `--out` is used as it is and `--outdir` is ignored |
| `--define:NAME` | Pre-define a symbol for use with `#ifdef`. Multiple `--define:` arguments are supported. |
| `--include <file>` | Include a library file in every compiled script, as if each script started with `#include "<file>"`. May be given several times; the files are included in the order given. The path is relative to the current directory. A script that also has its own `#include` of the same file is not included twice. Handy for shared `#datahint` libraries and common functions. |
| `--includedir <folder>` | Add a folder that `#include "file.xs"` is searched in. May be given several times. Search order: the including file's own folder, then the path as written (relative to the current directory), then each `--includedir` folder in the order given. Scripts then only need the file name (or a path below the folder). Studio passes the project's include folders and then its library folders. |
| `--multitype first\|value` | How a `main` argument that lists several types (`NUMBER\|STRING $x`) is written to the script: `value` (default) uses `VALUE`, `first` uses the first listed type. |

**Several files.** `--compile` and `--decompile` can be given more than once and accept the wildcards `*` and `?` (expanded by the compiler itself, so it also works in Windows `cmd`): `--compile a.xs --compile b.xs` or `--compile src/*.xs`. Only one kind of command can be used per run (no mixing `--compile` with `--decompile`). Each file is written under its default name (input name with `.xml` / `.xs`) in the current directory or in `--outdir`; `--out` is only allowed with a single file, and two inputs that would produce the same output name are refused. A file that fails does not stop the others: a summary is printed (`2 of 3 files compiled, 1 failed`) and the exit code is 1 if any file failed. `--text` is applied to every compiled script.

If `--out` specifies a `.pck` path, the compiled XML is automatically compressed into PCK format after writing.

---

### Build the data file

Compiles a game definition XML file and the associated game data files into a binary `.dat` file. This must be done before compiling or decompiling scripts, and must be re-run whenever the definition XML is updated.

```
XScriptCompiler.exe --builddata x3fl.xml --out default_data.dat
```

**Arguments:**

| Argument | Description |
|----------|-------------|
| `--builddata <file>` | Path to the XScript definition XML file |
| `--out <file>` | Path for the compiled binary data file output |
| `--gamedir <dir>` | Path to the game installation directory. When supplied, game data files (text files, ware type lists) are read directly from the game's `cat`/`dat` archives via the VirtualFileSystem — no manual `Data\` layout required. Use `--gamemod` to additionally layer a mod's `cat`/`dat` on top. Relative paths are resolved to absolute automatically. |
| `--gamemod <name>` | Name of a mod `cat`/`dat` file (without extension) to load on top of the base game archives when `--gamedir` is set. Allows the compiler to read files overridden or added by a mod (e.g. `--gamemod MyMod` loads `MyMod.cat`/`MyMod.dat` from the game directory). |
| `--scan_scripts` | After building the data file, scan all `.xs` files in the working directory (and any `--working` directories) to register user-defined function argument and return types in the output `.dat`. |
| `--exclude <file>` | Skip this script file (or a whole folder, when the name ends in `/` or `\`) while scanning with `--scan_scripts`. Use it for library files that are only `#include`d by other scripts. May be specified multiple times. |
| `--working <dir>` | Additional directory to include when scanning `.xs` files with `--scan_scripts`. May be specified multiple times for multiple directories. |
| `--verbose` | Print detailed progress during the build: files read, section counts, and command text statistics. |

**Required game files (without `--gamedir`):**

When `--gamedir` is not specified the build process expects game data files to be present in a `Data\` subdirectory relative to the working directory.

| File | Description |
|------|-------------|
| `Data\0001-L044.xml` | Game text file — display names and descriptions for object commands and ware types |
| `Data\<name>.txt` | Ware type files — one per `<WareType>` entry in the definition XML |

### Command categories

The definition XML can describe the in-game script editor menu, so tools (such as the docs website) can group commands the way the game does. This is optional; a definition file without it builds exactly as before.

```xml
<Categories>
    <Category id="100" name="General Commands">
        <Category id="101" name="Flow Control"/>
    </Category>
</Categories>
...
<Function id="4" name="end" description="..." categories="101">
```

- `<Category id name>` entries are nested to give the menu structure; their order is the menu order. Ids must be unique and not 0.
- `categories` on a `<Function>` is a comma separated list of category ids; a command may be in several categories. An unknown id is an error when the data file is built.
- They are stored in the `CATEGORY` and `CATMAP` sections of the data file (data format version 4). Data files built by older versions (format 3) must be rebuilt. Use `--viewdata <file> --data:category` to list them.

A typical manual directory layout:

```
XScriptCompiler.exe
x3fl.xml
Data\
    0001-L044.xml
    TShips.txt
    TDocks.txt
    TMissiles.txt
    ... (other ware type files as referenced in the definition XML)
```

**Using `--gamedir` (recommended):**

Point directly at the game installation and the compiler reads game data from the `cat`/`dat` archives automatically. No `Data\` folder needs to be maintained manually:

```
XScriptCompiler.exe --builddata x3fl.xml --out default_data.dat --gamedir "C:\Games\X3 Farnham's Legacy"
```

Combined with `--scan_scripts` to also register script function types from your mod's `.xs` files:

```
XScriptCompiler.exe --builddata x3fl.xml --out default_data.dat ^
    --gamedir "C:\Games\X3 Farnham's Legacy" ^
    --scan_scripts ^
    --working "C:\MyMod\Scripts" ^
    --working "C:\MyMod\Scripts\Shared"
```

---

### Decompile a script

Converts a compiled X3 XML script back into human-readable XScript source.

```
XScriptCompiler.exe --load_data default_data.dat --decompile myscript.xml --out myscript.xs
```

**Arguments:**

| Argument | Description |
|----------|-------------|
| `--load_data <file>` | Path to the compiled game data file |
| `--decompile <file>` | Path to the compiled XML script to decompile |
| `--out <file>` | Path for the XScript source output |
| `--usenamespace` | Emit namespaced function calls (e.g. `Utils::random`) where a mapping exists |

The decompiler outputs scripts wrapped in a `function main(...)` block with argument descriptions preserved as comments, and `#VERSION`/`#DESCRIPTION`/`#COMMAND` directives emitted before the function. If the input file has a `.pck` extension it is automatically decompressed before reading.

---

### Inspect a data file

Loads a compiled `.dat` file and prints its entire contents in human-readable form — useful for verifying what was built into a data file or debugging definition issues.

```
XScriptCompiler.exe --viewdata default_data.dat
```

**Arguments:**

| Argument | Description |
|----------|-------------|
| `--viewdata <file>` | Path to the compiled binary data file to inspect |

Use `--data:SECTION` (repeatable) to print only some sections. Raw names: `GAMEDATA`, `DATATYPE`, `PARDEF`, `WARES`, `CONSTGROUP`, `CONSTANTNS`, `CONSTANTS`, `OBJCMDS`, `GFUNC`, `GALIAS`, `NSFUNC`, `OFUNC`, `SFUNC`, `SPECIALKEY`, `OTFUNC`, `RACES`, `PROPERTIES`, `CUSTOM`, `MACRO`, `SCRIPTS`. Aliases: `functions`, `datatypes`, `constants`, `constgroups`, `pardefs`, `properties`, `macros`, `scripts`, `wares`, `races`, `gamedata`. The scripts list shows names only; add `--verbose` to include return types and arguments.

Output sections: game metadata, all functions with command text and descriptions, constants, constant groups, races, datatypes, pardefs, ware types, object command lists, global function name→id map, namespace functions, and special keywords.

---

## Game Data Files

The release includes pre-built definition XML files for each supported X3 game. Build a `.dat` file from whichever matches your target game:

| File | Game |
|------|------|
| `x3tc.xml` | X3 Terran Conflict |
| `x3ap.xml` | X3 Albion Prelude |
| `x3fl.xml` | X3 Farnham's Legacy |
| `x3fl_up.xml` | X3 Farnham's Legacy — Unofficial Patch |

---

## Error Output

```
Compile Error [#N]:   [filename:line:col]  - message text
    <source line shown here>
       ^

Compile Warning [#N]: [filename:line:col]  - message text
    <source line shown here>
       ^
```

Errors prevent the output file from being written. Warnings are informational — the script is still compiled.

### Localised messages

The message text of every error and warning can be translated. Each text has an id (`error.MissingQuote`, `warning.UnusedVariable`, ...) and uses `{0}`, `{1}` ... for its values. The text is taken from, in this order:

1. a **language file** text flagged `"override": true`
2. the **data file**: a `<Messages>` section in the game xml (stored in the `.dat`):
   ```xml
   <Messages>
     <Message id="error.MissingQuote">Das Ende der Zeichenkette fehlt</Message>
     <Message id="warning.UnusedVariable" text="Variable '{0}' wird nie benutzt"/>
   </Messages>
   ```
3. the **language file** (json), given with `--language:file.json`, or `language.json` next to the program or in the current folder
4. the built-in English text

```json
{
  "language": "Deutsch",
  "overrideData": false,
  "messages": {
    "error.MissingQuote": "Das Ende der Zeichenkette fehlt",
    "warning.UnusedVariable": { "text": "Variable '{0}' wird nie benutzt", "override": true }
  }
}
```

`--builddata game.xml --out data.dat --language:file.json` puts the texts of the language file into the data file (all of them, whatever their flag); they replace the ones in the xml's `<Messages>`.

`--exportlanguage file.json` writes every text with its English text, ready to translate. `"overrideData": true` at the top makes all texts without their own flag override the data file. The files are UTF-8. In XScript Studio the language file is chosen in Settings > Language.


---

## Language Reference

### Script Structure

Every XScript file follows this structure:

```xscript
// Optional metadata directives — must appear before the function
#DESCRIPTION "My plugin script"
#VERSION 1
#COMMAND 0

// Optional: user-defined functions and subs (before or after main)
function DATATYPE_INT getSectorCount(VARSECTOR $sector)
{
    return(1);
}

sub logMessage()
{
    incomingMessage($logText, PlayerLog::Alert, TRUE);
}

// Required: the main function — script entry point
function main(VARSECTOR $sector, VARSHIP $ship)
{
    $count = getSectorCount($sector);
    gosub logMessage;
    return(null);
}
```

The `function main(...)` wrapper is **required**. All executable code must be inside `main` or a user-defined function/sub. Code placed outside any function block is a compile error.

---

### Line Termination

All statements end with a semicolon `;`:

```xscript
$x = 10;
incomingMessage("Hello", PlayerLog::Alert, TRUE);
```

### Comments

```xscript
// Single line comment

/* Multi-line comment
   anything between these is ignored */
```

### Variables

Variables begin with `$`. The character after `$` must be a letter; subsequent characters may be letters, numbers, underscores, or periods:

```xscript
$count = 0;
$my.variable = "hello";
$ship2 = PLAYERSHIP;
```

### Numbers

X3 scripts only support **integer** values — no floating point:

```xscript
$x = 42;
$y = -10;
```

### Assignments

```xscript
$variable = 10;
$array[1] = 10;
```

**Chained (double) assignment:**

```xscript
$x = $y = -1;
$x = $y = random(2);
```

### Expression Operators

| Operator | Description |
|----------|-------------|
| `+` | Addition (integers) or concatenation (strings) |
| `-` | Subtraction |
| `*` | Multiply |
| `/` | Divide |
| `%` | Modulus |
| `^` | Bitwise XOR |
| `&` | Bitwise AND |
| `\|` | Bitwise OR |
| `~` | Bitwise Negate |

### Logical Operators

| Operator | Description |
|----------|-------------|
| `&&` | And |
| `\|\|` | Or |
| `!` | Not |
| `==` | Equals |
| `!=` | Not equals |
| `>` / `>=` | Greater than / or equal |
| `<` / `<=` | Less than / or equal |

### Compound Assignment

```xscript
$count += 1;   $count -= 1;
$count *= 2;   $count /= 2;
++$count;      $count++;
--$count;      $count--;
```

### Constants

```xscript
$flag = RaceFlag::NPC;        // namespaced constant
$page = TextPage::MiscVoice;
$race = Xenon;                // top-level race constant
$owner = race::Argon;         // built-in race namespace (case-insensitive)
```

**Built-in constants:**

| Constant | Description |
|----------|-------------|
| `TRUE` / `FALSE` | Integer 1 / 0 |
| `NULL` | Null / no object |
| `PLAYERSHIP` | The player's current ship |
| `this` | The object this script is running on |
| `ThisSector` | The sector of `this` |
| `ThisOwner` | The race that owns `this` |
| `ThisHomebase` | The homebase of `this` |
| `ThisEnvironment` | The environment (sector/dock) of `this` |
| `DOCKEDAT` | The ship or station `this` is docked at |

---

### Function Main

`function main(...)` is the required script entry point:

```xscript
#DESCRIPTION "My script"
#VERSION 1

function DATATYPE_NULL main(VARSECTOR $sector, VARSHIP $ship)
{
    // script body
    return(null);
}
```

The parameter list declares script arguments using pardef type names (`VARSECTOR`, `VARSHIP`, `NUMBER`, etc.). An argument may allow several types with `|`, and may carry a description shown in the script editor:

```xscript
function main(NUMBER|STRING $a.version "Version", NUMBER $a.delay "Delay")
```

A multi-type argument can only be stored with one type, so it is written as `VALUE` by default, or as the first listed type with `--multitype first`.

 The optional return type after `function` can be a `DATATYPE_*` constant, `void` (equivalent to `DATATYPE_NULL`), or a pipe-separated combination (`DATATYPE_SHIP|DATATYPE_STATION`). If omitted, no return-type checking is performed.

---

### User-Defined Functions

Local-scoped functions define reusable routines with full variable isolation. All `$variables` inside a user function are private — the compiler mangles them automatically to `$var_fn.funcName` so they never collide with anything outside the function.

```xscript
function DATATYPE_INT clampValue(NUMBER $value, NUMBER $lo, NUMBER $hi)
{
    if ($value < $lo) { return($lo); }
    if ($value > $hi) { return($hi); }
    return($value);
}

function main(VARSECTOR $sector)
{
    $clamped = clampValue($count, 0, 100);
    return(null);
}
```

**Calling a user function:**

```xscript
$result = myFunction($arg1, $arg2);   // with return value
myFunction($arg1, $arg2);              // without return value
```

**Parameter types** can be any pardef keyword (`VARSECTOR`, `NUMBER`, `VALUE`, etc.) or a `DATATYPE_*` constant where an exact single-type pardef match exists. Omitting the type defaults to `VALUE`:

```xscript
function test($value1, $value2)   // both default to VALUE
{
    return($value1 + $value2);
}
```

**Return types** follow the same rules as `main`. Use `DATATYPE_NULL` or `void` for functions that don't return a value:

```xscript
function DATATYPE_NULL logSomething($msg)
{
    incomingMessage($msg, PlayerLog::Alert, TRUE);
}
```

**`return($x)` inside a user function** sets the function's return value and exits it. It does NOT exit the whole script (unlike `return` in `main`):

```xscript
function DATATYPE_INT checkSector(VARSECTOR $sector)
{
    if ($sector == NULL) { return(FALSE); }
    return(TRUE);
}
```

**Forward declarations** — functions can be called before they appear in the source file. The compiler performs a prepass scan to collect all signatures first.

**Recursion** — recursive calls produce a warning (not an error), since the shared mangled argument variables will be overwritten on each call.

**Name restrictions** — a user function name must not collide with an existing script command or constant (e.g. `function random()` is rejected).

---

### Subs

Subs are top-level routines that share the global variable scope — they are the X3-native `label:`/`endsub;` mechanism wrapped in more readable syntax.

```xscript
sub initialise()
{
    $count = 0;
    $flag = TRUE;
}

function main(VARSECTOR $sector)
{
    gosub initialise;
    $count += 1;    // $count is accessible here — subs share global scope
    return(null);
}
```

Subs can appear before or after `main`. The compiler always places `main`'s compiled commands first in the output, followed by all subs, regardless of source order.

**Early exit** — `endsub;` inside a sub block returns to the caller:

```xscript
sub processShip()
{
    if ($ship == NULL) { endsub; }
    $ship->setCommand(null);
}
```

The classic `label:`/`endsub;` inline syntax remains valid and works identically.

**Key differences from user functions:**

| | User function | Sub |
|--|---------------|-----|
| Variable scope | Private (mangled) | Shared with global |
| Arguments | Declared in `(...)` | None |
| Return value | Yes, via `return($x)` | No |
| Call syntax | `$r = test($arg);` | `gosub test;` |
| `endsub` | Early exit only | Early exit or implicit at `}` |

---

### Labels, Goto and Gosub

Plain labels remain available for cases where block-syntax subs aren't appropriate:

```xscript
gosub doWork;
goto cleanup;

cleanup:
    $count = 0;

doWork:
    $workResult = 42;
endsub;
```

Label names must be unique across the entire script — no label, sub, or user function may share the same name.

---

### Global Functions

```xscript
incomingMessage("Hello", PlayerLog::Alert, TRUE);
$sector = getSectorByCoord(22, 3);
```

### Function Overloads

```xscript
$x = random(10);       // random(max)
$x = random(5, 10);    // random(min, max) — same name, different arity
```

### Namespaces

```xscript
$x    = Utils::random(10);
$flag = RaceFlag::NPC;
```

### Object Methods and Properties

```xscript
$exists = $ship->exists();
$name   = $ship->name;          // getter
$ship->name = "My Freighter";   // setter
```

Methods may also use namespace-qualified names where the function belongs to a namespace:

```xscript
$flying.ware->player::setLFLTarget(TRUE, 200000);
$ship->Utils::random(10);
```

### Nested Function Calls

```xscript
$name = getSectorByCoord(22, 3)->name;
incomingMessage($ship->getName(), PlayerLog::Alert, FALSE);
if getSectorByCoord(22, 3)->exists() { ... }
```

### Arrays and Tables

```xscript
$array[0] = 100;
$value = $grid[2][3];
$table["key"] = "value";
$count = arraySize($array);
$keys  = tableKeys($table);
$array[$i++] = 10;              // post-increment in subscript
```

### Arrays in Expressions

An array element can be used anywhere in an expression, not only at the start: `$x = $b + $a[1] * $a[2];`, `if ($t["key"] == 3)`, `random($a[$i])`. Each element is read into a generated variable first (`$VarGen.1 = $a[1];`), and in a `while` condition the read is repeated on every pass. An array element on its own with nothing around it (`$a[0];`) is still an error. Array elements, function calls and properties can also be passed as the extra arguments of `call()`: `this->call("plugin.x", $options["max"], random(5));`.

### Inline Arrays

An array can be created and filled in one statement:

```xscript
$options = { "option 1", "option 2" };
$values = { 1, $count + 1, $obj->getValue() };
$grid = { { 1, 2 }, { 3, 4 } };
$none = { };
```

This is converted to `arrayAlloc(size)` followed by an assignment for each element, for example `$options = arrayAlloc(2); $options[0] = "option 1"; $options[1] = "option 2";`.

- Elements can be any expression, and can themselves be `{ ... }` arrays (a generated variable is used for each inner array). A trailing or doubled comma is an error.
- The target must be a variable or array element (`$a`, `$a[1]`), and the statement must end with `;`. It can span several lines.
- It must be a statement of its own: inside a `{ }` block when it follows `if`, `else` or `while`.
- If an element uses the target variable itself (`$a = { $a[0], 1 };`) the new array is built in a generated variable first, so the old value is still available.

### Inline Tables

A table can be created and filled in one statement, using `[ key: value, ... ]`:

```xscript
$settings = [ "name": $name, "count": random(10), $id + 1: "next" ];
$empty = [ ];
```

This is converted to `tableAlloc()` followed by `$settings[key] = value;` for each entry.

- Every entry needs a key, a colon and a value. A missing colon, key or value, or an extra or trailing comma, is an error.
- Keys and values can be any expression. Values can themselves be `{ ... }` arrays or `[ ... ]` tables, and inline arrays can contain inline tables.
- The same rules as inline arrays apply: the target is a variable or array/table element, the statement ends with `;` and can span several lines, and it must be a statement of its own.

### Inline Arrays and Tables as Arguments

An inline array or table can also be passed straight to a function, method or macro:

```xscript
addEquipmentPack(SS_WARE_PACK_COMBAT, [ SS_WARE_SW_FIGHT_1: 1, SS_WARE_SW_FIGHT_2: 1 ]);
$size = array::size({ 1, 2, $count });
foreach($ware, { SS_WARE_WINE, SS_WARE_GAMES })
{
   setWareFlags($ware, WareFlag::Luxury);
}
```

The array or table is built into a generated variable just before the statement, and that variable is passed as the argument. The variables are shared to keep the script's variable count down: `$VarGen.Array.1`, `.2`, ... (one per array passed in the same statement) and `$VarGen.Nested.1`, `.2`, ... for arrays inside arrays, all reused by every statement. The exception is a loop macro such as `foreach`, which keeps its array for the whole loop and so gets its own variable.

- It is built once, before the statement, so it cannot be used in a `while` condition, in an `else if`, or in a `switch`/`case` line: assign it to a variable first.
- Elements are evaluated before the rest of the statement runs, so an element that calls a function runs ahead of calls that come earlier in the same statement.

### Data Hints — `#datahint`

`data::get("key")` can return anything, so the compiler can't check what is done with the result. A `#datahint` line tells it what a key holds:

```xscript
#datahint "guilds.config" Table
#datahint "guilds.run" Integer
#datahint "main.universe" Sector
#datahint "pageid.guilds" Integer 9620
```

The format is `#datahint "key" Type [value]`:

- **Type** is a data type name: `Integer` (also `Number`), `String`, `Table`, `Array`, `Sector`, `Ship`, `Station`, `Ware`, … Several types can be given with `|` (`Integer|String`), and `Any` means no hint. Names are not case sensitive.
- **value** is optional, a number or a string in double quotes. It is only documentation, except for a number on a text page id (see below).
- A `// comment` can follow.

Variables that receive `data::get("key")` get that type, so the usual checks apply: an `Array` read with a string index warns, a `Sector` passed where a ware is expected warns, and so on. A key without a hint behaves as before.

The line produces no code and is read even inside an inactive `#ifdef`. It is also read from files that are included, so common keys can go in a library file that every script includes:

```xscript
#include "lib/lib.datahints.xs"
```

A hint that is defined twice with different contents gives a warning, and the first one is used.

**Text pages.** When a number is given, `T()` can use it: with `$page.id = data::get("pageid.guilds");` in the same file, `T($page.id, 12, "Hello")` is exported with `--text` to page 9620 (399620 in the text file, see below), instead of giving the "must be plain numbers" warning. This works while every assignment to `$page.id` in that file is a `data::get` of a key with a number, and they all give the same number. The compiled script still reads the page from the variable.

### Text Lookups — `T()`

`T(page, id, "default text", args...)` reads a text from the game's text database and keeps the default text next to the code that uses it.

```xscript
$title = T(3000, 1, "Guild Station");
$msg   = T(3000, 2, "%1 has docked at %2", $ship->getName(), $station->getName());
```

- With no extra arguments it becomes `readText(page, id)`.
- With one to five extra arguments it becomes `sprintfReadtext(page, id, args...)`; unused format arguments are filled with `null`.
- The default text must be a double-quoted string. It is **not** written to the compiled script.
- `T` is reserved as a function name.

**Exporting the default texts.** Add `--text <file>` when compiling to write every default text into a game text file. The game adds a prefix to its text page ids, which is the `TextPrefix` of the data file (39 for X3FL), so page 9620 is written as page `399620` (the prefix times 10000, plus the page). Scripts keep using the plain page number, and a page id of 10000 or more is taken as already prefixed and is not changed.

```
XScriptCompiler --load_data data.dat --compile my.script.xs --out my.script.xml --text 0001-L044.xml
XScriptCompiler --load_data data.dat --compile my.script.xs --out my.script.xml --text 0001-L044.pck
```

- The file can be `.xml` or `.pck`. It is created if it does not exist (the language id is taken from a name like `0001-L044.xml`, otherwise 44), otherwise entries are added or replaced and everything else in the file is left as it was. A `.pck` file is unpacked, updated and packed again.
- Page and text ids must be plain numbers for a text to be exported (a warning is shown otherwise). If the same page and id are used with different default texts, a warning is shown and the first is used.
- Texts in included files are exported as well. New pages are created with the title "XScript texts".

**`#text` directive.** To add a text to the text file without using it in the script, use `#text page id "text"` on a line of its own:

```xscript
#text 3000 10 "Texts used by another script"
#text 3000 11 "Quote \" and more"   // a comment may follow
```

It produces no code and is only used by `--text`. The page and id must be plain numbers and the text must be in double quotes (`\"` for a quote). `#text` lines are always read, even inside an `#ifdef` that is not active. Conflicts with a `T()` or another `#text` for the same page and id give the same warning as above.

### Conditions

```xscript
if ($count > 10) { ... }
else if ($count > 5) { ... }
else { ... }

if not $ship->exists() { ... }

while ($count < 10)
{
    $count += 1;
}
```

### Switch

`switch` selects a block by comparing one value against several cases. MSCI has no switch, so the compiler converts it into an `if` / `else if` / `else` chain.

```xscript
switch ($state)
{
    case 1:
    case 2:
        $text = "low";
        break;
    case "none":
        $text = "nothing";
        break;
    case PlayerLog::Alert:
        $text = "alert";
        break;
    default:
        $text = "other";
        break;
}
```

- Several `case` labels can share one block (`case 1: case 2:`).
- There is **no fall through**: every block, including the last one and `default`, must end with `break;`. The `break;` is not written to the output script.
- Nothing may sit between a `break;` and the next `case`/`default`, or before the first `case`.
- `default` is optional but must be last.
- A `break` anywhere else inside a case is an error unless it is inside a loop (`while`, `foreach`, `forTable`) that is itself inside that case. `continue` is allowed.
- The value can be any expression. If it is not a plain `$variable` it is evaluated once into a generated variable first.
- Case values can be numbers, strings (double quotes only), constants or variables.
- Two cases with the same value give a warning.
- `switch` must be inside a `{ }` block (not directly after `if`, `else` or `while`), and switches can be nested.

### While Loop — Increment in Condition

```xscript
while ($i++ < 10) { ... }
while (arraySize($myArray) < 10) { ... }
```

### Break and Continue

```xscript
while ($i < 100)
{
    if ($i == 50) { break; }
    if ($i == 25) { continue; }
    $i += 1;
}
```

### START Modifier

```xscript
START incomingMessage("Hello", PlayerLog::Alert, TRUE);
START $ship->call("plugin.myscript");
```

---

## Preprocessor

### Script Metadata

```xscript
#DESCRIPTION "My plugin script"
#VERSION 42
#COMMAND 1234
```

These appear before the `function main(...)` declaration.

### Datatype Hints

```xscript
#datatype $wing DATATYPE_WING
#datatype $obj DATATYPE_SHIP|DATATYPE_STATION
```

### Defines

```xscript
#define MAX_COUNT 100
#define ADD(a, b) a + b
#define DEBUG
#undef DEBUG
```

**Multi-line:**

```xscript
#define BIG_VALUE \
    100 + 200 + 300
```

**Conditional debug output:** a function-like macro can expand to nothing, so debug calls cost nothing in a release build.

```xscript
#define DEBUG

#ifdef DEBUG
#define DBG(msg) sendLog(PlayerLog::Debug, msg)
#else
#define DBG(msg)
#endif

DBG("guild cycle started");
```

Macro names and parameters are matched as whole words only, and `#define`, `#undef` and `#include` inside a skipped `#ifdef`/`#else` block are ignored.

### Conditional Compilation

```xscript
#ifdef PLATFORM_PC
    $platform = 1;
#elseif PLATFORM_LINUX
    $platform = 2;
#else
    $platform = 0;
#endif

#ifdef VERSION >= 1
    // compiled when VERSION is defined and equals 1 or higher
#endif

#ifndef DEBUG
    $logLevel = 0;
#endif
```

Supported comparison operators in conditions: `==`, `!=`, `>`, `<`, `>=`, `<=`

**Command-line defines:**

```
XScriptCompiler.exe --load_data data.dat --compile script.xs --out script.xml --define:DEBUG
```

### Include Files

```xscript
#include "utils.xs"
#include "common/helpers.xs"
```

Paths are resolved relative to the including file. Circular includes are detected and reported as an error.

### Warnings and `#pragma warning`

Besides type checks, the compiler warns about variables that are assigned but never read. Warnings can be switched off and on in the source:

```xscript
#pragma warning disable UnusedVariable   // by name, or by the number in the warning output
#pragma warning disable                  // no list = all warnings
#pragma warning enable                   // "restore" is accepted too
```

`disable`/`enable` accept `all`, one or more warning names, or numbers.

---

## Function Macros

```xscript
foreach($item, $myArray)
{
    incomingMessage($item->name, PlayerLog::Alert, TRUE);
}
```

`forTable` loops over every entry of a table (key/value map):

```xscript
forTable($key, $data, $table)
{
    incomingMessage($data, PlayerLog::Alert, TRUE);
}
```

It expands to a `tableNext` loop; `$key` and `$data` are set at the start of each pass, so `continue` and `break` work as expected. The loop ends when `tableNext` returns 0, so a table with the key `0` stops early.

Macro arguments may be function or method calls (`foreach($obj, $sector->getWrecks())`); the call is evaluated once into a generated variable. The call runs at the point of the macro, so inside any enclosing `if` or `while` block, never before it.

A macro expands to several statements, so put a macro inside `{ }` when it follows an `if` or `while`; without braces the condition only applies to the first generated statement.

Macros expand at compile time to native XScript. Additional macros may be defined in the game definition XML under `<Macros>`. Mod-added custom commands can be grouped under a namespace with the `namespace` attribute on the `<CustomEntry>` group and `namespaceAlias` on each `<Entry>`.

Macros may be used freely inside `function` and `sub` bodies, including nested inside other control structures. The compiler correctly isolates macro expansion from the enclosing block depth tracking so that nested `foreach` loops and `foreach` inside a `sub` produce correct output.

---

## Type Checking

The compiler tracks object types through assignments and function return values. Methods are validated against the inferred type of the object. User function parameters declared with a specific pardef are checked at call sites. Type mismatches produce warnings rather than errors.

---

## Data File

If `--load_data` is not specified, the compiler looks for `default_data.dat` in the working directory.

---

## Exit Codes

| Code | Meaning |
|------|---------|
| `0` | Compilation successful |
| `1` | Compilation failed (errors reported to stdout) |

---

## VS Code Extension

A Visual Studio Code extension (`xscript-x3fl-extension.zip`) provides editor support for `.xs` files.

**Features:**
- Syntax highlighting — keywords (`function`, `sub`, `endsub`, `void`, `foreach`), function/sub definition headers, pardef return types, variables, operators, strings, preprocessor directives
- Snippet completions — `function main`, `function`, `sub`, `foreach`, `if`, `while` structural templates with tab stops
- IntelliSense — autocomplete for all ~2,500 functions, methods, properties, constants, namespaces, and macros; `scriptCheck` arguments show script-name completions
- Signature help and hover documentation, including `allowNullObject`/`call()` bare-invocation functions
- Compiler errors/warnings appear as squiggles in the editor and in the Problems panel
- Compile from the editor title bar, right-click menu, or `Ctrl+Shift+B`; optional compile-on-save
- **XScript: Add Compile-time Define** command — interactively add a `#define` symbol to workspace settings via the Command Palette

**Configuration:**

| Setting | Description |
|---------|-------------|
| `xscript.compiler.exePath` | Full path to `XScriptCompiler.exe` |
| `xscript.compiler.dataFile` | Path to `default_data.dat` (auto-detected if in workspace root) |
| `xscript.compiler.outputDir` | Where compiled `.xml` files are written (defaults to alongside the `.xs` file) |
| `xscript.compiler.compileOnSave` | Set to `true` to compile automatically on every save |
| `xscript.compiler.defines` | Array of symbols to pre-define, e.g. `["DEBUG", "PLATFORM_PC"]` |

Place the `.dat` file in your workspace root and the extension loads function definitions automatically on startup.

---

## Feature Summary

- **Full XScript language** — arrays, tables, compound assignment, namespace constants, object methods and properties, two-pass compilation for correct type tracking
- **`function main(...)` entry point** — arguments declared as typed parameters; `#DESCRIPTION`, `#VERSION`, `#COMMAND` metadata directives; typed `return(value)`
- **User-defined local-scoped functions** — `function name(params) { ... }` with full variable isolation via automatic name mangling; forward declarations; recursion warning; name-collision checking
- **`sub name() { ... }` block syntax** — readable wrapper for native label/gosub/endsub; subs share global variable scope; `endsub;` for early exit
- **Function overloads and namespaces** — multiple functions sharing a name resolved by argument count; `Utils::random(...)` and namespaced constants; namespace-qualified object method calls (`$obj->namespace::method(...)`)
- **`T()` text lookups** — `T(page, id, "default", args...)` becomes `readText` / `sprintfReadtext`; `--text <file.xml|.pck>` exports the default texts
- **Inline tables** — `$t = [ "key": $data, "key2": 5 ];` converted to `tableAlloc` plus an assignment per entry
- **Inline arrays** — `$a = { "one", "two" };` converted to `arrayAlloc` plus an assignment per element; nested arrays supported
- **`switch` statement** — `switch`/`case`/`default` with several cases per block and no fall through, converted to an `if` / `else if` / `else` chain; duplicate-case warning
- **Function macros** — `foreach($value, $array) { ... }` and custom macros defined in the game definition XML; correct behaviour when nested or used inside subs
- **Preprocessor** — `#define`/`#undef`, `#ifdef`/`#ifndef`/`#elseif`/`#else`/`#endif` with optional comparison operators, `#include`, `#datatype`, multi-line defines, command-line `--define:NAME`
- **`scriptCheck` and `allowNullObject` function flags** — context-sensitive script-name completions in the VS Code extension; `call()` bare-invocation support
- **PCK support** — `.pck` output files are automatically compressed after compile; `.pck` input files are automatically decompressed before decompile
- **`--gamedir` and `--gamemod`** — build the data file by reading text pages and ware type lists directly from the game's `cat`/`dat` archives; layer a mod's archives on top; relative paths are resolved automatically
- **`--scan_scripts` and `--working`** — register user-defined function signatures in the output `.dat` by scanning `.xs` files across multiple directories
- **Multi-game data files** — pre-made definition XML files for X3 Terran Conflict, X3 Albion Prelude, X3 Farnham's Legacy, and X3 Farnham's Legacy Unofficial Patch
- **Decompiler** — converts compiled X3 XML scripts back to XScript source; `--usenamespace` for namespaced output
- **Multi-type and described `main` arguments** — `NUMBER|STRING $x "Description"`, `--multitype first|value`
- **`race::` namespace, custom-entry namespaces, unused-variable warning and `#pragma warning`**
- **`--viewdata --data:SECTION`** — print selected sections only; `--verbose` adds script details
- **Linux / macOS build** — GCC/Clang via `Makefile` or CMake; `--gamedir`/`--gamemod` available when built with libspk (`SPK_DIR`)
- **VS Code extension** — syntax highlighting, IntelliSense, signature help, hover docs, error squiggles, compile on save, compile-time define command
