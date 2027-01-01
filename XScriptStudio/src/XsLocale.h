#pragma once
#include <QIcon>
#include <QList>
#include <QString>

// Languages of XScript Studio. Every <application folder>/locale/<code>.json is a language (en.json, de.json ...); <code>.png next to it is its flag.
// A file looks like
//   { "language": "Deutsch",
//     "studio":   { "&File": "&Datei", "Open": "Oeffnen", ... },     // the program's own texts: the English text -> its translation
//     "messages": { "error.MissingQuote": "...", ... } }              // the compiler's texts (see --exportlanguage)
// "Context|text" can be used as a key to translate one text differently in one place (the context is the class name).
namespace xslocale
{
	struct Lang
	{
		QString code;   // "en", "de" (the file name)
		QString name;   // "language" in the file (the code when missing)
		QString path;   // the json file
		QIcon flag;     // <code>.png, empty when there is none
	};

	QString folder();                 // <application folder>/locale
	QList<Lang> available();          // the languages found, sorted by name; English is always there (built in when there is no en.json)
	QString current();                // the chosen language code ("en" by default)
	void choose(const QString& code); // remembers the choice (it is used from the next start)
	QString filePath(const QString& code);   // the json file of a language ("" when it has none)
	QString importFile(const QString& jsonPath, QString* error);   // copies a language file (and its <code>.png, when next to it) into the locale folder; returns its code, "" on failure
	void install();                   // installs the translation of the chosen language (call once, before the windows are made)
}
