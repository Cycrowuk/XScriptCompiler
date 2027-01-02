#pragma once
#include "BuildSettings.h"
#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

// An XScript Studio project (.xsproj, JSON) kept in the mod's folder. All paths are stored relative to the project folder
// when they are inside it, so the folder can be moved or shared.
// an extra file of the package (Package tab): source file or folder -> destination in the game folder layout
struct PackageFile
{
	QString source;                 // file or folder (relative to the project folder or absolute)
	QString dest;                   // path inside the package, e.g. "docs/readme.txt" or "t/" (a folder source keeps its layout below it)
	int target = 0;                 // 0 = zip and SPK, 1 = zip only, 2 = SPK script only
	QString spkType = "Extra";      // file type = keyword of the SPK script line (see config.json fileTypes; "" = none: only the copy to the stage folder)
};

// one text of the game text file: page and id as written in the scripts (the game's text prefix is added on export)
struct TextEntry
{
	int page = 0, id = 0;
	QString text;
	QString script;   // generated texts: the compiled script (relative path) it came from; empty for additional texts
	QString source;   // generated texts: where in the source, e.g. "plugin.a.xs:12"
	bool operator==(const TextEntry& o) const { return page == o.page && id == o.id && text == o.text && script == o.script && source == o.source; }
};

struct ScriptEntry
{
	QString path;         // absolute
	QString relPath;      // relative to the project folder
	bool library = false;
	bool globalInclude = false;   // a global include (--include) file: a library, cannot be unmarked on its own
	bool viaFolder = false;   // library because it is inside a library folder (cannot be unmarked on its own)
	QString description;  // from #DESCRIPTION
};

class Project
{
public:
	enum DataMode { UseDataFile, BuildFromXml, UseBuiltIn };   // UseBuiltIn: one of the data files that come with Studio (a game profile of config.json)

	QString file;                 // absolute path of the .xsproj ("" = not saved yet)
	QString name, author, version = "1.0", description, website;
	QStringList scriptDirs;       // folders searched for .xs files (relative or absolute); empty = the project folder
	QStringList missionDirs;      // folders with the Mission Director files (.xml/.pck); empty = director (and Extra/director)
	QStringList libraryDirs;      // every .xs below these folders is a library file
	QStringList libraryFiles;     // individual library files
	QStringList includeDirs;      // include folders: #include "file" is also looked up in each of these (--includedir)
	QStringList errorWarnings;    // warnings that stop the compile (--error:<name>), by name
	QStringList ignoreWarnings;   // warnings that are not reported (--ignoreWarning:<name>), by name
	QStringList includeFiles;     // global includes: added to every compiled script (--include)
	DataMode dataMode = BuildFromXml;
	QString dataFile;             // used when dataMode == UseDataFile / UseBuiltIn
	QString dataProfile;          // UseBuiltIn: the id of the game profile whose data file it is
	QString patchFile;                   // optional XML patch applied to the game XML (see xmlpatch in XmlModel.h); "" = no patch
	QString patchedXml;                  // the file the patch result is written to ("" = <output folder>/<game XML name>_patched.xml)
	QString patchStamp;                  // stamp of the base XML + patch the patched file was made from
	bool autoBuildData = true;           // build the data file automatically when the game XML changed (build mode only)
	QString dataStamp;                   // size/time of the game XML the data file was last built from (in memory + saved)
	QString compileFormat = "xml";       // default format of compiled scripts: "xml" or "pck" (packed)
	bool autoVersion = false;            // raise #VERSION of a script when it was changed since it was last compiled (a script can override: scriptAutoVersion)
	QMap<QString, QString> scriptAutoVersion; // per-script override (relative path -> "on" / "off"); missing = follow autoVersion
	QMap<QString, QString> missionFormats;   // like textFormats, for the mission files (director folder)
	QMap<QString, QString> textFormats;   // per text file of the project (relative path -> "xml" / "pck"); missing = the format of the file itself
	QMap<QString, QString> scriptFormats; // per-script override (relative path -> "xml" / "pck"); missing = the default
	QString compileDir = "compiled";   // where compiled .xml scripts go (relative to the project folder or absolute)
	bool vscodeDiagnostics = true;   // after compiling, write the errors/warnings to .vscode/xscript-diagnostics.json for the VS Code extension
	QList<TextEntry> extraTexts;        // additional texts added by hand (Texts tab): written on every compile
	QList<TextEntry> generatedTexts;    // texts the scripts contributed (T() and #text) in the last compiles: shown locked in the Texts tab
	bool textExport = false;      // compile with --text: write the default texts of T() and #text to textFile
	QString textFile;             // game text file, e.g. t/0001-L044.xml (relative to the project folder or absolute)
	QString pkgDir = "package";   // output folder of the zip / SPK script (and its "stage" folder)
	QString pkgGame = "X3FL 1.3"; // SPK "Game:" line: game id and version
	QString pkgForumLink, pkgEmail, pkgWebAddress;
	QString pkgPluginType = "Mod", pkgScriptType = "Normal";
	int primaryLanguage = 44;            // the mod's main language (the number of the text files: 44 = English)
	QList<PackageFile> pkgFiles;  // extra files copied into the package (images, docs, ...)
	QStringList pkgSpkLines;      // extra raw lines added to the SPK packager script (one per line, written before the saving section)
	QString pkgType = "spk";      // what the Package button makes: "spk" (packager script, built with spktool when turned on) or "zip"
	QString pkgAppendTo;          // package type "append": the existing SPK the files are added to (relative to the project folder or absolute)
	bool pkgExportZip = false;    // SPK package: also write a zip (ExportZip: line in the packager script)
	bool pkgBuildSpk = false;     // run spktool on the packager script after creating it
	bool themeOn = false;         // the project has its own colour theme (Settings > Appearance)
	QString themeName = "Light";  // its base theme
	QMap<QString, QString> themeColors;   // changes to single colours
	QStringList pkgDepends;       // SPK "Depend:" lines, e.g. Unofficial Patch|1.3.20|Cycrow
	QStringList defines;          // --define symbols used when compiling
	BuildSettings build;          // used when dataMode == BuildFromXml (scanDirs here = extra --working folders)

