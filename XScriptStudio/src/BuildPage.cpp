#include "BuildPage.h"
#include "BuildWorker.h"
#include "StepPanel.h"
#include "LibBridge.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QSignalBlocker>
#include "XsLocale.h"
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTabWidget>
#include <QThread>
#include <QUrl>
#include <QStyle>
#include <QVBoxLayout>

enum { PickFile, PickSaveFile, PickDir };

BuildPage::BuildPage(QWidget* parent) : QWidget(parent)
{
	auto* root = new QHBoxLayout(this);
	root->setContentsMargins(16, 16, 16, 16);
	auto* split = new QSplitter(Qt::Horizontal);
	root->addWidget(split);

	// ---------------- left: settings ----------------
	auto* left = new QWidget;
	auto* lv = new QVBoxLayout(left);
	lv->setContentsMargins(0, 0, 8, 0);

	auto* title = new QLabel(tr("Build data file"));
	title->setObjectName("pageTitle");
	lv->addWidget(title);
	auto* sub = new QLabel(tr("Builds the XScript data file (.dat) the compiler and the VS Code extension load, "
	                          "the same as <code>XScriptCompiler --builddata</code>."));
	sub->setWordWrap(true);
	sub->setObjectName("muted");
	lv->addWidget(sub);

	auto* files = new QGroupBox(tr("Files"));
	auto* ff = new QFormLayout(files);
	_gameXml = new QLineEdit;
	_gameXml->setPlaceholderText(tr("x3fl.xml - the game data definition"));
	_output = new QLineEdit;
	_output->setPlaceholderText(tr("XScript_X3FL.dat"));
	ff->addRow(tr("Game data XML"), pathRow(_gameXml, tr("Game data XML"), PickFile, tr("XML files (*.xml);;All files (*)")));
	ff->addRow(tr("Output data file"), pathRow(_output, tr("Output data file"), PickSaveFile, tr("XScript data (*.dat);;All files (*)")));
	_language = new QComboBox;
	_language->setToolTip(tr("Put the compiler's texts of a language file into the data file (they replace the texts of the game XML)."));
	fillLanguages(QString());
	ff->addRow(tr("Language texts"), _language);
	lv->addWidget(files);

	auto* game = new QGroupBox(tr("Game installation (optional)"));
	auto* gf = new QFormLayout(game);
	_gameDir = new QLineEdit;
	_gameDir->setPlaceholderText(tr("X3 game folder (the addon folder named in the game XML is added automatically)"));
	_gameMod = new QLineEdit;
	_gameMod->setPlaceholderText(tr("mod folder inside the game folder (optional)"));
	gf->addRow(tr("Game directory"), pathRow(_gameDir, tr("Game directory"), PickDir));
	gf->addRow(tr("Mod"), _gameMod);
	lv->addWidget(game);
	if (!bridge::hasGameArchiveSupport())
	{
		game->setEnabled(false);
		game->setToolTip(tr("This build of XScript Studio was made without the game archive reader (libspk). "
		                    "Game data is read from a Data folder next to the XML instead."));
		game->setTitle(tr("Game installation (not available in this build)"));
	}

	auto* scan = new QGroupBox(tr("Scripts"));
	auto* sl = new QVBoxLayout(scan);
	_scan = new QCheckBox(tr("Scan script files for arguments, return types and descriptions (--scan_scripts)"));
	sl->addWidget(_scan);
	auto* dirsRow = new QHBoxLayout;
	_scanDirs = new QListWidget;
	_scanDirs->setMinimumHeight(70);
	_scanDirs->setToolTip(tr("Folders scanned for .xs and compiled .xml scripts. <game directory>/scripts is added automatically."));
	dirsRow->addWidget(_scanDirs, 1);
	auto* dirBtns = new QVBoxLayout;
	_addDir = new QPushButton(tr("Add folder..."));
	_removeDir = new QPushButton(tr("Remove"));
	dirBtns->addWidget(_addDir);
	dirBtns->addWidget(_removeDir);
	dirBtns->addStretch();
	dirsRow->addLayout(dirBtns);
	sl->addLayout(dirsRow);
	_hint = new QLabel(tr("With a game directory, its scripts folder is scanned automatically."));
	_hint->setObjectName("muted");
	_hint->setWordWrap(true);
	sl->addWidget(_hint);
	lv->addWidget(scan);

	_verbose = new QCheckBox(tr("Verbose log (--verbose)"));
	lv->addWidget(_verbose);

	auto* cmdBox = new QGroupBox(tr("Equivalent command line"));
	auto* cl = new QHBoxLayout(cmdBox);
	_command = new QLineEdit;
	_command->setReadOnly(true);
	_command->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	auto* copy = new QPushButton(tr("Copy"));
	cl->addWidget(_command, 1);
	cl->addWidget(copy);
	lv->addWidget(cmdBox);

	auto* btnRow = new QHBoxLayout;
	_build = new QPushButton(tr("Build data file"));
	_build->setObjectName("primary");
	_build->setDefault(true);
	_build->setMinimumHeight(36);
	_openFolder = new QPushButton(tr("Open output folder"));
	btnRow->addWidget(_build, 1);
	btnRow->addWidget(_openFolder);
	lv->addLayout(btnRow);
	lv->addStretch();

	// ---------------- right: log / summary ----------------
	auto* right = new QWidget;
	auto* rv = new QVBoxLayout(right);
	rv->setContentsMargins(8, 0, 0, 0);
	_result = new QLabel(tr("Ready."));
	_result->setObjectName("resultBar");
	rv->addWidget(_result);
	_steps = new StepPanel;
	rv->addWidget(_steps);
	_tabs = new QTabWidget;
	_log = new QPlainTextEdit;
	_log->setReadOnly(true);
	_log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	_log->setLineWrapMode(QPlainTextEdit::NoWrap);
	_log->setMaximumBlockCount(20000);
	_summary = new QPlainTextEdit;
	_summary->setReadOnly(true);
	_summary->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	_summary->setLineWrapMode(QPlainTextEdit::NoWrap);
	_tabs->addTab(_log, tr("Log"));
	_tabs->addTab(_summary, tr("Data file summary"));
	rv->addWidget(_tabs, 1);

	split->addWidget(left);
	split->addWidget(right);
	split->setStretchFactor(0, 0);
	split->setStretchFactor(1, 1);
	split->setSizes({470, 600});
	left->setMinimumWidth(400);

	// ---------------- worker thread ----------------
	_thread = new QThread(this);
	_worker = new BuildWorker;
	_worker->moveToThread(_thread);
	connect(_thread, &QThread::finished, _worker, &QObject::deleteLater);
	connect(_worker, &BuildWorker::logLine, this, &BuildPage::onLogLine, Qt::QueuedConnection);
	connect(_worker, &BuildWorker::summaryLine, this, &BuildPage::onSummaryLine, Qt::QueuedConnection);
	connect(_worker, &BuildWorker::stepProgress, this, [this](const QString& id, const QString& title, int st, const QString& detail, double f, const QString& parent) { _steps->setStep(id, title, st, detail, f, parent); }, Qt::QueuedConnection);
	connect(_worker, &BuildWorker::finished, this, &BuildPage::onFinished, Qt::QueuedConnection);
	_thread->start();

	// ---------------- wiring ----------------
	connect(_language, &QComboBox::activated, this, [this](int i) {
		if (_language->itemData(i).toString() == "*")
		{
			const QString f = QFileDialog::getOpenFileName(this, tr("Language file"), QString(), tr("Language files (*.json);;All files (*)"));
			fillLanguages(f.isEmpty() ? QString() : QDir::toNativeSeparators(f));
		}
		onChanged();
	});
	for (QLineEdit* e : { _gameXml, _output, _gameDir, _gameMod })
		connect(e, &QLineEdit::textChanged, this, &BuildPage::onChanged);
	for (QCheckBox* c : { _scan, _verbose })
		connect(c, &QCheckBox::toggled, this, &BuildPage::onChanged);
	connect(_addDir, &QPushButton::clicked, this, &BuildPage::addScanDir);
	connect(_removeDir, &QPushButton::clicked, this, &BuildPage::removeScanDir);
	connect(_scanDirs, &QListWidget::itemSelectionChanged, this, &BuildPage::updateEnabled);
	connect(_build, &QPushButton::clicked, this, &BuildPage::startBuild);
	connect(_openFolder, &QPushButton::clicked, this, &BuildPage::openOutputFolder);
	connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(_command->text()); emit statusMessage(tr("Command line copied")); });

	// the game directory gets the addon folder named in the game XML (e.g. addon2) when it has none
	connect(_gameDir, &QLineEdit::editingFinished, this, &BuildPage::applyAddonFolder);
	connect(_gameXml, &QLineEdit::editingFinished, this, &BuildPage::applyAddonFolder);

	// a game XML picked first suggests an output name next to it
	connect(_gameXml, &QLineEdit::editingFinished, this, [this] {
		if (_output->text().trimmed().isEmpty() && QFileInfo::exists(resolve(_gameXml->text())))
		{
			QFileInfo fi(resolve(_gameXml->text()));
			_output->setText(QDir::toNativeSeparators(fi.absolutePath() + "/XScript_" + fi.completeBaseName().toUpper() + ".dat"));
		}
	});

	onChanged();
}

