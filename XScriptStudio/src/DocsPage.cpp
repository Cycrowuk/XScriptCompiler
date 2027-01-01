#include "DocsPage.h"
#include "LibBridge.h"

#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSplitter>
#include <QTextBrowser>
#include <QEvent>
#include <QPalette>
#include <QTextDocument>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace
{
	QString q(const std::string& s) { return QString::fromUtf8(s.data(), static_cast<int>(s.size())); }
	QString esc(const std::string& s) { return q(s).toHtmlEscaped(); }
	QString escq(const QString& s) { return s.toHtmlEscaped(); }
	QString enc(const QString& s) { return QString::fromLatin1(QUrl::toPercentEncoding(s)); }
	QString dec(const QString& s) { return QUrl::fromPercentEncoding(s.toLatin1()); }
	const int kUrlRole = Qt::UserRole + 1;
}

DocsPage::DocsPage(QWidget* parent) : QWidget(parent)
{
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(14, 12, 14, 10);
	auto* top = new QHBoxLayout;
	_back = new QPushButton(QStringLiteral("\u25C0"));
	_fwd = new QPushButton(QStringLiteral("\u25B6"));
	_back->setFixedWidth(40); _fwd->setFixedWidth(40);
	_back->setToolTip(tr("Back")); _fwd->setToolTip(tr("Forward"));
	_search = new QLineEdit;
	_search->setPlaceholderText(tr("Search commands, constants and properties"));
	_search->setClearButtonEnabled(true);
	top->addWidget(_back);
	top->addWidget(_fwd);
	top->addWidget(_search, 1);
	v->addLayout(top);

	auto* split = new QSplitter(Qt::Horizontal);
	_nav = new QTreeWidget;
	_nav->setHeaderHidden(true);
	_nav->setUniformRowHeights(true);
	_view = new QTextBrowser;
	_view->setOpenLinks(false);
	_view->setOpenExternalLinks(false);
	split->addWidget(_nav);
	split->addWidget(_view);
	split->setStretchFactor(1, 1);
	split->setSizes({ 300, 900 });
	v->addWidget(split, 1);

	_timer = new QTimer(this);
	_timer->setSingleShot(true);
	_timer->setInterval(250);
	connect(_timer, &QTimer::timeout, this, &DocsPage::runSearch);
	connect(_search, &QLineEdit::textChanged, this, [this] { _timer->start(); });
	connect(_nav, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it) { onNav(it); });
	connect(_nav, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) { if (it) onNav(it); });
	connect(_view, &QTextBrowser::anchorClicked, this, &DocsPage::onLink);
	connect(_back, &QPushButton::clicked, this, &DocsPage::back);
	connect(_fwd, &QPushButton::clicked, this, &DocsPage::forward);

	loadGuide();
	buildNav();
	navigate("xs:page/overview");
}

// ── guide (bundled README) ──────────────────────────────────────────────────────────────────────
void DocsPage::loadGuide()
{
	_guide.clear();
	QFile f(":/guide.md");
	if (!f.open(QIODevice::ReadOnly)) return;
	const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
	bool fence = false;
	GuideTopic cur{ tr("Introduction"), 2, QString() };
	auto flush = [&] { if (!cur.title.isEmpty() && !cur.body.trimmed().isEmpty()) _guide.push_back(cur); };
	static const QRegularExpression head("^(#{2,3}) +(.+?) *$");
	for (const QString& l : lines)
	{
		if (l.startsWith("```")) fence = !fence;
		auto m = fence ? QRegularExpressionMatch() : head.match(l);
		if (m.hasMatch())
		{
			flush();
			cur = { m.captured(2), static_cast<int>(m.captured(1).size()), QString() };
		}
		else cur.body += l + '\n';
	}
	flush();
}

