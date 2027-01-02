#include "LocalisationCheck.h"
#include "LibBridge.h"
#include "Packager.h"
#include "TextFileEditor.h"
#include "Translator.h"
#include "SettingsDialog.h"
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMap>
#include <QMessageBox>
#include <QEventLoop>
#include <QProgressBar>
#include <QProgressDialog>
#include <QPointer>
#include <QPushButton>
#include <QThread>
#include <QSharedPointer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <algorithm>

namespace localecheck
{
namespace
{
	struct Text { QString text; QString file; };
	using Key = QPair<int, int>;   // page, id
	using LangTexts = QMap<Key, Text>;

	// <language id="44"><page id="399620"><t id="5">text</t></page></language>; a .pck is unpacked first.
	// The language of a file without the language element comes from its name (0001-L044.xml).
	bool readFile(const QString& file, QMap<int, LangTexts>& out, QString* error)
	{
		std::wstring content;
		if (!bridge::readCompiledScript(QDir::toNativeSeparators(file).toStdWString(), content))
		{
			if (error) *error = QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(file));
			return false;
		}
		static const QRegularExpression langRe("-L(\\d+)\\.(?:xml|pck)$", QRegularExpression::CaseInsensitiveOption);
		const auto m = langRe.match(QFileInfo(file).fileName());
		int lang = m.hasMatch() ? m.captured(1).toInt() : 0, page = 0;
		QXmlStreamReader xr(QString::fromStdWString(content));
		while (!xr.atEnd())
		{
			xr.readNext();
			if (!xr.isStartElement()) continue;
			const QStringView n = xr.name();
			if (n == QLatin1String("language")) lang = xr.attributes().value("id").toInt();
			else if (n == QLatin1String("page")) page = xr.attributes().value("id").toInt();
			else if (n == QLatin1String("t"))
			{
				const int id = xr.attributes().value("id").toInt();
				out[lang][{ page, id }] = { xr.readElementText(QXmlStreamReader::IncludeChildElements), file };
			}
		}
		if (xr.hasError() && out.isEmpty())
		{
			if (error) *error = QObject::tr("%1 is not valid XML:\n%2").arg(QDir::toNativeSeparators(file), xr.errorString());
			return false;
		}
		return true;
	}

	QString hashOf(const QString& t) { return QString::fromLatin1(QCryptographicHash::hash(t.toUtf8(), QCryptographicHash::Md5).toHex().left(12)); }
	QString keyStr(const Key& k) { return QString::number(k.first) + ':' + QString::number(k.second); }

	QString shorten(const QString& s) { return s.size() > 400 ? s.left(400) + QStringLiteral("...") : s; }
}

QString baselinePath(const QString& projectFolder) { return QDir(projectFolder).filePath(".xsstudio/localisation.json"); }

QString kindName(Kind k)
{
	switch (k)
	{
	case Missing: return QObject::tr("Missing");
	case Deleted: return QObject::tr("Deleted");
	case Params: return QObject::tr("Parameters");
	case Outdated: return QObject::tr("Outdated");
	}
	return {};
}

QStringList parameters(const QString& text)
{
	// %s %d %i %u %f %x %c %g (flags, width, precision, %1$s positions); %% is a percent sign
	static const QRegularExpression re("%(?:\\d+\\$)?[-+ 0#]*\\d*(?:\\.\\d+)?[hlL]*([sdiufxXcgeEo%])");
	QStringList r;
	auto it = re.globalMatch(text);
	while (it.hasNext())
	{
		const QString c = it.next().captured(1);
		if (c != "%") r << "%" + c;
	}
	return r;
}

