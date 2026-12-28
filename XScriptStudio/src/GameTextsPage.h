#pragma once
#include <QWidget>
#include <functional>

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

// Browser for all the texts of the game's text files (the t folder inside the .cat archives): search, filter by page, copy the page/id/T() call for a script.
class GameTextsPage : public QWidget
{
	Q_OBJECT
public:
	struct Defaults { QString gameDir, gameXml; };
	explicit GameTextsPage(QWidget* parent = nullptr);
	void setDefaultsProvider(std::function<Defaults()> f) { _defaults = f; }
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
	void applyFilter();
	void showCurrent();
	void copySnippet(int kind);
	void fillPages();
	QString effectiveDir(QString* addon) const;

	QLineEdit *_dir = nullptr, *_addon = nullptr, *_search = nullptr;
	QComboBox *_lang = nullptr, *_pages = nullptr, *_showLang = nullptr;
	QPushButton* _load = nullptr;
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
