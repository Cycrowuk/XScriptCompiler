#include "MainWindow.h"
#include "BuildPage.h"
#include "DocsPage.h"
#include "LibBridge.h"
#include "ViewPage.h"
#include "XmlEditorPage.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QActionGroup>
#include <QSet>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableWidget>
#include <QTabWidget>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

static const char* kProfileFilter = "XScript build profile (*.xsbuild);;All files (*)";
static const char* kProjectFilter = "XScript Studio project (*.xsproj);;All files (*)";

// ── ToolWindow ──────────────────────────────────────────────────────────────────────────────────
ToolWindow::ToolWindow(const QString& title, QWidget* page, const QString& settingsKey, QWidget* parent) : QMainWindow(parent), _key(settingsKey)
{
	setWindowTitle(title + " - XScript Studio");
	setCentralWidget(page);
	statusBar();
	resize(1150, 740);
	restoreGeometry(QSettings().value("window/" + _key).toByteArray());
}
void ToolWindow::saveGeometryNow() { QSettings().setValue("window/" + _key, saveGeometry()); }
void ToolWindow::bringToFront()
{
	if (isMinimized()) showNormal(); else show();
	raise();
	activateWindow();
}
void ToolWindow::closeEvent(QCloseEvent* e)
{
	if (canClose && !canClose()) { e->ignore(); return; }
	saveGeometryNow();
	e->accept();   // the window is only hidden (QMainWindow is not deleted on close)
}

// ── MainWindow ──────────────────────────────────────────────────────────────────────────────────
MainWindow::MainWindow()
{
	_build = new BuildPage;
	_view = new ViewPage;
	_xml = new XmlEditorPage;
	_docs = new DocsPage;
	_xml->setSettingsProvider([this] { return _build->settings(); });

	// Build Data, View Data and XML Editor share one window with a side bar; the documentation has its own window
	auto* dataRoot = new QWidget;
	auto* dh = new QHBoxLayout(dataRoot);
	dh->setContentsMargins(0, 0, 0, 0);
	dh->setSpacing(0);
	_dataNav = new QListWidget;
	_dataNav->setObjectName("sideNav");
	_dataNav->setFixedWidth(170);
	_dataNav->setFrameShape(QFrame::NoFrame);
	for (const QString& n : { tr("Build Data"), tr("View Data"), tr("XML Editor") })
	{
		auto* it = new QListWidgetItem(n);
		it->setSizeHint(QSize(150, 40));
		_dataNav->addItem(it);
	}
	_dataPages = new QStackedWidget;
	_dataPages->addWidget(_build);
	_dataPages->addWidget(_view);
	_dataPages->addWidget(_xml);
	dh->addWidget(_dataNav);
	dh->addWidget(_dataPages, 1);
	connect(_dataNav, &QListWidget::currentRowChanged, _dataPages, &QStackedWidget::setCurrentIndex);
	_dataNav->setCurrentRow(0);
	ToolWindow* dataWin = makeTool(BuildTool, tr("Data Tools"), dataRoot, "dataWindow");
	_tools[ViewTool] = _tools[XmlTool] = dataWin;
	makeTool(DocsTool, tr("Documentation"), _docs, "docsWindow");
	dataWin->canClose = [this] {
		if (_build->isBuilding()) { QMessageBox::information(_tools[BuildTool], tr("Build Data"), tr("A data file is still being built. Please wait for it to finish.")); return false; }
		return _xml->maybeSave();
	};

	buildUi();
	buildMenus();

	connect(_build, &BuildPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[BuildTool]->showStatus(t); });
	connect(_view, &ViewPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[ViewTool]->showStatus(t); });
	connect(_xml, &XmlEditorPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[XmlTool]->showStatus(t); });
	connect(_build, &BuildPage::profileChanged, this, &MainWindow::onBuildFormChanged);
	connect(_build, &BuildPage::dataBuilt, this, [this](const QString& f) { _view->loadFile(f, true); updateDataStatus(); });
	connect(_view, &ViewPage::snapshotChanged, this, [this] { _docs->setSnapshot(_view->snapshot(), _view->currentFile()); });

	loadLastSettings();
	{
		// without a project the tools behave like before: the XML and data file used last are opened
		QString x = _build->settings().gameXml;
		if (x.isEmpty() || !QFileInfo::exists(x)) x = QSettings().value("xml/lastFile").toString();
		if (!x.isEmpty() && QFileInfo::exists(x)) _xml->loadFile(x);
		const QString lastDat = QSettings().value("view/lastFile").toString();
		if (!lastDat.isEmpty() && QFileInfo::exists(lastDat)) _view->loadFile(lastDat, true);
	}
	rebuildRecentMenu();
	updateTitle();
	resize(1180, 720);
	restoreGeometry(QSettings().value("window/main").toByteArray());
}

