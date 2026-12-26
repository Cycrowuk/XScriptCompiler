#include "ViewPage.h"
#include "LibBridge.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTableWidget>
#include <QTabWidget>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <functional>

namespace
{
	QString q(const std::string& s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }
	QString esc(const std::string& s) { return q(s).toHtmlEscaped(); }
	QString code(const std::string& s) { return "<code>" + esc(s) + "</code>"; }
	QString para(const std::string& s) { return s.empty() ? QString() : "<p>" + esc(s).replace("\n", "<br>") + "</p>"; }
	QString row(const QString& k, const QString& v) { return v.isEmpty() ? QString() : "<tr><td style='color:#667;padding-right:12px'>" + k + "</td><td>" + v + "</td></tr>"; }
	const char* kCss = "<style>body{font-family:sans-serif} h2{color:#0f3460;margin:0 0 6px 0} code,pre{background:#f1f3fa;padding:1px 4px;border-radius:3px}"
		" pre{padding:8px;background:#1e1e2e;color:#cdd6f4} table.args td,table.args th{border-bottom:1px solid #e3e7f2;padding:3px 8px;text-align:left} th{color:#0f3460}</style>";
}

// ── TableTab ─────────────────────────────────────────────────────────────────────────────────────
TableTab::TableTab(QWidget* parent) : QWidget(parent)
{
	auto* lay = new QVBoxLayout(this);
	lay->setContentsMargins(0, 0, 0, 0);
	_split = new QSplitter(Qt::Vertical);
	_table = new QTableWidget;
	_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	_table->setSelectionMode(QAbstractItemView::SingleSelection);
	_table->setAlternatingRowColors(true);
	_table->verticalHeader()->setVisible(false);
	_table->verticalHeader()->setDefaultSectionSize(24);
	_table->horizontalHeader()->setStretchLastSection(true);
	_table->setSortingEnabled(false);
	_detail = new QTextBrowser;
	_detail->setOpenLinks(false);
	_split->addWidget(_table);
	_split->addWidget(_detail);
	_split->setStretchFactor(0, 3);
	_split->setStretchFactor(1, 2);
	lay->addWidget(_split);
	connect(_table, &QTableWidget::currentCellChanged, this, [this](int r) {
		if (r >= 0 && r < _details.size()) _detail->setHtml(kCss + _details[r]); else _detail->clear();
	});
	connect(_table->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int c) {
		// sort on click, remembering row <-> detail pairing by re-sorting the stored details alongside the rows
		Qt::SortOrder ord = (_table->horizontalHeader()->sortIndicatorSection() == c && _table->horizontalHeader()->sortIndicatorOrder() == Qt::AscendingOrder) ? Qt::DescendingOrder : Qt::AscendingOrder;
		const int n = _table->rowCount();
		QList<int> idx; for (int i = 0; i < n; i++) idx << i;
		std::stable_sort(idx.begin(), idx.end(), [&](int a, int b) {
			QString x = _table->item(a, c)->text(), y = _table->item(b, c)->text();
			bool ok1, ok2; double dx = x.toDouble(&ok1), dy = y.toDouble(&ok2);
			bool less = (ok1 && ok2) ? dx < dy : x.compare(y, Qt::CaseInsensitive) < 0;
			bool more = (ok1 && ok2) ? dx > dy : x.compare(y, Qt::CaseInsensitive) > 0;
			return ord == Qt::AscendingOrder ? less : more;
		});
		QList<QStringList> rows; QStringList det, hay;
		for (int i : idx) { QStringList r; for (int k = 0; k < _table->columnCount(); k++) r << _table->item(i, k)->text(); rows << r; det << _details[i]; hay << _haystack[i]; }
		QStringList headers; for (int k = 0; k < _table->columnCount(); k++) headers << _table->horizontalHeaderItem(k)->text();
		auto widths = QList<int>(); for (int k = 0; k < _table->columnCount(); k++) widths << _table->columnWidth(k);
		setData(headers, rows, det);
		setColumnWidths(widths);
		_table->horizontalHeader()->setSortIndicator(c, ord);
		_table->horizontalHeader()->setSortIndicatorShown(true);
		applyFilter(_text);
	});
}

