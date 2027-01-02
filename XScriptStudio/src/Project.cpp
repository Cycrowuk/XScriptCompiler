#include "Project.h"

#include "XmlModel.h"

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

QString Project::abs(const QString& stored) const
{
	if (stored.isEmpty()) return QString();
	const QString p = expandAppDir(stored);
	if (QFileInfo(p).isAbsolute() || folder().isEmpty()) return clean(p);
	return clean(folder() + "/" + p);
}

QString Project::rel(const QString& absPath) const
{
	if (absPath.isEmpty() || folder().isEmpty() || !QFileInfo(absPath).isAbsolute()) return absPath;   // already relative: keep as typed
	QString r = QDir(folder()).relativeFilePath(absPath);
	return r.startsWith("..") ? clean(absPath) : r;   // outside the project folder: keep absolute
}

QString Project::relUp(const QString& absPath) const
{
	if (absPath.isEmpty() || folder().isEmpty() || !QFileInfo(absPath).isAbsolute()) return absPath;
	const QString r = QDir(folder()).relativeFilePath(absPath);
	return QDir::isAbsolutePath(r) ? clean(absPath) : r;   // a different drive stays absolute
}

namespace
{
	QString fileStamp(const QString& path)
	{
		const QFileInfo fi(path);
		return fi.exists() ? QString::number(fi.size()) + "|" + QString::number(fi.lastModified().toMSecsSinceEpoch()) : QString();
	}
}

QString Project::patchPath() const { return patchEnabled() ? abs(patchFile.trimmed()) : QString(); }

QString Project::patchedPath() const
{
	if (!patchedXml.trimmed().isEmpty()) return abs(patchedXml.trimmed());
	const QString base = abs(build.gameXml);
	if (base.isEmpty()) return QString();
	const QString outDir = build.output.trimmed().isEmpty() ? folder() : QFileInfo(abs(build.output)).absolutePath();
	return clean(outDir + "/" + QFileInfo(base).completeBaseName() + "_patched.xml");
}

QString Project::effectiveGameXml() const { return patchEnabled() ? patchedPath() : abs(build.gameXml); }

QString Project::patchInputStamp() const { return fileStamp(abs(build.gameXml)) + "#" + fileStamp(patchPath()); }

bool Project::patchStale(QString* why) const
{
	if (!patchEnabled() || build.gameXml.trimmed().isEmpty()) return false;
	if (!QFileInfo::exists(abs(build.gameXml)) || !QFileInfo::exists(patchPath())) return false;   // cannot be made
	if (!QFileInfo::exists(patchedPath())) { if (why) *why = QObject::tr("the patched XML has not been made yet"); return true; }
	if (!patchStamp.isEmpty())
	{
		if (patchStamp != patchInputStamp()) { if (why) *why = QObject::tr("the game XML or its patch has changed"); return true; }
		return false;
	}
	const QDateTime made = QFileInfo(patchedPath()).lastModified();
	if (QFileInfo(abs(build.gameXml)).lastModified() > made || QFileInfo(patchPath()).lastModified() > made)
	{ if (why) *why = QObject::tr("the game XML or its patch is newer than the patched XML"); return true; }
	return false;
}

bool Project::applyPatch(QString* error, QStringList* log)
{
	auto fail = [&](const QString& m) { if (error) *error = m; return false; };
	QFile bf(abs(build.gameXml)), pf(patchPath());
	if (!bf.open(QIODevice::ReadOnly)) return fail(QObject::tr("Cannot read the game XML %1").arg(QDir::toNativeSeparators(bf.fileName())));
	if (!pf.open(QIODevice::ReadOnly)) return fail(QObject::tr("Cannot read the patch file %1").arg(QDir::toNativeSeparators(pf.fileName())));
	QByteArray out;
	const xmlpatch::Result r = xmlpatch::apply(bf.readAll(), pf.readAll(), &out);
	if (!r.ok) return fail(r.error);
	if (log)
	{
		*log = r.log;
		log->prepend(QObject::tr("Patch applied: %1 operation(s) changed the XML, %2 found nothing").arg(r.applied).arg(r.unmatched));
	}
	const QString dst = patchedPath();
	QDir().mkpath(QFileInfo(dst).absolutePath());
	QSaveFile sf(dst);
	if (!sf.open(QIODevice::WriteOnly) || sf.write(out) != out.size() || !sf.commit()) return fail(QObject::tr("Cannot write %1").arg(QDir::toNativeSeparators(dst)));
	patchStamp = patchInputStamp();
	return true;
}

