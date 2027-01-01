#include "BuildSettings.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QDir>
#include <QRegularExpression>
#include <QXmlStreamReader>

static QString quoted(const QString& s)
{
	return s.contains(' ') || s.isEmpty() ? "\"" + s + "\"" : s;
}

bool BuildSettings::isValid(QString* why) const
{
	if (gameXml.trimmed().isEmpty()) { if (why) *why = QObject::tr("Choose the game data XML."); return false; }
	if (!QFileInfo::exists(gameXml)) { if (why) *why = QObject::tr("The game data XML does not exist."); return false; }
	if (output.trimmed().isEmpty()) { if (why) *why = QObject::tr("Choose where to write the data file."); return false; }
	if (QFileInfo(output) == QFileInfo(gameXml)) { if (why) *why = QObject::tr("The output would overwrite the game XML."); return false; }
	if (!gameDir.trimmed().isEmpty() && !QFileInfo(gameDir).isDir()) { if (why) *why = QObject::tr("The game directory does not exist."); return false; }
	return true;
}

QString BuildSettings::commandLine() const
{
	QStringList a;
	a << "XScriptCompiler" << "--builddata" << quoted(gameXml) << "--out" << quoted(output);
	if (!gameDir.trimmed().isEmpty()) a << "--gamedir" << quoted(gameDir);
	if (!gameMod.trimmed().isEmpty() && !gameDir.trimmed().isEmpty()) a << "--gamemod" << quoted(gameMod);
	if (scanScripts)
	{
		a << "--scan_scripts";
		for (const QString& d : projectScanDirs) a << "--working" << quoted(d);
		for (const QString& d : scanDirs) a << "--working" << quoted(d);
		for (const QString& e : excludeFiles) a << "--exclude" << quoted(e);
	}
	if (verbose) a << "--verbose";
	if (!languageFile.trimmed().isEmpty()) a << quoted("--language:" + languageFile);
	return a.join(' ');
}

QString BuildSettings::readAddonFromXml(const QString& xmlFile)
{
	QFile f(xmlFile);
	if (!f.open(QIODevice::ReadOnly)) return QString();
	QXmlStreamReader xml(&f);
	while (!xml.atEnd())
	{
		xml.readNext();
		if (xml.isStartElement() && xml.name() == QLatin1String("Game"))
			return xml.attributes().value("directory").toString().trimmed();
	}
	return QString();
}

int BuildSettings::readLanguageFromXml(const QString& xmlFile)
{
	QFile f(xmlFile);
	if (!f.open(QIODevice::ReadOnly)) return 0;
	QXmlStreamReader xml(&f);
	while (!xml.atEnd())
	{
		xml.readNext();
		if (xml.isStartElement() && xml.name() == QLatin1String("Game"))
			return xml.attributes().value("language").toString().trimmed().toInt();
	}
	return 0;
}

bool BuildSettings::isAddonName(const QString& folderName)
{
	static const QRegularExpression re("^addon\\d*$", QRegularExpression::CaseInsensitiveOption);
	return re.match(folderName.trimmed()).hasMatch();
}

QString BuildSettings::withAddon(const QString& gameDir, const QString& addon, bool* changed)
{
	if (changed) *changed = false;
	QString dir = gameDir.trimmed();
	if (dir.isEmpty() || addon.trimmed().isEmpty()) return gameDir;
	QString clean = QDir::cleanPath(dir);
	if (isAddonName(QDir(clean).dirName())) return gameDir;               // already an addon folder
	if (!QDir(clean).exists(addon.trimmed())) return gameDir;              // nothing to append
	if (changed) *changed = true;
	return QDir::toNativeSeparators(clean + "/" + addon.trimmed());
}

QByteArray BuildSettings::toJson() const
{
	QJsonObject o;
	o["type"] = "xscript-build-profile";
	o["version"] = 1;
	o["gameXml"] = gameXml;
	o["output"] = output;
	o["gameDir"] = gameDir;
	o["gameMod"] = gameMod;
	o["scanScripts"] = scanScripts;
	o["scanDirs"] = QJsonArray::fromStringList(scanDirs);
	o["verbose"] = verbose;
	o["languageFile"] = languageFile;
	return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

bool BuildSettings::fromJson(const QByteArray& json)
{
	QJsonParseError err;
	QJsonDocument doc = QJsonDocument::fromJson(json, &err);
	if (err.error != QJsonParseError::NoError || !doc.isObject()) return false;
	QJsonObject o = doc.object();
	gameXml = o["gameXml"].toString();
	output = o["output"].toString();
	gameDir = o["gameDir"].toString();
	gameMod = o["gameMod"].toString();
	scanScripts = o["scanScripts"].toBool();
	scanDirs.clear();
	for (const QJsonValue& v : o["scanDirs"].toArray()) scanDirs << v.toString();
	verbose = o["verbose"].toBool();
	languageFile = o["languageFile"].toString();
	return true;
}

bool BuildSettings::save(const QString& file, QString* error) const
{
	QSaveFile f(file);
	if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
	f.write(toJson());
	if (!f.commit()) { if (error) *error = f.errorString(); return false; }
	return true;
}

bool BuildSettings::load(const QString& file, QString* error)
{
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
	if (!fromJson(f.readAll())) { if (error) *error = QObject::tr("Not a valid XScript build profile."); return false; }
	return true;
}
