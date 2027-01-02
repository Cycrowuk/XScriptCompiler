#pragma once
#include <QList>
#include <QString>
#include <QStringList>

class QWidget;

// Localisation check: compares the text files of the project with the ones of the primary language.
//   Missing   - the id is in the primary language but not in the language
//   Deleted   - the id is in the language but no longer in the primary language
//   Params    - the parameters (%s, %d, ...) of the text differ from the primary text
//   Outdated  - the primary text changed since the baseline (the texts of the last check) and the translation did not
namespace localecheck
{
	enum Kind { Missing, Deleted, Params, Outdated };

	struct Item
	{
		Kind kind = Missing;
		int lang = 0, page = 0, id = 0;
		QString file;          // the file of the language the problem is in (for Missing: the file the text should go to)
		QString detail;
		QString primaryText, text;
	};

	struct Result
	{
		QList<Item> items;
		QList<int> languages;        // the languages checked (not the primary one)
		int primary = 44;
		int primaryTexts = 0;
		bool hasBaseline = false;
		QString error;
	};

	// files = the text files of the project; baseline = the file with the texts of the last check (may not exist)
	Result check(const QStringList& files, int primaryLanguage, const QString& baselineFile);
	bool saveBaseline(const QStringList& files, const QString& baselineFile, QString* error = nullptr);
	QString baselinePath(const QString& projectFolder);
	QString kindName(Kind k);
	// "%s %d" of a text, for the comparison
	QStringList parameters(const QString& text);

	// Translates a whole text file: the texts of primaryFile go to targetFile (created, or replaced) in the language toLanguage, with the service of
	// Settings > Translation. Asks before sending, shows a progress window. Returns true when the file was written.
	bool translateFile(QWidget* parent, const QString& primaryFile, const QString& targetFile, int toLanguage);
	// 0001-L049.xml -> the file of the same name with another language number ("" = none); prefers the same extension, else .xml / .pck
	QString siblingLanguageFile(const QString& file, int language, bool mustExist = true);
	int languageOfFile(const QString& file);   // the number in the name (0001-L044.xml), -1 when there is none

	// the window with the result; "Save baseline" stores the current texts for the next check
	void showDialog(QWidget* parent, const QStringList& files, int primaryLanguage, const QString& baselineFile);
}