ToolWindow* MainWindow::makeTool(Tool t, const QString& title, QWidget* page, const QString& key)
{
	_tools[t] = new ToolWindow(title, page, key, this);
	_tools[t]->setWindowFlag(Qt::Window, true);
	return _tools[t];
}

void MainWindow::showTool(Tool t)
{
	if (t != DocsTool) _dataNav->setCurrentRow(t == BuildTool ? 0 : t == ViewTool ? 1 : 2);
	_tools[t]->bringToFront();
}

void MainWindow::setProjectTab(int index) { if (_projTabs) _projTabs->setCurrentIndex(index); }

void MainWindow::buildUi()
{
	auto* central = new QWidget;
	auto* cv = new QVBoxLayout(central);
	cv->setContentsMargins(0, 0, 0, 0);
	cv->setSpacing(0);

	// blue header bar, same look as the website
	auto* header = new QWidget;
	header->setObjectName("headerBar");
	auto* hl = new QHBoxLayout(header);
	hl->setContentsMargins(16, 8, 16, 8);
	auto* logo = new QLabel;
	logo->setPixmap(QPixmap(":/xs-64.png").scaled(36, 36, Qt::KeepAspectRatio, Qt::SmoothTransformation));
	auto* name = new QLabel(tr("XScript Studio"));
	name->setObjectName("headerTitle");
	_headerProject = new QLabel;
	_headerProject->setObjectName("headerVersion");
	auto* ver = new QLabel(tr("library %1").arg(QString::fromStdString(bridge::libraryVersion())));
	ver->setObjectName("headerVersion");
	hl->addWidget(logo);
	hl->addWidget(name);
	hl->addWidget(_headerProject);
	hl->addStretch();
	hl->addWidget(ver);
	cv->addWidget(header);

	_stack = new QStackedWidget;
	cv->addWidget(_stack, 1);
	setCentralWidget(central);

	// ── welcome page (no project open)
	auto* welcome = new QWidget;
	auto* wl = new QVBoxLayout(welcome);
	wl->addStretch(1);
	auto* wt = new QLabel(tr("No project open"));
	wt->setObjectName("pageTitle");
	wt->setAlignment(Qt::AlignCenter);
	auto* wd = new QLabel(tr("A project keeps your mod's details, scripts, library files and the data file together.\nThe tools (Build Data, View Data, XML Editor, Documentation) are in the Tools menu and work with or without a project."));
	wd->setAlignment(Qt::AlignCenter);
	wd->setObjectName("muted");
	auto* wb = new QHBoxLayout;
	auto* wnew = new QPushButton(tr("New project..."));
	wnew->setObjectName("primary");
	auto* wopen = new QPushButton(tr("Open project..."));
	wb->addStretch(1); wb->addWidget(wnew); wb->addWidget(wopen); wb->addStretch(1);
	wl->addWidget(wt); wl->addWidget(wd); wl->addSpacing(12); wl->addLayout(wb);
	wl->addStretch(2);
	connect(wnew, &QPushButton::clicked, this, &MainWindow::newProject);
	connect(wopen, &QPushButton::clicked, this, &MainWindow::openProject);
	_stack->addWidget(welcome);

	// ── project page
	auto* page = new QWidget;
	auto* pl = new QHBoxLayout(page);
	pl->setContentsMargins(14, 12, 14, 10);
	auto* split = new QSplitter(Qt::Horizontal);
	pl->addWidget(split);

	auto* tabs = new QTabWidget;
	_projTabs = tabs;
	// General
	auto* gen = new QWidget;
	auto* gf = new QFormLayout(gen);
	_name = new QLineEdit; _author = new QLineEdit; _version = new QLineEdit; _website = new QLineEdit;
	_desc = new QPlainTextEdit;
	_desc->setPlaceholderText(tr("What the mod does"));
	_projFile = new QLabel;
	_projFile->setObjectName("muted");
	_projFile->setTextInteractionFlags(Qt::TextSelectableByMouse);
	gf->addRow(tr("Mod name"), _name);
	gf->addRow(tr("Author"), _author);
	gf->addRow(tr("Version"), _version);
	gf->addRow(tr("Website"), _website);
	gf->addRow(tr("Description"), _desc);
	gf->addRow(tr("Project file"), _projFile);
	tabs->addTab(gen, tr("General"));

	// Data
	auto* data = new QWidget;
	auto* dl = new QVBoxLayout(data);
	_modeBuild = new QRadioButton(tr("Build the data file from the game XML"));
	_buildSummary = new QLabel;
	_buildSummary->setWordWrap(true);
	_buildSummary->setObjectName("muted");
	auto* bb = new QHBoxLayout;
	_btnOpenBuild = new QPushButton(tr("Settings..."));
	_btnOpenBuild->setToolTip(tr("Game XML, game directory, mod, working directories (opens the Build Data window)"));
	_btnBuildNow = new QPushButton(tr("Build now"));
	_btnBuildNow->setObjectName("primary");
	bb->addWidget(_btnOpenBuild); bb->addWidget(_btnBuildNow); bb->addStretch(1);
	_modeFile = new QRadioButton(tr("Use an existing data file"));
	auto* fb = new QHBoxLayout;
	_dataFile = new QLineEdit;
	_btnBrowseData = new QPushButton(tr("Browse..."));
	fb->addWidget(_dataFile, 1); fb->addWidget(_btnBrowseData);
	_dataStatus = new QLabel;
	_dataStatus->setWordWrap(true);
	_btnViewData = new QPushButton(tr("View data"));
	dl->addWidget(_modeBuild);
	dl->addWidget(_buildSummary);
	dl->addLayout(bb);
	dl->addSpacing(8);
	dl->addWidget(_modeFile);
	dl->addLayout(fb);
	dl->addSpacing(8);
	dl->addWidget(_dataStatus);
	auto* vb = new QHBoxLayout; vb->addWidget(_btnViewData); vb->addStretch(1);
	dl->addLayout(vb);
	dl->addStretch(1);
	tabs->addTab(data, tr("Data"));

	// Scripts & libraries
	auto* lib = new QWidget;
	auto* ll = new QVBoxLayout(lib);
	auto makeList = [&](const QString& title, const QString& hint, QListWidget*& list, const QString& addText, std::function<void()> addFn, std::function<void()> removeFn) {
		auto* box = new QVBoxLayout;
		auto* lab = new QLabel("<b>" + title + "</b> <span style='color:#6b7280'>" + hint + "</span>");
		lab->setWordWrap(true);
		list = new QListWidget;
		list->setSelectionMode(QAbstractItemView::ExtendedSelection);
		list->setMaximumHeight(110);
		auto* row = new QHBoxLayout;
		auto* add = new QPushButton(addText);
		auto* rem = new QPushButton(tr("Remove"));
		connect(add, &QPushButton::clicked, this, addFn);
		connect(rem, &QPushButton::clicked, this, removeFn);
		row->addWidget(add); row->addWidget(rem); row->addStretch(1);
		box->addWidget(lab); box->addWidget(list); box->addLayout(row);
		ll->addLayout(box);
	};
	makeList(tr("Script folders"), tr("- searched for .xs files (including sub-folders). Empty = the project folder."), _scriptDirs, tr("Add folder..."),
		[this] { QString d = QFileDialog::getExistingDirectory(this, tr("Add script folder"), _project.folder()); if (!d.isEmpty()) addToList(_scriptDirs, d); },
		[this] { removeFromList(_scriptDirs, _project.scriptDirs); });
	makeList(tr("Library folders"), tr("- every .xs inside is a library file: only #included by other scripts, ignored by the compiler."), _libDirs, tr("Add folder..."),
		[this] { QString d = QFileDialog::getExistingDirectory(this, tr("Add library folder"), _project.folder()); if (!d.isEmpty()) addToList(_libDirs, d); },
		[this] { removeFromList(_libDirs, _project.libraryDirs); });
	makeList(tr("Library files"), tr("- individual library files (you can also mark them in the script list)."), _libFiles, tr("Add files..."),
		[this] { for (const QString& f : QFileDialog::getOpenFileNames(this, tr("Add library files"), _project.folder(), tr("XScript files (*.xs);;All files (*)"))) addToList(_libFiles, f); },
		[this] { removeFromList(_libFiles, _project.libraryFiles); });
	ll->addStretch(1);
	tabs->addTab(lib, tr("Scripts && libraries"));
	split->addWidget(tabs);

	// script list
	auto* right = new QWidget;
	auto* rv = new QVBoxLayout(right);
	rv->setContentsMargins(0, 0, 0, 0);
	auto* rt = new QHBoxLayout;
	auto* st = new QLabel(tr("<b>Scripts</b>"));
	_filter = new QLineEdit;
	_filter->setPlaceholderText(tr("Filter"));
	_filter->setClearButtonEnabled(true);
	_showLibs = new QCheckBox(tr("Show library files"));
	_showLibs->setChecked(true);
	auto* refresh = new QPushButton(tr("Refresh"));
	rt->addWidget(st); rt->addWidget(_filter, 1); rt->addWidget(_showLibs); rt->addWidget(refresh);
	rv->addLayout(rt);
	_scripts = new QTableWidget(0, 3);
	_scripts->setHorizontalHeaderLabels({ tr("Script"), tr("Type"), tr("Description") });
	_scripts->horizontalHeader()->setStretchLastSection(true);
	_scripts->setColumnWidth(0, 300);
	_scripts->setColumnWidth(1, 110);
	_scripts->verticalHeader()->setVisible(false);
	_scripts->setSelectionBehavior(QAbstractItemView::SelectRows);
	_scripts->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_scripts->setAlternatingRowColors(true);
	_scripts->setContextMenuPolicy(Qt::CustomContextMenu);
	_count = new QLabel;
	_count->setObjectName("muted");
	rv->addWidget(_scripts, 1);
	rv->addWidget(_count);
	split->addWidget(right);
	split->setStretchFactor(1, 1);
	split->setSizes({ 430, 700 });
	_stack->addWidget(page);

	// wiring
	for (QLineEdit* e : { _name, _author, _version, _website, _dataFile }) connect(e, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
	connect(_desc, &QPlainTextEdit::textChanged, this, &MainWindow::onSettingsEdited);
	connect(_modeBuild, &QRadioButton::toggled, this, &MainWindow::onSettingsEdited);
	connect(_btnOpenBuild, &QPushButton::clicked, this, [this] { showTool(BuildTool); });
	connect(_btnBuildNow, &QPushButton::clicked, this, [this] { showTool(BuildTool); _build->startBuild(); });
	connect(_btnViewData, &QPushButton::clicked, this, [this] {
		const QString f = _project.dataFilePath();
		if (!f.isEmpty() && QFileInfo::exists(f) && _view->currentFile() != f) _view->loadFile(f, true);
		showTool(ViewTool);
	});
	connect(_btnBrowseData, &QPushButton::clicked, this, [this] {
		QString f = QFileDialog::getOpenFileName(this, tr("Data file"), _project.folder(), tr("XScript data files (*.dat);;All files (*)"));
		if (f.isEmpty()) return;
		_dataFile->setText(_project.rel(f));
		onSettingsEdited();
	});
	connect(_filter, &QLineEdit::textChanged, this, [this] { refreshScripts(); });
	connect(_showLibs, &QCheckBox::toggled, this, [this] { refreshScripts(); });
	connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshScripts);
	connect(_scripts, &QTableWidget::customContextMenuRequested, this, &MainWindow::showScriptMenu);
	connect(_scripts, &QTableWidget::cellDoubleClicked, this, [this](int row) {
		QString p = _scripts->item(row, 0)->data(Qt::UserRole).toString();
		if (!p.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(p));
	});
	_stack->setCurrentIndex(0);
}

