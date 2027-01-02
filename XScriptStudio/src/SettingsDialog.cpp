#include "SettingsDialog.h"
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QComboBox>
#include <QCheckBox>
#include <QInputDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QHeaderView>
#include <QTableWidget>
#include "Theme.h"
#include "Packager.h"
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QScrollArea>
#include <QUrl>
#include <functional>
#include "Messages.h"
#include "XsLocale.h"
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <memory>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace appsettings
{
	static QString defaultSpkArgs() { return "-createscript \"{sps}\""; }

	SpkTool spkTool()
	{
		QSettings st;
		SpkTool t;
		t.manual = st.value("spktool/mode", "builtin").toString() == "manual";
		t.path = st.value("spktool/path").toString();
		t.args = st.value("spktool/args").toString();
		if (t.args.trimmed().isEmpty() || t.args == "\"{sps}\"") t.args = defaultSpkArgs();
		return t;
	}

	QString builtinSpkTool()
	{
		const QString app = QCoreApplication::applicationDirPath();
		const QStringList names = { "spktool", "spktool.exe" };
		for (const QString& n : names) { const QFileInfo f(app + "/tools/" + n); if (f.isFile()) return f.absoluteFilePath(); }
		for (const QString& n : names) { const QFileInfo f(app + "/tools/spktool/" + n); if (f.isFile()) return f.absoluteFilePath(); }
		return QString();
	}

	QString spkToolPath()
	{
		const SpkTool t = spkTool();
		if (t.manual) { const QString p = t.path.trimmed(); return QFileInfo(p).isFile() ? p : QString(); }
		return builtinSpkTool();
	}

	QString languageFile() { return QSettings().value("compiler/languageFile").toString(); }

	QString translatorProvider() { return QSettings().value("translate/provider").toString(); }
	QString translatorValue(const QString& translatorId, const QString& settingId)
	{
		const QString key = QStringLiteral("translate/%1/%2").arg(translatorId, settingId);
		if (QSettings().contains(key)) return QSettings().value(key).toString();
		for (const auto& tr : packager::loadConfig().translators)
			if (tr.id == translatorId) for (const auto& s : tr.settings) if (s.id == settingId) return s.def;
		return QString();
	}

	QString applyLanguage()
	{
		XScript::messages::clearLanguageFile();
		const QString f = languageFile();
		if (!f.isEmpty())
		{
			std::string err;
			if (XScript::messages::loadLanguageFile(QDir::toNativeSeparators(f).toStdString(), &err)) return QString();
			XScript::messages::loadDefaultLanguageFile(QCoreApplication::applicationDirPath().toStdString());
			return QString::fromStdString(err);
		}
		{   // the language chosen in the menu bar: its file in the locale folder (its "messages")
			const QString lf = xslocale::filePath(xslocale::current());
			if (!lf.isEmpty() && XScript::messages::loadLanguageFile(QDir::toNativeSeparators(lf).toStdString(), nullptr)) return QString();
		}
		XScript::messages::loadDefaultLanguageFile(QCoreApplication::applicationDirPath().toStdString());
		return QString();
	}

	bool run(QWidget* parent, const QString& page)
	{
		QDialog dlg(parent);
		dlg.setWindowTitle(QObject::tr("Settings"));
		dlg.resize(680, 620);
		auto* top = new QVBoxLayout(&dlg);
		auto* body = new QHBoxLayout;
		auto* pages = new QListWidget;
		pages->setMaximumWidth(150);
		auto* stack = new QStackedWidget;
		body->addWidget(pages);
		body->addWidget(stack, 1);
		top->addLayout(body, 1);
		auto* note = new QLabel(QObject::tr("These settings are for the application: they are the same for every project."));
		note->setObjectName("muted");
		top->addWidget(note);
		auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
		top->addWidget(buttons);
		QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
		QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
		QObject::connect(pages, &QListWidget::currentRowChanged, stack, &QStackedWidget::setCurrentIndex);

		// ---- page: spktool ----
		auto* spkPage = new QWidget;
		auto* spkForm = new QFormLayout(spkPage);
		auto* builtin = new QRadioButton(QObject::tr("Built-in"));
		auto* builtinInfo = new QLabel;
		builtinInfo->setStyleSheet("color:#666;");
		builtinInfo->setWordWrap(true);
		builtinInfo->setMinimumWidth(40);
		auto* manual = new QRadioButton(QObject::tr("Manual"));
		auto* path = new QLineEdit;
		path->setPlaceholderText(QObject::tr("path to spktool"));
		auto* browse = new QPushButton(QObject::tr("Browse..."));
		auto* args = new QLineEdit;
		args->setToolTip(QObject::tr("Command line arguments for building a package from a packager script; {sps} is replaced by the packager script, {dir} by the package folder"));
		auto* r1 = new QHBoxLayout; r1->addWidget(builtin); r1->addWidget(builtinInfo, 1);
		auto* r2 = new QHBoxLayout; r2->addWidget(manual); r2->addWidget(path, 1); r2->addWidget(browse);
		auto* intro = new QLabel(QObject::tr("spktool builds the SPK packages (Package tab). Built-in is the tool in the tools folder next to XScript Studio."));
		intro->setWordWrap(true);
		spkForm->addRow(intro);
		spkForm->addRow(r1);
		spkForm->addRow(r2);
		spkForm->addRow(QObject::tr("Arguments"), args);
		auto* argsNote = new QLabel(QObject::tr("{sps} = the packager script, {dir} = the package folder. The default is -createscript \"{sps}\"."));
		argsNote->setStyleSheet("color:#666;");
		argsNote->setWordWrap(true);
		spkForm->addRow(argsNote);
		auto* argsDefault = new QPushButton(QObject::tr("Default arguments"));
		spkForm->addRow(argsDefault);
		const SpkTool cur = spkTool();
		manual->setChecked(cur.manual); builtin->setChecked(!cur.manual);
		path->setText(cur.path);
		args->setText(cur.args);
		const QString b = builtinSpkTool();
		builtinInfo->setText(b.isEmpty() ? QObject::tr("not found (looked in %1)").arg(QDir::toNativeSeparators(QCoreApplication::applicationDirPath() + "/tools/spktool")) : QDir::toNativeSeparators(b));
		auto update = [=] { path->setEnabled(manual->isChecked()); browse->setEnabled(manual->isChecked()); };
		update();
		QObject::connect(builtin, &QRadioButton::toggled, &dlg, update);
		QObject::connect(argsDefault, &QPushButton::clicked, &dlg, [=] { args->setText(defaultSpkArgs()); });
		QObject::connect(browse, &QPushButton::clicked, &dlg, [=, &dlg] {
			const QString f = QFileDialog::getOpenFileName(&dlg, QObject::tr("Select spktool"), path->text().isEmpty() ? QCoreApplication::applicationDirPath() : path->text());
			if (f.isEmpty()) return;
			path->setText(QDir::toNativeSeparators(f)); manual->setChecked(true);
		});
		stack->addWidget(spkPage);
		pages->addItem(QObject::tr("spktool"));

		// ---- page: appearance ----
		// Two sets of colours can be edited: the application's own (Light/Dark/... plus changes) and, with a project open, the project's
		// (its own base theme plus changes, saved in the project file). "Use the project's colours" decides which one is in use.
		const QString originalTheme = theme::current();
		const bool originalUseProject = theme::useProject();
		const theme::ProjectTheme originalProject = theme::project();
		const auto savedColors = theme::snapshotOverrides();
		auto pt = std::make_shared<theme::ProjectTheme>(originalProject);
		auto appTheme = std::make_shared<QString>(originalTheme);   // the application theme being edited (themeBox shows the project's base theme instead while editing the project)
		auto* appPage = new QWidget;
		auto* appForm = new QFormLayout(appPage);
		auto* useProjBox = new QCheckBox(QObject::tr("Use the project's colours when the project has its own"));
		useProjBox->setChecked(originalUseProject);
		appForm->addRow(useProjBox);
		auto* targetBox = new QComboBox;
		targetBox->addItem(QObject::tr("Application"));
		if (pt->open) targetBox->addItem(QObject::tr("This project"));
		auto* targetLabel = new QLabel(QObject::tr("Edit colours for"));
		appForm->addRow(targetLabel, targetBox);
		auto* projOwn = new QCheckBox(QObject::tr("This project has its own colours (saved in the project file)"));
		appForm->addRow(projOwn);
		auto* themeBox = new QComboBox;
		themeBox->addItems(theme::names());
		themeBox->setCurrentText(originalTheme);
		auto* copyBtn = new QPushButton(QObject::tr("Copy to custom theme..."));
		auto* delBtn = new QPushButton(QObject::tr("Delete theme"));
		auto* themeRow = new QHBoxLayout;
		themeRow->addWidget(themeBox, 1); themeRow->addWidget(copyBtn); themeRow->addWidget(delBtn);
		auto* themeLabel = new QLabel(QObject::tr("Colour theme"));
		appForm->addRow(themeLabel, themeRow);
		auto* themeNote = new QLabel(QObject::tr("Changes show as you make them; Cancel puts everything back."));
		themeNote->setObjectName("muted");
		appForm->addRow(themeNote);
		targetLabel->setVisible(pt->open); targetBox->setVisible(pt->open); projOwn->setVisible(false);

		auto* changeBtn = new QPushButton(QObject::tr("Change..."));
		auto* resetOne = new QPushButton(QObject::tr("Reset selected"));
		auto* resetAll = new QPushButton(QObject::tr("Reset all"));
		auto* colorTable = new QTableWidget(0, 2);
		colorTable->setHorizontalHeaderLabels({ QObject::tr("Colour"), QObject::tr("Value") });
		colorTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
		colorTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
		colorTable->verticalHeader()->setVisible(false);
		colorTable->setSelectionBehavior(QAbstractItemView::SelectRows);
		colorTable->setSelectionMode(QAbstractItemView::SingleSelection);
		colorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
		QDialog* dlgp = &dlg;
		const QList<theme::Role> roleList = theme::roles();
		auto isProj = [=] { return targetBox->currentIndex() == 1; };
		auto fillThemes = [=](const QString& sel) {   // the project's base theme is one of the built-in ones (so the project file stands alone)
			const QSignalBlocker b(themeBox);
			themeBox->clear();
			themeBox->addItems(isProj() ? theme::builtinNames() : theme::names());
			themeBox->setCurrentText(sel);
		};
		auto colorOf = [=](const QString& key) { return isProj() ? theme::color(pt->name, pt->colors, key) : theme::color(*appTheme, key); };
		auto hasOv = [=](const QString& key) { return isProj() ? pt->colors.contains(key) : (theme::color(*appTheme, key) != theme::defaultColor(*appTheme, key)); };
		auto fillColors = [=] {
			colorTable->setRowCount(roleList.size());
			for (int i = 0; i < roleList.size(); ++i)
			{
				const QColor c = colorOf(roleList[i].key);
				auto* n = new QTableWidgetItem(roleList[i].label + (hasOv(roleList[i].key) ? QObject::tr("  (changed)") : QString()));
				auto* v = new QTableWidgetItem(c.name());
				v->setBackground(c);
				v->setForeground(c.lightness() < 128 ? Qt::white : Qt::black);
				colorTable->setItem(i, 0, n);
				colorTable->setItem(i, 1, v);
			}
		};
		auto reapply = [=] {
			if (isProj() && pt->enabled) theme::setProject(*pt);
			else { theme::ProjectTheme off = *pt; off.enabled = false; theme::setProject(off); theme::apply(*appTheme); }
			fillColors();
		};
		auto updateEnabled = [=] {
			const bool p = isProj();
			projOwn->setVisible(p);
			themeLabel->setText(p ? QObject::tr("Base theme") : QObject::tr("Colour theme"));
			const bool on = p ? pt->enabled : theme::isCustom(*appTheme);   // the built-in themes are fixed
			themeBox->setEnabled(!p || pt->enabled); colorTable->setEnabled(on);
			changeBtn->setEnabled(on); resetOne->setEnabled(on); resetAll->setEnabled(on);
			copyBtn->setText(p ? QObject::tr("Copy colours from...") : QObject::tr("Copy to custom theme..."));
			copyBtn->setEnabled(!p || pt->enabled);
			delBtn->setVisible(!p); delBtn->setEnabled(!p && theme::isCustom(*appTheme));
			themeNote->setText(p || theme::isCustom(*appTheme) ? QObject::tr("Changes show as you make them; Cancel puts everything back.") : QObject::tr("Built-in themes are fixed: copy one to a custom theme to change its colours."));
		};
		auto edit = [=](int row) {
			if (row < 0 || row >= roleList.size() || !colorTable->isEnabled()) return;
			const QColor c = QColorDialog::getColor(colorOf(roleList[row].key), dlgp, roleList[row].label);
			if (!c.isValid()) return;
			if (isProj()) pt->colors.insert(roleList[row].key, c.name());
			else theme::setOverride(*appTheme, roleList[row].key, c);
			reapply();
			colorTable->selectRow(row);
		};
		QObject::connect(colorTable, &QTableWidget::cellDoubleClicked, &dlg, [=](int row, int) { edit(row); });
		auto* colorButtons = new QHBoxLayout;
		colorButtons->addWidget(changeBtn); colorButtons->addWidget(resetOne); colorButtons->addWidget(resetAll); colorButtons->addStretch(1);
		QObject::connect(changeBtn, &QPushButton::clicked, &dlg, [=] { edit(colorTable->currentRow()); });
		QObject::connect(resetOne, &QPushButton::clicked, &dlg, [=] {
			const int row = colorTable->currentRow();
			if (row < 0 || row >= roleList.size()) return;
			if (isProj()) pt->colors.remove(roleList[row].key); else theme::clearOverride(*appTheme, roleList[row].key);
			reapply();
			colorTable->selectRow(row);
		});
		QObject::connect(resetAll, &QPushButton::clicked, &dlg, [=] {
			if (isProj()) pt->colors.clear(); else theme::clearOverrides(*appTheme);
			reapply();
		});
		appForm->addRow(new QLabel(QObject::tr("Custom colours:")));
		appForm->addRow(colorTable);
		appForm->addRow(colorButtons);
		fillColors();
		QObject::connect(themeBox, &QComboBox::currentTextChanged, &dlg, [=](const QString& n) {
			if (n.isEmpty()) return;
			if (isProj()) pt->name = n; else *appTheme = n;
			updateEnabled();
			reapply();
		});
		QObject::connect(targetBox, &QComboBox::currentIndexChanged, &dlg, [=](int) {
			fillThemes(isProj() ? pt->name : *appTheme);
			const QSignalBlocker b2(projOwn);
			projOwn->setChecked(pt->enabled);
			updateEnabled();
			reapply();
		});
		QObject::connect(copyBtn, &QPushButton::clicked, &dlg, [=] {
			if (isProj())   // take over the colours of any theme as this project's colours
			{
				bool ok = false;
				const QString from = QInputDialog::getItem(dlgp, QObject::tr("Copy colours from"), QObject::tr("Theme:"), theme::names(), 0, false, &ok);
				if (!ok) return;
				pt->name = theme::rootTheme(from);
				pt->colors.clear();
				for (const theme::Role& r : roleList)
				{
					const QColor c = theme::color(from, r.key);
					if (c != theme::defaultColor(pt->name, r.key)) pt->colors.insert(r.key, c.name());
				}
				fillThemes(pt->name);
				reapply();
				return;
			}
			bool ok = false;
			QString nm = QInputDialog::getText(dlgp, QObject::tr("New custom theme"), QObject::tr("Name (a copy of %1):").arg(*appTheme), QLineEdit::Normal, *appTheme + QObject::tr(" copy"), &ok).trimmed();
			if (!ok || nm.isEmpty()) return;
			if (!theme::createCustom(nm, *appTheme)) { QMessageBox::warning(dlgp, QObject::tr("New custom theme"), QObject::tr("That name is already used or not allowed.")); return; }
			*appTheme = nm;
			fillThemes(nm);
			updateEnabled();
			reapply();
		});
		QObject::connect(delBtn, &QPushButton::clicked, &dlg, [=] {
			if (!theme::isCustom(*appTheme)) return;
			if (QMessageBox::question(dlgp, QObject::tr("Delete theme"), QObject::tr("Delete the custom theme \"%1\"?").arg(*appTheme)) != QMessageBox::Yes) return;
			const QString root = theme::rootTheme(*appTheme);
			theme::removeCustom(*appTheme);
			*appTheme = root;
			fillThemes(root);
			updateEnabled();
			reapply();
		});
		QObject::connect(projOwn, &QCheckBox::toggled, &dlg, [=](bool on) {
			pt->enabled = on;
			if (on && pt->colors.isEmpty()) { pt->name = theme::rootTheme(*appTheme); fillThemes(pt->name); }   // starts from the application's theme (as its built-in root)
			updateEnabled();
			reapply();
		});
		QObject::connect(useProjBox, &QCheckBox::toggled, &dlg, [=](bool on) { theme::setUseProject(on); reapply(); });
		updateEnabled();
		stack->addWidget(appPage);
		pages->addItem(QObject::tr("Appearance"));

		// ---- page: language (the compiler's texts) ----
		auto* langPage = new QWidget;
		auto* langForm = new QFormLayout(langPage);
		auto* langIntro = new QLabel(QObject::tr("The compiler's error and warning texts come from the data file (the <Messages> section of its xml) and from a language file (json). "
			"In a language file a text with \"override\": true is used instead of the data file's. Without a file chosen here, the file of the language chosen in the menu bar (locale folder) is used, or a language.json next to XScript Studio."));
		langIntro->setWordWrap(true);
		langForm->addRow(langIntro);
		auto* uiLang = new QComboBox;
		auto fillLangs = [uiLang](const QString& sel) {
			uiLang->clear();
			for (const auto& l : xslocale::available()) uiLang->addItem(l.flag, l.name, l.code);
			const int i = uiLang->findData(sel); if (i >= 0) uiLang->setCurrentIndex(i);
		};
		fillLangs(xslocale::current());
		auto* uiImport = new QPushButton(QObject::tr("Import language file..."));
		auto* uiRow = new QHBoxLayout; uiRow->addWidget(uiLang, 1); uiRow->addWidget(uiImport);
		langForm->addRow(QObject::tr("Interface language"), uiRow);
		QObject::connect(uiImport, &QPushButton::clicked, &dlg, [=, &dlg] {
			const QString f = QFileDialog::getOpenFileName(&dlg, QObject::tr("Import language file"), QString(), QObject::tr("Language files (*.json)"));
			if (f.isEmpty()) return;
			QString err;
			const QString code = xslocale::importFile(f, &err);
			if (code.isEmpty()) { QMessageBox::warning(&dlg, QObject::tr("Import language file"), err); return; }
			fillLangs(code);
		});
		auto* langPath = new QLineEdit(languageFile());
		auto* langBrowse = new QPushButton(QObject::tr("Browse..."));
		auto* langRow = new QHBoxLayout; langRow->addWidget(langPath, 1); langRow->addWidget(langBrowse);
		langForm->addRow(QObject::tr("Language file"), langRow);
		auto* langInfo = new QLabel(XScript::messages::languageName().empty() ? QObject::tr("none loaded") : QString::fromStdString(XScript::messages::languageName()));
		langInfo->setObjectName("muted");
		langForm->addRow(QObject::tr("Loaded now"), langInfo);
		auto* langExport = new QPushButton(QObject::tr("Save a file to translate..."));
		langForm->addRow(langExport);
		QObject::connect(langBrowse, &QPushButton::clicked, &dlg, [=, &dlg] {
			const QString f = QFileDialog::getOpenFileName(&dlg, QObject::tr("Language file"), langPath->text(), QObject::tr("Language files (*.json);;All files (*)"));
			if (!f.isEmpty()) langPath->setText(QDir::toNativeSeparators(f));
		});
		QObject::connect(langExport, &QPushButton::clicked, &dlg, [=, &dlg] {
			const QString f = QFileDialog::getSaveFileName(&dlg, QObject::tr("Save language file"), QStringLiteral("language.json"), QObject::tr("Language files (*.json)"));
			if (f.isEmpty()) return;
			std::string err;
			if (!XScript::messages::exportLanguageFile(QDir::toNativeSeparators(f).toStdString(), &err)) QMessageBox::warning(&dlg, QObject::tr("Save language file"), QString::fromStdString(err));
			else langPath->setText(QDir::toNativeSeparators(f));
		});
		stack->addWidget(langPage);
		pages->addItem(QObject::tr("Language"));

		// ---- page: translation (the fields are made from the "translators" of config.json) ----
		const auto trConfig = packager::loadConfig();
		std::vector<std::function<void()>> trSavers;
		auto* trProvider = new QComboBox;
		{
			auto* trPage = new QWidget;
			auto* trLay = new QVBoxLayout(trPage);
			auto* intro = new QLabel(QObject::tr("Translation services for the localisation check. The texts are sent to the service you choose. The services and their settings are listed in config.json (\"translators\"). "
				"The keys are kept in the application's settings of this computer, not in a project."));
			intro->setWordWrap(true);
			trLay->addWidget(intro);
			auto* pf = new QFormLayout;
			trProvider->addItem(QObject::tr("(none)"), QString());
			for (const auto& t : trConfig.translators) trProvider->addItem(t.name, t.id);
			{ const int i = trProvider->findData(translatorProvider()); if (i >= 0) trProvider->setCurrentIndex(i); }
			pf->addRow(QObject::tr("Service to use"), trProvider);
			trLay->addLayout(pf);
			if (trConfig.translators.isEmpty()) trLay->addWidget(new QLabel(QObject::tr("config.json has no \"translators\".")));
			for (const auto& t : trConfig.translators)
			{
				auto* box = new QGroupBox(t.name);
				auto* bl = new QVBoxLayout(box);
				if (!t.description.isEmpty()) { auto* d = new QLabel(t.description); d->setWordWrap(true); d->setObjectName("muted"); bl->addWidget(d); }
				if (!t.url.isEmpty())
				{
					auto* l = new QLabel(QStringLiteral("<a href=\"%1\">%1</a>").arg(t.url.toHtmlEscaped()));
					l->setOpenExternalLinks(true);
					bl->addWidget(l);
				}
				auto* form = new QFormLayout;
				bl->addLayout(form);
				for (const auto& s : t.settings)
				{
					const QString key = QStringLiteral("translate/%1/%2").arg(t.id, s.id);
					const QString cur = QSettings().contains(key) ? QSettings().value(key).toString() : s.def;
					const QString label = s.label + (s.required ? QStringLiteral(" *") : QString());
					QWidget* w = nullptr;
					if (s.type == "bool")
					{
						auto* c = new QCheckBox; c->setChecked(cur == "true" || cur == "1"); w = c;
						trSavers.push_back([=] { QSettings().setValue(key, c->isChecked() ? "true" : "false"); });
					}
					else if (s.type == "choice")
					{
						auto* c = new QComboBox; c->addItems(s.options); c->setEditable(s.editable);
						if (const int i = c->findText(cur); i >= 0) c->setCurrentIndex(i); else if (s.editable) c->setEditText(cur);
						w = c;
						trSavers.push_back([=] { QSettings().setValue(key, c->currentText()); });
					}
					else if (s.type == "number")
					{
						auto* c = new QDoubleSpinBox; c->setDecimals(s.decimals);
						c->setRange(s.hasRange ? s.min : -1e9, s.hasRange ? s.max : 1e9);
						c->setValue(cur.toDouble());
						w = c;
						trSavers.push_back([=] { QSettings().setValue(key, QString::number(c->value(), 'f', s.decimals)); });
					}
					else if (s.type == "multiline")
					{
						auto* c = new QPlainTextEdit(cur); c->setMaximumHeight(90); c->setPlaceholderText(s.placeholder); w = c;
						trSavers.push_back([=] { QSettings().setValue(key, c->toPlainText()); });
					}
					else
					{
						auto* c = new QLineEdit(cur); c->setPlaceholderText(s.placeholder);
						if (s.type == "password") c->setEchoMode(QLineEdit::Password);
						w = c;
						trSavers.push_back([=] { QSettings().setValue(key, c->text().trimmed()); });
					}
					if (!s.tooltip.isEmpty()) w->setToolTip(s.tooltip);
					form->addRow(label, w);
				}
				trLay->addWidget(box);
			}
			trLay->addStretch(1);
			auto* scroll = new QScrollArea; scroll->setWidgetResizable(true); scroll->setFrameShape(QFrame::NoFrame); scroll->setWidget(trPage);
			stack->addWidget(scroll);
			pages->addItem(QObject::tr("Translation"));
		}

		pages->setCurrentRow(page == "appearance" ? 1 : page == "language" ? 2 : page == "translation" ? 3 : 0);   // (more pages are added above: the list and the stack grow together)
		if (dlg.exec() != QDialog::Accepted)
		{
			theme::restoreOverrides(savedColors); theme::setUseProject(originalUseProject);
			theme::setProject(originalProject); theme::apply(theme::projectActive() ? originalProject.name : originalTheme);
			return false;
		}
		theme::store(*appTheme);
		theme::setProject(*pt);
		const QString newUi = uiLang->currentData().toString();
		QSettings().setValue("compiler/languageFile", langPath->text().trimmed());
		if (!newUi.isEmpty() && newUi != xslocale::current())
		{
			xslocale::choose(newUi);
			if (QMessageBox::question(parent, QObject::tr("Language"), QObject::tr("The language is used the next time XScript Studio starts. Restart it now?")) == QMessageBox::Yes && parent && parent->window()->close())
				QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
		}
		{
			const QString e = applyLanguage();
			if (!e.isEmpty()) QMessageBox::warning(parent, QObject::tr("Language file"), e);
		}

		QSettings st;
		st.setValue("spktool/mode", manual->isChecked() ? "manual" : "builtin");
		st.setValue("spktool/path", path->text().trimmed());
		st.setValue("spktool/args", args->text());
		st.setValue("translate/provider", trProvider->currentData().toString());
		for (const auto& save : trSavers) save();
		return true;
	}
}
