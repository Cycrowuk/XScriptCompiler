#include "MainWindow.h"
#include "BuildPage.h"
#include "ViewPage.h"
#include "XmlEditorPage.h"
#include "DocsPage.h"
#include "LibBridge.h"

#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QVBoxLayout>

static const char* kProfileFilter = "XScript build profile (*.xsbuild);;All files (*)";

MainWindow::MainWindow()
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
	auto* ver = new QLabel(tr("library %1").arg(QString::fromStdString(bridge::libraryVersion())));
	ver->setObjectName("headerVersion");
	hl->addWidget(logo);
	hl->addWidget(name);
	hl->addWidget(ver);
	hl->addStretch();
	cv->addWidget(header);

	auto* body = new QHBoxLayout;
	body->setSpacing(0);
	_nav = new QListWidget;
	_nav->setObjectName("sideNav");
	_nav->setFixedWidth(190);
	_nav->setFrameShape(QFrame::NoFrame);
	_stack = new QStackedWidget;
	body->addWidget(_nav);
	body->addWidget(_stack, 1);
	cv->addLayout(body, 1);
	setCentralWidget(central);

	_build = new BuildPage;
	_stack->addWidget(_build);
	_nav->addItem(tr("Build Data"));

	// pages planned for later milestones; shown so the layout is clear, but not selectable yet
	_view = new ViewPage;
	_stack->addWidget(_view);
	_nav->addItem(tr("View Data"));
	_xml = new XmlEditorPage;
	_stack->addWidget(_xml);
	_nav->addItem(tr("XML Editor"));
	_xml->setSettingsProvider([this] { return _build->settings(); });
	_docs = new DocsPage;
	_stack->addWidget(_docs);
	_nav->addItem(tr("Documentation"));
	connect(_view, &ViewPage::snapshotChanged, this, [this] { _docs->setSnapshot(_view->snapshot(), _view->currentFile()); });
	for (const QString& n : QStringList())
	{
		auto* it = new QListWidgetItem(n);
		it->setFlags(Qt::NoItemFlags);
		_nav->addItem(it);
	}
	_nav->setCurrentRow(0);
	connect(_nav, &QListWidget::currentRowChanged, _stack, [this](int row) { if (row >= 0 && row < _stack->count()) _stack->setCurrentIndex(row); });

	// menus
	QMenu* file = menuBar()->addMenu(tr("&File"));
	QAction* open = file->addAction(tr("&Open build profile..."), QKeySequence::Open, this, &MainWindow::openProfile);
	QAction* save = file->addAction(tr("&Save build profile"), QKeySequence::Save, this, &MainWindow::saveProfile);
	file->addAction(tr("Save build profile &as..."), QKeySequence::SaveAs, this, &MainWindow::saveProfileAs);
	_recentMenu = file->addMenu(tr("Recent profiles"));
	file->addSeparator();
	file->addAction(tr("E&xit"), QKeySequence::Quit, this, &QWidget::close);
	Q_UNUSED(open); Q_UNUSED(save);
	QMenu* build = menuBar()->addMenu(tr("&Build"));
	build->addAction(tr("&Build data file"), QKeySequence(Qt::CTRL | Qt::Key_B), _build, &BuildPage::startBuild);
	QMenu* help = menuBar()->addMenu(tr("&Help"));
	help->addAction(tr("&About XScript Studio"), this, &MainWindow::about);

	connect(_build, &BuildPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); });
	connect(_build, &BuildPage::profileChanged, this, [this] { _dirty = true; updateTitle(); });
	connect(_xml, &XmlEditorPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); });
	connect(_view, &ViewPage::statusMessage, this, [this](const QString& t) { statusBar()->showMessage(t, 6000); });
	// a successful build loads the new file into the viewer (if it was already showing data, refresh it)
	connect(_build, &BuildPage::dataBuilt, this, [this](const QString& f) { _view->loadFile(f, true); });
	statusBar()->showMessage(tr("Ready"));

	rebuildRecentMenu();
	loadLastSettings();
	{
		// open the game XML from the build settings (or the one used last) in the editor
		QString x = _build->settings().gameXml;
		if (x.isEmpty() || !QFileInfo::exists(x)) x = QSettings().value("xml/lastFile").toString();
		if (!x.isEmpty() && QFileInfo::exists(x)) _xml->loadFile(x);
	}
	{
		const QString lastDat = QSettings().value("view/lastFile").toString();
		if (!lastDat.isEmpty() && QFileInfo::exists(lastDat)) _view->loadFile(lastDat, true);
	}
	_dirty = false;
	updateTitle();
	resize(1200, 760);
	QSettings st;
	restoreGeometry(st.value("window/geometry").toByteArray());
}

