#include "XmlModel.h"
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QBuffer>
#include <QHash>
#include <QSet>
#include <QRegularExpression>
#include <algorithm>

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

namespace xmlpatch
{
namespace
{
	struct Step { QString name; QList<QPair<QString, QString>> filters; int index = 0; };

	bool parsePath(const QString& path, QList<Step>& steps, QString* err)
	{
		QString p = path.trimmed();
		while (p.startsWith('/')) p.remove(0, 1);
		int i = 0;
		while (i < p.size())
		{
			Step st;
			int j = i;
			while (j < p.size() && p[j] != '/' && p[j] != '[') ++j;
			st.name = p.mid(i, j - i).trimmed();
			if (st.name.isEmpty()) { if (err) *err = QObject::tr("empty step in the path"); return false; }
			while (j < p.size() && p[j] == '[')
			{
				const int k = p.indexOf(']', j);
				if (k < 0) { if (err) *err = QObject::tr("missing ] in the path"); return false; }
				QString f = p.mid(j + 1, k - j - 1).trimmed();
				if (f.startsWith('@'))
				{
					const int eq = f.indexOf('=');
					if (eq < 0) { if (err) *err = QObject::tr("filter %1 needs a value").arg(f); return false; }
					QString v = f.mid(eq + 1).trimmed();
					if (v.size() >= 2 && ((v[0] == '\'' && v.endsWith('\'')) || (v[0] == '"' && v.endsWith('"')))) v = v.mid(1, v.size() - 2);
					st.filters.append({ f.mid(1, eq - 1).trimmed(), v });
				}
				else { bool ok = false; st.index = f.toInt(&ok); if (!ok || st.index < 1) { if (err) *err = QObject::tr("bad filter [%1]").arg(f); return false; } }
				j = k + 1;
			}
			steps.append(st);
			if (j < p.size() && p[j] == '/') ++j;
			i = j;
		}
		return !steps.isEmpty();
	}

	QList<XNode*> find(XNode* root, const QString& path, QString* err)
	{
		QList<Step> steps;
		if (!parsePath(path, steps, err)) return {};
		QList<XNode*> cur{ root };
		int first = 0;
		if (steps[0].name == root->name && steps[0].filters.isEmpty() && steps[0].index == 0) first = 1;   // the root may be named
		for (int s = first; s < steps.size(); ++s)
		{
			QList<XNode*> next;
			for (XNode* n : cur)
			{
				int count = 0;
				for (const auto& k : n->kids)
				{
					if (k->kind != XNode::Element) continue;
					if (steps[s].name != "*" && k->name != steps[s].name) continue;
					bool ok = true;
					for (const auto& f : steps[s].filters) if (k->attr(f.first) != f.second) ok = false;
					if (!ok) continue;
					++count;
					if (steps[s].index && count != steps[s].index) continue;
					next << k.get();
				}
			}
			cur = next;
		}
		return cur;
	}

