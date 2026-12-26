#include "Project.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

namespace
{
	QString clean(const QString& p) { return QDir::cleanPath(p); }
	QString key(const QString& p) { return clean(p).toLower(); }   // case-insensitive compare (Windows paths)
	QJsonArray arr(const QStringList& l) { QJsonArray a; for (const QString& s : l) a.append(s); return a; }
	QStringList list(const QJsonValue& v) { QStringList l; for (const auto& x : v.toArray()) l << x.toString(); return l; }
}

QString Project::folder() const { return file.isEmpty() ? QString() : QFileInfo(file).absolutePath(); }

QString Project::abs(const QString& p) const
{
	if (p.isEmpty()) return QString();
	if (QFileInfo(p).isAbsolute() || folder().isEmpty()) return clean(p);
	return clean(folder() + "/" + p);
}

QString Project::rel(const QString& absPath) const
{
	if (absPath.isEmpty() || folder().isEmpty()) return absPath;
	QString r = QDir(folder()).relativeFilePath(absPath);
	return r.startsWith("..") ? clean(absPath) : r;   // outside the project folder: keep absolute
}

QString Project::dataFilePath() const
{
	return dataMode == UseDataFile ? abs(dataFile) : abs(build.output);
}

QString Project::readDescription(const QString& xsFile)
{
	QFile f(xsFile);
	if (!f.open(QIODevice::ReadOnly)) return QString();
	static const QRegularExpression re("^\\s*#DESCRIPTION\\s+\"(.*)\"", QRegularExpression::CaseInsensitiveOption);
	for (int i = 0; i < 60 && !f.atEnd(); i++)
	{
		auto m = re.match(QString::fromUtf8(f.readLine()));
		if (m.hasMatch()) return m.captured(1);
	}
	return QString();
}

QList<ScriptEntry> Project::scripts() const
{
	QList<ScriptEntry> out;
	if (folder().isEmpty()) return out;
	QStringList roots;
	for (const QString& d : scriptDirs) roots << abs(d);
	if (roots.isEmpty()) roots << folder();

	QStringList libDirs;
	for (const QString& d : libraryDirs) libDirs << key(abs(d));
	QSet<QString> libFiles;
	for (const QString& f : libraryFiles) libFiles.insert(key(abs(f)));

	QSet<QString> seen;
	auto consider = [&](const QString& path, bool forceLibrary) {
		const QString k = key(path);
		if (seen.contains(k)) return;
		seen.insert(k);
		ScriptEntry e;
		e.path = clean(path);
		e.relPath = QDir(folder()).relativeFilePath(e.path);
		for (const QString& d : libDirs) if (k.startsWith(d + "/")) { e.library = true; e.viaFolder = true; }
		if (!e.library && (forceLibrary || libFiles.contains(k))) e.library = true;
		e.description = readDescription(e.path);
		out << e;
	};
	for (const QString& root : roots)
	{
		QDirIterator it(root, { "*.xs" }, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext()) consider(it.next(), false);
	}
	// library folders / files that are outside the script folders still appear in the list
	for (const QString& d : libraryDirs)
	{
		QDirIterator it(abs(d), { "*.xs" }, QDir::Files, QDirIterator::Subdirectories);
		while (it.hasNext()) consider(it.next(), true);
	}
	for (const QString& f : libraryFiles) if (QFileInfo::exists(abs(f))) consider(abs(f), true);

	std::sort(out.begin(), out.end(), [](const ScriptEntry& a, const ScriptEntry& b) {
		// "!" scripts first, then alphabetical by path
		bool ai = QFileInfo(a.path).fileName().startsWith('!'), bi = QFileInfo(b.path).fileName().startsWith('!');
		if (ai != bi) return ai;
		return a.relPath.compare(b.relPath, Qt::CaseInsensitive) < 0;
	});
	return out;
}

