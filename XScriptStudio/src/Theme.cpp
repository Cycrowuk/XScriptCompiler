#include "Theme.h"
#include <QApplication>
#include <QColor>
#include <QPalette>
#include <QSettings>

namespace theme
{
namespace
{
struct Colors
{
	const char* name;
	QString window, panel, border, border2, text, muted, input, button, tab, tabSel, accent, title, navSel, navText, disabled, primaryHover, primaryOff, highlight, highlightText, link;
	QString busyBg, busyFg, okBg, okFg, warnBg, warnFg, errBg, errFg;
	QString rowOkBg, rowOkFg, rowWarnBg, rowWarnFg, rowErrBg, rowErrFg, rowStaleFg, rowNowBg;   // script list rows
	QString headerA, headerB, headerC;   // the header bar: left, middle, right
	QString sepA, sepB, sepBorder, sepHover;
};

Colors builtinColors(const QString& n)
{
	static const Colors light = { "Light", "#f0f0f0", "#f4f6fb", "#dde3f0", "#c5cde0", "#1f2430", "#6b7280", "#ffffff", "#ffffff", "#eef1f8", "#ffffff", "#0152d7", "#0f3460", "#0f3460", "#ffffff", "#9aa3b5", "#0f3460", "#aab6d3", "#0152d7", "#ffffff", "#0152d7",
		"#e8f4fd", "#0f3460", "#e3f4ea", "#2d6a4f", "#fff8e1", "#8a5a00", "#fdeaea", "#b3261e", "#e6e8ec", "#cfd3d9", "#b8bdc5", "#b9c7e6" };
	static const Colors dark = { "Dark", "#1e1f24", "#24262d", "#363a45", "#444956", "#e4e6ee", "#9096a6", "#16171b", "#2d3039", "#2a2d35", "#1e1f24", "#4c8dff", "#8ab4ff", "#2f4f8f", "#ffffff", "#6b7183", "#3a6fd0", "#3a4560", "#2f5fb8", "#ffffff", "#7aa7ff",
		"#1f3350", "#a8c8ff", "#1d3a2b", "#7fd6a0", "#40351a", "#f0c46a", "#442424", "#ff8f87", "#2a2c33", "#383b45", "#454957", "#3b4a70" };
	static const Colors midnight = { "Midnight", "#0f1626", "#131c30", "#243252", "#2f4068", "#dbe4f7", "#8794b3", "#0a101d", "#1a2540", "#16203a", "#0f1626", "#35a0ff", "#79c0ff", "#1b4b8c", "#ffffff", "#5c6a8c", "#1f7fd6", "#2a3c63", "#1b4b8c", "#ffffff", "#6cb6ff",
		"#12304f", "#9bd0ff", "#12372a", "#75d9a0", "#3b3217", "#f0c46a", "#43202a", "#ff8f98", "#18213a", "#232f4e", "#2f4068", "#2a4272" };
	static const Colors sand = { "Sand", "#efe9dc", "#f6f1e6", "#ddd2bb", "#cbbd9f", "#3b3326", "#7a6f5c", "#fffdf8", "#fffdf8", "#ede4d0", "#fffdf8", "#b4570a", "#7a3b05", "#7a3b05", "#ffffff", "#a89c82", "#7a3b05", "#d8c3a3", "#b4570a", "#ffffff", "#b4570a",
		"#f3ead2", "#7a3b05", "#e5efd9", "#3f6b2a", "#fff1cf", "#8a5a00", "#f8e0dc", "#a8321f", "#e4dac6", "#d4c8ae", "#c4b697", "#d9c7a0" };
	Colors c = n == "Dark" ? dark : n == "Midnight" ? midnight : n == "Sand" ? sand : light;
	const bool dk = n == "Dark" || n == "Midnight";
	c.rowOkBg = dk ? "#1d3a2b" : "#e3f4e6";    c.rowOkFg = dk ? "#7fd6a0" : "#15803d";
	c.rowWarnBg = dk ? "#4a3b1a" : "#fff1d6";  c.rowWarnFg = dk ? "#f0c46a" : "#a15c00";
	c.rowErrBg = dk ? "#4a2626" : "#fde8e8";   c.rowErrFg = dk ? "#ff8f87" : "#b3261e";
	c.rowStaleFg = dk ? "#9096a6" : "#6b7280"; c.rowNowBg = dk ? "#2a3f66" : "#e0ecff";
	c.headerA = "#1a1a2e"; c.headerB = "#0f3460"; c.headerC = "#009aea";
	return c;
}


struct RoleDef { const char* key; const char* label; QString Colors::* field; };
const QList<RoleDef>& roleDefs()
{
	static const QList<RoleDef> r = {
		{ "window", "Window background", &Colors::window }, { "panel", "Side panels", &Colors::panel }, { "text", "Text", &Colors::text }, { "muted", "Secondary text", &Colors::muted },
		{ "input", "Input fields", &Colors::input }, { "button", "Buttons", &Colors::button }, { "accent", "Accent (primary buttons, focus)", &Colors::accent }, { "title", "Headings", &Colors::title },
		{ "navSel", "Selected side item", &Colors::navSel }, { "highlight", "Selection", &Colors::highlight }, { "border", "Borders", &Colors::border }, { "border2", "Input borders", &Colors::border2 },
		{ "tab", "Tabs", &Colors::tab }, { "headerA", "Header bar - left", &Colors::headerA }, { "headerB", "Header bar - middle", &Colors::headerB }, { "headerC", "Header bar - right", &Colors::headerC },
		{ "rowOkBg", "Script OK - background", &Colors::rowOkBg }, { "rowOkFg", "Script OK - text", &Colors::rowOkFg }, { "rowWarnBg", "Script warning - background", &Colors::rowWarnBg }, { "rowWarnFg", "Script warning - text", &Colors::rowWarnFg },
		{ "rowErrBg", "Script error - background", &Colors::rowErrBg }, { "rowErrFg", "Script error - text", &Colors::rowErrFg }, { "rowStaleFg", "Script changed - text", &Colors::rowStaleFg }, { "rowNowBg", "Script compiling - background", &Colors::rowNowBg },
		{ "okBg", "Success bar - background", &Colors::okBg }, { "okFg", "Success bar - text", &Colors::okFg }, { "warnBg", "Warning bar - background", &Colors::warnBg }, { "warnFg", "Warning bar - text", &Colors::warnFg },
		{ "errBg", "Error bar - background", &Colors::errBg }, { "errFg", "Error bar - text", &Colors::errFg } };
	return r;
}

QString customBase(const QString& n)   // the built-in theme a custom theme was made from ("" for the built-in ones)
{
	return QSettings().value(QString("ui/colors/%1/base").arg(n)).toString();
}

Colors baseColors(const QString& n)
{
	const QString b = customBase(n);
	return builtinColors(b.isEmpty() ? n : b);
}

QString g_current = "Light";
theme::ProjectTheme g_proj;

Colors colors(const QString& n)
{
	Colors c = baseColors(n);
	QSettings st;
	const bool fromProject = theme::projectActive() && n == g_proj.name;
	if (!fromProject && customBase(n).isEmpty()) return c;   // the built-in themes are fixed
	for (const RoleDef& d : roleDefs())
	{
		const QString v = fromProject ? g_proj.colors.value(d.key) : st.value(QString("ui/colors/%1/%2").arg(n, d.key)).toString();
		if (QColor::isValidColorName(v)) c.*(d.field) = v;
	}
	return c;
}

QPalette paletteFor(const Colors& c)
{
	QPalette p;
	p.setColor(QPalette::Window, c.window);
	p.setColor(QPalette::WindowText, c.text);
	p.setColor(QPalette::Base, c.input);
	p.setColor(QPalette::AlternateBase, c.panel);
	p.setColor(QPalette::Text, c.text);
	p.setColor(QPalette::Button, c.button);
	p.setColor(QPalette::ButtonText, c.text);
	p.setColor(QPalette::BrightText, Qt::white);
	p.setColor(QPalette::Highlight, c.highlight);
	p.setColor(QPalette::HighlightedText, c.highlightText);
	p.setColor(QPalette::ToolTipBase, c.panel);
	p.setColor(QPalette::ToolTipText, c.text);
	p.setColor(QPalette::PlaceholderText, c.muted);
	p.setColor(QPalette::Link, c.link);
	p.setColor(QPalette::LinkVisited, c.link);
	p.setColor(QPalette::Light, QColor(c.border).lighter(120));
	p.setColor(QPalette::Mid, c.border2);
	p.setColor(QPalette::Dark, QColor(c.border2).darker(130));
	p.setColor(QPalette::Shadow, Qt::black);
	for (QPalette::ColorRole r : { QPalette::WindowText, QPalette::Text, QPalette::ButtonText })
		p.setColor(QPalette::Disabled, r, c.disabled);
	return p;
}

QString sheetFor(const Colors& c)
{
	QString s = QStringLiteral(R"(
#headerBar { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 @headerA, stop:0.38 @headerB, stop:0.78 @headerMix, stop:1 @headerC); }
#headerTitle { color:white; font-size:18px; font-weight:700; padding-left:6px; }
#headerVersion { color:rgba(255,255,255,0.75); padding-left:8px; }
#sideNav { background:@panel; border-right:1px solid @border; padding-top:8px; outline:0; }
#sideNav::item { padding:10px 16px; color:@text; }
#sideNav::item:selected { background:@navSel; color:@navText; border-left:3px solid #e8b84b; }
#sideNav::item:disabled { color:@disabled; }
#pageTitle { font-size:20px; font-weight:700; color:@title; }
#muted { color:@muted; }
QGroupBox { font-weight:600; border:1px solid @border; border-radius:6px; margin-top:12px; padding:10px 8px 8px 8px; }
QGroupBox::title { subcontrol-origin:margin; left:10px; padding:0 4px; color:@title; }
QPushButton { padding:5px 12px; border:1px solid @border2; border-radius:5px; background:@button; color:@text; }
QPushButton:hover:enabled { border-color:@accent; }
QPushButton:disabled { color:@disabled; }
QPushButton#primary { background:@accent; color:white; border:1px solid @accent; font-weight:600; }
QPushButton#primary:hover:enabled { background:@primaryHover; }
QPushButton#primary:disabled { background:@primaryOff; border-color:@primaryOff; color:white; }
QLineEdit, QListWidget, QPlainTextEdit { border:1px solid @border2; border-radius:4px; padding:3px; background:@input; color:@text; }
QLineEdit:focus, QPlainTextEdit:focus { border-color:@accent; }
QTabWidget::pane { border:1px solid @border; border-radius:4px; }
QTabBar::tab { padding:6px 14px; background:@tab; color:@text; border:1px solid @border; border-bottom:none; border-top-left-radius:4px; border-top-right-radius:4px; }
QTabBar::tab:selected { background:@tabSel; color:@title; font-weight:600; }
#resultBar { padding:6px 10px; border-radius:4px; background:@tab; color:@text; font-weight:600; }
#resultBar[state="busy"] { background:@busyBg; color:@busyFg; }
#resultBar[state="ok"] { background:@okBg; color:@okFg; }
#resultBar[state="warn"] { background:@warnBg; color:@warnFg; }
#resultBar[state="error"] { background:@errBg; color:@errFg; }
QMainWindow::separator:horizontal { height: 8px; margin: 0; background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 @sepA, stop:1 @sepB); border-top: 1px solid @sepBorder; border-bottom: 1px solid @sepBorder; }
QMainWindow::separator:horizontal:hover { background: @sepHover; }
QMenu { background:palette(window); color:palette(window-text); border:1px solid @border2; padding:3px 0; }
QMenu::item { padding:4px 26px 4px 26px; background:transparent; }
QMenu::item:selected { background:palette(highlight); color:palette(highlighted-text); }
QMenu::item:disabled { color:@disabled; background:transparent; }
QMenu::separator { height:1px; background:@border2; margin:4px 8px; }
QMenu::indicator { left:6px; width:14px; height:14px; }
)");
	const QList<QPair<QString, QString>> t = {
		{ "@panel", c.panel }, { "@border2", c.border2 }, { "@border", c.border }, { "@navSel", c.navSel }, { "@navText", c.navText }, { "@text", c.text }, { "@disabled", c.disabled },
		{ "@title", c.title }, { "@muted", c.muted }, { "@button", c.button }, { "@accent", c.accent }, { "@primaryHover", c.primaryHover }, { "@primaryOff", c.primaryOff },
		{ "@input", c.input }, { "@tabSel", c.tabSel }, { "@tab", c.tab }, { "@busyBg", c.busyBg }, { "@busyFg", c.busyFg }, { "@okBg", c.okBg }, { "@okFg", c.okFg },
		{ "@warnBg", c.warnBg }, { "@warnFg", c.warnFg }, { "@errBg", c.errBg }, { "@errFg", c.errFg },
		{ "@sepA", c.sepA }, { "@sepBorder", c.sepBorder }, { "@sepB", c.sepB }, { "@sepHover", c.sepHover } };
	QColor b(c.headerB), e(c.headerC);
	const QString mix = QColor::fromRgb((b.red() * 2 + e.red()) / 3, (b.green() * 2 + e.green()) / 3, (b.blue() * 2 + e.blue()) / 3).name();
	for (const auto& kv : t) s.replace(kv.first, kv.second);
	s.replace("@headerMix", mix).replace("@headerA", c.headerA).replace("@headerB", c.headerB).replace("@headerC", c.headerC);
	return s;
}
}