// ── data ────────────────────────────────────────────────────────────────────────────────────────
void DocsPage::setSnapshot(std::shared_ptr<const bridge::DataSnapshot> snap, const QString& file)
{
	_snap = snap;
	_file = file;
	_cmdById.clear(); _cmdsByCategory.clear(); _constsByGroup.clear();
	if (_snap)
	{
		for (size_t i = 0; i < _snap->commands.size(); i++)
		{
			const auto& c = _snap->commands[i];
			_cmdById[c.id] = static_cast<int>(i);
			for (unsigned cat : c.categories) _cmdsByCategory[cat].append(static_cast<int>(i));
		}
		for (size_t i = 0; i < _snap->constants.size(); i++) _constsByGroup[q(_snap->constants[i].group)].append(static_cast<int>(i));
	}
	buildNav();
	navigate("xs:page/overview", false);
	_history.clear(); _histPos = -1;
	_history << "xs:page/overview"; _histPos = 0;
	_back->setEnabled(false); _fwd->setEnabled(false);
}

void DocsPage::buildNav()
{
	_nav->blockSignals(true);
	_nav->clear();
	auto add = [&](QTreeWidgetItem* parent, const QString& text, const QString& url) {
		auto* it = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(_nav);
		it->setText(0, text);
		it->setData(0, kUrlRole, url);
		return it;
	};
	add(nullptr, tr("Overview"), "xs:page/overview");

	auto* guide = add(nullptr, tr("Language guide"), "xs:page/guide");
	QTreeWidgetItem* lastTop = guide;
	for (size_t i = 0; i < _guide.size(); i++)
	{
		const auto& t = _guide[i];
		QTreeWidgetItem* parent = t.level == 3 ? lastTop : guide;
		auto* it = add(parent, t.title, QString("xs:guide/%1").arg(i));
		if (t.level == 2) lastTop = it;
	}

	if (_snap)
	{
		auto* cmds = add(nullptr, tr("Commands (%1)").arg(_snap->commands.size()), "xs:page/commands");
		QHash<unsigned, QTreeWidgetItem*> items;
		for (const auto& c : _snap->categories)
			items[c.id] = add(nullptr, QString("%1 (%2)").arg(q(c.name)).arg(c.count), QString("xs:cat/%1").arg(c.id));
		for (const auto& c : _snap->categories)
		{
			QTreeWidgetItem* it = items[c.id];
			QTreeWidgetItem* parent = c.parent ? items.value(c.parent, nullptr) : nullptr;
			if (parent) { _nav->invisibleRootItem()->removeChild(it); parent->addChild(it); }
			else { _nav->invisibleRootItem()->removeChild(it); cmds->addChild(it); }
		}
		auto* cons = add(nullptr, tr("Constants (%1)").arg(_snap->constants.size()), "xs:page/constants");
		QStringList groups = _constsByGroup.keys();
		groups.sort(Qt::CaseInsensitive);
		for (const QString& g : groups) add(cons, QString("%1 (%2)").arg(g.isEmpty() ? tr("(none)") : g).arg(_constsByGroup[g].size()), "xs:cg/" + enc(g));
		add(nullptr, tr("Properties (%1)").arg(_snap->properties.size()), "xs:page/properties");
		add(nullptr, tr("Scripts (%1)").arg(_snap->scripts.size()), "xs:page/scripts");
		add(nullptr, tr("Data types (%1)").arg(_snap->dataTypes.size()), "xs:page/datatypes");
		add(nullptr, tr("Parameter types (%1)").arg(_snap->parDefs.size()), "xs:page/pardefs");
		add(nullptr, tr("Wares (%1)").arg(_snap->wares.size()), "xs:page/wares");
		add(nullptr, tr("Macros (%1)").arg(_snap->macros.size()), "xs:page/macros");
	}
	_nav->topLevelItem(0)->setExpanded(true);
	_nav->blockSignals(false);
}

void DocsPage::onNav(QTreeWidgetItem* it)
{
	QString url = it->data(0, kUrlRole).toString();
	if (!url.isEmpty() && url != _current) navigate(url);
}