BuildPage::~BuildPage()
{
	_thread->quit();
	_thread->wait(3000);
}

QWidget* BuildPage::pathRow(QLineEdit* edit, const QString& title, int kind, const QString& filter)
{
	auto* w = new QWidget;
	auto* h = new QHBoxLayout(w);
	h->setContentsMargins(0, 0, 0, 0);
	auto* b = new QPushButton(tr("Browse..."));
	h->addWidget(edit, 1);
	h->addWidget(b);
	connect(b, &QPushButton::clicked, this, [=] {
		QString start = edit->text().isEmpty() ? QString() : QFileInfo(resolve(edit->text())).absolutePath();
		QString p;
		if (kind == PickFile) p = QFileDialog::getOpenFileName(this, title, start, filter);
		else if (kind == PickSaveFile) p = QFileDialog::getSaveFileName(this, title, edit->text().isEmpty() ? start : resolve(edit->text()), filter);
		else p = QFileDialog::getExistingDirectory(this, title, start);
		if (!p.isEmpty()) { edit->setText(QDir::toNativeSeparators(p)); edit->editingFinished(); }
	});
	return w;
}

QString BuildPage::resolve(const QString& path) const
{
	const QString p = expandAppDir(path.trimmed());
	if (p.isEmpty() || _base.isEmpty() || QFileInfo(p).isAbsolute()) return p;
	return QDir::cleanPath(_base + "/" + p);
}

