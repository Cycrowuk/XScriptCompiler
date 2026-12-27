#pragma once
#include "XmlModel.h"
#include <QWidget>
#include <functional>

class QLineEdit;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

// Builds an XML patch (see xmlpatch in XmlModel.h) by comparing a complete, modified game XML with the base game XML.
// The differences are listed with a check box each, and the patch is generated from the ticked ones.
class PatchPage : public QWidget
{
	Q_OBJECT
public:
	explicit PatchPage(QWidget* parent = nullptr);
	void setBaseProvider(std::function<QString()> f) { _baseProvider = f; }   // the project's base game XML
	void setProjectFolder(const QString& dir) { _folder = dir; }
	void setProjectAvailable(bool on);
	bool compare(const QString& baseFile, const QString& modifiedFile);       // fills the list; false = could not read
	QByteArray patchText() const;                                             // from the ticked changes
	int changeCount() const { return _changes.size(); }
signals:
	void statusMessage(const QString& text);
	void useAsProjectPatch(const QString& file);   // the patch was saved and should become the project's patch
public slots:
	void refreshBase();
private slots:
	void onCompare();
	void onItemChanged();
	void savePatch(bool useInProject);
private:
	void updatePreview();
	void setAllChecked(bool on);

	QLineEdit *_base = nullptr, *_modified = nullptr;
	QLabel* _summary = nullptr;
	QTreeWidget* _list = nullptr;
	QPlainTextEdit* _preview = nullptr;
	QPushButton *_btnSave = nullptr, *_btnUse = nullptr;
	QList<xmlpatch::Change> _changes;
	QString _baseFile, _modFile, _folder;
	bool _exact = false, _blockUpdate = false;
	std::function<QString()> _baseProvider;
};
