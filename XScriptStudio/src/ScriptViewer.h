#pragma once
// Shows a compiled script (.xml or .pck): the game's own source text rendered with colours, and the raw XML.
#include <QString>

class QWidget;
class QTabWidget;
class QLabel;
class QVBoxLayout;

namespace scriptviewer
{
	// false (with an error message) when the file could not be read or is not a compiled script
	bool show(QWidget* parent, const QString& file, QString* error = nullptr);
	// the <sourcetext> of a compiled script as coloured HTML (line numbers included); empty when there is none
	QString sourceTextHtml(const QString& xml);
	// the Script / XML tabs for a file (parent may be null); null with an error message when it cannot be shown
	QTabWidget* createView(QWidget* parent, const QString& file, QString* error);
}

// the Tools window page: shows one compiled script at a time; accepts a file dropped on it
#include <QWidget>
class ScriptViewPage : public QWidget
{
public:
	explicit ScriptViewPage(QWidget* parent = nullptr);
	bool open(const QString& file);
protected:
	void dragEnterEvent(QDragEnterEvent* e) override;
	void dropEvent(QDropEvent* e) override;
private:
	QLabel* _path = nullptr;
	QLabel* _hint = nullptr;
	QVBoxLayout* _view = nullptr;
	QTabWidget* _tabs = nullptr;
};
