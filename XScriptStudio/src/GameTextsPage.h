#pragma once
#include <QWidget>
#include <QShowEvent>
#include <functional>
#include <vector>
#include <QStringList>

class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTableView;
class QTimer;
class GameTextModel;
class GameTextFilter;
class QCheckBox;
class QRadioButton;
struct TextRow;

// Browser for all the texts of the game's text files (the t folder inside the .cat archives): search, filter by page, copy the page/id/T() call for a script.
class GameTextsPage : public QWidget
{
	Q_OBJECT
public:
	struct Defaults { QString gameDir, gameXml; };
	explicit GameTextsPage(QWidget* parent = nullptr);
	void setDefaultsProvider(std::function<Defaults()> f) { _defaults = f; }
	// A project open: the texts come from the project (its game folder and settings, plus all its text files) or from any game folder.
	void setProjectFilesProvider(std::function<QStringList()> f) { _projectFiles = f; }   // the project's text files (t/*.xml, *.pck)
	void setProjectAvailable(bool has);
	void setProjectLanguage(int language) { _projectLanguage = language; }
	void useProject(bool on) { if (_hasProject) setMode(on); }   // the source: the project (true) or external texts
	void projectChanged();
	void showEvent(QShowEvent* e) override;                      // the project's text files or settings changed
	void showFiles(const QStringList& files);   // shows the texts of these text files only (.xml or packed .pck)
	void setGameDir(const QString& dir, const QString& addon, int language);
	bool load();                      // false when it cannot start (no game folder, already loading)
	bool isLoading() const { return _loading; }
	int textCount() const;
	void setSearch(const QString& s);
	void selectFirst();               // selects the first row shown
	QString currentSnippet(int kind) const;   // 0 = text (links replaced), 1 = "page,id", 2 = T(page, id, "text"), 3 = readText / sprintfReadtext code
signals:
	void statusMessage(const QString& text);
	void loaded(bool ok);
public slots:
	void refreshDefaults();           // fills the game folder, addon and language from the Build Data settings when they are empty
private:
	void setLoading(bool on);
	void showRows(std::vector<TextRow>&& rows, const QString& status);
	void rebuild();
	void refreshCombos();
	void setMode(bool project);
	void applyProjectDefaults();
	void updateChrome();
	void endFileView();
	void loadGameIfNeeded();
	QString projectSignature() const;
	void applyFilter();
	void showCurrent();
	void copySnippet(int kind);
	QString effectiveDir(QString* addon) const;

	QLineEdit *_dir = nullptr, *_addon = nullptr, *_search = nullptr;
	QComboBox *_lang = nullptr, *_pages = nullptr, *_showLang = nullptr;
	QPushButton* _load = nullptr;
	QCheckBox* _projectOnly = nullptr;
	QRadioButton *_srcExternal = nullptr, *_srcProject = nullptr;
	QWidget *_srcRow = nullptr, *_extRow1 = nullptr, *_extRow2 = nullptr;
	QString _gameLoadedDir;
	QLabel* _note = nullptr;
	bool _hasProject = false, _projectMode = false, _switching = false;
	int _projectLanguage = 44, _extLang = 44;
	QString _extDir, _extAddon, _baseStatus;
	QString _signature;
	QStringList _fileView;   // only these text files (from the script list)
	std::function<QStringList()> _projectFiles;
	QProgressBar* _busy = nullptr;
	QLabel *_status = nullptr, *_head = nullptr;
	QTableView* _table = nullptr;
	QPlainTextEdit *_detail = nullptr, *_actual = nullptr;
	QLabel *_detailLabel = nullptr, *_actualLabel = nullptr;
	QPushButton *_copyCode = nullptr, *_copyText = nullptr, *_copyId = nullptr, *_copyCall = nullptr;
	GameTextModel* _model = nullptr;
	GameTextFilter* _proxy = nullptr;
	QTimer* _timer = nullptr;
	bool _loading = false;
	std::function<Defaults()> _defaults;
};