void MainWindow::buildMenus()
{
	QMenu* file = menuBar()->addMenu(tr("&Project"));
	file->addAction(tr("&New project..."), QKeySequence::New, this, &MainWindow::newProject);
	file->addAction(tr("&Open project..."), QKeySequence::Open, this, &MainWindow::openProject);
	_recentMenu = file->addMenu(tr("Recent projects"));
	QAction* save = file->addAction(tr("&Save project"), QKeySequence::Save, this, &MainWindow::saveProject);
	_projectActions << save;
	file->addSeparator();
	file->addAction(tr("E&xit"), QKeySequence::Quit, this, &QWidget::close);

	QMenu* tools = menuBar()->addMenu(tr("&Tools"));
	_toolbar = addToolBar(tr("Tools"));
	_toolbar->setMovable(false);
	_toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);
	_toolbar->addAction(tr("New"), this, &MainWindow::newProject);
	_toolbar->addAction(tr("Open"), this, &MainWindow::openProject);
	_projectActions << _toolbar->addAction(tr("Save"), this, &MainWindow::saveProject);
	_toolbar->addSeparator();
	// Data Tools opens the shared window on whichever page was used last
	auto showData = [this] { _tools[BuildTool]->bringToFront(); };
	tools->addAction(tr("&Data Tools"), QKeySequence(Qt::CTRL | Qt::Key_1), this, showData);
	_toolbar->addAction(tr("Data Tools"), this, showData)->setToolTip(tr("Data Tools (%1)").arg(QKeySequence(Qt::CTRL | Qt::Key_1).toString(QKeySequence::NativeText)));
	tools->addAction(tr("&Documentation"), QKeySequence(Qt::Key_F1), this, [this] { showTool(DocsTool); });
	_toolbar->addAction(tr("Documentation"), this, [this] { showTool(DocsTool); })->setToolTip(tr("Documentation (F1)"));
	tools->addSeparator();
	tools->addAction(tr("Open build profile (.xsbuild)..."), this, &MainWindow::openBuildProfile);
	tools->addAction(tr("Save build profile as..."), this, &MainWindow::saveBuildProfile);
	QMenu* help = menuBar()->addMenu(tr("&Help"));
	help->addAction(tr("&About XScript Studio"), this, &MainWindow::about);

	// small menus in the tool windows
	auto* bm = _tools[BuildTool]->menuBar()->addMenu(tr("&Profile"));
	bm->addAction(tr("Open build profile..."), this, &MainWindow::openBuildProfile);
	bm->addAction(tr("Save build profile as..."), this, &MainWindow::saveBuildProfile);
	bm->addAction(tr("&Build data file"), QKeySequence(Qt::CTRL | Qt::Key_B), _build, &BuildPage::startBuild);
	auto* xm = _tools[XmlTool]->menuBar()->addMenu(tr("&XML"));
	xm->addAction(tr("&Open XML..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_O), _xml, &XmlEditorPage::browse);
	xm->addAction(tr("&Save XML"), QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_S), _xml, [this] { _xml->save(); });
	xm->addAction(tr("Save XML &as..."), _xml, [this] { _xml->saveAs(); });
	xm->addSeparator();
	auto* em = xm;
	em->addAction(tr("&Undo (Ctrl+Z in the editor)"), _xml, &XmlEditorPage::undo);
	em->addAction(tr("&Redo"), _xml, &XmlEditorPage::redo);
	em->addAction(tr("&Check data"), QKeySequence(Qt::CTRL | Qt::Key_K), _xml, &XmlEditorPage::check);
	for (QAction* a : _projectActions) a->setEnabled(false);
}

