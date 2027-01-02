#include "MainWindow.h"
#include "SettingsDialog.h"
#include "BuildPage.h"
#include "DocsPage.h"
#include "LibBridge.h"
#include "Messages.h"
#include "XsLocale.h"
#include "Packager.h"
#include "TextFileEditor.h"
#include "MissionValidator.h"
#include "LocalisationCheck.h"
#include "Translator.h"
#include "Version.h"
#include "SettingsDialog.h"
#include <QToolButton>
#include <QProgressDialog>
#include "XmlModel.h"
#include "ViewPage.h"
#include "XmlEditorPage.h"
#include "PatchPage.h"
#include "DecompilePage.h"
#include "ScriptViewer.h"
#include "Theme.h"
#include "GameTextsPage.h"
#include <QShortcut>
#include <QInputDialog>
#include "NewScriptDialog.h"

#include <QAction>
#include <QApplication>
#include <memory>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QInputDialog>
#include <QFileDialog>
#include <QGroupBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QDropEvent>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QStyleOptionViewItem>
#include <QMenu>
#include <QScrollArea>
#include <QActionGroup>
#include <QSharedPointer>
#include <QSet>
#include <QGuiApplication>
#include <QTimer>
#include <QElapsedTimer>
#include <algorithm>
#include <QComboBox>
#include <QDirIterator>
#include <QSpinBox>
#include <QCoreApplication>
#include <QSaveFile>
#include <fstream>
#include <cerrno>
#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QStandardPaths>
#include <QProcess>
#include <QTime>
#include <QFontDatabase>
#include <QPointer>
#include <QDateTime>
#include <QThread>
#include <QDockWidget>
#include <QProgressBar>
#include <QStyle>
#include <functional>
#include <QHash>
#include <QTreeWidget>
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

static QString languageName(int id) { return packager::languageName(id); }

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
namespace {
// one row of the start page's recent list: Xs icon, project name on the left, its folder on the right (elided with ... when too long)
class RecentDelegate : public QStyledItemDelegate
{
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return QSize(100, 40); }
	void paint(QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override
	{
		QStyleOptionViewItem o = opt;
		o.text.clear();
		o.icon = QIcon();
		const QWidget* w = opt.widget;
		(w ? w->style() : QApplication::style())->drawControl(QStyle::CE_ItemViewItem, &o, p, w);
		p->save();
		const QRect r = opt.rect.adjusted(10, 0, -10, 0);
		static const QIcon ico(QStringLiteral(":/xs-64.png"));
		const int is = 28;
		ico.paint(p, QRect(r.left(), r.top() + (r.height() - is) / 2, is, is));
		const bool sel = opt.state & QStyle::State_Selected;
		const QColor fg = sel ? opt.palette.color(QPalette::HighlightedText) : opt.palette.color(QPalette::Text);
		QFont bold = opt.font; bold.setBold(true);
		const int textLeft = r.left() + is + 10;
		const int nameW = qMin(QFontMetrics(bold).horizontalAdvance(idx.data(Qt::DisplayRole).toString()) + 4, (r.right() - textLeft) / 2);
		p->setFont(bold);
		p->setPen(fg);
		const QRect nameR(textLeft, r.top(), nameW, r.height());
		p->drawText(nameR, Qt::AlignVCenter | Qt::AlignLeft, QFontMetrics(bold).elidedText(idx.data(Qt::DisplayRole).toString(), Qt::ElideRight, nameW));
		const QRect pathR(textLeft + nameW + 16, r.top(), r.right() - (textLeft + nameW + 16), r.height());
		QColor mut = fg; mut.setAlpha(sel ? 220 : 150);
		p->setFont(opt.font);
		p->setPen(mut);
		p->drawText(pathR, Qt::AlignVCenter | Qt::AlignRight, QFontMetrics(opt.font).elidedText(idx.data(Qt::UserRole + 1).toString(), Qt::ElideMiddle, pathR.width()));
		p->restore();
	}
};
}   // namespace

MainWindow::MainWindow()
{
	_build = new BuildPage;
	_build->setPrepareHook([this](QString* xml, QString* err, QStringList* log) { return prepareBuildXml(xml, err, log); });
	_view = new ViewPage;
	_xml = new XmlEditorPage;
	_docs = new DocsPage;
	_patchPage = new PatchPage;
	_decompPage = new DecompilePage;
	_textsPage = new GameTextsPage;
	_scriptViewPage = new ScriptViewPage;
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
	for (const QString& n : { tr("Build Data"), tr("View Data"), tr("XML Editor"), tr("Build Patch"), tr("Decompile"), tr("Game Texts"), tr("Script Viewer") })
	{
		auto* it = new QListWidgetItem(n);
		it->setSizeHint(QSize(150, 40));
		_dataNav->addItem(it);
	}
	_dataPages = new QStackedWidget;
	_dataPages->addWidget(_build);
	_dataPages->addWidget(_view);
	_dataPages->addWidget(_xml);
	_dataPages->addWidget(_patchPage);
	_dataPages->addWidget(_decompPage);
	_dataPages->addWidget(_textsPage);
	_dataPages->addWidget(_scriptViewPage);
	dh->addWidget(_dataNav);
	dh->addWidget(_dataPages, 1);
	connect(_dataNav, &QListWidget::currentRowChanged, _dataPages, &QStackedWidget::setCurrentIndex);
	connect(_dataNav, &QListWidget::currentRowChanged, this, [this](int row) { if (row == 4) _decompPage->refreshDefaults(); if (row == 5) _textsPage->refreshDefaults(); if (row == 3) { _patchPage->setProjectAvailable(_hasProject); _patchPage->setProjectFolder(_hasProject ? _project.folder() : QString()); _patchPage->refreshBase(); } });
	_decompPage->setFolderChoices([this] {
		QList<QPair<QString, QString>> r;
		if (!_hasProject) return r;
		auto add = [&](const QString& kind, const QStringList& dirs) {
			for (const QString& d : dirs) { const QString a = QDir::cleanPath(_project.abs(d.isEmpty() ? QStringLiteral(".") : d)); r.append({ kind + ": " + QDir::toNativeSeparators(d.isEmpty() ? QStringLiteral(".") : d), a }); }
		};
		add(tr("Scripts"), _project.scriptDirs.isEmpty() ? QStringList{ QStringLiteral(".") } : _project.scriptDirs);
		add(tr("Libraries"), _project.libraryDirs);
		r.append({ tr("Project: decompiled"), QDir::cleanPath(_project.folder() + "/decompiled") });
		return r;
	});
	_decompPage->setDefaults([this] { return _hasProject ? _project.dataFilePath() : QString(); }, [this] { return _hasProject ? _project.folder() + "/decompiled" : QString(); });
	connect(_decompPage, &DecompilePage::finished, this, [this](int) {
		if (!_hasProject) return;
		const QString pf = QDir::cleanPath(_project.folder()) + "/", od = QDir(_decompPage->outputDir()).absolutePath() + "/";
		if (od.startsWith(pf, Qt::CaseInsensitive)) refreshScripts();
	});
	connect(_decompPage, &DecompilePage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); });
	_textsPage->setProjectFilesProvider([this] { return projectTextFiles(); });
	_textsPage->setDefaultsProvider([this] {
		GameTextsPage::Defaults d;
		const BuildSettings s = _build->settings();
		d.gameDir = _hasProject && !_project.build.gameDir.isEmpty() ? _project.abs(_project.build.gameDir) : s.gameDir;
		d.gameXml = _hasProject && !_project.build.gameXml.isEmpty() ? _project.abs(_project.build.gameXml) : s.gameXml;
		return d;
	});
	connect(_textsPage, &GameTextsPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); });
	_patchPage->setBaseProvider([this] { return _hasProject && !_project.build.gameXml.isEmpty() ? _project.abs(_project.build.gameXml) : _build->settings().gameXml; });
	_dataNav->setCurrentRow(0);
	ToolWindow* dataWin = makeTool(BuildTool, tr("Tools"), dataRoot, "dataWindow");
	_tools[ViewTool] = _tools[XmlTool] = dataWin;
	makeTool(DocsTool, tr("Documentation"), _docs, "docsWindow");
	dataWin->canClose = [this] {
		if (_build->isBuilding()) { QMessageBox::information(_tools[BuildTool], tr("Build Data"), tr("A data file is still being built. Please wait for it to finish.")); return false; }
		return _xml->maybeSave();
	};

	buildUi();
	buildMenus();
	buildCompileBar();

	connect(_build, &BuildPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[BuildTool]->showStatus(t); });
	connect(_view, &ViewPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[ViewTool]->showStatus(t); });
	connect(_patchPage, &PatchPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[BuildTool]->showStatus(t); });
	connect(_patchPage, &PatchPage::useAsProjectPatch, this, [this](const QString& f) {
		if (!_hasProject) return;
		_patchFile->setText(_project.rel(f));
		onSettingsEdited();
		updateDataStatus();
		statusBar()->showMessage(tr("%1 is now the project's patch").arg(QDir::toNativeSeparators(f)), 6000);
	});
	connect(_xml, &XmlEditorPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); _tools[XmlTool]->showStatus(t); });
	connect(_build, &BuildPage::profileChanged, this, &MainWindow::onBuildFormChanged);
	connect(_build, &BuildPage::dataBuilt, this, [this](const QString& f) { if (_hasProject) _project.dataStamp = _project.gameXmlStamp(); _view->loadFile(f, true); updateDataStatus(); });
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

void MainWindow::showDecompileTool()
{
	_dataNav->setCurrentRow(4);
	_decompPage->refreshDefaults();
	_tools[BuildTool]->bringToFront();
}

void MainWindow::showScriptViewTool(const QString& file)
{
	_dataNav->setCurrentRow(6);
	if (!file.isEmpty()) _scriptViewPage->open(file);
	_tools[BuildTool]->bringToFront();
}

void MainWindow::showTextsTool()
{
	_dataNav->setCurrentRow(5);
	_textsPage->refreshDefaults();
	_tools[BuildTool]->bringToFront();
}

void MainWindow::viewTextFiles(const QStringList& files)
{
	_dataNav->setCurrentRow(5);
	_textsPage->showFiles(files);
	_tools[BuildTool]->bringToFront();
}

// the game text files of the project: <project>/t, <project>/Extra/t (below a package folder) and the text file of the Compile tab
QStringList MainWindow::projectTextFiles() const
{
	QStringList r;
	if (!_hasProject) return r;
	r = _project.textFiles();
	const QString tf = QDir::cleanPath(_project.textFilePath());
	if (!_project.textFilePath().isEmpty() && QFileInfo(tf).isFile())
	{
		bool have = false;
		for (const QString& x : r) if (x.compare(tf, Qt::CaseInsensitive) == 0) have = true;
		if (!have) r << tf;
	}
	return r;
}

void MainWindow::showPatchTool()
{
	_dataNav->setCurrentRow(3);
	_tools[BuildTool]->bringToFront();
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
	wl->setContentsMargins(0, 0, 0, 12);
	{
		// the banner across the top; scaled down when the window is narrower than the image
		auto* banner = new QLabel;
		banner->setObjectName("welcomeBanner");
		banner->setMinimumSize(1, 1);
		banner->setAlignment(Qt::AlignCenter);
		banner->setPixmap(QPixmap(":/banner.png"));
		banner->installEventFilter(this);
		wl->addWidget(banner);
	}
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
	{
		auto* rl = new QLabel(tr("Recent projects"));
		rl->setObjectName("pageTitle");
		rl->setAlignment(Qt::AlignCenter);
		_welcomeRecent = new QListWidget;
		_welcomeRecent->setMaximumWidth(640);
		_welcomeRecent->setMaximumHeight(190);
		_welcomeRecent->setItemDelegate(new RecentDelegate(_welcomeRecent));
		_welcomeRecent->setMouseTracking(true);
		auto* rr = new QHBoxLayout;
		rr->addStretch(1); rr->addWidget(_welcomeRecent, 4); rr->addStretch(1);
		wl->addSpacing(16); wl->addWidget(rl); wl->addLayout(rr);
		connect(_welcomeRecent, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
			const QString f = it->data(Qt::UserRole).toString();
			if (!f.isEmpty() && maybeSaveProject()) openProjectFile(f);
		});
	}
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
	_desc->setMaximumHeight(90);
	gf->addRow(tr("Description"), _desc);
	_primaryLang = new QComboBox;
	_primaryLang->setToolTip(tr("The main language of the mod (the number in the text file names, 44 = English). The languages are defined in config.json (\"languages\"); a number that is not defined is shown as it is."));
	gf->addRow(tr("Primary language"), _primaryLang);
	gf->addRow(new QLabel(tr("<b>Package information</b> (used by the SPK packager script)")));
	_pkgGame = new QComboBox; _pkgGame->setEditable(true);
	_pkgGameVer = new QComboBox; _pkgGameVer->setEditable(true); _pkgGameVer->setMaximumWidth(110);
	_pkgGameVer->lineEdit()->setPlaceholderText(tr("version"));
	_pkgPluginType = new QComboBox; _pkgPluginType->setEditable(true);
	_pkgScriptType = new QComboBox; _pkgScriptType->setEditable(true);
	_pkgForum = new QLineEdit; _pkgWeb = new QLineEdit; _pkgEmail = new QLineEdit;
	_pkgDepends = new QTableWidget(0, 3);
	_pkgDepends->setHorizontalHeaderLabels({ tr("Package"), tr("Author"), tr("Minimum version") });
	_pkgDepends->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
	_pkgDepends->verticalHeader()->setVisible(false);
	_pkgDepends->setMinimumHeight(110);
	_pkgDepends->setToolTip(tr("Packages this one needs. Written to the SPK script as \"Depend: package|version|author\""));
	auto* grow = new QHBoxLayout; grow->addWidget(_pkgGame, 1); grow->addWidget(new QLabel(tr("version"))); grow->addWidget(_pkgGameVer);
	gf->addRow(tr("Game"), grow);
	gf->addRow(tr("Plugin type"), _pkgPluginType);
	gf->addRow(tr("Script type"), _pkgScriptType);
	gf->addRow(tr("Forum link"), _pkgForum);
	gf->addRow(tr("Update address"), _pkgWeb);
	gf->addRow(tr("Email"), _pkgEmail);
	{
		auto* dbox = new QVBoxLayout;
		dbox->setContentsMargins(0, 0, 0, 0);
		dbox->addWidget(_pkgDepends);
		auto* drow = new QHBoxLayout;
		auto* dadd = new QPushButton(tr("Add"));
		auto* ddel = new QPushButton(tr("Remove"));
		drow->addWidget(dadd); drow->addWidget(ddel); drow->addStretch(1);
		dbox->addLayout(drow);
		auto* dw = new QWidget; dw->setLayout(dbox);
		gf->addRow(tr("Depends on"), dw);
		connect(dadd, &QPushButton::clicked, this, [this] {
			const int r = _pkgDepends->rowCount();
			_pkgDepends->insertRow(r);
			for (int c = 0; c < 3; ++c) _pkgDepends->setItem(r, c, new QTableWidgetItem);
			_pkgDepends->setCurrentCell(r, 0);
			_pkgDepends->editItem(_pkgDepends->item(r, 0));
		});
		connect(ddel, &QPushButton::clicked, this, [this] {
			QSet<int> rows;
			for (const QModelIndex& i : _pkgDepends->selectionModel()->selectedIndexes()) rows << i.row();
			if (rows.isEmpty() && _pkgDepends->currentRow() >= 0) rows << _pkgDepends->currentRow();
			QList<int> sorted = rows.values();
			std::sort(sorted.begin(), sorted.end(), std::greater<int>());
			for (int r : sorted) _pkgDepends->removeRow(r);
			onSettingsEdited();
		});
	}
	{
		auto* lrow = new QHBoxLayout;
		auto* lreload = new QPushButton(tr("Reload lists"));
		auto* ledit = new QPushButton(tr("Edit lists..."));
		ledit->setToolTip(tr("Opens config.json, the file holding the game, plugin type and script type lists"));
		_pkgListInfo = new QLabel; _pkgListInfo->setObjectName("muted");
		lrow->addWidget(lreload); lrow->addWidget(ledit); lrow->addWidget(_pkgListInfo, 1);
		gf->addRow(QString(), lrow);
		connect(lreload, &QPushButton::clicked, this, [this] { fillPackagerLists(); });
		connect(ledit, &QPushButton::clicked, this, [this] {
			const QString p = packager::ensureUserConfig();
			if (p.isEmpty()) { QMessageBox::warning(this, tr("Edit lists"), tr("Could not create %1").arg(QDir::toNativeSeparators(packager::userConfigPath()))); return; }
			QDesktopServices::openUrl(QUrl::fromLocalFile(p));
		});
		connect(_pkgGame, &QComboBox::currentIndexChanged, this, [this](int i) {
			if (_loading || i < 0) return;
			const QString id = _pkgGame->itemData(i).toString();
			_pkgGameVer->clear();
			for (const auto& g : _pkgGames) if (g.id == id) { _pkgGameVer->addItems(g.versions); }
			_pkgGameVer->setCurrentText(_pkgGameVer->count() ? _pkgGameVer->itemText(0) : QString());   // a new game starts with its first version
			onSettingsEdited();
		});
		connect(_pkgGameVer, &QComboBox::editTextChanged, this, &MainWindow::onSettingsEdited);
		connect(_pkgGame, &QComboBox::editTextChanged, this, &MainWindow::onSettingsEdited);
		for (QLineEdit* e : { _pkgForum, _pkgEmail, _pkgWeb }) connect(e, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
		connect(_pkgPluginType, &QComboBox::editTextChanged, this, &MainWindow::onSettingsEdited);
		connect(_pkgScriptType, &QComboBox::editTextChanged, this, &MainWindow::onSettingsEdited);
		connect(_primaryLang, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { if (!_loading) { onSettingsEdited(); refreshScripts(); } });
		connect(_pkgDepends, &QTableWidget::itemChanged, this, &MainWindow::onSettingsEdited);
	}
	gf->addRow(tr("Project file"), _projFile);
	tabs->addTab(scrollPage(gen), tr("General"));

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
	_modeBuiltin = new QRadioButton(tr("Use a built-in data file"));
	_builtinData = new QComboBox;
	_builtinData->setToolTip(tr("The data files that come with Studio (the game profiles of config.json)."));
	dl->addWidget(_modeBuiltin);
	dl->addWidget(_builtinData);
	dl->addSpacing(8);
	dl->addWidget(_modeFile);
	dl->addLayout(fb);
	dl->addSpacing(8);
	dl->addWidget(_modeBuild);
	dl->addWidget(_buildSummary);
	dl->addLayout(bb);
	_autoBuild = new QCheckBox(tr("Build the data file automatically when the game XML has changed"));
	_autoBuild->setToolTip(tr("Checked before compiling, opening VS Code, and so on. Turn it off to build only with Build now."));
	dl->addWidget(_autoBuild);
	{
		auto* pb = new QGroupBox(tr("Patch the game XML"));
		auto* pl2 = new QFormLayout(pb);
		auto* pnote2 = new QLabel(tr("An XML patch is applied to the game XML before the data is built, so your changes survive an update of the base file. "
			"The patched XML is regenerated whenever the base file or the patch changes, and the data is built from it."));
		pnote2->setWordWrap(true); pnote2->setObjectName("muted");
		pl2->addRow(pnote2);
		_patchFile = new QLineEdit; _patchFile->setPlaceholderText(tr("patch file (empty = no patch)"));
		auto* pbrowse = new QPushButton(tr("Browse..."));
		auto* pnew = new QPushButton(tr("New..."));
		pnew->setToolTip(tr("Creates a patch file with examples of the operations"));
		_btnPatchEdit = new QPushButton(tr("Edit"));
		auto* prow2 = new QHBoxLayout;
		prow2->addWidget(_patchFile, 1); prow2->addWidget(pbrowse); prow2->addWidget(pnew); prow2->addWidget(_btnPatchEdit);
		pl2->addRow(tr("Patch file"), prow2);
		_patchedXml = new QLineEdit; _patchedXml->setPlaceholderText(tr("automatic: <output folder>/<game XML>_patched.xml"));
		pl2->addRow(tr("Patched XML"), _patchedXml);
		_btnPatchApply = new QPushButton(tr("Apply patch now"));
		_patchStatus = new QLabel; _patchStatus->setWordWrap(true);
		auto* prow3 = new QHBoxLayout; prow3->addWidget(_btnPatchApply); prow3->addWidget(_patchStatus, 1);
		pl2->addRow(prow3);
		dl->addWidget(pb);
		connect(_patchFile, &QLineEdit::textEdited, this, [this] { onSettingsEdited(); });
		connect(_patchedXml, &QLineEdit::textEdited, this, [this] { onSettingsEdited(); });
		connect(pbrowse, &QPushButton::clicked, this, [this] {
			const QString f = QFileDialog::getOpenFileName(this, tr("XML patch file"), _project.patchPath().isEmpty() ? _project.folder() : _project.patchPath(), tr("XML patch (*.xspatch *.xml);;All files (*)"));
			if (f.isEmpty()) return;
			_patchFile->setText(_project.rel(f)); onSettingsEdited();
		});
		connect(pnew, &QPushButton::clicked, this, [this] {
			if (!_hasProject) return;
			const QString start = _project.folder() + "/data/" + (_project.name.isEmpty() ? QStringLiteral("game") : _project.name.simplified().replace(' ', '_')) + ".xspatch";
			const QString f = QFileDialog::getSaveFileName(this, tr("New XML patch"), start, tr("XML patch (*.xspatch *.xml)"), nullptr, QFileDialog::DontConfirmOverwrite);
			if (f.isEmpty()) return;
			if (!QFileInfo::exists(f))
			{
				QDir().mkpath(QFileInfo(f).absolutePath());
				QFile out(f);
				if (!out.open(QIODevice::WriteOnly) || out.write(xmlpatch::templateText()) < 0) { QMessageBox::warning(this, tr("New XML patch"), tr("Could not write %1").arg(QDir::toNativeSeparators(f))); return; }
			}
			_patchFile->setText(_project.rel(f)); onSettingsEdited();
			QDesktopServices::openUrl(QUrl::fromLocalFile(f));
		});
		connect(_btnPatchEdit, &QPushButton::clicked, this, [this] { if (!_project.patchPath().isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(_project.patchPath())); });
		connect(_btnPatchApply, &QPushButton::clicked, this, [this] {
			QString xml, err; QStringList log;
			_project.patchStamp.clear();   // force
			if (!prepareBuildXml(&xml, &err, &log)) { _patchStatus->setText(tr("<span style='color:#b3261e'>%1</span>").arg(err.toHtmlEscaped())); return; }
			_patchStatus->setText(log.join("<br>").toHtmlEscaped().replace("&lt;br&gt;", "<br>"));
			updateDataStatus();
		});
	}
	connect(_autoBuild, &QCheckBox::toggled, this, [this] { onSettingsEdited(); });
	dl->addSpacing(8);
	dl->addWidget(_dataStatus);
	auto* vb = new QHBoxLayout; vb->addWidget(_btnViewData); vb->addStretch(1);
	dl->addLayout(vb);
	dl->addStretch(1);
	tabs->addTab(scrollPage(data), tr("Data"));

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
		rem->setEnabled(false);   // only with something selected
		connect(list, &QListWidget::itemSelectionChanged, rem, [list, rem] { rem->setEnabled(!list->selectedItems().isEmpty()); });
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
	makeList(tr("Mission folders"), tr("- Mission Director files (.xml, .pck). Empty = the director folder of the project."), _missionDirs, tr("Add folder..."),
		[this] { QString d = QFileDialog::getExistingDirectory(this, tr("Add mission folder"), _project.folder()); if (!d.isEmpty()) addToList(_missionDirs, d); },
		[this] { removeFromList(_missionDirs, _project.missionDirs); });
	makeList(tr("Library files"), tr("- individual library files (you can also mark them in the script list)."), _libFiles, tr("Add files..."),
		[this] { for (const QString& f : QFileDialog::getOpenFileNames(this, tr("Add library files"), _project.folder(), tr("XScript files (*.xs);;All files (*)"))) addToList(_libFiles, f); },
		[this] { removeFromList(_libFiles, _project.libraryFiles); });
	ll->addStretch(1);
	tabs->addTab(scrollPage(lib), tr("Scripts && libraries"));

	// Compile
	auto* comp = new QWidget;
	auto* cl = new QFormLayout(comp);
	auto* cinfo = new QLabel(tr("<b>Compile</b> turns every script (not the library files) into a game script (.xml or packed .pck) using the project's data file. "
		"Use Tools > Compile project (F7), or right-click scripts in the list to compile just those."));
	cinfo->setWordWrap(true);
	cl->addRow(cinfo);
	_compDir = new QLineEdit;
	_compDir->setPlaceholderText("compiled");
	_btnBrowseComp = new QPushButton(tr("Browse..."));
	auto* crow = new QHBoxLayout;
	crow->addWidget(_compDir, 1); crow->addWidget(_btnBrowseComp);
	cl->addRow(tr("Output folder"), crow);
	_compFormat = new QComboBox;
	_compFormat->addItem(tr("XML (.xml)"), "xml");
	_compFormat->addItem(tr("Packed (.pck)"), "pck");
	_compFormat->setToolTip(tr("The default format of the compiled scripts. Individual scripts can override it: right-click a script > Output format."));
	cl->addRow(tr("Output format"), _compFormat);
	connect(_compFormat, &QComboBox::currentIndexChanged, this, [this] { onSettingsEdited(); if (!_loading && _hasProject) refreshScripts(); });
	_autoVersion = new QCheckBox(tr("Raise #VERSION automatically when a script has changed since it was last compiled"));
	_autoVersion->setToolTip(tr("Keeps a CRC of each script at its last successful compile (in <project>.xsver). When the script differs, its #VERSION is raised by one before compiling (one is added when the script has none). A script can override this: right-click > Auto version."));
	cl->addRow(_autoVersion);
	connect(_autoVersion, &QCheckBox::toggled, this, &MainWindow::onSettingsEdited);
	_defines = new QLineEdit;
	_defines->setPlaceholderText(tr("e.g. DEBUG MYMOD (space separated, like --define:NAME)"));
	cl->addRow(tr("Defines"), _defines);
	_sendDiag = new QCheckBox(tr("Send errors and warnings to Visual Studio Code (squiggles and the Problems panel, needs XScript extension 2.3.0)"));
	_sendDiag->setChecked(true);
	cl->addRow(_sendDiag);
	connect(_sendDiag, &QCheckBox::toggled, this, &MainWindow::onSettingsEdited);
	{
		auto* tbox = new QWidget;
		auto* tf = new QFormLayout(tbox);
		tf->setContentsMargins(0, 0, 0, 0);
		_textOn = new QCheckBox(tr("Write the default texts of T() and #text to a game text file when compiling (--text)"));
		tf->addRow(_textOn);
		_textFile = new QLineEdit;
		_textFile->setPlaceholderText(tr("e.g. t/0001-L044.xml"));
		_btnTextBrowse = new QPushButton(tr("Browse..."));
		_btnTextBrowse->setToolTip(tr("Pick an existing text file: it is copied into the project folder (t/)"));
		auto* trow = new QHBoxLayout;
		trow->addWidget(_textFile, 1); trow->addWidget(_btnTextBrowse);
		tf->addRow(tr("Text file"), trow);
		_textId = new QSpinBox; _textId->setRange(0, 9999); _textId->setValue(1);
		_textId->setToolTip(tr("The file number in the name: 1 gives 0001-L044.xml"));
		_textLang = new QSpinBox; _textLang->setRange(0, 999); _textLang->setValue(44);
		_textLangName = new QLabel;
		_textLangName->setObjectName("muted");
		_textFmt = new QComboBox;
		_textFmt->addItem(".xml", "xml");
		_textFmt->addItem(".pck", "pck");
		if (!bridge::hasGameArchiveSupport())
		{
			// the library needs the game archive support to pack a .pck
			_textFmt->setItemData(1, tr("Needs a build with game archive support"), Qt::ToolTipRole);
		}
		auto* idrow = new QHBoxLayout;
		idrow->addWidget(new QLabel(tr("ID"))); idrow->addWidget(_textId);
		idrow->addSpacing(12);
		idrow->addWidget(new QLabel(tr("Language"))); idrow->addWidget(_textLang); idrow->addWidget(_textLangName);
		idrow->addSpacing(12);
		idrow->addWidget(new QLabel(tr("Format"))); idrow->addWidget(_textFmt);
		idrow->addStretch(1);
		tf->addRow(tr("Name from"), idrow);
		auto* thint = new QLabel(tr("Changing the ID, language or format sets the file name (t/<ID>-L<language>.<format>). The compiler creates the file when it does not exist and otherwise adds or replaces only its own texts. Page ids get the game's text prefix automatically (39 for X3FL)."));
		thint->setWordWrap(true);
		thint->setObjectName("muted");
		tf->addRow(thint);
		cl->addRow(tbox);
		connect(_textOn, &QCheckBox::toggled, this, [this](bool on) {
			if (_loading) return;
			if (on && _textFile->text().trimmed().isEmpty()) generateTextName();
			updateTextControls();
			onSettingsEdited();
		});
		connect(_textFile, &QLineEdit::textEdited, this, [this](const QString& t) { readTextName(t); onSettingsEdited(); });
		connect(_textId, qOverload<int>(&QSpinBox::valueChanged), this, [this] { if (!_loading) generateTextName(); });
		connect(_textLang, qOverload<int>(&QSpinBox::valueChanged), this, [this] { if (!_loading) generateTextName(); });
		connect(_textFmt, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!_loading) generateTextName(); });
		connect(_btnTextBrowse, &QPushButton::clicked, this, &MainWindow::browseTextFile);
	}
	{
		auto* ilab = new QLabel("<b>" + tr("Global includes") + "</b> <span style='color:#6b7280'>" + tr("- added to the start of every compiled script, as if each began with #include (the --include option). They are library files: never compiled on their own.") + "</span>");
		ilab->setWordWrap(true);
		_includes = new QListWidget;
		_includes->setSelectionMode(QAbstractItemView::ExtendedSelection);
		auto* irow = new QHBoxLayout;
		auto* iadd = new QPushButton(tr("Add files..."));
		auto* irem = new QPushButton(tr("Remove"));
		irow->addWidget(iadd); irow->addWidget(irem); irow->addStretch(1);
		irem->setEnabled(false);
		connect(_includes, &QListWidget::itemSelectionChanged, irem, [this, irem] { irem->setEnabled(!_includes->selectedItems().isEmpty()); });
		auto* iw = new QWidget;
		auto* iv = new QVBoxLayout(iw);
		iv->setContentsMargins(0, 0, 0, 0);
		iv->addWidget(ilab); iv->addWidget(_includes); iv->addLayout(irow);
		cl->addRow(iw);
		connect(iadd, &QPushButton::clicked, this, [this] {
			for (const QString& f : QFileDialog::getOpenFileNames(this, tr("Add global include files"), _project.folder(), tr("XScript files (*.xs);;All files (*)"))) addToList(_includes, f);
		});
		connect(irem, &QPushButton::clicked, this, [this] { removeFromList(_includes, _project.includeFiles); });
	}
	{
		auto* dlab = new QLabel("<b>" + tr("Include folders") + "</b> <span style='color:#6b7280'>" + tr("- #include \"file.xs\" is also looked up in these folders (the --includedir option), after the including file's own folder. The library folders are searched too, after these.") + "</span>");
		dlab->setWordWrap(true);
		_includeDirs = new QListWidget;
		_includeDirs->setSelectionMode(QAbstractItemView::ExtendedSelection);
		auto* drow = new QHBoxLayout;
		auto* dadd = new QPushButton(tr("Add folder..."));
		auto* drem = new QPushButton(tr("Remove"));
		drow->addWidget(dadd); drow->addWidget(drem); drow->addStretch(1);
		drem->setEnabled(false);
		connect(_includeDirs, &QListWidget::itemSelectionChanged, drem, [this, drem] { drem->setEnabled(!_includeDirs->selectedItems().isEmpty()); });
		auto* dw = new QWidget;
		auto* dv = new QVBoxLayout(dw);
		dv->setContentsMargins(0, 0, 0, 0);
		dv->addWidget(dlab); dv->addWidget(_includeDirs); dv->addLayout(drow);
		cl->addRow(dw);
		connect(dadd, &QPushButton::clicked, this, [this] {
			const QString d = QFileDialog::getExistingDirectory(this, tr("Add include folder"), _project.folder());
			if (!d.isEmpty()) addToList(_includeDirs, d);
		});
		connect(drem, &QPushButton::clicked, this, [this] { removeFromList(_includeDirs, _project.includeDirs); });
	}
	{
		auto* wlab = new QLabel("<b>" + tr("Warnings") + "</b> <span style='color:#6b7280'>" + tr("- what the compiler does with each warning: Warning reports it (the default), Error makes it stop the compile (the --error option), Ignore does not report it at all, like #pragma warning disable for the whole compile (the --ignoreWarning option).") + "</span>");
		wlab->setWordWrap(true);
		_warnTable = new QTableWidget(compileWarnings().size(), 2);
		_warnTable->setHorizontalHeaderLabels({ tr("Warning"), tr("Handling") });
		_warnTable->verticalHeader()->hide();
		_warnTable->setSelectionMode(QAbstractItemView::NoSelection);
		_warnTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		_warnTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
		_warnTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		_warnTable->setMinimumHeight(220);
		int row = 0;
		for (const CompileWarning& w : compileWarnings())
		{
			auto* name = new QTableWidgetItem(QString("#%1  %2 - %3").arg(w.id).arg(w.name, w.text));
			name->setToolTip(QString("--error:%1  /  --ignoreWarning:%1").arg(w.name));
			_warnTable->setItem(row, 0, name);
			auto* mode = new QComboBox;   // what the compiler does with the warning
			mode->addItem(tr("Warning"));   // 0: reported, the compile goes on (the default)
			mode->addItem(tr("Error"));     // 1: reported as an error, the compile fails (--error)
			mode->addItem(tr("Ignore"));    // 2: not reported (--ignoreWarning)
			mode->setToolTip(tr("Warning: reported, the compile goes on. Error: the compile fails when it is given (--error). Ignore: not reported at all (--ignoreWarning)."));
			_warnTable->setCellWidget(row, 1, mode);
			connect(mode, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
				if (_loading) return;
				storeWarnings();
				onSettingsEdited();
			});
			++row;
		}
		auto* ww = new QWidget;
		auto* wv = new QVBoxLayout(ww);
		wv->setContentsMargins(0, 0, 0, 0);
		wv->addWidget(wlab); wv->addWidget(_warnTable);
		cl->addRow(ww);
	}
	tabs->addTab(scrollPage(comp), tr("Compile"));
	{
		auto* tw = new QWidget;
		auto* tv = new QVBoxLayout(tw);
		_textInfo = new QLabel;
		_textInfo->setWordWrap(true);
		tv->addWidget(_textInfo);
		_textTable = new QTableWidget(0, 4);
		_textTable->setHorizontalHeaderLabels({ tr("Page"), tr("ID"), tr("Text"), tr("Source") });
		_textTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
		_textTable->horizontalHeader()->setStretchLastSection(false);
		_textTable->setColumnWidth(0, 70); _textTable->setColumnWidth(1, 70); _textTable->setColumnWidth(3, 220);
		_textTable->verticalHeader()->setVisible(false);
		_textTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		tv->addWidget(_textTable, 1);
		auto* trow = new QHBoxLayout;
		auto* tadd = new QPushButton(tr("Add text"));
		auto* tdel = new QPushButton(tr("Delete selected"));
		trow->addWidget(tadd); trow->addWidget(tdel); trow->addStretch(1);
		tdel->setEnabled(false);   // only when a text added by hand is selected (the locked ones cannot be deleted)
		connect(_textTable, &QTableWidget::itemSelectionChanged, tdel, [this, tdel] {
			bool any = false;
			for (const QModelIndex& i : _textTable->selectionModel()->selectedRows()) if (i.row() >= _project.generatedTexts.size()) any = true;
			tdel->setEnabled(any);
		});
		tv->addLayout(trow);
		tabs->addTab(scrollPage(tw), tr("Texts"));
		auto* pw = new QWidget;
		auto* pf = new QFormLayout(pw);
		auto* pnote = new QLabel(tr("Packages the compiled scripts (and the text file, when it is turned on) in the game's folder layout: scripts/ and t/. Extra files can be added below (readmes are in the script list, in the Readme folder of the project). Compile the project first. Choose the package type below; the package information for the SPK script is on the General tab."));
		pnote->setWordWrap(true);
		pf->addRow(pnote);
		_pkgDir = new QLineEdit; _pkgDir->setPlaceholderText("package");
		pf->addRow(tr("Package folder"), _pkgDir);

		auto* ebox = new QGroupBox(tr("Extra files"));
		auto* el = new QVBoxLayout(ebox);
		auto* enote = new QLabel(tr("Other files for the package (images, documents, data). The file type sets the SPK keyword and, for most types, the folder in the package (config.json, fileTypes); the destination is then only a sub-folder or name below it. A folder keeps its layout below the destination; a destination ending in / puts the file in that folder."));
		enote->setWordWrap(true);
		el->addWidget(enote);
		_pkgFiles = new QTableWidget(0, 4);
		_pkgFiles->setHorizontalHeaderLabels({ tr("Source"), tr("Destination"), tr("Include in"), tr("File type") });
		// fixed (user-resizable) column widths: when the page is narrower the table scrolls by itself, the page does not
		_pkgFiles->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
		_pkgFiles->horizontalHeader()->setStretchLastSection(true);
		_pkgFiles->setColumnWidth(0, 220); _pkgFiles->setColumnWidth(1, 180); _pkgFiles->setColumnWidth(2, 110); _pkgFiles->setColumnWidth(3, 150);
		_pkgFiles->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
		_pkgFiles->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
		_pkgFiles->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);   // its own width never widens the page
		_pkgFiles->verticalHeader()->setVisible(false);
		_pkgFiles->setSelectionBehavior(QAbstractItemView::SelectRows);
		_pkgFiles->setMinimumHeight(140);
		el->addWidget(_pkgFiles);
		auto* erow = new QHBoxLayout;
		auto* efile = new QPushButton(tr("Add file..."));
		auto* efolder = new QPushButton(tr("Add folder..."));
		auto* edel = new QPushButton(tr("Remove selected"));
		erow->addWidget(efile); erow->addWidget(efolder); erow->addWidget(edel); erow->addStretch(1);
		el->addLayout(erow);
		pf->addRow(ebox);
		_pkgSpkLines = new QPlainTextEdit; _pkgSpkLines->setMaximumHeight(70);
		_pkgSpkLines->setPlaceholderText(tr("extra lines for the SPK packager script, one per line (written before the saving section)"));
		_pkgSpkBox = new QWidget;
		auto* spkForm = new QFormLayout(_pkgSpkBox);
		spkForm->setContentsMargins(0, 0, 0, 0);
		spkForm->addRow(tr("Extra SPK lines"), _pkgSpkLines);
		auto* sbox = new QGroupBox(tr("spktool (builds the .spk from the packager script)"));
		auto* sl = new QFormLayout(sbox);
		_spkBuild = new QCheckBox(tr("Build the SPK with spktool after creating the script"));
		_spkBuiltinInfo = new QLabel;   // the tool that will be used (chosen in Tools > Settings)
		_spkBuiltinInfo->setStyleSheet("color:#666;");
		_spkBuiltinInfo->setWordWrap(true);
		_spkBuiltinInfo->setMinimumWidth(40);
		auto* spkSettings = new QPushButton(tr("Settings..."));
		spkSettings->setToolTip(tr("Choose the spktool and its arguments (application settings, the same for every project)"));
		auto* r1 = new QHBoxLayout; r1->addWidget(new QLabel(tr("Tool"))); r1->addWidget(_spkBuiltinInfo, 1); r1->addWidget(spkSettings);
		sl->addRow(_spkBuild); sl->addRow(r1);
		connect(spkSettings, &QPushButton::clicked, this, [this] { showSettings("spktool"); });
		_pkgExportZip = new QCheckBox(tr("Also create a zip with the SPK (ExportZip)"));
		_pkgExportZip->setToolTip(tr("Adds \"ExportZip: <game id> $SAVEDIR/$AUTOSAVE\" (e.g. X3FL) to the packager script: spktool writes a zip next to the SPK"));
		spkForm->addRow(_pkgExportZip);
		connect(_pkgExportZip, &QCheckBox::toggled, this, &MainWindow::onSettingsEdited);
		_pkgSpktoolBox = sbox;
		auto* tbox = new QGroupBox(tr("Package type"));
		auto* tl = new QHBoxLayout(tbox);
		_pkgTypeSpk = new QRadioButton(tr("SPK"));
		_pkgTypeSpk->setToolTip(tr("Creates a packager script and builds a new SPK from it with spktool"));
		_pkgTypeZip = new QRadioButton(tr("ZIP"));
		_pkgTypeZip->setToolTip(tr("Creates a zip with the files in the game folder layout"));
		_pkgTypeAppend = new QRadioButton(tr("Append"));
		_pkgTypeAppend->setToolTip(tr("Adds the files to an existing SPK with spktool and sets the package information"));
		tl->addWidget(_pkgTypeSpk); tl->addWidget(_pkgTypeZip); tl->addWidget(_pkgTypeAppend); tl->addStretch(1);
		_pkgTypeSpk->setChecked(true);
		pf->addRow(tbox);
		_pkgAppendBox = new QWidget;
		auto* apl = new QHBoxLayout(_pkgAppendBox);
		apl->setContentsMargins(0, 0, 0, 0);
		_pkgAppendTo = new QLineEdit; _pkgAppendTo->setPlaceholderText(tr("the SPK file to add the files to"));
		auto* apb = new QPushButton(tr("Browse..."));
		apl->addWidget(new QLabel(tr("SPK to append to"))); apl->addWidget(_pkgAppendTo, 1); apl->addWidget(apb);
		pf->addRow(_pkgAppendBox);
		connect(_pkgAppendTo, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
		connect(apb, &QPushButton::clicked, this, [this] {
			const QString f = QFileDialog::getOpenFileName(this, tr("SPK to append to"), _hasProject ? _project.folder() : QString(), tr("SPK packages (*.spk);;All files (*)"));
			if (f.isEmpty()) return;
			_pkgAppendTo->setText(QDir::toNativeSeparators(_project.relUp(f)));
			onSettingsEdited();
		});
		pf->addRow(_pkgSpkBox);
		pf->addRow(_pkgSpktoolBox);
		updateSpkControls();
		connect(_spkBuild, &QCheckBox::toggled, this, &MainWindow::onSettingsEdited);
		auto* prow = new QHBoxLayout;
		auto* ppack = new QPushButton(tr("Package"));
		ppack->setToolTip(tr("Creates the package of the selected type from the options above"));
		QFont pbf = ppack->font(); pbf.setBold(true); ppack->setFont(pbf);
		auto* popen = new QPushButton(tr("Open folder"));
		auto* pimport = new QPushButton(tr("Import SPK script..."));
		pimport->setToolTip(tr("Reads an existing packager script: the package information, the extra files (by file type), readmes and other lines are taken into the project; scripts and texts are skipped"));
		prow->addWidget(ppack); prow->addWidget(popen); prow->addStretch(1); prow->addWidget(pimport);
		auto* ptab = new QWidget;   // scrolling page above, the buttons below it (always visible)
		auto* ptabl = new QVBoxLayout(ptab);
		ptabl->setContentsMargins(0, 0, 0, 0);
		auto* pscroll = new QScrollArea;   // the tab is taller than the window once the readme and extra file lists are filled
		pscroll->setWidgetResizable(true);
		pscroll->setFrameShape(QFrame::NoFrame);
		pscroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);   // only when something else on the page cannot shrink
		pscroll->setWidget(pw);
		ptabl->addWidget(pscroll, 1);
		auto* pbar = new QWidget;
		auto* pbarl = new QHBoxLayout(pbar);
		pbarl->setContentsMargins(9, 6, 9, 6);
		pbarl->addLayout(prow);
		ptabl->addWidget(pbar);
		tabs->addTab(ptab, tr("Package"));
		connect(_pkgDir, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
		connect(_pkgSpkLines, &QPlainTextEdit::textChanged, this, &MainWindow::onSettingsEdited);
		connect(_pkgFiles, &QTableWidget::cellChanged, this, [this] { if (!_pkgFilesFilling) onSettingsEdited(); });
		connect(efile, &QPushButton::clicked, this, [this] {
			const QStringList fs = QFileDialog::getOpenFileNames(this, tr("Add files to the package"), _hasProject ? _project.folder() : QString());
			for (const QString& f : fs) addPackageFile(f);
		});
		connect(efolder, &QPushButton::clicked, this, [this] {
			const QString d = QFileDialog::getExistingDirectory(this, tr("Add a folder to the package"), _hasProject ? _project.folder() : QString());
			if (!d.isEmpty()) addPackageFile(d);
		});
		connect(edel, &QPushButton::clicked, this, [this] {
			QList<int> rows;
			for (const QModelIndex& i : _pkgFiles->selectionModel()->selectedRows()) rows << i.row();
			std::sort(rows.begin(), rows.end(), std::greater<int>());
			if (rows.isEmpty()) return;
			_pkgFilesFilling = true;
			for (int r : rows) _pkgFiles->removeRow(r);
			_pkgFilesFilling = false;
			onSettingsEdited();
		});
		connect(pimport, &QPushButton::clicked, this, [this] { importSpkScript(QString(), -1); });
		connect(ppack, &QPushButton::clicked, this, [this] { onSettingsEdited(); if (_project.pkgType == "append") makeAppend(); else makePackage(_project.pkgType == "zip"); });
		for (QRadioButton* rb : { _pkgTypeSpk, _pkgTypeZip, _pkgTypeAppend }) connect(rb, &QRadioButton::toggled, this, [this] { updatePackageType(); onSettingsEdited(); });
		connect(popen, &QPushButton::clicked, this, [this] {
			const QString d = _project.abs(_project.pkgDir.isEmpty() ? QStringLiteral("package") : _project.pkgDir);
			QDir().mkpath(d);
			QDesktopServices::openUrl(QUrl::fromLocalFile(d));
		});
		connect(_textTable, &QTableWidget::cellChanged, this, &MainWindow::textCellChanged);
		connect(tadd, &QPushButton::clicked, this, [this] {
			int page = 9620, id = 1;
			if (!_project.extraTexts.isEmpty()) { page = _project.extraTexts.last().page; id = _project.extraTexts.last().id + 1; }
			else if (!_project.generatedTexts.isEmpty()) page = _project.generatedTexts.last().page;
			for (;;)
			{
				bool used = false;
				for (const TextEntry& t : _project.generatedTexts + _project.extraTexts) if (t.page == page && t.id == id) { used = true; break; }
				if (!used) break;
				++id;
			}
			TextEntry t; t.page = page; t.id = id;
			_project.extraTexts << t;
			markDirty();
			refreshTexts();
			_textTable->setCurrentCell(_textTable->rowCount() - 1, 2);
			_textTable->editItem(_textTable->item(_textTable->rowCount() - 1, 2));
		});
		connect(tdel, &QPushButton::clicked, this, [this] {
			QList<int> rows;
			for (const QModelIndex& i : _textTable->selectionModel()->selectedRows()) rows << i.row();
			std::sort(rows.begin(), rows.end(), std::greater<int>());
			const int gen = _project.generatedTexts.size();
			bool any = false;
			for (int r : rows) if (r >= gen) { _project.extraTexts.removeAt(r - gen); any = true; }
			if (any) { markDirty(); refreshTexts(); }
		});
	}
	connect(_compDir, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
	connect(_defines, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
	connect(_btnBrowseComp, &QPushButton::clicked, this, [this] {
		const QString d = QFileDialog::getExistingDirectory(this, tr("Output folder"), _project.compileDirPath());
		if (d.isEmpty()) return;
		_compDir->setText(_project.rel(d));
		onSettingsEdited();
	});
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
	auto* newScriptBtn = new QPushButton(tr("New script..."));
	newScriptBtn->setToolTip(tr("Create a script with its description, version, return types and arguments (Ctrl+Shift+N)"));
	connect(newScriptBtn, &QPushButton::clicked, this, &MainWindow::newScript);
	rt->addWidget(st); rt->addWidget(_filter, 1); rt->addWidget(_showLibs); rt->addWidget(newScriptBtn); rt->addWidget(refresh);
	rv->addLayout(rt);
	_scripts = new QTreeWidget;
	_scripts->setColumnCount(5);
	_scripts->setHeaderLabels({ tr("Script"), tr("Type"), tr("Status"), tr("Output"), tr("Description") });
	_scripts->setColumnWidth(0, 280);
	_scripts->setColumnWidth(1, 100);
	_scripts->setColumnWidth(2, 150);
	_scripts->setColumnWidth(3, 70);
	_scripts->setSelectionMode(QAbstractItemView::ExtendedSelection);
	_scripts->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_scripts->setAlternatingRowColors(true);
	_scripts->setUniformRowHeights(true);
	_scripts->setContextMenuPolicy(Qt::CustomContextMenu);
	_scripts->setAcceptDrops(true);
	_scripts->viewport()->setAcceptDrops(true);
	_scripts->viewport()->installEventFilter(this);
	_count = new QLabel;
	_count->setObjectName("muted");
	rv->addWidget(_scripts, 1);
	rv->addWidget(_count);
	split->addWidget(right);
	split->setStretchFactor(1, 1);
	split->setSizes({ 700, 480 });
	_stack->addWidget(page);

	// wiring
	for (QLineEdit* e : { _name, _author, _version, _website, _dataFile }) connect(e, &QLineEdit::textEdited, this, &MainWindow::onSettingsEdited);
	connect(_desc, &QPlainTextEdit::textChanged, this, &MainWindow::onSettingsEdited);
	connect(_modeBuild, &QRadioButton::toggled, this, &MainWindow::onSettingsEdited);
	connect(_modeBuiltin, &QRadioButton::toggled, this, &MainWindow::onSettingsEdited);
	connect(_builtinData, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] { if (!_loading) onSettingsEdited(); });
	fillBuiltinData();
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
	connect(_scripts, &QTreeWidget::customContextMenuRequested, this, &MainWindow::showScriptMenu);
	{
		auto* del = new QShortcut(QKeySequence::Delete, _scripts);
		del->setContext(Qt::WidgetShortcut);
		connect(del, &QShortcut::activated, this, &MainWindow::deleteSelectedScripts);
	}
	connect(_scripts, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int) {
		const QString mp = it->data(0, Qt::UserRole + 7).toString();   // a mission file: edited in Visual Studio Code
		if (!mp.isEmpty()) { editMissionFile(mp); return; }
		if (it->data(0, Qt::UserRole + 3).toString() == "M") return;
		const QString tp = it->data(0, Qt::UserRole + 6).toString();   // a game text file: shown in the Game Texts page
		if (!tp.isEmpty()) { viewTextFiles({ tp }); return; }
		if (it->data(0, Qt::UserRole + 3).toString() == "T") { viewTextFiles(projectTextFiles()); return; }
		const QString rp = it->data(0, Qt::UserRole + 5).toString();   // a readme file
		if (!rp.isEmpty()) { QDesktopServices::openUrl(QUrl::fromLocalFile(rp)); return; }
		const QString p = it->data(0, Qt::UserRole).toString();
		if (p.isEmpty()) return;
		if (!findVsCode().isEmpty()) editInVsCode({ p });
		else QDesktopServices::openUrl(QUrl::fromLocalFile(p));
	});
	_stack->setCurrentIndex(0);
}

