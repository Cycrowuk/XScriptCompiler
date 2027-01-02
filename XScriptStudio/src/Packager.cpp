#include "Packager.h"

#include <QApplication>
#include <QCoreApplication>
#include <QSettings>
#include "BuildSettings.h"
#include "LibBridge.h"
#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QSet>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QDateTime>
#include <QtEndian>
#include <QXmlStreamReader>

namespace packager
{
static const FileType* findFileType(const Config& cfg, const QString& key, bool* pck = nullptr);
namespace
{
	QString packageDir(const Project& p) { return p.abs(p.pkgDir.trimmed().isEmpty() ? QStringLiteral("package") : p.pkgDir.trimmed()); }

	QString safeName(QString s)
	{
		s.replace(QRegularExpression("[^A-Za-z0-9 ._-]"), "");
		s = s.trimmed();
		return s.isEmpty() ? QStringLiteral("package") : s;
	}

	// a file of the package other than scripts and the text file (extra files, readme)
	struct Staged { QString rel; QString spkType; int target = 0; bool readme = false; QString spkPath; };   // spkPath: "$GAMEDIR/.." / "$PROJECTDIR/.." when the source is inside one of them ("" = the staged copy)

	// a destination inside the package: forward slashes, no leading slash, no ".." (so nothing is written outside the stage folder)
	// "$GAMEDIR/<rel>" / "$PROJECTDIR/<rel>" for a source file inside the game or project folder, "" for any other file
	QString variablePath(const Project& p, const QString& file)
	{
		auto inside = [&](const QString& base, QString* rel) {
			if (base.trimmed().isEmpty()) return false;
			const QString b = QDir::cleanPath(QDir(base).absolutePath()), f = QDir::cleanPath(QFileInfo(file).absoluteFilePath());
			if (f.size() <= b.size() || f.left(b.size()).compare(b, Qt::CaseInsensitive) != 0 || f[b.size()] != '/') return false;
			*rel = f.mid(b.size() + 1);
			return true;
		};
		QString rel;
		if (!p.build.gameDir.trimmed().isEmpty() && inside(p.abs(p.build.gameDir.trimmed()), &rel)) return "$GAMEDIR/" + rel;
		if (inside(p.folder(), &rel)) return "$PROJECTDIR/" + rel;
		return QString();
	}

	QString cleanRel(QString s)
	{
		s.replace('\\', '/');
		QStringList out;
		for (const QString& part : s.split('/', Qt::SkipEmptyParts))
			if (part != "." && part != "..") out << part;
		return out.join('/');
	}

	bool copyIntoStage(const QString& src, const QString& st, const QString& rel, Result& r)
	{
		const QString dst = st + "/" + rel;
		QDir().mkpath(QFileInfo(dst).absolutePath());
		QFile::remove(dst);
		if (!QFile::copy(src, dst)) { r.error = QObject::tr("Could not copy %1").arg(QDir::toNativeSeparators(src)); return false; }
		return true;
	}

	QString generateReadme(const Project& p, const QStringList& scripts, const QString& text, const QString& information = QString())
	{
		const QString name = p.name.isEmpty() ? QFileInfo(p.file).completeBaseName() : p.name;
		QStringList l;
		l << name + (p.version.trimmed().isEmpty() ? QString() : " " + p.version.trimmed());
		l << QString(l[0].size(), '=') << "";
		if (!p.author.trimmed().isEmpty()) l << "Author:  " + p.author.trimmed();
		l << "Date:    " + QDate::currentDate().toString("dd/MM/yyyy");
		if (!p.pkgGame.trimmed().isEmpty())
		{
			// the game's full name from the package lists (X3FL -> "X3: Farnham's Legacy") followed by the version
			const QString id = p.pkgGame.trimmed().section(' ', 0, 0), ver = p.pkgGame.trimmed().section(' ', 1).trimmed();
			QString gname = id;
			for (const Game& g : loadConfig().games) if (g.id.compare(id, Qt::CaseInsensitive) == 0 && !g.name.isEmpty()) { gname = g.name; break; }
			l << "Game:    " + gname + (ver.isEmpty() ? QString() : " " + ver);
		}
		if (!p.website.trimmed().isEmpty()) l << "Website: " + p.website.trimmed();
		if (!p.pkgWebAddress.trimmed().isEmpty()) l << "Web:     " + p.pkgWebAddress.trimmed();
		if (!p.pkgForumLink.trimmed().isEmpty()) l << "Forum:   " + p.pkgForumLink.trimmed();
		if (!p.pkgEmail.trimmed().isEmpty()) l << "Email:   " + p.pkgEmail.trimmed();
		l << "";
		if (!p.description.trimmed().isEmpty()) l << "Description" << "-----------" << p.description.trimmed() << "";
		QStringList dep;
		for (const QString& d : p.pkgDepends) if (!d.trimmed().isEmpty()) dep << d.trimmed();
		if (!dep.isEmpty())
		{
			l << "Requirements" << "------------";
			for (const QString& d : dep) l << "  " + QString(d).replace('|', "  ");
			l << "";
		}
		l << "Installation" << "------------"
		  << "Install the package with the SPK / mod manager, or extract the zip into the game folder (it keeps the game's folder layout)." << "";
		l << "Information" << "-----------";
		l << (information.isNull() ? QStringLiteral("Add any extra information here. It is kept when the readme is regenerated.") : information);
		l << "";
		l << "Files" << "-----";
		for (const QString& s : scripts) l << "  scripts/" + s;
		if (!text.isEmpty()) l << "  t/" + text;
		l << "";
		l << "Changes" << "-------" << "  " + (p.version.trimmed().isEmpty() ? QStringLiteral("1.0") : p.version.trimmed()) + ": " << "";
		return l.join("\r\n");
	}

