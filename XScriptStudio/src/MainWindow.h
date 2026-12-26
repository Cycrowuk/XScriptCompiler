#pragma once
#include "Project.h"
#include <QMainWindow>
#include <QStatusBar>
#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QRadioButton;
class QStackedWidget;
class QTabWidget;
class QTableWidget;
class QToolBar;
class BuildPage;
class ViewPage;
class XmlEditorPage;
class DocsPage;

// A tool (Build Data, View Data, XML Editor, Documentation) in its own top-level window. Closing it only hides it.
class ToolWindow : public QMainWindow
{
	Q_OBJECT
public:
	ToolWindow(const QString& title, QWidget* page, const QString& settingsKey, QWidget* parent = nullptr);
	std::function<bool()> canClose;       // return false to veto closing (unsaved changes, running build)
	void showStatus(const QString& text) { statusBar()->showMessage(text, 6000); }
	void saveGeometryNow();
	void bringToFront();
protected:
	void closeEvent(QCloseEvent* e) override;
private:
	QString _key;
};

// The project window: project settings, the script list, and the launcher for the tool windows.
class MainWindow : public QMainWindow
{
	Q_OBJECT
public:
	enum Tool { BuildTool, ViewTool, XmlTool, DocsTool };

	MainWindow();
	BuildPage* buildPage() const { return _build; }
	ViewPage* viewPage() const { return _view; }
	XmlEditorPage* xmlPage() const { return _xml; }
	DocsPage* docsPage() const { return _docs; }
	ToolWindow* toolWindow(Tool t) const { return _tools[t]; }
	void showTool(Tool t);
	void setProjectTab(int index);
	bool loadProfile(const QString& file);        // .xsbuild build profile (command line)
	bool openProjectFile(const QString& file);    // .xsproj
	const Project& project() const { return _project; }

protected:
	void closeEvent(QCloseEvent* e) override;

private slots:
	void newProject();
	void openProject();
	bool saveProject();
	void openBuildProfile();
	void saveBuildProfile();
	void about();
	void refreshScripts();
	void onSettingsEdited();
	void onBuildFormChanged();
	void showScriptMenu(const QPoint& p);

private:
	void buildUi();
	void buildMenus();
	ToolWindow* makeTool(Tool t, const QString& title, QWidget* page, const QString& key);
	bool maybeSaveProject();
	void applyProject();
	void markDirty();
	void updateTitle();
	void updateDataStatus();
	void addRecent(const QString& file);
	void rebuildRecentMenu();
	void pushBuildToPage();
	void addToList(QListWidget* list, const QString& absPath);
	void removeFromList(QListWidget* list, QStringList& store);
	void fillList(QListWidget* list, const QStringList& stored);
	void setMarks(bool library);
	void saveLastSettings();
	void loadLastSettings();

	Project _project;
	bool _hasProject = false;
	bool _dirty = false;
	bool _loading = false;
	QString _profileFile;

	BuildPage* _build;
	ViewPage* _view;
	XmlEditorPage* _xml;
	DocsPage* _docs;
	ToolWindow* _tools[4] = {};

	QStackedWidget* _stack;
	QListWidget* _dataNav = nullptr;
	QStackedWidget* _dataPages = nullptr;
	QTabWidget* _projTabs = nullptr;
	QMenu* _recentMenu;
	QToolBar* _toolbar;
	QList<QAction*> _projectActions;   // enabled only with a project open
	QLabel* _headerProject;

	// project page
	QLineEdit *_name, *_author, *_version, *_website, *_dataFile;
	QPlainTextEdit* _desc;
	QLabel *_projFile, *_dataStatus, *_buildSummary, *_count;
	QRadioButton *_modeFile, *_modeBuild;
	QPushButton *_btnBuildNow, *_btnOpenBuild, *_btnBrowseData, *_btnViewData;
	QListWidget *_scriptDirs, *_libDirs, *_libFiles;
	QTableWidget* _scripts;
	QLineEdit* _filter;
	QCheckBox* _showLibs;
	QList<ScriptEntry> _entries;
};