	void addClones(const XNode& op, XNode* parent, int at)
	{
		for (const auto& k : op.kids)
		{
			if (k->kind != XNode::Element) continue;
			parent->add(k->clone(), at < 0 ? -1 : at++);
		}
	}
}

Result apply(const QByteArray& base, const QByteArray& patch, QByteArray* out)
{
	Result r;
	XmlDoc b, p;
	QString e;
	if (!b.parse(base, &e)) { r.error = QObject::tr("The base XML could not be read: %1").arg(e); return r; }
	if (!p.parse(patch, &e)) { r.error = QObject::tr("The patch file could not be read: %1").arg(e); return r; }
	if (!b.root || !p.root || p.root->name != "XScriptPatch") { r.error = QObject::tr("The patch file must start with <XScriptPatch>"); return r; }
	int n = 0;
	for (const auto& opPtr : p.root->kids)
	{
		const XNode& op = *opPtr;
		if (op.kind != XNode::Element) continue;
		++n;
		const QString opName = op.name.toLower(), path = op.attr("path");
		const QString where = QStringLiteral("%1 #%2 (%3)").arg(op.name).arg(n).arg(path);
		if (path.isEmpty()) { r.log << QObject::tr("%1: missing path").arg(op.name); ++r.unmatched; continue; }
		QString perr;
		QList<XNode*> m = find(b.root.get(), path, &perr);
		if (!perr.isEmpty()) { r.log << QObject::tr("%1: %2").arg(where, perr); ++r.unmatched; continue; }
		if (m.isEmpty()) { r.log << QObject::tr("%1: nothing matches").arg(where); ++r.unmatched; continue; }
		if (opName == "set")
		{
			for (XNode* t : m)
			{
				for (const auto& a : op.attrs)
				{
					if (a.first == "path") continue;
					if (a.first == "text") t->text = a.second;
					else if (a.first == "unset")
					{
						const QStringList names = a.second.split(QRegularExpression("[,;\\s]+"), Qt::SkipEmptyParts);
						for (int i = t->attrs.size() - 1; i >= 0; --i) if (names.contains(t->attrs[i].first)) t->attrs.removeAt(i);
					}
					else t->setAttr(a.first, a.second);
				}
			}
		}
		else if (opName == "add" || opName == "append")
		{
			const QString w = op.attr("where").toLower();
			for (XNode* t : m)
			{
				if (w == "before" || w == "after")
				{
					if (!t->parent) continue;
					addClones(op, t->parent, t->indexInParent() + (w == "after" ? 1 : 0));
				}
				else addClones(op, t, w == "start" ? 0 : -1);
			}
		}
		else if (opName == "replace")
		{
			for (XNode* t : m)
			{
				if (!t->parent) { r.log << QObject::tr("%1: the root cannot be replaced").arg(where); continue; }
				XNode* par = t->parent;
				const int idx = t->indexInParent();
				par->take(idx);
				addClones(op, par, idx);
			}
		}
		else if (opName == "remove")
		{
			for (XNode* t : m)
			{
				if (!t->parent) { r.log << QObject::tr("%1: the root cannot be removed").arg(where); continue; }
				t->parent->take(t->indexInParent());
			}
		}
		else { r.log << QObject::tr("%1: unknown operation").arg(op.name); ++r.unmatched; continue; }
		++r.applied;
	}
	if (out) *out = b.serialize();
	r.ok = true;
	return r;
}

QByteArray templateText()
{
	return QByteArray(
		"<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
		"<!-- Patch for the game data XML. It is applied to the base file whenever the data is built, and the result is the XML the compiler uses.\n"
		"     Paths start below the root element: Name, Name[@attr=value], Name[n] (n-th match), * (any name), separated by /.\n"
		"     Operations: set (changes attributes, text=\"...\" sets the text, unset=\"a,b\" removes attributes), add (where=start|end|before|after), replace, remove. -->\n"
		"<XScriptPatch>\n"
		"\t<!-- change the attributes of an existing entry -->\n"
		"\t<!-- <set path=\"Races/Race[@id=15]\" code=\"Guilds\" name=\"Guilds\" description=\"The Guilds race\"/> -->\n"
		"\n"
		"\t<!-- add a new entry at the end of Races -->\n"
		"\t<!-- <add path=\"Races\"><Race id=\"20\" code=\"MyRace\" name=\"My race\" description=\"\"/></add> -->\n"
		"\n"
		"\t<!-- add after / before another entry -->\n"
		"\t<!-- <add path=\"Races/Race[@id=19]\" where=\"after\"><Race id=\"21\" code=\"Other\" name=\"Other\" description=\"\"/></add> -->\n"
		"\n"
		"\t<!-- replace or remove an entry -->\n"
		"\t<!-- <replace path=\"Races/Race[@id=16]\"><Race id=\"16\" code=\"SpareRace2\" name=\"Spare\" description=\"\"/></replace> -->\n"
		"\t<!-- <remove path=\"Races/Race[@id=17]\"/> -->\n"
		"</XScriptPatch>\n");
}

namespace
{
	const char* kKeyAttrs[] = { "id", "name", "code", "keyword", "pardef", "value", "type", "namespace", "short", "file" };

	QString quoteValue(const QString& v)
	{
		static const QRegularExpression plain("^[A-Za-z0-9_.\\-]+$");
		if (plain.match(v).hasMatch()) return v;
		return v.contains('\'') ? "\"" + v + "\"" : "'" + v + "'";
	}
	bool keyable(const QString& v) { return !v.isEmpty() && !v.contains(']') && !(v.contains('\'') && v.contains('"')) && v == v.trimmed(); }

	QList<XNode*> elems(const XNode& n, const QString& name = QString())
	{
		QList<XNode*> r;
		for (const auto& k : n.kids) if (k->kind == XNode::Element && (name.isEmpty() || k->name == name)) r << k.get();
		return r;
	}

