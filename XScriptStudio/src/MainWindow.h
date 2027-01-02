#pragma once
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include "Project.h"
#include "Packager.h"
#include <QMainWindow>
#include <QStatusBar>
#include <atomic>
#include <functional>
#include <memory>
#include <QToolButton>
#include <QTabWidget>
#include <QTableWidget>

class QCheckBox;
class QDockWidget;
class QProgressBar;
#include <QElapsedTimer>
class QSpinBox;
class QComboBox;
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
class QTreeWidget;
class QTreeWidgetItem;
class QToolBar;
class BuildPage;
class ViewPage;
class XmlEditorPage;
class PatchPage;
class DecompilePage;
class ScriptViewPage;
class GameTextsPage;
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
	PatchPage* patchPage() { return _patchPage; }
	DecompilePage* decompilePage() { return _decompPage; }
	GameTextsPage* textsPage() { return _textsPage; }
	void showTextsTool();
	void viewTextFiles(const QStringList& files);   // the Game Texts page with the texts of these text files only
	QStringList projectTextFiles() const;          // the project's game text files (t/*.xml, *.pck)
	void textFilesMenu(QTreeWidgetItem* it, const QPoint& pos);
	// mission files (Mission Director, the director folder): XML in the project, edited in Visual Studio Code with the schema of the game
	void missionFilesMenu(QTreeWidgetItem* it, const QPoint& pos);
	bool editMissionFile(const QString& file);
	void newMissionFile();
	void addMissionFiles();
	bool extractMissionSchema(bool quiet = false);
	int validateMissionFiles(const QStringList& files, bool showResult);   // returns the number of errors
	QStringList _missionLog;   // what the last validation of the mission files did, for the Output tab
	int _missionErrors = 0;   // errors of the mission files at the last Compile all / Validate
	void checkLocalisation();
	void testLocalisation(bool save);   // command line test (--localecheck / --localebaseline)
	void testMissionFiles();   // command line test (--missiontest)
	void showDecompileTool();
	void showScriptViewTool(const QString& file = QString());
	void showPatchTool();
	DocsPage* docsPage() const { return _docs; }
	ToolWindow* toolWindow(Tool t) const { return _tools[t]; }
	void showTool(Tool t);
	void setProjectTab(int index);
	bool loadProfile(const QString& file);        // .xsbuild build profile (command line)
	bool openProjectFile(const QString& file);    // .xsproj
	const Project& project() const { return _project; }
	void cleanProject();
	void compileProject(const QStringList& files = QStringList(), bool force = false);
	// opens the project folder (and the files) in Visual Studio Code after writing the project's settings (data file etc.) to .vscode/settings.json
	// Runs cont(true) once the data file is current: straight away, or after an automatic build when the project builds its data and
	// the game XML changed. cont(false) when that build failed.
	void ensureData(std::function<void(bool)> cont);
	bool editInVsCode(const QStringList& files = QStringList(), const QString& gotoFile = QString(), int line = 0, int column = 0);   // all non-library scripts when empty
	bool isCompiling() const { return _compiling; }

signals:
	void compileFinished(bool ok);

protected:
	void closeEvent(QCloseEvent* e) override;
	bool eventFilter(QObject* o, QEvent* e) override;   // start page banner scaling