// ── navigation ──────────────────────────────────────────────────────────────────────────────────
void DocsPage::onLink(const QUrl& url)
{
	if (url.scheme() == "xs") navigate(url.toString());
	else if (url.scheme() == "http" || url.scheme() == "https") QDesktopServices::openUrl(url);
}

void DocsPage::navigate(const QString& url, bool addHistory)
{
	if (addHistory)
	{
		while (_history.size() > _histPos + 1) _history.removeLast();
		if (_history.isEmpty() || _history.last() != url) { _history << url; _histPos = _history.size() - 1; }
	}
	_current = url;
	_back->setEnabled(_histPos > 0);
	_fwd->setEnabled(_histPos + 1 < _history.size());

	const QString body = url.mid(3);   // after "xs:"
	const QString kind = body.section('/', 0, 0), arg = dec(body.section('/', 1));
	if (kind == "guide")
	{
		int i = arg.toInt();
		if (i >= 0 && i < static_cast<int>(_guide.size())) show(QString(), "# " + _guide[i].title + "\n\n" + _guide[i].body);
	}
	else if (kind == "cmd") { int i = _cmdById.value(arg.toUInt(), -1); if (i >= 0) show(pageCommand(i)); }
	else if (kind == "cat") show(pageCategory(arg.toUInt()));
	else if (kind == "cg") show(pageConstGroup(arg));
	else if (kind == "search") show(pageSearch(arg));
	else if (kind == "page")
	{
		if (arg == "overview") show(pageOverview());
		else if (arg == "guide")
		{
			QString h = header(tr("Language guide"));
			h += "<ul>";
			for (size_t i = 0; i < _guide.size(); i++) if (_guide[i].level == 2) h += QString("<li><a href='xs:guide/%1'>%2</a></li>").arg(i).arg(escq(_guide[i].title));
			show(h + "</ul>");
		}
		else show(pageList(arg));
	}
	_view->verticalScrollBar()->setValue(0);
}

void DocsPage::back() { if (_histPos > 0) { _histPos--; navigate(_history[_histPos], false); _back->setEnabled(_histPos > 0); _fwd->setEnabled(true); } }
void DocsPage::forward() { if (_histPos + 1 < _history.size()) { _histPos++; navigate(_history[_histPos], false); _back->setEnabled(_histPos > 0); _fwd->setEnabled(_histPos + 1 < _history.size()); } }

void DocsPage::search(const QString& text) { _search->setText(text); runSearch(); }
void DocsPage::runSearch()
{
	QString t = _search->text().trimmed();
	if (t.size() < 2) return;
	navigate("xs:search/" + enc(t));
}

void DocsPage::show(const QString& html, const QString& markdown)
{
	_view->document()->setDefaultStyleSheet(css());
	if (!markdown.isEmpty()) _view->setMarkdown(markdown);
	else _view->setHtml(html);
}

// ── pages ───────────────────────────────────────────────────────────────────────────────────────
QString DocsPage::css() const
{
	// the colours come from the current theme (palette), so the text is readable in every theme
	const QPalette p = palette();
	const QString text = p.color(QPalette::Text).name();
	const QString head = p.color(QPalette::Highlight).name();
	const QString headText = p.color(QPalette::HighlightedText).name();
	const QString link = p.color(QPalette::Link).name();
	const QString muted = p.color(QPalette::PlaceholderText).name();
	const bool dark = p.color(QPalette::Base).lightness() < 128;
	const QString codeBg = p.color(QPalette::Base).lighter(dark ? 150 : 100).darker(dark ? 100 : 106).name();
	return "body{font-family:sans-serif;font-size:10pt;color:" + text + "} h1,h2,h3{color:" + head + "} h2{margin-bottom:2px} a{color:" + link + ";text-decoration:none}"
		" code{background:" + codeBg + ";color:" + text + "} pre{background:" + codeBg + ";color:" + text + ";padding:6px}"
		" th{background:" + head + ";color:" + headText + ";text-align:left;padding:3px 8px} td{padding:3px 8px;color:" + text + "}"
		" .crumbs{color:" + muted + "} .muted{color:" + muted + "}";
}

