#pragma once
#include <QList>
#include <QPair>
#include <QStringList>
#include <QWidget>
#include <functional>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// Decompiles compiled game scripts (.xml / .pck) back to XScript (.xs) with a game data file; several at a time, with the result of each.
class DecompilePage : public QWidget
{
	Q_OBJECT
public:
	explicit DecompilePage(QWidget* parent = nullptr);
	void setDefaults(std::function<QString()> dataFile, std::function<QString()> outDir) { _defData = dataFile; _defOut = outDir; }
	// project folders offered in the output list: (label, absolute folder); empty without a project
	void setFolderChoices(std::function<QList<QPair<QString, QString>>()> f) { _choices = f; }
	void addFiles(const QStringList& files);
	void setDataFile(const QString& f);
	void setOutputDir(const QString& d);
	bool start();                       // false when it cannot start (nothing to do, no data file, already running)
	QString outputDir() const;
	bool isRunning() const { return _running; }
	int failures() const { return _failed; }
signals:
	void statusMessage(const QString& text);
	void finished(int failures);        // -1 = the data file could not be loaded
public slots:
	void refreshDefaults();             // fills the data file and the output folder when empty
protected:
	void dragEnterEvent(QDragEnterEvent* e) override;
	void dropEvent(QDropEvent* e) override;
private:
	void setRunning(bool on);
	void addFolder(const QString& dir);
	void updateButtons();
	QTreeWidgetItem* rowFor(const QString& file) const;

	QComboBox* _pick = nullptr;
	std::function<QList<QPair<QString, QString>>()> _choices;
	QLineEdit *_data = nullptr, *_out = nullptr;
	QListWidget* _list = nullptr;
	QCheckBox *_ns = nullptr, *_over = nullptr;
	QPushButton *_run = nullptr, *_remove = nullptr, *_clear = nullptr;
	QProgressBar* _bar = nullptr;
	QLabel* _summary = nullptr;
	QTreeWidget* _results = nullptr;
	bool _running = false;
	int _failed = 0, _done = 0, _total = 0;
	std::function<QString()> _defData, _defOut;
};