void BuildPage::setBaseDir(const QString& dir) { _base = dir; }

BuildSettings BuildPage::settings() const
{
	BuildSettings s = rawSettings();
	s.gameXml = resolve(s.gameXml);
	s.output = resolve(s.output);
	s.gameDir = resolve(s.gameDir);
	for (QString& d : s.scanDirs) d = resolve(d);
	return s;
}

BuildSettings BuildPage::rawSettings() const
{
	BuildSettings s;
	s.gameXml = _gameXml->text().trimmed();
	s.output = _output->text().trimmed();
	s.gameDir = _gameDir->text().trimmed();
	s.gameMod = _gameMod->text().trimmed();
	s.scanScripts = _scan->isChecked();
	for (int i = 0; i < _scanDirs->count(); i++) s.scanDirs << _scanDirs->item(i)->text();
	s.verbose = _verbose->isChecked();
	s.languageFile = _language->currentData().toString() == "*" ? QString() : _language->currentData().toString();
	s.projectScanDirs = _implicitDirs;
	s.excludeFiles = _implicitExcludes;
	return s;
}

void BuildPage::setSettings(const BuildSettings& s)
{
	_loading = true;
	_gameXml->setText(s.gameXml);
	_output->setText(s.output);
	_gameDir->setText(s.gameDir);
	_gameMod->setText(s.gameMod);
	_scan->setChecked(s.scanScripts);
	_scanDirs->clear();
	_scanDirs->addItems(s.scanDirs);
	_verbose->setChecked(s.verbose);
	fillLanguages(s.languageFile);
	_loading = false;
	onChanged();
}

void BuildPage::setImplicit(const QStringList& scanDirs, const QStringList& excludes)
{
	_implicitDirs = scanDirs;
	_implicitExcludes = excludes;
	QString t = tr("With a game directory, its scripts folder is scanned automatically.");
	if (!scanDirs.isEmpty() || !excludes.isEmpty())
		t += tr("\nProject: %n script folder(s) are scanned too, skipping %1 library file(s).", "", scanDirs.size()).arg(excludes.size());
	_hint->setText(t);
	_loading = true;
	onChanged();
	_loading = false;   // refresh the command line preview
}

bool BuildPage::openProfile(const QString& file)
{
	BuildSettings s;
	QString err;
	if (!s.load(file, &err))
	{
		QMessageBox::warning(this, tr("Open build profile"), tr("Could not open %1:\n%2").arg(file, err));
		return false;
	}
	setSettings(s);
	emit statusMessage(tr("Opened %1").arg(QDir::toNativeSeparators(file)));
	return true;
}

