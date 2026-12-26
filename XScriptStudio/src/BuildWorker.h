#pragma once
#include <QObject>
#include "BuildSettings.h"

// Runs a build (and the follow-up data summary) on its own thread so the window stays responsive
class BuildWorker : public QObject
{
	Q_OBJECT
public slots:
	void run(const BuildSettings& settings);

signals:
	void logLine(const QString& text);
	void summaryLine(const QString& text);
	void finished(bool ok);
};