QStringList builtinNames() { return { "Light", "Dark", "Midnight", "Sand" }; }

QStringList customNames()
{
	QSettings st;
	st.beginGroup("ui/colors");
	QStringList r;
	for (const QString& g : st.childGroups()) if (st.contains(g + "/base") && !builtinNames().contains(g)) r << g;
	st.endGroup();
	r.sort(Qt::CaseInsensitive);
	return r;
}

QStringList names() { return builtinNames() + customNames(); }

bool isCustom(const QString& n) { return !builtinNames().contains(n) && names().contains(n); }

QString rootTheme(const QString& n)
{
	if (builtinNames().contains(n)) return n;
	const QString b = customBase(n);
	return builtinNames().contains(b) ? b : QStringLiteral("Light");
}

bool createCustom(const QString& name, const QString& from)
{
	const QString n = name.trimmed();
	if (n.isEmpty() || n.contains('/') || n.contains('\\') || n == "base" || names().contains(n, Qt::CaseInsensitive)) return false;
	const Colors c = colors(from);
	QSettings st;
	st.setValue(QString("ui/colors/%1/base").arg(n), rootTheme(from));
	for (const RoleDef& d : roleDefs()) st.setValue(QString("ui/colors/%1/%2").arg(n, d.key), QColor(c.*(d.field)).name());
	return true;
}

