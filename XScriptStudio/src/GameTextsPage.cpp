#include "GameTextsPage.h"
#include "BuildSettings.h"
#include "LibBridge.h"
#include "Packager.h"
#include <QAbstractTableModel>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QComboBox>
#include <QXmlStreamReader>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QHash>
#include <QMap>
#include <QMenu>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSortFilterProxyModel>
#include <QSplitter>
#include <QTableView>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <memory>

// proj: the text is from a text file of the project (file = its name)
// text = as stored; when it has {page,id} / {,id} links, resolved = the text with the linked texts put in
struct TextRow { int lang = 0, page = 0, id = 0; QString text, comment, resolved, file; bool hasLinks = false, proj = false; const QString& shown() const { return hasLinks ? resolved : text; } };

namespace
{

	const QRegularExpression& linkRe()
	{
		static const QRegularExpression re(QStringLiteral("\\{\\s*(\\d*)\\s*,\\s*(\\d+)\\s*\\}"));
		return re;
	}

	// how many %s a script can fill in (only %s is valid in scripts: %d and the others are used by the game's code itself; %% is a percent sign)
	int countStringArgs(const QString& s)
	{
		int n = 0;
		for (int i = 0; i + 1 < s.size(); ++i)
		{
			if (s[i] != QLatin1Char('%')) continue;
			if (s[i + 1] == QLatin1Char('%')) { ++i; continue; }
			if (s[i + 1] == QLatin1Char('s')) ++n;
		}
		return n;
	}
	QString argList(int n) { QString a; for (int i = 1; i <= qMin(n, 5); ++i) a += QStringLiteral(", $arg%1").arg(i); return a; }   // sprintfReadtext takes up to 5

	// replaces the links of a text: {page,id} is the text with that page and ID, {,id} one on the same page (same language);
	// a link to a missing text, or one that goes round in a circle, stays as written
	QString resolveLinks(const QString& text, int lang, int page, const QHash<quint64, int>& index, const std::vector<TextRow>& rows, int depth)
	{
		if (depth > 8 || !text.contains(QLatin1Char('{'))) return text;
		QString out;
		int last = 0;
		QRegularExpressionMatchIterator it = linkRe().globalMatch(text);
		while (it.hasNext())
		{
			const QRegularExpressionMatch m = it.next();
			out += text.mid(last, m.capturedStart() - last);
			last = m.capturedEnd();
			const int p = m.captured(1).isEmpty() ? page : m.captured(1).toInt();
			const int id = m.captured(2).toInt();
			auto key = [&](int pg) { return (quint64(unsigned(lang)) << 40) | (quint64(unsigned(pg)) << 20) | quint64(unsigned(id)); };
			auto f = index.constFind(key(p));
			if (f == index.constEnd() && p >= 10000) f = index.constFind(key(p % 10000));   // a page with the game's prefix
			if (f == index.constEnd()) { out += m.captured(0); continue; }
			const TextRow& r = rows[static_cast<size_t>(f.value())];
			out += resolveLinks(r.text, r.lang, r.page, index, rows, depth + 1);
		}
		return out + text.mid(last);
	}

	QString langLabel(int id) { return packager::languageLabel(id); }
}

// ── model ───────────────────────────────────────────────────────────────────────────────────────
class GameTextModel : public QAbstractTableModel
{
public:
	enum Column { PageCol, IdCol, LangCol, TextCol, LiteralCol, FileCol, ColCount };
	std::vector<TextRow> rows;
	std::vector<TextRow> gameRows; // the texts read from the game folder (kept when the project's texts are added to them)
	bool multiLang = false;
	int linked = 0;                // how many texts have links