void DocsPage::changeEvent(QEvent* e)
{
	QWidget::changeEvent(e);
	if ((e->type() == QEvent::PaletteChange || e->type() == QEvent::StyleChange) && _histPos >= 0 && _histPos < _history.size() && !_inRestyle)
	{
		_inRestyle = true;
		navigate(_history[_histPos], false);   // draw the page again with the new colours
		_inRestyle = false;
	}
}

QString DocsPage::header(const QString& title, const QString& crumbs) const
{
	return (crumbs.isEmpty() ? QString() : "<p class='crumbs'>" + crumbs + "</p>") + "<h1>" + escq(title) + "</h1>";
}

QString DocsPage::cmdLink(int index) const
{
	const auto& c = _snap->commands[index];
	return QString("<a href='xs:cmd/%1'>%2</a>").arg(c.id).arg(esc(c.name));
}

QString DocsPage::pageOverview() const
{
	QString h = header(_snap && !_snap->gameName.empty() ? q(_snap->gameName) + tr(" reference") : tr("XScript reference"));
	if (!_snap)
	{
		h += tr("<p>No data file is loaded yet. Open one on the <b>View Data</b> page (or build one) to browse the command reference here.</p>"
			"<p>The <a href='xs:page/guide'>language guide</a> works without one.</p>");
		return h;
	}
	h += tr("<p class='muted'>Generated from %1</p>").arg(escq(QFileInfo(_file).fileName()));
	h += "<table><tr>";
	struct T { QString label; size_t n; QString url; };
	QList<T> tiles = { { tr("Commands"), _snap->commands.size(), "xs:page/commands" }, { tr("Constants"), _snap->constants.size(), "xs:page/constants" },
		{ tr("Properties"), _snap->properties.size(), "xs:page/properties" }, { tr("Scripts"), _snap->scripts.size(), "xs:page/scripts" },
		{ tr("Data types"), _snap->dataTypes.size(), "xs:page/datatypes" }, { tr("Wares"), _snap->wares.size(), "xs:page/wares" } };
	for (const auto& t : tiles) h += QString("<td align='center'><a href='%1'><span style='font-size:20pt'>%2</span><br>%3</a></td>").arg(t.url).arg(t.n).arg(t.label);
	h += "</tr></table>";
	h += tr("<p>Browse commands by category on the left, search above, or read the <a href='xs:page/guide'>language guide</a>.</p>");
	return h;
}

QString DocsPage::categoryCrumbs(unsigned id) const
{
	QStringList parts;
	int guard = 0;
	while (id && guard++ < 32)
	{
		const bridge::CategoryInfo* ci = nullptr;
		for (const auto& c : _snap->categories) if (c.id == id) { ci = &c; break; }
		if (!ci) break;
		parts.prepend(QString("<a href='xs:cat/%1'>%2</a>").arg(ci->id).arg(esc(ci->name)));
		id = ci->parent;
	}
	parts.prepend("<a href='xs:page/commands'>" + tr("Commands") + "</a>");
	return parts.join(" &rsaquo; ");
}