bool Project::canBuildData() const
{
	if (build.output.trimmed().isEmpty() || !QFileInfo::exists(abs(build.gameXml))) return false;
	return !patchEnabled() || QFileInfo::exists(patchPath());
}

QString Project::gameXmlStamp() const { return fileStamp(effectiveGameXml()); }

bool Project::dataStale(QString* why) const
{
	if (dataMode != BuildFromXml) return false;
	const QString out = abs(build.output);
	if (!canBuildData()) return false;   // nothing it could be built from
	if (patchStale(why)) return true;
	const QString xml = effectiveGameXml();
	const QFileInfo data(out);
	if (!data.exists()) { if (why) *why = QObject::tr("the data file does not exist yet"); return true; }
	const QString now = gameXmlStamp();
	if (!dataStamp.isEmpty())
	{
		if (dataStamp != now) { if (why) *why = QObject::tr("the game XML has changed since the data file was built"); return true; }
		return false;
	}
	if (QFileInfo(xml).lastModified() > data.lastModified()) { if (why) *why = QObject::tr("the game XML is newer than the data file"); return true; }
	return false;
}

QString Project::compileDirPath() const { return abs(compileDir.isEmpty() ? QString("compiled") : compileDir); }

QStringList Project::missionRoots() const
{
	QStringList r;
	if (missionDirs.isEmpty()) return { QDir::cleanPath(folder() + "/director"), QDir::cleanPath(folder() + "/Extra/director") };
	for (const QString& d : missionDirs) r << QDir::cleanPath(abs(d));
	return r;
}

QString Project::missionRootOf(const QString& absFile) const
{
	const QString f = QDir::cleanPath(absFile);
	QString best;
	for (const QString& r : missionRoots())
		if (f.startsWith(r + "/", Qt::CaseInsensitive) && r.size() > best.size()) best = r;
	return best;
}

QStringList Project::missionFiles() const
{
	QStringList r;
	for (const QString& d : missionRoots())
	{
		QDirIterator it(d, { "*.xml", "*.pck" }, QDir::Files, QDirIterator::Subdirectories);
		QStringList found;
		while (it.hasNext()) found << it.next();
		found.sort(Qt::CaseInsensitive);
		for (const QString& f : found)
		{
			const QString c = QDir::cleanPath(f);
			bool dup = false;
			for (const QString& x : r) if (x.compare(c, Qt::CaseInsensitive) == 0) dup = true;
			if (!dup) r << c;
		}
	}
	return r;
}

bool Project::hasMissionFormatOverride(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = missionFormats.begin(); it != missionFormats.end(); ++it) if (key(abs(it.key())) == k) return true;
	return false;
}

QString Project::missionOutputFormat(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = missionFormats.begin(); it != missionFormats.end(); ++it)
		if (key(abs(it.key())) == k) return it.value() == "pck" ? "pck" : "xml";
	return QFileInfo(absPath).suffix().compare("pck", Qt::CaseInsensitive) == 0 ? "pck" : "xml";
}

void Project::setMissionFormat(const QString& absPath, const QString& format)
{
	const QString k = key(absPath);
	for (auto it = missionFormats.begin(); it != missionFormats.end();)
		if (key(abs(it.key())) == k) it = missionFormats.erase(it); else ++it;
	if (format == "xml" || format == "pck") missionFormats.insert(rel(absPath), format);
}

QStringList Project::textFiles() const
{
	QStringList r;
	for (const QString& d : { folder() + "/t", folder() + "/Extra/t" })
	{
		QDirIterator it(d, { "*.xml", "*.pck" }, QDir::Files, QDirIterator::Subdirectories);
		QStringList found;
		while (it.hasNext()) found << it.next();
		found.sort(Qt::CaseInsensitive);
		for (const QString& f : found)
		{
			const QString c = QDir::cleanPath(f);
			bool dup = false;
			for (const QString& x : r) if (x.compare(c, Qt::CaseInsensitive) == 0) dup = true;
			if (!dup) r << c;
		}
	}
	return r;
}