	// copies the compiled scripts and the text file into <stage>/scripts and <stage>/t, then the extra files and the readme
	bool stage(const Project& p, Result& r, QStringList& scriptFiles, QString& textName, QList<Staged>& extra)
	{
		const QString st = stageDir(p);
		QDir(st).removeRecursively();   // the stage folder only holds what the packager copied into it
		if (!QDir().mkpath(st + "/scripts")) { r.error = QObject::tr("Could not create %1").arg(QDir::toNativeSeparators(st)); return false; }

		QStringList missing;
		for (const ScriptEntry& e : p.scripts())
		{
			if (e.library) continue;
			const QFileInfo src(e.path);
			const QFileInfo out(p.compiledFile(e.path));
			if (!out.exists()) { missing << src.fileName(); continue; }
			if (src.lastModified() > out.lastModified()) r.warnings << QObject::tr("%1 was changed after it was compiled").arg(src.fileName());
			const QString dst = st + "/scripts/" + out.fileName();
			QFile::remove(dst);
			if (!QFile::copy(out.absoluteFilePath(), dst)) { r.error = QObject::tr("Could not copy %1").arg(out.fileName()); return false; }
			scriptFiles << out.fileName();
		}
		if (!missing.isEmpty())
		{
			r.error = QObject::tr("These scripts have not been compiled yet - compile the project first:\n%1").arg(missing.join("\n"));
			return false;
		}
		if (scriptFiles.isEmpty() && !(p.textExport && QFileInfo::exists(p.textFilePath()))) { r.error = QObject::tr("There is nothing to package."); return false; }
		scriptFiles.sort(Qt::CaseInsensitive);

		if (p.textExport && !p.textFilePath().isEmpty())
		{
			const QFileInfo tf(p.textFilePath());
			if (!tf.exists()) r.warnings << QObject::tr("The text file %1 does not exist and is not included").arg(tf.fileName());
			else
			{
				QDir().mkpath(st + "/t");
				const QString dst = st + "/t/" + tf.fileName();
				QFile::remove(dst);
				if (!QFile::copy(tf.absoluteFilePath(), dst)) { r.error = QObject::tr("Could not copy %1").arg(tf.fileName()); return false; }
				textName = tf.fileName();
			}
		}

		// extra files (Package tab). A file with the name of one already in the package is skipped: in scripts/ and t/ the extension does not matter
		// (a compiled .xml and a .pck are the same script), elsewhere the whole path must match
		const Config cfg = loadConfig();
		auto dupKey = [](const QString& rel) {
			const QString low = rel.toLower();
			if (low.startsWith("scripts/") || low.startsWith("t/")) { const int dot = low.lastIndexOf('.'); if (dot > low.lastIndexOf('/')) return low.left(dot); }
			return low;
		};
		QSet<QString> taken;
		for (const QString& s : scriptFiles) taken.insert(dupKey("scripts/" + s));
		if (!textName.isEmpty()) taken.insert(dupKey("t/" + textName));
		// the mission files of the project (director folder): each in its output format, below director/ (subfolders are kept)
		{
			for (const QString& f : p.missionFiles())
			{
				const bool wantPck = p.missionOutputFormat(f) == "pck";
				QString sub = QDir::cleanPath(f);
				const QString mr = p.missionRootOf(f);
				const QString root = (mr.isEmpty() ? p.missionDir() : mr) + "/";
				sub = sub.startsWith(root, Qt::CaseInsensitive) ? sub.mid(root.size()) : QFileInfo(f).fileName();
				const int dot = sub.lastIndexOf('.');
				const QString rel = "director/" + (dot > sub.lastIndexOf('/') ? sub.left(dot) : sub) + (wantPck ? ".pck" : ".xml");
				if (taken.contains(dupKey(rel))) continue;
				taken.insert(dupKey(rel));
				QString err;
				if (!copyTextFile(f, st + "/" + rel, wantPck, &err)) { r.error = err; return false; }
				extra.append({ rel, QStringLiteral("Mission"), 0, false, QString() });
			}
		}
		// the other text files of the project (the t folder): each in its output format (right-click > Output format in the script list)
		{
			const QString compiledText = p.textExport ? QDir::cleanPath(p.textFilePath()) : QString();
			for (const QString& f : p.textFiles())
			{
				if (!compiledText.isEmpty() && f.compare(compiledText, Qt::CaseInsensitive) == 0) continue;
				const bool wantPck = p.textOutputFormat(f) == "pck";
				const QString rel = "t/" + QFileInfo(f).completeBaseName() + (wantPck ? ".pck" : ".xml");
				if (taken.contains(dupKey(rel))) continue;
				taken.insert(dupKey(rel));
				QString err;
				if (!copyTextFile(f, st + "/" + rel, wantPck, &err)) { r.error = err; return false; }
				extra.append({ rel, QStringLiteral("Text"), 0, false, QString() });
			}
		}
		int entryIndex = -1;
		for (const PackageFile& pf : p.pkgFiles)
		{
			++entryIndex;
			int entryFiles = 0, entrySkipped = 0;
			const QString srcPath = p.abs(pf.source);
			const QFileInfo si(srcPath);
			if (!si.exists()) { r.warnings << QObject::tr("The extra file %1 does not exist and is not included").arg(QDir::toNativeSeparators(srcPath)); continue; }
			// the file type's own folder comes first; the destination is then relative to it (or the whole path for types without one)
			QString cfgDir;
			if (const FileType* ft = findFileType(cfg, pf.spkType.trimmed())) cfgDir = cleanRel(ft->dest);
			const bool isSound = pf.spkType.trimmed().compare("Sound", Qt::CaseInsensitive) == 0;
			// Sound: wav files go to the sound folder, other sound files (music) to soundtrack
			auto typeDirOf = [&](const QString& file) { return isSound && QFileInfo(file).suffix().compare("wav", Qt::CaseInsensitive) != 0 ? QStringLiteral("soundtrack") : cfgDir; };
			// a destination starting with "/" is relative to the game folder, not to the folder of the file type ("path|folder" in a packager script)
			const bool fromRoot = pf.dest.trimmed().startsWith('/') || pf.dest.trimmed().startsWith('\\');
			const QString dest = cleanRel((fromRoot ? QString() : typeDirOf(si.fileName())) + "/" + pf.dest);
			if (si.isDir())
			{
				QDirIterator it(si.absoluteFilePath(), QDir::Files, QDirIterator::Subdirectories);
				int n = 0;
				while (it.hasNext())
				{
					const QString f = it.next();
					const QString fdest = cleanRel((fromRoot ? QString() : typeDirOf(f)) + "/" + pf.dest);
					const QString rel = (fdest.isEmpty() ? QString() : fdest + "/") + QDir(si.absoluteFilePath()).relativeFilePath(f);
					++entryFiles;
					if (taken.contains(dupKey(rel))) { r.skipped << rel; ++entrySkipped; ++n; continue; }
					taken.insert(dupKey(rel));
					if (!copyIntoStage(f, st, rel, r)) return false;
					extra.append({ rel, pf.spkType.trimmed(), pf.target, false, variablePath(p, f) });
					++n;
				}
				if (entryFiles > 0 && entrySkipped == entryFiles) r.skippedEntries << entryIndex;
				if (n == 0) r.warnings << QObject::tr("The extra folder %1 is empty").arg(QDir::toNativeSeparators(srcPath));
			}
			else
			{
				const QString rawDest = pf.dest.trimmed();
				const bool intoFolder = cleanRel(pf.dest).isEmpty() || rawDest.endsWith('/') || rawDest.endsWith('\\');
				const QString rel = intoFolder ? (dest.isEmpty() ? QString() : dest + "/") + si.fileName() : dest;
				if (taken.contains(dupKey(rel))) { r.skipped << rel; r.skippedEntries << entryIndex; continue; }
				taken.insert(dupKey(rel));
				if (!copyIntoStage(si.absoluteFilePath(), st, rel, r)) return false;
				extra.append({ rel, pf.spkType.trimmed(), pf.target, false, variablePath(p, si.absoluteFilePath()) });
			}
		}

		// readmes: everything in <project>/Readme -> PluginManager/Readme/<path>
		{
			const QString rd = p.readmeDir();
			QDirIterator it(rd, QDir::Files, QDirIterator::Subdirectories);
			QStringList found;
			while (it.hasNext()) found << it.next();
			found.sort(Qt::CaseInsensitive);
			for (const QString& f : found)
			{
				const QString rel = QStringLiteral("PluginManager/Readme/") + QDir(rd).relativeFilePath(f);
				if (!copyIntoStage(f, st, rel, r)) return false;
				extra.append({ rel, QStringLiteral("Readme"), 0, true });
			}
		}
		return true;
	}

	// ── minimal zip writer (deflate through qCompress) ───────────────────────────────────────────
	quint32 crc32(const QByteArray& d)
	{
		static quint32 table[256];
		static bool init = false;
		if (!init)
		{
			for (quint32 i = 0; i < 256; ++i)
			{
				quint32 c = i;
				for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
				table[i] = c;
			}
			init = true;
		}
		quint32 c = 0xFFFFFFFFu;
		for (unsigned char b : d) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
		return c ^ 0xFFFFFFFFu;
	}

	void put16(QByteArray& b, quint16 v) { b.append(char(v & 0xFF)); b.append(char(v >> 8)); }
	void put32(QByteArray& b, quint32 v) { put16(b, quint16(v & 0xFFFF)); put16(b, quint16(v >> 16)); }

	struct ZipEntry { QString name; quint32 crc, csize, usize, offset; quint16 method, time, date; };

