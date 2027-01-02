#include "Translator.h"
#include "Packager.h"
#include "SettingsDialog.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUrlQuery>

namespace translator
{
namespace
{
	const QRegularExpression& paramRe()
	{
		static const QRegularExpression re("%(?:\\d+\\$)?[-+ 0#]*\\d*(?:\\.\\d+)?[hlL]*[sdiufxXcgeEo]");
		return re;
	}

	QString unescapeEntities(QString s)
	{
		s.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&#39;", "'").replace("&apos;", "'").replace("&amp;", "&");
		return s;
	}

	// machine translation services: the text goes as xml / html, the parameters are marked so that they are not translated
	QString protectMt(const QString& text, bool deepl)
	{
		QString t = text;
		t.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;");
		return t.replace(paramRe(), deepl ? QStringLiteral("<x>\\0</x>") : QStringLiteral("<span translate=\"no\">\\0</span>"));
	}
	QString restoreMt(const QString& text)
	{
		static const QRegularExpression tags("<(?:x|span)[^>]*>(.*?)</(?:x|span)>", QRegularExpression::DotMatchesEverythingOption);
		QString t = text;
		t.replace(tags, "\\1");
		return unescapeEntities(t);
	}

	QString val(const QString& id, const QString& key) { return appsettings::translatorValue(id, key); }

	struct Provider { QString id; };
}

struct Job
{
	QNetworkAccessManager* nam = nullptr;
	QNetworkReply* reply = nullptr;
	bool cancelled = false, done = false;
	QString provider;
	int from = 0, to = 0;
	QStringList texts, out;
	int pos = 0, batch = 40;
	std::function<void(int, int)> progress;
	std::function<void(bool, const QString&, const QStringList&)> finished;
};

QString languageCode(int id)
{
	for (const auto& l : packager::loadConfig().languages) if (l.id == id && !l.code.isEmpty()) return l.code;
	static const QMap<int, QString> m = { { 44, "en" }, { 1, "en" }, { 49, "de" }, { 33, "fr" }, { 34, "es" }, { 39, "it" }, { 7, "ru" }, { 48, "pl" }, { 42, "cs" },
		{ 81, "ja" }, { 86, "zh" }, { 31, "nl" }, { 46, "sv" }, { 351, "pt" }, { 55, "pt" }, { 82, "ko" }, { 90, "tr" } };
	return m.value(id);
}

QString providerName()
{
	const QString id = appsettings::translatorProvider();
	for (const auto& t : packager::loadConfig().translators) if (t.id == id) return t.name;
	return QString();
}

QString configured()
{
	const QString id = appsettings::translatorProvider();
	if (id.isEmpty()) return QObject::tr("No translation service is chosen (Settings > Translation).");
	for (const auto& t : packager::loadConfig().translators)
	{
		if (t.id != id) continue;
		if (id != "claude" && id != "openai" && id != "deepl" && id != "google" && id != "libretranslate") return QObject::tr("The service \"%1\" is not supported by this version.").arg(t.name);
		for (const auto& s : t.settings)
			if (s.required && val(id, s.id).trimmed().isEmpty()) return QObject::tr("%1: the setting \"%2\" is not filled in (Settings > Translation).").arg(t.name, s.label);
		return QString();
	}
	return QObject::tr("The chosen translation service is not in config.json.");
}

namespace
{
	void finish(const JobPtr& j, bool ok, const QString& err)
	{
		if (j->done) return;
		j->done = true;
		if (j->reply) { j->reply->deleteLater(); j->reply = nullptr; }
		if (j->finished) j->finished(ok, err, ok ? j->out : QStringList());
	}

	void sendBatch(const JobPtr& j);