	void setRows(std::vector<TextRow>&& r)
	{
		linked = 0;
		// resolve the links ({page,id}) of the texts
		QHash<quint64, int> index;
		bool any = false;
		for (const TextRow& x : r) if (x.text.contains(QLatin1Char('{'))) { any = true; break; }
		if (any)
		{
			index.reserve(static_cast<int>(r.size()));
			for (size_t i = 0; i < r.size(); ++i)
				index.insert((quint64(unsigned(r[i].lang)) << 40) | (quint64(unsigned(r[i].page)) << 20) | quint64(unsigned(r[i].id)), static_cast<int>(i));
			for (TextRow& x : r)
			{
				if (!x.text.contains(QLatin1Char('{')) || !linkRe().match(x.text).hasMatch()) continue;
				x.resolved = resolveLinks(x.text, x.lang, x.page, index, r, 0);
				x.hasLinks = x.resolved != x.text;
				if (x.hasLinks) ++linked;
			}
		}
		beginResetModel();
		rows = std::move(r);
		endResetModel();
	}
	int rowCount(const QModelIndex& p = QModelIndex()) const override { return p.isValid() ? 0 : static_cast<int>(rows.size()); }
	int columnCount(const QModelIndex& p = QModelIndex()) const override { return p.isValid() ? 0 : ColCount; }
	QVariant headerData(int s, Qt::Orientation o, int role) const override
	{
		if (o != Qt::Horizontal || role != Qt::DisplayRole) return QVariant();
		switch (s) { case PageCol: return QObject::tr("Page"); case IdCol: return QObject::tr("ID"); case LangCol: return QObject::tr("Language"); case LiteralCol: return QObject::tr("Literal text (with the links)"); case FileCol: return QObject::tr("File"); default: return QObject::tr("Text"); }
	}
	QVariant data(const QModelIndex& i, int role) const override
	{
		if (!i.isValid() || i.row() >= static_cast<int>(rows.size())) return QVariant();
		const TextRow& r = rows[static_cast<size_t>(i.row())];
		if (role == Qt::DisplayRole)
		{
			switch (i.column())
			{
			case PageCol: return r.page;
			case IdCol: return r.id;
			case LangCol: return r.lang;
			case FileCol: return r.file;
			case LiteralCol: { if (!r.hasLinks) return QString(); QString t = r.text; t.replace(QLatin1Char('\n'), QStringLiteral(" \u23CE ")); return t; }
			default: { QString t = r.shown(); t.replace(QLatin1Char('\n'), QStringLiteral(" \u23CE ")); return t; }
			}
		}
		if (role == Qt::TextAlignmentRole && i.column() != TextCol && i.column() != LiteralCol && i.column() != FileCol) return int(Qt::AlignRight | Qt::AlignVCenter);
		if (role == Qt::ToolTipRole && (i.column() == TextCol || i.column() == LiteralCol)) { const QString& s = i.column() == TextCol ? r.shown() : r.text; return s.size() > 600 ? s.left(600) + QStringLiteral("...") : s; }
		return QVariant();
	}
};

// ── filter: language, page and the search text ───────────────────────────────────────────────────
class GameTextFilter : public QSortFilterProxyModel
{
public:
	int page = -1, lang = -1;             // -1 = all
	QString needle;                       // text to find (case-insensitive), in the text or its comments
	bool byId = false; int idPage = -1, idId = -1;   // "page:id" / "page,id" search
	bool numeric = false; int number = 0;            // a bare number also matches a page or an id
	bool projOnly = false;                           // only the texts of the project's text files

	void setSearch(const QString& s)
	{
		needle.clear(); byId = false; numeric = false;
		const QString t = s.trimmed();
		static const QRegularExpression pairRe(QStringLiteral("^(\\d+)\\s*[:,]\\s*(\\d+)$"));
		const QRegularExpressionMatch m = pairRe.match(t);
		if (m.hasMatch()) { byId = true; idPage = m.captured(1).toInt(); idId = m.captured(2).toInt(); }
		else
		{
			needle = t;
			bool ok = false;
			const int n = t.toInt(&ok);
			if (ok && n >= 0) { numeric = true; number = n; }
		}
	}
protected:
	bool filterAcceptsRow(int row, const QModelIndex&) const override
	{
		const GameTextModel* m = static_cast<const GameTextModel*>(sourceModel());
		const TextRow& r = m->rows[static_cast<size_t>(row)];
		if (projOnly && !r.proj) return false;
		if (page >= 0 && r.page != page) return false;
		if (lang >= 0 && r.lang != lang) return false;
		if (byId) return r.page == idPage && r.id == idId;
		if (needle.isEmpty()) return true;
		if (numeric && (r.page == number || r.id == number)) return true;
		return r.shown().contains(needle, Qt::CaseInsensitive) || (r.hasLinks && r.text.contains(needle, Qt::CaseInsensitive)) || (!r.comment.isEmpty() && r.comment.contains(needle, Qt::CaseInsensitive));
	}
	bool lessThan(const QModelIndex& a, const QModelIndex& b) const override
	{
		const GameTextModel* m = static_cast<const GameTextModel*>(sourceModel());
		const TextRow& x = m->rows[static_cast<size_t>(a.row())];
		const TextRow& y = m->rows[static_cast<size_t>(b.row())];
		switch (a.column())
		{
		case GameTextModel::PageCol: return x.page != y.page ? x.page < y.page : x.id < y.id;
		case GameTextModel::IdCol: return x.id != y.id ? x.id < y.id : x.page < y.page;
		case GameTextModel::LangCol: return x.lang < y.lang;
		case GameTextModel::FileCol: return QString::compare(x.file, y.file, Qt::CaseInsensitive) < 0;
		case GameTextModel::LiteralCol: return QString::compare(x.text, y.text, Qt::CaseInsensitive) < 0;
		default: return QString::compare(x.shown(), y.shown(), Qt::CaseInsensitive) < 0;
		}
	}
};