	bool writeZip(const QString& zipPath, const QList<QPair<QString, QString>>& files, QString* error)   // (name in zip, file on disk)
	{
		QByteArray out;
		QList<ZipEntry> entries;
		const QDateTime now = QDateTime::currentDateTime();
		const quint16 dosTime = quint16((now.time().hour() << 11) | (now.time().minute() << 5) | (now.time().second() / 2));
		const quint16 dosDate = quint16(((now.date().year() - 1980) << 9) | (now.date().month() << 5) | now.date().day());
		for (const auto& f : files)
		{
			QFile in(f.second);
			if (!in.open(QIODevice::ReadOnly)) { if (error) *error = QObject::tr("Could not read %1").arg(f.second); return false; }
			const QByteArray data = in.readAll();
			QByteArray comp = qCompress(data, 9);       // 4 byte length, zlib header (2), deflate data, adler32 (4)
			quint16 method = 8;
			QByteArray raw;
			if (comp.size() > 10) raw = comp.mid(6, comp.size() - 10);
			if (raw.isEmpty() || raw.size() >= data.size()) { method = 0; raw = data; }
			ZipEntry e;
			e.name = f.first; e.crc = crc32(data); e.csize = quint32(raw.size()); e.usize = quint32(data.size());
			e.offset = quint32(out.size()); e.method = method; e.time = dosTime; e.date = dosDate;
			const QByteArray n = e.name.toUtf8();
			put32(out, 0x04034b50); put16(out, 20); put16(out, 0x0800); put16(out, method); put16(out, e.time); put16(out, e.date);
			put32(out, e.crc); put32(out, e.csize); put32(out, e.usize); put16(out, quint16(n.size())); put16(out, 0);
			out.append(n); out.append(raw);
			entries << e;
		}
		const quint32 cdStart = quint32(out.size());
		for (const ZipEntry& e : entries)
		{
			const QByteArray n = e.name.toUtf8();
			put32(out, 0x02014b50); put16(out, 20); put16(out, 20); put16(out, 0x0800); put16(out, e.method); put16(out, e.time); put16(out, e.date);
			put32(out, e.crc); put32(out, e.csize); put32(out, e.usize); put16(out, quint16(n.size())); put16(out, 0); put16(out, 0);
			put16(out, 0); put16(out, 0); put32(out, 0); put32(out, e.offset);
			out.append(n);
		}
		const quint32 cdSize = quint32(out.size()) - cdStart;
		put32(out, 0x06054b50); put16(out, 0); put16(out, 0); put16(out, quint16(entries.size())); put16(out, quint16(entries.size()));
		put32(out, cdSize); put32(out, cdStart); put16(out, 0);
		QSaveFile sf(zipPath);
		if (!sf.open(QIODevice::WriteOnly) || sf.write(out) != out.size() || !sf.commit()) { if (error) *error = QObject::tr("Could not write %1").arg(zipPath); return false; }
		return true;
	}
}

static QList<Translator> parseTranslators(const QJsonArray& trs)
{
	QList<Translator> out;
	for (const QJsonValue& v : trs)
	{
		const QJsonObject to = v.toObject();
		Translator t; t.id = to.value("id").toString().trimmed(); t.name = to.value("name").toString(t.id); t.url = to.value("url").toString(); t.description = to.value("description").toString();
		for (const QJsonValue& sv : to.value("settings").toArray())
		{
			const QJsonObject so = sv.toObject();
			TranslatorSetting s;
			s.id = so.value("id").toString().trimmed(); s.label = so.value("label").toString(s.id); s.type = so.value("type").toString("text").toLower();
			s.tooltip = so.value("tooltip").toString(); s.placeholder = so.value("placeholder").toString();
			const QJsonValue dv = so.value("default");
			s.def = dv.isBool() ? (dv.toBool() ? "true" : "false") : dv.isDouble() ? QString::number(dv.toDouble()) : dv.toString();
			for (const QJsonValue& ov : so.value("options").toArray()) s.options << ov.toString();
			s.required = so.value("required").toBool(); s.editable = so.value("editable").toBool();
			s.hasRange = so.contains("min") || so.contains("max");
			s.min = so.value("min").toDouble(0); s.max = so.value("max").toDouble(1000000); s.decimals = so.value("decimals").toInt(0);
			if (!s.id.isEmpty()) t.settings << s;
		}
		if (!t.id.isEmpty()) out << t;
	}
	return out;
}

Config loadConfig()
{
	Config c;
	c.games = { { "X2", "X2: The Threat", { "1.5" } }, { "X3", "X3: Reunion", { "2.5" } }, { "X3TC", "X3: Terran Conflict", { "3.4" } },
	            { "X3AP", "X3: Albion Prelude", { "3.3" } }, { "X3FL", "X3: Farnham's Legacy", { "1.3" } } };
	for (const char* n : { "Script", "Text", "Readme", "Map", "Mod", "Uninstall", "Sound", "Extra", "Screen", "Advert", "Mission" })
		c.fileTypes.append({ n, QString() });
	for (FileType& ft : c.fileTypes)
	{
		static const QMap<QString, QString> dirs = { { "Script", "scripts" }, { "Text", "t" }, { "Readme", "PluginManager/Readme" }, { "Map", "maps" }, { "Mod", "mods" },
			{ "Uninstall", "PluginManager/Uninstall" }, { "Sound", "s" }, { "Extra", "PluginManager/Extras" }, { "Screen", "loadscr" },
			{ "Advert", "PluginManager/Graphics" }, { "Mission", "director" } };
		ft.dest = dirs.value(ft.name);
	}
	c.languages = { { 44, "English", "en" }, { 49, "German", "de" }, { 33, "French", "fr" }, { 34, "Spanish", "es" }, { 39, "Italian", "it" }, { 7, "Russian", "ru" },
	                { 48, "Polish", "pl" }, { 42, "Czech", "cs" }, { 81, "Japanese", "ja" }, { 86, "Chinese", "zh" } };
	c.pluginTypes = { "Mod", "Normal", "Stable", "Experimental", "Cheat" };
	c.scriptTypes = { "Navigation", "Combat", "Mission", "AL Plugin", "Hotkey", "Ship Upgrade", "Ship Command", "Station Command", "Fleet Management", "Trade", "Piracy", "Cheat", "Extension Mod", "Rebalance", "Vanilla Fix", "General Mod", "Totel Conversion", "Wing Command" };
	// the program's config.json is the base; the user's copy (Project > Edit lists) overrides the lists it contains
	const QStringList candidates = { QCoreApplication::applicationDirPath() + "/config/config.json", userConfigPath() };
	for (const QString& path : candidates)
	{
		const bool isUser = path == userConfigPath();
		QFile f(path);
		if (!f.exists()) continue;
		if (!f.open(QIODevice::ReadOnly)) { c.error = QObject::tr("Could not read %1").arg(path); continue; }
		QJsonParseError pe;
		const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
		if (pe.error != QJsonParseError::NoError || !d.isObject()) { c.error = QObject::tr("%1: %2").arg(path, pe.errorString()); continue; }
		QJsonObject o = d.object();
		// a user copy written by an older Studio is a snapshot of the lists at that time: its script types would hide the
		// ones in the program's config.json. A copy with "_version" set (written by this version, or added by hand) is respected.
		const bool staleSnapshot = isUser && !o.contains("_version");
		{
			const QJsonArray langs = o.contains("languages") ? o.value("languages").toArray() : o.value("packager").toObject().value("languages").toArray();
			if (!langs.isEmpty())
			{
				c.languages.clear();
				for (const QJsonValue& v : langs)
				{
					const QJsonObject lo = v.toObject();
					Language l; l.id = lo.value("id").toInt(-1); l.name = lo.value("name").toString().trimmed(); l.flag = lo.value("flag").toString().trimmed(); l.code = lo.value("code").toString().trimmed();
					if (l.id >= 0) c.languages << l;
				}
			}
		}
		{
			const QList<Translator> trs = parseTranslators(o.value("translators").toArray());
			if (!trs.isEmpty()) c.translators = trs;
		}
		if (o.value("packager").isObject()) o = o.value("packager").toObject();   // lists live in the "packager" section of config.json
		auto strings = [](const QJsonValue& v) { QStringList l; for (const QJsonValue& x : v.toArray()) if (!x.toString().trimmed().isEmpty()) l << x.toString().trimmed(); return l; };
		if (o.contains("games"))
		{
			c.games.clear();
			for (const QJsonValue& v : o.value("games").toArray())
			{
				Game g;
				if (v.isString()) { g.id = v.toString().trimmed(); g.name = g.id; }
				else { const QJsonObject go = v.toObject(); g.id = go.value("id").toString().trimmed(); g.name = go.value("name").toString(g.id); g.versions = strings(go.value("versions")); }
				if (!g.id.isEmpty()) c.games << g;
			}
		}
		if (o.contains("fileTypes"))
		{
			c.fileTypes.clear();
			for (const QJsonValue& v : o.value("fileTypes").toArray())
			{
				FileType ft;
				if (v.isString()) ft.name = v.toString().trimmed();
				else { const QJsonObject fo = v.toObject(); ft.name = fo.value("name").toString().trimmed(); ft.dest = fo.value("dest").toString().trimmed(); }
				if (!ft.name.isEmpty()) c.fileTypes << ft;
			}
		}
		if (o.contains("pluginTypes")) c.pluginTypes = strings(o.value("pluginTypes"));
		if (o.contains("scriptTypes") && !staleSnapshot) c.scriptTypes = strings(o.value("scriptTypes"));
		c.source = path;
		c.error.clear();
	}
	if (c.translators.isEmpty())   // the user's config.json may be older: the services of the program's config.json
	{
		QFile f(QCoreApplication::applicationDirPath() + "/config/config.json");
		if (f.open(QIODevice::ReadOnly)) c.translators = parseTranslators(QJsonDocument::fromJson(f.readAll()).object().value("translators").toArray());
	}
	return c;
}

bool copyTextFile(const QString& src, const QString& dst, bool pck, QString* error)
{
	QFile in(src);
	if (!in.open(QIODevice::ReadOnly)) { if (error) *error = QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(src)); return false; }
	const QByteArray head = in.read(2);
	in.close();
	const bool srcPacked = head.size() == 2 && uchar(head[0]) == 0x1F && uchar(head[1]) == 0x8B;
	QDir().mkpath(QFileInfo(dst).absolutePath());
	QFile::remove(dst);
	bool ok = false;
	if (srcPacked == pck)
		ok = QFile::copy(src, dst);
	else if (pck)   // plain -> packed
		ok = QFile::copy(src, dst) && bridge::compressPck(QDir::toNativeSeparators(dst).toStdWString());
	else            // packed -> plain (written as UTF-8)
	{
		std::wstring text;
		QFile out(dst);
		QString xml;
		ok = bridge::readCompiledScript(QDir::toNativeSeparators(src).toStdWString(), text);
		if (ok)
		{
			xml = QString::fromStdWString(text);
			// written as UTF-8: a declaration that says another encoding (the game's own mission files are ISO-8859-1) would be wrong now
			static const QRegularExpression encRe("(<\\?xml[^>]*encoding\\s*=\\s*[\"'])[^\"']*([\"'])", QRegularExpression::CaseInsensitiveOption);
			xml.replace(encRe, QStringLiteral("\\1utf-8\\2"));
			ok = out.open(QIODevice::WriteOnly) && out.write(xml.toUtf8()) >= 0;
		}
	}
	if (!ok && error) *error = QObject::tr("Could not copy %1").arg(QFileInfo(src).fileName());
	return ok;
}

QString languageName(int id)
{
	for (const Language& l : loadConfig().languages) if (l.id == id) return l.name;
	return QString();
}

QString languageLabel(int id)
{
	const QString n = languageName(id);
	return n.isEmpty() ? QString::number(id) : QStringLiteral("%1 (%2)").arg(n).arg(id);
}