	QString folder() const;                           // project folder (absolute)
	QString abs(const QString& p) const;              // resolve a stored path
	QString rel(const QString& absPath) const;        // make a path storable (relative when inside the folder)
	QString relUp(const QString& absPath) const;      // like rel(), but may go up ("../..") when the path is on the same drive
	QString compileDirPath() const;
	QString readmeDir() const { return folder() + "/Readme"; }   // the project's readmes (packaged as PluginManager/Readme)
	bool patchEnabled() const { return !patchFile.trimmed().isEmpty(); }
	QString patchPath() const;                                // absolute patch file
	QString patchedPath() const;                              // absolute path of the patched XML
	QString effectiveGameXml() const;                         // the XML the data is built from: the patched file when a patch is set, else the game XML
	QString patchInputStamp() const;                          // size/time of the base XML and the patch file
	bool patchStale(QString* why = nullptr) const;            // the patched file must be (re)made
	bool applyPatch(QString* error, QStringList* log = nullptr);   // base XML + patch -> patched XML
	bool canBuildData() const;                                // the inputs of a data build exist (the patched XML may still have to be made)
	QString gameXmlStamp() const;                             // "size|modified" of the game XML ("" when missing)
	bool dataStale(QString* why = nullptr) const;             // build mode only: the data file is missing or older than / built from a different game XML
	QString outputFormat(const QString& absPath) const;       // "xml" or "pck" for a script (its override, else the default)
	bool hasFormatOverride(const QString& absPath) const;
	QString autoVersionSetting(const QString& absPath) const;     // "", "on" or "off" (the script's own setting; "" = follow the project)
	bool autoVersionFor(const QString& absPath) const;
	void setScriptAutoVersion(const QString& absPath, const QString& setting);
	QString cacheStatePath() const;                                // <project>.xscache: what each script was compiled from (to skip unchanged scripts)
	QString versionStatePath() const;                              // <project>.xsver: the CRC of each script at its last compile
	QStringList missionFiles() const;                   // the mission files of the project: director/ and Extra/director (.xml, .pck), absolute
	QString missionOutputFormat(const QString& absPath) const;
	bool hasMissionFormatOverride(const QString& absPath) const;
	void setMissionFormat(const QString& absPath, const QString& format);
	QString missionDir() const { const QStringList r = missionRoots(); return r.isEmpty() ? folder() + "/director" : r.first(); }   // where new mission files and the schema go
	QStringList missionRoots() const;                   // the mission folders, absolute
	QString missionRootOf(const QString& absFile) const;   // the mission folder the file is in (empty if none)
	QStringList textFiles() const;                      // the game text files added to the project: t/ and Extra/t (.xml, .pck), absolute
	QString textOutputFormat(const QString& absPath) const;   // "xml" / "pck": what the package gets (the chosen format, else the file's own)
	bool hasTextFormatOverride(const QString& absPath) const;
	void setTextFormat(const QString& absPath, const QString& format);   // "" = as the file
	void setScriptFormat(const QString& absPath, const QString& format);   // "" = back to the default
	QString compiledFile(const QString& absPath) const;       // <compile folder>/<script name>.xml|.pck
	QString textFilePath() const;                     // textFile, absolute ("" when none)                   // compileDir, absolute
	QString dataFilePath() const;                     // the .dat this project uses (existing file, or the build output), absolute; "" when none

	QList<ScriptEntry> scripts() const;               // all .xs files found, with library flags
	// what the data build needs: folders holding non-library scripts, and the library files to skip
	QStringList scanFolders() const;
	QStringList excludeFiles() const;
	BuildSettings effectiveBuild() const;             // build settings with absolute paths, project script folders and exclusions applied

	bool setLibraryFile(const QString& absPath, bool isLibrary);   // false when it is a library only because of a folder

	bool load(const QString& path, QString* error = nullptr);
	bool save(QString* error = nullptr);              // writes to `file`
	static QString readDescription(const QString& xsFile);
};

// Automatic version numbers: a CRC of the script (ignoring the #VERSION line and the line ends) is kept from the last successful compile;
// when it differs, #VERSION is raised by one before the next compile.
namespace autoversion
{
	QString contentCrc(const QByteArray& fileBytes);                                          // 8 hex digits
	bool raise(const QByteArray& original, QByteArray* result, int* oldVersion, int* newVersion);   // adds "#VERSION 1" when there is none
	QMap<QString, QString> loadState(const QString& file);
	bool saveState(const QString& file, const QMap<QString, QString>& state);
}