void removeCustom(const QString& n)
{
	if (isCustom(n)) QSettings().remove(QString("ui/colors/%1").arg(n));
}

bool isDark() { return qApp->palette().color(QPalette::Window).lightness() < 128; }

QString current()
{
	const QString n = QSettings().value("ui/theme", "Light").toString();
	return names().contains(n) ? n : QStringLiteral("Light");
}

void store(const QString& name) { QSettings().setValue("ui/theme", name); }

void apply(const QString& name)
{
	g_current = names().contains(name) ? name : QStringLiteral("Light");
	const Colors c = colors(g_current);
	qApp->setPalette(paletteFor(c));
	qApp->setStyleSheet(sheetFor(c));
}

void applyStored() { apply(projectActive() ? g_proj.name : current()); }
}

namespace theme
{
ProjectTheme project() { return g_proj; }
bool useProject() { return QSettings().value("ui/useProjectTheme", true).toBool(); }
void setUseProject(bool on) { QSettings().setValue("ui/useProjectTheme", on); }
bool projectActive() { return g_proj.open && g_proj.enabled && useProject() && names().contains(g_proj.name); }
void setProject(const ProjectTheme& p) { g_proj = p; applyStored(); }
QColor color(const QString& themeName, const QMap<QString, QString>& changes, const QString& key)
{
	const QString v = changes.value(key);
	if (QColor::isValidColorName(v)) return QColor(v);
	return defaultColor(themeName, key);
}

QList<Role> roles()
{
	QList<Role> r;
	for (const RoleDef& d : roleDefs()) r.append({ d.key, QObject::tr(d.label) });
	return r;
}

static const RoleDef* findRole(const QString& key)
{
	for (const RoleDef& d : roleDefs()) if (key == d.key) return &d;
	return nullptr;
}

QColor defaultColor(const QString& themeName, const QString& key)
{
	const RoleDef* d = findRole(key);
	return d ? QColor(baseColors(themeName).*(d->field)) : QColor();
}

QColor color(const QString& key)
{
	const RoleDef* d = findRole(key);
	return d ? QColor(colors(g_current).*(d->field)) : QColor();
}

QColor color(const QString& themeName, const QString& key)
{
	const RoleDef* d = findRole(key);
	return d ? QColor(colors(themeName).*(d->field)) : QColor();
}

bool hasOverride(const QString& themeName, const QString& key) { return QSettings().contains(QString("ui/colors/%1/%2").arg(themeName, key)); }
void setOverride(const QString& themeName, const QString& key, const QColor& c) { QSettings().setValue(QString("ui/colors/%1/%2").arg(themeName, key), c.name()); }
void clearOverride(const QString& themeName, const QString& key) { QSettings().remove(QString("ui/colors/%1/%2").arg(themeName, key)); }
void clearOverrides(const QString& themeName) { QSettings().remove(QString("ui/colors/%1").arg(themeName)); }

QMap<QString, QVariant> snapshotOverrides()
{
	QSettings st;
	QMap<QString, QVariant> m;
	st.beginGroup("ui/colors");
	for (const QString& k : st.allKeys()) m.insert(k, st.value(k));
	st.endGroup();
	return m;
}

void restoreOverrides(const QMap<QString, QVariant>& m)
{
	QSettings st;
	st.remove("ui/colors");
	for (auto it = m.constBegin(); it != m.constEnd(); ++it) st.setValue("ui/colors/" + it.key(), it.value());
}
}