QString DocsPage::pageCommand(int index) const
{
	const auto& c = _snap->commands[index];
	QString crumbs;
	if (!c.categories.empty()) crumbs = categoryCrumbs(c.categories.front());
	QString h = header(q(c.name), crumbs);
	h += "<pre>" + esc(c.signature) + "</pre>";
	if (!c.commandText.empty()) h += "<p><i>" + esc(c.commandText) + "</i></p>";
	if (!c.description.empty()) h += "<p>" + esc(c.description).replace("\n", "<br>") + "</p>";
	h += "<table>";
	auto row = [&](const QString& k, const QString& v) { if (!v.isEmpty()) h += "<tr><td class='muted'>" + k + "</td><td>" + v + "</td></tr>"; };
	row(tr("ID"), QString::number(c.id));
	row(tr("Kind"), c.kind == "object" ? tr("Object command on %1").arg(esc(c.refTypes)) : tr("Global command (%1)").arg(esc(c.group)));
	row(tr("Returns"), esc(c.returns));
	row(tr("Return style"), esc(c.returnStyle));
	QStringList al; for (auto& a : c.aliases) al << esc(a);
	row(tr("Aliases"), al.join(", "));
	h += "</table>";
	if (!c.args.empty())
	{
		h += "<h3>" + tr("Arguments") + "</h3><table border='1' cellspacing='0'><tr><th>#</th><th>" + tr("Type") + "</th><th>" + tr("Description") + "</th><th>" + tr("Constants") + "</th></tr>";
		for (size_t i = 0; i < c.args.size(); i++)
		{
			const auto& a = c.args[i];
			QString grp = a.constGroup.empty() ? QString() : QString("<a href='xs:cg/%1'>%2</a>").arg(enc(q(a.constGroup))).arg(esc(a.constGroup));
			h += QString("<tr><td>%1</td><td>%2</td><td>%3%4</td><td>%5</td></tr>").arg(i + 1).arg(esc(a.pardefName)).arg(esc(a.description)).arg(a.scriptCheck ? " <i>(script name)</i>" : "").arg(grp);
		}
		h += "</table>";
	}
	if (!c.example.empty()) h += "<h3>" + tr("Example") + "</h3><pre>" + esc(c.example) + "</pre>";
	QStringList cats;
	for (unsigned id : c.categories) for (const auto& ci : _snap->categories) if (ci.id == id) cats << QString("<a href='xs:cat/%1'>%2</a>").arg(ci.id).arg(esc(ci.name));
	if (!cats.isEmpty()) h += "<p><b>" + tr("Categories:") + "</b> " + cats.join(", ") + "</p>";
	QStringList props;
	for (const auto& p : _snap->properties)
		if (p.getterId == c.id || p.setterId == c.id) props << "<code>" + esc(p.name) + "</code>" + (p.getterId == c.id ? tr(" (getter)") : tr(" (setter)"));
	if (!props.isEmpty()) h += "<p><b>" + tr("Used by properties:") + "</b> " + props.join(", ") + "</p>";
	return h;
}

QString DocsPage::pageCategory(unsigned id) const
{
	const bridge::CategoryInfo* ci = nullptr;
	for (const auto& c : _snap->categories) if (c.id == id) { ci = &c; break; }
	if (!ci) return header(tr("Unknown category"));
	QString h = header(q(ci->name), categoryCrumbs(ci->parent));
	QString subs;
	for (const auto& c : _snap->categories) if (c.parent == id) subs += QString("<li><a href='xs:cat/%1'>%2</a> <span class='muted'>(%3)</span></li>").arg(c.id).arg(esc(c.name)).arg(c.total);
	if (!subs.isEmpty()) h += "<h3>" + tr("Sub-categories") + "</h3><ul>" + subs + "</ul>";
	QList<int> list = _cmdsByCategory.value(id);
	std::sort(list.begin(), list.end(), [&](int a, int b) { return QString::compare(q(_snap->commands[a].name), q(_snap->commands[b].name), Qt::CaseInsensitive) < 0; });
	h += "<h3>" + tr("Commands (%1)").arg(list.size()) + "</h3><table>";
	for (int i : list) h += "<tr><td>" + cmdLink(i) + "</td><td class='muted'>" + esc(_snap->commands[i].description.substr(0, 140)) + "</td></tr>";
	return h + "</table>";
}