void TableTab::setData(const QStringList& headers, const QList<QStringList>& rows, const QStringList& details)
{
	_details = details;
	_haystack.clear();
	_table->setUpdatesEnabled(false);
	_table->clear();
	_table->setColumnCount(headers.size());
	_table->setHorizontalHeaderLabels(headers);
	_table->setRowCount(rows.size());
	for (int r = 0; r < rows.size(); r++)
	{
		for (int c = 0; c < headers.size(); c++)
			_table->setItem(r, c, new QTableWidgetItem(c < rows[r].size() ? rows[r][c] : QString()));
		_haystack << rows[r].join(' ').toLower();
	}
	_table->setUpdatesEnabled(true);
	_detail->clear();
}

void TableTab::setColumnWidths(const QList<int>& w)
{
	for (int i = 0; i < w.size() && i < _table->columnCount(); i++) _table->setColumnWidth(i, w[i]);
}

void TableTab::applyFilter(const QString& text)
{
	_text = text;
	const QStringList terms = text.toLower().split(' ', Qt::SkipEmptyParts);
	_table->setUpdatesEnabled(false);
	for (int r = 0; r < _table->rowCount(); r++)
	{
		bool vis = !_extra || _extra(r);
		for (const QString& t : terms) if (vis && !_haystack[r].contains(t)) vis = false;
		_table->setRowHidden(r, !vis);
	}
	_table->setUpdatesEnabled(true);
	if (_table->currentRow() < 0 || _table->isRowHidden(_table->currentRow())) selectFirst();
}

int TableTab::visibleCount() const
{
	int n = 0;
	for (int r = 0; r < _table->rowCount(); r++) if (!_table->isRowHidden(r)) n++;
	return n;
}
int TableTab::totalCount() const { return _table->rowCount(); }

void TableTab::selectFirst()
{
	for (int r = 0; r < _table->rowCount(); r++)
		if (!_table->isRowHidden(r)) { _table->setCurrentCell(r, 0); return; }
	_table->setCurrentCell(-1, -1);
}

// ── ViewPage ─────────────────────────────────────────────────────────────────────────────────────
ViewPage::ViewPage(QWidget* parent) : QWidget(parent)
{
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(14, 12, 14, 10);

	auto* top = new QHBoxLayout;
	auto* open = new QPushButton(tr("Open data file..."));
	_fileLabel = new QLabel(tr("No data file loaded"));
	_fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	auto* reload = new QPushButton(tr("Reload"));
	top->addWidget(open);
	top->addWidget(reload);
	top->addWidget(_fileLabel, 1);
	_search = new QLineEdit;
	_search->setPlaceholderText(tr("Search this list (several words = all must match)"));
	_search->setClearButtonEnabled(true);
	_search->setFixedWidth(340);
	top->addWidget(_search);
	v->addLayout(top);
	_info = new QLabel;
	_info->setStyleSheet("color:#556");
	v->addWidget(_info);

	_tabs = new QTabWidget;
	v->addWidget(_tabs, 1);

	// Commands: category tree | list + details
	auto* cmdPage = new QWidget;
	auto* ch = new QHBoxLayout(cmdPage);
	ch->setContentsMargins(0, 6, 0, 0);
	auto* left = new QWidget;
	auto* lv = new QVBoxLayout(left);
	lv->setContentsMargins(0, 0, 0, 0);
	_kind = new QComboBox;
	_kind->addItems({ tr("All commands"), tr("Global commands"), tr("Object commands") });
	_catTree = new QTreeWidget;
	_catTree->setHeaderLabels({ tr("Category"), tr("#") });
	_catTree->header()->setStretchLastSection(false);
	_catTree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
	lv->addWidget(_kind);
	lv->addWidget(_catTree, 1);
	_cmds = new TableTab;
	auto* sp = new QSplitter(Qt::Horizontal);
	sp->addWidget(left);
	sp->addWidget(_cmds);
	sp->setStretchFactor(1, 1);
	sp->setSizes({ 260, 900 });
	ch->addWidget(sp);
	_tabs->addTab(cmdPage, tr("Commands"));

	_consts = new TableTab;  _tabs->addTab(_consts, tr("Constants"));
	_props = new TableTab;   _tabs->addTab(_props, tr("Properties"));
	auto* scriptPage = new QWidget;
	auto* sv = new QVBoxLayout(scriptPage);
	sv->setContentsMargins(0, 6, 0, 0);
	_internal = new QCheckBox(tr("Show internal scripts (names starting with !)"));
	_internal->setChecked(true);
	_scripts = new TableTab;
	sv->addWidget(_internal);
	sv->addWidget(_scripts, 1);
	_tabs->addTab(scriptPage, tr("Scripts"));
	_types = new TableTab;   _tabs->addTab(_types, tr("Data types"));
	_wares = new TableTab;   _tabs->addTab(_wares, tr("Wares"));
	_pardefs = new TableTab; _tabs->addTab(_pardefs, tr("Parameter types"));
	_macros = new TableTab;  _tabs->addTab(_macros, tr("Macros"));
	_all = { _cmds, _consts, _props, _scripts, _types, _wares, _pardefs, _macros };
	for (auto* t : _all) { t->splitter()->setSizes({ 420, 220 }); t->layout()->setContentsMargins(0, 6, 0, 0); }

	connect(open, &QPushButton::clicked, this, &ViewPage::browse);
	connect(reload, &QPushButton::clicked, this, [this] { if (!_file.isEmpty()) loadFile(_file); });
	connect(_search, &QLineEdit::textChanged, this, &ViewPage::refilter);
	connect(_tabs, &QTabWidget::currentChanged, this, &ViewPage::refilter);
	connect(_kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &ViewPage::refilter);
	connect(_internal, &QCheckBox::toggled, this, &ViewPage::refilter);
	connect(_catTree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
		_selCategory = it ? it->data(0, Qt::UserRole).toInt() : -1;
		refilter();
	});
}