bool Project::hasTextFormatOverride(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = textFormats.begin(); it != textFormats.end(); ++it) if (key(abs(it.key())) == k) return true;
	return false;
}

QString Project::textOutputFormat(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = textFormats.begin(); it != textFormats.end(); ++it)
		if (key(abs(it.key())) == k) return it.value() == "pck" ? "pck" : "xml";
	return QFileInfo(absPath).suffix().compare("pck", Qt::CaseInsensitive) == 0 ? "pck" : "xml";
}

void Project::setTextFormat(const QString& absPath, const QString& format)
{
	const QString k = key(absPath);
	for (auto it = textFormats.begin(); it != textFormats.end();)
		if (key(abs(it.key())) == k) it = textFormats.erase(it); else ++it;
	if (format == "xml" || format == "pck") textFormats.insert(rel(absPath), format);
}

QString Project::textFilePath() const { return textFile.trimmed().isEmpty() ? QString() : abs(textFile.trimmed()); }

QString Project::dataFilePath() const
{
	return dataMode != BuildFromXml ? abs(dataFile) : abs(build.output);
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
	for (const QString& d : includeDirs) libDirs << key(abs(d));   // files in include folders are only #included
	QSet<QString> incFiles;
	for (const QString& f : includeFiles) incFiles.insert(key(abs(f)));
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
		if (incFiles.contains(k)) { e.library = true; e.viaFolder = true; e.globalInclude = true; }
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
	for (const QString& f : includeFiles) if (QFileInfo::exists(abs(f))) consider(abs(f), true);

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

bool Project::hasFormatOverride(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = scriptFormats.begin(); it != scriptFormats.end(); ++it) if (key(abs(it.key())) == k) return true;
	return false;
}

QString Project::outputFormat(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = scriptFormats.begin(); it != scriptFormats.end(); ++it)
		if (key(abs(it.key())) == k) return it.value() == "pck" ? "pck" : "xml";
	return compileFormat == "pck" ? "pck" : "xml";
}

void Project::setScriptFormat(const QString& absPath, const QString& format)
{
	const QString k = key(absPath);
	for (auto it = scriptFormats.begin(); it != scriptFormats.end();)
		if (key(abs(it.key())) == k) it = scriptFormats.erase(it); else ++it;
	if (format == "xml" || format == "pck") scriptFormats.insert(rel(absPath), format);
}

QString Project::autoVersionSetting(const QString& absPath) const
{
	const QString k = key(absPath);
	for (auto it = scriptAutoVersion.begin(); it != scriptAutoVersion.end(); ++it) if (key(abs(it.key())) == k) return it.value();
	return QString();
}

bool Project::autoVersionFor(const QString& absPath) const
{
	const QString s = autoVersionSetting(absPath);
	return s == "on" ? true : s == "off" ? false : autoVersion;
}

void Project::setScriptAutoVersion(const QString& absPath, const QString& setting)
{
	const QString k = key(absPath);
	for (auto it = scriptAutoVersion.begin(); it != scriptAutoVersion.end();)
		if (key(abs(it.key())) == k) it = scriptAutoVersion.erase(it); else ++it;
	if (setting == "on" || setting == "off") scriptAutoVersion.insert(rel(absPath), setting);
}

QString Project::cacheStatePath() const
{
	if (file.isEmpty()) return QString();
	const QFileInfo fi(file);
	return fi.absolutePath() + "/" + fi.completeBaseName() + ".xscache";
}

QString Project::versionStatePath() const
{
	if (file.isEmpty()) return QString();
	const QFileInfo fi(file);
	return fi.absolutePath() + "/" + fi.completeBaseName() + ".xsver";
}

namespace autoversion
{
	static quint32 crc32(const QByteArray& d)
	{
		static quint32 table[256];
		static bool init = false;
		if (!init)
		{
			for (quint32 i = 0; i < 256; ++i) { quint32 c = i; for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; table[i] = c; }
			init = true;
		}
		quint32 c = 0xFFFFFFFFu;
		for (char b : d) c = table[(c ^ (quint8)b) & 0xFF] ^ (c >> 8);
		return c ^ 0xFFFFFFFFu;
	}