Result check(const QStringList& files, int primaryLanguage, const QString& baselineFile)
{
	Result res;
	res.primary = primaryLanguage;
	QMap<int, LangTexts> all;
	for (const QString& f : files) if (!readFile(f, all, &res.error)) return res;
	if (!all.contains(primaryLanguage) || all[primaryLanguage].isEmpty())
	{
		res.error = QObject::tr("The project has no text file for the primary language (%1).").arg(packager::languageLabel(primaryLanguage));
		return res;
	}
	const LangTexts& prim = all[primaryLanguage];
	res.primaryTexts = prim.size();

	// the texts of the last check
	QMap<QString, QMap<QString, QString>> base;   // language -> "page:id" -> hash
	if (QFile bf(baselineFile); bf.open(QIODevice::ReadOnly))
	{
		const QJsonObject langs = QJsonDocument::fromJson(bf.readAll()).object().value("languages").toObject();
		for (auto l = langs.begin(); l != langs.end(); ++l)
		{
			QMap<QString, QString> m;
			const QJsonObject o = l.value().toObject();
			for (auto t = o.begin(); t != o.end(); ++t) m[t.key()] = t.value().toString();
			base[l.key()] = m;
		}
		res.hasBaseline = !base.isEmpty();
	}
	const QMap<QString, QString> basePrim = base.value(QString::number(primaryLanguage));

	// the file a missing text goes to: the file of the language (any of them)
	for (auto li = all.begin(); li != all.end(); ++li)
	{
		const int lang = li.key();
		if (lang == primaryLanguage) continue;
		res.languages << lang;
		const LangTexts& tr = li.value();
		const QString langFile = tr.isEmpty() ? QString() : tr.begin().value().file;
		const QMap<QString, QString> baseLang = base.value(QString::number(lang));

		for (auto p = prim.begin(); p != prim.end(); ++p)
		{
			Item it; it.lang = lang; it.page = p.key().first; it.id = p.key().second; it.primaryText = p.value().text;
			auto t = tr.find(p.key());
			if (t == tr.end()) { it.kind = Missing; it.file = langFile; res.items << it; continue; }
			it.text = t.value().text; it.file = t.value().file;
			QStringList pp = parameters(p.value().text), tp = parameters(t.value().text);
			QStringList ps = pp, ts = tp; ps.sort(); ts.sort();
			if (ps != ts)
			{
				Item x = it; x.kind = Params;
				x.detail = QObject::tr("primary: %1 (%2) - translation: %3 (%4)").arg(pp.join(' ').isEmpty() ? QObject::tr("none") : pp.join(' ')).arg(pp.size())
					.arg(tp.join(' ').isEmpty() ? QObject::tr("none") : tp.join(' ')).arg(tp.size());
				res.items << x;
			}
			if (res.hasBaseline)
			{
				const QString k = keyStr(p.key());
				if (basePrim.contains(k) && baseLang.contains(k) && basePrim[k] != hashOf(p.value().text) && baseLang[k] == hashOf(t.value().text))
				{
					Item x = it; x.kind = Outdated;
					x.detail = QObject::tr("the primary text changed since the last check, the translation did not");
					res.items << x;
				}
			}
		}
		for (auto t = tr.begin(); t != tr.end(); ++t)
			if (!prim.contains(t.key()))
			{
				Item it; it.kind = Deleted; it.lang = lang; it.page = t.key().first; it.id = t.key().second; it.file = t.value().file; it.text = t.value().text;
				it.detail = QObject::tr("not in the primary language");
				res.items << it;
			}
	}
	std::stable_sort(res.items.begin(), res.items.end(), [](const Item& a, const Item& b) {
		if (a.lang != b.lang) return a.lang < b.lang;
		if (a.kind != b.kind) return a.kind < b.kind;
		return a.page != b.page ? a.page < b.page : a.id < b.id;
	});
	return res;
}

bool saveBaseline(const QStringList& files, const QString& baselineFile, QString* error)
{
	QMap<int, LangTexts> all;
	for (const QString& f : files) if (!readFile(f, all, error)) return false;
	QJsonObject langs;
	for (auto l = all.begin(); l != all.end(); ++l)
	{
		QJsonObject o;
		for (auto t = l.value().begin(); t != l.value().end(); ++t) o[keyStr(t.key())] = hashOf(t.value().text);
		langs[QString::number(l.key())] = o;
	}
	QJsonObject root; root["version"] = 1; root["date"] = QDateTime::currentDateTime().toString(Qt::ISODate); root["languages"] = langs;
	QDir().mkpath(QFileInfo(baselineFile).absolutePath());
	QSaveFile out(baselineFile);
	if (!out.open(QIODevice::WriteOnly) || out.write(QJsonDocument(root).toJson(QJsonDocument::Compact)) < 0 || !out.commit())
	{
		if (error) *error = QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(baselineFile));
		return false;
	}
	return true;
}

int languageOfFile(const QString& file)
{
	static const QRegularExpression re("-L(\\d+)\\.(?:xml|pck)$", QRegularExpression::CaseInsensitiveOption);
	const auto m = re.match(QFileInfo(file).fileName());
	return m.hasMatch() ? m.captured(1).toInt() : -1;
}

