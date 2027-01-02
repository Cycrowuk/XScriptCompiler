#pragma once
#include <QString>
#include <QStringList>
#include <functional>
#include <memory>

class QObject;

// Translation of game texts with the service chosen in Settings > Translation (the services and their settings are in config.json: "translators").
// Supported ids: claude, openai (also compatible servers), deepl, google, libretranslate. The texts are sent in batches; the parameters (%s, %d, ...)
// are protected, and the answer is checked for the same parameters.
namespace translator
{
	struct Job;
	using JobPtr = std::shared_ptr<Job>;

	QString languageCode(int gameLanguage);        // en, de, ... ("" when unknown)
	QString providerName();                        // the name of the chosen service ("" when none)
	QString configured();                          // "" when the chosen service has what it needs, else what is missing

	// Starts the translation of 'texts' from one game language into another. Both callbacks run in the GUI thread.
	// finished(ok, error, translated): the translated texts are in the order of the texts (empty ones when not ok).
	JobPtr start(QObject* parent, int fromLanguage, int toLanguage, const QStringList& texts,
		std::function<void(int done, int total)> progress, std::function<void(bool ok, const QString& error, const QStringList& translated)> finished);
	void cancel(const JobPtr& job);
	void detach(const JobPtr& job);   // forget the callbacks (the window is gone) and cancel
}