QIcon languageIcon(const Language& l)
{
	if (l.flag.isEmpty()) return QIcon();
	const QString app = QCoreApplication::applicationDirPath();
	for (const QString& c : { l.flag, app + "/config/" + l.flag, app + "/" + l.flag, app + "/locale/" + l.flag, app + "/locale/" + l.flag + ".png", app + "/config/" + l.flag + ".png" })
		if (QFileInfo(c).isFile()) return QIcon(c);
	return QIcon();
}

QIcon languageIcon(int id)
{
	for (const Language& l : loadConfig().languages) if (l.id == id) return languageIcon(l);
	return QIcon();
}

QString storedPath(const QString& p)
{
	const QString t = p.trimmed();
	if (t.isEmpty() || QFileInfo(t).isAbsolute() || t.startsWith("$(APPDIR)")) return t;
	return "$(APPDIR)/" + t;
}

QList<Profile> loadProfiles()
{
	QList<Profile> out;
	const QStringList candidates = { QCoreApplication::applicationDirPath() + "/config/config.json", userConfigPath() };
	for (const QString& path : candidates)
	{
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly)) continue;
		const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
		if (!d.isObject()) continue;
		for (const QJsonValue& v : d.object().value("profiles").toArray())
		{
			const QJsonObject o = v.toObject();
			Profile p;
			p.name = o.value("name").toString().trimmed();
			p.id = o.value("id").toString(p.name).trimmed();
			if (p.id.isEmpty() || p.name.isEmpty()) continue;
			p.description = o.value("description").toString();
			p.xml = o.value("xml").toString().trimmed();
			p.data = o.value("data").toString().trimmed();
			p.gameDir = o.value("gameDir").toString().trimmed();
			p.game = o.value("game").toString().trimmed();
			p.pluginType = o.value("pluginType").toString().trimmed();
			p.scriptType = o.value("scriptType").toString().trimmed();
			p.compileFormat = o.value("compileFormat").toString().trimmed().toLower();
			for (const QJsonValue& x : o.value("depends").toArray()) if (!x.toString().trimmed().isEmpty()) p.depends << x.toString().trimmed();
			bool replaced = false;
			for (Profile& e : out) if (e.id == p.id) { e = p; replaced = true; }
			if (!replaced) out << p;
		}
	}
	return out;
}

QString userConfigPath() { return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + "/config.json"; }

QString ensureUserConfig()
{
	const QString path = userConfigPath();
	if (QFileInfo::exists(path)) return path;
	const Config c = loadConfig();
	QJsonObject root, o;
	root["_version"] = 2;
	root["_comment"] = "XScript Studio settings that can be edited outside the program. 'packager' holds the lists of the SPK package information; the drop-down boxes also accept other typed values. Use 'Reload lists' in the program to apply.";
	QJsonArray games;
	for (const Game& g : c.games)
	{
		QJsonObject go; go["id"] = g.id; go["name"] = g.name; go["versions"] = QJsonArray::fromStringList(g.versions);
		games.append(go);
	}
	o["games"] = games;
	QJsonArray fts;
	for (const FileType& ft : c.fileTypes) { QJsonObject fo; fo["name"] = ft.name; fo["dest"] = ft.dest; fts.append(fo); }
	o["fileTypes"] = fts;
	o["pluginTypes"] = QJsonArray::fromStringList(c.pluginTypes);
	o["scriptTypes"] = QJsonArray::fromStringList(c.scriptTypes);
	root["packager"] = o;
	if (!c.translators.isEmpty())
	{
		QJsonArray trs;
		for (const Translator& t : c.translators)
		{
			QJsonObject to; to["id"] = t.id; to["name"] = t.name; to["url"] = t.url; to["description"] = t.description;
			QJsonArray ss;
			for (const TranslatorSetting& s : t.settings)
			{
				QJsonObject so; so["id"] = s.id; so["label"] = s.label; so["type"] = s.type;
				if (!s.tooltip.isEmpty()) so["tooltip"] = s.tooltip;
				if (!s.placeholder.isEmpty()) so["placeholder"] = s.placeholder;
				if (!s.def.isEmpty()) so["default"] = s.def;
				if (!s.options.isEmpty()) so["options"] = QJsonArray::fromStringList(s.options);
				if (s.required) so["required"] = true;
				if (s.editable) so["editable"] = true;
				if (s.hasRange) { so["min"] = s.min; so["max"] = s.max; }
				if (s.decimals) so["decimals"] = s.decimals;
				ss.append(so);
			}
			to["settings"] = ss; trs.append(to);
		}
		root["translators"] = trs;
	}
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0 || !f.commit()) return QString();
	return path;
}

// the text between the "Information" and "Files" headings of a generated readme; found = false when it has no such section
QString readmeInformation(const QString& readme, bool* found)
{
	if (found) *found = false;
	const QStringList lines = QString(readme).replace("\r\n", "\n").split('\n');
	int start = -1, end = -1;
	for (int i = 0; i + 1 < lines.size(); ++i)
	{
		const bool underline = !lines[i + 1].isEmpty() && lines[i + 1].trimmed().count('-') == lines[i + 1].trimmed().size();
		if (!underline) continue;
		if (start < 0 && lines[i] == "Information") start = i + 2;
		else if (start >= 0 && lines[i] == "Files") { end = i; break; }
	}
	if (start < 0 || end < start) return QString();
	if (found) *found = true;
	QStringList body = lines.mid(start, end - start);
	while (!body.isEmpty() && body.last().trimmed().isEmpty()) body.removeLast();   // the blank line before "Files"
	return body.join("\r\n");
}

QString readmeTemplate(const Project& p, const QString& information)
{
	QStringList scripts; QString text;
	for (const ScriptEntry& e : p.scripts())
		if (!e.library) scripts << QFileInfo(p.compiledFile(e.path)).fileName();
	scripts.sort(Qt::CaseInsensitive);
	if (p.textExport && !p.textFilePath().isEmpty()) text = QFileInfo(p.textFilePath()).fileName();
	return generateReadme(p, scripts, text, information);
}

QString stageDir(const Project& p) { return packageDir(p) + "/stage"; }

QString baseName(const Project& p)
{
	QString n = safeName(p.name.isEmpty() ? QFileInfo(p.file).completeBaseName() : p.name);
	if (!p.version.trimmed().isEmpty()) n += "-" + safeName(p.version);
	return n;
}

// the file type of a keyword; "ExtraPCK" is the type Extra with the file packed by the SPK tool (*pck = true)
static const FileType* findFileType(const Config& cfg, const QString& key, bool* pck)
{
	if (pck) *pck = false;
	for (const FileType& t : cfg.fileTypes) if (t.name.compare(key, Qt::CaseInsensitive) == 0) return &t;
	if (key.endsWith("pck", Qt::CaseInsensitive))
		for (const FileType& t : cfg.fileTypes) if (t.name.compare(key.left(key.size() - 3), Qt::CaseInsensitive) == 0) { if (pck) *pck = true; return &t; }
	return nullptr;
}