// ── project handling ────────────────────────────────────────────────────────────────────────────
bool MainWindow::maybeSaveProject()
{
	if (!_hasProject || !_dirty) return true;
	auto r = QMessageBox::question(this, tr("XScript Studio"), tr("Save the changes to the project %1?").arg(_project.name.isEmpty() ? QFileInfo(_project.file).fileName() : _project.name),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
	if (r == QMessageBox::Cancel) return false;
	if (r == QMessageBox::Save) return saveProject();
	return true;
}

void MainWindow::newProject()
{
	if (!maybeSaveProject()) return;
	QDialog dlg(this);
	dlg.setWindowTitle(tr("New project"));
	auto* form = new QFormLayout(&dlg);
	auto* name = new QLineEdit;
	auto* folder = new QLineEdit(QSettings().value("project/lastFolder").toString());
	auto* browse = new QPushButton(tr("Browse..."));
	auto* fl = new QHBoxLayout; fl->addWidget(folder, 1); fl->addWidget(browse);
	auto* author = new QLineEdit(QSettings().value("project/lastAuthor").toString());
	auto* version = new QLineEdit("1.0");
	form->addRow(tr("Mod name"), name);
	form->addRow(tr("Project folder"), fl);
	form->addRow(tr("Author"), author);
	form->addRow(tr("Version"), version);
	auto* hint = new QLabel(tr("The project file (.xsproj) is created in this folder; scripts are searched for below it."));
	hint->setObjectName("muted");
	hint->setWordWrap(true);
	form->addRow(hint);
	auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	form->addRow(bb);
	connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	connect(browse, &QPushButton::clicked, &dlg, [&] { QString d = QFileDialog::getExistingDirectory(&dlg, tr("Project folder"), folder->text()); if (!d.isEmpty()) folder->setText(d); });
	dlg.resize(520, dlg.sizeHint().height());
	while (dlg.exec() == QDialog::Accepted)
	{
		if (name->text().trimmed().isEmpty() || folder->text().trimmed().isEmpty()) { QMessageBox::information(&dlg, tr("New project"), tr("Enter a name and choose a folder.")); continue; }
		QString base = name->text().trimmed();
		base.replace(QRegularExpression("[^\\p{L}\\p{N} ._-]"), "_");
		QDir().mkpath(folder->text().trimmed());
		const QString path = QDir(folder->text().trimmed()).absoluteFilePath(base + ".xsproj");
		if (QFileInfo::exists(path)) { QMessageBox::warning(&dlg, tr("New project"), tr("%1 already exists. Open it, or pick another name or folder.").arg(QDir::toNativeSeparators(path))); continue; }

		Project p;
		p.file = path;
		p.name = name->text().trimmed();
		p.author = author->text().trimmed();
		p.version = version->text().trimmed();
		// start from the build settings used last, so the game XML / game directory do not have to be entered again
		BuildSettings last;
		last.fromJson(QSettings().value("build/last").toByteArray());
		p.build = last;
		p.build.gameXml = p.rel(last.gameXml);
		p.build.gameDir = last.gameDir.trimmed().isEmpty() ? QString() : p.rel(last.gameDir);
		p.build.output = "default_data.dat";
		p.build.scanDirs.clear();
		p.build.scanScripts = true;
		QString err;
		if (!p.save(&err)) { QMessageBox::warning(&dlg, tr("New project"), tr("Could not create the project:\n%1").arg(err)); continue; }
		QSettings().setValue("project/lastFolder", folder->text().trimmed());
		QSettings().setValue("project/lastAuthor", author->text().trimmed());
		openProjectFile(path);
		return;
	}
}

void MainWindow::openProject()
{
	if (!maybeSaveProject()) return;
	QString f = QFileDialog::getOpenFileName(this, tr("Open project"), QSettings().value("project/lastFolder").toString(), tr(kProjectFilter));
	if (!f.isEmpty()) openProjectFile(f);
}

bool MainWindow::openProjectFile(const QString& file)
{
	Project p;
	QString err;
	if (!p.load(file, &err))
	{
		QMessageBox::warning(this, tr("Open project"), tr("Could not open %1:\n%2").arg(QDir::toNativeSeparators(file), err));
		return false;
	}
	_project = p;
	_hasProject = true;
	_dirty = false;
	QSettings().setValue("project/lastFolder", QFileInfo(file).absolutePath());
	QSettings().setValue("project/last", _project.file);
	addRecent(_project.file);
	applyProject();
	return true;
}

bool MainWindow::saveProject()
{
	if (!_hasProject) return true;
	QString err;
	if (!_project.save(&err)) { QMessageBox::warning(this, tr("Save project"), tr("Could not save %1:\n%2").arg(QDir::toNativeSeparators(_project.file), err)); return false; }
	_dirty = false;
	updateTitle();
	statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(_project.file).fileName()), 6000);
	return true;
}

