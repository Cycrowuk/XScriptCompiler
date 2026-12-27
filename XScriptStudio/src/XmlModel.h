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

// Applies an XML patch file to a game data XML. The patch is itself XML:
//   <XScriptPatch>
//     <set path="Races/Race[@id=15]" code="Guilds" name="Guilds"/>         set attributes (and text="..." for the element text)
//     <add path="Races"> <Race id="20" .../> </add>                        append children to the element(s) found
//     <add path="Races/Race[@id=19]" where="after"> <Race .../> </add>    where = start | end (default) | before | after
//     <replace path="Races/Race[@id=16]"> <Race .../> </replace>           replace the element with the children
//     <remove path="Races/Race[@id=17]"/>                                  remove the element(s)
//   </XScriptPatch>
// A path is slash separated element names starting below the root element; a step may carry filters: Name[@attr=value] (several allowed)
// or Name[n] (the n-th match, 1 based). * matches any element name.
namespace xmlpatch
{
	struct Result
	{
		bool ok = false;
		QString error;          // why it failed (bad XML / unknown root)
		int applied = 0;        // operations that changed something
		int unmatched = 0;      // operations whose path found nothing
		QStringList log;        // one line per problem
	};
	Result apply(const QByteArray& base, const QByteArray& patch, QByteArray* out);
	QByteArray templateText();  // an example patch file

	// Builds a patch from a base XML and a complete modified XML. Every difference is one Change (one patch operation), so a caller can
	// leave some out and still assemble() a patch from the rest. Elements are matched by an identifying attribute (id, name, code ...),
	// or by position when there is none. Moved elements (order changes) are not detected.
	struct Change
	{
		enum Kind { Set, Add, Remove, Replace };
		Kind kind = Set;
		QString path;      // the element that is changed (for Add: where it goes)
		QString summary;   // one line for a list
		QString detail;    // what exactly changes
		std::shared_ptr<XNode> op;   // the patch operation element
	};
	struct DiffResult
	{
		bool ok = false;
		QString error;
		QList<Change> changes;
		bool exact = false;   // applying all the changes to the base gives the modified file
	};
	DiffResult diff(const QByteArray& base, const QByteArray& modified);
	QByteArray assemble(const QList<Change>& changes, const QString& comment = QString());   // the patch file text
	bool equivalent(const QByteArray& a, const QByteArray& b, QString* firstDifference = nullptr);   // same elements, attributes and text (comments and layout ignored)
}