QString DocsPage::pageConstGroup(const QString& group) const
{
	QString h = header(group.isEmpty() ? tr("Constants") : group, "<a href='xs:page/constants'>" + tr("Constants") + "</a>");
	const QList<int> list = _constsByGroup.value(group);
	if (!list.isEmpty() && !_snap->constants[list.front()].groupDesc.empty()) h += "<p>" + esc(_snap->constants[list.front()].groupDesc) + "</p>";
	h += "<table border='1' cellspacing='0'><tr><th>" + tr("Name") + "</th><th>" + tr("Value") + "</th><th>" + tr("Description") + "</th></tr>";
	for (int i : list)
	{
		const auto& c = _snap->constants[i];
		h += "<tr><td><code>" + esc(c.name) + "</code></td><td>" + esc(c.value) + "</td><td>" + esc(c.description) + "</td></tr>";
	}
	return h + "</table>";
}

QString DocsPage::pageList(const QString& kind) const
{
	if (!_snap) return pageOverview();
	QString h;
	auto table = [&](const QStringList& heads) { QString t = "<table border='1' cellspacing='0'><tr>"; for (auto& x : heads) t += "<th>" + x + "</th>"; return t + "</tr>"; };
	if (kind == "commands")
	{
		h = header(tr("Commands"));
		h += tr("<p>Pick a category on the left, or search. Top-level categories:</p><ul>");
		for (const auto& c : _snap->categories) if (!c.parent) h += QString("<li><a href='xs:cat/%1'>%2</a> <span class='muted'>(%3)</span></li>").arg(c.id).arg(esc(c.name)).arg(c.total);
		h += "</ul>";
	}
	else if (kind == "constants")
	{
		h = header(tr("Constants")) + "<ul>";
		QStringList groups = _constsByGroup.keys(); groups.sort(Qt::CaseInsensitive);
		for (const QString& g : groups) h += QString("<li><a href='xs:cg/%1'>%2</a> <span class='muted'>(%3)</span></li>").arg(enc(g)).arg(g.isEmpty() ? tr("(none)") : escq(g)).arg(_constsByGroup[g].size());
		h += "</ul>";
	}
	else if (kind == "properties")
	{
		h = header(tr("Properties")) + table({ tr("Property"), tr("Type"), tr("Access"), tr("Description") });
		for (const auto& p : _snap->properties)
		{
			QString get = _cmdById.contains(p.getterId) ? QString("<a href='xs:cmd/%1'>%2</a>").arg(p.getterId).arg(esc(p.name)) : esc(p.name);
			h += "<tr><td><code>" + get + "</code></td><td>" + esc(p.type) + "</td><td>" + (p.setter.empty() ? tr("read only") : tr("read / write")) + "</td><td>" + esc(p.description) + "</td></tr>";
		}
		h += "</table>";
	}
	else if (kind == "scripts")
	{
		h = header(tr("Scripts")) + table({ tr("Script"), tr("Description"), tr("Arguments"), tr("Returns") });
		for (const auto& s : _snap->scripts)
		{
			QStringList args; for (auto& a : s.args) args << (a.name.empty() ? esc(a.type) : esc(a.name) + ": " + esc(a.type));
			h += "<tr><td><code>" + esc(s.name) + "</code>" + (s.fromXs ? " <span class='muted'>.xs</span>" : "") + "</td><td>" + esc(s.description) + "</td><td>" + args.join(", ") + "</td><td>" + esc(s.returns) + "</td></tr>";
		}
		h += "</table>";
	}
	else if (kind == "datatypes")
	{
		h = header(tr("Data types")) + table({ tr("Name"), tr("Title"), tr("Object"), tr("Description") });
		for (const auto& d : _snap->dataTypes) h += "<tr><td><code>" + esc(d.code) + "</code></td><td>" + esc(d.name) + "</td><td>" + (d.isObject ? tr("yes") : QString()) + "</td><td>" + esc(d.description) + "</td></tr>";
		h += "</table>";
	}
	else if (kind == "pardefs")
	{
		h = header(tr("Parameter types")) + table({ tr("Code"), tr("Name"), tr("Accepts"), tr("Description") });
		for (const auto& p : _snap->parDefs) h += "<tr><td><code>" + esc(p.code) + "</code></td><td>" + esc(p.name) + "</td><td>" + esc(p.accepts) + "</td><td>" + esc(p.description) + "</td></tr>";
		h += "</table>";
	}
	else if (kind == "wares")
	{
		h = header(tr("Wares")) + table({ tr("Code"), tr("Name"), tr("Description") });
		for (const auto& w : _snap->wares) h += "<tr><td><code>" + esc(w.code) + "</code></td><td>" + esc(w.name) + "</td><td>" + esc(w.description) + "</td></tr>";
		h += "</table>";
	}
	else if (kind == "macros")
	{
		h = header(tr("Macros")) + "<ul>";
		for (const auto& m : _snap->macros) h += "<li><code>" + esc(m.name) + "(" + esc(m.args) + ")</code>" + (m.hasBlock ? tr(" - takes a block of commands") : QString()) + "</li>";
		h += "</ul>";
	}
	else h = pageOverview();
	return h;
}

