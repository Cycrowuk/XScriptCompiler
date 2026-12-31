#pragma once
// Colour themes for the whole application: a palette (for the standard widgets) plus the stylesheet for Studio's own widgets.
#include <QString>
#include <QStringList>
#include <QColor>
#include <QList>
#include <QMap>
#include <QVariant>

namespace theme
{
	QStringList builtinNames();       // the fixed themes
	QStringList customNames();        // the themes made by the user (copies of another theme, with their own colours)
	bool isCustom(const QString& name);
	QString rootTheme(const QString& name);   // the built-in theme a theme is (or was copied from)
	bool createCustom(const QString& name, const QString& from);   // a new custom theme with the colours of 'from'; false if the name is not usable
	void removeCustom(const QString& name);
	QStringList names();              // the choices, in the order they are listed ("Light" first)
	bool isDark();                    // the running theme has a dark window colour
	QString current();                // the stored choice (Settings > Appearance)
	void apply(const QString& name);  // switches the running application to this theme (unknown names mean Light)
	void applyStored();               // at start-up: apply what is stored
	void store(const QString& name);  // remembers the choice

	// ---- project colours: a project can carry its own theme (a base theme plus colour changes) ----
	struct ProjectTheme
	{
		bool open = false;      // a project is loaded
		bool enabled = false;   // the project has its own theme
		QString name = "Light"; // its base theme
		QMap<QString, QString> colors;   // colour changes (key -> #rrggbb)
		bool operator==(const ProjectTheme& o) const { return enabled == o.enabled && name == o.name && colors == o.colors && open == o.open; }
	};
	ProjectTheme project();
	void setProject(const ProjectTheme& p);   // remembers it and re-applies the theme
	bool useProject();                         // application setting: use the project's theme when it has one
	void setUseProject(bool on);
	bool projectActive();                      // the project's theme is the one in use
	QColor color(const QString& themeName, const QMap<QString, QString>& changes, const QString& key);

	// ---- custom colours: changes to single colours of a theme (kept per theme, on top of its defaults) ----
	struct Role { QString key, label; };
	QList<Role> roles();
	QColor defaultColor(const QString& themeName, const QString& key);
	QColor color(const QString& key);                                   // the colour in the running theme (with changes)
	QColor color(const QString& themeName, const QString& key);
	bool hasOverride(const QString& themeName, const QString& key);
	void setOverride(const QString& themeName, const QString& key, const QColor& c);
	void clearOverride(const QString& themeName, const QString& key);
	void clearOverrides(const QString& themeName);
	QMap<QString, QVariant> snapshotOverrides();                        // for Cancel in the settings dialog
	void restoreOverrides(const QMap<QString, QVariant>& m);
}