void MainWindow::markDirty() { _dirty = true; updateTitle(); }

void MainWindow::fillList(QListWidget* list, const QStringList& stored)
{
	list->clear();
	for (const QString& s : stored)
	{
		auto* it = new QListWidgetItem(QDir::toNativeSeparators(s));
		it->setData(Qt::UserRole, s);
		const QString a = _project.abs(s);
		it->setToolTip(QDir::toNativeSeparators(a) + (QFileInfo::exists(a) ? QString() : tr("  (missing)")));
		if (!QFileInfo::exists(a)) it->setForeground(QColor("#b3261e"));
		list->addItem(it);
	}
}

void MainWindow::applyProject()
{
	_loading = true;
	_stack->setCurrentIndex(1);
	for (QAction* a : _projectActions) a->setEnabled(true);
	_name->setText(_project.name);
	_author->setText(_project.author);
	_version->setText(_project.version);
	_website->setText(_project.website);
	_desc->setPlainText(_project.description);
	_projFile->setText(QDir::toNativeSeparators(_project.file));
	_modeBuild->setChecked(_project.dataMode == Project::BuildFromXml);
	_modeFile->setChecked(_project.dataMode == Project::UseDataFile);
	_dataFile->setText(_project.dataFile);
	fillList(_scriptDirs, _project.scriptDirs);
	fillList(_libDirs, _project.libraryDirs);
	fillList(_libFiles, _project.libraryFiles);
	_loading = false;

	pushBuildToPage();
	refreshScripts();
	updateTitle();

	// the tools follow the project: its game XML, and its data file when there is one
	if (_project.dataMode == Project::BuildFromXml)
	{
		const QString x = _project.abs(_project.build.gameXml);
		if (!x.isEmpty() && QFileInfo::exists(x) && _xml->currentFile() != x && _xml->maybeSave()) _xml->loadFile(x);
	}
	const QString d = _project.dataFilePath();
	if (!d.isEmpty() && QFileInfo::exists(d)) _view->loadFile(d, true);
	updateDataStatus();
}