// the bar along the bottom: compile status, a progress bar, and a button for the compile output
void MainWindow::buildCompileBar()
{
	_compStatus = new QLabel;
	_compProgress = new QProgressBar;
	_compProgress->setFixedWidth(220);
	_compProgress->setTextVisible(true);
	_compProgress->setVisible(false);
	_btnCompLog = new QPushButton(tr("Compile output"));
	_btnCompLog->setCheckable(true);
	_btnCompLog->setFlat(true);
	statusBar()->addPermanentWidget(_compStatus);
	_btnCompCancel = new QToolButton;
	_btnCompCancel->setText(tr("Cancel"));
	_btnCompCancel->setToolTip(tr("Stop compiling after the script being compiled (Shift+F7)"));
	_btnCompCancel->setVisible(false);
	connect(_btnCompCancel, &QToolButton::clicked, this, &MainWindow::cancelCompile);
	statusBar()->addPermanentWidget(_compProgress);
	statusBar()->addPermanentWidget(_btnCompCancel);
	statusBar()->addPermanentWidget(_btnCompLog);
	_compLog = new QPlainTextEdit;
	_compLog->setReadOnly(true);
	_compLog->setLineWrapMode(QPlainTextEdit::NoWrap);
	_compLog->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
	_compDock = new QDockWidget(tr("Compile output"), this);
	_compDock->setObjectName("compileDock");
	_compProblems = new QTableWidget(0, 5);
	_compProblems->setHorizontalHeaderLabels({ tr("Type"), tr("Script"), tr("Location"), tr("Code"), tr("Message") });
	_compProblems->setEditTriggers(QAbstractItemView::NoEditTriggers);
	_compProblems->setSelectionBehavior(QAbstractItemView::SelectRows);
	_compProblems->setAlternatingRowColors(true);
	_compProblems->verticalHeader()->setVisible(false);
	_compProblems->horizontalHeader()->setStretchLastSection(true);
	_compProblems->setWordWrap(false);
	_compProblems->setSortingEnabled(true);
	_compProblems->horizontalHeader()->setSortIndicatorShown(true);
	_compProblems->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);   // compile order until a column header is clicked
	_compProblems->setColumnWidth(0, 70); _compProblems->setColumnWidth(1, 180); _compProblems->setColumnWidth(2, 220); _compProblems->setColumnWidth(3, 50);
	connect(_compProblems, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
		QTableWidgetItem* it = _compProblems->item(row, 0);
		if (!it) return;
		const QString file = it->data(Qt::UserRole).toString();
		if (file.isEmpty()) return;
		editInVsCode({}, file, it->data(Qt::UserRole + 1).toInt(), it->data(Qt::UserRole + 2).toInt());
	});
	_compTabs = new QTabWidget;
	_compTabs->setDocumentMode(true);
	_compTabs->tabBar()->setDrawBase(false);   // no line along the tab bar (it stopped at the filter buttons)
	_compTabs->setStyleSheet("QTabWidget::pane { border: none; }");
	_compTabs->addTab(_compLog, tr("Output"));
	_compTabs->addTab(_compProblems, tr("Errors && warnings"));
	{
		auto* corner = new QWidget;
		auto* cl = new QHBoxLayout(corner);
		cl->setContentsMargins(0, 0, 4, 0);
		cl->setSpacing(4);
		auto mk = [&](const QString& text, const QString& tip) {
			auto* b = new QToolButton;
			b->setText(text); b->setToolTip(tip);
			b->setCheckable(true); b->setChecked(true);
			b->setToolButtonStyle(Qt::ToolButtonTextOnly);
			connect(b, &QToolButton::toggled, this, [this] { applyProblemFilter(); });
			cl->addWidget(b);
			return b;
		};
		_filtErrors = mk(tr("Errors (0)"), tr("Show or hide the errors"));
		_filtWarnings = mk(tr("Warnings (0)"), tr("Show or hide the warnings"));
		_compTabs->setCornerWidget(corner, Qt::TopRightCorner);
	}
	_compDock->setWidget(_compTabs);
	_compDock->setFeatures(QDockWidget::DockWidgetClosable);
	addDockWidget(Qt::BottomDockWidgetArea, _compDock);
	// (the bar with grip dots between the window and the compile panel is styled by the theme)
	_compDock->hide();
	connect(_btnCompLog, &QPushButton::toggled, _compDock, &QWidget::setVisible);
	connect(_compDock, &QDockWidget::visibilityChanged, _btnCompLog, &QPushButton::setChecked);
}

void MainWindow::addProblemRows(const QString& scriptPath, const QList<Diag>& msgs)
{
	_compProblems->setSortingEnabled(false);   // rows are inserted unsorted; sorting while inserting would move them
	for (const Diag& d : msgs)
	{
		const int r = _compProblems->rowCount();
		_compProblems->insertRow(r);
		QString loc = QFileInfo(d.file.isEmpty() ? scriptPath : d.file).fileName();
		if (d.line > 0) loc += QStringLiteral(":%1").arg(d.line) + (d.column > 0 ? QStringLiteral(":%1").arg(d.column) : QString());
		QString msg = d.message.isEmpty() ? d.text : d.message;
		const QStringList cells = { d.error ? tr("Error") : tr("Warning"), QFileInfo(scriptPath).fileName(), loc, QString(), msg.section('\n', 0, 0) };
		for (int c = 0; c < cells.size(); ++c)
		{
			auto* it = new QTableWidgetItem(cells[c]);
			it->setForeground(d.error ? QColor(179, 38, 30) : QColor(161, 92, 0));
			if (c == 3 && d.code) it->setData(Qt::DisplayRole, d.code);   // a number, so the column sorts numerically
			it->setData(Qt::UserRole, QFileInfo::exists(d.file) ? d.file : scriptPath);
			it->setData(Qt::UserRole + 3, scriptPath);   // the script that was compiled (the message may be in an included file)
			it->setData(Qt::UserRole + 1, d.line);
			it->setData(Qt::UserRole + 2, d.column);
			it->setToolTip(d.text + tr("\n\nDouble-click to open in Visual Studio Code"));
			_compProblems->setItem(r, c, it);
		}
	}
	int e = 0, w = 0;
	for (int r = 0; r < _compProblems->rowCount(); ++r) (_compProblems->item(r, 0)->text() == tr("Error") ? e : w)++;
	_compTabs->setTabText(1, e + w ? tr("Errors && warnings (%1 / %2)").arg(e).arg(w) : tr("Errors && warnings"));
	_filtErrors->setText(tr("Errors (%1)").arg(e));
	_filtWarnings->setText(tr("Warnings (%1)").arg(w));
	_compProblems->setSortingEnabled(true);
	applyProblemFilter();
}

void MainWindow::applyProblemFilter()
{
	const QString err = tr("Error");
	for (int r = 0; r < _compProblems->rowCount(); ++r)
	{
		const bool isErr = _compProblems->item(r, 0)->text() == err;
		_compProblems->setRowHidden(r, isErr ? !_filtErrors->isChecked() : !_filtWarnings->isChecked());
	}
}

void MainWindow::refreshTexts()
{
	if (!_textTable) return;
	_textFilling = true;
	QList<TextEntry> gen = _project.generatedTexts;
	std::sort(gen.begin(), gen.end(), [](const TextEntry& a, const TextEntry& b) { return a.page != b.page ? a.page < b.page : a.id < b.id; });
	_project.generatedTexts = gen;
	QSet<QPair<int, int>> genKeys, seen;
	for (const TextEntry& t : gen) genKeys.insert({ t.page, t.id });
	_textTable->setRowCount(gen.size() + _project.extraTexts.size());
	const bool dkTheme = theme::isDark();
	const QColor grey(120, 120, 120), lockBg = dkTheme ? QColor(48, 50, 58) : QColor(236, 236, 236), bad = dkTheme ? QColor(74, 38, 38) : QColor(255, 220, 215);
	int conflicts = 0;
	auto setRow = [&](int row, const TextEntry& t, bool locked, bool conflict) {
		const QString cells[4] = { QString::number(t.page), QString::number(t.id), t.text, locked ? (t.source.isEmpty() ? t.script : t.source) : tr("added by hand") };
		for (int c = 0; c < 4; ++c)
		{
			auto* it = new QTableWidgetItem(cells[c]);
			Qt::ItemFlags fl = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
			if (!locked && c < 3) fl |= Qt::ItemIsEditable;
			if (locked) { it->setForeground(grey); it->setBackground(lockBg); it->setToolTip(tr("Generated from a script (T() or #text) - change it in the script")); }
			else if (conflict) { it->setBackground(bad); it->setToolTip(tr("This page / id is used by a script text or another added text - this entry is ignored")); }
			it->setFlags(fl);
			_textTable->setItem(row, c, it);
		}
	};
	int row = 0;
	for (const TextEntry& t : gen) setRow(row++, t, true, false);
	for (const TextEntry& t : _project.extraTexts)
	{
		const QPair<int, int> k(t.page, t.id);
		const bool dup = genKeys.contains(k) || seen.contains(k);
		seen.insert(k);
		if (dup) ++conflicts;
		setRow(row++, t, false, dup);
	}
	_textFilling = false;
	QString info = tr("%1 text(s) from scripts (locked), %2 added by hand.").arg(gen.size()).arg(_project.extraTexts.size());
	if (!_textOn->isChecked()) info += tr(" Turn on the text file on the Compile tab to write them.");
	if (conflicts) info += tr(" %1 added text(s) clash with another page / id (shown red) and are skipped.").arg(conflicts);
	if (gen.isEmpty()) info += tr(" Script texts appear here after the scripts have been compiled.");
	_textInfo->setText(info);
}

void MainWindow::textCellChanged(int row, int col)
{
	if (_textFilling) return;
	const int gen = _project.generatedTexts.size();
	if (row < gen || row - gen >= _project.extraTexts.size()) return;
	TextEntry& t = _project.extraTexts[row - gen];
	const QString v = _textTable->item(row, col)->text();
	if (col == 0) t.page = qBound(0, v.trimmed().toInt(), 9999999);
	else if (col == 1) t.id = qBound(0, v.trimmed().toInt(), 9999999);
	else if (col == 2) t.text = v;
	markDirty();
	if (col < 2) QTimer::singleShot(0, this, [this] { refreshTexts(); });
}

const QList<MainWindow::CompileWarning>& MainWindow::compileWarnings()
{
	static const QList<CompileWarning> list = {
		{ 0, "InvalidDataType", QObject::tr("an argument of another datatype than the command expects") },
		{ 1, "InvalidReturnType", QObject::tr("the value a command returns does not fit where it is used") },
		{ 2, "InvalidObjectDataType", QObject::tr("an object of a type the command does not take") },
		{ 3, "InvalidArrayValue", QObject::tr("a value in an array that does not fit") },
		{ 4, "InvalidConstantGroup", QObject::tr("a constant of another group than the argument expects") },
		{ 5, "NullVariable", QObject::tr("a variable that can still be null where a value is needed") },
		{ 6, "InvalidExpressionOperator", QObject::tr("an operator that is not for non-numeric values") },
		{ 7, "RecursiveFunctionCall", QObject::tr("a function that calls itself") },
		{ 8, "UnknownScript", QObject::tr("a called script that is not known") },
		{ 9, "UnusedVariable", QObject::tr("a variable that is set but never used") },
		{ 10, "DuplicateCase", QObject::tr("the same case value twice in a switch") },
		{ 11, "TextConflict", QObject::tr("a text id used with different texts") },
		{ 12, "TextNotConstant", QObject::tr("a text page or id that is not a constant") },
		{ 13, "DataHintConflict", QObject::tr("data type hints that contradict each other") },
		{ 14, "UnknownWare", QObject::tr("a _WARE_<id> ware that is not in the data file") },
	};
	return list;
}