	static const QRegularExpression& versionLine()
	{
		static const QRegularExpression rx("^[ \\t]*#VERSION\\b[ \\t]*(\\d+)", QRegularExpression::MultilineOption);
		return rx;
	}

	QString contentCrc(const QByteArray& fileBytes)
	{
		QByteArray b = fileBytes;
		if (b.startsWith("\xEF\xBB\xBF")) b.remove(0, 3);
		QString s = QString::fromLatin1(b);      // byte for byte
		s.remove('\r');
		QStringList lines = s.split('\n');
		QByteArray norm;
		for (const QString& l : lines)
		{
			if (versionLine().match(l).hasMatch()) continue;
			norm += l.toLatin1(); norm += '\n';
		}
		return QString("%1").arg(crc32(norm), 8, 16, QChar('0'));
	}

	bool raise(const QByteArray& original, QByteArray* result, int* oldVersion, int* newVersion)
	{
		QByteArray b = original, bom;
		if (b.startsWith("\xEF\xBB\xBF")) { bom = b.left(3); b.remove(0, 3); }
		QString s = QString::fromLatin1(b);
		const auto m = versionLine().match(s);
		int o = 0;
		if (m.hasMatch())
		{
			o = m.captured(1).toInt();
			s.replace(m.capturedStart(1), m.capturedLength(1), QString::number(o + 1));
		}
		else s.prepend(QString("#VERSION 1") + (b.contains("\r\n") ? "\r\n" : "\n"));
		if (oldVersion) *oldVersion = o;
		if (newVersion) *newVersion = o + 1;
		if (result) *result = bom + s.toLatin1();
		return true;
	}

	QMap<QString, QString> loadState(const QString& file)
	{
		QMap<QString, QString> r;
		QFile f(file);
		if (file.isEmpty() || !f.open(QIODevice::ReadOnly)) return r;
		const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object().value("crc").toObject();
		for (auto it = o.begin(); it != o.end(); ++it) r.insert(it.key(), it.value().toString());
		return r;
	}

	bool saveState(const QString& file, const QMap<QString, QString>& state)
	{
		if (file.isEmpty()) return false;
		QJsonObject c;
		for (auto it = state.begin(); it != state.end(); ++it) c[it.key()] = it.value();
		QJsonObject o;
		o["comment"] = "CRC of each script at its last compile, used by Auto version in XScript Studio";
		o["crc"] = c;
		QSaveFile f(file);
		if (!f.open(QIODevice::WriteOnly)) return false;
		f.write(QJsonDocument(o).toJson());
		return f.commit();
	}
}

QString Project::compiledFile(const QString& absPath) const
{
	return compileDirPath() + "/" + QFileInfo(absPath).completeBaseName() + "." + outputFormat(absPath);
}