QStringList Project::scanFolders() const
{
	QStringList dirs;
	QSet<QString> seen;
	for (const ScriptEntry& e : scripts())
	{
		if (e.library) continue;
		QString d = QFileInfo(e.path).absolutePath();
		if (seen.contains(key(d))) continue;
		seen.insert(key(d));
		dirs << d;
	}
	return dirs;
}

QStringList Project::excludeFiles() const
{
	QStringList ex;
	for (const ScriptEntry& e : scripts()) if (e.library) ex << e.path;
	return ex;
}

BuildSettings Project::effectiveBuild() const
{
	BuildSettings s = build;
	s.gameXml = abs(s.gameXml);
	s.output = abs(s.output);
	if (!s.gameDir.trimmed().isEmpty()) s.gameDir = abs(s.gameDir);
	for (QString& d : s.scanDirs) d = abs(d);
	s.projectScanDirs = scanFolders();
	s.excludeFiles = excludeFiles();
	return s;
}

bool Project::setLibraryFile(const QString& absPath, bool isLibrary)
{
	const QString k = key(absPath);
	for (const QString& d : libraryDirs) if (k.startsWith(key(abs(d)) + "/")) return false;
	for (int i = libraryFiles.size() - 1; i >= 0; i--) if (key(abs(libraryFiles[i])) == k) libraryFiles.removeAt(i);
	if (isLibrary) libraryFiles << rel(absPath);
	return true;
}

bool Project::load(const QString& path, QString* error)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
	QJsonParseError pe;
	QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
	if (d.isNull() || !d.isObject()) { if (error) *error = pe.errorString(); return false; }
	QJsonObject o = d.object();
	if (o.value("type").toString() != "xscript-project") { if (error) *error = "Not an XScript Studio project file"; return false; }

	*this = Project();
	file = QFileInfo(path).absoluteFilePath();
	name = o.value("name").toString();
	author = o.value("author").toString();
	version = o.value("modVersion").toString("1.0");
	description = o.value("description").toString();
	website = o.value("website").toString();
	scriptDirs = list(o.value("scriptDirs"));
	libraryDirs = list(o.value("libraryDirs"));
	libraryFiles = list(o.value("libraryFiles"));
	dataMode = o.value("dataMode").toString() == "file" ? UseDataFile : BuildFromXml;
	dataFile = o.value("dataFile").toString();
	QJsonObject b = o.value("build").toObject();
	build.gameXml = b.value("gameXml").toString();
	build.output = b.value("output").toString();
	build.gameDir = b.value("gameDir").toString();
	build.gameMod = b.value("gameMod").toString();
	build.scanDirs = list(b.value("workingDirs"));
	build.verbose = b.value("verbose").toBool();
	build.scanScripts = b.value("scanScripts").toBool(true);
	return true;
}

bool Project::save(QString* error)
{
	if (file.isEmpty()) { if (error) *error = "No project file name"; return false; }
	QJsonObject o;
	o["type"] = "xscript-project";
	o["formatVersion"] = 1;
	o["name"] = name; o["author"] = author;
	o["modVersion"] = version;
	o["description"] = description; o["website"] = website;
	o["scriptDirs"] = arr(scriptDirs);
	o["libraryDirs"] = arr(libraryDirs);
	o["libraryFiles"] = arr(libraryFiles);
	o["dataMode"] = dataMode == UseDataFile ? "file" : "build";
	o["dataFile"] = dataFile;
	QJsonObject b;
	b["gameXml"] = build.gameXml; b["output"] = build.output; b["gameDir"] = build.gameDir; b["gameMod"] = build.gameMod;
	b["workingDirs"] = arr(build.scanDirs); b["verbose"] = build.verbose; b["scanScripts"] = build.scanScripts;
	o["build"] = b;
	QSaveFile f(file);
	if (!f.open(QIODevice::WriteOnly)) { if (error) *error = f.errorString(); return false; }
	f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
	if (!f.commit()) { if (error) *error = f.errorString(); return false; }
	return true;
}
