#include "ScriptViewer.h"
#include "LibBridge.h"
#include <QDialog>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QMimeData>
#include <QDir>
#include <QHBoxLayout>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QXmlStreamReader>

namespace scriptviewer
{
namespace
{
QString esc(const QString& s)
{
	QString o = s.toHtmlEscaped();
	o.replace(QChar(0xA0), "&nbsp;").replace(' ', "&nbsp;").replace('\t', "&nbsp;&nbsp;&nbsp;&nbsp;");
	return o;
}

// the plain value of a top level element such as <name> or <description>
QString field(const QString& xml, const QString& tag)
{
	QXmlStreamReader r(xml);
	while (!r.atEnd())
	{
		r.readNext();
		if (r.isStartElement() && r.name() == tag) return r.readElementText().trimmed();
	}
	return QString();
}
}

// Colours of the game's own stylesheet (x2script.xsl): black page, dark grey source block, blue line numbers, cyan interrupt marks,
// grey indent bars, dark green values and black comments
QString sourceTextHtml(const QString& xml)
{
	QXmlStreamReader r(xml);
	bool inSource = false, found = false;
	int lineNo = 0;
	QString html, line, flag;
	bool inComment = false;
	while (!r.atEnd())
	{
		r.readNext();
		if (r.isStartElement())
		{
			const QStringView n = r.name();
			if (n == u"sourcetext") { inSource = true; found = true; }
			else if (inSource && n == u"line")
			{
				line.clear(); inComment = false;
				flag = r.attributes().value("interruptable").toString();
				QString ind = r.attributes().value("indent").toString();
				ind.replace(QChar(0xA0), '|');   // the stylesheet shows the indent as bars
				if (!ind.isEmpty()) line = QString("<font color=\"#777777\"><b>%1</b></font>").arg(esc(ind));
			}
			else if (inSource && n == u"comment") inComment = true;
			else if (inSource && n == u"call")
				line += QString("'<u>%1</u>'").arg(esc(r.readElementText(QXmlStreamReader::IncludeChildElements)));
			else if (inSource && (n == u"text" || n == u"var"))
			{
				const QString txt = esc(r.readElementText(QXmlStreamReader::IncludeChildElements));
				if (inComment) line += QString("<font color=\"#000000\"><b>%1</b></font>").arg(txt);
				else if (n == u"var") line += QString("<font color=\"#006400\"><b>%1</b></font>").arg(txt);
				else line += txt;
			}
		}
		else if (r.isEndElement())
		{
			const QStringView n = r.name();
			if (n == u"sourcetext") inSource = false;
			else if (inSource && n == u"comment") inComment = false;
			else if (inSource && n == u"line")
			{
				const QString num = QString("%1").arg(++lineNo, 3, 10, QChar('0'));
				html += QString("<tr><td nowrap><font color=\"#0000ff\"><b>%1&nbsp;</b></font><font color=\"#00ffff\"><b>%2</b></font>&nbsp;%3</td></tr>")
					.arg(num, flag.isEmpty() ? QString("&nbsp;") : esc(flag), line.isEmpty() ? QString("&nbsp;") : line);
			}
		}
	}
	if (!found || lineNo == 0) return QString();
	return QString("<table cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" bgcolor=\"#a9a9a9\" style=\"font-family:monospace;\">%1</table>").arg(html);
}

// the whole page as the game's stylesheet lays it out: title, version, description, arguments, source text
static QString pageHtml(const QString& xml, const QString& source)
{
	QString args;
	QXmlStreamReader r(xml);
	while (!r.atEnd())
	{
		r.readNext();
		if (r.isStartElement() && r.name() == u"argument")
		{
			const auto a = r.attributes();
			args += QString("<li>%1: %2 , %3 , '%4'</li>").arg(a.value("index").toString().toHtmlEscaped(), a.value("name").toString().toHtmlEscaped(), a.value("type").toString().toHtmlEscaped(), a.value("desc").toString().toHtmlEscaped());
		}
	}
	QString h = QString("<h1>Script %1</h1>Version: %2<br>for Script Engine Version: %3<br><h3>Description</h3>%4")
		.arg(field(xml, "name").toHtmlEscaped(), field(xml, "version").toHtmlEscaped(), field(xml, "engineversion").toHtmlEscaped(), field(xml, "description").toHtmlEscaped());
	if (!args.isEmpty()) h += "<h3>Arguments</h3><ul>" + args + "</ul>";
	h += "<h3>Source Text</h3>" + (source.isEmpty() ? QObject::tr("<p>This script has no source text.</p>") : source);
	return "<html><body bgcolor=\"#000000\" text=\"#ffffff\">" + h + "</body></html>";
}

QTabWidget* createView(QWidget* parent, const QString& file, QString* error)
{
	std::wstring w;
	if (!bridge::readCompiledScript(file.toStdWString(), w))
	{
		if (error) *error = QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(file));
		return nullptr;
	}
	const QString xml = QString::fromStdWString(w);
	const QString html = sourceTextHtml(xml);
	if (html.isEmpty() && !xml.contains("<script"))
	{
		if (error) *error = QObject::tr("%1 is not a compiled script").arg(QDir::toNativeSeparators(file));
		return nullptr;
	}
	auto* tabs = new QTabWidget(parent);
	auto* br = new QTextBrowser;
	br->setStyleSheet("QTextBrowser { background-color: black; color: white; }");
	br->setHtml(pageHtml(xml, html));
	br->setToolTip(QDir::toNativeSeparators(file));
	tabs->addTab(br, QObject::tr("Script"));
	auto* raw = new QPlainTextEdit;
	raw->setReadOnly(true);
	raw->setLineWrapMode(QPlainTextEdit::NoWrap);
	raw->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	raw->setPlainText(xml);
	tabs->addTab(raw, QObject::tr("XML"));
	return tabs;
}