void MainWindow::storeWarnings()
{
	QStringList err, ign;
	for (int r = 0; r < compileWarnings().size(); ++r)
	{
		const QString n = compileWarnings()[r].name;
		const int mode = static_cast<QComboBox*>(_warnTable->cellWidget(r, 1))->currentIndex();
		if (mode == 1) err << n;
		else if (mode == 2) ign << n;
	}
	_project.errorWarnings = err;
	_project.ignoreWarnings = ign;
}

QWidget* MainWindow::scrollPage(QWidget* page)
{
	// a settings page taller or wider than the window scrolls instead of squeezing its controls
	auto* sa = new QScrollArea;
	sa->setWidgetResizable(true);
	sa->setFrameShape(QFrame::NoFrame);
	sa->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	sa->setWidget(page);
	return sa;
}

QString MainWindow::builtinSpkTool() const { return appsettings::builtinSpkTool(); }
QString MainWindow::spkToolPath() const { return appsettings::spkToolPath(); }

void MainWindow::updateSpkControls()
{
	const appsettings::SpkTool t = appsettings::spkTool();
	const QString p = appsettings::spkToolPath();
	if (!p.isEmpty())
		_spkBuiltinInfo->setText(QDir::toNativeSeparators(p) + (t.manual ? tr("  (manual)") : tr("  (built-in)")));
	else if (t.manual)
		_spkBuiltinInfo->setText(tr("not found: %1").arg(QDir::toNativeSeparators(t.path)));
	else
		_spkBuiltinInfo->setText(tr("not found (looked in %1)").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/tools/spktool")));
}

void MainWindow::showSettings(const QString& page)
{
	syncProjectTheme();   // (the settings dialog edits the project's theme too)
	if (appsettings::run(this, page)) updateSpkControls();
	if (_hasProject)   // the project's own theme may have been changed in the dialog
	{
		const theme::ProjectTheme pt = theme::project();
		if (pt.enabled != _project.themeOn || (pt.enabled && (pt.name != _project.themeName || pt.colors != _project.themeColors)))
		{
			_project.themeOn = pt.enabled; _project.themeName = pt.name; _project.themeColors = pt.colors;
			markDirty();
		}
	}
	restyleForTheme();
}

void MainWindow::syncProjectTheme()
{
	theme::ProjectTheme pt;
	pt.open = _hasProject;
	pt.enabled = _hasProject && _project.themeOn;
	pt.name = _project.themeName;
	pt.colors = _project.themeColors;
	theme::setProject(pt);
}

void MainWindow::restyleForTheme()   // the row colours are set per item, so they are applied again
{
	for (auto it = _itemByPath.constBegin(); it != _itemByPath.constEnd(); ++it) if (it.value()) styleScriptItem(it.value());
	if (_hasProject) refreshTexts();
}

void MainWindow::beginBusy(const QString& label)
{
	if (!_busyTimer) _busyTimer = new QTimer(this);
	_busyTimer->disconnect();
	_busyClock.start();
	_compProgress->setRange(0, 0);   // busy indicator
	_compProgress->setFormat(QString());
	_compProgress->setVisible(true);
	auto tick = [this, label] {
		const int s = int(_busyClock.elapsed() / 1000);
		setCompileStatus(tr("%1 ... %2:%3").arg(label).arg(s / 60).arg(s % 60, 2, 10, QChar('0')), "#1d4ed8");
	};
	connect(_busyTimer, &QTimer::timeout, this, tick);
	tick();
	_busyTimer->start(1000);
}

void MainWindow::endBusy()
{
	if (_busyTimer) _busyTimer->stop();
	_compProgress->setRange(0, 1);
	_compProgress->setVisible(false);
}

void MainWindow::showPackageDone(const QString& message, const QString& folder)
{
	if (QGuiApplication::platformName() == "offscreen") return;
	QMessageBox box(QMessageBox::Information, tr("Package complete"), message, QMessageBox::NoButton, this);
	QPushButton* view = box.addButton(tr("View Folder"), QMessageBox::ActionRole);
	QPushButton* close = box.addButton(tr("Close"), QMessageBox::RejectRole);
	box.setDefaultButton(close);
	box.exec();
	if (box.clickedButton() == view) QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void MainWindow::runSpkTool(const QString& sps)
{
	const QString tool = spkToolPath();
	if (tool.isEmpty())
	{
		_compLog->appendPlainText(appsettings::spkTool().manual ? tr("spktool: the selected file does not exist - set it in Tools > Settings") : tr("spktool: the built-in tool was not found in the tools folder - set it in Tools > Settings"));
		setCompileStatus(tr("Packager script created, but spktool was not found"), "#a15c00");
		_compDock->show();
		return;
	}
	QString args = appsettings::spkTool().args;
	args.replace("{sps}", QDir::toNativeSeparators(sps)).replace("{dir}", QDir::toNativeSeparators(QFileInfo(sps).absolutePath()));
	auto* proc = new QProcess(this);
	proc->setProcessChannelMode(QProcess::MergedChannels);
	proc->setWorkingDirectory(QFileInfo(sps).absolutePath());
	_compLog->appendPlainText(tr("Running %1 %2").arg(QDir::toNativeSeparators(tool), args));
	beginBusy(tr("Building the package with spktool"));
	connect(proc, &QProcess::readyRead, this, [this, proc] { _compLog->appendPlainText(QString::fromLocal8Bit(proc->readAll()).trimmed()); });
	connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError e) {
		if (e != QProcess::FailedToStart) return;
		_compLog->appendPlainText(tr("spktool could not be started: %1").arg(proc->errorString()));
		endBusy(); setCompileStatus(tr("spktool could not be started"), "#b3261e"); _compDock->show();
		proc->deleteLater();
	});
	connect(proc, &QProcess::finished, this, [this, proc, sps](int code, QProcess::ExitStatus st) {
		_compLog->appendPlainText(QString::fromLocal8Bit(proc->readAll()).trimmed());
		endBusy();
		const int secs = int(_busyClock.elapsed() / 1000);
		if (st == QProcess::NormalExit && code == 0)
		{
			setCompileStatus(tr("spktool finished OK - %1").arg(QTime::currentTime().toString("HH:mm:ss")), "#15803d");
			showPackageDone(tr("The package was built in %1:%2.\n\n%3").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0')).arg(QDir::toNativeSeparators(QFileInfo(sps).absolutePath())), QFileInfo(sps).absolutePath());
		}
		else { setCompileStatus(tr("spktool failed (exit code %1) - see the compile output").arg(code), "#b3261e"); _compDock->show(); }
		proc->deleteLater();
	});
	proc->start(tool, QProcess::splitCommand(args));
}

void MainWindow::setDependsRows(const QStringList& deps)
{
	QSignalBlocker sb(_pkgDepends);
	_pkgDepends->setRowCount(0);
	for (const QString& d : deps)
	{
		if (d.trimmed().isEmpty()) continue;
		const QStringList p = d.split('|');   // name | minimum version | author
		const int r = _pkgDepends->rowCount();
		_pkgDepends->insertRow(r);
		_pkgDepends->setItem(r, 0, new QTableWidgetItem(p.value(0).trimmed()));
		_pkgDepends->setItem(r, 1, new QTableWidgetItem(p.value(2).trimmed()));
		_pkgDepends->setItem(r, 2, new QTableWidgetItem(p.value(1).trimmed()));
	}
}

QStringList MainWindow::dependsRows() const
{
	QStringList out;
	for (int r = 0; r < _pkgDepends->rowCount(); ++r)
	{
		auto cell = [&](int c) { const auto* it = _pkgDepends->item(r, c); return it ? it->text().trimmed().remove('|') : QString(); };
		const QString name = cell(0), author = cell(1), ver = cell(2);
		if (name.isEmpty()) continue;
		QString line = name;
		if (!ver.isEmpty() || !author.isEmpty()) line += "|" + ver;
		if (!author.isEmpty()) line += "|" + author;
		out << line;
	}
	return out;
}

void MainWindow::fillPackagerLists()
{
	const packager::Config c = packager::loadConfig();
	_pkgGames = c.games;
	const QString game = gameFromBoxes(), plug = _pkgPluginType->currentText(), st = _pkgScriptType->currentText();
	const bool was = _loading;
	_loading = true;
	_pkgGame->clear();
	for (const auto& g : c.games) _pkgGame->addItem(g.id == g.name ? g.id : QStringLiteral("%1 - %2").arg(g.id, g.name), g.id);
	_pkgPluginType->clear(); _pkgPluginType->addItems(c.pluginTypes);
	_pkgScriptType->clear(); _pkgScriptType->addItems(c.scriptTypes);
	_pkgPluginType->setCurrentText(plug); _pkgScriptType->setCurrentText(st);
	{
		const int cur = _primaryLang->count() ? _primaryLang->currentData().toInt() : _hasProject ? _project.primaryLanguage : 44;
		_primaryLang->clear();
		bool have = false;
		for (const auto& l : c.languages) { _primaryLang->addItem(packager::languageIcon(l), l.name.isEmpty() ? QString::number(l.id) : QStringLiteral("%1 (%2)").arg(l.name).arg(l.id), l.id); if (l.id == cur) have = true; }
		if (!have) _primaryLang->addItem(QString::number(cur), cur);   // a number that is not defined in config.json
		_primaryLang->setCurrentIndex(_primaryLang->findData(cur));
	}
	_loading = was;
	if (!game.isEmpty()) setGameBoxes(game);
	fillBuiltinData();
	_pkgListInfo->setText(!c.error.isEmpty() ? tr("List file error: %1").arg(c.error) : (c.source.isEmpty() ? tr("lists: built-in defaults") : tr("lists: %1").arg(QDir::toNativeSeparators(c.source))));
	_pkgListInfo->setToolTip(_pkgListInfo->text());
}

// the project keeps the game as the SPK "Game:" value, "<id> <version>", e.g. "X3FL 1.3"
void MainWindow::setGameBoxes(const QString& game)
{
	const bool was = _loading;
	_loading = true;
	const QString id = game.section(' ', 0, 0).trimmed(), ver = game.section(' ', 1).trimmed();
	int idx = _pkgGame->findData(id);
	if (idx < 0 && !id.isEmpty()) { _pkgGame->addItem(id, id); idx = _pkgGame->count() - 1; }
	_pkgGame->setCurrentIndex(idx);
	_pkgGameVer->clear();
	for (const auto& g : _pkgGames) if (g.id == id) _pkgGameVer->addItems(g.versions);
	_pkgGameVer->setCurrentText(ver);
	_loading = was;
}

QString MainWindow::gameFromBoxes() const
{
	if (!_pkgGame) return QString();
	QString id = _pkgGame->currentIndex() >= 0 ? _pkgGame->itemData(_pkgGame->currentIndex()).toString() : QString();
	if (id.isEmpty() || _pkgGame->currentText() != _pkgGame->itemText(_pkgGame->currentIndex())) id = _pkgGame->currentText().section(' ', 0, 0).trimmed();   // typed by hand
	return (id + " " + _pkgGameVer->currentText().trimmed()).trimmed();
}

// ── mission files ───────────────────────────────────────────────────────────────────────────────
// right-click on the "Mission files" node or one of the mission files
void MainWindow::missionFilesMenu(QTreeWidgetItem* it, const QPoint& pos)
{
	if (!_hasProject || !it) return;
	const QString file = it->data(0, Qt::UserRole + 7).toString();
	QMenu menu(this);
	QAction *aEdit = nullptr, *aDef = nullptr, *aXml = nullptr, *aPck = nullptr, *aOpen = nullptr;
	if (!file.isEmpty())
	{
		aEdit = menu.addAction(tr("Edit in Visual Studio Code"));
		QMenu* fm = menu.addMenu(tr("Output format"));
		auto* fg = new QActionGroup(fm);
		const bool ov = _project.hasMissionFormatOverride(file), pck = _project.missionOutputFormat(file) == "pck";
		aDef = fm->addAction(tr("As the file (%1)").arg(QFileInfo(file).suffix().toLower()));
		aXml = fm->addAction(tr("XML (.xml)"));
		aPck = fm->addAction(tr("Packed (.pck)"));
		for (QAction* a : { aDef, aXml, aPck }) { a->setCheckable(true); fg->addAction(a); }
		aDef->setChecked(!ov); aXml->setChecked(ov && !pck); aPck->setChecked(ov && pck);
		aOpen = menu.addAction(tr("Open with default application"));
		menu.addSeparator();
	}
	QAction* aNew = menu.addAction(tr("New mission file..."));
	QAction* aAdd = menu.addAction(tr("Add existing files..."));
	QAction* aValidate = file.isEmpty() ? nullptr : menu.addAction(tr("Validate"));
	QAction* aValidateAll = menu.addAction(tr("Validate all mission files"));
	aValidateAll->setToolTip(tr("Checks that the XML is valid and the brackets of the {...} expressions match. Compile all does this too."));
	QAction* aSchema = menu.addAction(tr("Extract the schema from the game"));
	aSchema->setToolTip(tr("Copies the Mission Director schema (director.xsd) of the game into the director folder, so Visual Studio Code can check and complete the mission files."));
	menu.addSeparator();
	QAction* aShow = menu.addAction(tr("Show folder"));
	QAction* act = menu.exec(_scripts->viewport()->mapToGlobal(pos));
	if (!act) return;
	if (act == aEdit) editMissionFile(file);
	else if (act == aDef) { _project.setMissionFormat(file, QString()); markDirty(); refreshScripts(); }
	else if (act == aXml) { _project.setMissionFormat(file, "xml"); markDirty(); refreshScripts(); }
	else if (act == aPck) { _project.setMissionFormat(file, "pck"); markDirty(); refreshScripts(); }
	else if (act == aOpen) QDesktopServices::openUrl(QUrl::fromLocalFile(file));
	else if (act == aNew) newMissionFile();
	else if (act == aAdd) addMissionFiles();
	else if (act == aSchema) extractMissionSchema();
	else if (act == aValidate && aValidate) validateMissionFiles({ file }, true);
	else if (act == aValidateAll) validateMissionFiles(_project.missionFiles(), true);
	else if (act == aShow)
	{
		const QString dir = file.isEmpty() ? _project.missionDir() : QFileInfo(file).absolutePath();
		QDir().mkpath(dir);
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	}
}

// a mission file in Visual Studio Code. A packed one in the director folder is unpacked first (the project keeps XML; the output format stays packed).
bool MainWindow::editMissionFile(const QString& fileIn)
{
	QString file = fileIn;
	if (QFileInfo(file).suffix().compare("pck", Qt::CaseInsensitive) == 0)
	{
		const QString xml = QFileInfo(file).absolutePath() + "/" + QFileInfo(file).completeBaseName() + ".xml";
		if (QMessageBox::question(this, tr("Edit mission"), tr("%1 is packed. Unpack it to %2 to edit it? The output format stays packed.").arg(QFileInfo(file).fileName(), QFileInfo(xml).fileName())) != QMessageBox::Yes) return false;
		QString err;
		if (QFile::exists(xml)) { QMessageBox::warning(this, tr("Edit mission"), tr("%1 already exists.").arg(QFileInfo(xml).fileName())); return false; }
		if (!packager::copyTextFile(file, xml, false, &err)) { QMessageBox::warning(this, tr("Edit mission"), err); return false; }
		const bool keepPacked = _project.missionOutputFormat(file) == "pck";
		QFile::remove(file);
		_project.missionFormats.remove(_project.rel(file));
		_project.setMissionFormat(xml, keepPacked ? "pck" : "");
		markDirty();
		refreshScripts();
		file = xml;
	}
	extractMissionSchema(true);   // the schema next to the files, when it is not there yet (quietly)
	return editInVsCode({ file });
}

void MainWindow::newMissionFile()
{
	if (!_hasProject) return;
	bool ok = false;
	QString name = QInputDialog::getText(this, tr("New mission file"), tr("File name (in the director folder):"), QLineEdit::Normal, QStringLiteral("mymission"), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	if (!name.endsWith(".xml", Qt::CaseInsensitive)) name += ".xml";
	if (name.contains(QRegularExpression("[\\<>:\"|?*]"))) { QMessageBox::warning(this, tr("New mission file"), tr("The name cannot contain \\ < > : \" | ? *")); return; }
	const QString path = _project.missionDir() + "/" + name;
	if (QFileInfo::exists(path)) { QMessageBox::warning(this, tr("New mission file"), tr("%1 already exists.").arg(name)); return; }
	QDir().mkpath(QFileInfo(path).absolutePath());
	const QString title = QFileInfo(name).completeBaseName();
	QFile f(path);
	if (!f.open(QIODevice::WriteOnly)) { QMessageBox::warning(this, tr("New mission file"), f.errorString()); return; }
	f.write(QStringLiteral(
		"<?xml version=\"1.0\" encoding=\"utf-8\" ?>\n"
		"<?xml-stylesheet href=\"director.xsl\" type=\"text/xsl\" ?>\n"
		"<director name=\"%1\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\" xsi:noNamespaceSchemaLocation=\"director.xsd\">\n"
		"  <documentation>\n"
		"    <author name=\"%2\" alias=\"%2\" contact=\"\" />\n"
		"  </documentation>\n"
		"  <cues>\n"
		"  </cues>\n"
		"</director>\n").arg(title.toHtmlEscaped(), _project.author.toHtmlEscaped()).toUtf8());
	f.close();
	markDirty();
	refreshScripts();
	editMissionFile(path);
}

void MainWindow::addMissionFiles()
{
	if (!_hasProject) return;
	const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add mission files"), QString(), tr("Mission files (*.xml *.pck);;All files (*)"));
	int added = 0;
	for (const QString& src : files)
	{
		const bool pck = QFileInfo(src).suffix().compare("pck", Qt::CaseInsensitive) == 0;
		const QString dst = _project.missionDir() + "/" + QFileInfo(src).completeBaseName() + ".xml";
		if (QFileInfo::exists(dst) && QMessageBox::question(this, tr("Add mission files"), tr("%1 already exists in the director folder. Overwrite?").arg(QFileInfo(dst).fileName())) != QMessageBox::Yes) continue;
		QString err;
		if (!packager::copyTextFile(src, dst, false, &err)) { QMessageBox::warning(this, tr("Add mission files"), err); continue; }   // a packed one is unpacked: the project keeps XML
		_project.setMissionFormat(dst, pck ? "pck" : "");
		++added;
	}
	if (added > 0) { markDirty(); refreshScripts(); statusBar()->showMessage(tr("%n mission file(s) added", "", added), 6000); }
}

// The Mission Director schema (director.xsd) of the game, copied into the director folder (next to the mission files, where xsi:noNamespaceSchemaLocation finds it).
// It is looked for next to the game files (<game>/[addon/]director) and in the game archives (.cat/.dat).
bool MainWindow::extractMissionSchema(bool quiet)
{
	if (!_hasProject) return false;
	const QString outDir = _project.missionDir();
	const QString schema = outDir + "/director.xsd";
	auto fail = [&](const QString& why) { if (!quiet) QMessageBox::warning(this, tr("Schema"), why); return false; };
	// director.xsd includes dirobjdb.xsd (the object database): both are needed. The rest only helps to look at the files in a browser
	// (director.xsl shows a mission file, dirschema.xsl the schema, with director.css; director.htm is the schema viewer).
	const QStringList required = { "director.xsd", "dirobjdb.xsd" };
	const QStringList optional = { "director.xsl", "dirschema.xsl", "director.css", "director.htm" };
	auto missing = [&] { QStringList m; for (const QString& n : required) if (!QFileInfo::exists(outDir + "/" + n)) m << n; return m; };
	if (missing().isEmpty()) { if (!quiet) statusBar()->showMessage(tr("The schema is already there: %1").arg(QDir::toNativeSeparators(schema)), 6000); return true; }
	const BuildSettings b = _project.effectiveBuild();
	const QString gameDir = b.gameDir.trimmed().isEmpty() ? QString() : QDir::cleanPath(_project.abs(b.gameDir));
	QString addon;
	if (!b.gameXml.isEmpty() && QFileInfo::exists(_project.effectiveGameXml())) addon = BuildSettings::readAddonFromXml(_project.effectiveGameXml());
	QDir().mkpath(outDir);
	QStringList got;
	auto put = [&](const QString& name) {
		// 1. loose files next to the game: <game>/<addon>/director/<name>, <game>/director/<name>
		for (const QString& base : { gameDir + "/" + addon, gameDir })
		{
			if (gameDir.isEmpty()) break;
			const QString c = base + "/director/" + name;
			if (QFileInfo(c).isFile() && QFile::copy(c, outDir + "/" + name)) { got << name; return true; }
		}
		// 2. the game archives
		if (!gameDir.isEmpty() && !bridge::extractGameFile(BuildSettings::withAddon(gameDir, addon).toStdWString(), addon.toStdWString(), (QStringLiteral("director/") + name).toStdWString(), (outDir + "/" + name).toStdWString()).empty()
		    && QFileInfo::exists(outDir + "/" + name)) { got << name; return true; }
		return false;
	};
	for (const QString& n : required) if (!QFileInfo::exists(outDir + "/" + n)) put(n);
	for (const QString& n : optional) if (!QFileInfo::exists(outDir + "/" + n)) put(n);
	if (!QFileInfo::exists(schema))
	{
		if (quiet) return false;
		if (gameDir.isEmpty()) return fail(tr("The project has no game directory (Data tab). Set it, or choose the schema file yourself."));
		// not found: the schema can be chosen by hand
		const QString f = QFileDialog::getOpenFileName(this, tr("director.xsd was not found in the game - choose the schema file"), gameDir, tr("XML schemas (*.xsd);;All files (*)"));
		if (f.isEmpty()) return false;
		if (!QFile::copy(f, schema)) return fail(tr("Could not copy %1").arg(QDir::toNativeSeparators(f)));
		got << QStringLiteral("director.xsd");
		// the include of director.xsd, next to the file that was chosen
		const QString inc = QFileInfo(f).absolutePath() + "/dirobjdb.xsd";
		if (!QFileInfo::exists(outDir + "/dirobjdb.xsd") && QFileInfo::exists(inc) && QFile::copy(inc, outDir + "/dirobjdb.xsd")) got << QStringLiteral("dirobjdb.xsd");
	}
	if (!missing().isEmpty())
	{
		if (!quiet) QMessageBox::warning(this, tr("Schema"), tr("%1 is missing: director.xsd includes it, so the schema cannot be used without it. Copy it into the director folder.").arg(missing().join(", ")));
		return false;
	}
	QString err;
	if (!writeVsCodeSettings(&err) && !quiet) QMessageBox::warning(this, tr("Schema"), tr("The Visual Studio Code settings could not be written:\n%1").arg(err));
	if (!quiet) statusBar()->showMessage(tr("Schema copied to %1: %2").arg(QDir::toNativeSeparators(outDir), got.join(", ")), 8000);
	return true;
}

// checks the XML and the brackets of mission files; the findings go to the Errors && warnings table
int MainWindow::validateMissionFiles(const QStringList& files, bool showResult)
{
	const QSet<QString> redo(files.begin(), files.end());
	for (int r = _compProblems->rowCount() - 1; r >= 0; --r)
		if (redo.contains(_compProblems->item(r, 0)->data(Qt::UserRole + 3).toString())) _compProblems->removeRow(r);
	int errors = 0, warnings = 0, bad = 0;
	_missionLog.clear();
	if (!files.isEmpty()) _missionLog << tr("Validating %n mission file(s)", "", files.size());
	for (const QString& f : files)
	{
		const auto issues = missionvalidator::validateFile(f);
		{
			int e = 0, w = 0;
			for (const auto& i : issues) (i.error ? e : w)++;
			const QString mr = _project.missionRootOf(f);
			const QString nm = QDir::toNativeSeparators(mr.isEmpty() ? QFileInfo(f).fileName() : f.mid(mr.size() + 1));
			_missionLog << (e || w ? tr("  %1 - %2 error(s), %3 warning(s)").arg(nm).arg(e).arg(w) : tr("  %1 - OK").arg(nm));
			for (const auto& i : issues)
				_missionLog << QStringLiteral("    %1:%2 %3: %4").arg(i.line).arg(i.column).arg(i.error ? tr("error") : tr("warning"), i.message);
		}
		QList<Diag> ds;
		bool fileBad = false;
		for (const auto& i : issues)
		{
			Diag d;
			d.error = i.error; d.line = i.line; d.column = i.column; d.file = f; d.message = i.message; d.text = i.message;
			ds.append(d);
			(i.error ? errors : warnings)++;
			if (i.error) fileBad = true;
		}
		if (fileBad) ++bad;
		addProblemRows(f, ds);
	}
	addProblemRows(QString(), QList<Diag>());   // refreshes the counts
	int total = 0;
	for (int r = 0; r < _compProblems->rowCount(); ++r)
	{
		const QString p = _compProblems->item(r, 0)->data(Qt::UserRole + 3).toString();
		if (_project.missionFiles().contains(p) && _compProblems->item(r, 0)->text() == tr("Error")) ++total;
	}
	_missionErrors = total;
	if (!files.isEmpty()) _missionLog << (errors || warnings ? tr("Mission files: %1 error(s), %2 warning(s)").arg(errors).arg(warnings) : tr("Mission files: no problems found"));
	if (showResult)
	{
		_compLog->setPlainText(_missionLog.join('\n'));
		_compTabs->setCurrentIndex(0);
		const QString m = errors ? tr("Mission files: %n error(s) in %1 of %2 file(s), %3 warning(s)", "", errors).arg(bad).arg(files.size()).arg(warnings)
			: warnings ? tr("Mission files: %n file(s) checked, no errors, %1 warning(s)", "", files.size()).arg(warnings)
			: tr("Mission files: %n file(s) checked, no problems found", "", files.size());
		_compStatus->setText(m);
		_compStatus->setStyleSheet(QStringLiteral("color:%1;font-weight:600;").arg(errors ? "#b3261e" : warnings ? "#a15c00" : "#15803d"));
		if (errors) _compTabs->setCurrentIndex(1);
		_compDock->show();
		statusBar()->showMessage(m, 8000);
	}
	return errors;
}

void MainWindow::checkLocalisation()
{
	if (!_hasProject) return;
	const QStringList files = projectTextFiles();
	if (files.isEmpty()) { QMessageBox::information(this, tr("Check localisation"), tr("The project has no text files.")); return; }
	localecheck::showDialog(this, files, _project.primaryLanguage, localecheck::baselinePath(_project.folder()));
}

void MainWindow::testLocalisation(bool save)
{
	const QString base = localecheck::baselinePath(_project.folder());
	if (qEnvironmentVariableIsSet("XS_TRANSLATE_FILE"))   // test: translate t/0001-L044 into French, and L049 from the primary; the message boxes are answered by a timer
	{
		auto* tm = new QTimer(this);
		connect(tm, &QTimer::timeout, this, [] {
			if (auto* mb = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) { std::printf("box: %s\n", qPrintable(mb->text().left(160).replace('\n', ' '))); if (auto* b = mb->button(QMessageBox::Yes)) b->click(); else if (auto* o = mb->button(QMessageBox::Ok)) o->click(); }
		});
		tm->start(200);
		const QString prim = _project.folder() + "/t/0001-L044.xml";
		std::printf("into fr: %d\n", localecheck::translateFile(this, prim, localecheck::siblingLanguageFile(prim, 33, false), 33) ? 1 : 0);
		std::printf("from primary: %d\n", localecheck::translateFile(this, prim, _project.folder() + "/t/0001-L049.xml", 49) ? 1 : 0);
		return;
	}
	if (qEnvironmentVariableIsSet("XS_TRANSLATE_TEST"))   // test: translate the missing / outdated texts with the chosen service and save them
	{
		auto r = localecheck::check(projectTextFiles(), _project.primaryLanguage, base);
		QStringList texts; QList<int> idx;
		for (int i = 0; i < r.items.size(); ++i) if (r.items[i].kind == localecheck::Missing || r.items[i].kind == localecheck::Outdated) { texts << r.items[i].primaryText; idx << i; }
		std::printf("configured: '%s', %d texts\n", qPrintable(translator::configured()), int(texts.size()));
		QEventLoop loop;
		auto job = translator::start(this, r.primary, r.items[idx.first()].lang, texts, [](int d, int t) { std::printf("progress %d/%d\n", d, t); },
			[&](bool ok, const QString& err, const QStringList& out) {
				std::printf("finished %d '%s'\n", ok ? 1 : 0, qPrintable(err));
				QMap<QString, QList<texteditor::TextChange>> by;
				for (int k = 0; k < out.size(); ++k) { std::printf("  %s\n", qPrintable(out[k])); const auto& it = r.items[idx[k]]; by[it.file].append({ it.page, it.id, out[k] }); }
				for (auto f = by.begin(); f != by.end(); ++f) { QString e; std::printf("save %s %s\n", texteditor::setTexts(f.key(), f.value(), &e) ? "ok" : "FAILED", qPrintable(e)); }
				loop.quit();
			});
		loop.exec();
		return;
	}
	if (qEnvironmentVariableIsSet("XS_SETTINGS_SHOT"))   // test: the Translation page of the settings
	{
		QTimer::singleShot(800, this, [] { for (QWidget* w : QApplication::topLevelWidgets()) if (w->windowTitle() == tr("Settings")) { w->grab().save("/tmp/set.png"); if (auto* d = qobject_cast<QDialog*>(w)) d->reject(); } });
		showSettings("translation");
		return;
	}
	if (qEnvironmentVariableIsSet("XS_LOCALE_DIALOG"))   // test: show the window, screenshot after the check, quit
	{
		localecheck::showDialog(this, projectTextFiles(), _project.primaryLanguage, base);
		QTimer::singleShot(1500, this, [this] { for (QWidget* w : QApplication::topLevelWidgets()) if (w->windowTitle() == tr("Check localisation")) w->grab().save("/tmp/loc.png"); QApplication::quit(); });
		QEventLoop().exec();
		return;
	}
	if (save) { QString e; std::printf("baseline %s %s\n", localecheck::saveBaseline(projectTextFiles(), base, &e) ? "saved" : "FAILED", qPrintable(e)); return; }
	const auto r = localecheck::check(projectTextFiles(), _project.primaryLanguage, base);
	if (!r.error.isEmpty()) { std::printf("error: %s\n", qPrintable(r.error)); return; }
	std::printf("primary %d, %d texts, baseline %d, languages %d, problems %d\n", r.primary, r.primaryTexts, r.hasBaseline ? 1 : 0, int(r.languages.size()), int(r.items.size()));
	for (const auto& i : r.items)
		std::printf("%d %s %d:%d %s\n", i.lang, qPrintable(localecheck::kindName(i.kind)), i.page, i.id, qPrintable(i.detail));
}

void MainWindow::testMissionFiles()
{
	for (const QString& f : _project.missionFiles())
		for (const auto& i : missionvalidator::validateFile(f))
			std::printf("%s:%d:%d: %s: %s\n", qPrintable(QFileInfo(f).fileName()), i.line, i.column, i.error ? "error" : "warning", qPrintable(i.message));
	std::printf("schema: %d\n", extractMissionSchema(true) ? 1 : 0);
	for (const QString& f : _project.missionFiles()) std::printf("mission: %s -> %s%s\n", qPrintable(f), qPrintable(_project.missionOutputFormat(f)), _project.hasMissionFormatOverride(f) ? " *" : "");
	QFile s(_project.folder() + "/.vscode/settings.json");
	if (s.open(QIODevice::ReadOnly)) std::printf("%s\n", qPrintable(QString::fromUtf8(s.readAll())));
}

// right-click in the script list on the "Text files" node or one of the text files
void MainWindow::textFilesMenu(QTreeWidgetItem* it, const QPoint& pos)
{
	if (!_hasProject || !it) return;
	const QString file = it->data(0, Qt::UserRole + 6).toString();
	QMenu menu(this);
	QAction* aView = menu.addAction(file.isEmpty() ? tr("View all the texts") : tr("View the texts"));
	// Edit texts: not for the text file the compiler writes (its texts come from the scripts and the Texts tab)
	const bool compiledText = !file.isEmpty() && _project.textExport && QDir::cleanPath(_project.textFilePath()).compare(QDir::cleanPath(file), Qt::CaseInsensitive) == 0;
	QAction* aEdit = file.isEmpty() || compiledText ? nullptr : menu.addAction(tr("Edit texts..."));
	QAction* aOpen = file.isEmpty() ? nullptr : menu.addAction(tr("Open with default application"));
	// Output format: what the package gets for this file (the text file compiled from the scripts has its own Format on the Compile tab)
	QAction *aDef = nullptr, *aXml = nullptr, *aPck = nullptr;
	if (!file.isEmpty() && !(_project.textExport && QDir::cleanPath(_project.textFilePath()).compare(QDir::cleanPath(file), Qt::CaseInsensitive) == 0))
	{
		QMenu* fm = menu.addMenu(tr("Output format"));
		auto* fg = new QActionGroup(fm);
		const bool ov = _project.hasTextFormatOverride(file), pck = _project.textOutputFormat(file) == "pck";
		aDef = fm->addAction(tr("As the file (%1)").arg(QFileInfo(file).suffix().toLower()));
		aXml = fm->addAction(tr("XML (.xml)"));
		aPck = fm->addAction(tr("Packed (.pck)"));
		for (QAction* a : { aDef, aXml, aPck }) { a->setCheckable(true); fg->addAction(a); }
		aDef->setChecked(!ov); aXml->setChecked(ov && !pck); aPck->setChecked(ov && pck);
	}
	menu.addSeparator();
	// translate a whole file: from the primary language into this file, or the primary file into other languages
	QAction* aTrFrom = nullptr;
	QMap<QAction*, int> trInto;
	if (!file.isEmpty() && !compiledText)
	{
		const int fl = localecheck::languageOfFile(file);
		if (fl >= 0 && fl != _project.primaryLanguage)
		{
			const QString prim = localecheck::siblingLanguageFile(file, _project.primaryLanguage);
			aTrFrom = menu.addAction(tr("Translate from %1...").arg(packager::languageName(_project.primaryLanguage).isEmpty() ? QString::number(_project.primaryLanguage) : packager::languageName(_project.primaryLanguage)));
			aTrFrom->setEnabled(!prim.isEmpty());
			aTrFrom->setToolTip(prim.isEmpty() ? tr("There is no file of the primary language with this name") : tr("Translates all the texts of %1 into this file").arg(QFileInfo(prim).fileName()));
		}
		else if (fl == _project.primaryLanguage)
		{
			QMenu* tm = menu.addMenu(tr("Translate into"));
			for (const auto& l : packager::loadConfig().languages)
			{
				if (l.id == _project.primaryLanguage) continue;
				QAction* a = tm->addAction(packager::languageIcon(l), l.name.isEmpty() ? QString::number(l.id) : QStringLiteral("%1 (%2)").arg(l.name).arg(l.id));
				trInto.insert(a, l.id);
			}
			tm->setEnabled(!tm->isEmpty());
		}
	}
	QAction* aLoc = menu.addAction(tr("Check localisation..."));
	QAction* aShow = menu.addAction(tr("Show folder"));
	QAction* act = menu.exec(_scripts->viewport()->mapToGlobal(pos));
	if (!act) return;
	if (act == aLoc) { checkLocalisation(); return; }
	if (act == aTrFrom && aTrFrom)
	{
		if (localecheck::translateFile(this, localecheck::siblingLanguageFile(file, _project.primaryLanguage), file, localecheck::languageOfFile(file))) { refreshScripts(); statusBar()->showMessage(tr("Translated %1").arg(QFileInfo(file).fileName()), 6000); }
		return;
	}
	if (trInto.contains(act))
	{
		const int to = trInto.value(act);
		const QString target = localecheck::siblingLanguageFile(file, to, false);
		if (target.isEmpty()) return;
		// an existing file of that language (.xml or .pck): asked before it is replaced (done in translateFile)
		const QString existing = localecheck::siblingLanguageFile(file, to, true);
		if (localecheck::translateFile(this, file, existing.isEmpty() ? target : existing, to)) { refreshScripts(); statusBar()->showMessage(tr("Translated into %1").arg(packager::languageLabel(to)), 6000); }
		return;
	}
	if (act == aDef) { _project.setTextFormat(file, QString()); markDirty(); refreshScripts(); return; }
	if (act == aXml) { _project.setTextFormat(file, "xml"); markDirty(); refreshScripts(); return; }
	if (act == aPck) { _project.setTextFormat(file, "pck"); markDirty(); refreshScripts(); return; }
	if (act == aEdit && aEdit)
	{
		if (texteditor::edit(this, file)) { refreshScripts(); statusBar()->showMessage(tr("Saved %1").arg(QFileInfo(file).fileName()), 6000); }
		return;
	}
	if (act == aView) viewTextFiles(file.isEmpty() ? projectTextFiles() : QStringList(file));
	else if (act == aOpen) QDesktopServices::openUrl(QUrl::fromLocalFile(file));
	else if (act == aShow)
	{
		const QString dir = file.isEmpty() ? _project.folder() + "/t" : QFileInfo(file).absolutePath();
		QDir().mkpath(dir);
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	}
}

// right-click in the script list on the Readme node, a folder below it or a readme file
void MainWindow::readmeMenu(QTreeWidgetItem* it, const QPoint& pos)
{
	if (!_hasProject || !it) return;
	const QString file = it->data(0, Qt::UserRole + 5).toString();
	const bool isFile = !file.isEmpty();
	const QString dir = isFile ? QFileInfo(file).absolutePath() : it->data(0, Qt::UserRole + 2).toString();
	QMenu menu(this);
	QMenu* create = menu.addMenu(tr("Create"));
	QAction* aEmpty = create->addAction(tr("Empty"));
	QAction* aGen = create->addAction(tr("Generated"));
	create->addSeparator();
	QAction* aFolder = create->addAction(tr("Folder"));
	QAction* aAdd = menu.addAction(tr("Add Existing..."));
	QAction *aOpen = nullptr, *aRename = nullptr, *aDelete = nullptr, *aRegen = nullptr;
	bool hasInfo = false;
	if (isFile)
	{
		QFile rf(file);
		if (rf.open(QIODevice::ReadOnly)) packager::readmeInformation(QString::fromUtf8(rf.read(1 << 20)), &hasInfo);
	}
	if (it->parent())
	{
		menu.addSeparator();
		if (isFile) aOpen = menu.addAction(tr("Open with default application"));
		if (hasInfo) { aRegen = menu.addAction(tr("Regenerate")); aRegen->setToolTip(tr("Makes the readme again from the project information; the Information section is kept")); }
		aRename = menu.addAction(tr("Rename..."));
		aDelete = menu.addAction(tr("Delete..."));
	}
	menu.addSeparator();
	QAction* aShow = menu.addAction(tr("Show folder"));
	QAction* act = menu.exec(_scripts->viewport()->mapToGlobal(pos));
	if (!act) return;

	auto askName = [&](const QString& title, const QString& label, const QString& def) -> QString {
		bool ok = false;
		const QString n = QInputDialog::getText(this, title, label, QLineEdit::Normal, def, &ok).trimmed();
		if (!ok || n.isEmpty()) return QString();
		if (n.contains(QRegularExpression("[\\\\/:*?\"<>|]")) || n == "." || n == "..") { QMessageBox::warning(this, title, tr("The name cannot contain / \\ : * ? \" < > |")); return QString(); }
		if (QFileInfo::exists(dir + "/" + n)) { QMessageBox::warning(this, title, tr("%1 already exists.").arg(n)); return QString(); }
		return n;
	};
	auto writeFile = [&](const QString& path, const QByteArray& data) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(data) < 0) { QMessageBox::warning(this, tr("Readme"), tr("Could not write %1").arg(QDir::toNativeSeparators(path))); return false; }
		return true;
	};
	if (act == aEmpty || act == aGen)
	{
		const QString n = askName(act == aEmpty ? tr("New readme") : tr("New generated readme"), tr("File name"), QStringLiteral("readme.txt"));
		if (n.isEmpty()) return;
		// a generated readme is made from the project information once and is a normal file after that (edit it, regenerate by deleting it)
		const QByteArray data = act == aGen ? packager::readmeTemplate(_project).toUtf8() : QByteArray();
		if (!writeFile(dir + "/" + n, data)) return;
		refreshScripts();
	}
	else if (act == aFolder)
	{
		const QString n = askName(tr("New folder"), tr("Folder name"), QString());
		if (n.isEmpty()) return;
		if (!QDir().mkpath(dir + "/" + n)) { QMessageBox::warning(this, tr("New folder"), tr("Could not create the folder")); return; }
		refreshScripts();
	}
	else if (act == aAdd)
	{
		const QStringList fs = QFileDialog::getOpenFileNames(this, tr("Add existing readmes"), _project.folder(), tr("Text files (*.txt *.md *.html *.htm *.rtf);;All files (*)"));
		QStringList failed;
		for (const QString& f : fs)
		{
			const QString dst = dir + "/" + QFileInfo(f).fileName();
			if (QFileInfo::exists(dst)) { failed << tr("%1 (already exists)").arg(QFileInfo(f).fileName()); continue; }
			QDir().mkpath(dir);
			if (!QFile::copy(f, dst)) failed << QFileInfo(f).fileName();
		}
		if (!failed.isEmpty()) QMessageBox::warning(this, tr("Add existing"), tr("Could not add:\n%1").arg(failed.join("\n")));
		refreshScripts();
	}
	else if (act == aOpen) QDesktopServices::openUrl(QUrl::fromLocalFile(file));
	else if (aRegen && act == aRegen)
	{
		QFile rf(file);
		if (!rf.open(QIODevice::ReadOnly)) { QMessageBox::warning(this, tr("Regenerate"), tr("Could not read %1").arg(QDir::toNativeSeparators(file))); return; }
		const QString info = packager::readmeInformation(QString::fromUtf8(rf.readAll()));
		rf.close();
		onSettingsEdited();
		writeFile(file, packager::readmeTemplate(_project, info).toUtf8());
		statusBar()->showMessage(tr("Regenerated %1").arg(QFileInfo(file).fileName()), 5000);
	}
	else if (act == aRename)
	{
		const QString cur = isFile ? file : dir;
		const QString parentDir = QFileInfo(cur).absolutePath();
		bool ok = false;
		const QString n = QInputDialog::getText(this, tr("Rename"), tr("New name"), QLineEdit::Normal, QFileInfo(cur).fileName(), &ok).trimmed();
		if (!ok || n.isEmpty() || n.contains('/') || n.contains('\\')) return;
		if (QFileInfo::exists(parentDir + "/" + n)) { QMessageBox::warning(this, tr("Rename"), tr("%1 already exists.").arg(n)); return; }
		if (!QDir().rename(cur, parentDir + "/" + n)) QMessageBox::warning(this, tr("Rename"), tr("Could not rename"));
		refreshScripts();
	}
	else if (act == aDelete)
	{
		const QString cur = isFile ? file : dir;
		if (QMessageBox::question(this, tr("Delete"), tr("Delete %1 from the project folder?").arg(QDir::toNativeSeparators(cur))) != QMessageBox::Yes) return;
		if (isFile) QFile::remove(cur); else QDir(cur).removeRecursively();
		refreshScripts();
	}
	else if (act == aShow)
	{
		QDir().mkpath(dir);
		QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
	}
}