	// the request of one batch
	bool buildRequest(const JobPtr& j, const QStringList& batch, QNetworkRequest& req, QByteArray& body, QString* err)
	{
		const QString p = j->provider;
		const QString from = languageCode(j->from), to = languageCode(j->to);
		const QString fromName = packager::languageName(j->from).isEmpty() ? from : packager::languageName(j->from);
		const QString toName = packager::languageName(j->to).isEmpty() ? to : packager::languageName(j->to);
		if (from.isEmpty() || to.isEmpty()) { *err = QObject::tr("The language code of %1 is not known: add a \"code\" to the language in config.json.").arg(from.isEmpty() ? packager::languageLabel(j->from) : packager::languageLabel(j->to)); return false; }
		req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
		QJsonObject o;
		if (p == "claude" || p == "openai")
		{
			QString prompt = val(p, "prompt");
			prompt.replace("{from}", fromName).replace("{to}", toName);
			prompt += QStringLiteral("\n\nThe user message is a JSON array of objects {\"id\": number, \"text\": string}. Answer with ONLY a JSON array of objects {\"id\": number, \"text\": string} with the translated texts, the same ids and the same order, and nothing else (no code block, no comments).");
			QJsonArray arr;
			for (int i = 0; i < batch.size(); ++i) { QJsonObject t; t["id"] = i; t["text"] = batch[i]; arr.append(t); }
			const QString user = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
			const double temp = val(p, "temperature").toDouble();
			if (p == "claude")
			{
				req.setUrl(QUrl("https://api.anthropic.com/v1/messages"));
				req.setRawHeader("x-api-key", val(p, "apiKey").toUtf8());
				req.setRawHeader("anthropic-version", "2023-06-01");
				o["model"] = val(p, "model"); o["max_tokens"] = 8192; o["temperature"] = temp; o["system"] = prompt;
				QJsonArray msgs; QJsonObject m; m["role"] = "user"; m["content"] = user; msgs.append(m); o["messages"] = msgs;
			}
			else
			{
				QString base = val(p, "baseUrl").trimmed(); while (base.endsWith('/')) base.chop(1);
				req.setUrl(QUrl(base + "/chat/completions"));
				if (!val(p, "apiKey").isEmpty()) req.setRawHeader("Authorization", ("Bearer " + val(p, "apiKey")).toUtf8());
				o["model"] = val(p, "model"); o["temperature"] = temp;
				QJsonArray msgs; QJsonObject s, m; s["role"] = "system"; s["content"] = prompt; m["role"] = "user"; m["content"] = user; msgs.append(s); msgs.append(m); o["messages"] = msgs;
			}
		}
		else if (p == "deepl")
		{
			req.setUrl(QUrl(val(p, "plan") == "Pro" ? "https://api.deepl.com/v2/translate" : "https://api-free.deepl.com/v2/translate"));
			req.setRawHeader("Authorization", ("DeepL-Auth-Key " + val(p, "apiKey")).toUtf8());
			QJsonArray arr; for (const QString& t : batch) arr.append(protectMt(t, true));
			o["text"] = arr; o["source_lang"] = from.toUpper(); o["target_lang"] = to.toUpper();
			o["tag_handling"] = "xml"; o["ignore_tags"] = QJsonArray{ "x" };
			if (const QString f = val(p, "formality"); !f.isEmpty() && f != "default") o["formality"] = f;
			if (const QString g = val(p, "glossary").trimmed(); !g.isEmpty()) o["glossary_id"] = g;
		}
		else if (p == "google")
		{
			QUrl u("https://translation.googleapis.com/language/translate/v2");
			QUrlQuery q; q.addQueryItem("key", val(p, "apiKey")); u.setQuery(q);
			req.setUrl(u);
			QJsonArray arr; for (const QString& t : batch) arr.append(protectMt(t, false));
			o["q"] = arr; o["source"] = from; o["target"] = to; o["format"] = "html";
			if (const QString m = val(p, "model"); !m.isEmpty()) o["model"] = m;
		}
		else if (p == "libretranslate")
		{
			QString base = val(p, "url").trimmed(); while (base.endsWith('/')) base.chop(1);
			req.setUrl(QUrl(base + "/translate"));
			QJsonArray arr; for (const QString& t : batch) arr.append(protectMt(t, false));
			o["q"] = arr; o["source"] = from; o["target"] = to; o["format"] = "html";
			if (!val(p, "apiKey").isEmpty()) o["api_key"] = val(p, "apiKey");
		}
		else { *err = QObject::tr("Unknown service %1").arg(p); return false; }
		body = QJsonDocument(o).toJson(QJsonDocument::Compact);
		return true;
	}

