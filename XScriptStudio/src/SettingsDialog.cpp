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
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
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

	bool run(QWidget* parent, const QString& page)
	{
		QDialog dlg(parent);
		dlg.setWindowTitle(QObject::tr("Settings"));
		dlg.resize(640, 360);
		auto* top = new QVBoxLayout(&dlg);
		auto* body = new QHBoxLayout;
		auto* pages = new QListWidget;
		pages->setMaximumWidth(150);
		auto* stack = new QStackedWidget;
		body->addWidget(pages);
		body->addWidget(stack, 1);
		top->addLayout(body, 1);
		auto* note = new QLabel(QObject::tr("These settings are for the application: they are the same for every project."));
		note->setStyleSheet("color:#666;");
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

		pages->setCurrentRow(0);   // (more pages are added above: the list and the stack grow together)
		Q_UNUSED(page);
		if (dlg.exec() != QDialog::Accepted) return false;

		QSettings st;
		st.setValue("spktool/mode", manual->isChecked() ? "manual" : "builtin");
		st.setValue("spktool/path", path->text().trimmed());
		st.setValue("spktool/args", args->text());
		return true;
	}
}