// ── page ────────────────────────────────────────────────────────────────────────────────────────
GameTextsPage::GameTextsPage(QWidget* parent) : QWidget(parent)
{
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(16, 14, 16, 12);
	_head = new QLabel(tr("Game texts"));
	QFont hf = _head->font(); hf.setPointSizeF(hf.pointSizeF() * 1.3); hf.setBold(true); _head->setFont(hf);
	v->addWidget(_head);
	auto* note = new QLabel(tr("Reads every text of the game's text files (the t folder in the game's .cat files) so you can search them and find an existing text for a script: "
		"T(page, id, \"default\") uses the text with that page and ID."));
	note->setWordWrap(true);
	note->setObjectName("muted");
	v->addWidget(note);
	_note = note;

	// with a project open: where the texts come from
	_srcRow = new QWidget;
	{
		auto* sl = new QHBoxLayout(_srcRow);
		sl->setContentsMargins(0, 0, 0, 0);
		sl->addWidget(new QLabel(tr("Texts")));
		_srcProject = new QRadioButton(tr("Project"));
		_srcProject->setToolTip(tr("The game folder and settings of the project, with the text files added to the project (the t folder, the text file of the Compile tab)."));
		_srcExternal = new QRadioButton(tr("External texts (a game folder)"));
		_srcExternal->setToolTip(tr("Read the texts of any game folder: choose the folder below."));
		_srcExternal->setChecked(true);
		sl->addWidget(_srcProject); sl->addWidget(_srcExternal);
		sl->addStretch(1);
		_projectOnly = new QCheckBox(tr("Only texts of the project"));
		_projectOnly->setToolTip(tr("Leave out the texts read from the game folder: only the texts of the files controlled by the project are shown."));
		_projectOnly->setEnabled(false);
		sl->addWidget(_projectOnly);
		_srcRow->setVisible(false);
	}
	v->addWidget(_srcRow);
	auto* r1 = new QHBoxLayout;
	r1->addWidget(new QLabel(tr("Game directory")));
	_dir = new QLineEdit;
	_dir->setPlaceholderText(tr("X3 game folder (the Build Data game directory by default)"));
	auto* browse = new QPushButton(tr("Browse..."));
	r1->addWidget(_dir, 1); r1->addWidget(browse);
	_extRow1 = new QWidget; r1->setContentsMargins(0, 0, 0, 0); _extRow1->setLayout(r1);
	v->addWidget(_extRow1);
	auto* r2 = new QHBoxLayout;
	r2->addWidget(new QLabel(tr("Addon folder")));
	_addon = new QLineEdit;
	_addon->setPlaceholderText(tr("e.g. addon2 (from the game XML)"));
	_addon->setMaximumWidth(170);
	r2->addWidget(_addon);
	r2->addSpacing(12);
	r2->addWidget(new QLabel(tr("Language")));
	_lang = new QComboBox;
	for (const auto& l : packager::loadConfig().languages) _lang->addItem(packager::languageIcon(l), langLabel(l.id), l.id);
	_lang->addItem(tr("All languages"), 0);
	r2->addWidget(_lang);
	r2->addStretch(1);
	_load = new QPushButton(tr("Load texts"));
	_load->setDefault(true);
	r2->addWidget(_load);
	_extRow2 = new QWidget; r2->setContentsMargins(0, 0, 0, 0); _extRow2->setLayout(r2);
	v->addWidget(_extRow2);
	_busy = new QProgressBar;
	_busy->setRange(0, 0);
	_busy->setTextVisible(false);
	_busy->setMaximumHeight(8);
	_busy->setVisible(false);
	v->addWidget(_busy);
	_status = new QLabel;
	_status->setWordWrap(true);
	v->addWidget(_status);

	auto* r3 = new QHBoxLayout;
	_search = new QLineEdit;
	_search->setPlaceholderText(tr("Search the texts - or a page number, or page:id"));
	_search->setClearButtonEnabled(true);
	_pages = new QComboBox;
	_pages->setToolTip(tr("Show one page only"));
	_pages->setMinimumWidth(170);
	_showLang = new QComboBox;
	_showLang->setToolTip(tr("Show one language only"));
	_showLang->setVisible(false);
	r3->addWidget(_search, 1); r3->addWidget(_pages); r3->addWidget(_showLang);
	v->addLayout(r3);

	_model = new GameTextModel;
	_proxy = new GameTextFilter;
	_proxy->setSourceModel(_model);
	_table = new QTableView;
	_table->setModel(_proxy);
	_table->setSortingEnabled(true);
	_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	_table->setSelectionMode(QAbstractItemView::SingleSelection);
	_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_table->verticalHeader()->setVisible(false);
	_table->verticalHeader()->setDefaultSectionSize(22);
	_table->horizontalHeader()->setStretchLastSection(false);
	_table->horizontalHeader()->setSectionResizeMode(GameTextModel::TextCol, QHeaderView::Stretch);
	_table->horizontalHeader()->setSectionResizeMode(GameTextModel::LiteralCol, QHeaderView::Interactive);
	_table->setColumnWidth(GameTextModel::LiteralCol, 260);
	_table->setColumnWidth(GameTextModel::PageCol, 70);
	_table->setColumnWidth(GameTextModel::IdCol, 60);
	_table->setColumnWidth(GameTextModel::LangCol, 80);
	_table->setColumnHidden(GameTextModel::LangCol, true);
	_table->setColumnHidden(GameTextModel::LiteralCol, true);
	_table->setColumnWidth(GameTextModel::FileCol, 150);
	_table->setColumnHidden(GameTextModel::FileCol, true);
	_table->setContextMenuPolicy(Qt::CustomContextMenu);
	_table->sortByColumn(GameTextModel::PageCol, Qt::AscendingOrder);

	_detail = new QPlainTextEdit;
	_detail->setReadOnly(true);
	_detail->setPlaceholderText(tr("Select a text to see all of it."));
	_detail->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	_detail->setMaximumHeight(110);
	_actual = new QPlainTextEdit;
	_actual->setReadOnly(true);
	_actual->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	_actual->setMaximumHeight(110);
	_detailLabel = new QLabel(tr("Literal text (with the links):"));
	_actualLabel = new QLabel(tr("Actual text (the {page,id} links replaced by the texts they point to):"));
	_detailLabel->setVisible(false); _actualLabel->setVisible(false); _actual->setVisible(false);
	auto* bottom = new QWidget;
	auto* bl = new QVBoxLayout(bottom);
	bl->setContentsMargins(0, 0, 0, 0);
	bl->addWidget(_detailLabel);
	bl->addWidget(_detail);
	bl->addWidget(_actualLabel);
	bl->addWidget(_actual);
	auto* r4 = new QHBoxLayout;
	_copyCode = new QPushButton(tr("Copy readText(page, id)"));
	_copyCode->setToolTip(tr("The script code that reads this text: readText(page, id), or sprintfReadtext(page, id, ...) when the text has %s to fill in"));
	_copyText = new QPushButton(tr("Copy text"));
	_copyId = new QPushButton(tr("Copy page, id"));
	_copyCall = new QPushButton(tr("Copy T(page, id, \"text\")"));
	_copyId->setToolTip(tr("For example 17, 3"));
	_copyCall->setToolTip(tr("A T() call for a script, with this text as the default"));
	r4->addWidget(_copyCode); r4->addWidget(_copyText); r4->addWidget(_copyId); r4->addWidget(_copyCall); r4->addStretch(1);
	bl->addLayout(r4);
	auto* split = new QSplitter(Qt::Vertical);
	split->addWidget(_table);
	split->addWidget(bottom);
	split->setStretchFactor(0, 1);
	split->setStretchFactor(1, 0);
	v->addWidget(split, 1);

	_timer = new QTimer(this);
	_timer->setSingleShot(true);
	_timer->setInterval(200);
	connect(_timer, &QTimer::timeout, this, &GameTextsPage::applyFilter);
	connect(_search, &QLineEdit::textChanged, this, [this] { _timer->start(); });
	connect(_pages, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { applyFilter(); });
	connect(_showLang, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { applyFilter(); });
	connect(_load, &QPushButton::clicked, this, [this] { load(); });
	connect(_status, &QLabel::linkActivated, this, [this](const QString&) { endFileView(); });
	connect(_srcProject, &QRadioButton::toggled, this, [this](bool on) { if (!_loading && !_switching) setMode(on); });
	connect(_projectOnly, &QCheckBox::toggled, this, [this](bool on) { if (_switching) return; _fileView.clear(); _proxy->projOnly = on; refreshCombos(); applyFilter(); if (!on) loadGameIfNeeded(); });
	connect(browse, &QPushButton::clicked, this, [this] {
		const QString d = QFileDialog::getExistingDirectory(this, tr("Game directory"), _dir->text());
		if (!d.isEmpty()) _dir->setText(QDir::toNativeSeparators(d));
	});
	connect(_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { showCurrent(); });
	connect(_copyCode, &QPushButton::clicked, this, [this] { copySnippet(3); });
	connect(_copyText, &QPushButton::clicked, this, [this] { copySnippet(0); });
	connect(_copyId, &QPushButton::clicked, this, [this] { copySnippet(1); });
	connect(_copyCall, &QPushButton::clicked, this, [this] { copySnippet(2); });
	connect(_table, &QTableView::doubleClicked, this, [this] { copySnippet(3); });
	connect(_table, &QWidget::customContextMenuRequested, this, [this](const QPoint& p) {
		if (!_table->currentIndex().isValid()) return;
		QMenu m;
		m.addAction(_copyCode->text(), this, [this] { copySnippet(3); });
		m.addAction(tr("Copy T(page, id, \"text\")"), this, [this] { copySnippet(2); });
		m.addAction(tr("Copy page, id"), this, [this] { copySnippet(1); });
		m.addAction(tr("Copy text"), this, [this] { copySnippet(0); });
		m.exec(_table->viewport()->mapToGlobal(p));
	});
	_copyCode->setEnabled(false); _copyText->setEnabled(false); _copyId->setEnabled(false); _copyCall->setEnabled(false);
	_pages->addItem(tr("All pages"), -1);

	QSettings s;
	_dir->setText(s.value("gametexts/dir").toString());
	_addon->setText(s.value("gametexts/addon").toString());
	const int li = _lang->findData(s.value("gametexts/lang", 44).toInt());
	if (li >= 0) _lang->setCurrentIndex(li);
}