void MainWindow::importSpkScript(QString file, int replace)
{
	if (!_hasProject) return;
	if (file.isEmpty())
	{
		file = QFileDialog::getOpenFileName(this, tr("Import a packager script"), _project.folder(), tr("Packager scripts (*.sps *.txt);;All files (*)"));
		if (file.isEmpty()) return;
	}
	if (replace < 0)   // ask (an unattended run only fills what is blank)
	{
		if (QGuiApplication::platformName() == "offscreen") replace = 0;
		else
		{
			QMessageBox box(QMessageBox::Question, tr("Import SPK script"),
				tr("Replace the package information of the project (name, author, version, description, game, links, plugin and script type) with the values of the script?"), QMessageBox::NoButton, this);
			QPushButton* bReplace = box.addButton(tr("Replace"), QMessageBox::AcceptRole);
			QPushButton* bBlank = box.addButton(tr("Only fill blanks"), QMessageBox::ActionRole);
			box.addButton(QMessageBox::Cancel);
			box.setDefaultButton(bBlank);
			box.exec();
			if (box.clickedButton() == bReplace) replace = 1;
			else if (box.clickedButton() == bBlank) replace = 0;
			else return;
		}
	}
	onSettingsEdited();   // keep what was typed in the pages
	QString err;
	const QStringList log = packager::importSpkScript(_project, file, replace > 0, &err);
	if (!err.isEmpty()) { QMessageBox::warning(this, tr("Import SPK script"), err); return; }
	markDirty();
	applyProject();
	_compLog->appendPlainText(tr("--- Import %1 ---").arg(QDir::toNativeSeparators(file)));
	for (const QString& s : log) _compLog->appendPlainText(s);
	setCompileStatus(tr("Imported %1").arg(QFileInfo(file).fileName()), "#15803d");
}

void MainWindow::updatePackageType()
{
	if (!_pkgSpkBox) return;
	_pkgSpkBox->setVisible(_pkgTypeSpk->isChecked());                                   // extra lines, ExportZip
	_pkgAppendBox->setVisible(_pkgTypeAppend->isChecked());                             // the SPK to add to
	_pkgSpktoolBox->setVisible(_pkgTypeSpk->isChecked() || _pkgTypeAppend->isChecked()); // spktool
	_spkBuild->setVisible(_pkgTypeSpk->isChecked());                                    // "build after creating the script"
	static_cast<QGroupBox*>(_pkgSpktoolBox)->setTitle(_pkgTypeAppend->isChecked() ? tr("spktool (adds the files to the SPK)") : tr("spktool (builds the .spk from the packager script)"));
}

void MainWindow::refreshPackageFiles()
{
	_pkgFilesFilling = true;
	_pkgFiles->setRowCount(0);
	const QList<packager::FileType> fileTypes = packager::loadConfig().fileTypes;
	for (const PackageFile& f : _project.pkgFiles)
	{
		const int r = _pkgFiles->rowCount();
		_pkgFiles->insertRow(r);
		_pkgFiles->setItem(r, 0, new QTableWidgetItem(f.source));
		_pkgFiles->setItem(r, 1, new QTableWidgetItem(f.dest));
		auto* cb = new QComboBox;
		cb->addItems({ tr("Zip and SPK"), tr("Zip only"), tr("SPK only") });
		cb->setCurrentIndex(f.target);
		connect(cb, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!_pkgFilesFilling) onSettingsEdited(); });
		_pkgFiles->setCellWidget(r, 2, cb);
		auto* tc = new QComboBox;
		tc->addItem(tr("(none - copy only)"), QString());
		for (const packager::FileType& ft : fileTypes) tc->addItem(ft.name, ft.name);
		int ti = tc->findData(f.spkType, Qt::UserRole, Qt::MatchFixedString);
		if (ti < 0 && !f.spkType.isEmpty()) { tc->addItem(f.spkType, f.spkType); ti = tc->count() - 1; }   // a type that is not in the list (any more)
		tc->setCurrentIndex(qMax(0, ti));
		connect(tc, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { if (!_pkgFilesFilling) onSettingsEdited(); });
		_pkgFiles->setCellWidget(r, 3, tc);
	}
	_pkgFilesFilling = false;
}

void MainWindow::addPackageFile(const QString& source)
{
	if (!_hasProject) return;
	onSettingsEdited();
	PackageFile f;
	const QFileInfo fi(source);
	f.source = _project.rel(source);
	f.dest = fi.isDir() ? fi.fileName() + "/" : QString();   // a file goes to the game folder root unless the destination says otherwise
	f.spkType = "Extra";
	_project.pkgFiles << f;
	refreshPackageFiles();
	markDirty();
}

void MainWindow::makeAppend()
{
	if (!_hasProject || _compiling) return;
	onSettingsEdited();
	_compLog->appendPlainText(tr("--- Append to SPK ---"));
	const QString spk = _project.pkgAppendTo.isEmpty() ? QString() : _project.abs(_project.pkgAppendTo);
	auto fail = [this](const QString& msg) { _compLog->appendPlainText(msg); setCompileStatus(msg, "#b3261e"); _compDock->show(); };
	if (spk.isEmpty() || !QFileInfo(spk).isFile()) { fail(tr("The SPK to append to does not exist - select it on the Package tab")); return; }
	const QString tool = spkToolPath();
	if (tool.isEmpty()) { fail(tr("spktool was not found - set it in Tools > Settings")); return; }
	const packager::Result r = packager::createAppend(_project, spk);
	if (!r.ok) { fail(r.error); return; }
	for (const QString& w : r.warnings) _compLog->appendPlainText(tr("Warning: %1").arg(w));
	for (const QString& s : r.skipped) _compLog->appendPlainText(tr("Skipped extra file %1: the package already has a file of that name").arg(s));
	beginBusy(tr("Adding files to the SPK with spktool"));
	int failed = 0;
	for (const QStringList& args : r.commands)
	{
		QProcess proc;
		proc.setProcessChannelMode(QProcess::MergedChannels);
		proc.setWorkingDirectory(QFileInfo(spk).absolutePath());
		QStringList shown;
		for (const QString& a : args) shown << (a.contains(' ') ? "\"" + a + "\"" : a);
		_compLog->appendPlainText(tr("spktool %1").arg(shown.join(' ')));
		proc.start(tool, args);
		if (!proc.waitForStarted(10000)) { _compLog->appendPlainText(tr("spktool could not be started: %1").arg(proc.errorString())); ++failed; break; }
		QElapsedTimer cmdClock; cmdClock.start();
		bool done = false;
		while (!(done = proc.waitForFinished(100)) && cmdClock.elapsed() < 3600000) QApplication::processEvents();   // keeps the window (and the elapsed time) alive
		if (!done) { proc.kill(); _compLog->appendPlainText(tr("spktool did not finish")); ++failed; break; }
		const QString out = QString::fromLocal8Bit(proc.readAll()).trimmed();
		if (!out.isEmpty()) _compLog->appendPlainText(out);
		if (proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) { ++failed; _compLog->appendPlainText(tr("spktool failed (exit code %1)").arg(proc.exitCode())); }
		QApplication::processEvents();
	}
	endBusy();
	if (failed) { setCompileStatus(tr("Append finished with %n error(s) - see the compile output", "", failed), "#b3261e"); _compDock->show(); }
	else
	{
		setCompileStatus(tr("Appended %1 command(s) to %2").arg(r.commands.size()).arg(QFileInfo(spk).fileName()), "#15803d");
		showPackageDone(tr("Added the files to %1.").arg(QDir::toNativeSeparators(spk)), QFileInfo(spk).absolutePath());
	}
}

void MainWindow::makePackage(bool zip)
{
	if (!_hasProject || _compiling) return;
	onSettingsEdited();
	const packager::Result r = zip ? packager::createZip(_project) : packager::createSpkScript(_project);
	_compLog->appendPlainText(tr("--- Package ---"));
	if (!r.ok)
	{
		_compLog->appendPlainText(r.error);
		setCompileStatus(tr("Packaging failed - see the compile output"), "#b3261e");
		_compDock->show();
		return;
	}
	for (const QString& w : r.warnings) _compLog->appendPlainText(tr("Warning: %1").arg(w));
	for (const QString& s : r.skipped) _compLog->appendPlainText(tr("Skipped extra file %1: the package already has a file of that name").arg(s));
	_compLog->appendPlainText(tr("Wrote %1 (%n script(s)%2)", "", r.scripts).arg(QDir::toNativeSeparators(r.output)).arg(r.text ? tr(" + text file") : QString()));
	if (r.readme || r.extras) _compLog->appendPlainText(tr("Package also contains: %1%2").arg(r.readme ? tr("readme") : QString(), r.extras ? (r.readme ? ", " : QString()) + tr("%n extra file(s)", "", r.extras) : QString()));
	setCompileStatus(tr("Created %1").arg(QFileInfo(r.output).fileName()) + (r.warnings.isEmpty() ? QString() : tr(" - %1 warning(s)").arg(r.warnings.size())), r.warnings.isEmpty() ? "#15803d" : "#a15c00");
	if (!r.warnings.isEmpty()) _compDock->show();
	if (!zip && _project.pkgBuildSpk) runSpkTool(r.output);
	else showPackageDone(tr("Created %1").arg(QDir::toNativeSeparators(r.output)), QFileInfo(r.output).absolutePath());
	// skipped extra files: offer to take them out of the list (not in unattended runs)
	if (!r.skipped.isEmpty() && QGuiApplication::platformName() != "offscreen")
	{
		QString names = r.skipped.mid(0, 12).join("\n");
		if (r.skipped.size() > 12) names += tr("\n... and %n more", "", r.skipped.size() - 12);
		if (QMessageBox::question(this, tr("Extra files skipped"),
			tr("These extra files have the same name as a file that is already in the package (a script or text of the project, or an earlier extra file) and were left out:\n\n%1\n\nRemove them from the extra files list?").arg(names)) == QMessageBox::Yes)
		{
			QList<int> idx = r.skippedEntries;
			std::sort(idx.begin(), idx.end(), std::greater<int>());
			idx.erase(std::unique(idx.begin(), idx.end()), idx.end());
			for (int i : idx) if (i >= 0 && i < _project.pkgFiles.size()) _project.pkgFiles.removeAt(i);
			refreshPackageFiles();
			markDirty();
		}
	}
}

void MainWindow::setCompileStatus(const QString& text, const QString& color)
{
	QString color2 = color;
	if (_missionErrors > 0 && _hasProject) { _compStatus->setText(text + tr(" - %n mission file error(s)", "", _missionErrors)); color2 = "#b3261e"; }
	else _compStatus->setText(text);
	_compStatus->setStyleSheet(color2.isEmpty() ? QString() : QStringLiteral("color:%1;font-weight:600;").arg(color));
}

// BuildPage hook: the data is built from the patched XML, which is (re)made here when the base file or the patch changed
bool MainWindow::prepareBuildXml(QString* xml, QString* error, QStringList* log)
{
	if (xml) xml->clear();
	if (!_hasProject || !_project.patchEnabled()) return true;
	if (!QFileInfo::exists(_project.patchPath())) { if (error) *error = tr("The patch file %1 does not exist.").arg(QDir::toNativeSeparators(_project.patchPath())); return false; }
	QString why;
	if (_project.patchStale(&why) || _project.patchStamp.isEmpty())
	{
		QStringList l;
		if (!_project.applyPatch(error, &l)) return false;
		markDirty();
		if (log) { *log << tr("Applied %1 to %2 (%3)").arg(QDir::toNativeSeparators(_project.patchPath()), QDir::toNativeSeparators(_project.abs(_project.build.gameXml)), why.isEmpty() ? tr("forced") : why); for (const QString& x : l) *log << (x.contains("nothing matches") || x.contains("missing") || x.contains("unknown") ? tr("Warning: %1").arg(x) : x); }
		_compLog->appendPlainText(l.value(0));
		for (int i = 1; i < l.size(); ++i) _compLog->appendPlainText(tr("Patch warning: %1").arg(l[i]));
	}
	if (xml) *xml = _project.patchedPath();
	return true;
}

void MainWindow::ensureData(std::function<void(bool)> cont)
{
	QString why;
	const bool needs = _hasProject && _project.autoBuildData && _project.dataStale(&why) && _project.canBuildData();
	if (!needs && !_build->isBuilding()) { cont(true); return; }
	if (_autoBuilding) { cont(false); return; }
	_autoBuilding = true;
	auto done = std::make_shared<QMetaObject::Connection>();
	*done = connect(_build, &BuildPage::buildStateChanged, this, [this, done, cont](bool building) {
		if (building) return;
		disconnect(*done);
		_autoBuilding = false;
		const bool ok = _build->lastBuildOk();
		if (ok) { _project.dataStamp = _project.gameXmlStamp(); updateDataStatus(); }
		else setCompileStatus(tr("The automatic data build failed - see the Build Data window"), "#b3261e");
		cont(ok);
	});
	if (_build->isBuilding()) { setCompileStatus(tr("Waiting for the data build to finish..."), "#1d4ed8"); return; }
	_compLog->appendPlainText(tr("Data file out of date (%1) - building it first").arg(why));
	setCompileStatus(tr("Building the data file (%1)...").arg(why), "#1d4ed8");
	_build->startBuildNoPrompt();
}

void MainWindow::cleanProject()
{
	if (!_hasProject || _compiling) return;
	const QString p = _project.cacheStatePath();
	if (!p.isEmpty() && QFileInfo::exists(p) && !QFile::remove(p))
	{
		setCompileStatus(tr("Could not delete %1").arg(QDir::toNativeSeparators(p)), "#b3261e");
		return;
	}
	_libInfo.clear();
	for (auto it = _itemByPath.constBegin(); it != _itemByPath.constEnd(); ++it)
		if (it.value()) styleScriptItem(it.value());
	updateFolderSummaries();
	setCompileStatus(tr("Project cleaned - the next Compile will compile every script"), "#1d4ed8");
}

void MainWindow::cancelCompile()
{
	if (!_compiling || !_compCancel || _compCancel->load()) return;
	_compCancel->store(true);
	_btnCompCancel->setEnabled(false);
	_actCancelCompile->setEnabled(false);
	setCompileStatus(tr("Cancelling - waiting for the current script to finish..."), "#a15c00");
}


// ---- compile cache: what every script was compiled from, so Compile all can skip the scripts that did not change ----
namespace {
struct CacheDep { QString path; qint64 size = 0, mtime = 0; QString crc; };
struct CacheEntry
{
	qint64 size = 0, mtime = 0, outSize = 0, outMtime = 0, when = 0;
	QString crc, ctx, out;
	int errors = 0, warnings = 0;
	QList<CacheDep> deps;
	QJsonArray messages;
};
using CacheMap = QMap<QString, CacheEntry>;   // by project-relative script path

QString fileCrcHex(const QString& path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return QString();
	QCryptographicHash h(QCryptographicHash::Md5);
	h.addData(&f);
	return QString::fromLatin1(h.result().toHex());
}
QString normPath(const QString& p)
{
	const QFileInfo fi(p);
	const QString c = fi.canonicalFilePath();
	return c.isEmpty() ? QDir::cleanPath(fi.absoluteFilePath()) : c;
}
CacheDep statDep(const QString& path)
{
	CacheDep d; d.path = path;
	const QFileInfo fi(path);
	d.size = fi.size(); d.mtime = fi.lastModified().toMSecsSinceEpoch();
	d.crc = fileCrcHex(path);
	return d;
}
// size and date equal: unchanged; date different but size equal: compare the CRC; anything else: changed
bool depUnchanged(const CacheDep& d, const QString& absPath)
{
	const QFileInfo fi(absPath);
	if (!fi.exists() || fi.size() != d.size) return false;
	if (fi.lastModified().toMSecsSinceEpoch() == d.mtime) return true;
	return !d.crc.isEmpty() && fileCrcHex(absPath) == d.crc;
}
CacheMap loadCache(const Project& p, QHash<QString, qint64>* libs = nullptr, QHash<QString, QPair<qint64, qint64>>* libStat = nullptr, QString* status = nullptr)
{
	CacheMap m;
	QFile f(p.cacheStatePath());
	if (p.cacheStatePath().isEmpty() || !f.open(QIODevice::ReadOnly)) { if (status) *status = QStringLiteral("no cache file yet (%1)").arg(QDir::toNativeSeparators(p.cacheStatePath())); return m; }
	QJsonParseError pe;
	const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
	if (pe.error != QJsonParseError::NoError) { if (status) *status = QStringLiteral("the cache file could not be read (%1 at offset %2)").arg(pe.errorString()).arg(pe.offset); return m; }
	const QJsonObject root = doc.object();
	if (root.value("version").toInt() != 1) { if (status) *status = QStringLiteral("the cache file has another format"); return m; }
	const QJsonObject sc = root.value("scripts").toObject();
	for (auto it = sc.begin(); it != sc.end(); ++it)
	{
		const QJsonObject o = it.value().toObject();
		CacheEntry e;
		e.size = (qint64)o.value("size").toDouble(); e.mtime = (qint64)o.value("mtime").toDouble();
		e.outSize = (qint64)o.value("outSize").toDouble(); e.outMtime = (qint64)o.value("outMtime").toDouble();
		e.when = (qint64)o.value("when").toDouble();
		e.crc = o.value("crc").toString(); e.ctx = o.value("ctx").toString(); e.out = o.value("out").toString();
		e.errors = o.value("errors").toInt(); e.warnings = o.value("warnings").toInt();
		for (const QJsonValue& v : o.value("deps").toArray())
		{
			const QJsonObject d = v.toObject();
			CacheDep cd; cd.path = d.value("p").toString(); cd.size = (qint64)d.value("size").toDouble(); cd.mtime = (qint64)d.value("mtime").toDouble(); cd.crc = d.value("crc").toString();
			e.deps << cd;
		}
		e.messages = o.value("messages").toArray();
		m.insert(it.key(), e);
	}
	if (status) *status = QStringLiteral("%1 script(s) in the cache").arg(m.size());
	if (libs)
	{
		const QJsonObject lb = root.value("libraries").toObject();
		for (auto it = lb.begin(); it != lb.end(); ++it)
		{
			const QJsonObject o = it.value().toObject();
			libs->insert(it.key(), o.value("used").toInt());
			if (libStat) libStat->insert(it.key(), qMakePair((qint64)o.value("size").toDouble(), (qint64)o.value("mtime").toDouble()));
		}
	}
	return m;
}
QString& cacheWriteError() { static QString e; return e; }
bool saveCache(const Project& p, const CacheMap& m, const QHash<QString, QPair<int, QPair<qint64, qint64>>>& libs)
{
	if (p.cacheStatePath().isEmpty()) return true;
	QJsonObject sc;
	for (auto it = m.begin(); it != m.end(); ++it)
	{
		const CacheEntry& e = it.value();
		QJsonObject o;
		o["size"] = (double)e.size; o["mtime"] = (double)e.mtime; o["crc"] = e.crc; o["ctx"] = e.ctx;
		o["out"] = e.out; o["outSize"] = (double)e.outSize; o["outMtime"] = (double)e.outMtime; o["when"] = (double)e.when;
		o["errors"] = e.errors; o["warnings"] = e.warnings;
		QJsonArray deps;
		for (const CacheDep& d : e.deps) { QJsonObject x; x["p"] = d.path; x["size"] = (double)d.size; x["mtime"] = (double)d.mtime; x["crc"] = d.crc; deps.append(x); }
		o["deps"] = deps;
		o["messages"] = e.messages;
		sc[it.key()] = o;
	}
	QJsonObject lb;
	for (auto it = libs.begin(); it != libs.end(); ++it)
	{
		QJsonObject o; o["used"] = it.value().first; o["size"] = (double)it.value().second.first; o["mtime"] = (double)it.value().second.second;
		lb[it.key()] = o;
	}
	QJsonObject root; root["version"] = 1; root["scripts"] = sc; root["libraries"] = lb;
	const QByteArray data = QJsonDocument(root).toJson(QJsonDocument::Compact);
	// Qt's own file writes were refused on one machine ("Unknown error", -1), so several ways are tried: Qt in small pieces, then the C++ runtime
	QString& err = cacheWriteError();
	err.clear();
	const QString target = p.cacheStatePath();
	auto writeQt = [&](const QString& path) {
		QFile f(path);
		if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { err += QStringLiteral("[open %1: %2] ").arg(path, f.errorString()); return false; }
		qint64 done = 0;
		while (done < data.size())
		{
			const qint64 n = f.write(data.constData() + done, qMin<qint64>(4096, data.size() - done));
			if (n <= 0) { err += QStringLiteral("[Qt write at %1 of %2: %3] ").arg(done).arg(data.size()).arg(f.errorString()); f.close(); return false; }
			done += n;
		}
		if (!f.flush()) { err += QStringLiteral("[flush: %1] ").arg(f.errorString()); f.close(); return false; }
		f.close();
		return true;
	};
	auto writeStd = [&](const QString& path) {
#ifdef Q_OS_WIN
		std::ofstream o(reinterpret_cast<const wchar_t*>(path.utf16()), std::ios::binary | std::ios::trunc);
#else
		std::ofstream o(path.toStdString(), std::ios::binary | std::ios::trunc);
#endif
		if (!o) { err += QStringLiteral("[std open failed, errno %1] ").arg(errno); return false; }
		o.write(data.constData(), data.size());
		o.flush();
		if (!o) { err += QStringLiteral("[std write failed, errno %1] ").arg(errno); return false; }
		return true;
	};
	for (int attempt = 0; attempt < 2; ++attempt)
	{
		if (writeQt(target) || writeStd(target)) { err.clear(); return true; }
		QThread::msleep(100);
	}
	return false;
}
}   // namespace

