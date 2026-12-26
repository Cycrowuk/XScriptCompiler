#pragma once
#include <QWidget>
#include <functional>
#include <memory>

namespace bridge { struct DataSnapshot; }
class QLabel;
class QLineEdit;
class QTabWidget;
class QTreeWidget;
class QCheckBox;
class QComboBox;
class QTableWidget;
class QTextBrowser;
class QSplitter;

// One browsable list: a table on the left/top and an HTML detail pane. Rows are filtered by the search text plus an optional extra predicate.
class TableTab : public QWidget
{
	Q_OBJECT
public:
	explicit TableTab(QWidget* parent = nullptr);
	void setData(const QStringList& headers, const QList<QStringList>& rows, const QStringList& details);
	void setExtraFilter(std::function<bool(int row)> f) { _extra = f; }
	void applyFilter(const QString& text);
	int visibleCount() const;
	int totalCount() const;
	void setColumnWidths(const QList<int>& w);
	void selectFirst();
	QTableWidget* table() const { return _table; }
	QSplitter* splitter() const { return _split; }
private:
	QTableWidget* _table;
	QTextBrowser* _detail;
	QSplitter* _split;
	QStringList _details;
	QStringList _haystack;
	QString _text;
	std::function<bool(int)> _extra;
};

class ViewPage : public QWidget
{
	Q_OBJECT
public:
	explicit ViewPage(QWidget* parent = nullptr);
	~ViewPage() override;
	bool loadFile(const QString& file, bool quiet = false);
	QString currentFile() const { return _file; }
	std::shared_ptr<const bridge::DataSnapshot> snapshot() const { return _snap; }
	void setCurrentTab(const QString& name);
	void setSearch(const QString& text);
signals:
	void statusMessage(const QString& text);
	void fileLoaded(const QString& file);
	void snapshotChanged();
private slots:
	void browse();
	void refilter();
private:
	void populate();
	void updateCounts();

	QString _file;
	std::shared_ptr<bridge::DataSnapshot> _snap;
	QLabel* _fileLabel;
	QLabel* _info;
	QLineEdit* _search;
	QTabWidget* _tabs;
	QTreeWidget* _catTree;
	QComboBox* _kind;
	QCheckBox* _internal;
	TableTab *_cmds, *_consts, *_props, *_scripts, *_types, *_wares, *_pardefs, *_macros;
	QList<TableTab*> _all;
	int _selCategory = -1;     // -1 = all, 0 = uncategorised
};
