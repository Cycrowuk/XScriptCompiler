#include "XmlModel.h"
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QBuffer>

QString XNode::attr(const QString& n) const
{
	for (const auto& a : attrs) if (a.first == n) return a.second;
	return QString();
}
void XNode::setAttr(const QString& n, const QString& v)
{
	for (auto& a : attrs) if (a.first == n) { a.second = v; return; }
	attrs.append({ n, v });
}
int XNode::indexInParent() const
{
	if (!parent) return 0;
	for (size_t i = 0; i < parent->kids.size(); i++) if (parent->kids[i].get() == this) return static_cast<int>(i);
	return 0;
}
std::unique_ptr<XNode> XNode::clone() const
{
	auto c = std::make_unique<XNode>();
	c->kind = kind; c->name = name; c->attrs = attrs; c->text = text;
	for (const auto& k : kids) { auto kc = k->clone(); kc->parent = c.get(); c->kids.push_back(std::move(kc)); }
	return c;
}
XNode* XNode::add(std::unique_ptr<XNode> n, int at)
{
	n->parent = this;
	XNode* p = n.get();
	if (at < 0 || at >= static_cast<int>(kids.size())) kids.push_back(std::move(n));
	else kids.insert(kids.begin() + at, std::move(n));
	return p;
}
std::unique_ptr<XNode> XNode::take(int index)
{
	auto n = std::move(kids[index]);
	kids.erase(kids.begin() + index);
	n->parent = nullptr;
	return n;
}

bool XmlDoc::parse(const QByteArray& data, QString* error)
{
	QXmlStreamReader r(data);
	std::unique_ptr<XNode> top;
	XNode* cur = nullptr;
	QString pendingText;
	while (!r.atEnd())
	{
		switch (r.readNext())
		{
		case QXmlStreamReader::StartElement:
		{
			auto n = std::make_unique<XNode>();
			n->name = r.name().toString();
			for (const auto& a : r.attributes()) n->attrs.append({ a.name().toString(), a.value().toString() });
			XNode* p = n.get();
			if (!cur) { if (top) { if (error) *error = "More than one root element"; return false; } n->parent = nullptr; top = std::move(n); }
			else cur->add(std::move(n));
			cur = p;
			pendingText.clear();
			break;
		}
		case QXmlStreamReader::EndElement:
			if (cur) { if (cur->kids.empty() && !pendingText.trimmed().isEmpty()) cur->text = pendingText.trimmed(); cur = cur->parent; }
			pendingText.clear();
			break;
		case QXmlStreamReader::Characters:
			if (!r.isWhitespace() || (cur && cur->kids.empty())) pendingText += r.text().toString();
			break;
		case QXmlStreamReader::Comment:
			if (cur) { auto c = std::make_unique<XNode>(); c->kind = XNode::Comment; c->text = r.text().toString(); cur->add(std::move(c)); }
			break;
		default: break;
		}
	}
	if (r.hasError()) { if (error) *error = QString("line %1: %2").arg(r.lineNumber()).arg(r.errorString()); return false; }
	if (!top) { if (error) *error = "No root element"; return false; }
	root = std::move(top);
	return true;
}

static void writeNode(QXmlStreamWriter& w, const XNode& n)
{
	if (n.kind == XNode::Comment) { w.writeComment(n.text); return; }
	w.writeStartElement(n.name);
	for (const auto& a : n.attrs) w.writeAttribute(a.first, a.second);
	if (!n.text.isEmpty() && n.kids.empty()) w.writeCharacters(n.text);
	for (const auto& k : n.kids) writeNode(w, *k);
	w.writeEndElement();
}

QByteArray XmlDoc::serialize() const
{
	QByteArray out;
	if (!root) return out;
	QBuffer buf(&out);
	buf.open(QIODevice::WriteOnly);
	QXmlStreamWriter w(&buf);
	w.setAutoFormatting(true);
	w.setAutoFormattingIndent(-1);   // one tab per level
	w.writeStartDocument();
	writeNode(w, *root);
	w.writeEndDocument();
	out.append('\n');
	return out;
}

QString XmlDoc::label(const XNode& n)
{
	if (n.kind == XNode::Comment) return "# " + n.text.trimmed().left(80).replace('\n', ' ');
	static const char* keys[] = { "id", "name", "keyword", "code", "value", "namespace", "alias" };
	QString s = n.name;
	int shown = 0;
	for (const char* k : keys)
	{
		QString v = n.attr(k);
		if (!v.isEmpty() && shown < 2) { s += "  " + v; shown++; }
	}
	if (!n.kids.empty()) s += QString("  (%1)").arg(n.kids.size());
	else if (!n.text.isEmpty()) s += "  " + n.text.left(40).replace('\n', ' ');
	return s;
}
