#pragma once
#include <QMainWindow>

class QListWidget;
class QStackedWidget;
class QMenu;
class BuildPage;
class ViewPage;
class XmlEditorPage;
class DocsPage;

class MainWindow : public QMainWindow
{
	Q_OBJECT
public:
	MainWindow();
	BuildPage* buildPage() const { return _build; }
	ViewPage* viewPage() const { return _view; }
	void showView();
	void showXml();
	void showDocs();
	DocsPage* docsPage() const { return _docs; }
	XmlEditorPage* xmlPage() const { return _xml; }
	bool loadProfile(const QString& file);   // used for the command line (--profile)

protected:
	void closeEvent(QCloseEvent* e) override;

private slots:
	void openProfile();
	void saveProfile();
	void saveProfileAs();
	void about();

private:
	void addRecent(const QString& file);
	void rebuildRecentMenu();
	void loadLastSettings();
	void saveLastSettings();
	void updateTitle();

	QListWidget* _nav;
	QStackedWidget* _stack;
	BuildPage* _build;
	ViewPage* _view;
	XmlEditorPage* _xml;
	DocsPage* _docs;
	QMenu* _recentMenu;
	QString _profileFile;
	bool _dirty = false;
};
