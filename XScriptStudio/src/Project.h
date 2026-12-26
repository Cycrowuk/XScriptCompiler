#pragma once
#include "BuildSettings.h"
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

// An XScript Studio project (.xsproj, JSON) kept in the mod's folder. All paths are stored relative to the project folder
// when they are inside it, so the folder can be moved or shared.
struct ScriptEntry
{
	QString path;         // absolute
	QString relPath;      // relative to the project folder
	bool library = false;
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
	DataMode dataMode = BuildFromXml;
	QString dataFile;             // used when dataMode == UseDataFile
	BuildSettings build;          // used when dataMode == BuildFromXml (scanDirs here = extra --working folders)

	QString folder() const;                           // project folder (absolute)
	QString abs(const QString& p) const;              // resolve a stored path
	QString rel(const QString& absPath) const;        // make a path storable (relative when inside the folder)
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