ViewPage::~ViewPage() = default;

void ViewPage::browse()
{
	QSettings st;
	QString dir = st.value("view/lastDir", QFileInfo(_file).absolutePath()).toString();
	QString f = QFileDialog::getOpenFileName(this, tr("Open data file"), dir, tr("XScript data files (*.dat);;All files (*)"));
	if (f.isEmpty()) return;
	st.setValue("view/lastDir", QFileInfo(f).absolutePath());
	loadFile(f);
}

bool ViewPage::loadFile(const QString& file, bool quiet)
{
	QApplication::setOverrideCursor(Qt::WaitCursor);
	auto snap = std::make_shared<bridge::DataSnapshot>();
	std::string err;
	bool ok = bridge::loadSnapshot(file.toStdWString(), *snap, err, [](const std::wstring&) {});
	QApplication::restoreOverrideCursor();
	if (!ok)
	{
		_info->setText(tr("<span style='color:#c0392b'>Could not open %1: %2</span>").arg(QFileInfo(file).fileName(), q(err)));
		emit statusMessage(tr("Could not open %1").arg(QFileInfo(file).fileName()));
		return false;
	}
	_file = file;
	QSettings().setValue("view/lastFile", file);
	_snap = snap;
	_fileLabel->setText(QDir::toNativeSeparators(file));
	populate();
	if (!quiet) emit statusMessage(tr("Loaded %1").arg(QFileInfo(file).fileName()));
	emit fileLoaded(file);
	emit snapshotChanged();
	return true;
}

