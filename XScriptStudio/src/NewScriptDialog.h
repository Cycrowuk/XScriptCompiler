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
	};
	struct Result { QString file; bool library = false; bool openAfter = false; };
	bool run(QWidget* parent, const Options& opt, Result* out);   // true = the file was written

	struct Arg { QString type, name, description; };
	QString buildScript(int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args);   // the script text
}
