#pragma once
#include "BuildSettings.h"
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

// An XScript Studio project (.xsproj, JSON) kept in the mod's folder. All paths are stored relative to the project folder
// when they are inside it, so the folder can be moved or shared.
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
	enum DataMode { UseDataFile, BuildFromXml };

	QString file;                 // absolute path of the .xsproj ("" = not saved yet)
	QString name, author, version = "1.0", description, website;
	QStringList scriptDirs;       // folders searched for .xs files (relative or absolute); empty = the project folder
	QStringList libraryDirs;      // every .xs below these folders is a library file
	QStringList libraryFiles;     // individual library files
	QStringList includeFiles;     // global includes: added to every compiled script (--include)
	DataMode dataMode = BuildFromXml;
	QString dataFile;             // used when dataMode == UseDataFile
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
	bool pkgBuildSpk = false;     // run spktool on the packager script after creating it
	QStringList pkgDepends;       // SPK "Depend:" lines, e.g. Unofficial Patch|1.3.20|Cycrow
	QStringList defines;          // --define symbols used when compiling
	BuildSettings build;          // used when dataMode == BuildFromXml (scanDirs here = extra --working folders)

	QString folder() const;                           // project folder (absolute)
	QString abs(const QString& p) const;              // resolve a stored path
	QString rel(const QString& absPath) const;        // make a path storable (relative when inside the folder)
	QString compileDirPath() const;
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