QStringList importSpkScript(Project& p, const QString& file, bool replace, QString* error, bool infoOnly)
{
	QStringList log;
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly)) { if (error) *error = QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(file)); return log; }
	const QByteArray raw = f.readAll();
	QString text = QString::fromUtf8(raw);
	if (text.contains(QChar::ReplacementCharacter)) text = QString::fromLatin1(raw);   // an older script in the local code page
	const QStringList lines = text.replace("\r\n", "\n").replace('\r', '\n').split('\n');
	const Config cfg = loadConfig();

	// Variable: $NAME value ($PATH = the folder of the script); a value can use the variables defined before it
	QMap<QString, QString> vars;
	vars["$PATH"] = QFileInfo(file).absolutePath();
	auto expand = [&](QString s) {
		for (int pass = 0; pass < 8; ++pass)
		{
			bool changed = false;
			for (auto it = vars.constBegin(); it != vars.constEnd(); ++it)
			{
				if (s.contains(it.key(), Qt::CaseInsensitive)) { s.replace(it.key(), it.value(), Qt::CaseInsensitive); changed = true; }
			}
			if (!changed) break;
		}
		return s;
	};
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (!l.startsWith("Variable:", Qt::CaseInsensitive)) continue;
		const QString rest = l.mid(9).trimmed();
		const int sp = rest.indexOf(QRegularExpression("\\s"));
		if (sp <= 0) continue;
		vars[rest.left(sp).trimmed()] = QDir::fromNativeSeparators(expand(rest.mid(sp).trimmed()));
	}
	// the project has no game folder yet: take $GAMEDIR from the script when that folder exists
	if (p.build.gameDir.trimmed().isEmpty() && vars.contains("$GAMEDIR") && QFileInfo(vars["$GAMEDIR"]).isDir())
	{
		p.build.gameDir = p.rel(vars["$GAMEDIR"]);
		log << QObject::tr("Game folder: %1").arg(QDir::toNativeSeparators(vars["$GAMEDIR"]));
	}

	int skippedScripts = 0, skippedTexts = 0, extras = 0, readmes = 0;
	QStringList info, kept;
	auto setIf = [&](QString& field, const QString& v, const QString& label, const QString& blankValue = QString()) {
		if (v.isEmpty() || field == v) return;
		const bool blank = field.trimmed().isEmpty() || (!blankValue.isEmpty() && field == blankValue);   // the default of a new project is not a choice yet
		if (!replace && !blank) { kept << label; return; }
		field = v; info << label + ": " + v;
	};
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (l.isEmpty() || l.startsWith('#')) continue;
		const int colon = l.indexOf(':');
		if (colon <= 0) continue;
		const QString key = l.left(colon).trimmed().toLower();
		const QString val = l.mid(colon + 1).trimmed();
		if (key == "variable" || key == "filetype" || key == "date" || key == "autosave" || key == "updatefile") continue;   // written by Studio itself
		else if (key == "exportzip") { if (!p.pkgExportZip) { p.pkgExportZip = true; info << QObject::tr("Also creates a zip (ExportZip)"); } }
		else if (key == "name") setIf(p.name, val, QObject::tr("Name"));
		else if (key == "author") setIf(p.author, val, QObject::tr("Author"));
		else if (key == "version") setIf(p.version, val, QObject::tr("Version"), "1.0");
		else if (key == "description") setIf(p.description, val, QObject::tr("Description"));
		else if (key == "game") setIf(p.pkgGame, val, QObject::tr("Game"), "X3FL 1.3");
		else if (key == "forumlink") setIf(p.pkgForumLink, val, QObject::tr("Forum link"));
		else if (key == "website") setIf(p.website, val, QObject::tr("Website"));
		else if (key == "webaddress") setIf(p.pkgWebAddress, val, QObject::tr("Update address"));
		else if (key == "email") setIf(p.pkgEmail, val, QObject::tr("Email"));
		else if (key == "plugintype") setIf(p.pkgPluginType, val, QObject::tr("Plugin type"), "Mod");
		else if (key == "scripttype") setIf(p.pkgScriptType, val, QObject::tr("Script type"), "Normal");
		else if (key == "depend")
		{
			bool have = false;
			for (const QString& d : p.pkgDepends) if (d.compare(val, Qt::CaseInsensitive) == 0) have = true;
			if (!have && !val.isEmpty()) { p.pkgDepends << val; info << QObject::tr("Depends on: %1").arg(val); }
		}
		else if (key == "script" || key == "scriptpck") ++skippedScripts;
		else if (key == "text" || key == "textpck") ++skippedTexts;
		else if (key == "mission" || key == "missionpck") continue;   // the mission files are imported with the files of the package
		else
		{
			// "Type: GAME id path": a file of one of the file types
			bool keyPck = false;
			const FileType* ft = findFileType(cfg, key, &keyPck);
			if (infoOnly && ft) continue;   // the file lines are left to the caller; an option or other unknown line is kept below
			QString path = val;
			if (ft)
			{
				// "path|folder": the folder in the package (relative to the game folder)
				QString destDir; bool hasDir = false;
				{ const int bar = path.lastIndexOf('|'); if (bar >= 0) { destDir = cleanRel(path.mid(bar + 1).trimmed()); path = path.left(bar).trimmed(); hasDir = !destDir.isEmpty(); } }
				if (path.startsWith("GAME ", Qt::CaseInsensitive)) { path = path.mid(5).trimmed(); const int sp = path.indexOf(QRegularExpression("\\s")); if (sp > 0) path = path.mid(sp).trimmed(); }
				// the path in the package: what follows the variable at its start
				QString pkgRel;
				const QRegularExpressionMatch m = QRegularExpression("^\\$[A-Za-z_]+/?(.*)$").match(path);
				if (m.hasMatch()) pkgRel = QDir::fromNativeSeparators(m.captured(1));
				if (hasDir) pkgRel = destDir + "/" + QFileInfo(QDir::fromNativeSeparators(path)).fileName();
				const QString src = QDir::fromNativeSeparators(expand(path));
				if (src.contains('*') || src.contains('?') || src.contains('$') || !QFileInfo::exists(src))
				{
					log << QObject::tr("Kept as an extra SPK line (file not found or a pattern): %1").arg(l);
					if (!p.pkgSpkLines.contains(l)) p.pkgSpkLines << l;
					continue;
				}
				if (ft->name == "Readme")
				{
					// readmes live in the project's Readme folder
					QString sub = pkgRel;
					if (sub.startsWith("PluginManager/Readme/", Qt::CaseInsensitive)) sub = sub.mid(21); else sub = QFileInfo(src).fileName();
					const QString dst = p.readmeDir() + "/" + sub;
					if (!QFileInfo::exists(dst))
					{
						QDir().mkpath(QFileInfo(dst).absolutePath());
						if (QFile::copy(src, dst)) { ++readmes; continue; }
						log << QObject::tr("Could not copy the readme %1").arg(QDir::toNativeSeparators(src));
					}
					continue;
				}
				PackageFile pf;
				pf.source = p.rel(src);
				pf.spkType = ft->name + (keyPck ? QString("PCK") : QString());
				const QString dir = cleanRel(ft->dest);
				QString rest = pkgRel;
				if (!dir.isEmpty() && rest.startsWith(dir + "/", Qt::CaseInsensitive)) rest = rest.mid(dir.size() + 1);
				const int slash = rest.lastIndexOf('/');
				pf.dest = (dir.isEmpty() ? rest : (slash > 0 ? rest.left(slash + 1) : QString()));
				if (!dir.isEmpty() && !pkgRel.startsWith(dir + "/", Qt::CaseInsensitive))
				{
					// a folder outside the one of the file type: relative to the game folder
					const int ps = pkgRel.lastIndexOf('/');
					pf.dest = ps > 0 ? "/" + pkgRel.left(ps) + "/" : QString();
				}
				bool have = false;
				for (const PackageFile& e : p.pkgFiles) if (e.source == pf.source && e.spkType == pf.spkType) have = true;
				if (!have) { p.pkgFiles << pf; ++extras; }
			}
			else
			{
				// not a keyword Studio knows (an option, a patch, ...): kept as it is
				if (!p.pkgSpkLines.contains(l)) { p.pkgSpkLines << l; log << QObject::tr("Kept as an extra SPK line: %1").arg(l); }
			}
		}
	}
	if (!kept.isEmpty()) info << QObject::tr("Kept the existing values of: %1").arg(kept.join(", "));
	log = info + log;
	log << QObject::tr("Extra files added: %1, readmes copied: %2; skipped %3 script and %4 text line(s) (controlled by Studio)").arg(extras).arg(readmes).arg(skippedScripts).arg(skippedTexts);
	return log;
}

// the texts of a game text file (.xml or packed .pck) as the project's texts: the page as written in the scripts (without the game's two-digit text prefix)
static QList<TextEntry> readTextEntries(const QString& file)
{
	QList<TextEntry> out;
	std::wstring content;
	if (!bridge::readCompiledScript(QDir::toNativeSeparators(file).toStdWString(), content)) return out;
	QXmlStreamReader xr(QString::fromStdWString(content));
	int page = 0;
	while (!xr.atEnd())
	{
		xr.readNext();
		if (!xr.isStartElement()) continue;
		if (xr.name() == QLatin1String("page")) page = xr.attributes().value("id").toInt();
		else if (xr.name() == QLatin1String("t"))
		{
			TextEntry t;
			t.page = page >= 100000 ? page % 10000 : page;
			t.id = xr.attributes().value("id").toInt();
			t.text = xr.readElementText(QXmlStreamReader::IncludeChildElements);
			out << t;
		}
	}
	return out;
}