	// the attribute that identifies the elements of one name below a parent, in both documents: the one that pairs up the most
	// elements by a value that is unique on both sides ("" = pair them by position)
	QString pickKey(const QList<XNode*>& a, const QList<XNode*>& b)
	{
		QString best;
		int bestCount = 0;
		for (const char* k : kKeyAttrs)
		{
			const QString key = QString::fromLatin1(k);
			QHash<QString, int> ca, cb;
			for (XNode* n : a) { const QString v = n->attr(key); if (keyable(v)) ca[v]++; }
			for (XNode* n : b) { const QString v = n->attr(key); if (keyable(v)) cb[v]++; }
			int count = 0;
			for (auto it = ca.begin(); it != ca.end(); ++it) if (it.value() == 1 && cb.value(it.key()) == 1) ++count;
			if (count > bestCount) { bestCount = count; best = key; }
		}
		// a key that only pairs up a few of the elements is a coincidence: then the position is the better identity
		if (bestCount * 10 < qMax(a.size(), b.size()) * 7) return QString();
		return best;
	}

	QString label(const XNode& n)   // "Race id=40"
	{
		for (const char* k : kKeyAttrs) { const QString v = n.attr(QString::fromLatin1(k)); if (!v.isEmpty()) return QStringLiteral("%1 %2=%3").arg(n.name, QString::fromLatin1(k), v); }
		return n.name;
	}

	QString shortNode(const XNode& n)
	{
		QString s = "<" + n.name;
		int shown = 0;
		for (const auto& a : n.attrs) { if (shown++ >= 3) { s += " ..."; break; } s += " " + a.first + "=\"" + a.second.left(30) + "\""; }
		s += n.kids.empty() ? "/>" : ">";
		return s;
	}

	void canon(const XNode& n, QString& s);
	bool reserved(const QString& a) { return a == "path" || a == "text" || a == "unset" || a == "where"; }

	struct Differ
	{
		QList<Change>* out;
		QString rootName;

		std::shared_ptr<XNode> makeOp(const QString& name, const QString& path)
		{
			auto op = std::make_shared<XNode>();
			op->name = name;
			op->setAttr("path", path);
			return op;
		}
		static QString join(const QString& parent, const QString& step) { return parent.isEmpty() ? step : parent + "/" + step; }