QString DocsPage::pageSearch(const QString& text) const
{
	QString h = header(tr("Search: %1").arg(text));
	const QStringList terms = text.toLower().split(' ', Qt::SkipEmptyParts);
	auto all = [&](const QString& hay) { for (const QString& t : terms) if (!hay.contains(t)) return false; return true; };
	int total = 0;

	// language guide
	QString g;
	for (size_t i = 0; i < _guide.size(); i++)
		if (all((_guide[i].title + ' ' + _guide[i].body).toLower())) { g += QString("<li><a href='xs:guide/%1'>%2</a></li>").arg(i).arg(escq(_guide[i].title)); total++; }
	if (!g.isEmpty()) h += "<h3>" + tr("Language guide") + "</h3><ul>" + g + "</ul>";

	if (_snap)
	{
		QString c; int n = 0;
		// name matches first, then description matches
		for (int pass = 0; pass < 2 && n < 100; pass++)
			for (size_t i = 0; i < _snap->commands.size() && n < 100; i++)
			{
				const auto& cmd = _snap->commands[i];
				bool nameHit = all(q(cmd.name).toLower());
				if ((pass == 0) != nameHit) continue;
				if (pass == 1 && !all((q(cmd.name) + ' ' + q(cmd.description)).toLower())) continue;
				c += "<tr><td>" + cmdLink(static_cast<int>(i)) + "</td><td class='muted'>" + esc(cmd.group) + "</td><td class='muted'>" + esc(cmd.description.substr(0, 120)) + "</td></tr>";
				n++;
			}
		if (n) { h += "<h3>" + tr("Commands") + (n >= 100 ? tr(" (first 100)") : QString()) + "</h3><table>" + c + "</table>"; total += n; }

		QString k; n = 0;
		for (size_t i = 0; i < _snap->constants.size() && n < 100; i++)
		{
			const auto& co = _snap->constants[i];
			if (!all((q(co.name) + ' ' + q(co.description) + ' ' + q(co.group)).toLower())) continue;
			k += QString("<tr><td><code>%1</code></td><td>%2</td><td><a href='xs:cg/%3'>%4</a></td></tr>").arg(esc(co.name)).arg(esc(co.value)).arg(enc(q(co.group))).arg(esc(co.group));
			n++;
		}
		if (n) { h += "<h3>" + tr("Constants") + (n >= 100 ? tr(" (first 100)") : QString()) + "</h3><table>" + k + "</table>"; total += n; }

		QString p; n = 0;
		for (const auto& pr : _snap->properties)
			if (all((q(pr.name) + ' ' + q(pr.description)).toLower())) { p += "<tr><td><code>" + esc(pr.name) + "</code></td><td class='muted'>" + esc(pr.description) + "</td></tr>"; n++; }
		if (n) { h += "<h3>" + tr("Properties") + "</h3><table>" + p + "</table>"; total += n; }
	}
	if (!total) h += tr("<p>Nothing found.</p>");
	return h;
}
