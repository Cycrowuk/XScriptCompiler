#include "NewScriptDialog.h"
#include "LibBridge.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace newscript
{
	static QString defaultReturn(const QStringList& r)
	{
		if (r.isEmpty() || (r.size() == 1 && r[0] == "DATATYPE_NULL")) return QStringLiteral("return(null);");
		if (r.contains("DATATYPE_INT")) return QStringLiteral("return(0);");
		if (r.contains("DATATYPE_STRING")) return QStringLiteral("return(\"\");");
		return QStringLiteral("return(null);   // TODO: return a value of the declared type");
	}

	QString buildScript(int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args)
	{
		QString s;
		QString d = description.trimmed();
		d.replace('"', '\'').replace('\n', ' ');
		if (!d.isEmpty()) s += "#DESCRIPTION \"" + d + "\"\n";
		s += "#VERSION " + QString::number(version) + "\n\n";
		QString ret;
		if (returns.size() == 1 && returns[0] == "DATATYPE_NULL") ret = "void ";
		else if (!returns.isEmpty()) ret = returns.join('|') + " ";
		QStringList a;
		for (const Arg& x : args)
		{
			QString t = x.type.trimmed(), n = x.name.trimmed();
			if (!n.startsWith('$')) n.prepend('$');
			QString item = t + " " + n;
			QString desc = x.description.trimmed();
			desc.replace('"', '\'');
			if (!desc.isEmpty()) item += " \"" + desc + "\"";
			a << item;
		}
		s += "function " + ret + function + "(" + a.join(", ") + ")\n{\n\t// TODO: the script body\n\t" + defaultReturn(returns) + "\n}\n";
		return s;
	}

	static bool validName(const QString& n, bool dollar)
	{
		static const QRegularExpression rx("^[A-Za-z][A-Za-z0-9_.]*$");
		return rx.match(dollar && n.startsWith('$') ? n.mid(1) : n).hasMatch();
	}

	bool run(QWidget* parent, const Options& opt, Result* out)
	{
		// the types: from the data file when there is one
		QStringList retTypes, argTypes;
		if (!opt.dataFile.isEmpty() && QFileInfo::exists(opt.dataFile))
		{
			bridge::DataSnapshot snap;
			std::string err;
			if (bridge::loadSnapshot(opt.dataFile.toStdWString(), snap, err, [](const std::wstring&) {}))
			{
				for (const auto& d : snap.dataTypes) if (!d.code.empty()) retTypes << QString::fromStdString(d.code);
				for (const auto& p : snap.parDefs) if (!p.code.empty()) argTypes << QString::fromStdString(p.code);
			}
		}
		if (retTypes.isEmpty())
			retTypes = { "DATATYPE_NULL", "DATATYPE_INT", "DATATYPE_STRING", "DATATYPE_ARRAY", "DATATYPE_SHIP", "DATATYPE_STATION", "DATATYPE_SECTOR", "DATATYPE_VALUE" };
		if (argTypes.isEmpty())
			argTypes = { "NUMBER", "STRING", "VALUE", "VARSECTOR", "VARSHIP", "VARSTATION", "VARARRAY", "VARIABLE" };

		QDialog dlg(parent);
		dlg.setWindowTitle(QObject::tr("New script"));
		dlg.resize(900, 640);
		auto* root = new QHBoxLayout(&dlg);
		auto* left = new QVBoxLayout;
		root->addLayout(left, 3);

		auto* form = new QFormLayout;
		auto* kindScript = new QRadioButton(QObject::tr("Script"));
		auto* kindLib = new QRadioButton(QObject::tr("Library"));
		kindScript->setChecked(true);
		auto* kindRow = new QHBoxLayout;
		kindRow->addWidget(kindScript); kindRow->addWidget(kindLib); kindRow->addStretch(1);
		form->addRow(QObject::tr("Type"), kindRow);
		auto* name = new QLineEdit;
		name->setPlaceholderText(QObject::tr("e.g. plugin.my.hello"));
		form->addRow(QObject::tr("Name"), name);
		auto* folder = new QComboBox;
		// only the folders of the chosen type; a project without a library folder offers the script folders (the file is then added as a library file)
		auto fillFolders = [&, folder](bool lib) {
			const QString keep = folder->currentData().toString();
			QSignalBlocker sb(folder);
			folder->clear();
			bool any = false;
			for (const Folder& f : opt.folders) if (f.library == lib) any = true;
			for (const Folder& f : opt.folders)
				if (f.library == lib || (lib && !any))
					folder->addItem(f.label.isEmpty() ? QDir::toNativeSeparators(f.path) : (lib && !any ? f.label + QObject::tr(" (added as a library file)") : f.label), f.path);
			int i = folder->findData(keep);
			if (i < 0) i = folder->findData(opt.defaultFolder);
			folder->setCurrentIndex(i >= 0 ? i : (folder->count() ? 0 : -1));
		};
		fillFolders(false);
		form->addRow(QObject::tr("Folder"), folder);
		auto* fn = new QLineEdit("main");
		fn->setEnabled(false);
		fn->setToolTip(QObject::tr("A script's entry point is always main. In a library file this is the first function."));
		form->addRow(QObject::tr("Function"), fn);
		auto* version = new QSpinBox;
		version->setRange(0, 999999);
		version->setValue(1);
		form->addRow(QObject::tr("Version"), version);
		auto* desc = new QLineEdit;
		desc->setPlaceholderText(QObject::tr("shown in the script editor and the data file"));
		form->addRow(QObject::tr("Description"), desc);
		left->addLayout(form);

		left->addWidget(new QLabel(QObject::tr("<b>Return types</b> (none ticked = no return type is declared)")));
		auto* rets = new QListWidget;
		rets->setMaximumHeight(130);
		rets->setFlow(QListView::TopToBottom);
		for (const QString& t : retTypes)
		{
			auto* it = new QListWidgetItem(t == "DATATYPE_NULL" ? t + "   (void)" : t, rets);
			it->setData(Qt::UserRole, t);
			it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
			it->setCheckState(Qt::Unchecked);
		}
		left->addWidget(rets);

		left->addWidget(new QLabel(QObject::tr("<b>Arguments</b>")));
		auto* table = new QTableWidget(0, 3);
		table->setHorizontalHeaderLabels({ QObject::tr("Type"), QObject::tr("Name"), QObject::tr("Description") });
		table->horizontalHeader()->setStretchLastSection(true);
		table->setColumnWidth(0, 170);
		table->setColumnWidth(1, 140);
		table->setSelectionBehavior(QAbstractItemView::SelectRows);
		left->addWidget(table, 1);
		auto* brow = new QHBoxLayout;
		auto* add = new QPushButton(QObject::tr("Add"));
		auto* del = new QPushButton(QObject::tr("Remove"));
		auto* up = new QPushButton(QObject::tr("Up"));
		auto* down = new QPushButton(QObject::tr("Down"));
		brow->addWidget(add); brow->addWidget(del); brow->addWidget(up); brow->addWidget(down); brow->addStretch(1);
		left->addLayout(brow);

		auto* right = new QVBoxLayout;
		root->addLayout(right, 2);
		right->addWidget(new QLabel(QObject::tr("<b>Preview</b>")));
		auto* preview = new QPlainTextEdit;
		preview->setReadOnly(true);
		preview->setLineWrapMode(QPlainTextEdit::NoWrap);
		QFont mono("monospace"); mono.setStyleHint(QFont::Monospace); preview->setFont(mono);
		right->addWidget(preview, 1);
		auto* problem = new QLabel;
		problem->setWordWrap(true);
		right->addWidget(problem);
		auto* openAfter = new QCheckBox(QObject::tr("Open the file afterwards"));
		right->addWidget(openAfter);
		auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
		bb->button(QDialogButtonBox::Ok)->setText(QObject::tr("Create"));
		right->addWidget(bb);

		auto typeOf = [table](int r) { auto* c = qobject_cast<QComboBox*>(table->cellWidget(r, 0)); return c ? c->currentText().trimmed() : QString(); };
		auto collect = [&] {
			QList<Arg> a;
			for (int r = 0; r < table->rowCount(); ++r)
				a.append({ typeOf(r), table->item(r, 1) ? table->item(r, 1)->text().trimmed() : QString(), table->item(r, 2) ? table->item(r, 2)->text() : QString() });
			return a;
		};
		auto selectedReturns = [&] {
			QStringList l;
			for (int i = 0; i < rets->count(); ++i) if (rets->item(i)->checkState() == Qt::Checked) l << rets->item(i)->data(Qt::UserRole).toString();
			return l;
		};
		auto fileName = [&] {
			QString n = name->text().trimmed();
			if (!n.isEmpty() && !n.endsWith(".xs", Qt::CaseInsensitive)) n += ".xs";
			return n;
		};
		auto update = [&] {
			QString bad;
			const QString n = fileName();
			if (name->text().trimmed().isEmpty()) bad = QObject::tr("Enter a name.");
			else if (n.contains('/') || n.contains('\\') || n.contains(QRegularExpression("[<>:\"|?*]"))) bad = QObject::tr("The name cannot contain / \\ < > : \" | ? *");
			else if (folder->currentIndex() < 0) bad = QObject::tr("There is no folder to create the file in; add a script folder to the project first.");
			else if (QFileInfo::exists(folder->currentData().toString() + "/" + n)) bad = QObject::tr("%1 already exists in that folder.").arg(n);
			if (bad.isEmpty() && !validName(fn->text().trimmed(), false)) bad = QObject::tr("The function name is not valid.");
			QSet<QString> seen;
			const QList<Arg> args = collect();
			for (int i = 0; bad.isEmpty() && i < args.size(); ++i)
			{
				if (args[i].type.isEmpty()) bad = QObject::tr("Argument %1 has no type.").arg(i + 1);
				else if (!validName(args[i].name, true)) bad = QObject::tr("Argument %1: the name must start with a letter and use letters, digits, _ or . only.").arg(i + 1);
				else if (seen.contains(args[i].name.startsWith('$') ? args[i].name : "$" + args[i].name)) bad = QObject::tr("Argument %1: the name is used twice.").arg(i + 1);
				seen.insert(args[i].name.startsWith('$') ? args[i].name : "$" + args[i].name);
			}
			problem->setText(bad.isEmpty() ? QString() : QStringLiteral("<span style='color:#b3261e'>%1</span>").arg(bad.toHtmlEscaped()));
			bb->button(QDialogButtonBox::Ok)->setEnabled(bad.isEmpty());
			preview->setPlainText(buildScript(version->value(), desc->text(), selectedReturns(), fn->text().trimmed(), args));
		};

		auto addRow = [&](const QString& type, const QString& nm) {
			const int r = table->rowCount();
			table->insertRow(r);
			auto* c = new QComboBox;
			c->setEditable(true);
			c->addItems(argTypes);
			c->setCurrentText(type);
			c->setToolTip(QObject::tr("A parameter type; several can be allowed with | (e.g. NUMBER|STRING)"));
			table->setCellWidget(r, 0, c);
			table->setItem(r, 1, new QTableWidgetItem(nm));
			table->setItem(r, 2, new QTableWidgetItem);
			QObject::connect(c, &QComboBox::currentTextChanged, &dlg, update);
		};
		QObject::connect(add, &QPushButton::clicked, &dlg, [&] { addRow(argTypes.contains("NUMBER") ? "NUMBER" : argTypes.value(0), QString("arg%1").arg(table->rowCount() + 1)); update(); });
		QObject::connect(del, &QPushButton::clicked, &dlg, [&] {
			QList<int> rows;
			for (const QModelIndex& i : table->selectionModel()->selectedRows()) rows << i.row();
			std::sort(rows.begin(), rows.end(), std::greater<int>());
			for (int r : rows) table->removeRow(r);
			update();
		});
		auto move = [&](int dir) {
			const int r = table->currentRow(), t = r + dir;
			if (r < 0 || t < 0 || t >= table->rowCount()) return;
			const QString ty = typeOf(r), n = table->item(r, 1)->text(), d = table->item(r, 2)->text();
			const QString ty2 = typeOf(t), n2 = table->item(t, 1)->text(), d2 = table->item(t, 2)->text();
			qobject_cast<QComboBox*>(table->cellWidget(r, 0))->setCurrentText(ty2); table->item(r, 1)->setText(n2); table->item(r, 2)->setText(d2);
			qobject_cast<QComboBox*>(table->cellWidget(t, 0))->setCurrentText(ty); table->item(t, 1)->setText(n); table->item(t, 2)->setText(d);
			table->selectRow(t);
			update();
		};
		QObject::connect(up, &QPushButton::clicked, &dlg, [&] { move(-1); });
		QObject::connect(down, &QPushButton::clicked, &dlg, [&] { move(1); });
		QObject::connect(table, &QTableWidget::itemChanged, &dlg, [&] { update(); });
		QObject::connect(rets, &QListWidget::itemChanged, &dlg, [&] { update(); });
		for (QLineEdit* e : { name, fn, desc }) QObject::connect(e, &QLineEdit::textChanged, &dlg, [&] { update(); });
		QObject::connect(version, QOverload<int>::of(&QSpinBox::valueChanged), &dlg, [&] { update(); });
		QObject::connect(folder, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, [&] { update(); });
		// a library is a set of functions: pick a library folder, and the function name can be chosen
		auto kindChanged = [&] {
			const bool lib = kindLib->isChecked();
			fn->setEnabled(lib);
			if (!lib) fn->setText("main"); else if (fn->text() == "main") fn->setText("myFunction");
			fillFolders(lib);
			update();
		};
		QObject::connect(kindLib, &QRadioButton::toggled, &dlg, kindChanged);
		QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
		QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
			const QString path = folder->currentData().toString() + "/" + fileName();
			QDir().mkpath(QFileInfo(path).absolutePath());
			QFile f(path);
			if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(preview->toPlainText().toUtf8()) < 0)
			{
				QMessageBox::warning(&dlg, QObject::tr("New script"), QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(path)));
				return;
			}
			f.close();
			if (out) { out->file = path; out->library = kindLib->isChecked(); out->openAfter = openAfter->isChecked(); }
			dlg.accept();
		});
		update();
		name->setFocus();
		return dlg.exec() == QDialog::Accepted;
	}
}