// the texts of text files: <language id="44"><page id="399620" ...><t id="5">text</t></page></language>; a .pck is unpacked first
static bool readTextFileRows(const QString& file, std::vector<TextRow>& out, QString* error)
{
	std::wstring content;
	if (!bridge::readCompiledScript(QDir::toNativeSeparators(file).toStdWString(), content)) { if (error) *error = GameTextsPage::tr("Could not read %1").arg(QDir::toNativeSeparators(file)); return false; }
	QXmlStreamReader xr(QString::fromStdWString(content));
	int lang = 0, page = 0;
	while (!xr.atEnd())
	{
		xr.readNext();
		if (!xr.isStartElement()) continue;
		const QStringView name = xr.name();
		if (name == QLatin1String("language")) lang = xr.attributes().value("id").toInt();
		else if (name == QLatin1String("page")) page = xr.attributes().value("id").toInt();
		else if (name == QLatin1String("t"))
		{
			TextRow r; r.lang = lang; r.page = page; r.id = xr.attributes().value("id").toInt();
			r.text = xr.readElementText(QXmlStreamReader::IncludeChildElements);
			out.push_back(std::move(r));
		}
	}
	if (xr.hasError() && out.empty()) { if (error) *error = GameTextsPage::tr("%1 is not valid XML:\n%2").arg(QDir::toNativeSeparators(file), xr.errorString()); return false; }
	return true;
}