QString siblingLanguageFile(const QString& file, int language, bool mustExist)
{
	static const QRegularExpression re("-L\\d+(\\.(?:xml|pck))$", QRegularExpression::CaseInsensitiveOption);
	const QFileInfo fi(file);
	if (!re.match(fi.fileName()).hasMatch()) return QString();
	const QString num = QStringLiteral("%1").arg(language, 3, 10, QChar('0'));
	QString name = fi.fileName();
	name.replace(re, "-L" + num + "\\1");
	const QString same = fi.absoluteDir().filePath(name);
	if (!mustExist || QFileInfo::exists(same)) return same;
	for (const QString& ext : { QStringLiteral(".xml"), QStringLiteral(".pck") })
	{
		QString alt = name; alt.replace(QRegularExpression("\\.(xml|pck)$", QRegularExpression::CaseInsensitiveOption), ext);
		const QString p = fi.absoluteDir().filePath(alt);
		if (QFileInfo::exists(p)) return p;
	}
	return QString();
}

bool translateFile(QWidget* parent, const QString& primaryFile, const QString& targetFile, int toLanguage)
{
	const QString title = QObject::tr("Translate file");
	const QString notReady = translator::configured();
	if (!notReady.isEmpty())
	{
		if (QMessageBox::question(parent, title, notReady + "\n\n" + QObject::tr("Open the settings?")) == QMessageBox::Yes) appsettings::run(parent, "translation");
		return false;
	}
	QList<texteditor::TextChange> texts; int fromLang = 0; QString err;
	if (!texteditor::readTexts(primaryFile, &fromLang, texts, &err)) { QMessageBox::warning(parent, title, err); return false; }
	QStringList send; QList<int> at; qint64 chars = 0;
	for (int i = 0; i < texts.size(); ++i) if (!texts[i].text.trimmed().isEmpty()) { send << texts[i].text; at << i; chars += texts[i].text.size(); }
	if (send.isEmpty()) { QMessageBox::information(parent, title, QObject::tr("The file has no texts.")); return false; }
	const bool exists = QFileInfo::exists(targetFile);
	QString q = QObject::tr("Translate the %n text(s) of %1 (%2 characters) into %3 with %4?", "", send.size()).arg(QFileInfo(primaryFile).fileName()).arg(chars).arg(packager::languageLabel(toLanguage), translator::providerName());
	q += "\n\n" + (exists ? QObject::tr("%1 exists: ALL its texts are replaced by the translation.").arg(QDir::toNativeSeparators(targetFile)) : QObject::tr("The file %1 is created.").arg(QDir::toNativeSeparators(targetFile)));
	if (QMessageBox::question(parent, title, q) != QMessageBox::Yes) return false;

	QProgressDialog pd(QObject::tr("Translating into %1 ...").arg(packager::languageLabel(toLanguage)), QObject::tr("Cancel"), 0, int(send.size()), parent);
	pd.setWindowTitle(title); pd.setWindowModality(Qt::WindowModal); pd.setMinimumDuration(0); pd.setValue(0);
	QEventLoop loop;
	bool ok = false; QString error; QStringList out;
	auto job = translator::start(&pd, fromLang, toLanguage, send, [&](int d, int) { pd.setValue(d); },
		[&](bool o, const QString& e, const QStringList& r) { ok = o; error = e; out = r; loop.quit(); });
	QObject::connect(&pd, &QProgressDialog::canceled, [&] { translator::cancel(job); });
	loop.exec();
	pd.close();
	if (!ok) { if (error != QObject::tr("Cancelled")) QMessageBox::warning(parent, title, error); return false; }

	// a text whose parameters changed stays in the language of the primary text: a wrong parameter can crash the game
	int kept = 0;
	for (int k = 0; k < at.size(); ++k)
	{
		QStringList a = parameters(texts[at[k]].text), b = parameters(out[k]); a.sort(); b.sort();
		if (a == b) texts[at[k]].text = out[k]; else ++kept;
	}
	if (!texteditor::writeTexts(targetFile, toLanguage, texts, primaryFile, &err)) { QMessageBox::warning(parent, title, err); return false; }
	QMessageBox::information(parent, title, QObject::tr("%1 was written with %n text(s).", "", texts.size()).arg(QDir::toNativeSeparators(targetFile))
		+ (kept ? "\n\n" + QObject::tr("%n text(s) keep the text of the primary language because the translation changed their parameters (%s, %d ...); translate them by hand.", "", kept) : QString()));
	return true;
}