QList<TextId> scanTextIds(const QString& script)
{
	QFile f(script);
	if (!f.open(QIODevice::ReadOnly)) return {};
	const QByteArray raw = f.readAll();
	QString text = QString::fromUtf8(raw);
	if (text.contains(QChar::ReplacementCharacter)) text = QString::fromLatin1(raw);
	const QStringList lines = text.replace("\r\n", "\n").replace('\r', '\n').split('\n');
	QMap<QString, QString> vars;
	vars["$PATH"] = QFileInfo(script).absolutePath();
	auto expand = [&](QString s) {
		for (int pass = 0; pass < 8; ++pass)
		{
			bool changed = false;
			for (auto it = vars.constBegin(); it != vars.constEnd(); ++it)
				if (s.contains(it.key(), Qt::CaseInsensitive)) { s.replace(it.key(), it.value(), Qt::CaseInsensitive); changed = true; }
			if (!changed) break;
		}
		return s;
	};
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (!l.startsWith("Variable:", Qt::CaseInsensitive)) continue;
		const QString rest = l.mid(9).trimmed();
		const int sp = rest.indexOf(QRegularExpression("\\s"));
		if (sp > 0) vars[rest.left(sp).trimmed()] = QDir::fromNativeSeparators(expand(rest.mid(sp).trimmed()));
	}
	static const QRegularExpression nameRe("^(\\d+)-L(\\d+)\\.(?:xml|pck)$", QRegularExpression::CaseInsensitiveOption);
	QMap<int, QSet<int>> ids;
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (l.isEmpty() || l.startsWith('#')) continue;
		const int colon = l.indexOf(':');
		if (colon <= 0) continue;
		const QString key = l.left(colon).trimmed().toLower();
		if (key != "text" && key != "textpck") continue;
		QString path = l.mid(colon + 1).trimmed();
		{ const int bar = path.lastIndexOf('|'); if (bar >= 0) path = path.left(bar).trimmed(); }
		if (path.startsWith("GAME ", Qt::CaseInsensitive)) { path = path.mid(5).trimmed(); const int sp = path.indexOf(QRegularExpression("\\s")); if (sp > 0) path = path.mid(sp).trimmed(); }
		const QString src = QDir::fromNativeSeparators(expand(path));
		const QString srcDir = QFileInfo(src).absolutePath(), srcName = QFileInfo(src).fileName();
		QStringList names;
		if (srcName.contains('*') || srcName.contains('?'))
		{
			if (!srcDir.contains('*') && !srcDir.contains('?') && !srcDir.contains('$')) names = QDir(srcDir).entryList(QStringList() << srcName, QDir::Files, QDir::Name);
		}
		else names << srcName;   // named on its own: the name is enough, the file does not have to exist
		for (const QString& n : names)
		{
			const auto m = nameRe.match(n);
			if (m.hasMatch()) ids[m.captured(1).toInt()].insert(m.captured(2).toInt());
		}
	}
	QList<TextId> r;
	for (auto it = ids.cbegin(); it != ids.cend(); ++it)
	{
		TextId t; t.id = it.key();
		t.languages = it.value().values();
		std::sort(t.languages.begin(), t.languages.end());
		r << t;
	}
	return r;
}