// ── project mode ────────────────────────────────────────────────────────────────────────────────
// A project open: the texts can come from the project (its game folder and settings + its text files) or from any game folder.
void GameTextsPage::setProjectAvailable(bool has)
{
	if (_hasProject == has) { if (has) projectChanged(); return; }
	_hasProject = has;
	_srcRow->setVisible(has);
	if (!has)
	{
		if (_projectMode) setMode(false);
		_srcExternal->setChecked(true);
		_fileView.clear();
		updateChrome();
	}
	else { setMode(true); projectChanged(); }   // a project is the default source
}

void GameTextsPage::setMode(bool project)
{
	if (_switching || project == _projectMode) return;
	_switching = true;
	_projectMode = project;
	_srcProject->setChecked(project); _srcExternal->setChecked(!project);
	_projectOnly->setEnabled(project);
	if (!project) { _projectOnly->setChecked(false); _fileView.clear(); }
	_proxy->projOnly = project && _projectOnly->isChecked();
	if (project)
	{
		// the game folder, addon and language of the project (the external ones are put aside and come back)
		_extDir = _dir->text(); _extAddon = _addon->text(); _extLang = _lang->currentData().toInt();
		applyProjectDefaults();
	}
	else
	{
		_dir->setText(_extDir); _addon->setText(_extAddon);
		const int i = _lang->findData(_extLang); if (i >= 0) _lang->setCurrentIndex(i);
	}
	_switching = false;
	updateChrome();   // the game folder, addon, language and Load are the project's own in project mode: hidden
	rebuild();
	if (project) loadGameIfNeeded();
}

void GameTextsPage::applyProjectDefaults()
{
	const Defaults d = _defaults ? _defaults() : Defaults();
	_dir->setText(QDir::toNativeSeparators(d.gameDir));
	_addon->setText(!d.gameXml.isEmpty() && QFileInfo::exists(d.gameXml) ? BuildSettings::readAddonFromXml(d.gameXml) : QString());
	const int i = _lang->findData(_projectLanguage);
	if (i >= 0) _lang->setCurrentIndex(i);
}