void showDialog(QWidget* parent, const QStringList& files, int primaryLanguage, const QString& baselineFile)
{
	auto* dlg = new QDialog(parent);
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setWindowTitle(QObject::tr("Check localisation"));
	dlg->resize(1100, 640);
	auto* lay = new QVBoxLayout(dlg);
	auto* summary = new QLabel; summary->setWordWrap(true);
	auto* fr = new QHBoxLayout;
	auto* kindBox = new QComboBox; auto* langBox = new QComboBox; kindBox->setMinimumWidth(170); langBox->setMinimumWidth(170);
	auto* search = new QLineEdit; search->setPlaceholderText(QObject::tr("Search the ids and texts")); search->setClearButtonEnabled(true);
	fr->addWidget(new QLabel(QObject::tr("Show:"))); fr->addWidget(kindBox); fr->addWidget(langBox); fr->addWidget(search, 1);
	auto* table = new QTableWidget(0, 8);
	table->setHorizontalHeaderLabels({ QObject::tr("Language"), QObject::tr("File"), QObject::tr("Problem"), QObject::tr("Page"), QObject::tr("ID"), QObject::tr("Details"), QObject::tr("Primary text"), QObject::tr("Text") });
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->verticalHeader()->setVisible(false);
	table->horizontalHeader()->setStretchLastSection(true);
	table->setSortingEnabled(false);
	table->setColumnWidth(0, 120); table->setColumnWidth(1, 130); table->setColumnWidth(2, 90); table->setColumnWidth(3, 70); table->setColumnWidth(4, 60); table->setColumnWidth(5, 230); table->setColumnWidth(6, 260);
	auto* btns = new QHBoxLayout;
	auto* bCheck = new QPushButton(QObject::tr("Check again"));
	auto* bBase = new QPushButton(QObject::tr("Save the texts as the baseline"));
	bBase->setToolTip(QObject::tr("Keeps the texts of all the languages. The next check lists the texts whose primary language text changed since then and the translation did not."));
	auto* bEdit = new QPushButton(QObject::tr("Edit file..."));
	auto* bCsv = new QPushButton(QObject::tr("Export list..."));
	auto* bTr = new QPushButton(QObject::tr("Translate..."));
	bTr->setToolTip(QObject::tr("Translates the selected Missing and Outdated texts (all of the list when none is selected) with the service of Settings > Translation. You see the translations before they are saved."));
	auto* bApply = new QPushButton(QObject::tr("Save translations")); bApply->setEnabled(false);
	bApply->setToolTip(QObject::tr("Writes the translated texts into the text files of their languages"));
	auto* bClose = new QPushButton(QObject::tr("Close"));
	btns->addWidget(bCheck); btns->addWidget(bBase); btns->addWidget(bEdit); btns->addWidget(bCsv); btns->addWidget(bTr); btns->addWidget(bApply); btns->addStretch(1); btns->addWidget(bClose);
	auto* busy = new QProgressBar; busy->setRange(0, 0); busy->setTextVisible(false); busy->setMaximumHeight(8); busy->hide();
	lay->addWidget(summary); lay->addWidget(busy); lay->addLayout(fr); lay->addWidget(table, 1); lay->addLayout(btns);

	auto* res = new Result;
	QObject::connect(dlg, &QObject::destroyed, [res] { delete res; });
	using Proposals = QMap<int, QPair<QString, bool>>;   // item -> translated text, parameters fine
	auto props = QSharedPointer<Proposals>::create();
	auto job = QSharedPointer<translator::JobPtr>::create();
	auto fill = [=] {
		const int kind = kindBox->currentData().toInt(), lang = langBox->currentData().toInt();
		const QString q = search->text().trimmed();
		table->setRowCount(0);
		for (int idx = 0; idx < res->items.size(); ++idx)
		{
			const Item& it = res->items[idx];
			if (kind >= 0 && it.kind != kind) continue;
			if (lang >= 0 && it.lang != lang) continue;
			if (!q.isEmpty() && !(QString::number(it.id) == q || it.primaryText.contains(q, Qt::CaseInsensitive) || it.text.contains(q, Qt::CaseInsensitive) || it.detail.contains(q, Qt::CaseInsensitive))) continue;
			const int r = table->rowCount();
			table->insertRow(r);
			const QStringList cells = { packager::languageLabel(it.lang), QFileInfo(it.file).fileName(), kindName(it.kind), QString::number(it.page), QString::number(it.id), it.detail, shorten(it.primaryText), shorten(it.text) };
			const auto pr = props->constFind(idx);
			for (int c = 0; c < cells.size(); ++c)
			{
				auto* item = new QTableWidgetItem(cells[c]);
				if (pr != props->constEnd())
				{
					if (c == 5) item->setText(pr->second ? QObject::tr("Translated - not saved yet") : QObject::tr("Translated - the parameters differ, it is not saved"));
					if (c == 7) { item->setText(shorten(pr->first)); item->setForeground(pr->second ? QColor("#1a5fb4") : QColor("#b3261e")); }
					if (c == 5) item->setForeground(pr->second ? QColor("#1a5fb4") : QColor("#b3261e"));
				}
				item->setToolTip(c >= 6 ? (c == 6 ? it.primaryText : (pr != props->constEnd() ? pr->first : it.text)) : QDir::toNativeSeparators(it.file));
				if (c == 0) { item->setData(Qt::UserRole, it.file); item->setData(Qt::UserRole + 1, idx); }
				if (c == 2) item->setForeground(it.kind == Params || it.kind == Missing ? QColor("#b3261e") : QColor("#a15c00"));
				table->setItem(r, c, item);
			}
		}
	};
	auto apply = [=] {
		const QSignalBlocker b1(kindBox), b2(langBox);
		const int k = kindBox->currentData().isValid() ? kindBox->currentData().toInt() : -1, l = langBox->currentData().isValid() ? langBox->currentData().toInt() : -1;
		kindBox->clear(); langBox->clear();
		kindBox->addItem(QObject::tr("All problems"), -1);
		int counts[4] = { 0, 0, 0, 0 };
		for (const Item& it : res->items) counts[it.kind]++;
		for (int i = 0; i < 4; ++i) kindBox->addItem(QObject::tr("%1 (%2)").arg(kindName(Kind(i))).arg(counts[i]), i);
		langBox->addItem(QObject::tr("All languages"), -1);
		for (int lg : res->languages) langBox->addItem(packager::languageLabel(lg), lg);
		if (int i = kindBox->findData(k); i >= 0) kindBox->setCurrentIndex(i);
		if (int i = langBox->findData(l); i >= 0) langBox->setCurrentIndex(i);
		if (!res->error.isEmpty()) summary->setText("<span style='color:#b3261e'>" + res->error.toHtmlEscaped() + "</span>");
		else
		{
			QString s = QObject::tr("Primary language: <b>%1</b> (%2 texts). Languages checked: %3. ").arg(packager::languageLabel(res->primary).toHtmlEscaped()).arg(res->primaryTexts).arg(res->languages.size());
			if (res->languages.isEmpty()) s += QObject::tr("The project has no other languages to compare with.");
			else s += res->items.isEmpty() ? QObject::tr("<b>No problems found.</b>") : QObject::tr("<b>%1 problem(s).</b>").arg(res->items.size());
			s += res->hasBaseline ? QObject::tr(" The changes are compared with the baseline of the last check.") : QObject::tr(" There is no baseline yet, so changes of the primary texts cannot be found; save one when the languages are up to date.");
			summary->setText(s);
		}
		fill();
	};
	// the check runs in a thread; the window shows a moving bar meanwhile
	auto running = QSharedPointer<bool>::create(false);
	auto run = [=] {
		if (*running) return;
		*running = true;
		props->clear(); bApply->setEnabled(false);
		busy->setRange(0, 0);
		busy->show();
		summary->setText(QObject::tr("Checking the text files..."));
		for (QWidget* w : { static_cast<QWidget*>(bCheck), static_cast<QWidget*>(bBase), static_cast<QWidget*>(bEdit), static_cast<QWidget*>(bCsv), static_cast<QWidget*>(bTr), static_cast<QWidget*>(kindBox), static_cast<QWidget*>(langBox), static_cast<QWidget*>(search) }) w->setEnabled(false);
		table->setRowCount(0);
		QPointer<QDialog> guard(dlg);
		QThread* th = QThread::create([=] {
			auto r = QSharedPointer<Result>::create(check(files, primaryLanguage, baselineFile));
			QMetaObject::invokeMethod(qApp, [=] {
				*running = false;
				if (!guard) return;
				*res = *r;
				busy->hide();
				for (QWidget* w : { static_cast<QWidget*>(bCheck), static_cast<QWidget*>(bBase), static_cast<QWidget*>(bEdit), static_cast<QWidget*>(bCsv), static_cast<QWidget*>(bTr), static_cast<QWidget*>(kindBox), static_cast<QWidget*>(langBox), static_cast<QWidget*>(search) }) w->setEnabled(true);
				apply();
			}, Qt::QueuedConnection);
		});
		QObject::connect(th, &QThread::finished, th, &QObject::deleteLater);
		th->start();
	};
	QObject::connect(kindBox, &QComboBox::currentIndexChanged, dlg, fill);
	QObject::connect(langBox, &QComboBox::currentIndexChanged, dlg, fill);
	QObject::connect(search, &QLineEdit::textChanged, dlg, fill);
	QObject::connect(bCheck, &QPushButton::clicked, dlg, run);
	QObject::connect(bClose, &QPushButton::clicked, dlg, &QDialog::close);
	QObject::connect(bBase, &QPushButton::clicked, dlg, [=] {
		QString err;
		if (saveBaseline(files, baselineFile, &err)) { res->hasBaseline = true; QMessageBox::information(dlg, QObject::tr("Check localisation"), QObject::tr("The texts were saved. The next check compares with them.")); run(); }
		else QMessageBox::warning(dlg, QObject::tr("Check localisation"), err);
	});
	auto editCurrent = [=] {
		const int r = table->currentRow();
		if (r < 0) return;
		const QString f = table->item(r, 0)->data(Qt::UserRole).toString();
		if (f.isEmpty()) return;
		if (texteditor::edit(dlg, f)) run();
	};
	QObject::connect(bEdit, &QPushButton::clicked, dlg, editCurrent);
	QObject::connect(table, &QTableWidget::cellDoubleClicked, dlg, editCurrent);
	QObject::connect(bCsv, &QPushButton::clicked, dlg, [=] {
		const QString path = QFileDialog::getSaveFileName(dlg, QObject::tr("Export list"), QDir(QFileInfo(baselineFile).absolutePath()).filePath("localisation.csv"), QObject::tr("CSV files (*.csv)"));
		if (path.isEmpty()) return;
		QSaveFile f(path);
		if (!f.open(QIODevice::WriteOnly)) return;
		auto q = [](QString s) { s.replace('"', "\"\""); s.replace('\n', ' '); return '"' + s + '"'; };
		QString out = "Language,File,Problem,Page,ID,Details,Primary text,Text\n";
		for (const Item& it : res->items)
			out += QStringList{ q(packager::languageLabel(it.lang)), q(QFileInfo(it.file).fileName()), q(kindName(it.kind)), QString::number(it.page), QString::number(it.id), q(it.detail), q(it.primaryText), q(it.text) }.join(',') + '\n';
		f.write("\xEF\xBB\xBF" + out.toUtf8());
		f.commit();
	});
	QObject::connect(dlg, &QObject::destroyed, [job] { if (*job) translator::detach(*job); });

	// ---- translate ----
	QObject::connect(bTr, &QPushButton::clicked, dlg, [=] {
		if (*job) { translator::cancel(*job); return; }   // the button is "Cancel" while a translation runs
		const QString notReady = translator::configured();
		if (!notReady.isEmpty())
		{
			if (QMessageBox::question(dlg, QObject::tr("Translate"), notReady + "\n\n" + QObject::tr("Open the settings?")) == QMessageBox::Yes) appsettings::run(dlg, "translation");
			return;
		}
		QList<int> idxs;
		auto take = [&](int row) {
			const int idx = table->item(row, 0)->data(Qt::UserRole + 1).toInt();
			const Item& it = res->items[idx];
			if ((it.kind == Missing || it.kind == Outdated) && !it.primaryText.trimmed().isEmpty() && !idxs.contains(idx)) idxs << idx;
		};
		const auto sel = table->selectionModel()->selectedRows();
		if (!sel.isEmpty()) for (const auto& m : sel) take(m.row());
		else for (int r = 0; r < table->rowCount(); ++r) take(r);
		if (idxs.isEmpty()) { QMessageBox::information(dlg, QObject::tr("Translate"), QObject::tr("There are no Missing or Outdated texts to translate in the list (or the selection).")); return; }
		auto queue = QSharedPointer<QList<QPair<int, QList<int>>>>::create();
		{
			QMap<int, QList<int>> by;
			for (int i : idxs) by[res->items[i].lang] << i;
			for (auto it = by.begin(); it != by.end(); ++it) queue->append({ it.key(), it.value() });
		}
		qint64 chars = 0; for (int i : idxs) chars += res->items[i].primaryText.size();
		if (QMessageBox::question(dlg, QObject::tr("Translate"), QObject::tr("Send %n text(s) (%1 characters) to %2 to translate them?\n\nThe translations are shown first; nothing is saved until you press Save translations.", "", idxs.size()).arg(chars).arg(translator::providerName())) != QMessageBox::Yes) return;
		const int total = idxs.size();
		auto doneCount = QSharedPointer<int>::create(0);
		auto failed = QSharedPointer<int>::create(0);
		auto next = QSharedPointer<std::function<void()>>::create();
		for (QWidget* w : { static_cast<QWidget*>(bCheck), static_cast<QWidget*>(bBase), static_cast<QWidget*>(bEdit), static_cast<QWidget*>(bCsv), static_cast<QWidget*>(bApply) }) w->setEnabled(false);
		bTr->setText(QObject::tr("Cancel translation"));
		busy->setRange(0, total); busy->setValue(0); busy->show();
		auto finishAll = [=](const QString& error) {
			*job = nullptr;
			busy->hide(); busy->setRange(0, 0);
			bTr->setText(QObject::tr("Translate..."));
			for (QWidget* w : { static_cast<QWidget*>(bCheck), static_cast<QWidget*>(bBase), static_cast<QWidget*>(bEdit), static_cast<QWidget*>(bCsv) }) w->setEnabled(true);
			int ok = 0; for (auto it = props->begin(); it != props->end(); ++it) if (it->second) ++ok;
			bApply->setEnabled(ok > 0);
			QString s = QObject::tr("%1 of %2 text(s) translated, %3 ready to save.").arg(props->size()).arg(total).arg(ok);
			if (*failed) s += QObject::tr(" %1 have different parameters and are not saved - correct them in the file.").arg(*failed);
			if (!error.isEmpty()) s += QObject::tr(" Stopped: %1").arg(error);
			summary->setText(s);
			fill();
			if (!error.isEmpty() && error != QObject::tr("Cancelled")) QMessageBox::warning(dlg, QObject::tr("Translate"), error);
		};
		*next = [=] {
			if (queue->isEmpty()) { finishAll(QString()); return; }
			const auto [lang, list] = queue->takeFirst();
			QStringList texts; for (int i : list) texts << res->items[i].primaryText;
			const int base = *doneCount;
			summary->setText(QObject::tr("Translating into %1 ...").arg(packager::languageLabel(lang)));
			*job = translator::start(dlg, res->primary, lang, texts,
				[=](int done, int) { busy->setValue(base + done); },
				[=](bool ok, const QString& error, const QStringList& out) {
					if (!ok) { finishAll(error); return; }
					for (int k = 0; k < list.size(); ++k)
					{
						QStringList a = parameters(res->items[list[k]].primaryText), b = parameters(out[k]); a.sort(); b.sort();
						const bool fine = a == b;
						(*props)[list[k]] = { out[k], fine };
						if (!fine) ++*failed;
					}
					*doneCount += list.size();
					fill();
					(*next)();
				});
		};
		(*next)();
	});
	QObject::connect(bApply, &QPushButton::clicked, dlg, [=] {
		QMap<QString, QList<texteditor::TextChange>> byFile;
		int n = 0;
		for (auto it = props->begin(); it != props->end(); ++it)
		{
			if (!it->second) continue;
			const Item& x = res->items[it.key()];
			if (x.file.isEmpty()) continue;
			byFile[x.file].append({ x.page, x.id, it->first });
			++n;
		}
		if (byFile.isEmpty()) return;
		QStringList errors;
		for (auto f = byFile.begin(); f != byFile.end(); ++f)
		{
			QString err;
			if (!texteditor::setTexts(f.key(), f.value(), &err)) errors << err;
		}
		if (!errors.isEmpty()) QMessageBox::warning(dlg, QObject::tr("Save translations"), errors.join('\n'));
		props->clear();
		run();
	});

	dlg->setAttribute(Qt::WA_DeleteOnClose);
	run();
	dlg->show();
}
}
