#pragma once
#include <QString>

class QWidget;

// An editor for a game text file of the project (.xml, or packed .pck): the texts (page, id, text) can be changed, added and deleted, and the
// file is written back in the format it has. Returns true when the file was saved.
namespace texteditor
{
	bool edit(QWidget* parent, const QString& file);
}
