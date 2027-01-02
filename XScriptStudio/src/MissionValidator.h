#pragma once
#include <QByteArray>
#include <QList>
#include <QString>

// Checks of Mission Director files (director/*.xml, *.pck): is the XML valid, and do the
// brackets of the {...} expressions in the attribute values match.
namespace missionvalidator
{
	struct Issue { bool error = true; int line = 0, column = 0; QString message; };

	// XML text (UTF-8 or the encoding of its declaration)
	QList<Issue> validateXml(const QByteArray& xml);
	// a file on disk; a packed (.pck / gzip) file is unpacked first
	QList<Issue> validateFile(const QString& path);
}