private slots:
	void newProject();
	void closeProject();
	void importProjectFromScript();   // New project > Import from Packager Script
	void newScript();
	void editScriptDetails();
	void deleteSelectedScripts();
	void addExistingFiles(const QString& dir, QStringList files = QStringList());   // no files given: asks with a file dialog
	QString compiledFileOf(const QString& script) const;   // the compiled .xml / .pck of a script, "" when it has not been compiled
	void dropOnScripts(const QStringList& files, QTreeWidgetItem* target);   // copies chosen files into a script folder
	void newScriptFolder(const QString& parentDir, bool library);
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
	void buildCompileBar();
	ToolWindow* makeTool(Tool t, const QString& title, QWidget* page, const QString& key);
	bool maybeSaveProject();
	void applyProject();
	void markDirty();
	void updateTitle();
	void updateDataStatus();
	void addRecent(const QString& file);
	void rebuildRecentMenu();
	QListWidget* _welcomeRecent = nullptr;   // recent projects on the start page
	void fillWelcomeRecent();
	void pushBuildToPage();
	void addToList(QListWidget* list, const QString& absPath);
	void removeFromList(QListWidget* list, QStringList& store);
	void fillList(QListWidget* list, const QStringList& stored);
	void setMarks(bool library);
	QStringList selectedScriptPaths() const;
	void setCompileStatus(const QString& text, const QString& color = QString());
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
	PatchPage* _patchPage = nullptr;
	DecompilePage* _decompPage = nullptr;
	ScriptViewPage* _scriptViewPage = nullptr;
	GameTextsPage* _textsPage = nullptr;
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
	QRadioButton *_modeFile, *_modeBuild, *_modeBuiltin;
	QComboBox* _builtinData = nullptr;
	QList<packager::Profile> _dataProfiles;   // the built-in data files (game profiles with a data file)
	void fillBuiltinData();
	struct Diag { bool error = false; int code = 0, line = 0, column = 0; QString file, message, text; };   // one compiler message (text = with location and source lines)
	struct FileResult { bool ok = false; int errors = 0, warnings = 0; QDateTime when; QList<Diag> messages; bool skipped = false; };   // last compile of one script
	void writeVsCodeDiagnostics(const QStringList& compiled);
	QHash<QString, FileResult> _results;                 // by absolute path
	struct LibInfo { int usedBy = 0; qint64 size = 0, mtime = 0; };   // a library file as of the last finished Compile all
	QHash<QString, LibInfo> _libInfo;
	QDateTime _cacheSavedAt;
	void loadLibInfo();
	void refreshLibInfo(const void* cacheMap);
	QHash<QString, bool> _pending;                       // scripts of the running compile: false = waiting, true = compiling now
	QHash<QString, QTreeWidgetItem*> _itemByPath;
	QString findVsCode();
	bool writeVsCodeSettings(QString* error);
	void styleScriptItem(QTreeWidgetItem* it);
	void updateFolderSummaries();
	QListWidget* _includes;
	QListWidget* _includeDirs;
	QTableWidget* _warnTable = nullptr;      // Compile tab: which warnings are errors / ignored
	struct CompileWarning { int id; QString name, text; };
	static const QList<CompileWarning>& compileWarnings();
	void storeWarnings();                    // _warnTable -> the project
	static QWidget* scrollPage(QWidget* page);   // wraps a tab page in a scroll area
	QCheckBox *_sendDiag, *_textOn;
	QLineEdit* _textFile;
	QPushButton* _btnTextBrowse;
	QSpinBox *_textId, *_textLang;
	QLabel* _textLangName;
	QComboBox* _textFmt;
	QTableWidget* _textTable = nullptr;
	QLabel* _textInfo = nullptr;
	bool _textFilling = false;
	QLineEdit *_pkgDir = nullptr, *_pkgForum = nullptr, *_pkgEmail = nullptr, *_pkgWeb = nullptr;
	QComboBox* _compFormat = nullptr;
	QCheckBox* _autoVersion = nullptr;
	QCheckBox* _autoBuild = nullptr;
	QLineEdit *_patchFile = nullptr, *_patchedXml = nullptr;
	QLabel* _patchStatus = nullptr;
	QPushButton *_btnPatchApply = nullptr, *_btnPatchEdit = nullptr;
	bool prepareBuildXml(QString* xml, QString* error, QStringList* log);   // BuildPage hook: applies the XML patch when it is due
	bool _autoBuilding = false;
	QComboBox *_pkgGame = nullptr, *_pkgGameVer = nullptr, *_pkgPluginType = nullptr, *_pkgScriptType = nullptr, *_primaryLang = nullptr;
	void fillPackagerLists();                // fills the game / plugin type / script type boxes from packager.json
	void setGameBoxes(const QString& game);  // "X3FL 1.3" -> game and version boxes
	QString gameFromBoxes() const;
	QTableWidget* _pkgDepends = nullptr;   // Package | Author | Minimum version (stored as name|version|author, the SPK "Depend:" order)
	void setDependsRows(const QStringList& deps);
	QStringList dependsRows() const;
	void readmeMenu(QTreeWidgetItem* it, const QPoint& pos);   // the Readme group of the script list
	QTableWidget* _pkgFiles = nullptr;
	QPlainTextEdit* _pkgSpkLines = nullptr;
	QRadioButton *_pkgTypeSpk = nullptr, *_pkgTypeZip = nullptr, *_pkgTypeAppend = nullptr;
	QLineEdit* _pkgAppendTo = nullptr;
	QWidget *_pkgAppendBox = nullptr, *_pkgSpktoolBox = nullptr;
	QCheckBox* _pkgExportZip = nullptr;
	QWidget* _pkgSpkBox = nullptr;   // the SPK options (extra lines, spktool): only shown for the SPK package type
	void updatePackageType();
	bool _pkgFilesFilling = false;
	void addPackageFile(const QString& source);
	void refreshPackageFiles();
	QLabel* _pkgListInfo = nullptr;
	QList<packager::Game> _pkgGames;
	QLabel* _spkBuiltinInfo = nullptr;
	QCheckBox* _spkBuild = nullptr;
	QString builtinSpkTool() const;          // <application folder>/tools/spktool(.exe), "" when it is not there
	void changeLanguage(const QString& code);
	void syncProjectTheme();
	void restyleForTheme();
	void showSettings(const QString& page);   // Tools > Settings: the application settings dialog
	QString spkToolPath() const;             // the tool selected in the Package tab ("" when none)
	void updateSpkControls();
	void runSpkTool(const QString& sps);
	void beginBusy(const QString& label);    // status bar: busy bar + elapsed time while spktool works
	void endBusy();
	void showPackageDone(const QString& message, const QString& folder);   // popup with Close / View Folder
	QTimer* _busyTimer = nullptr;
	QElapsedTimer _busyClock;