void MainWindow::pushBuildToPage()
{
	_build->setSettings(_project.effectiveBuild());   // setSettings does not report a change
	_build->setImplicit(_project.scanFolders(), _project.excludeFiles());
}

// the Build Data window was edited: store its (relative) settings in the project
void MainWindow::onBuildFormChanged()
{
	if (!_hasProject || _loading) return;
	BuildSettings s = _build->settings();
	_project.build.gameXml = _project.rel(s.gameXml);
	_project.build.output = _project.rel(s.output);
	_project.build.gameDir = s.gameDir.trimmed().isEmpty() ? QString() : _project.rel(s.gameDir);
	_project.build.gameMod = s.gameMod;
	_project.build.verbose = s.verbose;
	_project.build.scanScripts = s.scanScripts;
	_project.build.scanDirs.clear();
	for (const QString& d : s.scanDirs) _project.build.scanDirs << _project.rel(d);
	markDirty();
	updateDataStatus();
}

void MainWindow::onSettingsEdited()
{
	if (!_hasProject || _loading) return;
	_project.name = _name->text();
	_project.author = _author->text();
	_project.version = _version->text();
	_project.website = _website->text();
	_project.description = _desc->toPlainText();
	_project.dataMode = _modeBuild->isChecked() ? Project::BuildFromXml : Project::UseDataFile;
	_project.dataFile = _dataFile->text().trimmed();
	markDirty();
	updateDataStatus();
}

