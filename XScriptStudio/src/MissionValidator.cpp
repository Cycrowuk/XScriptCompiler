#include "MissionValidator.h"
#include "LibBridge.h"
#include <QFile>
#include <QStringDecoder>
#include <QXmlStreamReader>
#include <QSet>

namespace missionvalidator
{
namespace
{
	// attributes that hold free text: brackets in them are ordinary characters
	bool isFreeText(const QString& n)
	{
		static const QSet<QString> s = { "comment", "description", "name", "title", "author", "text", "version", "date", "contact", "email", "url", "history", "content" };
		return s.contains(n.toLower());
	}

	struct Scanner
	{
		const QString& t;
		int i = 0, line = 1, col = 1;
		explicit Scanner(const QString& s) : t(s) {}
		bool atEnd() const { return i >= t.size(); }
		QChar cur() const { return t.at(i); }
		void adv() { if (t.at(i) == '\n') { ++line; col = 1; } else ++col; ++i; }
		bool looking(const char* s) const { return t.mid(i, int(strlen(s))) == QLatin1String(s); }
		void skipPast(const char* s) { while (!atEnd() && !looking(s)) adv(); for (size_t k = 0; k < strlen(s) && !atEnd(); ++k) adv(); }
		void ws() { while (!atEnd() && cur().isSpace()) adv(); }
	};

	void checkBrackets(const QString& value, int vline, int vcol, const QString& element, const QString& attr, QList<Issue>& out)
	{
		if (!value.contains('{') && !value.contains('}') && !value.trimmed().startsWith('(')) return;
		struct Open { QChar c; int line, col; };
		QList<Open> st;
		int line = vline, col = vcol;
		bool reported = false;
		auto where = [&] { return QStringLiteral("<%1 %2=\"...\">").arg(element, attr); };
		for (int k = 0; k < value.size(); ++k)
		{
			const QChar c = value[k];
			if (c == '\n') { ++line; col = 1; continue; }
			if (c == '(' || c == '{' || c == '[') st.append({ c, line, col });
			else if (c == ')' || c == '}' || c == ']')
			{
				const QChar want = c == ')' ? '(' : c == '}' ? '{' : '[';
				if (st.isEmpty())
				{
					out.append({ true, line, col, QObject::tr("Unmatched '%1' in %2 - there is no '%3' before it").arg(c).arg(where()).arg(want) });
					reported = true; break;
				}
				if (st.last().c != want)
				{
					const QChar need = st.last().c == '(' ? ')' : st.last().c == '{' ? '}' : ']';
					out.append({ true, line, col, QObject::tr("Mismatched '%1' in %2 - expected '%3' to close the '%4' at column %5").arg(c).arg(where()).arg(need).arg(st.last().c).arg(st.last().col) });
					reported = true; break;
				}
				st.removeLast();
				if (c == '}' && k > 0 && value[k - 1] == '{')
					out.append({ false, line, col - 1, QObject::tr("Empty {} in %1").arg(where()) });
			}
			++col;
		}
		if (!reported && !st.isEmpty())
		{
			const Open& o = st.last();
			const QChar need = o.c == '(' ? ')' : o.c == '{' ? '}' : ']';
			out.append({ true, o.line, o.col, QObject::tr("Unclosed '%1' in %2 - missing '%3'").arg(o.c).arg(where()).arg(need) });
		}
	}

	// walks the tags and checks the attribute values; stops quietly at anything it cannot read (the XML parser reports that)
	void scanAttributes(const QString& text, QList<Issue>& out)
	{
		Scanner s(text);
		while (!s.atEnd())
		{
			if (s.cur() != '<') { s.adv(); continue; }
			if (s.looking("<!--")) { s.skipPast("-->"); continue; }
			if (s.looking("<![CDATA[")) { s.skipPast("]]>"); continue; }
			if (s.looking("<?")) { s.skipPast("?>"); continue; }
			if (s.looking("<!")) { s.skipPast(">"); continue; }
			s.adv();
			if (!s.atEnd() && s.cur() == '/') { s.skipPast(">"); continue; }
			QString el;
			while (!s.atEnd() && !s.cur().isSpace() && s.cur() != '>' && s.cur() != '/') { el += s.cur(); s.adv(); }
			for (;;)
			{
				s.ws();
				if (s.atEnd()) return;
				if (s.cur() == '>') { s.adv(); break; }
				if (s.cur() == '/') { s.adv(); continue; }
				QString an;
				while (!s.atEnd() && !s.cur().isSpace() && s.cur() != '=' && s.cur() != '>' && s.cur() != '/') { an += s.cur(); s.adv(); }
				s.ws();
				if (s.atEnd() || s.cur() != '=') return;
				s.adv(); s.ws();
				if (s.atEnd() || (s.cur() != '"' && s.cur() != '\'')) return;
				const QChar q = s.cur();
				s.adv();
				const int vl = s.line, vc = s.col;
				QString v;
				while (!s.atEnd() && s.cur() != q) { v += s.cur(); s.adv(); }
				if (s.atEnd()) return;
				s.adv();
				if (!isFreeText(an)) checkBrackets(v, vl, vc, el, an, out);
			}
		}
	}
}

QList<Issue> validateXml(const QByteArray& xml)
{
	QList<Issue> out;
	QXmlStreamReader r(xml);
	QString root;
	int depth = 0;
	while (!r.atEnd())
	{
		r.readNext();
		if (r.isStartElement()) { if (depth++ == 0) root = r.name().toString(); }
		else if (r.isEndElement()) --depth;
	}
	if (r.hasError())
	{
		out.append({ true, int(r.lineNumber()), int(r.columnNumber()), QObject::tr("XML is not valid: %1").arg(r.errorString()) });
		// the brackets are still worth checking below, when the text can be read
	}
	else if (root != "director")
		out.append({ false, 1, 1, QObject::tr("The root element is <%1>; a mission file has <director>").arg(root) });

	// the text for the bracket check: the encoding of the declaration, else UTF-8
	QString text;
	{
		QStringDecoder dec(QStringConverter::Utf8);
		text = dec(xml);
		if (dec.hasError()) text = QString::fromLatin1(xml);
		if (!text.isEmpty() && text[0] == QChar(0xFEFF)) text.remove(0, 1);
	}
	scanAttributes(text, out);
	std::stable_sort(out.begin(), out.end(), [](const Issue& a, const Issue& b) { return a.line != b.line ? a.line < b.line : a.column < b.column; });
	return out;
}

QList<Issue> validateFile(const QString& path)
{
	QFile f(path);
	if (!f.open(QIODevice::ReadOnly)) return { { true, 0, 0, QObject::tr("Cannot read the file: %1").arg(f.errorString()) } };
	QByteArray data = f.readAll();
	f.close();
	if (data.size() >= 2 && uchar(data[0]) == 0x1f && uchar(data[1]) == 0x8b)
	{
		std::wstring w;
		if (!bridge::readCompiledScript(path.toStdWString(), w)) return { { true, 0, 0, QObject::tr("Cannot unpack the file") } };
		data = QString::fromStdWString(w).toUtf8();
		if (data.startsWith("<?xml")) { const int e = data.indexOf("?>"); if (e > 0) data = "<?xml version=\"1.0\" encoding=\"utf-8\"?>" + data.mid(e + 2); }
	}
	return validateXml(data);
}
}
