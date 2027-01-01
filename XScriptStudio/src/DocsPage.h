#pragma once
#include <QHash>
#include <QStringList>
#include <QWidget>
#include <memory>
#include <vector>

namespace bridge { struct DataSnapshot; }
class QLineEdit;
class QPushButton;
class QTextBrowser;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class QUrl;

// Browsable documentation: the language guide (bundled README) and a cross-linked command reference generated from the loaded data file.
class DocsPage : public QWidget
{
	Q_OBJECT
public:
	explicit DocsPage(QWidget* parent = nullptr);
	void setSnapshot(std::shared_ptr<const bridge::DataSnapshot> snap, const QString& file);
	void navigate(const QString& url, bool addHistory = true);   // e.g. "xs:page/overview", "xs:cmd/1028", "xs:guide/3"
	void search(const QString& text);
private slots:
	void onLink(const QUrl& url);
	void onNav(QTreeWidgetItem* it);
	void back();
	void forward();
	void runSearch();
private:
	struct GuideTopic { QString title; int level; QString body; };
	void loadGuide();
	void buildNav();
	QString css() const;
	void changeEvent(QEvent* e) override;
	bool _inRestyle = false;
	QString header(const QString& title, const QString& crumbs = QString()) const;
	QString pageOverview() const;
	QString pageCommand(int index) const;
	QString pageCategory(unsigned id) const;
	QString pageConstGroup(const QString& group) const;
	QString pageList(const QString& kind) const;
	QString pageSearch(const QString& q) const;
	QString cmdLink(int index) const;
	QString categoryCrumbs(unsigned id) const;
	void show(const QString& html, const QString& markdown = QString());

	std::shared_ptr<const bridge::DataSnapshot> _snap;
	QString _file;
	std::vector<GuideTopic> _guide;
	QHash<unsigned, int> _cmdById;
	QHash<unsigned, QList<int>> _cmdsByCategory;
	QHash<QString, QList<int>> _constsByGroup;
	QStringList _history;
	int _histPos = -1;
	QString _current;

	QLineEdit* _search;
	QTreeWidget* _nav;
	QTextBrowser* _view;
	QPushButton *_back, *_fwd;
	QTimer* _timer;
};