// the project changed (another project, its text files): project texts are read again
void GameTextsPage::projectChanged()
{
	if (!_hasProject || !_projectMode || _loading || _switching) return;
	if (projectSignature() == _signature) return;   // nothing changed: no need to read the files again
	applyProjectDefaults();
	rebuild();
	loadGameIfNeeded();
}

// project mode has no Load button: the texts of the project's game folder are read when the page is shown (or the project's game folder changed)
void GameTextsPage::loadGameIfNeeded()
{
	if (!_projectMode || _loading || !isVisible() || _projectOnly->isChecked() || !_fileView.isEmpty()) return;
	const QString dir = effectiveDir(nullptr);
	if (dir.isEmpty() || !QFileInfo(dir).isDir() || (dir == _gameLoadedDir && !_model->gameRows.empty())) return;
	load();
}

void GameTextsPage::showEvent(QShowEvent* e)
{
	QWidget::showEvent(e);
	loadGameIfNeeded();
}

// the texts of some text files only (from the project's script list): project mode, only the project's texts, only these files
void GameTextsPage::showFiles(const QStringList& files)
{
	if (_loading || !_hasProject) return;
	_fileView = files;
	if (!_projectMode) setMode(true);
	{
		_switching = true;
		_projectOnly->setChecked(true);
		_switching = false;
	}
	_proxy->projOnly = true;
	updateChrome();
	rebuild();
}

// viewing the texts of some files only: just the search and filters are left; "Show all texts" in the status line goes back
void GameTextsPage::updateChrome()
{
	const bool files = !_fileView.isEmpty();
	_srcRow->setVisible(_hasProject && !files);
	_note->setVisible(!files);
	_extRow1->setVisible(!_projectMode && !files);
	_extRow2->setVisible(!_projectMode && !files);
}

void GameTextsPage::endFileView()
{
	if (_fileView.isEmpty()) return;
	_fileView.clear();
	_switching = true;
	_projectOnly->setChecked(false);
	_switching = false;
	_proxy->projOnly = false;
	updateChrome();
	rebuild();
	loadGameIfNeeded();
}

// the rows of text files: the game rows (when they are wanted) and the project's, put into the table
QString GameTextsPage::projectSignature() const
{
	QString sig;
	for (const QString& f : (_projectFiles ? _projectFiles() : QStringList()))
	{
		const QFileInfo fi(f);
		sig += f + QLatin1Char('|') + QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('|') + QString::number(fi.size()) + QLatin1Char('\n');
	}
	return sig;
}

void GameTextsPage::rebuild()
{
	_signature = projectSignature();
	std::vector<TextRow> rows;
	QStringList bad;
	int fromProject = 0;
	if (!_projectMode) rows = _model->gameRows;
	else
	{
		if (_fileView.isEmpty()) rows = _model->gameRows;
		const QStringList files = !_fileView.isEmpty() ? _fileView : (_projectFiles ? _projectFiles() : QStringList());
		for (const QString& f : files)
		{
			std::vector<TextRow> part;
			QString err;
			if (!readTextFileRows(f, part, &err)) { bad << err; continue; }
			const QString name = QFileInfo(f).fileName();
			for (TextRow& r : part) { r.proj = true; r.file = name; }
			fromProject += static_cast<int>(part.size());
			rows.insert(rows.end(), std::make_move_iterator(part.begin()), std::make_move_iterator(part.end()));
		}
	}
	_table->setColumnHidden(GameTextModel::FileCol, !_projectMode);
	const int gameCount = static_cast<int>(rows.size()) - fromProject;
	QString st;
	if (_projectMode)
	{
		st = tr("%n text(s) from the project's text files", "", fromProject);
		if (gameCount > 0) st += tr(", %n from the game", "", gameCount);
		else if (_fileView.isEmpty() && _model->gameRows.empty()) st += tr(" - press Load texts to add the texts of the game");
		if (!bad.isEmpty()) st += QStringLiteral("<br><span style='color:#b3261e'>%1</span>").arg(bad.join("<br>").toHtmlEscaped());
	}
	if (!_fileView.isEmpty())
		st = (_fileView.size() == 1 ? tr("%n text(s) from %1", "", fromProject).arg(QFileInfo(_fileView.first()).fileName()) : tr("%n text(s) from %1 text file(s)", "", fromProject).arg(_fileView.size()))
		     + QStringLiteral("  -  <a href=\"all\">%1</a>").arg(tr("Show all texts"));
	showRows(std::move(rows), st);
}