		void diffNode(const XNode& b, const XNode& m, const QString& path)   // path "" = the root
		{
			const QString shown = path.isEmpty() ? rootName : path;
			// attributes and text
			QStringList changed, removed, notes;
			bool conflict = false;
			for (const auto& a : m.attrs)
				if (!b.attrs.contains(a)) { changed << a.first; if (reserved(a.first)) conflict = true; const QString o = b.attr(a.first); notes << (b.attrs.isEmpty() || o.isNull() || !hasAttr(b, a.first) ? QObject::tr("%1: added \"%2\"").arg(a.first, a.second) : QObject::tr("%1: \"%2\" -> \"%3\"").arg(a.first, o, a.second)); }
			for (const auto& a : b.attrs) if (!hasAttr(m, a.first)) { removed << a.first; notes << QObject::tr("%1: removed (was \"%2\")").arg(a.first, a.second); if (reserved(a.first)) conflict = true; }
			const bool textChanged = b.text != m.text;
			if (textChanged) notes << QObject::tr("text: \"%1\" -> \"%2\"").arg(b.text.left(60), m.text.left(60));
			if (conflict)
			{
				// an attribute named like a patch keyword cannot go into a set: replace the element as a whole
				Change c; c.kind = Change::Replace; c.path = shown;
				c.summary = QObject::tr("Replace %1").arg(shown);
				c.detail = notes.join("\n");
				c.op = makeOp("replace", shown);
				c.op->add(m.clone());
				out->append(c);
				return;
			}
			if (!changed.isEmpty() || !removed.isEmpty() || textChanged)
			{
				Change c; c.kind = Change::Set; c.path = shown;
				c.summary = QObject::tr("Change %1").arg(shown);
				c.detail = notes.join("\n");
				c.op = makeOp("set", shown);
				for (const auto& a : m.attrs) if (changed.contains(a.first)) c.op->setAttr(a.first, a.second);
				if (textChanged) c.op->setAttr("text", m.text);
				if (!removed.isEmpty()) c.op->setAttr("unset", removed.join(","));
				out->append(c);
			}
			// children, group by element name (in the order the names appear in the modified file, then names only in the base)
			const QList<XNode*> bk = elems(b), mk = elems(m);
			QStringList names;
			for (XNode* n : mk) if (!names.contains(n->name)) names << n->name;
			for (XNode* n : bk) if (!names.contains(n->name)) names << n->name;

			QHash<XNode*, XNode*> matchOfM;   // modified child -> base child
			QHash<XNode*, QString> stepOfB;   // base child -> its path step
			QList<XNode*> removedB;
			for (const QString& nm : names)
			{
				const QList<XNode*> gb = elems(b, nm), gm = elems(m, nm);
				const QString key = pickKey(gb, gm);
				const bool single = gb.size() == 1;
				if (!key.isEmpty())
				{
					QHash<QString, int> ca, cb;
					for (XNode* n : gb) ca[n->attr(key)]++;
					for (XNode* n : gm) cb[n->attr(key)]++;
					QHash<QString, XNode*> byKey;
					for (int i = 0; i < gb.size(); ++i)
					{
						XNode* n = gb[i];
						const QString v = n->attr(key);
						const bool unique = keyable(v) && ca.value(v) == 1;
						if (unique) byKey.insert(v, n);
						stepOfB.insert(n, single ? nm : unique ? QStringLiteral("%1[@%2=%3]").arg(nm, key, quoteValue(v)) : QStringLiteral("%1[%2]").arg(nm).arg(i + 1));
					}
					for (XNode* n : gm)
					{
						const QString v = n->attr(key);
						if (!keyable(v) || cb.value(v) != 1) continue;
						if (XNode* hit = byKey.value(v)) matchOfM.insert(n, hit);
					}
					// entries without a usable key (duplicates, missing): pair the ones that are identical on both sides
					QHash<QString, QList<XNode*>> leftB;
					QSet<XNode*> usedB;
					for (auto it = matchOfM.begin(); it != matchOfM.end(); ++it) usedB.insert(it.value());
					for (XNode* n : gb) if (!usedB.contains(n)) { QString c; canon(*n, c); leftB[c].append(n); }
					for (XNode* n : gm)
					{
						if (matchOfM.contains(n)) continue;
						QString c; canon(*n, c);
						QList<XNode*>& l = leftB[c];
						if (!l.isEmpty()) matchOfM.insert(n, l.takeFirst());
					}
				}
				else
				{
					for (int i = 0; i < gb.size(); ++i) { stepOfB.insert(gb[i], single ? nm : QStringLiteral("%1[%2]").arg(nm).arg(i + 1)); if (i < gm.size()) matchOfM.insert(gm[i], gb[i]); }
				}
			}
			QSet<XNode*> matchedB;
			for (auto it = matchOfM.begin(); it != matchOfM.end(); ++it) matchedB.insert(it.value());
			for (XNode* n : bk) if (!matchedB.contains(n)) removedB << n;

			// 1. modified entries that exist in both
			for (XNode* n : mk) if (XNode* hit = matchOfM.value(n)) diffNode(*hit, *n, join(path, stepOfB.value(hit)));
			// 2. removed entries (last first, so a position stays valid)
			for (int i = removedB.size() - 1; i >= 0; --i)
			{
				XNode* n = removedB[i];
				const QString p = join(path, stepOfB.value(n));
				Change c; c.kind = Change::Remove; c.path = p;
				c.summary = QObject::tr("Remove %1").arg(p);
				c.detail = shortNode(*n) + (n->kids.empty() ? QString() : QObject::tr("  (with %1 child element(s))").arg(n->kids.size()));
				c.op = makeOp("remove", p);
				out->append(c);
			}
			// 3. new entries, a run of neighbours at a time
			for (int i = 0; i < mk.size();)
			{
				if (matchOfM.contains(mk[i])) { ++i; continue; }
				int j = i;
				while (j < mk.size() && !matchOfM.contains(mk[j])) ++j;
				QString where, target;
				if (j >= mk.size()) { where = "end"; target = shown; }   // at the end of the parent
				else if (i == 0) { where = "before"; target = join(path, stepOfB.value(matchOfM.value(mk[j]))); }
				else { where = "after"; target = join(path, stepOfB.value(matchOfM.value(mk[i - 1]))); }
				Change c; c.kind = Change::Add; c.path = target;
				QStringList what;
				for (int k = i; k < j; ++k) what << shortNode(*mk[k]);
				c.summary = j - i == 1 ? QObject::tr("Add %1 to %2").arg(label(*mk[i]), shown) : QObject::tr("Add %1 entries to %2").arg(j - i).arg(shown);
				c.detail = what.join("\n") + (where == "end" ? QString() : QObject::tr("\n(%1 %2)").arg(where == "after" ? QObject::tr("after") : QObject::tr("before"), target));
				c.op = makeOp("add", target);
				if (where != "end") c.op->setAttr("where", where);
				for (int k = i; k < j; ++k) c.op->add(mk[k]->clone());
				out->append(c);
				i = j;
			}
		}
		static bool hasAttr(const XNode& n, const QString& a) { for (const auto& p : n.attrs) if (p.first == a) return true; return false; }
	};