void MainWindow::loadLibInfo()
{
	_libInfo.clear();
	if (!_hasProject) return;
	const CacheMap cm = loadCache(_project);
	refreshLibInfo(&cm);
}

// the library marks come from the CRCs recorded per script, so they are right after every script and survive a cancelled compile
void MainWindow::refreshLibInfo(const void* cacheMap)
{
	const CacheMap& cm = *static_cast<const CacheMap*>(cacheMap);
	QHash<QString, QList<const CacheDep*>> uses;
	for (auto it = cm.constBegin(); it != cm.constEnd(); ++it)
		for (const CacheDep& d : it->deps) uses[normPath(_project.abs(d.path))].append(&d);
	_libInfo.clear();
	if (cm.isEmpty()) return;
	for (const ScriptEntry& e : _project.scripts())
	{
		if (!e.library) continue;
		LibInfo li;
		const auto u = uses.constFind(normPath(e.path));
		const QFileInfo fi(e.path);
		li.size = fi.size(); li.mtime = fi.lastModified().toMSecsSinceEpoch();
		if (u != uses.constEnd())
		{
			li.usedBy = u->size();
			for (const CacheDep* d : *u)
				if (!depUnchanged(*d, e.path)) { li.size = -1; break; }   // some script was compiled from another version
		}
		_libInfo.insert(e.path, li);
	}
}

void MainWindow::compileProject(const QStringList& filesIn, bool force)
{
	if (!_hasProject || _compiling) return;
	if (!_autoBuilding && (_build->isBuilding() || (_project.autoBuildData && _project.dataStale())))
	{
		ensureData([this, filesIn, force](bool ok) { if (ok) compileProject(filesIn, force); else emit compileFinished(false); });
		return;
	}
	if (_build->isBuilding()) { setCompileStatus(tr("A data file is being built - try again when it finishes."), "#b3261e"); return; }
	const QString dat = _project.dataFilePath();
	if (dat.isEmpty() || !QFileInfo::exists(dat))
	{
		setCompileStatus(tr("No data file yet - build it first (Data tab > Build now)."), "#b3261e");
		_compLog->setPlainText(tr("The project's data file does not exist: %1").arg(QDir::toNativeSeparators(dat)));
		emit compileFinished(false);
		return;
	}
	QStringList files = filesIn;
	if (files.isEmpty())
		for (const ScriptEntry& e : _project.scripts()) if (!e.library) files << e.path;
	if (files.isEmpty()) { setCompileStatus(tr("There are no script files to compile."), "#b3261e"); emit compileFinished(false); return; }

	const QString outDir = _project.compileDirPath();
	if (!QDir().mkpath(outDir)) { setCompileStatus(tr("Could not create %1").arg(QDir::toNativeSeparators(outDir)), "#b3261e"); emit compileFinished(false); return; }

	bridge::CompileRequest req;
	req.dataFile = dat.toStdWString();
	req.outDir = outDir.toStdWString();
	for (const QString& f : files) { req.files.push_back(f.toStdWString()); req.outExt[f.toStdWString()] = _project.outputFormat(f).toStdWString(); }
	for (const QString& d : _project.scanFolders()) req.scanDirs.push_back(d.toStdWString());
	for (const QString& e : _project.excludeFiles()) req.excludes.push_back(e.toStdWString());
	for (const QString& d : _project.defines) req.defines.push_back(d.toStdWString());
	if (_project.textExport && !_project.textFilePath().isEmpty())
	{
		const QString tf = _project.textFilePath();
		if (!QDir().mkpath(QFileInfo(tf).absolutePath())) { setCompileStatus(tr("Could not create the folder of %1").arg(QDir::toNativeSeparators(tf)), "#b3261e"); emit compileFinished(false); return; }
		req.textFile = tf.toStdWString();
		QSet<QPair<int, int>> taken;
		for (const TextEntry& g : _project.generatedTexts) taken.insert({ g.page, g.id });
		for (const TextEntry& t : _project.extraTexts)
		{
			if (taken.contains({ t.page, t.id }) || t.text.isEmpty()) continue;
			taken.insert({ t.page, t.id });
			bridge::CompileText ct; ct.page = t.page; ct.id = t.id; ct.text = t.text.toStdWString();
			req.extraTexts.push_back(ct);
		}
	}
	for (const QString& inc : _project.includeFiles)
	{
		const QString a = _project.abs(inc);
		if (!QFileInfo::exists(a))
		{
			setCompileStatus(tr("The global include %1 does not exist.").arg(QDir::toNativeSeparators(a)), "#b3261e");
			_compLog->setPlainText(tr("Global include file not found: %1").arg(QDir::toNativeSeparators(a)));
			emit compileFinished(false);
			return;
		}
		req.includes.push_back(a.toStdWString());
	}

	{
		// the include folders, then the library folders: library files are meant to be #included by name
		QStringList seen;
		for (const QStringList* l : { &_project.includeDirs, &_project.libraryDirs })
			for (const QString& d : *l)
			{
				const QString a = QDir::cleanPath(_project.abs(d));
				if (!QDir(a).exists() || seen.contains(a, Qt::CaseInsensitive)) continue;
				seen << a;
				req.includeDirs.push_back(a.toStdWString());
			}
	}

	_compCancel = std::make_shared<std::atomic<bool>>(false);
	req.cancel = _compCancel;
	for (const QString& w : _project.errorWarnings) req.errorWarnings.push_back(w.toStdWString());
	for (const QString& w : _project.ignoreWarnings) req.ignoreWarnings.push_back(w.toStdWString());

	// incremental compile: Compile all skips the scripts whose file, includes and settings are the same as at their last good compile
	QStringList toCompile = files, skipped;
	auto cache = QSharedPointer<CacheMap>::create(loadCache(_project));
	auto ctxOf = QSharedPointer<QHash<QString, QString>>::create();
	auto outMap = QSharedPointer<QHash<QString, QString>>::create();
	auto outPathOf = [outMap](const QString& f) { return outMap->value(f); };
	QStringList globalIncs;
	for (const std::wstring& g : req.includes) globalIncs << QString::fromStdWString(g);
	auto outPathCalc = [&](const QString& f) {
		QString name = QFileInfo(f).fileName();
		const int dot = name.lastIndexOf('.');
		if (dot > 0) name = name.left(dot);
		return outDir + "/" + name + "." + (_project.outputFormat(f) == "pck" ? "pck" : "xml");
	};
	{
		QCryptographicHash h(QCryptographicHash::Sha1);
		auto add = [&h](const QString& s) { h.addData(s.toUtf8()); h.addData(QByteArrayView("\n", 1)); };
		add(QString("XScript library %1").arg(QString::fromStdString(bridge::libraryVersion())));
		const QFileInfo di(dat);
		// a rebuilt data file is never byte-identical, so when it is built from XML the XML's content stands for it
		const QString srcXml = _project.dataMode == Project::BuildFromXml ? _project.effectiveGameXml() : QString();
		if (!srcXml.isEmpty() && QFileInfo::exists(srcXml)) add(QString("X|%1|%2").arg(QFileInfo(srcXml).size()).arg(fileCrcHex(srcXml)));
		else add(QString("%1|%2|%3").arg(dat).arg(di.size()).arg(fileCrcHex(dat)));
		for (const QString& s : _project.defines) add("D" + s);
		for (const std::wstring& s : req.includeDirs) add("I" + QString::fromStdWString(s));
		for (const QString& s : _project.errorWarnings) add("E" + s);
		for (const QString& s : _project.ignoreWarnings) add("W" + s);
		for (const QString& s : _project.scanFolders()) add("S" + s);
		for (const QString& s : globalIncs) add("G" + s);
		add(QString("T%1").arg(QString::fromStdWString(req.textFile)));
		{   // the texts of the messages are kept in the cache: another language file means compiling again
			const QString lf = QString::fromStdString(XScript::messages::languageFilePath());
			if (!lf.isEmpty() && QFileInfo::exists(lf)) add(QString("L|%1|%2").arg(QFileInfo(lf).size()).arg(fileCrcHex(lf)));
		}
		const QString base = QString::fromLatin1(h.result().toHex());
		for (const QString& f : files) { outMap->insert(f, outPathCalc(f)); ctxOf->insert(f, base + "|" + outMap->value(f)); }
	}
	if (filesIn.isEmpty() && !force)
	{
		toCompile.clear();
		for (const QString& f : files)
		{
			bool same = false;
			const auto ce = cache->constFind(_project.rel(f));
			if (ce != cache->constEnd() && ce->errors == 0 && ce->ctx == ctxOf->value(f))
			{
				CacheDep self; self.size = ce->size; self.mtime = ce->mtime; self.crc = ce->crc;
				same = depUnchanged(self, f);
				for (const CacheDep& d : ce->deps)
					if (same && !depUnchanged(d, _project.abs(d.path))) same = false;
				if (same)
				{
					const QFileInfo oi(ce->out);
					same = oi.exists() && oi.size() == ce->outSize && oi.lastModified().toMSecsSinceEpoch() == ce->outMtime;
				}
			}
			(same ? skipped : toCompile) << f;
		}
		if (!skipped.isEmpty())
		{
			req.files.clear();
			for (const QString& f : toCompile) req.files.push_back(f.toStdWString());
			if (!req.textFile.empty())
			{
				// the text file is written again from this compile: the texts of the skipped scripts have to go in too
				QSet<QString> sk;
				for (const QString& f : skipped) sk.insert(_project.rel(f));
				std::vector<bridge::CompileText> keepTexts;
				for (const TextEntry& g : _project.generatedTexts)
					if (sk.contains(g.script)) { bridge::CompileText ct; ct.page = g.page; ct.id = g.id; ct.text = g.text.toStdWString(); keepTexts.push_back(ct); }
				req.extraTexts.insert(req.extraTexts.begin(), keepTexts.begin(), keepTexts.end());
			}
		}
	}
	const int skippedCount = skipped.size();

	// automatic version numbers: raise #VERSION of the scripts that changed since their last successful compile
	struct AutoVer { QString crc; QByteArray original; bool bumped = false; };
	QMap<QString, AutoVer> autoVer;
	QStringList autoVerLog;
	const QString verState = _project.versionStatePath();
	auto verCrcs = QSharedPointer<QMap<QString, QString>>::create(autoversion::loadState(verState));
	{
		QSet<QString> libs;
		for (const ScriptEntry& e : _project.scripts()) if (e.library) libs.insert(e.path);
		for (const QString& f : toCompile)
		{
			if (libs.contains(f) || !_project.autoVersionFor(f)) continue;
			QFile rf(f);
			if (!rf.open(QIODevice::ReadOnly)) continue;
			const QByteArray bytes = rf.readAll();
			rf.close();
			AutoVer av;
			av.crc = autoversion::contentCrc(bytes);
			const QString stored = verCrcs->value(_project.rel(f));
			if (!stored.isEmpty() && stored != av.crc)
			{
				QByteArray res; int o = 0, n = 0;
				QFile wf(f);
				if (autoversion::raise(bytes, &res, &o, &n) && wf.open(QIODevice::WriteOnly | QIODevice::Truncate) && wf.write(res) == res.size())
				{
					av.original = bytes; av.bumped = true;
					autoVerLog << tr("%1: version raised from %2 to %3 (the script changed)").arg(QFileInfo(f).fileName()).arg(o).arg(n);
				}
				else autoVerLog << tr("%1: could not raise the version (the file is not writable)").arg(QFileInfo(f).fileName());
			}
			else if (stored.isEmpty()) autoVerLog << tr("%1: version tracking started (the version is kept)").arg(QFileInfo(f).fileName());
			autoVer.insert(f, av);
		}
	}

	_compiling = true;
	_actCompile->setEnabled(false);
	_actRebuild->setEnabled(false);
	_actClean->setEnabled(false);
	_actCancelCompile->setEnabled(true);
	_btnCompCancel->setEnabled(true);
	_btnCompCancel->setVisible(true);
	if (filesIn.isEmpty())
	{
		_compProblems->setRowCount(0);
		_compTabs->setTabText(1, tr("Errors && warnings"));
		_filtErrors->setText(tr("Errors (0)")); _filtWarnings->setText(tr("Warnings (0)"));
		_missionErrors = 0;
		validateMissionFiles(_project.missionFiles(), false);   // Compile all also checks the mission files
	}
	else
	{
		// compiling only some scripts: drop just their old messages, the others stay
		const QSet<QString> redo(files.begin(), files.end());
		for (int r = _compProblems->rowCount() - 1; r >= 0; --r)
			if (redo.contains(_compProblems->item(r, 0)->data(Qt::UserRole + 3).toString())) _compProblems->removeRow(r);
		addProblemRows(QString(), QList<Diag>());   // only refreshes the counts
	}
	for (const QString& f : skipped)
	{
		// not compiled again: show what the last compile of it reported
		const CacheEntry& ce = cache->value(_project.rel(f));
		FileResult fr;
		fr.ok = true; fr.errors = ce.errors; fr.warnings = ce.warnings; fr.skipped = true;
		fr.when = QDateTime::currentDateTime();   // checked now: the file is as it was at its last compile
		for (const QJsonValue& v : ce.messages)
		{
			const QJsonObject o = v.toObject();
			Diag d;
			d.error = o.value("error").toBool(); d.code = o.value("code").toInt(); d.line = o.value("line").toInt(); d.column = o.value("column").toInt();
			d.file = o.value("file").toString(); d.message = o.value("message").toString(); d.text = o.value("text").toString();
			fr.messages.append(d);
		}
		_results.insert(f, fr);
		addProblemRows(f, fr.messages);
		if (QTreeWidgetItem* it = _itemByPath.value(f)) styleScriptItem(it);
	}
	if (toCompile.isEmpty())
	{
		_compiling = false;
		_actCompile->setEnabled(true);
		_actRebuild->setEnabled(true);
		_actCancelCompile->setEnabled(false);
		_btnCompCancel->setVisible(false);
		_compLog->setPlainText(tr("All %n script(s) are up to date - nothing to compile (use Project > Rebuild all to compile them anyway).", "", skippedCount));
		if (filesIn.isEmpty() && !_missionLog.isEmpty()) _compLog->appendPlainText("\n" + _missionLog.join('\n'));
		updateFolderSummaries();
		writeVsCodeDiagnostics(files);
		setCompileStatus(tr("All %n script(s) up to date - %1", "", skippedCount).arg(QTime::currentTime().toString("HH:mm:ss")), "#15803d");
		if (_compProblems->rowCount() > 0) { _compTabs->setCurrentIndex(1); _compDock->show(); }
		emit compileFinished(true);
		return;
	}
	_compLog->clear();
	_compLog->appendPlainText(tr("Compiling %n script(s) into %1", "", toCompile.size()).arg(QDir::toNativeSeparators(outDir)));
	if (skippedCount > 0) _compLog->appendPlainText(tr("%n script(s) unchanged since their last compile - skipped", "", skippedCount));
	for (const QString& l : autoVerLog) _compLog->appendPlainText(l);
	if (filesIn.isEmpty() && !_missionLog.isEmpty()) { _compLog->appendPlainText(QString()); for (const QString& l : _missionLog) _compLog->appendPlainText(l); }
	_compProgress->setRange(0, toCompile.size());
	_compProgress->setValue(0);
	_compProgress->setFormat("%v / %m");
	_compProgress->setVisible(true);
	setCompileStatus(tr("Compiling..."), "#1d4ed8");
	auto doneSet = QSharedPointer<QSet<QString>>::create();
	_pending.clear();
	for (const QString& f : toCompile) { _pending.insert(f, false); if (QTreeWidgetItem* it = _itemByPath.value(f)) styleScriptItem(it); }
	QPointer<MainWindow> self(this);
	const QStringList compiledPaths = files;
	const bool fullRun = filesIn.isEmpty();
	_cacheSavedAt = QDateTime::currentDateTime();
	QThread* th = QThread::create([self, req, compiledPaths, autoVer, verCrcs, verState, doneSet, cache, ctxOf, globalIncs, outPathOf, skippedCount, fullRun]() {
		auto post = [self](std::function<void(MainWindow*)> fn) {
			QMetaObject::invokeMethod(self.data(), [self, fn] { if (self) fn(self.data()); }, Qt::QueuedConnection);
		};
		const int total = (int)req.files.size();
		int ok = 0, warns = 0;
		const int failed = bridge::runCompile(req,
			[&](const std::wstring& line) { const QString l = QString::fromStdWString(line); post([l](MainWindow* w) { w->_compLog->appendPlainText(l); }); },
			[&](int i, int, const std::wstring& file, bool done, const bridge::CompileFileResult& res) {
				const QString path = QString::fromStdWString(file);
				const QString name = QFileInfo(path).fileName();
				if (done && res.ok) ++ok;
				if (done) warns += res.warnings;
				const AutoVer ai = autoVer.value(path);
				const bool tracked = autoVer.contains(path);
				post([i, path, name, done, res, ai, tracked, verCrcs, doneSet, cache, ctxOf, globalIncs, outPathOf](MainWindow* w) {
					w->_compProgress->setValue(done ? i + 1 : i);
					w->setCompileStatus(w->tr("Compiling %1 ...").arg(name), "#1d4ed8");
					if (!done)
					{
						w->_pending[path] = true;
						if (QTreeWidgetItem* it = w->_itemByPath.value(path)) w->styleScriptItem(it);
						return;
					}
					w->_pending.remove(path);
					doneSet->insert(path);
					FileResult fr;
					fr.ok = res.ok; fr.errors = res.errors; fr.warnings = res.warnings; fr.when = QDateTime::currentDateTime();
					for (const auto& m : res.messages)
					{
						Diag d;
						d.error = m.error; d.code = m.code; d.line = m.line; d.column = m.column;
						d.file = QString::fromStdWString(m.file); d.message = QString::fromStdWString(m.message); d.text = QString::fromStdWString(m.text);
						fr.messages.append(d);
					}
					w->_results.insert(path, fr);
					w->addProblemRows(path, fr.messages);
					{
						// remember what this script was compiled from
						const QString key = w->_project.rel(path);
						if (res.ok && res.errors == 0)
						{
							CacheEntry ce;
							const CacheDep self = statDep(path);
							ce.size = self.size; ce.mtime = self.mtime; ce.crc = self.crc;
							ce.ctx = ctxOf->value(path);
							ce.out = outPathOf(path);
							const QFileInfo oi(ce.out);
							ce.outSize = oi.size(); ce.outMtime = oi.lastModified().toMSecsSinceEpoch();
							ce.when = QDateTime::currentMSecsSinceEpoch();
							ce.errors = res.errors; ce.warnings = res.warnings;
							QStringList deps = globalIncs;
							for (const std::wstring& f : res.includedFiles) deps << QString::fromStdWString(f);
							QSet<QString> seen; seen.insert(normPath(path));
							for (const QString& d : deps)
							{
								const QString n = normPath(d);
								if (seen.contains(n) || !QFileInfo::exists(n)) continue;
								seen.insert(n);
								CacheDep cd = statDep(n);
								cd.path = w->_project.rel(n);
								ce.deps << cd;
							}
							for (const Diag& d : fr.messages)
							{
								QJsonObject o;
								o["error"] = d.error; o["code"] = d.code; o["line"] = d.line; o["column"] = d.column;
								auto clean = [](const QString& s) { return QString::fromUtf8(s.toUtf8()); };   // lone surrogates would make the file unreadable
								o["file"] = clean(d.file); o["message"] = clean(d.message); o["text"] = clean(d.text);
								ce.messages.append(o);
							}
							cache->insert(key, ce);
						}
						else cache->remove(key);
						// saved after every script, so a cancelled or crashed compile carries on where it stopped
						if (!w->_cacheSavedAt.isValid() || w->_cacheSavedAt.msecsTo(QDateTime::currentDateTime()) > 15000)
						{
							if (!saveCache(w->_project, *cache, {})) w->_compLog->appendPlainText(w->tr("Warning: the compile cache could not be written to %1: %2").arg(QDir::toNativeSeparators(w->_project.cacheStatePath()), cacheWriteError()));   // now and then, so a cancelled or crashed compile carries on where it stopped
							w->_cacheSavedAt = QDateTime::currentDateTime();
						}
					}
					if (tracked)
					{
						if (res.ok) verCrcs->insert(w->_project.rel(path), ai.crc);
						else if (ai.bumped)
						{
							QFile wf(path);   // the compile failed: put the old version back
							if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) wf.write(ai.original);
						}
					}
					if (!res.texts.empty() || res.ok)
					{
						const QString rel = w->_project.rel(path);
						QList<TextEntry> keep;
						for (const TextEntry& g : w->_project.generatedTexts) if (g.script != rel) keep << g;
						for (const auto& t : res.texts)
						{
							TextEntry e; e.page = (int)t.page; e.id = (int)t.id; e.text = QString::fromStdWString(t.text); e.script = rel;
							const QString f = QFileInfo(QString::fromStdWString(t.file)).fileName();
							e.source = f.isEmpty() ? QFileInfo(path).fileName() : (t.line > 0 ? QStringLiteral("%1:%2").arg(f).arg(t.line) : f);
							keep << e;
						}
						if (keep != w->_project.generatedTexts) { w->_project.generatedTexts = keep; w->markDirty(); }
						w->refreshTexts();
					}
					if (QTreeWidgetItem* it = w->_itemByPath.value(path)) w->styleScriptItem(it);
				});
			});
		post([failed, total, ok, warns, compiledPaths, verCrcs, verState, autoVer, doneSet, cache, skippedCount, fullRun](MainWindow* w) {
			const bool cancelled = w->_compCancel && w->_compCancel->load();
			// scripts that were never compiled (cancelled): put back the version that was raised for them
			for (auto it = autoVer.constBegin(); it != autoVer.constEnd(); ++it)
				if (it.value().bumped && !doneSet->contains(it.key()))
				{
					QFile wf(it.key());
					if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) wf.write(it.value().original);
				}
			if (!verCrcs->isEmpty() && failed >= 0) autoversion::saveState(verState, *verCrcs);
			if (failed >= 0)
			{
				if (!saveCache(w->_project, *cache, {})) w->_compLog->appendPlainText(w->tr("Warning: the compile cache could not be written (%1) - the next compile will not skip these scripts. %2").arg(QDir::toNativeSeparators(w->_project.cacheStatePath()), cacheWriteError()));
				w->refreshLibInfo(cache.data());
				for (auto it = w->_libInfo.constBegin(); it != w->_libInfo.constEnd(); ++it)
					if (QTreeWidgetItem* ti = w->_itemByPath.value(it.key())) w->styleScriptItem(ti);
			}
			// scripts that never got compiled (cancelled) show their previous status again
			const QStringList leftover = w->_pending.keys();
			w->_pending.clear();
			for (const QString& p : leftover)
				if (QTreeWidgetItem* it = w->_itemByPath.value(p)) w->styleScriptItem(it);
			w->_compiling = false;
			w->_actCompile->setEnabled(true);
			w->_actRebuild->setEnabled(true);
			w->_actClean->setEnabled(true);
			w->_compProgress->setVisible(false);
			w->_btnCompCancel->setVisible(false);
			w->_actCancelCompile->setEnabled(false);
			w->updateFolderSummaries();
			if (failed >= 0) w->writeVsCodeDiagnostics(compiledPaths);
			if (w->_compProblems->rowCount() > 0) { w->_compTabs->setCurrentIndex(1); w->_compDock->show(); }
			else w->_compTabs->setCurrentIndex(0);
			if (cancelled && failed >= 0) { w->setCompileStatus(w->tr("Compile cancelled - %1 of %2 script(s) compiled, %3 failed").arg(doneSet->size()).arg(total).arg(failed), "#a15c00"); w->_compDock->show(); }
			else if (failed < 0) { w->setCompileStatus(w->tr("Compile failed - could not load the data file."), "#b3261e"); w->_compDock->show(); }
			else if (failed > 0) { w->setCompileStatus(w->tr("Compiled %1 of %2 script(s), %3 failed").arg(ok).arg(total).arg(failed), "#b3261e"); w->_compDock->show(); }
			else if (warns > 0) w->setCompileStatus(w->tr("Compiled %1 script(s) with %2 warning(s)%4 - %3").arg(total).arg(warns).arg(QTime::currentTime().toString("HH:mm:ss"), skippedCount > 0 ? w->tr(", %1 unchanged").arg(skippedCount) : QString()), "#a15c00");
			else w->setCompileStatus(w->tr("Compiled %1 script(s) OK%3 - %2").arg(total).arg(QTime::currentTime().toString("HH:mm:ss"), skippedCount > 0 ? w->tr(", %1 unchanged").arg(skippedCount) : QString()), "#15803d");
			emit w->compileFinished(failed == 0 && !cancelled);
		});
	});
	connect(th, &QThread::finished, th, &QObject::deleteLater);
	th->start();
}

void MainWindow::changeLanguage(const QString& code)
{
	if (code == xslocale::current()) return;
	xslocale::choose(code);
	const QString e = appsettings::applyLanguage();   // the compiler's texts change at once
	if (!e.isEmpty()) QMessageBox::warning(this, tr("Language file"), e);
	if (QMessageBox::question(this, tr("Language"), tr("The language is used the next time XScript Studio starts. Restart it now?")) != QMessageBox::Yes) return;
	if (close())
		QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
}