void GameTextsPage::refreshCombos()
{
	QMap<int, int> langs, pages;
	const bool only = _proxy->projOnly;
	for (const TextRow& r : _model->rows) { if (only && !r.proj) continue; langs[r.lang]++; pages[r.page]++; }
	_model->multiLang = langs.size() > 1;
	_table->setColumnHidden(GameTextModel::LangCol, !_model->multiLang);
	_showLang->blockSignals(true);
	_showLang->clear();
	_showLang->addItem(tr("All languages"), -1);
	for (auto it = langs.cbegin(); it != langs.cend(); ++it) _showLang->addItem(langLabel(it.key()), it.key());
	_showLang->setVisible(_model->multiLang);
	_showLang->blockSignals(false);
	_pages->blockSignals(true);
	_pages->clear();
	_pages->addItem(tr("All pages"), -1);
	for (auto it = pages.cbegin(); it != pages.cend(); ++it) _pages->addItem(tr("Page %1 (%2)").arg(it.key()).arg(it.value()), it.key());
	_pages->blockSignals(false);
}

void GameTextsPage::setGameDir(const QString& dir, const QString& addon, int language)
{
	_dir->setText(dir);
	_addon->setText(addon);
	const int i = _lang->findData(language);
	if (i >= 0) _lang->setCurrentIndex(i);
}

void GameTextsPage::refreshDefaults()
{
	if (!_defaults) return;
	const Defaults d = _defaults();
	if (_dir->text().trimmed().isEmpty() && !d.gameDir.trimmed().isEmpty()) _dir->setText(d.gameDir);
	if (!d.gameXml.isEmpty() && QFileInfo::exists(d.gameXml))
	{
		if (_addon->text().trimmed().isEmpty()) _addon->setText(BuildSettings::readAddonFromXml(d.gameXml));
		if (!QSettings().contains("gametexts/lang"))
		{
			const int i = _lang->findData(BuildSettings::readLanguageFromXml(d.gameXml));
			if (i >= 0) _lang->setCurrentIndex(i);
		}
	}
}

// the game folder as typed, with the addon folder added when the folder is the game's main folder (like the Build Data page does)
QString GameTextsPage::effectiveDir(QString* addon) const
{
	const QString dir = _dir->text().trimmed();
	const QString a = _addon->text().trimmed();
	if (addon) *addon = a;
	if (dir.isEmpty()) return QString();
	return BuildSettings::withAddon(dir, a);
}

void GameTextsPage::setLoading(bool on)
{
	_loading = on;
	_busy->setVisible(on);
	_load->setEnabled(!on);
}

int GameTextsPage::textCount() const { return static_cast<int>(_model->rows.size()); }

bool GameTextsPage::load()
{
	if (_loading) return false;
	if (_projectMode) { _fileView.clear(); applyProjectDefaults(); }
	QString addon;
	const QString dir = effectiveDir(&addon);
	if (_projectMode && (dir.isEmpty() || !QFileInfo(dir).isDir()))
	{
		// the project has no game folder: only its own text files
		rebuild();
		_status->setText(_status->text() + tr("<br>The project has no game directory (Data tab) - the texts of the game are not available."));
		return true;
	}
	if (dir.isEmpty() || !QFileInfo(dir).isDir())
	{
		_status->setText(tr("<span style='color:#b3261e'>Choose the game directory.</span>"));
		return false;
	}
	const int lang = _lang->currentData().toInt();
	if (!_projectMode)   // the settings of the project are not remembered as the external ones
	{
		QSettings s;
		s.setValue("gametexts/dir", _dir->text().trimmed());
		s.setValue("gametexts/addon", addon);
		s.setValue("gametexts/lang", lang);
	}
	bridge::GameTextsRequest req;
	req.gameDir = dir.toStdWString();
	req.addon = addon.toStdWString();
	req.language = lang;
	setLoading(true);
	_status->setText(tr("Reading the texts of the game files - this can take a while..."));
	QThread* th = QThread::create([this, req, dir] {
		auto out = std::make_shared<std::vector<bridge::GameText>>();
		std::string error;
		const bool ok = bridge::loadGameTexts(req, *out, error, [](const std::wstring&) {});
		QMetaObject::invokeMethod(this, [this, ok, out, error, dir] {
			setLoading(false);
			if (!ok)
			{
				_status->setText(QStringLiteral("<span style='color:#b3261e'>%1</span>").arg(QString::fromStdString(error).toHtmlEscaped()));
				emit statusMessage(tr("Could not read the game texts"));
				emit loaded(false);
				return;
			}
			std::vector<TextRow> rows;
			rows.reserve(out->size());
			for (const bridge::GameText& g : *out)
			{
				TextRow r;
				r.lang = g.lang; r.page = g.page; r.id = g.id;
				r.text = QString::fromUtf8(g.text.data(), static_cast<int>(g.text.size()));
				r.comment = QString::fromUtf8(g.comment.data(), static_cast<int>(g.comment.size()));
				rows.push_back(std::move(r));
			}
			_model->gameRows = std::move(rows);
			_gameLoadedDir = dir;
			rebuild();
			emit statusMessage(tr("Loaded %n game text(s)", "", static_cast<int>(_model->gameRows.size())));
			emit loaded(true);
		}, Qt::QueuedConnection);
	});
	connect(th, &QThread::finished, th, &QObject::deleteLater);
	th->start();
	return true;
}

