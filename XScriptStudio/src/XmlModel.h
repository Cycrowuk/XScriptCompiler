#pragma once
// A small editable XML tree (elements, attributes, text and comments) that round-trips the game data XML.
// Whitespace between elements is not kept (the writer re-indents with tabs); comments are.
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <memory>
#include <vector>

struct XNode
{
	enum Kind { Element, Comment };
	Kind kind = Element;
	QString name;                           // element name (empty for comments)
	QList<QPair<QString, QString>> attrs;   // in file order
	QString text;                           // element text, or the comment text
	std::vector<std::unique_ptr<XNode>> kids;
	XNode* parent = nullptr;

	QString attr(const QString& n) const;
	void setAttr(const QString& n, const QString& v);
	int indexInParent() const;
	std::unique_ptr<XNode> clone() const;
	XNode* add(std::unique_ptr<XNode> n, int at = -1);
	std::unique_ptr<XNode> take(int index);   // detach a child
};

class XmlDoc
{
public:
	std::unique_ptr<XNode> root;
	bool parse(const QByteArray& data, QString* error);
	QByteArray serialize() const;
	static QString label(const XNode& n);     // text shown in the tree
};
