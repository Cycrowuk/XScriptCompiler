#pragma once
#include "BuildSettings.h"
#include "XmlModel.h"
#include <QWidget>
#include <functional>

class QLineEdit;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

// Tree editor for the game data XML (x3fl.xml etc.): edit attributes and text, add / duplicate / delete / move elements,
// undo, search, and "Check" which runs the library's own loader on the edited data.
class XmlEditorPage : public QWidget
{
	Q_OBJECT
public:
	explicit XmlEditorPage(QWidget* parent = nullptr);
	bool loadFile(const QString& file);
	bool save();
	bool saveAs();
	bool maybeSave();                       // asks when there are unsaved changes; false = cancelled
	bool isModified() const { return _modified; }
	QString currentFile() const { return _file; }
	void setSettingsProvider(std::function<BuildSettings()> f) { _settings = f; }
	void setSearch(const QString& text);
	void selectPath(const QString& slashPath);   // e.g. "Functions/Function[3]" (for the command line)
signals:
	void statusMessage(const QString& text);
	void modifiedChanged(bool modified);
public slots:
	void browse();
	void undo();
	void redo();
	void check();
private slots:
	void onCurrentChanged();
	void onAttrChanged(int row, int col);
	void onTextChanged();
	void addAttr();
	void removeAttr();
	void addChild();
	void addSibling();
	void duplicateNode();
	void deleteNode();
	void moveUp();
	void moveDown();
	void applySearch();
	void showMenu(const QPoint& p);
private:
	XNode* nodeOf(QTreeWidgetItem* it) const;
	XNode* current() const;
	void rebuildTree(XNode* select = nullptr);
	QTreeWidgetItem* addItems(XNode* n, QTreeWidgetItem* parent);
	QTreeWidgetItem* findItem(XNode* n) const;
	void refreshLabel(XNode* n);
	void pushUndo();
	void restore(const QByteArray& state, const QList<int>& path);
	QList<int> pathOf(XNode* n) const;
	XNode* nodeAt(const QList<int>& path) const;
	void setModified(bool m);
	void insertNew(XNode* parent, int at, const QString& name, XNode* like);
	QStringList knownChildNames(XNode* parent) const;
	void updateButtons();
	void log(const QString& line, const QString& color = QString());

	XmlDoc _doc;
	QString _file;
	bool _modified = false;
	bool _loading = false;
	QList<QByteArray> _undo, _redo;
	XNode* _lastEdit = nullptr;   // coalesces consecutive text edits on one node
	std::function<BuildSettings()> _settings;

	QLabel* _fileLabel;
	QLineEdit* _search;
	QTreeWidget* _tree;
	QTableWidget* _attrs;
	QPlainTextEdit* _text;
	QPlainTextEdit* _log;
	QLabel* _pathLabel;
	QPushButton *_btnAddChild, *_btnAddSibling, *_btnDup, *_btnDel, *_btnUp, *_btnDown, *_btnAddAttr, *_btnDelAttr, *_btnUndo, *_btnRedo, *_btnSave, *_btnCheck;
};