	bool parseResponse(const JobPtr& j, const QByteArray& data, int n, QStringList& out, QString* err)
	{
		const QString p = j->provider;
		const QJsonObject root = QJsonDocument::fromJson(data).object();
		if (p == "claude" || p == "openai")
		{
			QString text;
			if (p == "claude") { for (const QJsonValue& c : root.value("content").toArray()) text += c.toObject().value("text").toString(); }
			else text = root.value("choices").toArray().first().toObject().value("message").toObject().value("content").toString();
			const int a = text.indexOf('['), b = text.lastIndexOf(']');
			if (a < 0 || b < a) { *err = QObject::tr("The answer is not a list of texts: %1").arg(text.left(200)); return false; }
			const QJsonArray arr = QJsonDocument::fromJson(text.mid(a, b - a + 1).toUtf8()).array();
			QStringList r; r.reserve(n);
			for (int i = 0; i < n; ++i) r << QString();
			int got = 0;
			for (const QJsonValue& v : arr) { const QJsonObject t = v.toObject(); const int id = t.value("id").toInt(-1); if (id >= 0 && id < n) { r[id] = t.value("text").toString(); ++got; } }
			if (got != n) { *err = QObject::tr("The answer has %1 of the %2 texts.").arg(got).arg(n); return false; }
			out = r;
			return true;
		}
		QStringList r;
		if (p == "deepl") for (const QJsonValue& v : root.value("translations").toArray()) r << restoreMt(v.toObject().value("text").toString());
		else if (p == "google") for (const QJsonValue& v : root.value("data").toObject().value("translations").toArray()) r << restoreMt(v.toObject().value("translatedText").toString());
		else
		{
			const QJsonValue tv = root.value("translatedText");
			if (tv.isArray()) for (const QJsonValue& v : tv.toArray()) r << restoreMt(v.toString());
			else if (tv.isString()) r << restoreMt(tv.toString());
		}
		if (r.size() != n) { *err = QObject::tr("The answer has %1 of the %2 texts.").arg(r.size()).arg(n); return false; }
		out = r;
		return true;
	}

	void sendBatch(const JobPtr& j)
	{
		if (j->cancelled) { finish(j, false, QObject::tr("Cancelled")); return; }
		if (j->pos >= j->texts.size()) { finish(j, true, QString()); return; }
		const QStringList batch = j->texts.mid(j->pos, j->batch);
		QNetworkRequest req; QByteArray body; QString err;
		if (!buildRequest(j, batch, req, body, &err)) { finish(j, false, err); return; }
		req.setTransferTimeout(120000);
		QNetworkReply* rp = j->nam->post(req, body);
		j->reply = rp;
		QObject::connect(rp, &QNetworkReply::finished, j->nam, [j, rp, n = int(batch.size())] {
			if (j->done) { rp->deleteLater(); return; }
			j->reply = nullptr;
			const QByteArray data = rp->readAll();
			const int http = rp->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
			const bool netErr = rp->error() != QNetworkReply::NoError;
			const QString netText = rp->errorString();
			rp->deleteLater();
			if (j->cancelled) { finish(j, false, QObject::tr("Cancelled")); return; }
			if (netErr || http >= 400)
			{
				QString detail = QString::fromUtf8(data).simplified().left(300);
				finish(j, false, http >= 400 ? QObject::tr("The service answered with error %1: %2").arg(http).arg(detail.isEmpty() ? netText : detail) : netText);
				return;
			}
			QStringList part; QString perr;
			if (!parseResponse(j, data, n, part, &perr)) { finish(j, false, perr); return; }
			j->out << part;
			j->pos += n;
			if (j->progress) j->progress(j->pos, j->texts.size());
			sendBatch(j);
		});
	}
}

JobPtr start(QObject* parent, int fromLanguage, int toLanguage, const QStringList& texts,
	std::function<void(int, int)> progress, std::function<void(bool, const QString&, const QStringList&)> finished)
{
	auto j = std::make_shared<Job>();
	j->nam = new QNetworkAccessManager(parent);
	j->provider = appsettings::translatorProvider();
	j->from = fromLanguage; j->to = toLanguage; j->texts = texts; j->progress = progress; j->finished = finished;
	int b = val(j->provider, "batch").toInt();
	if (b <= 0) b = 40;
	if (j->provider == "deepl") b = qMin(b, 50);
	if (j->provider == "google") b = qMin(b, 100);
	j->batch = b;
	if (progress) progress(0, texts.size());
	sendBatch(j);
	return j;
}

void detach(const JobPtr& job)
{
	if (!job) return;
	job->progress = nullptr; job->finished = nullptr;
	cancel(job);
}

void cancel(const JobPtr& job)
{
	if (!job || job->done) return;
	job->cancelled = true;
	if (job->reply) job->reply->abort();
}
}