bool show(QWidget* parent, const QString& file, QString* error)
{
	QTabWidget* tabs = createView(nullptr, file, error);
	if (!tabs) return false;
	auto* dlg = new QDialog(parent);
	dlg->setAttribute(Qt::WA_DeleteOnClose);
	dlg->setWindowTitle(QObject::tr("Compiled script - %1").arg(QFileInfo(file).fileName()));
	dlg->resize(900, 640);
	auto* lay = new QVBoxLayout(dlg);
	lay->addWidget(tabs, 1);
	auto* close = new QPushButton(QObject::tr("Close"));
	QObject::connect(close, &QPushButton::clicked, dlg, &QDialog::close);
	auto* row = new QHBoxLayout;
	row->addStretch(1); row->addWidget(close);
	lay->addLayout(row);
	dlg->show();
	return true;
}
}

// ── the tool page: open a compiled script from anywhere, or drop it on the page ──
ScriptViewPage::ScriptViewPage(QWidget* parent) : QWidget(parent)
{
	setAcceptDrops(true);
	auto* lay = new QVBoxLayout(this);
	auto* top = new QHBoxLayout;
	auto* openBtn = new QPushButton(tr("Open..."));
	_path = new QLabel;
	_path->setTextInteractionFlags(Qt::TextSelectableByMouse);
	top->addWidget(openBtn);
	top->addWidget(_path, 1);
	lay->addLayout(top);
	_view = new QVBoxLayout;
	lay->addLayout(_view, 1);
	_hint = new QLabel(tr("Drop a compiled script (.xml or .pck) here, or press Open.\n\nShows the script's source text the way the game's own viewer does."));
	_hint->setAlignment(Qt::AlignCenter);
	_hint->setObjectName("muted");
	_view->addWidget(_hint);
	connect(openBtn, &QPushButton::clicked, this, [this] {
		QSettings st;
		const QString f = QFileDialog::getOpenFileName(this, tr("Open compiled script"), st.value("scriptviewer/dir").toString(), tr("Compiled scripts (*.xml *.pck);;All files (*)"));
		if (f.isEmpty()) return;
		st.setValue("scriptviewer/dir", QFileInfo(f).absolutePath());
		open(f);
	});
}

bool ScriptViewPage::open(const QString& file)
{
	QString err;
	QTabWidget* tabs = scriptviewer::createView(this, file, &err);
	if (!tabs)
	{
		_hint->setText(err);
		_hint->show();
		return false;
	}
	delete _tabs;
	_tabs = tabs;
	_view->addWidget(_tabs, 1);
	_hint->hide();
	_path->setText(QDir::toNativeSeparators(file));
	return true;
}

void ScriptViewPage::dragEnterEvent(QDragEnterEvent* e) { if (e->mimeData()->hasUrls()) e->acceptProposedAction(); }
void ScriptViewPage::dropEvent(QDropEvent* e)
{
	for (const QUrl& u : e->mimeData()->urls())
		if (u.isLocalFile() && QFileInfo(u.toLocalFile()).isFile()) { open(u.toLocalFile()); break; }   // one script at a time
}