	void canon(const XNode& n, QString& s)
	{
		s += "<" + n.name;
		QList<QPair<QString, QString>> a = n.attrs;
		std::sort(a.begin(), a.end());
		for (const auto& p : a) s += " " + p.first + "=\"" + p.second + "\"";
		s += ">" + n.text.trimmed();
		for (const auto& k : n.kids) if (k->kind == XNode::Element) canon(*k, s);
		s += "</>";
	}
	void firstDiff(const XNode& a, const XNode& b, const QString& path, QString* out)
	{
		if (!out || !out->isEmpty()) return;
		QString ca, cb;
		canon(a, ca); canon(b, cb);
		if (ca == cb) return;
		const QList<XNode*> ka = elems(a), kb = elems(b);
		if (a.name != b.name) { *out = path; return; }
		QString sa, sb;
		if (ka.size() != kb.size()) { *out = QObject::tr("%1 (number of child elements differs: %2 / %3)").arg(path).arg(ka.size()).arg(kb.size()); return; }
		bool own = true;
		{
			QString oa = "<" + a.name, ob = "<" + b.name;
			QList<QPair<QString, QString>> x = a.attrs, y = b.attrs; std::sort(x.begin(), x.end()); std::sort(y.begin(), y.end());
			own = (x == y) && a.text.trimmed() == b.text.trimmed();
		}
		if (!own) { *out = path; return; }
		for (int i = 0; i < ka.size(); ++i) { firstDiff(*ka[i], *kb[i], path + "/" + ka[i]->name + QString("[%1]").arg(i + 1), out); if (!out->isEmpty()) return; }
		*out = path;
	}
}

DiffResult diff(const QByteArray& base, const QByteArray& modified)
{
	DiffResult r;
	XmlDoc b, m;
	QString e;
	if (!b.parse(base, &e)) { r.error = QObject::tr("The base XML could not be read: %1").arg(e); return r; }
	if (!m.parse(modified, &e)) { r.error = QObject::tr("The modified XML could not be read: %1").arg(e); return r; }
	if (!b.root || !m.root) { r.error = QObject::tr("An XML file is empty."); return r; }
	if (b.root->name != m.root->name) { r.error = QObject::tr("The root elements differ (<%1> and <%2>); these are not versions of the same file.").arg(b.root->name, m.root->name); return r; }
	Differ d;
	d.out = &r.changes;
	d.rootName = b.root->name;
	d.diffNode(*b.root, *m.root, QString());
	// check the result: base + all changes must give the modified file
	QByteArray patched;
	const Result ar = apply(base, assemble(r.changes), &patched);
	r.exact = ar.ok && ar.unmatched == 0 && equivalent(patched, modified);
	r.ok = true;
	return r;
}

QByteArray assemble(const QList<Change>& changes, const QString& comment)
{
	XmlDoc d;
	d.root = std::make_unique<XNode>();
	d.root->name = "XScriptPatch";
	if (!comment.isEmpty())
	{
		auto c = std::make_unique<XNode>();
		c->kind = XNode::Comment;
		c->text = " " + comment + " ";
		d.root->add(std::move(c));
	}
	for (const Change& c : changes) if (c.op) d.root->add(c.op->clone());
	return d.serialize();
}

bool equivalent(const QByteArray& a, const QByteArray& b, QString* first)
{
	XmlDoc x, y;
	QString e;
	if (!x.parse(a, &e) || !y.parse(b, &e) || !x.root || !y.root) { if (first) *first = e; return false; }
	QString ca, cb;
	canon(*x.root, ca); canon(*y.root, cb);
	if (ca == cb) return true;
	if (first) { first->clear(); firstDiff(*x.root, *y.root, x.root->name, first); }
	return false;
}
}