void MainWindow::updateDataStatus()
{
	if (!_hasProject) return;
	const bool build = _modeBuild->isChecked();
	_dataFile->setEnabled(!build);
	_btnBrowseData->setEnabled(!build);
	_btnOpenBuild->setEnabled(build);
	_btnBuildNow->setEnabled(build);
	const BuildSettings b = _project.effectiveBuild();
	QString sum = tr("Game XML: %1\nOutput: %2").arg(b.gameXml.isEmpty() ? tr("(not set)") : QDir::toNativeSeparators(b.gameXml), b.output.isEmpty() ? tr("(not set)") : QDir::toNativeSeparators(b.output));
	if (!b.gameDir.isEmpty()) sum += tr("\nGame directory: %1").arg(QDir::toNativeSeparators(b.gameDir));
	sum += tr("\nScans %n script folder(s), skipping %1 library file(s)", "", b.projectScanDirs.size()).arg(b.excludeFiles.size());
	_buildSummary->setText(sum);
	const QString f = _project.dataFilePath();
	QFileInfo fi(f);
	if (f.isEmpty()) _dataStatus->setText(tr("No data file set."));
	else if (!fi.exists()) _dataStatus->setText(tr("<span style='color:#b3261e'>%1 does not exist yet.</span>").arg(QDir::toNativeSeparators(f).toHtmlEscaped()));
	else _dataStatus->setText(tr("<b>Data file:</b> %1<br>%2 KB, %3").arg(QDir::toNativeSeparators(f).toHtmlEscaped()).arg(fi.size() / 1024).arg(fi.lastModified().toString(Qt::TextDate)));
	_btnViewData->setEnabled(fi.exists());
}

void MainWindow::updateTitle()
{
	QString t = tr("XScript Studio");
	if (_hasProject)
	{
		t = (_project.name.isEmpty() ? QFileInfo(_project.file).baseName() : _project.name) + (_dirty ? "*" : "") + " - " + t;
		_headerProject->setText(_project.name + (_project.version.isEmpty() ? QString() : "  v" + _project.version));
	}
	else _headerProject->clear();
	setWindowTitle(t);
}

// ── script list and libraries ───────────────────────────────────────────────────────────────────
void MainWindow::refreshScripts()
{
	if (!_hasProject) return;
	_entries = _project.scripts();
	const QStringList terms = _filter->text().toLower().split(' ', Qt::SkipEmptyParts);
	_scripts->setUpdatesEnabled(false);
	_scripts->setRowCount(0);
	int libs = 0, scripts = 0;
	for (const ScriptEntry& e : _entries)
	{
		(e.library ? libs : scripts)++;
		if (e.library && !_showLibs->isChecked()) continue;
		const QString hay = (e.relPath + ' ' + e.description).toLower();
		bool ok = true;
		for (const QString& t : terms) if (!hay.contains(t)) ok = false;
		if (!ok) continue;
		const int r = _scripts->rowCount();
		_scripts->insertRow(r);
		auto* a = new QTableWidgetItem(QDir::toNativeSeparators(e.relPath));
		a->setData(Qt::UserRole, e.path);
		auto* b = new QTableWidgetItem(e.library ? (e.viaFolder ? tr("Library (folder)") : tr("Library")) : tr("Script"));
		auto* c = new QTableWidgetItem(e.description);
		for (auto* it : { a, b, c })
			if (e.library) { it->setForeground(QColor("#6b7280")); QFont f = it->font(); f.setItalic(true); it->setFont(f); }
		_scripts->setItem(r, 0, a); _scripts->setItem(r, 1, b); _scripts->setItem(r, 2, c);
	}
	_scripts->setUpdatesEnabled(true);
	_count->setText(tr("%1 script(s), %2 library file(s)").arg(scripts).arg(libs));
	_build->setImplicit(_project.scanFolders(), _project.excludeFiles());
	updateDataStatus();
}

void MainWindow::addToList(QListWidget* list, const QString& absPath)
{
	if (!_hasProject) return;
	QStringList* store = list == _scriptDirs ? &_project.scriptDirs : list == _libDirs ? &_project.libraryDirs : &_project.libraryFiles;
	const QString r = _project.rel(absPath);
	if (store->contains(r)) return;
	store->append(r);
	fillList(list, *store);
	markDirty();
	refreshScripts();
}

void MainWindow::removeFromList(QListWidget* list, QStringList& store)
{
	for (QListWidgetItem* it : list->selectedItems()) store.removeAll(it->data(Qt::UserRole).toString());
	fillList(list, store);
	markDirty();
	refreshScripts();
}

void MainWindow::setMarks(bool library)
{
	QStringList skipped;
	for (QTableWidgetItem* it : _scripts->selectedItems())
	{
		if (it->column() != 0) continue;
		const QString p = it->data(Qt::UserRole).toString();
		if (!_project.setLibraryFile(p, library)) skipped << QFileInfo(p).fileName();
	}
	fillList(_libFiles, _project.libraryFiles);
	markDirty();
	refreshScripts();
	if (!skipped.isEmpty()) QMessageBox::information(this, tr("Library files"), tr("These are library files because they are inside a library folder; remove the folder from the list instead:\n%1").arg(skipped.join("\n")));
}