// puts rows into the table: languages, pages, filter and the status line
void GameTextsPage::showRows(std::vector<TextRow>&& rows, const QString& status)
{
	_model->setRows(std::move(rows));
	_table->setColumnHidden(GameTextModel::LiteralCol, _model->linked == 0);
	refreshCombos();
	applyFilter();
	const int n = textCount();
	if (status.isEmpty()) _status->setText(tr("%n text(s) loaded.", "", n) + (_model->linked ? tr(" %n of them link to other texts.", "", _model->linked) : QString()));
	else _status->setText(status);
	_baseStatus = _status->text();
}


void GameTextsPage::setSearch(const QString& s) { _search->setText(s); applyFilter(); }

void GameTextsPage::selectFirst()
{
	if (_proxy->rowCount() > 0) _table->setCurrentIndex(_proxy->index(0, 0));
	showCurrent();
}

void GameTextsPage::applyFilter()
{
	_timer->stop();
	_proxy->page = _pages->currentData().isValid() ? _pages->currentData().toInt() : -1;
	_proxy->lang = _showLang->isVisible() && _showLang->currentData().isValid() ? _showLang->currentData().toInt() : -1;
	_proxy->setSearch(_search->text());
	_proxy->invalidate();
	if (_model->rows.empty()) return;
	const int shown = _proxy->rowCount();
	if (shown != _proxy->sourceModel()->rowCount()) _status->setText(_baseStatus + (_baseStatus.isEmpty() ? QString() : QStringLiteral("<br>")) + tr("%1 of %n text(s) shown.", "", textCount()).arg(shown));
	else if (!_baseStatus.isEmpty()) _status->setText(_baseStatus);
	showCurrent();
}

void GameTextsPage::showCurrent()
{
	const QModelIndex i = _table->currentIndex();
	const bool has = i.isValid();
	_copyCode->setEnabled(has); _copyText->setEnabled(has); _copyId->setEnabled(has); _copyCall->setEnabled(has);
	if (has)
	{
		const int n = countStringArgs(_model->rows[static_cast<size_t>(_proxy->mapToSource(i).row())].shown());
		_copyCode->setText(n > 0 ? tr("Copy sprintfReadtext(page, id, ...)") : tr("Copy readText(page, id)"));
	}
	if (!has) { _detail->clear(); _actual->clear(); _detailLabel->setVisible(false); _actualLabel->setVisible(false); _actual->setVisible(false); return; }
	const TextRow& r = _model->rows[static_cast<size_t>(_proxy->mapToSource(i).row())];
	QString t = r.text;
	if (!r.comment.isEmpty()) t += QStringLiteral("\n\n") + tr("Comment: %1").arg(r.comment);
	_detail->setPlainText(t);
	_detailLabel->setVisible(r.hasLinks);
	_actualLabel->setVisible(r.hasLinks);
	_actual->setVisible(r.hasLinks);
	_actual->setPlainText(r.hasLinks ? r.resolved : QString());
}

QString GameTextsPage::currentSnippet(int kind) const
{
	const QModelIndex i = _table->currentIndex();
	if (!i.isValid()) return QString();
	const TextRow& r = _model->rows[static_cast<size_t>(_proxy->mapToSource(i).row())];
	switch (kind)
	{
	case 0: return r.shown();
	case 1: return QStringLiteral("%1, %2").arg(r.page).arg(r.id);
	case 3:
	{
		const int n = countStringArgs(r.shown());
		return n > 0 ? QStringLiteral("sprintfReadtext(%1, %2%3)").arg(r.page).arg(r.id).arg(argList(n))
		             : QStringLiteral("readText(%1, %2)").arg(r.page).arg(r.id);
	}
	default:
	{
		QString t = r.shown();
		t.replace(QLatin1Char('"'), QStringLiteral("\\\""));
		t.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
		t.replace(QLatin1Char('\n'), QLatin1Char(' '));   // a string in a script is one line
		return QStringLiteral("T(%1, %2, \"%3\"%4)").arg(r.page).arg(r.id).arg(t).arg(argList(countStringArgs(r.shown())));
	}
	}
}

void GameTextsPage::copySnippet(int kind)
{
	const QString s = currentSnippet(kind);
	if (s.isEmpty()) return;
	QApplication::clipboard()->setText(s);
	emit statusMessage(tr("Copied to the clipboard"));
}
