#include "MainWindow.h"
#include "Theme.h"
#include "XsLocale.h"
#include "SettingsDialog.h"
#include "Version.h"
#include "ScriptViewer.h"
#include <QDialog>

#include <QApplication>
#include <QRadioButton>
#include <QPushButton>
#include <QLineEdit>
#include <QListWidget>
#include <QDialog>
#include <QIcon>
#include <QCommandLineParser>
#include "Packager.h"
#include "TextFileEditor.h"
#include <QDialogButtonBox>
#include <QPushButton>
#include <QPixmap>
#include <QStyleFactory>
#include <QFileInfo>
#include <QSettings>
#include <QTimer>
#include "BuildPage.h"
#include "ViewPage.h"
#include "XmlEditorPage.h"
#include "DocsPage.h"
#include "XmlModel.h"
#include "PatchPage.h"
#include <cstdio>
#include "DecompilePage.h"
#include "GameTextsPage.h"
#include "NewScriptDialog.h"
#include <QFile>
#include <cstdio>



int main(int argc, char* argv[])
{
	QApplication app(argc, argv);
	QCoreApplication::setOrganizationName("XScript");
	QCoreApplication::setApplicationName("XScriptStudio");
	QCoreApplication::setApplicationVersion(XSTUDIO_VERSION);
	app.setStyle(QStyleFactory::create("Fusion"));
	theme::applyStored();
	xslocale::install();
	appsettings::applyLanguage();
	app.setWindowIcon(QIcon(":/xs-64.png"));

	QCommandLineParser cli;
	cli.setApplicationDescription("XScript Studio");
	cli.addHelpOption();
	cli.addVersionOption();
	cli.addPositionalArgument("file", "Project (.xsproj) or build profile (.xsbuild) to open", "[file]");
	QCommandLineOption optBuild("build", "Build the data file straight away (exit code 0 = built, 1 = failed) and quit when done");
	QCommandLineOption optPackage("package", "With a project: create a package from the compiled files and quit: zip or sps", "type");
	QCommandLineOption optCompile("compile", "With a project: compile all its scripts and quit (exit code 0 = all compiled; with --grab: screenshot the window)");
	cli.addOption(optCompile);
	QCommandLineOption optVsCode("vscode", "With a project: open it in Visual Studio Code (writing .vscode/settings.json) and quit");
	cli.addOption(optVsCode);
	QCommandLineOption optGrab("grab", "Save a screenshot of the window to <png> (used with --build)", "png");
	cli.addOption(optBuild);
	QCommandLineOption optTab("tab", "Tab to show in the screenshot: log or summary", "tab");
	QCommandLineOption optView("view", "Open a data file in the View Data page (with --grab: screenshot it and quit)", "dat");
	QCommandLineOption optSearch("search", "Search text for the View Data page", "text");
	cli.addOption(optView);
	cli.addOption(optSearch);
	QCommandLineOption optXml("xml", "Open a game data XML in the XML Editor (with --grab: screenshot it and quit)", "xml");
	QCommandLineOption optSelect("select", "Element path to select in the XML Editor, e.g. Functions/Function[3]", "path");
	QCommandLineOption optCheck("check", "With --xml: run Check and exit (0 = passed)");
	cli.addOption(optCheck);
	QCommandLineOption optDocs("docs", "Open the Documentation page at <url> (e.g. xs:page/overview, xs:guide/3, xs:cmd/1028; with --grab: screenshot and quit)", "url");
	cli.addOption(optDocs);
	cli.addOption(optXml);
	cli.addOption(optSelect);
	cli.addOption(optGrab);
	cli.addOption(optTab);
	cli.addOption(optPackage);
	QCommandLineOption optImportProj("importproject", "Create a project from a packager script and quit (with --project-dir and --import-data)", "script");
	QCommandLineOption optProjDir("project-dir", "Folder for --importproject", "dir");
	QCommandLineOption optImpData("import-data", "Game data file for --importproject", "file");
	QCommandLineOption optImpTextId("text-id", "With --importproject: write the texts of the scripts to a text file with this id (0 = none); lists the text ids of the script first", "id");
	QCommandLineOption optImpLang("language-id", "With --importproject: the default language number of the project (default 44)", "n");
	QCommandLineOption optImpTextFmt("text-format", "With --importproject and --text-id: xml or pck", "fmt");
	cli.addOption(optImpTextId); cli.addOption(optImpLang); cli.addOption(optImpTextFmt);
	cli.addOption(optImportProj); cli.addOption(optProjDir); cli.addOption(optImpData);
	QCommandLineOption optImportSpk("importspk", "With a project: import an existing SPK packager script into it, save the project and quit", "script.sps");
	cli.addOption(optImportSpk);
	QCommandLineOption optImportReplace("import-replace", "With --importspk: replace the package information instead of only filling blanks");
	cli.addOption(optImportReplace);
	QCommandLineOption optMakePatch("makepatch", "Compare a modified game XML with --base and write an XML patch to --patch-out, then quit (exit code 0 = ok)", "modified.xml");
	QCommandLineOption optPatchBase("base", "Base game XML for --makepatch", "base.xml");
	QCommandLineOption optPatchOut("patch-out", "Patch file written by --makepatch", "file");
	cli.addOption(optMakePatch);
	QCommandLineOption optPatchView("patchview", "Open the Build Patch page comparing this modified XML with --base (with --grab: screenshot it and quit)", "modified.xml");
	cli.addOption(optPatchView);
	QCommandLineOption optNewProj("newproject", "Show the New project dialog (with --grab: screenshot the dialog and quit)");
	cli.addOption(optNewProj);
	QCommandLineOption optNewScript("newscript", "Show the New script dialog for the loaded project (with --grab: fill in an example, screenshot the dialog and create the file)");
	cli.addOption(optNewScript);
	QCommandLineOption optViewScript("viewscript", "Show a compiled script (.xml / .pck) in the script viewer (with --grab: screenshot it and quit)", "file");
	cli.addOption(optViewScript);
	QCommandLineOption optProjTexts("projecttexts", "With a project: show the texts of its text files in the Game Texts page (with --grab: screenshot it and quit; --search filters)");
	cli.addOption(optProjTexts);
	QCommandLineOption optEditTexts("edittexts", "Show the text file editor for this text file (.xml / .pck) (with --grab: screenshot it, then save it unchanged and quit)", "file");
	cli.addOption(optEditTexts);
	QCommandLineOption optMissionTest("missiontest", "With a project: extract the mission schema, list the mission files and the VS Code settings, then quit");
	cli.addOption(optMissionTest);
	QCommandLineOption optLocCheck("localecheck", "With a project: list the localisation problems of its text files, then quit");
	cli.addOption(optLocCheck);
	QCommandLineOption optLocBase("localebaseline", "With a project: save the texts as the localisation baseline, then quit");
	cli.addOption(optLocBase);
	QCommandLineOption optEditScript("editscript", "Show the Edit details dialog for this script (with --grab: screenshot it, change the description and version, add an argument and save)", "file");
	cli.addOption(optEditScript);
	QCommandLineOption optDecompile("decompile", "Decompile compiled scripts (separate several with ;) using the project's data file or --data, then quit; the exit code is the number of failures", "files");
	QCommandLineOption optDecData("data", "Data file for --decompile (default: the project's)", "file");
	QCommandLineOption optDecOut("decompile-out", "Output folder for --decompile (default: <project>/decompiled)", "folder");
	QCommandLineOption optGameTexts("gametexts", "Open the Game Texts page and load the texts of this game folder (with --grab: screenshot it; --search filters; the exit code is 1 when no texts were found)", "folder");
	QCommandLineOption optTxAddon("addon", "Addon folder name for --gametexts (e.g. addon2)", "name");
	QCommandLineOption optTxLang("language", "Language number for --gametexts (default 44; 0 = all)", "number");
	cli.addOption(optGameTexts);
	QCommandLineOption optTxProject("texts-project", "With --gametexts and a project: use the project (its game folder and text files) as the source");
	cli.addOption(optTxProject);
	cli.addOption(optTxAddon);
	cli.addOption(optTxLang);
	cli.addOption(optDecompile);
	cli.addOption(optDecData);
	cli.addOption(optDecOut);
	cli.addOption(optPatchBase);
	cli.addOption(optPatchOut);
	cli.process(app);
	if (cli.isSet(optImportProj))
	{
		QStringList log; QString err;
		packager::ImportOptions io;
		const packager::ImportOptions* iop = nullptr;
		if (cli.isSet(optImpTextId) || cli.isSet(optImpLang))
		{
			for (const auto& t : packager::scanTextIds(cli.value(optImportProj)))
			{
				QStringList l; for (int x : t.languages) l << QString::number(x);
				fprintf(stdout, "Text id %d: languages %s\n", t.id, qPrintable(l.join(",")));
			}
			io.language = cli.isSet(optImpLang) ? cli.value(optImpLang).toInt() : 44;
			io.textId = cli.value(optImpTextId).toInt();
			io.textOn = io.textId > 0;
			io.textFormat = cli.value(optImpTextFmt);
			iop = &io;
		}
		const QString proj = packager::importProject(cli.value(optImportProj), cli.value(optProjDir), cli.value(optImpData), false, &log, &err, nullptr, nullptr, iop);
		for (const QString& l : log) fprintf(stdout, "%s\n", qPrintable(l));
		if (proj.isEmpty()) { fprintf(stderr, "Error: %s\n", qPrintable(err)); return 1; }
		fprintf(stdout, "Project: %s\n", qPrintable(proj));
		return 0;
	}

	if (cli.isSet(optMakePatch))
	{
		QFile fb(cli.value(optPatchBase)), fm(cli.value(optMakePatch));
		if (!fb.open(QIODevice::ReadOnly) || !fm.open(QIODevice::ReadOnly)) { fprintf(stderr, "makepatch: cannot read --base / the modified XML\n"); return 1; }
		const QByteArray ba = fb.readAll(), ma = fm.readAll();
		const xmlpatch::DiffResult r = xmlpatch::diff(ba, ma);
		if (!r.ok) { fprintf(stderr, "makepatch: %s\n", qPrintable(r.error)); return 1; }
		for (const xmlpatch::Change& c : r.changes) printf("%s\n", qPrintable(c.summary));
		printf("%d change(s)%s\n", int(r.changes.size()), r.exact ? "" : " (the patch does not reproduce the modified file exactly)");
		if (cli.isSet(optPatchOut))
		{
			QFile out(cli.value(optPatchOut));
			if (!out.open(QIODevice::WriteOnly) || out.write(xmlpatch::assemble(r.changes, "Generated by XScript Studio")) < 0) { fprintf(stderr, "makepatch: cannot write the patch\n"); return 1; }
		}
		return r.exact ? 0 : 2;
	}

	MainWindow w;
	w.show();
	const bool anyOption = cli.isSet(optBuild) || cli.isSet(optCompile) || cli.isSet(optVsCode) || cli.isSet(optView) || cli.isSet(optXml) || cli.isSet(optDocs) || cli.isSet(optPatchView) || cli.isSet(optNewProj) || cli.isSet(optNewScript) || cli.isSet(optDecompile) || cli.isSet(optEditScript) || cli.isSet(optGameTexts) || cli.isSet(optViewScript) || cli.isSet(optProjTexts) || cli.isSet(optEditTexts) || cli.isSet(optMissionTest) || cli.isSet(optLocCheck) || cli.isSet(optLocBase);
	if (!cli.positionalArguments().isEmpty())
	{
		const QString arg = cli.positionalArguments().first();
		bool ok = arg.endsWith(".xsproj", Qt::CaseInsensitive) ? w.openProjectFile(arg) : w.loadProfile(arg);
		if (!ok) return 2;
	}
	else if (!anyOption)
	{
		// reopen the project that was open last time
		const QString last = QSettings().value("project/last").toString();
		if (!last.isEmpty() && QFileInfo::exists(last)) w.openProjectFile(last);
	}
	if (cli.isSet(optGrab) && !anyOption)
	{
		if (cli.isSet(optTab)) w.setProjectTab(cli.value(optTab).toInt());
		QTimer::singleShot(400, &app, [&] { w.grab().save(cli.value(optGrab)); app.exit(0); });
		return app.exec();
	}

	if (cli.isSet(optMissionTest)) { w.testMissionFiles(); return 0; }
	if (cli.isSet(optLocBase)) { w.testLocalisation(true); return 0; }
	if (cli.isSet(optLocCheck)) { w.testLocalisation(false); return 0; }
	if (cli.isSet(optEditTexts))
	{
		if (cli.isSet(optGrab))
			QTimer::singleShot(500, &app, [&] {
				for (QWidget* tw : QApplication::topLevelWidgets())
					if (tw->isVisible() && tw != &w && qobject_cast<QDialog*>(tw))
					{
						tw->grab().save(cli.value(optGrab));
						if (auto* bb = tw->findChild<QDialogButtonBox*>()) if (auto* sv = bb->button(QDialogButtonBox::Save)) sv->click();
					}
			});
		const bool saved = texteditor::edit(&w, cli.value(optEditTexts));
		std::printf("saved: %d\n", saved ? 1 : 0);
		return 0;
	}
	if (cli.isSet(optProjTexts))
	{
		w.viewTextFiles(w.projectTextFiles());
		std::printf("%d text(s) shown\n", w.textsPage()->textCount());
		if (cli.isSet(optSearch)) w.textsPage()->setSearch(cli.value(optSearch));
		if (cli.isSet(optGrab))
		{
			w.textsPage()->selectFirst();
			QTimer::singleShot(400, &app, [&] { w.toolWindow(MainWindow::BuildTool)->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optViewScript))
	{
		QString err;
		if (!scriptviewer::show(&w, cli.value(optViewScript), &err)) { qWarning("%s", qPrintable(err)); return 1; }
		if (cli.isSet(optGrab))
		{
			QTimer::singleShot(400, &app, [&] { for (QWidget* tw : QApplication::topLevelWidgets()) if (tw->isVisible() && tw != &w && qobject_cast<QDialog*>(tw)) tw->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optDocs))
	{
		w.showTool(MainWindow::DocsTool);
		w.docsPage()->navigate(cli.value(optDocs));
		if (cli.isSet(optSearch)) w.docsPage()->search(cli.value(optSearch));
		if (cli.isSet(optGrab))
		{
			QTimer::singleShot(400, &app, [&] { w.toolWindow(MainWindow::DocsTool)->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optGameTexts))
	{
		GameTextsPage* tp = w.textsPage();
		if (cli.isSet(optTxProject)) tp->useProject(true);
		else tp->setGameDir(cli.value(optGameTexts), cli.value(optTxAddon), cli.isSet(optTxLang) ? cli.value(optTxLang).toInt() : 44);
		int rc = 1;
		QObject::connect(tp, &GameTextsPage::loaded, &app, [&](bool ok) {
			rc = ok ? 0 : 1;
			std::printf("%d text(s) loaded\n", tp->textCount());
			if (ok && cli.isSet(optSearch)) tp->setSearch(cli.value(optSearch));
			if (ok && cli.isSet(optGrab)) { tp->selectFirst(); qInfo().noquote() << tp->currentSnippet(2); }
			w.showTextsTool();
			if (cli.isSet(optGrab)) w.toolWindow(MainWindow::BuildTool)->grab().save(cli.value(optGrab));
			app.quit();
		});
		if (!tp->load()) return 1;
		app.exec();
		return rc;
	}
	if (cli.isSet(optDecompile))
	{
		DecompilePage* dp = w.decompilePage();
		dp->refreshDefaults();
		if (cli.isSet(optDecData)) dp->setDataFile(cli.value(optDecData));
		if (cli.isSet(optDecOut)) dp->setOutputDir(cli.value(optDecOut));
		QStringList files;
		for (const QString& f : cli.value(optDecompile).split(';', Qt::SkipEmptyParts)) files << f;
		dp->addFiles(files);
		int rc = 0;
		QObject::connect(dp, &DecompilePage::finished, &app, [&](int failures) {
			rc = failures;
			if (cli.isSet(optGrab)) { w.showDecompileTool(); w.toolWindow(MainWindow::BuildTool)->grab().save(cli.value(optGrab)); }
			app.quit();
		});
		if (!dp->start()) return 1;
		app.exec();
		return rc < 0 ? 1 : rc;
	}
	if (cli.isSet(optNewScript) && cli.isSet(optGrab))
	{
		QTimer::singleShot(800, &app, [&] {
			QWidget* m = QApplication::activeModalWidget();
			if (!m) return;
			m->findChild<QLineEdit*>()->setText("plugin.demo.created");
			for (QRadioButton* r : m->findChildren<QRadioButton*>()) if (r->text() == "Library") r->setChecked(true);
			for (QPushButton* b : m->findChildren<QPushButton*>()) if (b->text() == "Add") { b->click(); b->click(); }
			auto edits = m->findChildren<QLineEdit*>();
			if (edits.size() > 2) edits[2]->setText("A generated demo script");
			if (auto* l = m->findChild<QListWidget*>()) { l->item(1)->setCheckState(Qt::Checked); }
			QTimer::singleShot(300, &app, [&, m] {
				m->grab().save(cli.value(optGrab));
				for (QPushButton* b : m->findChildren<QPushButton*>()) if (b->text() == "Create") b->click();
			});
		});
		QMetaObject::invokeMethod(&w, "newScript", Qt::DirectConnection);
		return 0;
	}
	if (cli.isSet(optEditScript))
	{
		if (cli.isSet(optGrab))
			QTimer::singleShot(800, &app, [&] {
				QWidget* m = QApplication::activeModalWidget();
				if (!m) return;
				m->grab().save(cli.value(optGrab));
				auto edits = m->findChildren<QLineEdit*>();
				for (QLineEdit* e : edits) if (e->placeholderText().startsWith("shown in")) e->setText("Edited description");
				for (QPushButton* b : m->findChildren<QPushButton*>()) if (b->text() == "Add") b->click();
				QTimer::singleShot(300, &app, [m] {
					for (QPushButton* b : m->findChildren<QPushButton*>()) if (b->text() == "Save") b->click();
				});
			});
		newscript::Options eo;
		newscript::Result er;
		return newscript::editFile(cli.value(optEditScript), eo, &er, &w) ? 0 : 1;
	}
	if (cli.isSet(optNewProj))
	{
		if (cli.isSet(optGrab))
			QTimer::singleShot(800, &app, [&] { if (QWidget* m = QApplication::activeModalWidget()) { m->grab().save(cli.value(optGrab)); if (auto* d = qobject_cast<QDialog*>(m)) d->reject(); } });
		QMetaObject::invokeMethod(&w, "newProject", Qt::DirectConnection);
		return 0;
	}
	if (cli.isSet(optPatchView))
	{
		if (!w.patchPage()->compare(cli.value(optPatchBase), cli.value(optPatchView))) return 1;
		w.showPatchTool();
		if (cli.isSet(optGrab))
		{
			QTimer::singleShot(300, &app, [&] { w.toolWindow(MainWindow::BuildTool)->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optXml))
	{
		if (!w.xmlPage()->loadFile(cli.value(optXml))) return 1;
		w.showTool(MainWindow::XmlTool);
		if (cli.isSet(optSelect)) w.xmlPage()->selectPath(cli.value(optSelect));
		if (cli.isSet(optSearch)) w.xmlPage()->setSearch(cli.value(optSearch));
		if (cli.isSet(optCheck))
		{
			int rc = 1;
			QObject::connect(w.xmlPage(), &XmlEditorPage::statusMessage, &app, [&](const QString& t) {
				if (!t.startsWith("XML check")) return;
				rc = t.contains("passed") ? 0 : 1;
				QTimer::singleShot(200, &app, [&] { if (cli.isSet(optGrab)) w.toolWindow(MainWindow::XmlTool)->grab().save(cli.value(optGrab)); app.exit(rc); });
			});
			QTimer::singleShot(0, w.xmlPage(), &XmlEditorPage::check);
			return app.exec();
		}
		if (cli.isSet(optGrab))
		{
			QTimer::singleShot(300, &app, [&] { w.toolWindow(MainWindow::XmlTool)->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optView))
	{
		if (!w.viewPage()->loadFile(cli.value(optView))) return 1;
		w.showTool(MainWindow::ViewTool);
		if (cli.isSet(optTab)) w.viewPage()->setCurrentTab(cli.value(optTab));
		if (cli.isSet(optSearch)) w.viewPage()->setSearch(cli.value(optSearch));
		if (cli.isSet(optGrab))
		{
			QTimer::singleShot(300, &app, [&] { w.toolWindow(MainWindow::ViewTool)->grab().save(cli.value(optGrab)); app.exit(0); });
			return app.exec();
		}
	}
	if (cli.isSet(optVsCode))
		return w.editInVsCode() ? 0 : 1;
	if (cli.isSet(optImportSpk))
	{
		QTimer::singleShot(0, &w, [&w, &app, &cli, optImportSpk, optImportReplace] {
			w.importSpkScript(cli.value(optImportSpk), cli.isSet(optImportReplace) ? 1 : 0);
			QMetaObject::invokeMethod(&w, "saveProject", Qt::DirectConnection);
			app.exit(0);
		});
		return app.exec();
	}
	if (cli.isSet(optPackage))
	{
		QTimer::singleShot(0, &w, [&w, &app, &cli, optPackage, optGrab] {
			if (cli.value(optPackage).toLower() == "append") w.makeAppend(); else w.makePackage(cli.value(optPackage).toLower() != "sps");
			QTimer::singleShot(1500, &app, [&app, &w, &cli, optGrab] {   // lets spktool finish
				if (cli.isSet(optGrab)) w.grab().save(cli.value(optGrab));
				app.exit(0);
			});
		});
		return app.exec();
	}
	if (cli.isSet(optCompile))
	{
		QObject::connect(&w, &MainWindow::compileFinished, &app, [&](bool ok) {
			QTimer::singleShot(300, &app, [&, ok] {
				QMetaObject::invokeMethod(&w, "saveProject", Qt::DirectConnection);   // keeps the script texts found by the compile in the project
				if (cli.isSet(optGrab)) w.grab().save(cli.value(optGrab));
				app.exit(ok ? 0 : 1);
			});
		});
		QTimer::singleShot(0, &w, [&w] { w.compileProject(); });
		return app.exec();
	}
	if (cli.isSet(optBuild))
	{
		int result = 1;
		QObject::connect(w.buildPage(), &BuildPage::buildStateChanged, &app, [&](bool building) {
			if (building) return;
			result = w.buildPage()->lastBuildOk() ? 0 : 1;
			QTimer::singleShot(200, &app, [&] {
				if (cli.value(optTab) == "summary") w.buildPage()->showSummaryTab();
				if (cli.isSet(optGrab)) w.toolWindow(MainWindow::BuildTool)->grab().save(cli.value(optGrab));
				app.exit(result);
			});
		});
		w.showTool(MainWindow::BuildTool);
		QTimer::singleShot(0, w.buildPage(), &BuildPage::startBuildNoPrompt);
	}
	return app.exec();
}
