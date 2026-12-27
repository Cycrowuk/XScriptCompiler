#include "Packager.h"

#include <QCoreApplication>
#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSaveFile>
#include <QDateTime>
#include <QtEndian>

namespace packager
{
namespace
{
	QString packageDir(const Project& p) { return p.abs(p.pkgDir.trimmed().isEmpty() ? QStringLiteral("package") : p.pkgDir.trimmed()); }

	QString safeName(QString s)
	{
		s.replace(QRegularExpression("[^A-Za-z0-9 ._-]"), "");
		s = s.trimmed();
		return s.isEmpty() ? QStringLiteral("package") : s;
	}

	// copies the compiled scripts and the text file into <stage>/scripts and <stage>/t
	bool stage(const Project& p, Result& r, QStringList& scriptFiles, QString& textName)
	{
		const QString st = stageDir(p);
		QDir(st + "/scripts").removeRecursively();
		QDir(st + "/t").removeRecursively();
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

Config loadConfig()
{
	Config c;
	c.games = { { "X2", "X2: The Threat", { "1.5" } }, { "X3", "X3: Reunion", { "2.5" } }, { "X3TC", "X3: Terran Conflict", { "3.4" } },
	            { "X3AP", "X3: Albion Prelude", { "3.3" } }, { "X3FL", "X3: Farnham's Legacy", { "1.3" } } };
	c.pluginTypes = { "Mod", "Normal", "Stable", "Experimental", "Cheat" };
	c.scriptTypes = { "Normal", "Expansion Mod", "Library", "Patch Mod", "Custom Start", "Package Update" };
	const QStringList candidates = { userConfigPath(), QCoreApplication::applicationDirPath() + "/config/config.json" };
	for (const QString& path : candidates)
	{
		QFile f(path);
		if (!f.exists()) continue;
		if (!f.open(QIODevice::ReadOnly)) { c.error = QObject::tr("Could not read %1").arg(path); continue; }
		QJsonParseError pe;
		const QJsonDocument d = QJsonDocument::fromJson(f.readAll(), &pe);
		if (pe.error != QJsonParseError::NoError || !d.isObject()) { c.error = QObject::tr("%1: %2").arg(path, pe.errorString()); continue; }
		QJsonObject o = d.object();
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
		if (o.contains("pluginTypes")) c.pluginTypes = strings(o.value("pluginTypes"));
		if (o.contains("scriptTypes")) c.scriptTypes = strings(o.value("scriptTypes"));
		c.source = path;
		c.error.clear();
		break;
	}
	return c;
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
	root["_comment"] = "XScript Studio settings that can be edited outside the program. 'packager' holds the lists of the SPK package information; the drop-down boxes also accept other typed values. Use 'Reload lists' in the program to apply.";
	QJsonArray games;
	for (const Game& g : c.games)
	{
		QJsonObject go; go["id"] = g.id; go["name"] = g.name; go["versions"] = QJsonArray::fromStringList(g.versions);
		games.append(go);
	}
	o["games"] = games;
	o["pluginTypes"] = QJsonArray::fromStringList(c.pluginTypes);
	o["scriptTypes"] = QJsonArray::fromStringList(c.scriptTypes);
	root["packager"] = o;
	QDir().mkpath(QFileInfo(path).absolutePath());
	QSaveFile f(path);
	if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(root).toJson(QJsonDocument::Indented)) < 0 || !f.commit()) return QString();
	return path;
}

QString stageDir(const Project& p) { return packageDir(p) + "/stage"; }

QString baseName(const Project& p)
{
	QString n = safeName(p.name.isEmpty() ? QFileInfo(p.file).completeBaseName() : p.name);
	if (!p.version.trimmed().isEmpty()) n += "-" + safeName(p.version);
	return n;
}

Result createZip(const Project& p)
{
	Result r;
	QStringList scripts; QString text;
	if (!stage(p, r, scripts, text)) return r;
	QList<QPair<QString, QString>> files;
	for (const QString& s : scripts) files.append({ "scripts/" + s, stageDir(p) + "/scripts/" + s });
	if (!text.isEmpty()) files.append({ "t/" + text, stageDir(p) + "/t/" + text });
	r.output = packageDir(p) + "/" + baseName(p) + ".zip";
	if (!writeZip(r.output, files, &r.error)) return r;
	r.scripts = scripts.size(); r.text = !text.isEmpty(); r.ok = true;
	return r;
}

Result createSpkScript(const Project& p)
{
	Result r;
	QStringList scripts; QString text;
	if (!stage(p, r, scripts, text)) return r;
	const QString game = p.pkgGame.trimmed().isEmpty() ? QStringLiteral("X3FL") : p.pkgGame.trimmed();
	const QString gameId = game.section(' ', 0, 0);
	const QString pre = "GAME " + gameId + " $GAMEDIR/";
	QStringList l;
	l << "#" << "# Packager Script" << "# -- Generated by XScript Studio --" << "#" << ""
	  << "# The compiled files are copied to the \"stage\" folder next to this script, laid out like the game folder"
	  << "Variable: $GAMEDIR $PATH/stage" << "Variable: $SAVEDIR $PATH" << ""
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
		// an .xml text file is packed into a .pck by the packager, a .pck is added as it is
		l << ((text.endsWith(".pck", Qt::CaseInsensitive) ? "Text: " : "TextPCK: ") + pre + "t/" + pat);
	}
	for (const QString& s : scripts) l << "Script: " + pre + "scripts/" + s;
	l << "" << "# Saving" << "AutoSave: $SAVEDIR/$AUTOSAVE" << "";
	r.output = packageDir(p) + "/" + baseName(p) + ".sps";
	QSaveFile sf(r.output);
	if (!sf.open(QIODevice::WriteOnly | QIODevice::Text) || sf.write(l.join("\r\n").toUtf8()) < 0 || !sf.commit())
	{ r.error = QObject::tr("Could not write %1").arg(r.output); return r; }
	r.scripts = scripts.size(); r.text = !text.isEmpty(); r.ok = true;
	return r;
}
}