bool Project::setLibraryFile(const QString& absPath, bool isLibrary)
{
	const QString k = key(absPath);
	for (const QString& d : libraryDirs) if (k.startsWith(key(abs(d)) + "/")) return false;
	for (const QString& d : includeDirs) if (k.startsWith(key(abs(d)) + "/")) return false;
	for (const QString& f : includeFiles) if (key(abs(f)) == k) return false;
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
	missionDirs = list(o.value("missionDirs"));
	libraryFiles = list(o.value("libraryFiles"));
	includeFiles = list(o.value("globalIncludes"));
	includeDirs = list(o.value("includeDirs"));
	errorWarnings = list(o.value("errorWarnings"));
	ignoreWarnings = list(o.value("ignoreWarnings"));
	{
		const QString dm = o.value("dataMode").toString();
		dataMode = dm == "file" ? UseDataFile : dm == "builtin" ? UseBuiltIn : BuildFromXml;
		dataProfile = o.value("dataProfile").toString();
	}
	dataFile = o.value("dataFile").toString();
	compileDir = o.value("compileDir").toString("compiled");
	patchFile = o.value("patchFile").toString(); patchedXml = o.value("patchedXml").toString(); patchStamp = o.value("patchStamp").toString();
	autoBuildData = o.value("autoBuildData").toBool(true);
	dataStamp = o.value("dataStamp").toString();
	compileFormat = o.value("compileFormat").toString("xml") == "pck" ? "pck" : "xml";
	autoVersion = o.value("autoVersion").toBool(false);
	scriptAutoVersion.clear();
	{
		const QJsonObject av = o.value("scriptAutoVersion").toObject();
		for (auto it = av.begin(); it != av.end(); ++it) if (it.value().toString() == "on" || it.value().toString() == "off") scriptAutoVersion.insert(it.key(), it.value().toString());
	}
	themeOn = false; themeName = "Light"; themeColors.clear();
	{
		const QJsonObject th = o.value("theme").toObject();
		if (!th.isEmpty())
		{
			themeOn = true;
			themeName = th.value("name").toString("Light");
			const QJsonObject tc = th.value("colors").toObject();
			for (auto it = tc.begin(); it != tc.end(); ++it) themeColors.insert(it.key(), it.value().toString());
		}
	}
	missionFormats.clear();
	{
		const QJsonObject mf = o.value("missionFormats").toObject();
		for (auto it = mf.begin(); it != mf.end(); ++it) if (it.value().toString() == "xml" || it.value().toString() == "pck") missionFormats.insert(it.key(), it.value().toString());
	}
	textFormats.clear();
	{
		const QJsonObject tf = o.value("textFormats").toObject();
		for (auto it = tf.begin(); it != tf.end(); ++it) if (it.value().toString() == "xml" || it.value().toString() == "pck") textFormats.insert(it.key(), it.value().toString());
	}
	scriptFormats.clear();
	{
		const QJsonObject sf = o.value("scriptFormats").toObject();
		for (auto it = sf.begin(); it != sf.end(); ++it) if (it.value().toString() == "xml" || it.value().toString() == "pck") scriptFormats.insert(it.key(), it.value().toString());
	}
	{
		const QJsonObject k = o.value("package").toObject();
		pkgDir = k.value("dir").toString("package");
		pkgGame = k.value("game").toString("X3FL 1.3");
		pkgForumLink = k.value("forumLink").toString(); pkgEmail = k.value("email").toString(); pkgWebAddress = k.value("webAddress").toString();
		pkgPluginType = k.value("pluginType").toString("Mod"); pkgScriptType = k.value("scriptType").toString("Normal");
		primaryLanguage = k.value("primaryLanguage").toInt(44);
		pkgBuildSpk = k.value("buildSpk").toBool(false);
		pkgExportZip = k.value("exportZip").toBool(false);
		pkgType = k.value("type").toString("spk");
		if (pkgType != "zip" && pkgType != "append") pkgType = "spk";
		pkgAppendTo = k.value("appendTo").toString();
		pkgDepends.clear();
		for (const QJsonValue& v : k.value("depends").toArray()) pkgDepends << v.toString();
		pkgFiles.clear();
		for (const QJsonValue& v : k.value("files").toArray())
		{
			const QJsonObject f = v.toObject();
			PackageFile pf;
			pf.source = f.value("source").toString(); pf.dest = f.value("dest").toString();
			pf.target = qBound(0, f.value("target").toInt(0), 2);
			pf.spkType = f.value("spkType").toString("Extra");
			if (pf.spkType == "File") pf.spkType = "Extra";   // projects from before the file type list
			if (!pf.source.isEmpty()) pkgFiles << pf;
		}
		pkgSpkLines = list(k.value("spkLines"));
	}
	defines = list(o.value("defines"));
	vscodeDiagnostics = o.value("vscodeDiagnostics").toBool(true);
	textExport = o.value("textExport").toBool(false);
	textFile = o.value("textFile").toString();
	auto readTexts = [](const QJsonValue& v) {
		QList<TextEntry> out;
		for (const QJsonValue& e : v.toArray())
		{
			const QJsonObject t = e.toObject();
			TextEntry x;
			x.page = t.value("page").toInt(); x.id = t.value("id").toInt(); x.text = t.value("text").toString();
			x.script = t.value("script").toString(); x.source = t.value("source").toString();
			out << x;
		}
		return out;
	};
	extraTexts = readTexts(o.value("extraTexts"));
	generatedTexts = readTexts(o.value("generatedTexts"));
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
	if (!missionDirs.isEmpty()) o["missionDirs"] = arr(missionDirs);
	o["libraryFiles"] = arr(libraryFiles);
	o["globalIncludes"] = arr(includeFiles);
	o["includeDirs"] = arr(includeDirs);
	if (!errorWarnings.isEmpty()) o["errorWarnings"] = arr(errorWarnings);
	if (!ignoreWarnings.isEmpty()) o["ignoreWarnings"] = arr(ignoreWarnings);
	o["dataMode"] = dataMode == UseDataFile ? "file" : dataMode == UseBuiltIn ? "builtin" : "build";
	if (dataMode == UseBuiltIn) o["dataProfile"] = dataProfile;
	o["dataFile"] = dataFile;
	o["compileDir"] = compileDir;
	o["compileFormat"] = compileFormat;
	if (autoVersion) o["autoVersion"] = true;
	if (!scriptAutoVersion.isEmpty())
	{
		QJsonObject av;
		for (auto it = scriptAutoVersion.begin(); it != scriptAutoVersion.end(); ++it) av[it.key()] = it.value();
		o["scriptAutoVersion"] = av;
	}
	o["patchFile"] = patchFile; o["patchedXml"] = patchedXml; o["patchStamp"] = patchStamp;
	o["autoBuildData"] = autoBuildData;
	o["dataStamp"] = dataStamp;
	{
		QJsonObject sf;
		for (auto it = scriptFormats.begin(); it != scriptFormats.end(); ++it) sf[it.key()] = it.value();
		o["scriptFormats"] = sf;
	}
	{
		QJsonObject mf;
		for (auto it = missionFormats.begin(); it != missionFormats.end(); ++it) mf[it.key()] = it.value();
		if (!mf.isEmpty()) o["missionFormats"] = mf;
	}
	{
		QJsonObject tf;
		for (auto it = textFormats.begin(); it != textFormats.end(); ++it) tf[it.key()] = it.value();
		if (!tf.isEmpty()) o["textFormats"] = tf;
	}
	{
		QJsonObject k;
		k["dir"] = pkgDir; k["game"] = pkgGame; k["forumLink"] = pkgForumLink; k["email"] = pkgEmail; k["webAddress"] = pkgWebAddress;
		k["primaryLanguage"] = primaryLanguage; k["pluginType"] = pkgPluginType; k["scriptType"] = pkgScriptType; k["depends"] = arr(pkgDepends); k["buildSpk"] = pkgBuildSpk; k["type"] = pkgType; k["appendTo"] = pkgAppendTo; k["exportZip"] = pkgExportZip;
		{
			QJsonArray fa;
			for (const PackageFile& f : pkgFiles)
			{
				QJsonObject fo;
				fo["source"] = f.source; fo["dest"] = f.dest; fo["target"] = f.target; fo["spkType"] = f.spkType;
				fa.append(fo);
			}
			k["files"] = fa;
		}

		k["spkLines"] = arr(pkgSpkLines);
		o["package"] = k;
		if (themeOn)
		{
			QJsonObject th, tc;
			th["name"] = themeName;
			for (auto it = themeColors.begin(); it != themeColors.end(); ++it) tc[it.key()] = it.value();
			th["colors"] = tc;
			o["theme"] = th;
		}
	}
	o["defines"] = arr(defines);
	o["vscodeDiagnostics"] = vscodeDiagnostics;
	o["textExport"] = textExport;
	o["textFile"] = textFile;
	auto writeTexts = [](const QList<TextEntry>& l) {
		QJsonArray a;
		for (const TextEntry& x : l)
		{
			QJsonObject t;
			t["page"] = x.page; t["id"] = x.id; t["text"] = x.text;
			if (!x.script.isEmpty()) t["script"] = x.script;
			if (!x.source.isEmpty()) t["source"] = x.source;
			a.append(t);
		}
		return a;
	};
	o["extraTexts"] = writeTexts(extraTexts);
	o["generatedTexts"] = writeTexts(generatedTexts);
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
