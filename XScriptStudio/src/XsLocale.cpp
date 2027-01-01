#include "XsLocale.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>
#include <QSettings>
#include <QTranslator>
#include <algorithm>

namespace xslocale
{
namespace
{
	class JsonTranslator : public QTranslator
	{
	public:
		QHash<QString, QString> texts;
		QString translate(const char* context, const char* sourceText, const char* disambiguation, int n) const override
		{
			Q_UNUSED(disambiguation); Q_UNUSED(n);
			if (!sourceText) return QString();
			const QString src = QString::fromUtf8(sourceText);
			if (context)
			{
				const auto c = texts.constFind(QString::fromUtf8(context) + "|" + src);
				if (c != texts.constEnd() && !c->isEmpty()) return *c;
			}
			const auto it = texts.constFind(src);
			return it != texts.constEnd() && !it->isEmpty() ? *it : QString();   // empty = not translated: the English text is used
		}
		bool isEmpty() const override { return texts.isEmpty(); }
	};
	JsonTranslator* g_translator = nullptr;

	QJsonObject readFile(const QString& path)
	{
		QFile f(path);
		if (!f.open(QIODevice::ReadOnly)) return QJsonObject();
		return QJsonDocument::fromJson(f.readAll()).object();
	}
}

QString folder() { return QCoreApplication::applicationDirPath() + "/locale"; }

QList<Lang> available()
{
	QList<Lang> r;
	const QDir d(folder());
	for (const QFileInfo& fi : d.entryInfoList({ "*.json" }, QDir::Files, QDir::Name))
	{
		Lang l;
		l.code = fi.completeBaseName();
		l.path = fi.absoluteFilePath();
		l.name = readFile(l.path).value("language").toString(l.code);
		const QString png = d.filePath(l.code + ".png");
		if (QFileInfo::exists(png)) l.flag = QIcon(png);
		r << l;
	}
	const bool hasEn = std::any_of(r.begin(), r.end(), [](const Lang& l) { return l.code == "en"; });
	if (!hasEn)
	{
		Lang l; l.code = "en"; l.name = "English";
		const QString png = d.filePath("en.png");
		if (QFileInfo::exists(png)) l.flag = QIcon(png);
		r << l;
	}
	std::sort(r.begin(), r.end(), [](const Lang& a, const Lang& b) { return a.name.compare(b.name, Qt::CaseInsensitive) < 0; });
	return r;
}

QString current() { return QSettings().value("ui/language", "en").toString(); }
void choose(const QString& code) { QSettings().setValue("ui/language", code); }

QString filePath(const QString& code)
{
	const QString p = folder() + "/" + code + ".json";
	return QFileInfo::exists(p) ? p : QString();
}

QString importFile(const QString& src, QString* error)
{
	const QFileInfo fi(src);
	if (readFile(src).isEmpty()) { if (error) *error = QObject::tr("This is not a language file (json)."); return QString(); }
	QDir().mkpath(folder());
	const QString dst = folder() + "/" + fi.completeBaseName() + ".json";
	if (QFileInfo(dst) != fi)
	{
		QFile::remove(dst);
		if (!QFile::copy(src, dst)) { if (error) *error = QObject::tr("Could not copy the file into %1 (no write access?).").arg(QDir::toNativeSeparators(folder())); return QString(); }
	}
	const QString png = fi.absolutePath() + "/" + fi.completeBaseName() + ".png";
	const QString pdst = folder() + "/" + fi.completeBaseName() + ".png";
	if (QFileInfo::exists(png) && QFileInfo(png) != QFileInfo(pdst)) { QFile::remove(pdst); QFile::copy(png, pdst); }
	return fi.completeBaseName();
}

void install()
{
	const QString p = filePath(current());
	if (p.isEmpty() || current() == "en") return;   // English is what the program's texts are written in
	const QJsonObject o = readFile(p).value("studio").toObject();
	auto* t = new JsonTranslator;
	for (auto it = o.begin(); it != o.end(); ++it) { const QString v = it.value().toString(); if (!v.isEmpty()) t->texts.insert(it.key(), v); }
	if (t->texts.isEmpty()) { delete t; return; }
	g_translator = t;
	QCoreApplication::installTranslator(t);
}
}