void ViewPage::populate()
{
	const auto& s = *_snap;
	auto join = [](const std::vector<std::string>& v) { QStringList l; for (auto& x : v) l << q(x); return l.join(", "); };

	// ── commands
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& c : s.commands)
		{
			rows << QStringList{ q(c.name), q(c.group), q(c.returns), QString::number(c.id), q(c.description).left(140).replace('\n', ' ') };
			QString h = "<h2>" + esc(c.name) + "</h2>";
			if (!c.commandText.empty()) h += "<p><i>" + esc(c.commandText) + "</i></p>";
			h += "<pre>" + esc(c.signature) + "</pre>" + para(c.description);
			h += "<table>" + row("ID", QString::number(c.id)) + row("Kind", q(c.kind == "object" ? "Object command on " + c.refTypes : "Global command (" + c.group + ")"))
				+ row("Returns", esc(c.returns)) + row("Return style", esc(c.returnStyle)) + row("Aliases", esc(join(c.aliases).toStdString())) + "</table>";
			if (!c.args.empty())
			{
				h += "<h3>Arguments</h3><table class='args'><tr><th>#</th><th>Type</th><th>Description</th><th>Constants</th></tr>";
				for (size_t i = 0; i < c.args.size(); i++)
					h += "<tr><td>" + QString::number(i + 1) + "</td><td>" + esc(c.args[i].pardefName) + "</td><td>" + esc(c.args[i].description)
						+ (c.args[i].scriptCheck ? " <i>(script name)</i>" : "") + "</td><td>" + esc(c.args[i].constGroup) + "</td></tr>";
				h += "</table>";
			}
			if (!c.example.empty()) h += "<h3>Example</h3><pre>" + esc(c.example) + "</pre>";
			if (!c.categories.empty())
			{
				QStringList cats;
				for (unsigned id : c.categories) for (const auto& ci : s.categories) if (ci.id == id) cats << q(ci.name).toHtmlEscaped();
				h += "<p><b>Categories:</b> " + cats.join(", ") + "</p>";
			}
			det << h;
		}
		_cmds->setData({ tr("Command"), tr("Group"), tr("Returns"), tr("ID"), tr("Description") }, rows, det);
		_cmds->setColumnWidths({ 260, 130, 110, 60 });
		_cmds->setExtraFilter([this](int r) {
			const auto& c = _snap->commands[r];
			int k = _kind->currentIndex();
			if (k == 1 && c.kind != "global") return false;
			if (k == 2 && c.kind != "object") return false;
			if (_selCategory == -1) return true;
			if (_selCategory == 0) return c.categories.empty();
			// direct members only (sub-category commands are not included)
			for (unsigned id : c.categories) if (static_cast<int>(id) == _selCategory) return true;
			return false;
		});

		_catTree->blockSignals(true);
		_catTree->clear();
		auto* all = new QTreeWidgetItem({ tr("All commands"), QString::number(s.commands.size()) });
		all->setData(0, Qt::UserRole, -1);
		_catTree->addTopLevelItem(all);
		int uncategorised = 0;
		for (const auto& c : s.commands) if (c.categories.empty()) uncategorised++;
		QMap<unsigned, QTreeWidgetItem*> items;
		for (const auto& ci : s.categories)
		{
			auto* it = new QTreeWidgetItem({ q(ci.name), QString::number(ci.count) });
			it->setData(0, Qt::UserRole, static_cast<int>(ci.id));
			it->setToolTip(0, tr("%1 commands directly, %2 including sub-categories").arg(ci.count).arg(ci.total));
			it->setTextAlignment(1, Qt::AlignRight);
			items[ci.id] = it;
		}
		for (const auto& ci : s.categories)
		{
			QTreeWidgetItem* parent = ci.parent ? items.value(ci.parent, nullptr) : nullptr;
			if (parent) parent->addChild(items[ci.id]); else _catTree->addTopLevelItem(items[ci.id]);
		}
		auto* unc = new QTreeWidgetItem({ tr("(no category)"), QString::number(uncategorised) });
		unc->setData(0, Qt::UserRole, 0);
		_catTree->addTopLevelItem(unc);
		_catTree->setColumnWidth(1, 50);
		_catTree->expandToDepth(0);
		_selCategory = -1;
		_catTree->setCurrentItem(all);
		_catTree->blockSignals(false);
	}

	// ── constants
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& c : s.constants)
		{
			rows << QStringList{ q(c.name), q(c.value), q(c.group), q(c.type), q(c.description) };
			det << "<h2>" + esc(c.name) + "</h2><table>" + row("Value", code(c.value)) + row("Group", esc(c.group)) + row("Type", esc(c.type)) + row("Kind", esc(c.source)) + "</table>" + para(c.groupDesc) + para(c.description);
		}
		_consts->setData({ tr("Constant"), tr("Value"), tr("Group"), tr("Type"), tr("Description") }, rows, det);
		_consts->setColumnWidths({ 280, 90, 200, 140 });
	}
	// ── properties
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& p : s.properties)
		{
			rows << QStringList{ q(p.name), q(p.type), p.setter.empty() ? tr("read only") : tr("read / write"), q(p.description) };
			det << "<h2>" + esc(p.name) + "</h2>" + para(p.description) + "<table>" + row("Type", esc(p.type)) + row("Getter", code(p.getter)) + row("Setter", code(p.setter)) + "</table>";
		}
		_props->setData({ tr("Property"), tr("Type"), tr("Access"), tr("Description") }, rows, det);
		_props->setColumnWidths({ 240, 140, 100 });
	}
	// ── scripts
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& sc : s.scripts)
		{
			QStringList args; for (const auto& a : sc.args) args << (a.name.empty() ? q(a.type) : q(a.name) + ": " + q(a.type));
			rows << QStringList{ q(sc.name), sc.fromXs ? ".xs" : "", q(sc.description), args.join(", "), q(sc.returns) };
			QString h = "<h2>" + esc(sc.name) + "</h2>" + para(sc.description) + "<table>" + row("Source", sc.fromXs ? tr(".xs source file") : tr("compiled .xml / .pck")) + row("Returns", esc(sc.returns)) + "</table>";
			if (!sc.args.empty())
			{
				h += "<h3>Arguments</h3><table class='args'><tr><th>Name</th><th>Type</th><th>Description</th></tr>";
				for (const auto& a : sc.args) h += "<tr><td>" + esc(a.name) + "</td><td>" + esc(a.type) + "</td><td>" + esc(a.description) + "</td></tr>";
				h += "</table>";
			}
			det << h;
		}
		_scripts->setData({ tr("Script"), tr("Source"), tr("Description"), tr("Arguments"), tr("Returns") }, rows, det);
		_scripts->setColumnWidths({ 260, 60, 320, 260 });
		_scripts->setExtraFilter([this](int r) { return _internal->isChecked() || _snap->scripts[r].name.empty() || _snap->scripts[r].name[0] != '!'; });
	}
	// ── data types
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& d : s.dataTypes)
		{
			rows << QStringList{ q(d.code), q(d.name), d.isObject ? tr("yes") : QString(), q(d.prefix), q(d.description) };
			det << "<h2>" + esc(d.code) + "</h2>" + para(d.description) + "<table>" + row("Title", esc(d.name)) + row("Prefix", code(d.prefix)) + row("Object", d.isObject ? "yes" : "") + "</table>";
		}
		_types->setData({ tr("Name"), tr("Title"), tr("Object"), tr("Prefix"), tr("Description") }, rows, det);
		_types->setColumnWidths({ 160, 180, 70, 80 });
	}
	// ── wares
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& w : s.wares)
		{
			rows << QStringList{ q(w.code), q(w.name), q(w.description) };
			det << "<h2>" + esc(w.name) + "</h2>" + para(w.description) + "<table>" + row("Code", code(w.code)) + "</table>";
		}
		_wares->setData({ tr("Code"), tr("Name"), tr("Description") }, rows, det);
		_wares->setColumnWidths({ 220, 260 });
	}
	// ── parameter types
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& p : s.parDefs)
		{
			rows << QStringList{ q(p.code), q(p.name), q(p.accepts), q(p.description) };
			det << "<h2>" + esc(p.name) + "</h2>" + para(p.description) + "<table>" + row("Code", code(p.code)) + row("Accepts", esc(p.accepts)) + "</table>";
		}
		_pardefs->setData({ tr("Code"), tr("Name"), tr("Accepts"), tr("Description") }, rows, det);
		_pardefs->setColumnWidths({ 160, 200, 260 });
	}
	// ── macros
	{
		QList<QStringList> rows; QStringList det;
		for (const auto& m : s.macros)
		{
			rows << QStringList{ q(m.name) + "(" + q(m.args) + ")", m.hasBlock ? tr("yes") : QString() };
			det << "<h2>" + esc(m.name) + "</h2><pre>" + esc(m.name + "(" + m.args + ")") + "</pre>" + (m.hasBlock ? "<p>Takes a block of commands.</p>" : "");
		}
		_macros->setData({ tr("Macro"), tr("Block") }, rows, det);
		_macros->setColumnWidths({ 420 });
	}
	refilter();
	for (auto* t : _all) t->selectFirst();
}