void MainWindow::showScriptMenu(const QPoint& pos)
{
	if (_scripts->selectedItems().isEmpty()) return;
	QMenu m(this);
	// File Type > Script / Library: the entry matching the selection is checked (neither when mixed)
	int libs = 0, scripts = 0;
	{
		QSet<QString> sel;
		for (QTableWidgetItem* it : _scripts->selectedItems()) if (it->column() == 0) sel.insert(it->data(Qt::UserRole).toString());
		for (const ScriptEntry& e : _project.scripts()) if (sel.contains(e.path)) (e.library ? libs : scripts)++;
	}
	QMenu* ft = m.addMenu(tr("File Type"));
	auto* grp = new QActionGroup(ft);
	grp->setExclusive(true);
	QAction* aScript = ft->addAction(tr("Script"));
	QAction* aLib = ft->addAction(tr("Library"));
	for (QAction* a : { aScript, aLib }) { a->setCheckable(true); grp->addAction(a); }
	aScript->setChecked(scripts > 0 && libs == 0);
	aLib->setChecked(libs > 0 && scripts == 0);
	connect(aScript, &QAction::triggered, this, [this] { setMarks(false); });
	connect(aLib, &QAction::triggered, this, [this] { setMarks(true); });
	m.addSeparator();
	m.addAction(tr("Open"), this, [this] { for (auto* it : _scripts->selectedItems()) if (it->column() == 0) QDesktopServices::openUrl(QUrl::fromLocalFile(it->data(Qt::UserRole).toString())); });
	m.addAction(tr("Show folder"), this, [this] { auto s = _scripts->selectedItems(); if (!s.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(s.first()->data(Qt::UserRole).toString()).absolutePath())); });
	m.exec(_scripts->viewport()->mapToGlobal(pos));
}

// ── build profiles (.xsbuild), recent projects, settings ────────────────────────────────────────
bool MainWindow::loadProfile(const QString& file)
{
	if (!_build->openProfile(file)) return false;
	_profileFile = QFileInfo(file).absoluteFilePath();
	return true;
}

void MainWindow::openBuildProfile()
{
	QString f = QFileDialog::getOpenFileName(this, tr("Open build profile"), QString(), tr(kProfileFilter));
	if (f.isEmpty()) return;
	if (_build->openProfile(f)) { _profileFile = f; showTool(BuildTool); }
}

void MainWindow::saveBuildProfile()
{
	QString f = QFileDialog::getSaveFileName(this, tr("Save build profile"), _profileFile, tr(kProfileFilter));
	if (f.isEmpty()) return;
	if (!f.contains('.')) f += ".xsbuild";
	if (_build->saveProfile(f)) _profileFile = f;
}

void MainWindow::addRecent(const QString& file)
{
	QSettings st;
	QStringList r = st.value("recent/projects").toStringList();
	r.removeAll(file);
	r.prepend(file);
	while (r.size() > 8) r.removeLast();
	st.setValue("recent/projects", r);
	rebuildRecentMenu();
}

void MainWindow::rebuildRecentMenu()
{
	_recentMenu->clear();
	for (const QString& f : QSettings().value("recent/projects").toStringList())
	{
		if (!QFileInfo::exists(f)) continue;
		_recentMenu->addAction(QDir::toNativeSeparators(f), this, [this, f] { if (maybeSaveProject()) openProjectFile(f); });
	}
	_recentMenu->setEnabled(!_recentMenu->isEmpty());
}

void MainWindow::loadLastSettings()
{
	BuildSettings s;
	if (s.fromJson(QSettings().value("build/last").toByteArray())) _build->setSettings(s);
}

void MainWindow::saveLastSettings()
{
	QSettings st;
	// with a project open the build form belongs to the project; keep the earlier standalone settings
	if (!_hasProject) st.setValue("build/last", _build->settings().toJson());
	else
	{
		BuildSettings keep;
		keep.fromJson(st.value("build/last").toByteArray());
		BuildSettings cur = _build->settings();
		keep.gameXml = cur.gameXml; keep.gameDir = cur.gameDir; keep.gameMod = cur.gameMod;
		st.setValue("build/last", keep.toJson());
	}
	st.setValue("window/main", saveGeometry());
}

void MainWindow::closeEvent(QCloseEvent* e)
{
	if (_build->isBuilding())
	{
		QMessageBox::information(this, tr("XScript Studio"), tr("A data file is still being built. Please wait for it to finish."));
		e->ignore();
		return;
	}
	if (!_xml->maybeSave() || !maybeSaveProject()) { e->ignore(); return; }
	saveLastSettings();
	for (ToolWindow* t : { _tools[BuildTool], _tools[DocsTool] }) { t->canClose = nullptr; t->close(); }
	e->accept();
	qApp->quit();
}

void MainWindow::about()
{
	QMessageBox::about(this, tr("About XScript Studio"),
		tr("<h3>XScript Studio</h3>"
		   "<p>Projects for XScript mods, with tools to build and view data files, edit the game XML and browse the documentation.</p>"
		   "<p>XScriptLib %1<br>Qt %2</p>")
		.arg(QString::fromStdString(bridge::libraryVersion()), QString::fromLatin1(qVersion())));
}
