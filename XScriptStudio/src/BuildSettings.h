#pragma once
#include <QCoreApplication>
#include <QString>
#include <QStringList>
// "$(APPDIR)" in a stored path stands for the folder of the program (used by the profiles that point to the xml/ and data/ folders of the installation)
inline QString expandAppDir(const QString& p)
{
	// $(APPDIR) or ${APPDIR}, in any case
	static const QStringList tokens = { QStringLiteral("$(appdir)"), QStringLiteral("${appdir}") };
	for (const QString& token : tokens)
		if (p.startsWith(token, Qt::CaseInsensitive)) return QCoreApplication::applicationDirPath() + p.mid(token.size());
	return p;
}
#include <QString>
#include <QStringList>

// Everything the Build Data page needs to run `--builddata`; saved as a small JSON profile (.xsbuild)
struct BuildSettings
{
	QString gameXml;          // game data xml
	QString output;           // .dat to write
	QString gameDir;          // optional X3 install directory
	QString gameMod;          // optional mod folder
	bool scanScripts = false;
	QStringList scanDirs;     // --working directories
	bool verbose = false;
	QString languageFile;     // optional language json: its compiler texts are put into the data file (--language:)
	// set by a project (not saved in .xsbuild profiles): folders holding the project's scripts, and library files that must not be scanned
	QStringList projectScanDirs;
	QStringList excludeFiles;

	bool isValid(QString* why = nullptr) const;

	// --- addon folder handling (X3 keeps expansions in game\addon, game\addon2 ...) ---
	// The game xml names the addon folder in <Game directory="addon2">; "" when there is none.
	static QString readAddonFromXml(const QString& xmlFile);
	static int readLanguageFromXml(const QString& xmlFile);      // the language of the <Game> node (44 = English), 0 when not named
	static bool isAddonName(const QString& folderName);          // addon, addon2, ...
	// gameDir with the xml's addon folder appended - unless gameDir already ends in an addon folder, the xml names
	// none, or that folder does not exist inside gameDir. *changed tells whether anything was appended.
	static QString withAddon(const QString& gameDir, const QString& addon, bool* changed = nullptr);

	// the equivalent XScriptCompiler command line, for copy/paste into a batch file
	QString commandLine() const;

	bool save(const QString& file, QString* error = nullptr) const;
	bool load(const QString& file, QString* error = nullptr);
	QByteArray toJson() const;
	bool fromJson(const QByteArray& json);
};