void MainWindow::buildMenus()
{
	QMenu* file = menuBar()->addMenu(tr("&File"));
	QMenu* newMenu = file->addMenu(tr("&New"));
	QAction* newAct = newMenu->addAction(tr("&New Project..."), this, &MainWindow::newProject);
	newAct->setShortcut(QKeySequence::New);
	QAction* impAct = newMenu->addAction(tr("&Import from Packager Script..."), this, &MainWindow::importProjectFromScript);
	file->addAction(tr("&Open..."), QKeySequence::Open, this, &MainWindow::openProject);
	file->addSeparator();
	QAction* save = file->addAction(tr("&Save Project"), QKeySequence::Save, this, &MainWindow::saveProject);
	_projectActions << save;
	QAction* closeAct = file->addAction(tr("&Close Project"), QKeySequence(Qt::CTRL | Qt::Key_W), this, &MainWindow::closeProject);
	_projectActions << closeAct;
	file->addSeparator();
	_recentMenu = file->addMenu(tr("&Recent Projects"));
	file->addSeparator();
	file->addAction(tr("E&xit"), QKeySequence::Quit, this, &QWidget::close);

	QMenu* project = menuBar()->addMenu(tr("&Project"));
	_actCompile = project->addAction(tr("&Compile"), QKeySequence(Qt::Key_F7), this, [this] { compileProject(); });
	_actCompile->setToolTip(tr("Compile the scripts that changed since their last compile (F7)"));
	_actRebuild = project->addAction(tr("&Rebuild all"), QKeySequence(Qt::CTRL | Qt::Key_F7), this, [this] { compileProject(QStringList(), true); });
	_actRebuild->setToolTip(tr("Compile every script, even the ones that did not change (Ctrl+F7)"));
	_actCancelCompile = project->addAction(tr("Cancel Compi&le"), QKeySequence(Qt::SHIFT | Qt::Key_F7), this, &MainWindow::cancelCompile);
	_actCancelCompile->setEnabled(false);
	_actClean = project->addAction(tr("Clea&n Project"), this, &MainWindow::cleanProject);
	_actClean->setToolTip(tr("Delete the compile cache, so the next Compile compiles every script"));
	project->addSeparator();
	QAction* locCheck = project->addAction(tr("Check &localisation..."), this, &MainWindow::checkLocalisation);
	locCheck->setToolTip(tr("Compares the text files of the other languages with the primary language: missing and deleted texts, parameters (%s), changed texts"));
	_projectActions << locCheck;
	project->addSeparator();
	QAction* newScript = project->addAction(tr("New &Script..."), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), this, &MainWindow::newScript);
	_projectActions << newScript;

	QMenu* tools = menuBar()->addMenu(tr("&Tools"));
	_toolbar = addToolBar(tr("Tools"));
	_toolbar->setMovable(false);
	_toolbar->setToolButtonStyle(Qt::ToolButtonTextOnly);
	{
		auto* nb = new QToolButton;
		nb->setText(tr("New"));
		nb->setToolButtonStyle(Qt::ToolButtonTextOnly);
		nb->setPopupMode(QToolButton::MenuButtonPopup);   // the button makes a new project, the arrow lists the other ways
		auto* nm = new QMenu(nb);
		nm->addAction(newAct);
		nm->addAction(impAct);
		nb->setMenu(nm);
		connect(nb, &QToolButton::clicked, this, &MainWindow::newProject);
		_toolbar->addWidget(nb);
	}
	_toolbar->addAction(tr("Open"), this, &MainWindow::openProject);
	_projectActions << _toolbar->addAction(tr("Save"), this, &MainWindow::saveProject);
	_toolbar->addSeparator();
	// Tools opens the shared window on whichever page was used last
	auto showData = [this] { _tools[BuildTool]->bringToFront(); };
	tools->addAction(tr("&Tools"), QKeySequence(Qt::CTRL | Qt::Key_1), this, showData);
	_toolbar->addAction(tr("Tools"), this, showData)->setToolTip(tr("Tools (%1)").arg(QKeySequence(Qt::CTRL | Qt::Key_1).toString(QKeySequence::NativeText)));
	tools->addSeparator();
	tools->addAction(tr("&Build Data File"), this, [this] { showTool(BuildTool); });
	tools->addAction(tr("&View Data"), this, [this] { showTool(ViewTool); });
	tools->addAction(tr("&XML Editor"), this, [this] { showTool(XmlTool); });
	tools->addAction(tr("&Patch"), this, [this] { showPatchTool(); });
	tools->addAction(tr("D&ecompiler"), this, [this] { showDecompileTool(); });
	tools->addAction(tr("&Game Texts"), this, [this] { showTextsTool(); });
	tools->addAction(tr("Script &Viewer"), this, [this] { showScriptViewTool(); });
	_toolbar->addAction(tr("Documentation"), this, [this] { showTool(DocsTool); })->setToolTip(tr("Documentation (F1)"));
	_toolbar->addSeparator();
	QAction* vsc = project->addAction(tr("Open in &Visual Studio Code"), QKeySequence(Qt::CTRL | Qt::Key_E), this, [this] { editInVsCode(); });
	vsc->setToolTip(tr("Open the project folder in Visual Studio Code (Ctrl+E); the data file and compile settings are passed on to the XScript extension"));
	_projectActions << vsc;
	_toolbar->addAction(_actCompile);
	QAction* vscBar = _toolbar->addAction(tr("VS Code"), this, [this] { editInVsCode(); });
	vscBar->setToolTip(vsc->toolTip());
	_projectActions << vscBar;
	_projectActions << _actCompile << _actRebuild << _actClean;
	tools->addSeparator();
	tools->addAction(tr("Open build profile (.xsbuild)..."), this, &MainWindow::openBuildProfile);
	tools->addAction(tr("Save build profile as..."), this, &MainWindow::saveBuildProfile);
	tools->addSeparator();
	tools->addAction(tr("&Settings..."), QKeySequence(Qt::CTRL | Qt::Key_Comma), this, [this] { showSettings(QString()); })->setToolTip(tr("Application settings (the same for every project)"));
	QMenu* help = menuBar()->addMenu(tr("&Help"));
	help->addAction(tr("&About XScript Studio"), this, &MainWindow::about);
	help->addSeparator();
	help->addAction(tr("&Documentation"), QKeySequence(Qt::Key_F1), this, [this] { showTool(DocsTool); });

	// the language: a flag at the right end of the menu bar, with the languages found in the locale folder
	{
		const QList<xslocale::Lang> langs = xslocale::available();
		const QString cur = xslocale::current();
		auto* btn = new QToolButton;
		btn->setAutoRaise(true);
		btn->setPopupMode(QToolButton::InstantPopup);
		btn->setStyleSheet("QToolButton::menu-indicator { image: none; }");
		auto* lm = new QMenu(btn);
		auto* grp = new QActionGroup(lm);
		QIcon curFlag; QString curName = cur;
		for (const xslocale::Lang& l : langs)
		{
			QAction* a = lm->addAction(l.flag, l.name);
			a->setCheckable(true); a->setChecked(l.code == cur);
			grp->addAction(a);
			if (l.code == cur) { curFlag = l.flag; curName = l.name; }
			const QString code = l.code;
			connect(a, &QAction::triggered, this, [this, code] { changeLanguage(code); });
		}
		btn->setMenu(lm);
		if (!curFlag.isNull()) { btn->setIcon(curFlag); btn->setIconSize(QSize(24, 16)); }
		else btn->setText(cur.toUpper());
		btn->setToolTip(tr("Language: %1").arg(curName));
		menuBar()->setCornerWidget(btn, Qt::TopRightCorner);
	}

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
	// profiles (config.json): the game XML and data file of the installation plus package settings
	const QList<packager::Profile> profiles = packager::loadProfiles();
	auto* profile = new QComboBox;
	profile->addItem(tr("Blank project (use the last settings)"));
	for (const packager::Profile& pr : profiles) profile->addItem(pr.name);
	profile->addItem(tr("Custom Datafile"));   // after the profiles: the data file is chosen below instead of one of the built-in ones
	const int customIndex = profiles.size() + 1;
	auto* customData = new QLineEdit(QSettings().value("project/lastDataFile").toString());
	auto* customBrowse = new QPushButton(tr("Browse..."));
	auto* customRow = new QHBoxLayout; customRow->addWidget(customData, 1); customRow->addWidget(customBrowse);
	auto* customLabel = new QLabel(tr("Data file"));
	auto* customBox = new QWidget; customBox->setLayout(customRow); customRow->setContentsMargins(0, 0, 0, 0);
	auto* profileNote = new QLabel;
	profileNote->setWordWrap(true);
	profileNote->setObjectName("muted");
	auto showProfile = [&, profile, profileNote, customIndex, customBox, customLabel] {
		const bool custom = profile->currentIndex() == customIndex;
		customBox->setVisible(custom); customLabel->setVisible(custom);
		if (custom) { profileNote->setText(tr("Uses this data file (.dat) instead of one of the built-in game profiles.")); return; }
		const int i = profile->currentIndex() - 1;
		if (i < 0 || i >= profiles.size()) { profileNote->setText(tr("No game data is assigned; set it up on the Data tab afterwards.")); return; }
		const packager::Profile& pr = profiles[i];
		QStringList l;
		if (!pr.description.isEmpty()) l << pr.description;
		QStringList missing;
		for (const QString& f : { pr.data, pr.xml }) if (!f.isEmpty() && !QFileInfo::exists(expandAppDir(packager::storedPath(f)))) missing << QDir::toNativeSeparators(expandAppDir(packager::storedPath(f)));
		if (!missing.isEmpty()) l << tr("<span style='color:#b3261e'>Not found in this installation: %1</span>").arg(missing.join(", ").toHtmlEscaped());
		profileNote->setText(l.join("<br>"));
	};
	{
		const QString lastId = QSettings().value("project/lastProfile").toString();
		for (int i = 0; i < profiles.size(); ++i) if (profiles[i].id == lastId) profile->setCurrentIndex(i + 1);
		if (lastId == "custom") profile->setCurrentIndex(customIndex);
		if (!QSettings().contains("project/lastProfile") && !profiles.isEmpty()) profile->setCurrentIndex(1);   // first start: the first profile
		showProfile();
		connect(profile, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, showProfile);
	}
	form->addRow(tr("Mod name"), name);
	form->addRow(tr("Game profile"), profile);
	form->addRow(customLabel, customBox);
	form->addRow(profileNote);
	// the language of the mod and the text file the texts of the scripts are written to
	auto* language = new QComboBox;
	{
		const int lastLang = QSettings().value("project/lastLanguage", 44).toInt();
		bool have = false;
		for (const auto& l : packager::loadConfig().languages) { language->addItem(packager::languageIcon(l), l.name.isEmpty() ? QString::number(l.id) : QStringLiteral("%1 (%2)").arg(l.name).arg(l.id), l.id); if (l.id == lastLang) have = true; }
		if (!have) language->addItem(QString::number(lastLang), lastLang);
		language->setCurrentIndex(language->findData(lastLang));
	}
	language->setToolTip(tr("The default language of the mod (the number in the text file names, 44 = English). The languages are defined in config.json."));
	auto* textOn = new QCheckBox(tr("Write the texts of the scripts (T() and #text) to a text file"));
	textOn->setChecked(QSettings().value("project/lastTextOn", false).toBool());
	auto* textId = new QSpinBox; textId->setRange(0, 9999); textId->setValue(QSettings().value("project/lastTextId", 1).toInt());
	auto* textFmt = new QComboBox; textFmt->addItem(tr("XML (.xml)"), "xml"); textFmt->addItem(tr("Packed (.pck)"), "pck");
	textFmt->setCurrentIndex(QSettings().value("project/lastTextFmt", "xml").toString() == "pck" ? 1 : 0);
	auto* textName = new QLabel; textName->setObjectName("muted");
	auto* textRow = new QHBoxLayout; textRow->addWidget(new QLabel(tr("ID"))); textRow->addWidget(textId); textRow->addWidget(new QLabel(tr("Format"))); textRow->addWidget(textFmt); textRow->addWidget(textName, 1);
	auto* textBox = new QWidget; textBox->setLayout(textRow); textRow->setContentsMargins(0, 0, 0, 0);
	auto textFileName = [language, textId, textFmt] { return QStringLiteral("t/%1-L%2.%3").arg(textId->value(), 4, 10, QChar('0')).arg(language->currentData().toInt(), 3, 10, QChar('0')).arg(textFmt->currentData().toString()); };
	auto refreshText = [=] { textBox->setEnabled(textOn->isChecked()); textName->setText(textFileName()); };
	refreshText();
	connect(textOn, &QCheckBox::toggled, &dlg, refreshText);
	connect(textId, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, refreshText);
	connect(textFmt, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, refreshText);
	connect(language, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, refreshText);
	connect(customBrowse, &QPushButton::clicked, &dlg, [&, customData] { const QString f = QFileDialog::getOpenFileName(&dlg, tr("Game data file"), customData->text(), tr("Data files (*.dat);;All files (*)")); if (!f.isEmpty()) customData->setText(QDir::toNativeSeparators(f)); });
	form->addRow(tr("Default language"), language);
	form->addRow(textOn);
	form->addRow(QString(), textBox);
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
		const bool customProfile = profile->currentIndex() == customIndex;
		if (customProfile && (customData->text().trimmed().isEmpty() || !QFileInfo::exists(customData->text().trimmed())))
		{ QMessageBox::information(&dlg, tr("New project"), tr("Choose an existing data file (.dat) for the Custom Datafile profile.")); continue; }
		const int pi = customProfile ? -1 : profile->currentIndex() - 1;
		QSettings().setValue("project/lastProfile", customProfile ? QStringLiteral("custom") : (pi >= 0 && pi < profiles.size() ? profiles[pi].id : QString()));
		if (customProfile)
		{
			p.dataMode = Project::UseDataFile;
			p.dataFile = p.rel(QDir::fromNativeSeparators(customData->text().trimmed()));
			QSettings().setValue("project/lastDataFile", customData->text().trimmed());
		}
		p.primaryLanguage = language->currentData().toInt();
		p.textExport = textOn->isChecked();
		if (p.textExport) p.textFile = textFileName();
		QSettings().setValue("project/lastLanguage", p.primaryLanguage);
		QSettings().setValue("project/lastTextOn", p.textExport);
		QSettings().setValue("project/lastTextId", textId->value());
		QSettings().setValue("project/lastTextFmt", textFmt->currentData().toString());
		if (pi >= 0 && pi < profiles.size())
		{
			const packager::Profile& pr = profiles[pi];
			if (!pr.xml.isEmpty()) p.build.gameXml = packager::storedPath(pr.xml);
			p.build.gameDir = pr.gameDir.isEmpty() ? QString() : packager::storedPath(pr.gameDir);
			if (!pr.data.isEmpty()) { p.dataMode = Project::UseBuiltIn; p.dataProfile = pr.id; p.dataFile = packager::storedPath(pr.data); }
			if (!pr.game.isEmpty()) p.pkgGame = pr.game;
			if (!pr.pluginType.isEmpty()) p.pkgPluginType = pr.pluginType;
			if (!pr.scriptType.isEmpty()) p.pkgScriptType = pr.scriptType;
			if (!pr.depends.isEmpty()) p.pkgDepends = pr.depends;
			if (pr.compileFormat == "xml" || pr.compileFormat == "pck") p.compileFormat = pr.compileFormat;
		}
		{
			// existing src/ and lib/ folders are used as they are (a project file that went missing can be created again in the old folder);
			// a folder without any .xs files is a fresh start and gets both
			const QString dir = QFileInfo(path).absolutePath();
			QDirIterator it(dir, QStringList() << "*.xs", QDir::Files, QDirIterator::Subdirectories);
			if (!it.hasNext())
			{
				QDir().mkpath(dir + "/src");
				QDir().mkpath(dir + "/lib");
			}
			QDir().mkpath(dir + "/Readme");   // the project's readmes: listed under "Readme" in the script list and packaged as PluginManager/Readme
			if (QFileInfo(dir + "/src").isDir()) p.scriptDirs = QStringList() << "src";
			if (QFileInfo(dir + "/lib").isDir()) p.libraryDirs = QStringList() << "lib";
			p.missionDirs = QStringList() << "director";
			p.includeDirs = QStringList() << "$(APPDIR)/include";   // the include files that come with Studio
		}
		QString err;
		if (!p.save(&err)) { QMessageBox::warning(&dlg, tr("New project"), tr("Could not create the project:\n%1").arg(err)); continue; }
		QSettings().setValue("project/lastFolder", folder->text().trimmed());
		QSettings().setValue("project/lastAuthor", author->text().trimmed());
		openProjectFile(path);
		return;
	}
}

void MainWindow::closeProject()
{
	if (!_hasProject) return;
	if (_compiling || _build->isBuilding())
	{
		QMessageBox::information(this, tr("XScript Studio"), tr("Wait for the running compile or build to finish before closing the project."));
		return;
	}
	if (!maybeSaveProject()) return;
	_hasProject = false;
	_dirty = false;
	_project = Project();
	_results.clear();
	_libInfo.clear();
	_compLog->clear();
	_compProblems->setRowCount(0);
	_filtErrors->setText(tr("Errors (0)")); _filtWarnings->setText(tr("Warnings (0)"));
	_compTabs->setTabText(1, tr("Errors && warnings"));
	_compTabs->setCurrentIndex(0);
	_compDock->hide();
	QSettings().remove("project/last");   // the next start does not reopen it
	_textsPage->setProjectAvailable(false);
	syncProjectTheme();
	for (QAction* a : _projectActions) a->setEnabled(false);
	_stack->setCurrentIndex(0);
	updateTitle();
}

