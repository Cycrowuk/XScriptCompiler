#pragma once
#include <QList>
#include <QString>
#include <QStringList>

class QWidget;

// The "New script" dialog: asks for the name, version, description, return types and arguments, and writes a script file
// with the metadata directives and the main function (or, for a library, a function) already in place.
namespace newscript
{
	struct Folder { QString label, path; bool library = false; };
	struct Options
	{
		QString dataFile;            // used to list the data / parameter types (empty or unreadable = a built-in list)
		QList<Folder> folders;       // where the script can be created (the project's script and library folders)
		QString defaultFolder;
		QString author;
		QString editFile;            // not empty = edit the details (#DESCRIPTION, #VERSION, the main function header) of this existing file
		bool editLibrary = false;    // the file being edited is a library file
		// the script's compile settings (kept in the project, not in the file)
		QString outputFormat;        // "" = the project default, "xml" or "pck"
		QString autoVersion;         // "" = follow the project, "on" or "off"
		QString projectFormat = "xml";   // the project's default output format (for the label)
		bool projectAutoVersion = false; // the project's Auto version setting (for the label)
	};
	struct Result { QString file; bool library = false; bool openAfter = false; QString outputFormat, autoVersion; };
	bool run(QWidget* parent, const Options& opt, Result* out);   // true = the file was written

	struct Arg { QString type, name, description; };

	// reading and changing the details of an existing script; the body of the function and everything else are left as they are
	struct Parsed
	{
		bool ok = false;
		QString error;
		bool hasVersion = false, hasDescription = false;
		int version = 1;
		QString description, function;
		QStringList returns;
		QList<Arg> args;
		int fnStart = -1, fnEnd = -1;   // the function header: from "function" to the closing ")"
	};
	Parsed parseScript(const QString& text);          // text with \n line ends
	QString applyDetails(const QString& text, const Parsed& p, int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args);
	bool editFile(const QString& file, const Options& opt, Result* out, QWidget* parent);   // the "Edit details" dialog (opt: dataFile, editLibrary and the compile settings); true = saved
	QString buildScript(int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args);   // the script text
}
