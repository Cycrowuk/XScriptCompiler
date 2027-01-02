#pragma once
#include <QList>
#include <QString>

class QWidget;

// An editor for a game text file of the project (.xml, or packed .pck): the texts (page, id, text) can be changed, added and deleted, and the
// file is written back in the format it has. Returns true when the file was saved.
namespace texteditor
{
	bool edit(QWidget* parent, const QString& file);

	// Sets (or adds) texts in a text file without a window; the file is written back in its own format.
	struct TextChange { int page = 0, id = 0; QString text; };
	// All the texts of a file (page, id, text) and its language; and a new file from such a list (the pages keep the attributes of 'attributesFrom').
	bool readTexts(const QString& file, int* language, QList<TextChange>& out, QString* error = nullptr);
	bool writeTexts(const QString& file, int language, const QList<TextChange>& texts, const QString& attributesFrom, QString* error = nullptr);
	bool setTexts(const QString& file, const QList<TextChange>& changes, QString* error = nullptr);
}
