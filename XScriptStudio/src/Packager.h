#pragma once
#include "Project.h"
#include <QList>
#include <QString>
#include <QStringList>

// Packages the result of a compile: the compiled script files and the text file are copied into a staging
// folder in the game's layout (scripts/ and t/), and from there either zipped or described by an SPK packager script.
namespace packager
{
	struct Result
	{
		bool ok = false;
		QString error;
		QString output;          // the zip / script that was written
		QStringList warnings;    // e.g. compiled files older than their source
		int scripts = 0;
		bool text = false;
	};

	// Lists for the SPK package information (game, plugin type, script type). They come from config.json:
	// the user's copy (<app config folder>/config.json) first, then config/config.json next to the program, then built-in defaults.
	struct Game { QString id, name; QStringList versions; };
	struct Config
	{
		QList<Game> games;
		QStringList pluginTypes, scriptTypes;
		QString source;          // the file the lists were read from ("" = built-in)
		QString error;           // set when a file was found but could not be read
	};
	// Starting points for a new project ("profiles" in config.json): the game XML and data file to use, plus package settings.
	// Relative xml / data paths are relative to the program folder (the installation has xml/ and data/ folders).
	struct Profile
	{
		QString id, name, description;
		QString xml, data, gameDir;
		QString game, pluginType, scriptType, compileFormat;
		QStringList depends;     // SPK "Depend:" lines
	};
	QList<Profile> loadProfiles();   // from <program folder>/config/config.json, then the user's config.json (same id = replaced)
	QString storedPath(const QString& profilePath);   // relative -> "$(APPDIR)/..." as stored in a project
	Config loadConfig();
	QString userConfigPath();
	QString ensureUserConfig();   // creates the user's config.json from the current lists when it does not exist; returns its path

	QString stageDir(const Project& p);                     // <package folder>/stage
	QString baseName(const Project& p);                     // file name without extension, e.g. "Guilds-0.88"
	Result createZip(const Project& p);
	Result createSpkScript(const Project& p);
}