bool MainWindow::loadProfile(const QString& file)
{
	if (!_build->openProfile(file)) return false;
	_profileFile = QFileInfo(file).absoluteFilePath();
	_dirty = false;
	addRecent(_profileFile);
	updateTitle();
	return true;
}

void MainWindow::updateTitle()
{
	QString t = tr("XScript Studio");
	if (!_profileFile.isEmpty()) t = QFileInfo(_profileFile).fileName() + (_dirty ? "*" : "") + " - " + t;
	setWindowTitle(t);
}

void MainWindow::openProfile()
{
	QString f = QFileDialog::getOpenFileName(this, tr("Open build profile"), QString(), tr(kProfileFilter));
	if (f.isEmpty()) return;
	if (_build->openProfile(f))
	{
		_profileFile = f;
		_dirty = false;
		addRecent(f);
		updateTitle();
	}
}

void MainWindow::saveProfile()
{
	if (_profileFile.isEmpty()) { saveProfileAs(); return; }
	if (_build->saveProfile(_profileFile)) { _dirty = false; updateTitle(); }
}

void MainWindow::saveProfileAs()
{
	QString f = QFileDialog::getSaveFileName(this, tr("Save build profile"), _profileFile, tr(kProfileFilter));
	if (f.isEmpty()) return;
	if (!f.contains('.')) f += ".xsbuild";
	if (_build->saveProfile(f))
	{
		_profileFile = f;
		_dirty = false;
		addRecent(f);
		updateTitle();
	}
}

void MainWindow::addRecent(const QString& file)
{
	QSettings st;
	QStringList r = st.value("recent/profiles").toStringList();
	r.removeAll(file);
	r.prepend(file);
	while (r.size() > 8) r.removeLast();
	st.setValue("recent/profiles", r);
	rebuildRecentMenu();
}

void MainWindow::rebuildRecentMenu()
{
	_recentMenu->clear();
	QStringList r = QSettings().value("recent/profiles").toStringList();
	for (const QString& f : r)
	{
		if (!QFileInfo::exists(f)) continue;
		_recentMenu->addAction(QDir::toNativeSeparators(f), this, [this, f] {
			if (_build->openProfile(f)) { _profileFile = f; _dirty = false; addRecent(f); updateTitle(); }
		});
	}
	_recentMenu->setEnabled(!_recentMenu->isEmpty());
}

void MainWindow::loadLastSettings()
{
	QSettings st;
	BuildSettings s;
	if (s.fromJson(st.value("build/last").toByteArray()))
		_build->setSettings(s);
	_profileFile = st.value("build/profileFile").toString();
	if (!QFileInfo::exists(_profileFile)) _profileFile.clear();
}

void MainWindow::saveLastSettings()
{
	QSettings st;
	st.setValue("build/last", _build->settings().toJson());
	st.setValue("build/profileFile", _profileFile);
	st.setValue("window/geometry", saveGeometry());
}

void MainWindow::closeEvent(QCloseEvent* e)
{
	if (_build->isBuilding())
	{
		QMessageBox::information(this, tr("XScript Studio"), tr("A data file is still being built. Please wait for it to finish."));
		e->ignore();
		return;
	}
	if (!_xml->maybeSave()) { e->ignore(); return; }
	if (_dirty && !_profileFile.isEmpty())
	{
		auto r = QMessageBox::question(this, tr("XScript Studio"), tr("Save the changes to %1?").arg(QFileInfo(_profileFile).fileName()),
			QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
		if (r == QMessageBox::Cancel) { e->ignore(); return; }
		if (r == QMessageBox::Save) _build->saveProfile(_profileFile);
	}
	saveLastSettings();
	e->accept();
}

void MainWindow::showXml()
{
	_nav->setCurrentRow(2);
}

void MainWindow::showDocs()
{
	_nav->setCurrentRow(3);
}

void MainWindow::showView()
{
	_nav->setCurrentRow(1);
}

void MainWindow::about()
{
	QMessageBox::about(this, tr("About XScript Studio"),
		tr("<h3>XScript Studio</h3>"
		   "<p>Tools for the XScript compiler: build data files (this release), with a data viewer, XML editor and documentation to follow.</p>"
		   "<p>XScriptLib %1<br>Qt %2</p>")
		.arg(QString::fromStdString(bridge::libraryVersion()), QString::fromLatin1(qVersion())));
}