bool BuildPage::saveProfile(const QString& file)
{
	QString err;
	if (!settings().save(file, &err))
	{
		QMessageBox::warning(this, tr("Save build profile"), tr("Could not save %1:\n%2").arg(file, err));
		return false;
	}
	emit statusMessage(tr("Saved %1").arg(QDir::toNativeSeparators(file)));
	return true;
}

void BuildPage::onChanged()
{
	_command->setText(settings().commandLine());
	updateEnabled();
	if (!_loading) emit profileChanged();
}

void BuildPage::updateEnabled()
{
	bool scan = _scan->isChecked();
	_scanDirs->setEnabled(scan);
	_addDir->setEnabled(scan);
	_removeDir->setEnabled(scan && !_scanDirs->selectedItems().isEmpty());
	_hint->setVisible(scan);
	_gameMod->setEnabled(!_gameDir->text().trimmed().isEmpty());

	QString why;
	bool ok = settings().isValid(&why);
	_build->setEnabled(ok && !_building);
	_build->setToolTip(ok ? QString() : why);
	_openFolder->setEnabled(!_output->text().trimmed().isEmpty());
}

void BuildPage::applyAddonFolder()
{
	QString xml = resolve(_gameXml->text());
	if (_gameDir->text().trimmed().isEmpty() || !QFileInfo::exists(xml)) return;
	QString addon = BuildSettings::readAddonFromXml(xml);
	bool changed = false;
	BuildSettings::withAddon(resolve(_gameDir->text()), addon, &changed);   // checked against the real folder
	if (changed)
	{
		// the addon folder is appended to the directory as it was typed, so a relative one stays relative
		QString dir = QDir::cleanPath(_gameDir->text().trimmed()) + "/" + addon.trimmed();
		if (!QFileInfo(_gameDir->text().trimmed()).isRelative()) dir = QDir::toNativeSeparators(dir);
		_gameDir->setText(dir);
		emit statusMessage(tr("Added the addon folder \"%1\" named in the game XML to the game directory").arg(addon));
	}
}

void BuildPage::addScanDir()
{
	QString start = _scanDirs->count() ? _scanDirs->item(_scanDirs->count() - 1)->text() : QString();
	QString d = QFileDialog::getExistingDirectory(this, tr("Folder containing scripts"), start);
	if (d.isEmpty()) return;
	d = QDir::toNativeSeparators(d);
	if (_scanDirs->findItems(d, Qt::MatchFixedString).isEmpty())
	{
		_scanDirs->addItem(d);
		onChanged();
	}
}

void BuildPage::removeScanDir()
{
	qDeleteAll(_scanDirs->selectedItems());
	onChanged();
}

void BuildPage::openOutputFolder()
{
	QFileInfo fi(resolve(_output->text()));
	QDir dir = fi.absoluteDir();
	if (!dir.exists()) { QMessageBox::information(this, tr("Open output folder"), tr("The output folder does not exist yet.")); return; }
	QDesktopServices::openUrl(QUrl::fromLocalFile(dir.absolutePath()));
}

void BuildPage::appendLog(const QString& text, const QString& kind)
{
	QString color;
	if (kind == "error") color = "#d32f2f";
	else if (kind == "warn") color = "#b26a00";
	else if (kind == "ok") color = "#2d6a4f";
	else if (kind == "head") color = "#0152d7";
	QString html = text.toHtmlEscaped();
	html.replace('\t', "&nbsp;&nbsp;&nbsp;&nbsp;");
	html.replace("  ", "&nbsp;&nbsp;");
	if (!color.isEmpty())
		html = QString("<span style=\"color:%1;%2\">%3</span>").arg(color, kind == "head" || kind == "ok" || kind == "error" ? "font-weight:600;" : "", html);
	_log->appendHtml("<span style=\"white-space:pre\">" + html + "</span>");
	_log->verticalScrollBar()->setValue(_log->verticalScrollBar()->maximum());
}

void BuildPage::showSummaryTab() { _tabs->setCurrentWidget(_summary); }

void BuildPage::startBuildNoPrompt()
{
	_noPrompt = true;
	startBuild();
	_noPrompt = false;
}