public:
	void importSpkScript(QString file, int replace = -1);   // replace: 1 = replace the package information, 0 = only fill blanks, -1 = ask
	void makeAppend();                       // Package type "Append to SPK": adds the files to the existing SPK with spktool
	void makePackage(bool zip);              // zip of the compiled files, or an SPK packager script (.sps)
private:
	void refreshTexts();                     // fills the Texts tab: locked script texts + editable additional texts
	void textCellChanged(int row, int col);
	void generateTextName();                 // sets the text file from the ID / language / format fields
	void readTextName(const QString& file);  // sets the ID / language / format fields from a name like 0001-L044.xml
	void browseTextFile();
	void updateTextControls();
	QLineEdit *_compDir, *_defines;
	QPushButton* _btnBrowseComp;
	QLabel* _compStatus;
	QProgressBar* _compProgress;
	QPlainTextEdit* _compLog;
	QDockWidget* _compDock;
	QTabWidget* _compTabs = nullptr;
	QTableWidget* _compProblems = nullptr;
	QToolButton* _filtErrors = nullptr;
	QToolButton* _filtWarnings = nullptr;
	void applyProblemFilter();
	void addProblemRows(const QString& scriptPath, const QList<Diag>& msgs);
	QPushButton* _btnCompLog;
	QAction* _actCompile; QAction* _actRebuild = nullptr; QAction* _actClean = nullptr;
	bool _compiling = false;
	std::shared_ptr<std::atomic<bool>> _compCancel;
	QToolButton* _btnCompCancel = nullptr;
	QAction* _actCancelCompile = nullptr;
	void cancelCompile();
	QPushButton *_btnBuildNow, *_btnOpenBuild, *_btnBrowseData, *_btnViewData;
	QListWidget *_scriptDirs, *_libDirs, *_libFiles, *_missionDirs;
	QTreeWidget* _scripts = nullptr;
	QLineEdit* _filter;
	QCheckBox* _showLibs;
	QList<ScriptEntry> _entries;
};