QString importProject(const QString& script, const QString& projectDir, const QString& dataFile, bool useNamespace, QStringList* logOut, QString* error,
	                     const std::function<void(int, int, const QString&)>& progress, QStringList* problems, const ImportOptions* options)
{
	QStringList log;
	auto problem = [&](const QString& m) { log << m; if (problems) *problems << m; };
	auto fail = [&](const QString& m) { if (error) *error = m; if (logOut) *logOut = log; return QString(); };
	if (!QFileInfo(script).isFile()) return fail(QObject::tr("The packager script does not exist."));
	if (projectDir.trimmed().isEmpty()) return fail(QObject::tr("Choose the project folder."));
	if (!dataFile.trimmed().isEmpty() && !QFileInfo(dataFile).isFile()) return fail(QObject::tr("The game data file does not exist."));
	const QString dir = QDir::cleanPath(QDir(projectDir).absolutePath());
	if (!QDir().mkpath(dir)) return fail(QObject::tr("Could not create %1").arg(QDir::toNativeSeparators(dir)));

	Project p;
	p.file = dir + "/import.xsproj";   // renamed below, once the name is known (the paths are relative to the folder)
	BuildSettings last;
	last.fromJson(QSettings().value("build/last").toByteArray());
	p.build = last;
	p.build.gameXml = p.rel(last.gameXml);
	p.build.gameDir = last.gameDir.trimmed().isEmpty() ? QString() : p.rel(last.gameDir);
	p.build.output = "default_data.dat";
	p.build.scanDirs.clear();
	p.build.scanScripts = true;
	p.version.clear();
	p.pkgGame.clear(); p.pkgPluginType.clear(); p.pkgScriptType.clear();
	if (options) p.primaryLanguage = options->language;
	if (!dataFile.trimmed().isEmpty()) { p.dataMode = Project::UseDataFile; p.dataFile = p.rel(QFileInfo(dataFile).absoluteFilePath()); }
	QDir().mkpath(dir + "/src"); QDir().mkpath(dir + "/lib"); QDir().mkpath(dir + "/Readme");
	p.scriptDirs = QStringList() << "src";
	p.libraryDirs = QStringList() << "lib";
	p.missionDirs = QStringList() << "director";
	p.includeDirs = QStringList() << "$(APPDIR)/include";

	QString err;
	log << importSpkScript(p, script, true, &err, true);
	if (!err.isEmpty()) return fail(err);
	if (p.version.isEmpty()) p.version = "1.0";
	if (p.pkgGame.isEmpty()) p.pkgGame = "X3FL 1.3";
	if (p.pkgPluginType.isEmpty()) p.pkgPluginType = "Mod";
	if (p.pkgScriptType.isEmpty()) p.pkgScriptType = "Normal";
	if (p.name.trimmed().isEmpty()) p.name = QFileInfo(script).completeBaseName();

	// the file lines
	QFile f(script);
	f.open(QIODevice::ReadOnly);
	const QByteArray raw = f.readAll();
	QString text = QString::fromUtf8(raw);
	if (text.contains(QChar::ReplacementCharacter)) text = QString::fromLatin1(raw);
	const QStringList lines = text.replace("\r\n", "\n").replace('\r', '\n').split('\n');
	const Config cfg = loadConfig();
	QMap<QString, QString> vars;
	vars["$PATH"] = QFileInfo(script).absolutePath();
	auto expand = [&](QString s) {
		for (int pass = 0; pass < 8; ++pass)
		{
			bool changed = false;
			for (auto it = vars.constBegin(); it != vars.constEnd(); ++it)
				if (s.contains(it.key(), Qt::CaseInsensitive)) { s.replace(it.key(), it.value(), Qt::CaseInsensitive); changed = true; }
			if (!changed) break;
		}
		return s;
	};
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (!l.startsWith("Variable:", Qt::CaseInsensitive)) continue;
		const QString rest = l.mid(9).trimmed();
		const int sp = rest.indexOf(QRegularExpression("\\s"));
		if (sp > 0) vars[rest.left(sp).trimmed()] = QDir::fromNativeSeparators(expand(rest.mid(sp).trimmed()));
	}

	// the compiled scripts to decompile and the text files: whether each one is packed (.pck) is kept so the project outputs the same format.
	// A file named on its own ("single") wins over the same file found through a wildcard.
	struct Found { QString file; bool pck = false; bool single = false; };
	QList<Found> scriptEntries, textEntries;
	auto record = [](QList<Found>& list, const QString& file, bool pck, bool single) {
		for (Found& f : list)
			if (f.file.compare(file, Qt::CaseInsensitive) == 0)
			{
				if (f.single) return;                    // already named on its own
				if (single) { f.pck = pck; f.single = true; }   // a single entry overrides what a wildcard found
				return;
			}
		list.append({ file, pck, single });
	};
	int extras = 0, readmes = 0, texts = 0, missions = 0;
	for (const QString& raw1 : lines)
	{
		const QString l = raw1.trimmed();
		if (l.isEmpty() || l.startsWith('#')) continue;
		const int colon = l.indexOf(':');
		if (colon <= 0) continue;
		const QString key = l.left(colon).trimmed().toLower();
		QString path = l.mid(colon + 1).trimmed();
		const bool isScript = key == "script" || key == "scriptpck", isText = key == "text" || key == "textpck", isMission = key == "mission" || key == "missionpck";
		bool keyPck = false;
		const FileType* ft = findFileType(cfg, key, &keyPck);
		if (!isScript && !isText && !isMission && !ft) continue;   // package information (done) or an option (importSpkScript kept it as an SPK line)
		// "path|folder": the folder in the package (relative to the game folder)
		QString destDir;
		{ const int bar = path.lastIndexOf('|'); if (bar >= 0) { destDir = cleanRel(path.mid(bar + 1).trimmed()); path = path.left(bar).trimmed(); } }
		if (path.startsWith("GAME ", Qt::CaseInsensitive)) { path = path.mid(5).trimmed(); const int sp = path.indexOf(QRegularExpression("\\s")); if (sp > 0) path = path.mid(sp).trimmed(); }
		QString pkgRel;   // what follows the variable at the start of the path: the folder inside the package
		const QRegularExpressionMatch m = QRegularExpression("^(\\$[A-Za-z_]+)/?(.*)$").match(QDir::fromNativeSeparators(path));
		// only $STAGEDIR and $GAMEDIR paths are package paths; for the others the package folder is the one of the file type
		if (m.hasMatch() && (m.captured(1).compare("$STAGEDIR", Qt::CaseInsensitive) == 0 || m.captured(1).compare("$GAMEDIR", Qt::CaseInsensitive) == 0)) pkgRel = m.captured(2);
		const QString src = QDir::fromNativeSeparators(expand(path));
		// wildcards in the file name
		QStringList found;
		const QString srcDir = QFileInfo(src).absolutePath(), srcName = QFileInfo(src).fileName();
		if (srcName.contains('*') || srcName.contains('?'))
		{
			if (srcDir.contains('*') || srcDir.contains('?') || srcDir.contains('$')) { problem(QObject::tr("Not imported (pattern in a folder name): %1").arg(l)); continue; }
			for (const QString& n : QDir(srcDir).entryList(QStringList() << srcName, QDir::Files, QDir::Name)) found << srcDir + "/" + n;
		}
		else if (!src.contains('$') && QFileInfo(src).isFile()) found << src;
		if (found.isEmpty())
		{
			problem(QObject::tr("File not found: %1").arg(l));
			if (!isScript && !isText && !isMission && !p.pkgSpkLines.contains(l)) p.pkgSpkLines << l;
			continue;
		}
		const QString pkgDir = !destDir.isEmpty() ? destDir : (pkgRel.contains('/') ? pkgRel.left(pkgRel.lastIndexOf('/')) : QString());
		for (const QString& file : found)
		{
			const QString name = QFileInfo(file).fileName();
			const bool isPck = key == "scriptpck" || key == "textpck" || name.endsWith(".pck", Qt::CaseInsensitive);
			const bool single = !(srcName.contains('*') || srcName.contains('?'));
			if (isScript) { record(scriptEntries, file, isPck, single); continue; }
			if (isMission)   // mission files are XML in the project (so they can be edited); the output format says whether the package gets them packed
			{
				const bool mp = key == "missionpck" || name.endsWith(".pck", Qt::CaseInsensitive);
				const QString dst = dir + "/director/" + QFileInfo(file).completeBaseName() + ".xml";
				if (QFile::exists(dst)) { if (single) { /* named on its own: its format wins */ } else continue; }
				if (!copyTextFile(file, dst, false)) { problem(QObject::tr("Could not copy %1").arg(QDir::toNativeSeparators(file))); continue; }
				p.setMissionFormat(dst, mp ? "pck" : "");
				++missions;
				continue;
			}
			if (ft && ft->name == "Readme")
			{
				QString sub = pkgDir.startsWith("PluginManager/Readme", Qt::CaseInsensitive) ? pkgDir.mid(20) : QString();
				while (sub.startsWith('/')) sub.remove(0, 1);
				const QString dst = p.readmeDir() + "/" + (sub.isEmpty() ? QString() : sub + "/") + name;
				QDir().mkpath(QFileInfo(dst).absolutePath());
				if (QFile::exists(dst) || QFile::copy(file, dst)) ++readmes; else problem(QObject::tr("Could not copy the readme %1").arg(name));
				continue;
			}
			// everything else goes below Extra/, in the folder it has in the package
			const QString typeDir = isText ? QStringLiteral("t") : cleanRel(ft->dest);
			const QString sub = !pkgDir.isEmpty() ? pkgDir : typeDir;
			const QString dst = dir + "/Extra/" + (sub.isEmpty() ? QString() : sub + "/") + name;
			QDir().mkpath(QFileInfo(dst).absolutePath());
			if (!QFile::exists(dst) && !QFile::copy(file, dst)) { problem(QObject::tr("Could not copy %1").arg(QDir::toNativeSeparators(file))); continue; }
			if (isText) { ++texts; record(textEntries, file, isPck, single); continue; }   // Studio builds the text file from the scripts: the original stays in Extra/ for reference
			PackageFile pf;
			pf.source = "Extra/" + (sub.isEmpty() ? QString() : sub + "/") + name;
			pf.spkType = ft->name + (keyPck ? QString("PCK") : QString());
			QString rest = pkgDir;
			bool underType = true;
			if (!typeDir.isEmpty() && (rest.compare(typeDir, Qt::CaseInsensitive) == 0 || rest.startsWith(typeDir + "/", Qt::CaseInsensitive))) rest = rest.mid(typeDir.size());
			else if (!typeDir.isEmpty()) underType = false;
			while (rest.startsWith('/')) rest.remove(0, 1);
			pf.dest = rest.isEmpty() ? QString() : rest + "/";
			if (!underType) pf.dest = "/" + pkgDir + "/";   // a folder outside the one of the file type
			p.pkgFiles << pf; ++extras;
		}
	}
	QStringList scriptFiles;
	for (const Found& f : scriptEntries) scriptFiles << f.file;
	log << QObject::tr("Readmes: %1, extra files: %2 (in Extra/), text files kept for reference: %3, scripts to decompile: %4").arg(readmes).arg(extras).arg(texts).arg(scriptFiles.size());
	if (missions > 0) log << QObject::tr("Mission files added to director/: %1").arg(missions);

	// the game text file: the project writes its texts to it in the same format (.xml or packed .pck); a file named on its own is taken first
	if (options)
	{
		// chosen in the import dialog: the text file of the given id in the primary language. A text of the package with that id and language is the
		// starting file (else the compiler creates it); the format is the one chosen, or the one of the file in the package.
		if (options->textOn)
		{
			static const QRegularExpression nameRe("^(\\d+)-L(\\d+)\\.(?:xml|pck)$", QRegularExpression::CaseInsensitiveOption);
			const Found* from = nullptr;
			for (const Found& f : textEntries)
			{
				const auto m = nameRe.match(QFileInfo(f.file).fileName());
				if (m.hasMatch() && m.captured(1).toInt() == options->textId && m.captured(2).toInt() == options->language) { if (!from || f.single) from = &f; }
			}
			const bool pck = options->textFormat.isEmpty() ? (from && from->pck) : options->textFormat == "pck";
			const QString nm = QStringLiteral("%1-L%2.%3").arg(options->textId, 4, 10, QChar('0')).arg(options->language, 3, 10, QChar('0')).arg(pck ? "pck" : "xml");
			QDir().mkpath(dir + "/t");
			if (from && !QFile::exists(dir + "/t/" + nm)) copyTextFile(from->file, dir + "/t/" + nm, pck);
			p.textFile = "t/" + nm;
			p.textExport = true;
			log << QObject::tr("Text file: %1").arg(p.textFile) + (from ? QString() : QObject::tr(" (new: the package has no text with this id and language)"));
			if (from)   // the texts of the file are the project's texts (Texts tab): they are written to the text file on every compile
			{
				p.extraTexts = readTextEntries(from->file);
				log << QObject::tr("Texts added to the project: %1").arg(p.extraTexts.size());
			}
		}
		else { p.textExport = false; p.textFile.clear(); }
	}
	else if (!textEntries.isEmpty() && p.textFile.trimmed().isEmpty())
	{
		const Found* pick = &textEntries.first();
		for (const Found& f : textEntries) if (f.single) { pick = &f; break; }
		QString nm = QFileInfo(pick->file).completeBaseName() + (pick->pck ? ".pck" : ".xml");
		QDir().mkpath(dir + "/t");
		if (!QFile::exists(dir + "/t/" + nm)) copyTextFile(pick->file, dir + "/t/" + nm, pick->pck);
		p.textFile = "t/" + nm;
		p.textExport = true;
		log << QObject::tr("Text file: %1").arg(p.textFile);
	}
	// every other text file of the package is added to the project's t folder, in the format it had (.pck for TextPck / a .pck file)
	{
		int added = 0;
		for (const Found& f : textEntries)
		{
			const QString nm = QFileInfo(f.file).completeBaseName() + (f.pck ? ".pck" : ".xml");
			const QString dst = dir + "/t/" + nm;
			if (QFile::exists(dst)) continue;
			if (copyTextFile(f.file, dst, f.pck)) ++added; else log << QObject::tr("Could not copy %1").arg(QFileInfo(f.file).fileName());
		}
		if (added > 0) log << QObject::tr("Text files added to t/: %1").arg(added);
	}

	// the project file
	QString base = p.name.trimmed();
	base.replace(QRegularExpression("[^\\p{L}\\p{N} ._-]"), "_");
	const QString projFile = dir + "/" + base + ".xsproj";
	if (QFileInfo::exists(projFile)) return fail(QObject::tr("%1 already exists in the project folder.").arg(QDir::toNativeSeparators(projFile)));
	{
		// the stored paths were made relative to the folder, which does not change by the new file name
		p.file = projFile;
	}

	// decompile the scripts into src/
	if (!scriptFiles.isEmpty())
	{
		if (dataFile.trimmed().isEmpty()) problem(QObject::tr("No game data file was given: the scripts were not decompiled."));
		else
		{
			bridge::DecompileRequest req;
			req.dataFile = QFileInfo(dataFile).absoluteFilePath().toStdWString();
			req.outDir = (dir + "/src").toStdWString();
			req.useNamespace = useNamespace;
			QSet<QString> used;
			for (const QString& s : scriptFiles)
			{
				const QString out = QFileInfo(s).completeBaseName().toLower();
				if (used.contains(out)) { problem(QObject::tr("Skipped %1: another script has the same name").arg(QFileInfo(s).fileName())); continue; }
				used.insert(out);
				req.files.push_back(QDir::fromNativeSeparators(s).toStdWString());
			}
			int ok = 0, bad = 0;
			const int total = static_cast<int>(req.files.size());
			if (progress) progress(-1, total, QObject::tr("Loading the game data..."));
			QApplication::setOverrideCursor(Qt::WaitCursor);
			const int rc = bridge::runDecompile(req, [](const std::wstring&) {}, [&](int idx, int, const std::wstring& file, bool done, const bridge::DecompileFileResult& r) {
				const QString nm = QFileInfo(QString::fromStdWString(file)).fileName();
				if (!done) { if (progress) progress(idx, total, nm); QCoreApplication::processEvents(); return; }
				if (r.ok)
				{
					++ok;
					// the script keeps the format it had in the package
					const QString base = QFileInfo(QString::fromStdWString(file)).completeBaseName();
					for (const Found& f : scriptEntries)
						if (QFileInfo(f.file).completeBaseName() == base) { if (f.pck) p.setScriptFormat(dir + "/src/" + base + ".xs", "pck"); break; }
				}
				else { ++bad; problem(QObject::tr("Could not decompile %1: %2").arg(nm, QString::fromStdWString(r.message).replace('\n', "  "))); }
				if (progress) progress(idx + 1, total, nm);
			});
			QApplication::restoreOverrideCursor();
			if (rc >= 0 && ok > 0 && p.scriptFormats.size() == scriptEntries.size()) { p.scriptFormats.clear(); p.compileFormat = "pck"; }   // every script is packed: make it the project default
			if (rc < 0) problem(QObject::tr("The data file could not be loaded: the scripts were not decompiled."));
			else log << QObject::tr("Decompiled %1 script(s) into src/, %2 failed").arg(ok).arg(bad);
		}
	}
	if (!p.save(&err)) return fail(QObject::tr("Could not create the project: %1").arg(err));
	if (logOut) *logOut = log;
	return projFile;
}

