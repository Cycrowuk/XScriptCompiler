#pragma once
#include "Project.h"
#include <QList>
#include <QIcon>
#include <functional>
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
		QStringList skipped;     // extra files left out because the package has a file of that name already (scripts, texts, earlier extras)
		QList<int> skippedEntries; // indexes (in Project::pkgFiles) of the extra file entries where every file was left out
		QList<QStringList> commands; // createAppend: the spktool command lines (arguments) to run, in order
		int extras = 0;          // extra files (from the Package tab) in the package
		bool readme = false;     // a readme is in the package
	};

	// Lists for the SPK package information (game, plugin type, script type). They come from config.json:
	// the user's copy (<app config folder>/config.json) first, then config/config.json next to the program, then built-in defaults.
	struct Game { QString id, name; QStringList versions; };
	// SPK file types (Script, Text, Readme, Map, ...): the keyword of the SPK script line and the folder the files of that type go to in the
	// package (empty = no fixed folder: the destination is given for each file). In config.json: packager.fileTypes.
	struct FileType { QString name, dest; };
	// A game language: the number in text file names (0001-L044.xml), its name and flag. config.json: "languages": [ { "id": 44, "name": "English", "flag": "en" } ]
	// flag = a picture (png) or a short code whose locale/<code>.png is used; without a name the number is shown.
	struct Language { int id = 0; QString name, flag, code; };   // code = the ISO code of the language for the translation services (en, de, ...)
	// Translation services (config.json: "translators"). Each one lists the settings it needs; the Settings dialog makes the fields from them.
	//   { "id": "deepl", "name": "DeepL", "url": "https://...", "description": "...",
	//     "settings": [ { "id": "apiKey", "label": "API key", "type": "password", "required": true, "tooltip": "...", "default": "" } ] }
	// type: text, password, multiline, number (min / max / decimals), choice (options; "editable": true lets other values be typed), bool.
	struct TranslatorSetting
	{
		QString id, label, type = "text", tooltip, placeholder, def;
		QStringList options;
		double min = 0, max = 0;
		int decimals = 0;
		bool required = false, editable = false, hasRange = false;
	};
	struct Translator { QString id, name, url, description; QList<TranslatorSetting> settings; };
	struct Config
	{
		QList<Translator> translators;
		QList<Language> languages;
		QList<Game> games;
		QList<FileType> fileTypes;
		QStringList pluginTypes, scriptTypes;
		QString source;          // the file the lists were read from ("" = built-in)
		QString error;           // set when a file was found but could not be read
	};
	// copies a game text file, packing or unpacking it on the way: dst should end in .pck when pck is true (else .xml)
	bool copyTextFile(const QString& src, const QString& dst, bool pck, QString* error = nullptr);
	QString languageName(int id);      // the name from config.json ("" when the number is not defined)
	QString languageLabel(int id);     // "English (44)", or just the number when it is not defined
	QIcon languageIcon(int id);        // the flag (null when there is none)
	QIcon languageIcon(const Language& l);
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

	// text of a generated readme (project information, an "Information" section, file list); a null "information" = the default text
	QString readmeTemplate(const Project& p, const QString& information = QString());
	// the text of the Information section of a generated readme (found = false when the file has no such section)
	QString readmeInformation(const QString& readme, bool* found = nullptr);
	QString stageDir(const Project& p);                     // <package folder>/stage
	QString baseName(const Project& p);                     // file name without extension, e.g. "Guilds-0.88"
	// Reads an existing SPK packager script (.sps) and copies its package information into the project (name, author, version, description,
	// game, links, depends, plugin / script type), its other files into the extra files list (by file type), readmes into the project's
	// Readme folder and any line Studio does not know into the extra SPK lines. Script: and Text: lines are skipped (the compiler and the
	// text settings control them), as are Variable / FileType / Date / AutoSave lines. Returns a report; *error is set when the file cannot be read.
	// replace = false: only information that is still blank in the project is filled in (the defaults of a new project count as blank)
	QStringList importSpkScript(Project& p, const QString& file, bool replace, QString* error, bool infoOnly = false);   // infoOnly: only the package information, the file lines are left to the caller
	// A new project from a packager script: the package information, the readmes (Readme/), the other files (Extra/<their package folders>),
	// the scripts decompiled to .xs (src/) with the game data file. Returns the project file ("" and *error on failure); *log gets what was done.
	// The text files (Text / TextPck lines, wildcards included) a packager script lists, as text ids with the languages they exist in: 0001-L044.xml = id 1, language 44.
	struct TextId { int id = 0; QList<int> languages; };
	QList<TextId> scanTextIds(const QString& script);
	// what to do with the game text file, set in the import dialog (the default language of the mod and the text file the scripts' texts are written to)
	struct ImportOptions
	{
		int language = 44;          // the primary language of the project
		bool textOn = false;        // write the texts of the scripts to a text file (t/<id>-L<language>.<format>)
		int textId = 1;             // the id of that text file: a text of the package with this id (and the language) is the starting file
		QString textFormat;         // "xml" / "pck"; empty = the format of the file in the package
	};
	QString importProject(const QString& script, const QString& projectDir, const QString& dataFile, bool useNamespace, QStringList* log, QString* error,
	                     const std::function<void(int index, int total, const QString& what)>& progress = nullptr,
	                     QStringList* problems = nullptr, const ImportOptions* options = nullptr);   // problems: what could not be imported (also in the log)   // progress: index -1 = loading the data file, total = scripts to decompile
	Result createZip(const Project& p);
	Result createSpkScript(const Project& p);
	// "Append to SPK": stages the files like the other types and lists the spktool commands that add them to the existing package
	// (-append <spk> <type> <file> for each file, then -set <spk> <setting> <value> for the package information). r.output = the SPK.
	Result createAppend(const Project& p, const QString& spk);
}
