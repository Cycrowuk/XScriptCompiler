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
	void stepProgress(const QString& id, const QString& title, int state, const QString& detail, double fraction, const QString& parent);   // state: 0 waiting, 1 running, 2 done, 3 failed
	void finished(bool ok);
};
