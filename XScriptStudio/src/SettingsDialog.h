#pragma once
#include <QString>

class QWidget;

// Application settings (the same for every project, kept in the application's own settings, not in a project):
// the dialog (Tools > Settings...) and the functions that read what it stores.
namespace appsettings
{
	// ---- spktool (builds / edits the SPK packages) ----
	struct SpkTool
	{
		bool manual = false;   // false = the tool next to XScript Studio (built-in), true = the file in 'path'
		QString path;          // the tool used when 'manual'
		QString args;          // command line for building a package from a packager script; {sps} and {dir} are replaced
	};
	SpkTool spkTool();                 // what is stored (with the default arguments filled in)
	QString builtinSpkTool();          // <application folder>/tools/spktool(.exe) or tools/spktool/spktool(.exe), "" when it is not there
	QString spkToolPath();             // the tool to run: the built-in one, or the manual file when it exists ("" when there is none)

	// ---- compiler language: a json file with the compiler's error / warning texts (see --exportlanguage); without one a language.json next to the program is used ----
	QString languageFile();            // the stored file ("" = none)
	QString applyLanguage();           // loads it (or language.json) into the compiler library; returns an error text, "" when fine

	// ---- translation services (the list and the settings of each one come from config.json: "translators") ----
	QString translatorProvider();                                                   // the id of the chosen service ("" = none)
	QString translatorValue(const QString& translatorId, const QString& settingId); // what is stored, or the default of config.json

	// Shows the settings dialog; page = the page to open first ("spktool"). Returns true when OK was pressed (the settings are stored).
	bool run(QWidget* parent, const QString& page = QString());
}
