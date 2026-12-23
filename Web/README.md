# XScript Reference — coding guide

A small web app that reads an XScript data file (`default_data.dat`, built by `XScriptCompiler --builddata`)
and shows its commands, constants, properties and scripts as searchable documentation.

```
 default_data.dat ──► Express API (server/) ──JSON──► React app (client/) ──► browser
      (binary)         parses + indexes once         fetches with /api/...
```

## 1. Run it

```bash
npm run install:all          # installs server/ and client/ dependencies
npm test                     # parses the data file and checks the result
```

Development (two terminals — the React dev server proxies `/api` to Express):

```bash
npm run dev:server           # http://localhost:4000   (restarts on code changes)
npm run dev:client           # http://localhost:5173   (open this one)
```

Production (one process: Express serves the built React app too):

```bash
npm run build
npm start                    # http://localhost:4000
```

Settings (environment variables): `DATA_FILE` path of the `.dat` to read (default `server/data/default_data.dat`),
`PORT` (default 4000). The server watches the data file and reloads itself when you rebuild it;
`POST /api/reload` forces a reload.

## 2. Project layout

```
server/
  src/datParser.js   binary .dat reader — the only file that knows the file format
  src/db.js          turns raw sections into a documentation model (+ search helpers)
  src/index.js       Express routes, file watching, static hosting of client/dist
  src/selftest.js    sanity test (`npm test`)
  data/              default_data.dat
client/
  src/main.jsx       entry: mounts <App/> inside <BrowserRouter>
  src/App.jsx        header, global search box, routes
  src/api.js         fetch wrapper         src/hooks.js   useApi(), useDebounced()
  src/components.jsx Pager, Badge, Code    src/styles.css  all styling (light/dark)
  src/pages/         Home, Functions, FunctionDetail, Constants, Reference
```

## 3. The data file format (datParser.js)

The compiler writes the file by dumping C++ structs, so the reader has to match them byte for byte.

* Little-endian. First a root header, then one header per section. A header is 18 bytes:
  `int16 version`, `int16 count`, `char name[14]`. The root header's name is `XSCRIPTDATA` and its count is
  the number of sections. Each section then holds `count` records.
* Most records are a fixed struct followed by variable-length strings. The struct holds the string *lengths*;
  each string follows as `length` bytes plus one NUL byte (even for length 0 — `Reader.str()` handles that).
* **Padding.** The C++ compiler pads structs to their alignment, and those bytes are in the file. For example
  `FunctionArgFileData` is `u32 + 3×u16` = 10 bytes but is written as 12. That is what the `r.skip(n)` calls are.
  When the compiler's structs in `CScriptData.h` change, this file must change with them.
* Sections can have a version (`CUSTOM` v2 and `SCRIPTS` v2 add fields) — handlers get `hdr.version`.
* Some sections (`GALIAS`, `NSFUNC`) store 16-bit characters instead of NUL-terminated strings (`Reader.wstr`).
* `npm test` checks that the parser ends exactly at the last byte of the file. If it ever doesn't, a struct has
  drifted — that check is the first thing to look at after a compiler change.

To add a field: find the struct in `CScriptData.h`, read the fields in the same order in the matching
handler in `datParser.js`, then expose it in `db.js`.

## 4. The model (db.js)

`loadDatabase(file)` returns plain objects (no classes) so it serialises straight to JSON:

| Property | Contents |
|---|---|
| `functions` | global (`GFUNC`) and object (`OFUNC`) commands merged; each has `args` (with the parameter type resolved from `PARDEF`), `returnTypes`, `refTypes`, `namespaces` (from `NSFUNC`), `aliases` (`GALIAS`), `example`, `commandText` and a generated `signature` |
| `constants` | namespaced constants, global constants, races and custom-data entries in one list with `name`, `value`, `type`, `group` |
| `properties` | `PROPERTIES` with the getter/setter commands resolved by id |
| `datatypes`, `pardefs`, `scripts`, `macros`, `wares`, `objectCommands` | the remaining sections |

IDs in the file are numbers that point into other sections (a function argument has a `pardefId`, a pardef has
datatype ids…). `db.js` builds `Map`s by id once, then resolves them — that is the pattern to follow for anything new.

Search is deliberately simple: a lower-cased text per function and `score()` ranks exact name > prefix > contains
in name > contains in description. With ~2,500 commands that takes a few milliseconds, so no search engine is needed.

## 5. The API (index.js)