void ViewPage::setCurrentTab(const QString& name)
{
	for (int i = 0; i < _tabs->count(); i++)
		if (_tabs->tabText(i).compare(name, Qt::CaseInsensitive) == 0) _tabs->setCurrentIndex(i);
}
void ViewPage::setSearch(const QString& text) { _search->setText(text); }

void ViewPage::refilter()
{
	if (!_snap) return;
	for (auto* t : _all) t->applyFilter(_search->text());
	updateCounts();
}

void ViewPage::updateCounts()
{
	const auto& s = *_snap;
	QString game = q(s.gameName.empty() ? s.gameId : s.gameName);
	_info->setText(tr("%1 - %2 commands, %3 constants, %4 properties, %5 scripts, %6 data types, %7 wares. Showing %8 of %9 in this list.")
		.arg(game).arg(s.commands.size()).arg(s.constants.size()).arg(s.properties.size()).arg(s.scripts.size()).arg(s.dataTypes.size()).arg(s.wares.size())
		.arg([this] { auto* w = _tabs->currentWidget(); for (auto* t : _all) if (t == w || w->isAncestorOf(t)) return t->visibleCount(); return 0; }())
		.arg([this] { auto* w = _tabs->currentWidget(); for (auto* t : _all) if (t == w || w->isAncestorOf(t)) return t->totalCount(); return 0; }()));
}