Result createZip(const Project& p)
{
	Result r;
	QStringList scripts; QString text;
	QList<Staged> extra;
	if (!stage(p, r, scripts, text, extra)) return r;
	QList<QPair<QString, QString>> files;
	for (const QString& s : scripts) files.append({ "scripts/" + s, stageDir(p) + "/scripts/" + s });
	if (!text.isEmpty()) files.append({ "t/" + text, stageDir(p) + "/t/" + text });
	for (const Staged& x : extra)
	{
		if (x.target == 2) continue;   // SPK script only
		files.append({ x.rel, stageDir(p) + "/" + x.rel });
		if (x.readme) r.readme = true; else ++r.extras;
	}
	r.output = packageDir(p) + "/" + baseName(p) + ".zip";
	if (!writeZip(r.output, files, &r.error)) return r;
	r.scripts = scripts.size(); r.text = !text.isEmpty(); r.ok = true;
	return r;
}

Result createAppend(const Project& p, const QString& spk)
{
	Result r;
	QStringList scripts; QString text;
	QList<Staged> extra;
	if (!stage(p, r, scripts, text, extra)) return r;
	const QString st = stageDir(p);
	auto add = [&](const QString& type, const QString& file) { r.commands.append({ "-append", spk, type, QDir::toNativeSeparators(file) }); };
	for (const QString& s : scripts) add("Script", st + "/scripts/" + s);
	if (!text.isEmpty()) add("Text", st + "/t/" + text);
	for (const Staged& x : extra)
	{
		if (x.target == 1 || x.spkType.isEmpty()) continue;   // zip only / copy only
		add(x.spkType, st + "/" + x.rel);
		if (x.readme) r.readme = true; else ++r.extras;
	}
	// the package information (spktool -set can change these)
	auto set = [&](const QString& setting, const QString& value) { if (!value.trimmed().isEmpty()) r.commands.append({ "-set", spk, setting, value.trimmed() }); };
	set("Name", p.name.isEmpty() ? QFileInfo(p.file).completeBaseName() : p.name);
	set("Author", p.author);
	set("Version", p.version);
	set("Date", QDate::currentDate().toString("dd/MM/yyyy"));
	set("Description", QString(p.description).replace(QRegularExpression("\\s*[\\r\\n]+\\s*"), " "));
	set("WebSite", p.website);
	set("WebAddress", p.pkgWebAddress);
	set("Email", p.pkgEmail);
	r.output = spk;
	r.scripts = scripts.size(); r.text = !text.isEmpty(); r.ok = true;
	return r;
}

Result createSpkScript(const Project& p)
{
	Result r;
	QStringList scripts; QString text;
	QList<Staged> extra;
	if (!stage(p, r, scripts, text, extra)) return r;
	const QString game = p.pkgGame.trimmed().isEmpty() ? QStringLiteral("X3FL") : p.pkgGame.trimmed();
	const QString gameId = game.section(' ', 0, 0);
	const QString pre = "GAME " + gameId + " $STAGEDIR/";
	QStringList l;
	l << "#" << "# Packager Script" << "# -- Generated by XScript Studio --" << "#" << ""
	  << "# $STAGEDIR: the compiled files are copied to the \"stage\" folder next to this script, laid out like the game folder"
	  << "Variable: $STAGEDIR $PATH/stage" << "Variable: $PROJECTDIR " + QDir::fromNativeSeparators(p.folder()) << "Variable: $SAVEDIR $PATH";
	const QString gameDir = p.build.gameDir.trimmed();
	if (!gameDir.isEmpty()) l << "# $GAMEDIR: the game folder from the project settings (files can be taken from it directly)" << "Variable: $GAMEDIR " + QDir::fromNativeSeparators(p.abs(gameDir));
	else l << "# $GAMEDIR is not set: enter the game folder in the project's Data settings to use it";
	l << ""
	  << "FileType: Script" << ""
	  << "Name: " + (p.name.isEmpty() ? QFileInfo(p.file).completeBaseName() : p.name)
	  << "Author: " + p.author
	  << "Date: " + QDate::currentDate().toString("dd/MM/yyyy")
	  << "Version: " + p.version
	  << "Game: " + game
	  << "Description: " + QString(p.description).replace(QRegularExpression("\\s*[\\r\\n]+\\s*"), " ").trimmed();
	if (!p.pkgForumLink.trimmed().isEmpty()) l << "ForumLink: " + p.pkgForumLink.trimmed();
	if (!p.website.trimmed().isEmpty()) l << "WebSite: " + p.website.trimmed();
	if (!p.pkgWebAddress.trimmed().isEmpty()) l << "WebAddress: " + p.pkgWebAddress.trimmed();
	if (!p.pkgEmail.trimmed().isEmpty()) l << "Email: " + p.pkgEmail.trimmed();
	for (const QString& d : p.pkgDepends) if (!d.trimmed().isEmpty()) l << "Depend: " + d.trimmed();
	if (!p.pkgPluginType.trimmed().isEmpty()) l << "PluginType: " + p.pkgPluginType.trimmed();
	if (!p.pkgScriptType.trimmed().isEmpty()) l << "ScriptType: " + p.pkgScriptType.trimmed();
	l << "" << "# Files";
	if (!text.isEmpty())
	{
		QString pat = text;
		pat.replace(QRegularExpression("-L\\d+"), "-L*");
		// the text file is added as it is: packing it into a .pck is the compiler's job (project settings)
		l << ("Text: " + pre + "t/" + pat);
	}
	for (const QString& s : scripts) l << "Script: " + pre + "scripts/" + s;
	QStringList spkExtra;
	const Config cfgW = loadConfig();
	for (const Staged& x : extra)
	{
		if (x.target == 1) continue;   // zip only
		if (x.readme) r.readme = true; else ++r.extras;
		if (x.spkType.isEmpty()) continue;
		// a source inside the game or project folder is taken from there through the variable, so moving either only changes the variable at the top
		QString line = x.spkType + ": " + (x.spkPath.isEmpty() ? pre + x.rel : "GAME " + gameId + " " + x.spkPath);
		// a folder other than the one of the file type is written as "path|folder" (relative to the game folder)
		const int slash = x.rel.lastIndexOf('/');
		const QString relDir = slash > 0 ? x.rel.left(slash) : QString();
		QString typeDir;
		if (const FileType* ft = findFileType(cfgW, x.spkType)) typeDir = cleanRel(ft->dest);
		const bool soundDir = x.spkType.compare("Sound", Qt::CaseInsensitive) == 0 && relDir.compare("soundtrack", Qt::CaseInsensitive) == 0;
		if (!relDir.isEmpty() && !soundDir && relDir.compare(typeDir, Qt::CaseInsensitive) != 0) line += "|" + relDir;
		spkExtra << line;
	}
	if (!spkExtra.isEmpty()) l << "" << "# Extra files" << spkExtra;
	QStringList custom;
	for (const QString& s : p.pkgSpkLines) if (!s.trimmed().isEmpty()) custom << s.trimmed();
	if (!custom.isEmpty()) l << "" << "# Extra lines (Package tab)" << custom;
	if (!p.pkgWebAddress.trimmed().isEmpty()) l << "" << "# Writes the update information file (for the auto updater) next to the package" << "UpdateFile: $SAVEDIR";
	l << "" << "# Saving" << "AutoSave: $SAVEDIR/$AUTOSAVE";
	if (p.pkgExportZip) l << "ExportZip: " + gameId + " $SAVEDIR/$AUTOSAVE";
	l << "";
	r.output = packageDir(p) + "/" + baseName(p) + ".sps";
	QSaveFile sf(r.output);
	if (!sf.open(QIODevice::WriteOnly | QIODevice::Text) || sf.write(l.join("\r\n").toUtf8()) < 0 || !sf.commit())
	{ r.error = QObject::tr("Could not write %1").arg(r.output); return r; }
	r.scripts = scripts.size(); r.text = !text.isEmpty(); r.ok = true;
	return r;
}
}