| Route | Returns |
|---|---|
| `GET /api/meta` | file name, game, counts, modified time |
| `GET /api/functions?q=&kind=global|object&group=&namespace=&returns=&limit=&offset=` | `{ total, limit, offset, items }` (brief items) |
| `GET /api/functions/:id` | full function incl. `args`, `example`, `sameName` |
| `GET /api/groups`, `/api/namespaces` | filter lists |
| `GET /api/constants?q=&group=&namespace=&type=` , `/api/constant-groups` | constants |
| `GET /api/search?q=` | top matches from functions, constants, properties, scripts |
| `GET /api/properties, /datatypes, /parameter-types, /macros, /wares, /scripts, /object-commands` | reference lists |
| `POST /api/reload` | re-reads the data file |

Pattern for a new route: filter `db.xxx`, call `page(list, req)` for paged results, return JSON. Large lists
are paged (`limit` is capped) so the browser never receives the whole database in one response.

## 6. The front end

* **Routing** (react-router): `/functions`, `/functions/:id`, `/constants`, `/reference/:section`. Detail pages are
  real URLs, so they can be linked from the forum or your WordPress page.
* **Filters live in the URL** (`useSearchParams`) rather than component state — a filtered list can be bookmarked,
  and the back button works.
* **`useApi(path, params)`** loads data and returns `{ data, error, loading }`. **`useDebounced(value)`** waits until
  typing pauses so the API is not called on every key press.
* **Reference.jsx** is table-driven: each section is an entry in `SECTIONS` with an endpoint and a list of
  `[heading, render]` columns. Adding a page for another list is one object.
* No state library or CSS framework — the app is small enough that hooks and one stylesheet are clearer.

## 7. Ideas for next steps

1. **Links between pages** — link a function's return/ref types to a datatype page, and constants to the commands that use their group
   (`args[].constGroup` already holds the group name).
2. **Compare data files** — load two `.dat` files (game vs. mod) and list added/changed commands.
3. **Script pages** — `scripts` already has the argument list of every compiled script; show "used by" by scanning your `.xs` sources.
4. **Syntax highlighting** — replace `Code` in `components.jsx` with the keyword/colour rules from your VS Code extension.
5. **Static export** — write `db` to JSON at build time to host on plain web hosting without Node.
6. **Auth / upload** — if you let users upload a `.dat`, parse it in a size-limited request and never write it to a path they choose.

## 8. Known rough edges

* Parameter names in signatures (`colourCodeFor`) are derived from the argument descriptions in the data file,
  so they are only as good as those descriptions. Improving the descriptions in the XML improves the site.
* The format has no "documentation" field beyond `description`/`example`; richer docs would need new fields in the
  compiler's data file (and therefore new reading code in `datParser.js`).
* Tested with a data file built by compiler 1.1.x on Linux. The parser throws on an unknown section name rather than guessing.


## Command categories (in-game menu)

The Commands page has a category sidebar that mirrors the game's script-editor menu.
`server/data/categories.json` is generated from the game source:

```
node tools/buildCategories.js script_def.h scriptengine.h 0001-L044.xml server/data/categories.json
```

* `script_def.h` maps `SCRIPT_*` names to command ids
* `se_cmdmenudef` in `scriptengine.h` gives the nested menu layout
* text pages 2005, 302005, 352005, 382005, 392005 give the category titles (later pages override earlier)

API: `GET /api/categories` (tree with counts), `GET /api/functions?category=<id>` (includes sub-categories; `_none` = uncategorised).


## Deploying behind Apache (e.g. alongside WordPress, ISPConfig)

Build with the sub-path the site will live under, and run Node on localhost only:

```
npm run install:all
BASE_PATH=/xscript-docs npm run build
BASE_PATH=/xscript-docs PORT=4000 DATA_FILE=/opt/xscript-docs/server/data/default_data.dat npm start
```

`/etc/systemd/system/xscript-docs.service`:

```
[Unit]
Description=XScript docs
After=network.target

[Service]
WorkingDirectory=/opt/xscript-docs
Environment=NODE_ENV=production BASE_PATH=/xscript-docs PORT=4000
ExecStart=/usr/bin/node server/src/index.js
Restart=always
User=www-data

[Install]
WantedBy=multi-user.target
```

Enable the Apache modules once (`a2enmod proxy proxy_http`, then restart Apache). In ISPConfig open the website, go to Options, and add this to "Apache Directives" (it applies to both http and https):

```
ProxyPreserveHost On
ProxyPass /xscript-docs http://127.0.0.1:4000/xscript-docs
ProxyPassReverse /xscript-docs http://127.0.0.1:4000/xscript-docs
```

Updating the data: copy a new `default_data.dat` over the old one; the server reloads it automatically.
`HOST` defaults to 127.0.0.1 so the Node server is not reachable from outside.