void MainWindow::importProjectFromScript()
{
	if (!maybeSaveProject()) return;
	QDialog dlg(this);
	dlg.setWindowTitle(tr("Import from Packager Script"));
	auto* form = new QFormLayout(&dlg);
	QSettings st;
	auto* script = new QLineEdit;
	auto* folder = new QLineEdit(st.value("project/lastFolder").toString());
	auto* data = new QLineEdit(st.value("decompile/data").toString());
	auto* ns = new QCheckBox(tr("Use namespaces in the decompiled scripts"));
	ns->setChecked(st.value("decompile/namespace", false).toBool());
	auto row = [&](QLineEdit* e, const QString& title, const std::function<QString()>& pick) {
		auto* b = new QPushButton(tr("Browse..."));
		auto* l = new QHBoxLayout; l->addWidget(e, 1); l->addWidget(b);
		connect(b, &QPushButton::clicked, &dlg, [e, pick] { const QString f = pick(); if (!f.isEmpty()) e->setText(QDir::toNativeSeparators(f)); });
		form->addRow(title, l);
	};
	row(script, tr("Packager script"), [&] { return QFileDialog::getOpenFileName(&dlg, tr("Packager script"), script->text().isEmpty() ? st.value("import/lastScript").toString() : script->text(), tr("Packager scripts (*.sps *.txt);;All files (*)")); });
	row(folder, tr("Project folder"), [&] { return QFileDialog::getExistingDirectory(&dlg, tr("Project folder"), folder->text()); });
	// the data file: one of the game profiles (config.json) or Custom Datafile, like the New project dialog
	const QList<packager::Profile> profiles = packager::loadProfiles();
	auto* profile = new QComboBox;
	for (const packager::Profile& pr : profiles) profile->addItem(pr.name);
	profile->addItem(tr("Custom Datafile"));
	form->addRow(tr("Game profile"), profile);
	row(data, tr("Data file"), [&] { return QFileDialog::getOpenFileName(&dlg, tr("Game data file"), data->text(), tr("Data files (*.dat);;All files (*)")); });
	{
		const QString lastId = st.value("import/lastProfile").toString();
		int sel = profile->count() - 1;   // Custom Datafile unless the last profile is still there
		for (int i = 0; i < profiles.size(); ++i) if (profiles[i].id == lastId) sel = i;
		if (!st.contains("import/lastProfile") && data->text().isEmpty() && !profiles.isEmpty()) sel = 0;
		profile->setCurrentIndex(sel);
		auto syncData = [&, profile, data] {
			const bool custom = profile->currentIndex() >= profiles.size();
			data->setEnabled(custom);
			if (!custom) { const QString d = expandAppDir(packager::storedPath(profiles[profile->currentIndex()].data)); data->setText(QDir::toNativeSeparators(d)); }
		};
		syncData();
		connect(profile, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, syncData);
	}
	form->addRow(ns);
	// the language of the mod and its text file: the ids of the texts the packager script lists are scanned when the script is chosen
	auto* language = new QComboBox;
	{
		const int lastLang = st.value("project/lastLanguage", 44).toInt();
		bool have = false;
		for (const auto& l : packager::loadConfig().languages) { language->addItem(packager::languageIcon(l), l.name.isEmpty() ? QString::number(l.id) : QStringLiteral("%1 (%2)").arg(l.name).arg(l.id), l.id); if (l.id == lastLang) have = true; }
		if (!have) language->addItem(QString::number(lastLang), lastLang);
		language->setCurrentIndex(language->findData(lastLang));
	}
	form->addRow(tr("Default language"), language);
	auto* textId = new QComboBox;
	textId->setToolTip(tr("The text file the texts of the scripts (T() and #text) are written to. The list shows the text ids the packager script uses; a text of the package with this id and the default language is the starting file."));
	auto* textFmt = new QComboBox; textFmt->addItem(tr("Format of the package text"), QString()); textFmt->addItem(tr("XML (.xml)"), "xml"); textFmt->addItem(tr("Packed (.pck)"), "pck");
	auto* textRow = new QHBoxLayout; textRow->addWidget(textId, 1); textRow->addWidget(textFmt);
	form->addRow(tr("Text file"), textRow);
	auto rescan = [&, textId, language, script] {
		const int keep = textId->count() ? textId->currentData().toInt() : -2;
		textId->clear();
		textId->addItem(tr("(do not write texts)"), -1);
		for (const packager::TextId& t : packager::scanTextIds(script->text().trimmed()))
		{
			QStringList langs;
			for (int l : t.languages) langs << packager::languageLabel(l);
			textId->addItem(QStringLiteral("%1 - %2").arg(t.id, 4, 10, QChar('0')).arg(langs.join(", ")), t.id);
		}
		if (textId->count() == 1) { textId->addItem(tr("New text file (id 1)"), 1); }   // the script lists no texts: a new file
		const int at = textId->findData(keep);
		textId->setCurrentIndex(at >= 0 ? at : (textId->count() > 1 ? 1 : 0));
	};
	connect(script, &QLineEdit::textChanged, &dlg, rescan);
	rescan();
	auto* hint = new QLabel(tr("The package information is copied into the project, readmes go to Readme/, the other files to Extra/ (in their package folders) and the scripts are decompiled to src/ with the data file."));
	hint->setObjectName("muted"); hint->setWordWrap(true);
	form->addRow(hint);
	auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	form->addRow(bb);
	connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
	connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
	dlg.resize(620, dlg.sizeHint().height());
	while (dlg.exec() == QDialog::Accepted)
	{
		QStringList log, problems; QString err;
		QProgressDialog prog(tr("Importing..."), QString(), 0, 0, &dlg);
		prog.setWindowTitle(tr("Import from Packager Script"));
		prog.setWindowModality(Qt::WindowModal);
		prog.setMinimumDuration(0);
		prog.setMinimumWidth(420);
		prog.setValue(0);
		auto progress = [&prog](int idx, int total, const QString& what) {
			if (idx < 0) { prog.setRange(0, 0); prog.setLabelText(what); }   // busy while the data file loads
			else if (idx < total) { prog.setRange(0, total); prog.setValue(idx); prog.setLabelText(tr("Decompiling %1 of %2: %3").arg(idx + 1).arg(total).arg(what)); }
			else { prog.setRange(0, total); prog.setValue(total); }
			QCoreApplication::processEvents();
		};
		packager::ImportOptions opts;
		opts.language = language->currentData().toInt();
		opts.textOn = textId->currentData().toInt() >= 0;
		opts.textId = opts.textOn ? textId->currentData().toInt() : 1;
		opts.textFormat = textFmt->currentData().toString();
		QString dataPath = data->text().trimmed();
		if (profile->currentIndex() < profiles.size())   // a game profile: its data file
		{
			const QString d = expandAppDir(packager::storedPath(profiles[profile->currentIndex()].data));
			if (!profiles[profile->currentIndex()].data.isEmpty() && QFileInfo::exists(d)) dataPath = d;
		}
		const QString proj = packager::importProject(script->text().trimmed(), folder->text().trimmed(), dataPath, ns->isChecked(), &log, &err, progress, &problems, &opts);
		prog.reset();
		if (proj.isEmpty()) { QMessageBox::warning(&dlg, tr("Import from Packager Script"), err); continue; }
		st.setValue("project/lastFolder", folder->text().trimmed());
		st.setValue("import/lastScript", script->text().trimmed());
		st.setValue("decompile/data", data->text().trimmed());
		st.setValue("import/lastProfile", profile->currentIndex() < profiles.size() ? profiles[profile->currentIndex()].id : QString());
		st.setValue("project/lastLanguage", language->currentData().toInt());
		st.setValue("decompile/namespace", ns->isChecked());
		openProjectFile(proj);
		_compLog->appendPlainText(tr("--- Import from Packager Script ---"));
		_compLog->appendPlainText(log.join("\n"));
		_compDock->show();
		if (!problems.isEmpty() && QGuiApplication::platformName() != "offscreen")
		{
			QDialog pd(this);
			pd.setWindowTitle(tr("Import from Packager Script"));
			auto* pl = new QVBoxLayout(&pd);
			pl->addWidget(new QLabel(tr("The project was created, but %n problem(s) occurred during the import:", "", problems.size())));
			auto* te = new QPlainTextEdit(problems.join("\n\n"));
			te->setReadOnly(true);
			te->setLineWrapMode(QPlainTextEdit::WidgetWidth);
			pl->addWidget(te, 1);
			auto* pb = new QDialogButtonBox(QDialogButtonBox::Ok);
			connect(pb, &QDialogButtonBox::accepted, &pd, &QDialog::accept);
			pl->addWidget(pb);
			pd.resize(640, 360);
			pd.exec();
		}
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
	const bool dirs = list == _scriptDirs || list == _libDirs || list == _includeDirs || list == _missionDirs;
	const QIcon icon = style()->standardIcon(dirs ? QStyle::SP_DirIcon : QStyle::SP_FileIcon);   // folder lists get the folder icon, file lists the file icon
	for (const QString& s : stored)
	{
		auto* it = new QListWidgetItem(icon, QDir::toNativeSeparators(s));
		it->setData(Qt::UserRole, s);
		const QString a = _project.abs(s);
		it->setToolTip(QDir::toNativeSeparators(a) + (QFileInfo::exists(a) ? QString() : tr("  (missing)")));
		if (!QFileInfo::exists(a)) it->setForeground(QColor("#b3261e"));
		list->addItem(it);
	}
}

// creates a folder under "parentDir"; with none given (the Scripts / Libraries node) in the project folder, added to the script / library folders
void MainWindow::addExistingFiles(const QString& dir, QStringList files)
{
	if (!_hasProject) return;
	if (files.isEmpty()) files = QFileDialog::getOpenFileNames(this, tr("Add existing files to %1").arg(QDir::toNativeSeparators(dir)), _project.folder(), tr("Scripts (*.xs);;All files (*)"));
	if (files.isEmpty()) return;
	QDir().mkpath(dir);
	int copied = 0;
	bool overwriteAll = false, skipAll = false;
	QStringList errors;
	for (const QString& src : files)
	{
		const QFileInfo si(src);
		const QString dest = QDir(dir).filePath(si.fileName());
		const QFileInfo di(dest);
		if (di.exists() && QDir::cleanPath(di.canonicalFilePath()) == QDir::cleanPath(si.canonicalFilePath()))
		{
			errors << tr("%1 is already in this folder").arg(si.fileName());
			continue;
		}
		if (di.exists())
		{
			if (skipAll) continue;
			if (!overwriteAll)
			{
				const auto r = QMessageBox::question(this, tr("Add existing file"), tr("%1 already exists in this folder. Overwrite it?").arg(si.fileName()),
					QMessageBox::Yes | QMessageBox::YesToAll | QMessageBox::No | QMessageBox::NoToAll, QMessageBox::No);
				if (r == QMessageBox::NoToAll) { skipAll = true; continue; }
				if (r == QMessageBox::No || r == QMessageBox::NoButton) continue;
				if (r == QMessageBox::YesToAll) overwriteAll = true;
			}
			if (!QFile::remove(dest)) { errors << tr("Could not replace %1").arg(si.fileName()); continue; }
		}
		if (QFile::copy(src, dest)) ++copied;
		else errors << tr("Could not copy %1").arg(si.fileName());
	}
	refreshScripts();
	statusBar()->showMessage(tr("Added %n file(s) to %1", "", copied).arg(QDir::toNativeSeparators(dir)), 6000);
	if (!errors.isEmpty()) QMessageBox::warning(this, tr("Add existing file"), errors.join("\n"));
}

void MainWindow::newScriptFolder(const QString& parentDir, bool library)
{
	if (!_hasProject) return;
	// on the Scripts / Libraries node the folder goes in the project folder and becomes a script / library folder
	const bool top = parentDir.isEmpty();
	const QString base = top ? _project.folder() : parentDir;
	bool ok = false;
	const QString name = QInputDialog::getText(this, tr("New folder"), tr("Folder name (created in %1):").arg(QDir::toNativeSeparators(QDir(_project.folder()).relativeFilePath(base).replace("./", ""))), QLineEdit::Normal, QString(), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	if (name.contains(QRegularExpression("[\\\\/:*?\"<>|]")) || name == "." || name == "..") { QMessageBox::warning(this, tr("New folder"), tr("The name cannot contain / \\ : * ? \" < > |")); return; }
	const QString path = base + "/" + name;
	if (QFileInfo::exists(path)) { QMessageBox::warning(this, tr("New folder"), tr("%1 already exists.").arg(QDir::toNativeSeparators(path))); return; }
	if (!QDir().mkpath(path)) { QMessageBox::warning(this, tr("New folder"), tr("Could not create %1").arg(QDir::toNativeSeparators(path))); return; }
	if (top)
	{
		QStringList& store = library ? _project.libraryDirs : _project.scriptDirs;
		// a project without script folders scans the project folder: keep doing that next to the new folder
		if (!library && store.isEmpty()) store << QStringLiteral(".");
		store << _project.rel(path);
		fillList(library ? _libDirs : _scriptDirs, store);
		markDirty();
	}
	refreshScripts();
	statusBar()->showMessage(top ? tr("Created %1 and added it to the %2 folders").arg(QDir::toNativeSeparators(path), library ? tr("library") : tr("script")) : tr("Created %1").arg(QDir::toNativeSeparators(path)), 6000);
}

void MainWindow::deleteSelectedScripts()
{
	if (!_hasProject) return;
	const QStringList files = selectedScriptPaths();
	if (files.isEmpty()) return;
	QStringList names;
	for (int i = 0; i < files.size() && i < 12; ++i) names << QDir::toNativeSeparators(_project.rel(files[i]));
	if (files.size() > 12) names << tr("... and %1 more").arg(files.size() - 12);
	QMessageBox box(QMessageBox::Warning, tr("Delete script files"), tr("Delete %n script file(s)?", "", files.size()), QMessageBox::NoButton, this);
	box.setInformativeText(names.join('\n') + tr("\n\nThe files are moved to the recycle bin where the system has one. Compiled output is not removed."));
	QPushButton* yes = box.addButton(tr("Delete"), QMessageBox::DestructiveRole);
	box.addButton(QMessageBox::Cancel);
	box.setDefaultButton(QMessageBox::Cancel);
	box.exec();
	if (box.clickedButton() != yes) return;
	QStringList failed;
	bool changed = false;
	for (const QString& f : files)
	{
		if (!QFile::moveToTrash(f) && !QFile::remove(f)) { failed << QDir::toNativeSeparators(f); continue; }
		const QString r = _project.rel(f);
		changed |= _project.libraryFiles.removeAll(r) > 0;
		changed |= _project.includeFiles.removeAll(r) > 0;
		changed |= _project.scriptFormats.remove(r) > 0;
	}
	if (changed) { fillList(_libFiles, _project.libraryFiles); fillList(_includes, _project.includeFiles); markDirty(); }
	refreshScripts();
	if (!failed.isEmpty()) QMessageBox::warning(this, tr("Delete script files"), tr("Could not delete:\n%1").arg(failed.join('\n')));
	else statusBar()->showMessage(tr("Deleted %n script file(s)", "", files.size()), 6000);
}

void MainWindow::editScriptDetails()
{
	if (!_hasProject) return;
	const QStringList sel = selectedScriptPaths();
	if (sel.size() != 1) return;
	bool lib = false;
	for (const ScriptEntry& e : _project.scripts()) if (e.path == sel[0]) lib = e.library;
	newscript::Options o;
	o.dataFile = _project.dataFilePath();
	o.editLibrary = lib;
	o.outputFormat = _project.hasFormatOverride(sel[0]) ? _project.outputFormat(sel[0]) : QString();
	o.autoVersion = _project.autoVersionSetting(sel[0]);
	o.projectFormat = _project.compileFormat;
	o.projectAutoVersion = _project.autoVersion;
	newscript::Result r;
	if (!newscript::editFile(sel[0], o, &r, this)) return;
	bool changed = false;
	if (r.library != lib)
	{
		if (_project.setLibraryFile(sel[0], r.library)) { fillList(_libFiles, _project.libraryFiles); changed = true; }
		else QMessageBox::information(this, tr("Library files"), tr("%1 is a library because it is inside a library folder or is a global include; remove it from that list instead.").arg(QFileInfo(sel[0]).fileName()));
	}
	if (!r.library)
	{
		if (r.outputFormat != o.outputFormat) { _project.setScriptFormat(sel[0], r.outputFormat); changed = true; }
		if (r.autoVersion != o.autoVersion) { _project.setScriptAutoVersion(sel[0], r.autoVersion); changed = true; }
	}
	if (changed) markDirty();
	refreshScripts();
	statusBar()->showMessage(tr("Saved the details of %1").arg(QDir::toNativeSeparators(sel[0])), 6000);
}

void MainWindow::newScript()
{
	if (!_hasProject) return;
	newscript::Options o;
	o.dataFile = _project.dataFilePath();
	QSet<QString> seen;
	auto addFolder = [&](const QString& stored, bool lib) {
		const QString p = QDir::cleanPath(_project.abs(stored));
		if (p.isEmpty() || seen.contains(p)) return;
		seen.insert(p);
		const QString rel = QDir(_project.folder()).relativeFilePath(p);
		o.folders.append({ (rel.startsWith("..") ? QDir::toNativeSeparators(p) : (rel.isEmpty() ? QStringLiteral(".") : rel)) + (lib ? tr("  (libraries)") : tr("  (scripts)")), p, lib });
	};
	if (_project.scriptDirs.isEmpty()) addFolder(_project.folder(), false);
	for (const QString& d : _project.scriptDirs) addFolder(d, false);
	for (const QString& d : _project.libraryDirs) addFolder(d, true);
	if (!o.folders.isEmpty()) o.defaultFolder = o.folders.first().path;
	newscript::Result r;
	o.projectFormat = _project.compileFormat;
	o.projectAutoVersion = _project.autoVersion;
	if (!newscript::run(this, o, &r)) return;
	bool changed = false;
	if (r.library && _project.setLibraryFile(r.file, true)) { fillList(_libFiles, _project.libraryFiles); changed = true; }
	if (!r.library)
	{
		if (!r.outputFormat.isEmpty()) { _project.setScriptFormat(r.file, r.outputFormat); changed = true; }
		if (!r.autoVersion.isEmpty()) { _project.setScriptAutoVersion(r.file, r.autoVersion); changed = true; }
	}
	if (changed) markDirty();
	refreshScripts();
	statusBar()->showMessage(tr("Created %1").arg(QDir::toNativeSeparators(r.file)), 6000);
	if (r.openAfter) QDesktopServices::openUrl(QUrl::fromLocalFile(r.file));
}

void MainWindow::applyProject()
{
	syncProjectTheme();
	_loading = true;
	_stack->setCurrentIndex(1);
	_textsPage->setProjectLanguage(_project.primaryLanguage);
	_textsPage->setProjectAvailable(true);
	for (QAction* a : _projectActions) a->setEnabled(true);
	_name->setText(_project.name);
	_author->setText(_project.author);
	_version->setText(_project.version);
	_website->setText(_project.website);
	_desc->setPlainText(_project.description);
	_projFile->setText(QDir::toNativeSeparators(_project.file));
	_results.clear();
	loadLibInfo();
	_compLog->clear();
	_compProblems->setRowCount(0);
	_filtErrors->setText(tr("Errors (0)")); _filtWarnings->setText(tr("Warnings (0)"));
	_compTabs->setTabText(1, tr("Errors && warnings"));
	_compTabs->setCurrentIndex(0);
	_compDock->hide();
	_autoBuild->setChecked(_project.autoBuildData);
	_patchFile->setText(_project.patchFile); _patchedXml->setText(_project.patchedXml); _patchStatus->clear();
	_modeBuild->setChecked(_project.dataMode == Project::BuildFromXml);
	_modeFile->setChecked(_project.dataMode == Project::UseDataFile);
	_modeBuiltin->setChecked(_project.dataMode == Project::UseBuiltIn);
	{
		int sel = -1;
		for (int i = 0; i < _dataProfiles.size(); ++i)
			if ((!_project.dataProfile.isEmpty() && _dataProfiles[i].id == _project.dataProfile) || (_project.dataProfile.isEmpty() && packager::storedPath(_dataProfiles[i].data) == _project.dataFile)) { sel = i; break; }
		_builtinData->setCurrentIndex(sel);
	}
	_dataFile->setText(_project.dataFile);
	_compDir->setText(_project.compileDir);
	_compFormat->setCurrentIndex(_project.compileFormat == "pck" ? 1 : 0);
	_autoVersion->setChecked(_project.autoVersion);
	_defines->setText(_project.defines.join(' '));
	_sendDiag->setChecked(_project.vscodeDiagnostics);
	fillPackagerLists();
	_pkgDir->setText(_project.pkgDir); setGameBoxes(_project.pkgGame); _pkgForum->setText(_project.pkgForumLink);
	_pkgEmail->setText(_project.pkgEmail); _pkgWeb->setText(_project.pkgWebAddress); _pkgScriptType->setCurrentText(_project.pkgScriptType);
	{
		const int pl = _project.primaryLanguage;
		if (_primaryLang->findData(pl) < 0) _primaryLang->addItem(packager::languageIcon(pl), packager::languageLabel(pl), pl);
		_primaryLang->setCurrentIndex(_primaryLang->findData(pl));
	}
	{ QSignalBlocker sb(_spkBuild); _spkBuild->setChecked(_project.pkgBuildSpk); }
	_pkgPluginType->setCurrentText(_project.pkgPluginType); setDependsRows(_project.pkgDepends);
	{
		QSignalBlocker b5(_pkgSpkLines), b6(_pkgTypeSpk), b7(_pkgTypeZip), b8(_pkgExportZip), b9(_pkgTypeAppend), b10(_pkgAppendTo);
		_pkgAppendTo->setText(_project.pkgAppendTo);
		_pkgExportZip->setChecked(_project.pkgExportZip);
		_pkgTypeSpk->setChecked(_project.pkgType == "spk"); _pkgTypeZip->setChecked(_project.pkgType == "zip"); _pkgTypeAppend->setChecked(_project.pkgType == "append");
		updatePackageType();
		_pkgSpkLines->setPlainText(_project.pkgSpkLines.join('\n'));
	}
	refreshPackageFiles();
	_textOn->setChecked(_project.textExport);
	refreshTexts();
	_textFile->setText(_project.textFile);
	{
		QSignalBlocker b1(_textId), b2(_textLang), b3(_textFmt);
		_textId->setValue(1); _textLang->setValue(_project.primaryLanguage); _textFmt->setCurrentIndex(0);
	}
	readTextName(_project.textFile);
	_textLangName->setText(languageName(_textLang->value()));
	updateTextControls();
	setCompileStatus(QString());
	fillList(_scriptDirs, _project.scriptDirs);
	fillList(_libDirs, _project.libraryDirs);
	fillList(_missionDirs, _project.missionDirs);
	fillList(_libFiles, _project.libraryFiles);
	fillList(_includes, _project.includeFiles);
	fillList(_includeDirs, _project.includeDirs);
	for (int r = 0; r < compileWarnings().size(); ++r)
	{
		const QString n = compileWarnings()[r].name;
		// (a warning in both lists is ignored, as the compiler does)
		const int mode = _project.ignoreWarnings.contains(n, Qt::CaseInsensitive) ? 2 : _project.errorWarnings.contains(n, Qt::CaseInsensitive) ? 1 : 0;
		static_cast<QComboBox*>(_warnTable->cellWidget(r, 1))->setCurrentIndex(mode);
	}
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
	_build->setBaseDir(_project.folder());
	BuildSettings shown = _project.effectiveBuild();
	shown.gameXml = _project.build.gameXml; shown.output = _project.build.output; shown.gameDir = _project.build.gameDir;   // shown as stored (relative to the project folder)
	shown.scanDirs = _project.build.scanDirs;
	const bool was = _loading;
	_loading = true;   // filling the page can still emit profileChanged: that is not an edit
	_build->setSettings(shown);
	_build->setImplicit(_project.scanFolders(), _project.excludeFiles());
	_loading = was;
}

// the Build Data window was edited: store its (relative) settings in the project
void MainWindow::onBuildFormChanged()
{
	if (!_hasProject || _loading) return;
	BuildSettings s = _build->rawSettings();   // as typed: a relative path (e.g. "../..") stays relative to the project folder
	_project.build.gameXml = _project.rel(s.gameXml);
	_project.build.output = _project.rel(s.output);
	_project.build.gameDir = s.gameDir.trimmed().isEmpty() ? QString() : _project.relUp(s.gameDir);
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
	_project.autoBuildData = _autoBuild->isChecked();
	_project.patchFile = _patchFile->text().trimmed(); _project.patchedXml = _patchedXml->text().trimmed();
	_project.dataMode = _modeBuild->isChecked() ? Project::BuildFromXml : _modeBuiltin->isChecked() ? Project::UseBuiltIn : Project::UseDataFile;
	if (_project.dataMode == Project::UseBuiltIn)
	{
		const int bi = _builtinData->currentIndex();
		if (bi >= 0 && bi < _dataProfiles.size()) { _project.dataProfile = _dataProfiles[bi].id; _project.dataFile = packager::storedPath(_dataProfiles[bi].data); }
	}
	else _project.dataFile = _dataFile->text().trimmed();
	_project.compileFormat = _compFormat->currentData().toString();
	_project.autoVersion = _autoVersion->isChecked();
	_project.compileDir = _compDir->text().trimmed().isEmpty() ? QStringLiteral("compiled") : _compDir->text().trimmed();
	_project.defines = _defines->text().split(QRegularExpression("[\\s,;]+"), Qt::SkipEmptyParts);
	for (QString& d : _project.defines) if (d.startsWith("--define:")) d = d.mid(9);
	_project.vscodeDiagnostics = _sendDiag->isChecked();
	_project.textExport = _textOn->isChecked();
	_project.textFile = _textFile->text().trimmed();
	_project.pkgDir = _pkgDir->text().trimmed().isEmpty() ? QStringLiteral("package") : _pkgDir->text().trimmed();
	_project.pkgGame = gameFromBoxes(); _project.pkgForumLink = _pkgForum->text().trimmed(); _project.pkgEmail = _pkgEmail->text().trimmed();
	_project.pkgWebAddress = _pkgWeb->text().trimmed(); _project.pkgScriptType = _pkgScriptType->currentText().trimmed(); if (_primaryLang->currentIndex() >= 0) _project.primaryLanguage = _primaryLang->currentData().toInt(); _project.pkgPluginType = _pkgPluginType->currentText().trimmed();
	_project.pkgBuildSpk = _spkBuild->isChecked();
	_project.pkgDepends = dependsRows();
	_project.pkgType = _pkgTypeZip->isChecked() ? "zip" : _pkgTypeAppend->isChecked() ? "append" : "spk";
	_project.pkgAppendTo = _pkgAppendTo->text().trimmed();
	_project.pkgExportZip = _pkgExportZip->isChecked();
	_project.pkgSpkLines = _pkgSpkLines->toPlainText().split('\n', Qt::SkipEmptyParts);
	_project.pkgFiles.clear();
	for (int i = 0; i < _pkgFiles->rowCount(); ++i)
	{
		PackageFile f;
		f.source = _pkgFiles->item(i, 0) ? _pkgFiles->item(i, 0)->text().trimmed() : QString();
		f.dest = _pkgFiles->item(i, 1) ? _pkgFiles->item(i, 1)->text().trimmed() : QString();
		if (auto* cb = qobject_cast<QComboBox*>(_pkgFiles->cellWidget(i, 2))) f.target = cb->currentIndex();
		if (auto* tc = qobject_cast<QComboBox*>(_pkgFiles->cellWidget(i, 3))) f.spkType = tc->currentData().toString();
		if (!f.source.isEmpty()) _project.pkgFiles << f;
	}
	markDirty();
	updateDataStatus();
}

// the built-in data files: the game profiles of config.json that have a data file
void MainWindow::fillBuiltinData()
{
	const int cur = _builtinData->currentIndex();
	_dataProfiles.clear();
	_builtinData->blockSignals(true);
	_builtinData->clear();
	for (const packager::Profile& pr : packager::loadProfiles())
	{
		if (pr.data.isEmpty()) continue;
		const bool there = QFileInfo::exists(expandAppDir(packager::storedPath(pr.data)));
		_dataProfiles << pr;
		_builtinData->addItem(there ? pr.name : tr("%1 (file not found)").arg(pr.name));
	}
	_builtinData->setCurrentIndex(cur < _dataProfiles.size() ? cur : -1);
	_builtinData->blockSignals(false);
}

void MainWindow::updateDataStatus()
{
	if (!_hasProject) return;
	const bool build = _modeBuild->isChecked(), builtin = _modeBuiltin->isChecked();
	_dataFile->setEnabled(!build && !builtin);
	_btnBrowseData->setEnabled(!build && !builtin);
	_builtinData->setEnabled(builtin);
	if (builtin) _dataFile->setText(_project.dataFile);
	_btnOpenBuild->setEnabled(build);
	_btnBuildNow->setEnabled(build);
	_autoBuild->setEnabled(build);
	_btnPatchApply->setEnabled(build && _project.patchEnabled());
	_btnPatchEdit->setEnabled(_project.patchEnabled());
	const BuildSettings b = _project.effectiveBuild();
	QString sum = tr("Game XML: %1\nOutput: %2").arg(b.gameXml.isEmpty() ? tr("(not set)") : QDir::toNativeSeparators(b.gameXml), b.output.isEmpty() ? tr("(not set)") : QDir::toNativeSeparators(b.output));
	if (_project.patchEnabled()) sum += tr("\nPatched with %1 into %2").arg(QDir::toNativeSeparators(_project.patchPath()), QDir::toNativeSeparators(_project.patchedPath()));
	if (!b.gameDir.isEmpty()) sum += tr("\nGame directory: %1").arg(QDir::toNativeSeparators(b.gameDir));
	sum += tr("\nScans %n script folder(s), skipping %1 library file(s)", "", b.projectScanDirs.size()).arg(b.excludeFiles.size());
	_buildSummary->setText(sum);
	const QString f = _project.dataFilePath();
	QFileInfo fi(f);
	if (f.isEmpty()) _dataStatus->setText(tr("No data file set."));
	else if (!fi.exists()) _dataStatus->setText(tr("<span style='color:#b3261e'>%1 does not exist yet.</span>").arg(QDir::toNativeSeparators(f).toHtmlEscaped()));
	else
	{
		QString why;
		QString t = tr("<b>Data file:</b> %1<br>%2 KB, %3").arg(QDir::toNativeSeparators(f).toHtmlEscaped()).arg(fi.size() / 1024).arg(fi.lastModified().toString(Qt::TextDate));
		if (_project.dataStale(&why)) t += tr("<br><span style='color:#a15c00'>Out of date: %1%2</span>").arg(why, _project.autoBuildData ? tr(" - it will be rebuilt automatically when needed") : QString());
		_dataStatus->setText(t);
	}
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
static QString countText(int errors, int warnings)
{
	QStringList p;
	if (errors) p << (errors == 1 ? QObject::tr("1 error") : QObject::tr("%1 errors").arg(errors));
	if (warnings) p << (warnings == 1 ? QObject::tr("1 warning") : QObject::tr("%1 warnings").arg(warnings));
	return p.join(", ");
}

// colour and status of one script row from its last compile result
void MainWindow::styleScriptItem(QTreeWidgetItem* it)
{
	const QString path = it->data(0, Qt::UserRole).toString();
	const auto r = _results.constFind(path);
	QBrush bg(Qt::NoBrush);
	QColor fg;
	QString status, tip;
	if (r != _results.constEnd())
	{
		const bool stale = QFileInfo(path).lastModified() > r->when;
		// colours come from the theme (Settings > Appearance)
		if (stale) { status = tr("Changed since compile"); fg = theme::color("rowStaleFg"); }
		else if (r->errors > 0) { status = countText(r->errors, r->warnings); bg = theme::color("rowErrBg"); fg = theme::color("rowErrFg"); }
		else if (r->warnings > 0) { status = countText(0, r->warnings); bg = theme::color("rowWarnBg"); fg = theme::color("rowWarnFg"); }
		else { status = tr("OK"); bg = theme::color("rowOkBg"); fg = theme::color("rowOkFg"); }
		if (!r->messages.isEmpty())
		{
			tip = "<b>" + QFileInfo(path).fileName().toHtmlEscaped() + "</b> - " + (stale ? tr("compiled earlier, changed since") : r->when.toString("HH:mm:ss"));
			int shown = 0;
			for (const auto& m : r->messages)
			{
				if (++shown > 12) { tip += "<br><i>" + tr("... and %1 more").arg(r->messages.size() - 12) + "</i>"; break; }
				const QStringList lines = m.text.split('\n');
				tip += QString("<br><span style='color:%1'><b>%2</b></span> %3").arg(m.error ? "#b3261e" : "#a15c00", m.error ? tr("Error") : tr("Warning"), lines.first().toHtmlEscaped());
				if (lines.size() > 1) tip += "<pre style='margin:0'>" + lines.mid(1).join('\n').toHtmlEscaped() + "</pre>";
			}
		}
		else if (!stale) tip = tr("<b>%1</b> compiled with no errors or warnings.").arg(QFileInfo(path).fileName().toHtmlEscaped());
		if (r->skipped && !stale) tip += (tip.isEmpty() ? QString() : QStringLiteral("<br>")) + tr("<i>Unchanged since its last compile - not compiled again.</i>");
	}
	else if (const auto li = _libInfo.constFind(path); li != _libInfo.constEnd())
	{
		const QFileInfo fi(path);
		const bool changed = fi.size() != li->size || fi.lastModified().toMSecsSinceEpoch() != li->mtime;
		if (changed) { status = tr("Library - changed"); fg = QColor("#a15c00"); tip = tr("This library changed since the last Compile all; the scripts that include it are compiled again next time."); }
		else if (li->usedBy > 0) { status = tr("Library - used by %n script(s)", "", li->usedBy); fg = QColor("#15803d"); tip = tr("Checked by the last Compile all: %n script(s) include this library.", "", li->usedBy); }
		else { status = tr("Library - not used"); fg = QColor("#6b7280"); tip = tr("No script included this library in the last Compile all."); }
	}
	const auto pend = _pending.constFind(path);
	const bool isPending = pend != _pending.constEnd();
	if (isPending)
	{
		const bool now = pend.value();
		status = now ? tr("Compiling...") : tr("Waiting...");
		fg = QColor(now ? "#1d4ed8" : "#6b7280");
		bg = now ? QBrush(theme::color("rowNowBg")) : QBrush(Qt::NoBrush);
		tip.clear();
	}
	for (int c = 0; c < 4; ++c)
	{
		it->setBackground(c, bg);
		it->setToolTip(c, tip);
	}
	it->setText(2, status);
	if (fg.isValid())
	{
		it->setForeground(2, fg);
		QFont f = it->font(2);
		f.setBold(!isPending || pend.value());
		f.setItalic(isPending && !pend.value());
		it->setFont(2, f);
	}
}

// folders and the Scripts group show the combined result of the compiled scripts below them
void MainWindow::updateFolderSummaries()
{
	struct Sum { int errors = 0, warnings = 0, ok = 0, files = 0; };
	std::function<Sum(QTreeWidgetItem*)> walk = [&](QTreeWidgetItem* it) -> Sum {
		Sum s;
		const QString p = it->data(0, Qt::UserRole).toString();
		if (!p.isEmpty())
		{
			if (!it->data(0, Qt::UserRole + 1).toBool())
			{
				s.files = 1;
				const auto r = _results.constFind(p);
				if (r != _results.constEnd() && !(QFileInfo(p).lastModified() > r->when)) { s.errors = r->errors; s.warnings = r->warnings; s.ok = (r->errors == 0 && r->warnings == 0) ? 1 : 0; }
			}
			return s;
		}
		for (int i = 0; i < it->childCount(); ++i)
		{
			const Sum c = walk(it->child(i));
			s.errors += c.errors; s.warnings += c.warnings; s.ok += c.ok; s.files += c.files;
		}
		QString text; QColor col;
		if (s.errors) { text = countText(s.errors, s.warnings); col = QColor("#b3261e"); }
		else if (s.warnings) { text = countText(0, s.warnings); col = QColor("#a15c00"); }
		else if (s.files > 0 && s.ok == s.files) { text = tr("OK"); col = QColor("#15803d"); }
		it->setText(2, text);
		if (col.isValid()) it->setForeground(2, col);
		return s;
	};
	for (int i = 0; i < _scripts->topLevelItemCount(); ++i) walk(_scripts->topLevelItem(i));
}

// ── Visual Studio Code ──────────────────────────────────────────────────────────────────────────
QString MainWindow::findVsCode()
{
	QSettings st;
	QString saved = st.value("editor/vscodePath").toString();
	if (!saved.isEmpty() && QFileInfo::exists(saved)) return saved;
	QStringList candidates;
#ifdef Q_OS_WIN
	const QString code = QStandardPaths::findExecutable("code");   // ...\Microsoft VS Code\bin\code.cmd
	if (!code.isEmpty()) candidates << QFileInfo(code).absoluteDir().absoluteFilePath("../Code.exe") << code;
	candidates << qEnvironmentVariable("LOCALAPPDATA") + "/Programs/Microsoft VS Code/Code.exe"
	           << qEnvironmentVariable("ProgramFiles") + "/Microsoft VS Code/Code.exe"
	           << qEnvironmentVariable("ProgramFiles(x86)") + "/Microsoft VS Code/Code.exe";
#else
	const QString code = QStandardPaths::findExecutable("code");
	if (!code.isEmpty()) candidates << code;
	candidates << "/usr/bin/code" << "/usr/local/bin/code" << "/snap/bin/code" << "/Applications/Visual Studio Code.app/Contents/Resources/app/bin/code";
#endif
	for (const QString& c : candidates)
		if (!c.isEmpty() && QFileInfo(c).isFile()) { const QString p = QDir::cleanPath(c); st.setValue("editor/vscodePath", p); return p; }
	return QString();
}

// the settings the XScript extension needs: the data file (IntelliSense and compiling), output folder, defines and global includes
bool MainWindow::writeVsCodeSettings(QString* error)
{
	const QString dir = _project.folder() + "/.vscode";
	const QString file = dir + "/settings.json";
	QJsonObject o;
	if (QFileInfo::exists(file))
	{
		QFile f(file);
		if (!f.open(QIODevice::ReadOnly)) { if (error) *error = f.errorString(); return false; }
		const QByteArray raw = f.readAll();
		if (!raw.trimmed().isEmpty())
		{
			QJsonParseError pe;
			const QJsonDocument d = QJsonDocument::fromJson(raw, &pe);
			if (!d.isObject())
			{
				if (error) *error = tr("%1 could not be read as plain JSON (comments are not supported), so it was left alone: %2").arg(QDir::toNativeSeparators(file), pe.errorString());
				return false;
			}
			o = d.object();
		}
	}
	const QString dat = _project.dataFilePath();
	if (!dat.isEmpty())
	{
		o["xscript.dataPath"] = QDir::toNativeSeparators(dat);
		o["xscript.compiler.dataFile"] = QDir::toNativeSeparators(dat);
	}
	o["xscript.compiler.outputDir"] = QDir::toNativeSeparators(_project.compileDirPath());
	if (QFileInfo::exists(_project.missionDir() + "/director.xsd"))
	{
		// the mission files are checked against the schema of the game (the "XML" extension of Red Hat): xml.fileAssociations
		QJsonArray assoc = o.value("xml.fileAssociations").toArray();
		QJsonArray kept;
		QStringList pats;
		for (const QString& r : _project.missionRoots())
		{
			const QString rp = QDir(_project.folder()).relativeFilePath(r);
			pats << ((rp.startsWith("..") || QDir::isAbsolutePath(rp) ? QDir::fromNativeSeparators(r) : rp) + "/**/*.xml");
		}
		pats << QStringLiteral("director/**/*.xml");
		for (const QJsonValue& v : assoc) if (!pats.contains(v.toObject().value("pattern").toString())) kept.append(v);
		for (const QString& pat : pats) { QJsonObject a; a["pattern"] = pat; a["systemId"] = QDir::fromNativeSeparators(_project.missionDir() + "/director.xsd"); kept.append(a); }
		o["xml.fileAssociations"] = kept;
	}
	QJsonArray defs, incs;
	for (const QString& d : _project.defines) defs.append(d);
	for (const QString& i : _project.includeFiles) incs.append(QDir::toNativeSeparators(_project.abs(i)));
	if (_project.textExport && !_project.textFilePath().isEmpty()) o["xscript.compiler.textFile"] = QDir::toNativeSeparators(_project.textFilePath());
	o["xscript.compiler.defines"] = defs;
	o["xscript.compiler.includes"] = incs;
	{
		// the include folders (then the library folders, as when Studio compiles), and the warning flags
		QJsonArray dirs, errs, igns;
		QStringList seen;
		for (const QStringList* l : { &_project.includeDirs, &_project.libraryDirs })
			for (const QString& d : *l)
			{
				const QString a = QDir::cleanPath(_project.abs(d));
				if (!QDir(a).exists() || seen.contains(a, Qt::CaseInsensitive)) continue;
				seen << a;
				dirs.append(QDir::toNativeSeparators(a));
			}
		for (const QString& w : _project.errorWarnings) errs.append(w);
		for (const QString& w : _project.ignoreWarnings) igns.append(w);
		o["xscript.compiler.includeDirs"] = dirs;
		o["xscript.compiler.errorWarnings"] = errs;
		o["xscript.compiler.ignoreWarnings"] = igns;
	}
	// the compiler: only filled in when it is not set yet and a command-line compiler sits next to Studio
	if (o.value("xscript.compiler.exePath").toString().isEmpty())
	{
#ifdef Q_OS_WIN
		const QString exe = QCoreApplication::applicationDirPath() + "/XScriptCompiler.exe";
#else
		const QString exe = QCoreApplication::applicationDirPath() + "/XScriptCompiler";
#endif
		if (QFileInfo::exists(exe)) o["xscript.compiler.exePath"] = QDir::toNativeSeparators(exe);
	}
	if (!QDir().mkpath(dir)) { if (error) *error = tr("Could not create %1").arg(QDir::toNativeSeparators(dir)); return false; }
	QSaveFile out(file);
	if (!out.open(QIODevice::WriteOnly)) { if (error) *error = out.errorString(); return false; }
	out.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
	if (!out.commit()) { if (error) *error = out.errorString(); return false; }
	return true;
}

// ── text file (--text) ──────────────────────────────────────────────────────────────────────────
void MainWindow::generateTextName()
{
	if (!_hasProject) return;
	const QString name = QString("%1-L%2.%3").arg(_textId->value(), 4, 10, QChar('0')).arg(_textLang->value(), 3, 10, QChar('0')).arg(_textFmt->currentData().toString());
	_textFile->setText("t/" + name);
	_textLangName->setText(languageName(_textLang->value()));
	if (!_textOn->isChecked()) { QSignalBlocker b(_textOn); _textOn->setChecked(true); updateTextControls(); }
	onSettingsEdited();
}

// a name like 0001-L044.xml sets the ID / language / format fields (without regenerating the name)
void MainWindow::readTextName(const QString& file)
{
	static const QRegularExpression re("^(\\d+)-L(\\d+)\\.(xml|pck)$", QRegularExpression::CaseInsensitiveOption);
	const auto m = re.match(QFileInfo(file.trimmed()).fileName());
	if (!m.hasMatch()) return;
	QSignalBlocker b1(_textId), b2(_textLang), b3(_textFmt);
	_textId->setValue(m.captured(1).toInt());
	_textLang->setValue(m.captured(2).toInt());
	_textFmt->setCurrentIndex(m.captured(3).toLower() == "pck" ? 1 : 0);
	_textLangName->setText(languageName(_textLang->value()));
}

void MainWindow::updateTextControls()
{
	const bool on = _textOn->isChecked();
	for (QWidget* w : QList<QWidget*>{ _textFile, _btnTextBrowse, _textId, _textLang, _textFmt }) w->setEnabled(on);
}

// pick an existing text file; it is copied into the project folder (t/) and used from there
void MainWindow::browseTextFile()
{
	if (!_hasProject) return;
	const QString start = QFileInfo(_project.textFilePath()).absolutePath();
	const QString src = QFileDialog::getOpenFileName(this, tr("Game text file"), QFileInfo::exists(start) ? start : _project.folder(),
		tr("Game text files (*.xml *.pck);;All files (*)"));
	if (src.isEmpty()) return;
	QString use = src;
	const QString dir = _project.folder() + "/t";
	const QString dest = dir + "/" + QFileInfo(src).fileName();
	if (QDir::cleanPath(src) != QDir::cleanPath(dest) && !QDir::cleanPath(src).startsWith(QDir::cleanPath(_project.folder()) + "/"))
	{
		if (!QDir().mkpath(dir)) { QMessageBox::warning(this, tr("Text file"), tr("Could not create %1").arg(QDir::toNativeSeparators(dir))); return; }
		if (QFileInfo::exists(dest))
		{
			const auto r = QMessageBox::question(this, tr("Text file"), tr("%1 already exists in the project. Replace it with the selected file?\n(No: keep it and use it as it is.)").arg(QDir::toNativeSeparators(dest)),
				QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel, QMessageBox::No);
			if (r == QMessageBox::Cancel) return;
			if (r == QMessageBox::Yes) { QFile::remove(dest); if (!QFile::copy(src, dest)) { QMessageBox::warning(this, tr("Text file"), tr("Could not copy the file.")); return; } }
		}
		else if (!QFile::copy(src, dest)) { QMessageBox::warning(this, tr("Text file"), tr("Could not copy the file to %1").arg(QDir::toNativeSeparators(dest))); return; }
		QFile::setPermissions(dest, QFile::permissions(dest) | QFile::WriteOwner);   // copies of read-only game files must be writable
		use = dest;
		statusBar()->showMessage(tr("Copied %1 into the project").arg(QFileInfo(src).fileName()), 6000);
	}
	_textFile->setText(_project.rel(use));
	readTextName(use);
	if (!_textOn->isChecked()) { QSignalBlocker b(_textOn); _textOn->setChecked(true); updateTextControls(); }
	onSettingsEdited();
}

// .vscode/xscript-diagnostics.json: the XScript extension (2.3.0+) shows these as squiggles and in the Problems panel.
// Results of the scripts compiled now replace their earlier entries; entries of other scripts are kept.
void MainWindow::writeVsCodeDiagnostics(const QStringList& compiled)
{
	if (!_hasProject || !_project.vscodeDiagnostics || compiled.isEmpty()) return;
	const QString dir = _project.folder() + "/.vscode";
	const QString file = dir + "/xscript-diagnostics.json";
	auto norm = [](const QString& p) { return QDir::cleanPath(p); };
	QSet<QString> now;
	for (const QString& p : compiled) now.insert(norm(p));

	QJsonArray out;
	QSet<QString> seen;
	auto add = [&](const QJsonObject& o) {
		const QString key = o.value("file").toString() + "|" + QString::number(o.value("line").toInt()) + "|" + QString::number(o.value("column").toInt()) + "|" + o.value("message").toString();
		if (seen.contains(key)) return;   // the same library error reached through several scripts
		seen.insert(key);
		out.append(o);
	};
	QFile old(file);
	if (old.open(QIODevice::ReadOnly))
	{
		const QJsonDocument d = QJsonDocument::fromJson(old.readAll());
		for (const QJsonValue& v : d.object().value("diagnostics").toArray())
			if (!now.contains(norm(v.toObject().value("origin").toString()))) add(v.toObject());
		old.close();
	}
	for (const QString& p : compiled)
	{
		const auto r = _results.constFind(p);
		if (r == _results.constEnd()) continue;
		for (const Diag& m : r->messages)
		{
			QJsonObject o;
			o["origin"] = norm(p);
			// errors found inside an included library carry that file; the rest belong to the compiled script
			QString f = m.file.isEmpty() ? p : m.file;
			if (QFileInfo(f).isRelative()) f = QDir(_project.folder()).absoluteFilePath(f);
			o["file"] = norm(f);
			o["severity"] = m.error ? "error" : "warning";
			o["line"] = m.line > 0 ? m.line : 1;
			o["column"] = m.column > 0 ? m.column : 1;
			o["code"] = m.code;
			o["message"] = m.message.isEmpty() ? m.text.section('\n', 0, 0) : m.message;
			add(o);
		}
	}
	QJsonObject root;
	root["version"] = 1;
	root["generator"] = "XScript Studio";
	root["generated"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
	root["diagnostics"] = out;
	if (!QDir().mkpath(dir)) return;
	QSaveFile f(file);
	if (!f.open(QIODevice::WriteOnly)) return;
	f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	f.commit();
}

bool MainWindow::editInVsCode(const QStringList& files, const QString& gotoFile, int line, int column)
{
	if (!_hasProject) return false;
	if (!_autoBuilding && (_build->isBuilding() || (_project.autoBuildData && _project.dataStale())))
	{
		ensureData([this, files, gotoFile, line, column](bool ok) { if (ok) editInVsCode(files, gotoFile, line, column); });
		return true;
	}
	QString exe = findVsCode();
	if (exe.isEmpty())
	{
		const QString f = QFileDialog::getOpenFileName(this, tr("Where is Visual Studio Code? (Code.exe, or the code command)"), QString(),
#ifdef Q_OS_WIN
			tr("Visual Studio Code (Code.exe code.cmd);;All files (*)"));
#else
			tr("All files (*)"));
#endif
		if (f.isEmpty()) return false;
		exe = f;
		QSettings().setValue("editor/vscodePath", exe);
	}
	QString err;
	if (!writeVsCodeSettings(&err))
		QMessageBox::warning(this, tr("Visual Studio Code"), tr("The project settings could not be written for the XScript extension:\n%1\n\nVS Code is opened anyway.").arg(err));
	QStringList args;
	args << _project.folder();
	for (const QString& f : files) args << f;
	if (!gotoFile.isEmpty())
		args << QStringLiteral("--goto") << (line > 0 ? QStringLiteral("%1:%2:%3").arg(QDir::toNativeSeparators(gotoFile)).arg(line).arg(qMax(column, 1)) : QDir::toNativeSeparators(gotoFile));
	if (!QProcess::startDetached(exe, args, _project.folder()))
	{
		QMessageBox::warning(this, tr("Visual Studio Code"), tr("Could not start %1").arg(QDir::toNativeSeparators(exe)));
		QSettings().remove("editor/vscodePath");
		return false;
	}
	statusBar()->showMessage(files.isEmpty() && gotoFile.isEmpty() ? tr("Opened the project in Visual Studio Code") : tr("Opened %n file(s) in Visual Studio Code", "", files.size() + (gotoFile.isEmpty() ? 0 : 1)), 6000);
	return true;
}

void MainWindow::refreshScripts()
{
	if (!_hasProject) return;
	_entries = _project.scripts();
	const QStringList terms = _filter->text().toLower().split(' ', Qt::SkipEmptyParts);
	_scripts->setUpdatesEnabled(false);
	_scripts->clear();
	_itemByPath.clear();
	QHash<QString, QTreeWidgetItem*> folders;
	QTreeWidgetItem* scriptRoot = nullptr;
	QTreeWidgetItem* libRoot = nullptr;
	const QIcon dirIcon = style()->standardIcon(QStyle::SP_DirIcon);
	const QIcon fileIcon = style()->standardIcon(QStyle::SP_FileIcon);
	int libs = 0, scripts = 0;
	// the group node ("Scripts" / "Libraries") and the folder nodes below it; each folder node knows its directory (UserRole + 2)
	auto rootFor = [&](bool lib) {
		QTreeWidgetItem*& root = lib ? libRoot : scriptRoot;
		if (!root)
		{
			root = new QTreeWidgetItem;
			root->setText(0, lib ? tr("Libraries") : tr("Scripts"));
			root->setIcon(0, dirIcon);
			root->setData(0, Qt::UserRole + 3, lib ? "L" : "S");
			QFont rf = root->font(0); rf.setBold(true); root->setFont(0, rf);
			if (lib) _scripts->addTopLevelItem(root); else _scripts->insertTopLevelItem(0, root);
		}
		return root;
	};
	auto folderFor = [&](bool lib, const QStringList& parts, int n) {
		QTreeWidgetItem* parent = rootFor(lib);
		QString key = lib ? "L:" : "S:";
		QString dir = _project.folder();
		for (int i = 0; i < n; ++i)
		{
			key += parts[i] + '/';
			dir += '/' + parts[i];
			QTreeWidgetItem*& f = folders[key];
			if (!f)
			{
				f = new QTreeWidgetItem(parent);
				f->setText(0, parts[i]);
				f->setIcon(0, dirIcon);
				f->setData(0, Qt::UserRole + 2, QDir::cleanPath(dir));
			}
			parent = f;
		}
		return parent;
	};
	for (const ScriptEntry& e : _entries)
	{
		(e.library ? libs : scripts)++;
		if (e.library && !_showLibs->isChecked()) continue;
		const QString hay = (e.relPath + ' ' + e.description).toLower();
		bool ok = true;
		for (const QString& t : terms) if (!hay.contains(t)) ok = false;
		if (!ok) continue;
		const QStringList parts = QDir::fromNativeSeparators(e.relPath).split('/', Qt::SkipEmptyParts);
		QTreeWidgetItem* parent = folderFor(e.library, parts, parts.size() - 1);
		auto* it = new QTreeWidgetItem(parent);
		it->setText(0, parts.isEmpty() ? e.relPath : parts.last());
		it->setIcon(0, fileIcon);
		it->setText(1, e.library ? (e.globalInclude ? tr("Global include") : e.viaFolder ? tr("Library (folder)") : tr("Library")) : tr("Script"));
		it->setText(4, e.description);
		if (!e.library) it->setText(3, QString(_project.outputFormat(e.path)) + (_project.hasFormatOverride(e.path) ? QStringLiteral(" *") : QString()));
		it->setData(0, Qt::UserRole, e.path);
		it->setData(0, Qt::UserRole + 1, e.library);
		if (e.library)
			for (int c = 0; c < 4; ++c) { it->setForeground(c, QColor("#6b7280")); QFont f = it->font(c); f.setItalic(true); it->setFont(c, f); }
		else
		{
			_itemByPath.insert(e.path, it);
			styleScriptItem(it);
		}
	}
	// folders without any script yet (a new folder, or a fresh src/ and lib/) are listed too
	if (terms.isEmpty())
	{
		auto addDirs = [&](const QString& root, bool lib, bool fallback) {
			if (!QFileInfo(root).isDir() || (lib && !_showLibs->isChecked())) return;
			rootFor(lib);
			QStringList skip = { QDir::cleanPath(_project.abs(_project.compileDir)), QDir::cleanPath(_project.abs(_project.pkgDir)), QDir::cleanPath(_project.readmeDir()) };
			if (!lib) for (const QString& l : _project.libraryDirs) skip << QDir::cleanPath(_project.abs(l));   // library folders are in the Libraries group
			QDirIterator it(root, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
			QStringList dirs; dirs << root;
			while (it.hasNext()) dirs << QDir::cleanPath(it.next());
			for (const QString& d : dirs)
			{
				bool skipIt = false;
				for (const QString& k : skip) if (d == k || d.startsWith(k + "/")) skipIt = true;
				if (skipIt) continue;
				if (fallback && d != root)
				{
					const QString rel = QDir(root).relativeFilePath(d);
					if (rel.startsWith('.') || rel.contains("/.") || rel == "data" || rel == "t") continue;
				}
				if (QDirIterator(d, { "*.xs" }, QDir::Files, QDirIterator::Subdirectories).hasNext()) continue;   // folders with scripts are listed through them
				const QString rel = QDir(_project.folder()).relativeFilePath(d);
				if (rel == ".") continue;
				const QStringList parts = QDir::fromNativeSeparators(rel).split('/', Qt::SkipEmptyParts);
				folderFor(lib, parts, parts.size());
			}
		};
		if (_project.scriptDirs.isEmpty()) addDirs(_project.folder(), false, true);
		for (const QString& d : _project.scriptDirs) addDirs(QDir::cleanPath(_project.abs(d)), false, false);
		for (const QString& d : _project.libraryDirs) addDirs(QDir::cleanPath(_project.abs(d)), true, false);
	}
	// the "Readme" group: everything in <project>/Readme (packaged as PluginManager/Readme)
	if (terms.isEmpty() || true)
	{
		auto* rroot = new QTreeWidgetItem;
		rroot->setText(0, tr("Readme"));
		rroot->setIcon(0, dirIcon);
		rroot->setToolTip(0, tr("%1 - packaged as PluginManager/Readme").arg(QDir::toNativeSeparators(_project.readmeDir())));
		rroot->setData(0, Qt::UserRole + 3, "R");
		rroot->setData(0, Qt::UserRole + 2, _project.readmeDir());
		QFont rf = rroot->font(0); rf.setBold(true); rroot->setFont(0, rf);
		_scripts->addTopLevelItem(rroot);
		std::function<void(QTreeWidgetItem*, const QString&)> fill = [&](QTreeWidgetItem* parent, const QString& dir) {
			const QFileInfoList list = QDir(dir).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::DirsFirst | QDir::IgnoreCase | QDir::Name);
			for (const QFileInfo& fi : list)
			{
				if (fi.isDir())
				{
					auto* d = new QTreeWidgetItem(parent);
					d->setText(0, fi.fileName()); d->setIcon(0, dirIcon);
					d->setData(0, Qt::UserRole + 4, true);
					d->setData(0, Qt::UserRole + 2, fi.absoluteFilePath());
					fill(d, fi.absoluteFilePath());
				}
				else
				{
					const QString hay = (fi.fileName()).toLower();
					bool ok = true;
					for (const QString& t : terms) if (!hay.contains(t)) ok = false;
					if (!ok) continue;
					auto* f = new QTreeWidgetItem(parent);
					f->setText(0, fi.fileName()); f->setIcon(0, fileIcon); f->setText(1, tr("Readme"));
					f->setData(0, Qt::UserRole + 4, true);
					f->setData(0, Qt::UserRole + 5, fi.absoluteFilePath());
				}
			}
		};
		fill(rroot, _project.readmeDir());
	}
	// the "Text files" group: the game text files of the project (.xml or packed .pck), shown in the Game Texts page
	{
		auto* troot = new QTreeWidgetItem;
		troot->setText(0, tr("Text files"));
		troot->setIcon(0, dirIcon);
		troot->setToolTip(0, tr("The game text files of the project (t folder, .xml or .pck). Double-click one to view and search its texts."));
		troot->setData(0, Qt::UserRole + 3, "T");
		troot->setData(0, Qt::UserRole + 4, true);
		QFont tf = troot->font(0); tf.setBold(true); troot->setFont(0, tf);
		_scripts->addTopLevelItem(troot);
		// split by language: the number in the name (0001-L044.xml); the primary language first, then by number, files without one last
		static const QRegularExpression langRe("-L(\\d+)\\.(?:xml|pck)$", QRegularExpression::CaseInsensitiveOption);
		QMap<int, QTreeWidgetItem*> langGroups;
		auto groupFor = [&](int lang) -> QTreeWidgetItem* {
			auto it = langGroups.find(lang);
			if (it != langGroups.end()) return it.value();
			auto* g = new QTreeWidgetItem;
			g->setText(0, lang < 0 ? tr("Other") : packager::languageLabel(lang) + (lang == _project.primaryLanguage ? tr(" - primary") : QString()));
			g->setIcon(0, lang < 0 ? dirIcon : (packager::languageIcon(lang).isNull() ? dirIcon : packager::languageIcon(lang)));
			g->setData(0, Qt::UserRole + 4, true);
			g->setData(0, Qt::UserRole + 3, "T");   // the menu of the group: view all / show folder
			if (lang == _project.primaryLanguage) { QFont gf = g->font(0); gf.setBold(true); g->setFont(0, gf); }
			langGroups.insert(lang, g);
			return g;
		};
		QMap<int, QList<QTreeWidgetItem*>> byLang;
		for (const QString& file : projectTextFiles())
		{
			const QFileInfo fi(file);
			const QString hay = fi.fileName().toLower();
			bool ok = true;
			for (const QString& t : terms) if (!hay.contains(t)) ok = false;
			if (!ok) continue;
			const auto lm = langRe.match(fi.fileName());
			const int lang = lm.hasMatch() ? lm.captured(1).toInt() : -1;
			auto* f = new QTreeWidgetItem;
			byLang[lang] << f;
			f->setText(0, fi.fileName()); f->setIcon(0, fileIcon);
			const bool compiledOne = _project.textExport && QDir::cleanPath(_project.textFilePath()).compare(QDir::cleanPath(file), Qt::CaseInsensitive) == 0;
			f->setText(1, _project.textOutputFormat(file) == "pck" ? tr("Text file (packed)") : tr("Text file"));
			if (compiledOne)   // the text file of the Compile tab: the compiler writes the texts of the scripts into it
			{
				f->setText(2, tr("Automated"));
				f->setToolTip(2, tr("The text file of the Compile tab: the texts of the scripts (T() and #text) are written to it when the scripts are compiled. Its format is set there."));
			}
			f->setText(3, QString(_project.textOutputFormat(file)) + (_project.hasTextFormatOverride(file) ? QStringLiteral(" *") : QString()));   // like the scripts: xml / pck, * = set by hand
			f->setToolTip(0, QDir::toNativeSeparators(file));
			f->setData(0, Qt::UserRole + 4, true);
			f->setData(0, Qt::UserRole + 6, file);
		}
		QList<int> order = byLang.keys();
		std::sort(order.begin(), order.end(), [&](int a, int b) {
			const int pa = a == _project.primaryLanguage ? 0 : a < 0 ? 2 : 1, pb = b == _project.primaryLanguage ? 0 : b < 0 ? 2 : 1;
			return pa != pb ? pa < pb : a < b;
		});
		for (int lang : order)
		{
			QTreeWidgetItem* g = groupFor(lang);
			troot->addChild(g);
			for (QTreeWidgetItem* f : byLang[lang]) g->addChild(f);
		}
	}
	// the "Mission files" group: the Mission Director files of the project (director folder; .xml, or packed .pck), edited in Visual Studio Code
	{
		auto* mroot = new QTreeWidgetItem;
		mroot->setText(0, tr("Mission files"));
		mroot->setIcon(0, dirIcon);
		mroot->setToolTip(0, tr("The Mission Director files of the project (director folder). Double-click one to edit it in Visual Studio Code; right-click for the output format (.xml or packed .pck) and the schema."));
		mroot->setData(0, Qt::UserRole + 3, "M");
		mroot->setData(0, Qt::UserRole + 4, true);
		QFont mf = mroot->font(0); mf.setBold(true); mroot->setFont(0, mf);
		_scripts->addTopLevelItem(mroot);
		for (const QString& file : _project.missionFiles())
		{
			const QString mr = _project.missionRootOf(file);
			const QString name = mr.isEmpty() ? QFileInfo(file).fileName() : file.mid(mr.size() + 1);
			bool ok = true;
			for (const QString& t : terms) if (!name.toLower().contains(t)) ok = false;
			if (!ok) continue;
			auto* f = new QTreeWidgetItem(mroot);
			f->setText(0, name); f->setIcon(0, fileIcon);
			f->setText(1, tr("Mission file"));
			f->setToolTip(0, QDir::toNativeSeparators(file));
			f->setText(3, QString(_project.missionOutputFormat(file)) + (_project.hasMissionFormatOverride(file) ? QStringLiteral(" *") : QString()));
			f->setData(0, Qt::UserRole + 4, true);
			f->setData(0, Qt::UserRole + 7, file);
		}
	}
	updateFolderSummaries();
	_scripts->expandAll();
	_scripts->setUpdatesEnabled(true);
	_textsPage->setProjectLanguage(_project.primaryLanguage);
	_textsPage->projectChanged();   // the Game Texts page reads the project's text files again when they changed
	_count->setText(tr("%1 script(s), %2 library file(s)").arg(scripts).arg(libs));
	_build->setImplicit(_project.scanFolders(), _project.excludeFiles());
	updateDataStatus();
}

void MainWindow::addToList(QListWidget* list, const QString& absPath)
{
	if (!_hasProject) return;
	QStringList* store = list == _scriptDirs ? &_project.scriptDirs : list == _libDirs ? &_project.libraryDirs : list == _missionDirs ? &_project.missionDirs : list == _includes ? &_project.includeFiles : list == _includeDirs ? &_project.includeDirs : &_project.libraryFiles;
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

// files selected in the tree; a selected folder stands for every file below it
QStringList MainWindow::selectedScriptPaths() const
{
	QStringList out;
	std::function<void(QTreeWidgetItem*)> add = [&](QTreeWidgetItem* it) {
		const QString p = it->data(0, Qt::UserRole).toString();
		if (!p.isEmpty()) { if (!out.contains(p)) out << p; }
		for (int i = 0; i < it->childCount(); ++i) add(it->child(i));
	};
	for (QTreeWidgetItem* it : _scripts->selectedItems()) add(it);
	return out;
}

void MainWindow::setMarks(bool library)
{
	QStringList skipped;
	for (const QString& p : selectedScriptPaths())
		if (!_project.setLibraryFile(p, library)) skipped << QFileInfo(p).fileName();
	fillList(_libFiles, _project.libraryFiles);
	markDirty();
	refreshScripts();
	if (!skipped.isEmpty()) QMessageBox::information(this, tr("Library files"), tr("These are libraries because they are inside a library folder or are global includes; remove them from that list instead:\n%1").arg(skipped.join("\n")));
}

void MainWindow::showScriptMenu(const QPoint& pos)
{
	QTreeWidgetItem* hit = _scripts->itemAt(pos);
	if (hit && (hit->data(0, Qt::UserRole + 3).toString() == "M" || hit->data(0, Qt::UserRole + 7).isValid()))
	{
		missionFilesMenu(hit, pos);
		return;
	}
	if (hit && (hit->data(0, Qt::UserRole + 3).toString() == "T" || hit->data(0, Qt::UserRole + 6).isValid()))
	{
		textFilesMenu(hit, pos);
		return;
	}
	if (hit && (hit->data(0, Qt::UserRole + 3).toString() == "R" || hit->data(0, Qt::UserRole + 4).toBool()))
	{
		readmeMenu(hit, pos);
		return;
	}
	if (hit && !hit->parent() && hit->data(0, Qt::UserRole + 3).isValid())
	{
		// the "Scripts" / "Libraries" nodes: a new folder, and compiling everything for the scripts
		const bool lib = hit->data(0, Qt::UserRole + 3).toString() == "L";
		QMenu gm(this);
		gm.addAction(tr("New folder..."), this, [this, lib] { newScriptFolder(QString(), lib); });
		if (!lib)
		{
			QAction* all = gm.addAction(tr("Compile all (changed scripts)"), this, [this] { compileProject(); });
			all->setEnabled(!_compiling);
			QAction* reb = gm.addAction(tr("Rebuild all"), this, [this] { compileProject(QStringList(), true); });
			reb->setEnabled(!_compiling);
		}
		gm.exec(_scripts->viewport()->mapToGlobal(pos));
		return;
	}
	if (hit && hit->data(0, Qt::UserRole + 2).isValid() && (_scripts->selectedItems().isEmpty() || selectedScriptPaths().isEmpty()))
	{
		// a folder without scripts
		const QString dir = hit->data(0, Qt::UserRole + 2).toString();
		const bool lib = hit->data(0, Qt::UserRole + 1).toBool();
		QMenu fm(this);
		fm.addAction(tr("Add existing file..."), this, [this, dir] { addExistingFiles(dir); });
		fm.addAction(tr("New folder..."), this, [this, dir, lib] { newScriptFolder(dir, lib); });
		fm.exec(_scripts->viewport()->mapToGlobal(pos));
		return;
	}
	if (_scripts->selectedItems().isEmpty() || selectedScriptPaths().isEmpty()) return;
	QMenu m(this);
	if (hit && hit->data(0, Qt::UserRole + 2).isValid())
	{
		const QString dir = hit->data(0, Qt::UserRole + 2).toString();
		const bool lib = hit->data(0, Qt::UserRole + 1).toBool();
		m.addAction(tr("Add existing file..."), this, [this, dir] { addExistingFiles(dir); });
		m.addAction(tr("New folder..."), this, [this, dir, lib] { newScriptFolder(dir, lib); });
		m.addSeparator();
	}
	const QStringList selList2 = selectedScriptPaths();
	const QSet<QString> sel2(selList2.begin(), selList2.end());
	// File Type > Script / Library: the entry matching the selection is checked (neither when mixed)
	int libs = 0, scripts = 0;
	{
		const QStringList selList = selectedScriptPaths();
		const QSet<QString> sel(selList.begin(), selList.end());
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
	{
		// Output format > Project default / XML / Packed: checked when all selected scripts agree
		QStringList scr;
		for (const ScriptEntry& e : _project.scripts()) if (!e.library && sel2.contains(e.path)) scr << e.path;
		if (scr.size() > 1)   // one script: Edit details...
		{
			bool anyOverride = false, allXml = true, allPck = true;
			for (const QString& p : scr)
			{
				if (_project.hasFormatOverride(p)) anyOverride = true;
				if (_project.outputFormat(p) == "pck") allXml = false; else allPck = false;
			}
			QMenu* fm = m.addMenu(tr("Output format"));
			auto* fg = new QActionGroup(fm);
			QAction* aDef = fm->addAction(tr("Project default (%1)").arg(_project.compileFormat));
			QAction* aXml = fm->addAction(tr("XML (.xml)"));
			QAction* aPck = fm->addAction(tr("Packed (.pck)"));
			for (QAction* a : { aDef, aXml, aPck }) { a->setCheckable(true); fg->addAction(a); }
			aDef->setChecked(!anyOverride);
			aXml->setChecked(anyOverride && allXml);
			aPck->setChecked(anyOverride && allPck);
			auto setFmt = [this, scr](const QString& f) {
				for (const QString& p : scr) _project.setScriptFormat(p, f);
				markDirty();
				refreshScripts();
			};
			connect(aDef, &QAction::triggered, this, [setFmt] { setFmt(QString()); });
			connect(aXml, &QAction::triggered, this, [setFmt] { setFmt("xml"); });
			connect(aPck, &QAction::triggered, this, [setFmt] { setFmt("pck"); });
		}
	}
	{
		// Auto version > Project setting / Always / Never
		QStringList scr;
		for (const ScriptEntry& e : _project.scripts()) if (!e.library && sel2.contains(e.path)) scr << e.path;
		if (scr.size() > 1)
		{
			QString common = _project.autoVersionSetting(scr.first());
			for (const QString& p : scr) if (_project.autoVersionSetting(p) != common) { common = QStringLiteral("?"); break; }
			QMenu* av = m.addMenu(tr("Auto version"));
			av->setToolTip(tr("Raise #VERSION when the script changed since its last compile"));
			auto* g = new QActionGroup(av);
			g->setExclusive(true);
			QAction* aDef = av->addAction(_project.autoVersion ? tr("Project setting (on)") : tr("Project setting (off)"));
			QAction* aOn = av->addAction(tr("Always"));
			QAction* aOff = av->addAction(tr("Never"));
			for (QAction* a : { aDef, aOn, aOff }) { a->setCheckable(true); g->addAction(a); }
			aDef->setChecked(common.isEmpty());
			aOn->setChecked(common == "on");
			aOff->setChecked(common == "off");
			auto setAv = [this, scr](const QString& v) { for (const QString& p : scr) _project.setScriptAutoVersion(p, v); markDirty(); };
			connect(aDef, &QAction::triggered, this, [setAv] { setAv(QString()); });
			connect(aOn, &QAction::triggered, this, [setAv] { setAv("on"); });
			connect(aOff, &QAction::triggered, this, [setAv] { setAv("off"); });
		}
	}
	m.addSeparator();
	{
		QStringList toCompile;
		const QStringList selList = selectedScriptPaths();
		const QSet<QString> sel(selList.begin(), selList.end());
		for (const ScriptEntry& e : _project.scripts()) if (!e.library && sel.contains(e.path)) toCompile << e.path;
		QAction* ca = m.addAction(tr("Compile selected"), this, [this, toCompile] { compileProject(toCompile); });
		ca->setEnabled(!toCompile.isEmpty() && !_compiling);
	}
	{
		const QStringList one = selectedScriptPaths();
		bool fileOnly = _scripts->selectedItems().size() == 1 && !_scripts->selectedItems().first()->data(0, Qt::UserRole).toString().isEmpty();
		QAction* ed = m.addAction(tr("Edit details..."), this, [this] { editScriptDetails(); });
		ed->setEnabled(fileOnly && one.size() == 1);
		ed->setToolTip(tr("Change the description, version, and the main function's return types and arguments"));
	}
	{
		// View compiled script: one script file whose compiled output exists
		const QStringList one = selectedScriptPaths();
		const bool single = _scripts->selectedItems().size() == 1 && !_scripts->selectedItems().first()->data(0, Qt::UserRole).toString().isEmpty() && one.size() == 1;
		const QString compiled = single ? compiledFileOf(one.first()) : QString();
		QAction* vc = m.addAction(tr("View compiled script"), this, [this, compiled] {
			QString err;
			if (!scriptviewer::show(this, compiled, &err)) QMessageBox::warning(this, tr("View compiled script"), err);
		});
		vc->setEnabled(!compiled.isEmpty());
		if (single && compiled.isEmpty()) vc->setToolTip(tr("Compile the script first"));
	}
	m.addAction(tr("Edit in Visual Studio Code"), this, [this] { editInVsCode(selectedScriptPaths()); });
	{
		// not for folders: that would open every file in them one by one
		bool onlyFiles = true;
		for (QTreeWidgetItem* it : _scripts->selectedItems()) if (it->data(0, Qt::UserRole).toString().isEmpty()) onlyFiles = false;
		if (onlyFiles) m.addAction(tr("Open with default application"), this, [this] { for (const QString& p : selectedScriptPaths()) QDesktopServices::openUrl(QUrl::fromLocalFile(p)); });
	}
	m.addSeparator();
	m.addAction(tr("Delete..."), QKeySequence::Delete, this, [this] { deleteSelectedScripts(); });
	m.addSeparator();
	m.addAction(tr("Show folder"), this, [this] { const QStringList s = selectedScriptPaths(); if (!s.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(s.first()).absolutePath())); });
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

QString MainWindow::compiledFileOf(const QString& script) const
{
	QString name = QFileInfo(script).fileName();
	const int dot = name.lastIndexOf('.');
	if (dot > 0) name = name.left(dot);
	const QString base = _project.compileDirPath() + "/" + name + ".";
	const QString first = _project.outputFormat(script) == "pck" ? "pck" : "xml";
	for (const QString& ext : { first, QString(first == "xml" ? "pck" : "xml") })
		if (QFileInfo::exists(base + ext)) return base + ext;
	return QString();
}

// files dropped on the script list: .xml / .pck go to the decompiler, .xs files are copied into the folder under the cursor, readmes into the Readme folder
void MainWindow::dropOnScripts(const QStringList& files, QTreeWidgetItem* target)
{
	if (!_hasProject) return;
	QString dir;
	for (QTreeWidgetItem* it = target; it && dir.isEmpty(); it = it->parent())
		if (it->data(0, Qt::UserRole + 2).isValid()) dir = it->data(0, Qt::UserRole + 2).toString();
	const QString readmeDir = QDir::cleanPath(_project.readmeDir());
	const bool inReadme = !dir.isEmpty() && (QDir::cleanPath(dir) == readmeDir || QDir::cleanPath(dir).startsWith(readmeDir + "/"));
	const QString scriptDir = !_project.scriptDirs.isEmpty() ? _project.abs(_project.scriptDirs.first()) : _project.folder();
	QStringList compiled, scripts, readmes, other;
	for (const QString& f : files)
	{
		const QString ext = QFileInfo(f).suffix().toLower();
		if (QFileInfo(f).isDir()) { other << QFileInfo(f).fileName(); continue; }
		if (ext == "xml" || ext == "pck") compiled << f;
		else if (ext == "xs") scripts << f;
		else if (ext == "txt" || ext == "md" || ext == "html" || ext == "htm" || ext == "rtf") readmes << f;
		else other << QFileInfo(f).fileName();
	}
	if (!compiled.isEmpty())
	{
		_decompPage->addFiles(compiled);
		_decompPage->setOutputDir(dir.isEmpty() || inReadme ? scriptDir : dir);   // decompile into the folder they were dropped on
		showDecompileTool();
	}
	if (!scripts.isEmpty()) addExistingFiles(dir.isEmpty() || inReadme ? scriptDir : dir, scripts);
	if (!readmes.isEmpty()) addExistingFiles(readmeDir, readmes);
	if (!other.isEmpty())
		QMessageBox::information(this, tr("Add files"), tr("These files were not added (only .xs scripts, readmes and compiled .xml / .pck files can be dropped here):\n%1").arg(other.join("\n")));
}

bool MainWindow::eventFilter(QObject* o, QEvent* e)
{
	if (_scripts && o == _scripts->viewport() && (e->type() == QEvent::DragEnter || e->type() == QEvent::DragMove || e->type() == QEvent::Drop))
	{
		auto* de = static_cast<QDropEvent*>(e);
		if (!_hasProject || !de->mimeData()->hasUrls()) return QMainWindow::eventFilter(o, e);
		if (e->type() == QEvent::Drop)
		{
			QStringList files;
			for (const QUrl& u : de->mimeData()->urls()) if (u.isLocalFile()) files << u.toLocalFile();
			QTreeWidgetItem* target = _scripts->itemAt(de->position().toPoint());
			de->acceptProposedAction();
			QTimer::singleShot(0, this, [this, files, target] { dropOnScripts(files, target); });   // after the drag ends
		}
		else de->acceptProposedAction();
		return true;
	}
	auto* l = qobject_cast<QLabel*>(o);
	if (l && l->objectName() == "welcomeBanner" && e->type() == QEvent::Resize)
	{
		static const QPixmap src(":/banner.png");
		const int w = qMin(l->width(), src.width());
		const QPixmap sc = w < src.width() ? src.scaledToWidth(w, Qt::SmoothTransformation) : src;
		if (l->pixmap().isNull() || l->pixmap().width() != sc.width()) l->setPixmap(sc);
		l->setFixedHeight(sc.height());
	}
	return QMainWindow::eventFilter(o, e);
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
	fillWelcomeRecent();
}

void MainWindow::fillWelcomeRecent()
{
	if (!_welcomeRecent) return;
	_welcomeRecent->clear();
	for (const QString& f : QSettings().value("recent/projects").toStringList())
	{
		if (!QFileInfo::exists(f)) continue;
		auto* it = new QListWidgetItem(QFileInfo(f).completeBaseName());
		it->setData(Qt::UserRole, f);
		it->setData(Qt::UserRole + 1, QDir::toNativeSeparators(QFileInfo(f).absolutePath()));   // shown on the right
		it->setToolTip(QDir::toNativeSeparators(f));
		_welcomeRecent->addItem(it);
	}
	_welcomeRecent->setVisible(_welcomeRecent->count() > 0);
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
	if (_compiling)
	{
		QMessageBox::information(this, tr("XScript Studio"), tr("Scripts are still being compiled. Please wait for it to finish."));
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
		tr("<h3>XScript Studio %1</h3>"
		   "<p>Projects for XScript mods, with tools to build and view data files, edit the game XML and browse the documentation.</p>"
		   "<p>XScriptLib %2<br>Qt %3</p>"
		   "<p>Copyright &copy; Cycrow, MIT licence<br><a href=\"%4\">%4</a></p>")
		.arg(QStringLiteral(XSTUDIO_VERSION), QString::fromStdString(bridge::libraryVersion()), QString::fromLatin1(qVersion()), QStringLiteral(XSTUDIO_WEBSITE)));
}