void BuildPage::startBuild()
{
	if (_building) return;
	BuildSettings s = settings();
	QString why;
	if (!s.isValid(&why)) { QMessageBox::warning(this, tr("Build data file"), why); return; }
	QStringList prepLog;
	if (_prepare)
	{
		QString xml, err;
		if (!_prepare(&xml, &err, &prepLog))
		{
			if (_noPrompt) { _log->clear(); appendLog(err, "error"); _lastOk = false; emit buildStateChanged(true); emit buildStateChanged(false); }
			else QMessageBox::warning(this, tr("Build data file"), err);
			return;
		}
		if (!xml.isEmpty()) s.gameXml = xml;   // built from the patched XML
		if (!s.isValid(&why)) { QMessageBox::warning(this, tr("Build data file"), why); return; }
	}

	QDir().mkpath(QFileInfo(s.output).absolutePath());
	if (QFileInfo::exists(s.output) && !_noPrompt)
	{
		auto r = QMessageBox::question(this, tr("Build data file"),
			tr("%1 already exists.\n\nReplace it?").arg(QDir::toNativeSeparators(s.output)));
		if (r != QMessageBox::Yes) return;
	}

	_log->clear();
	_summary->clear();
	_steps->clear();
	_warnings = 0;
	_tabs->setCurrentWidget(_log);
	appendLog(tr("[%1] %2").arg(QDateTime::currentDateTime().toString("hh:mm:ss"), s.commandLine()), "head");
	for (const QString& l : prepLog) appendLog(l, l.startsWith(tr("Warning")) ? "warn" : "");
	_building = true;
	_result->setText(tr("Building..."));
	_result->setProperty("state", "busy");
	_result->style()->unpolish(_result); _result->style()->polish(_result);
	updateEnabled();
	emit buildStateChanged(true);
	QApplication::setOverrideCursor(Qt::BusyCursor);
	QMetaObject::invokeMethod(_worker, [this, s] { _worker->run(s); }, Qt::QueuedConnection);
}

void BuildPage::onLogLine(const QString& text)
{
	QString kind;
	QString t = text.trimmed();
	if (t == "OK" || t.startsWith("Data file:") || t.startsWith("Script definitions written")) kind = "ok";
	else if (t.startsWith("Warning", Qt::CaseInsensitive)) { kind = "warn"; _warnings++; }
	else if (t.contains("FAILED") || t.startsWith("Error", Qt::CaseInsensitive) || t.contains("Syntax Error")) kind = "error";
	else if (t.startsWith("Building") || t.startsWith("Scanning")) kind = "head";
	appendLog(text, kind);
}

void BuildPage::onSummaryLine(const QString& text)
{
	_summary->appendPlainText(text);
}

void BuildPage::onFinished(bool ok)
{
	QApplication::restoreOverrideCursor();
	_building = false;
	_lastOk = ok;
	QString msg;
	if (ok)
	{
		QFileInfo fi(resolve(_output->text()));
		msg = tr("Built %1 (%2 KB)").arg(fi.fileName()).arg(fi.size() / 1024);
		if (_warnings) msg += tr(" - %n warning(s)", "", _warnings);
		appendLog(msg, "ok");
		_summary->moveCursor(QTextCursor::Start);
	}
	else
	{
		msg = tr("Build failed - see the log");
		appendLog(msg, "error");
	}
	_result->setText(msg);
	_result->setProperty("state", ok ? (_warnings ? "warn" : "ok") : "error");
	_result->style()->unpolish(_result); _result->style()->polish(_result);
	updateEnabled();
	emit buildStateChanged(false);
	emit statusMessage(msg);
	if (ok) emit dataBuilt(resolve(_output->text()));
}

// the drop down of the language texts for the data file: none, the languages of the locale folder, a chosen file, "Other file..."
void BuildPage::fillLanguages(const QString& selected)
{
	const QSignalBlocker blocker(_language);
	_language->clear();
	_language->addItem(tr("(none - the texts of the game XML)"), QString());
	for (const auto& l : xslocale::available())
		if (!l.path.isEmpty()) _language->addItem(l.flag, l.name, QDir::toNativeSeparators(l.path));
	int idx = selected.isEmpty() ? 0 : _language->findData(selected);
	if (idx < 0 && !selected.isEmpty()) { _language->addItem(QDir::toNativeSeparators(selected), selected); idx = _language->count() - 1; }
	_language->addItem(tr("Other file..."), QStringLiteral("*"));
	_language->setCurrentIndex(idx < 0 ? 0 : idx);
}
