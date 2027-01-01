#pragma once
#include <functional>
#include <QWidget>
#include "BuildSettings.h"

class QLineEdit;
class QCheckBox;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTabWidget;
class QLabel;
class QThread;
class BuildWorker;
class StepPanel;

class QComboBox;
class BuildPage : public QWidget
{
	Q_OBJECT
public:
	explicit BuildPage(QWidget* parent = nullptr);
	~BuildPage() override;

	BuildSettings settings() const;          // the paths resolved against the project folder (absolute), ready to use
	BuildSettings rawSettings() const;       // the paths as typed (may be relative to the project folder)
	void setBaseDir(const QString& dir);     // the project folder relative paths are resolved against ("" = none)
	void setSettings(const BuildSettings& s);
	// project-supplied extras that are not shown in the form: folders with the project's scripts, library files to skip
	void setImplicit(const QStringList& scanDirs, const QStringList& excludes);
	bool isBuilding() const { return _building; }
	bool lastBuildOk() const { return _lastOk; }
	void showSummaryTab();

	bool openProfile(const QString& file);
	bool saveProfile(const QString& file);

signals:
	void statusMessage(const QString& text);
	void profileChanged();
	void buildStateChanged(bool building);
	void dataBuilt(const QString& datFile);   // a build finished successfully

public slots:
	void startBuild();
	// Called before every build: makes sure the XML to build from is current (e.g. applies the XML patch). It returns false (with a message in *error)
	// to stop the build, and sets *xml to the file to build from when that is not the Game data XML box ("" = use the box), and *log to lines for the build log.
	void setPrepareHook(std::function<bool(QString* xml, QString* error, QStringList* log)> hook) { _prepare = std::move(hook); }
	void startBuildNoPrompt();   // for --build: overwrites without asking

private slots:
	void onChanged();
	void onLogLine(const QString& text);
	void onSummaryLine(const QString& text);
	void onFinished(bool ok);
	void addScanDir();
	void removeScanDir();
	void openOutputFolder();
	void applyAddonFolder();   // appends the addon folder named in the game XML to the game directory

private:
	QString resolve(const QString& path) const;
	QString _base;
	QWidget* pathRow(QLineEdit* edit, const QString& title, int kind, const QString& filter = QString());
	void appendLog(const QString& text, const QString& kind);
	void updateEnabled();

	QLineEdit* _gameXml;
	QLineEdit* _output;
	QLineEdit* _gameDir;
	QLineEdit* _gameMod;
	QCheckBox* _scan;
	QListWidget* _scanDirs;
	QPushButton* _addDir;
	QPushButton* _removeDir;
	QCheckBox* _verbose;
	QComboBox* _language = nullptr;
	void fillLanguages(const QString& selected);
	QLineEdit* _command;
	QLabel* _hint;
	QPushButton* _build;
	QPushButton* _openFolder;
	QTabWidget* _tabs;
	QPlainTextEdit* _log;
	QPlainTextEdit* _summary;
	QLabel* _result;

	QThread* _thread = nullptr;
	BuildWorker* _worker = nullptr;
	StepPanel* _steps = nullptr;
	QStringList _implicitDirs, _implicitExcludes;
	bool _building = false;
	bool _loading = false;
	bool _lastOk = false;
	bool _noPrompt = false;
	std::function<bool(QString*, QString*, QStringList*)> _prepare;
	int _warnings = 0;
};
