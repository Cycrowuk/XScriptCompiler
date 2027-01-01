#include "BuildWorker.h"
#include "LibBridge.h"

void BuildWorker::run(const BuildSettings& s)
{
	bridge::BuildRequest req;
	req.gameXml = s.gameXml.toStdWString();
	req.output = s.output.toStdWString();
	req.gameDir = s.gameDir.trimmed().toStdWString();   // may end in the addon folder; the library works it out
	req.gameMod = s.gameDir.trimmed().isEmpty() ? std::wstring() : s.gameMod.trimmed().toStdWString();
	req.scanScripts = s.scanScripts;
	for (const QString& d : s.projectScanDirs) req.scanDirs.push_back(d.toStdWString());
	for (const QString& d : s.scanDirs) req.scanDirs.push_back(d.toStdWString());
	for (const QString& e : s.excludeFiles) req.excludes.push_back(e.toStdWString());
	req.verbose = s.verbose;
	req.languageFile = expandAppDir(s.languageFile.trimmed()).toStdWString();

	bool ok = bridge::runBuild(req, [this](const std::wstring& line) {
		emit logLine(QString::fromStdWString(line));
	}, [this](const bridge::BuildProgress& p) {
		emit stepProgress(QString::fromStdWString(p.id), QString::fromStdWString(p.title), (int)p.state, QString::fromStdWString(p.detail), p.fraction, QString::fromStdWString(p.parent));
	});

	if (ok)
		bridge::viewData(req.output, [this](const std::wstring& line) {
			emit summaryLine(QString::fromStdWString(line));
		});
	emit finished(ok);
}
