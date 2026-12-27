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
#include <QGroupBox>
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

	static QString signature(const QStringList& returns, const QString& function, const QList<Arg>& args)
	{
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
		return "function " + ret + function + "(" + a.join(", ") + ")";
	}

	QString buildScript(int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args)
	{
		QString s;
		QString d = description.trimmed();
		d.replace('"', '\'').replace('\n', ' ');
		if (!d.isEmpty()) s += "#DESCRIPTION \"" + d + "\"\n";
		s += "#VERSION " + QString::number(version) + "\n\n";
		s += signature(returns, function, args) + "\n{\n\t// TODO: the script body\n\t" + defaultReturn(returns) + "\n}\n";
		return s;
	}


	// the end of a string, comment or the like at i (or i when there is nothing to skip)
	static int skipNonCode(const QString& t, int i)
	{
		if (t[i] == '"') { int j = i + 1; while (j < t.size() && t[j] != '"' && t[j] != '\n') ++j; return j < t.size() ? j + 1 : j; }
		if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '/') { int j = i; while (j < t.size() && t[j] != '\n') ++j; return j; }
		if (t[i] == '/' && i + 1 < t.size() && t[i + 1] == '*') { const int j = t.indexOf("*/", i + 2); return j < 0 ? t.size() : j + 2; }
		return i;
	}

	static QString unquote(QString v)
	{
		v = v.trimmed();
		if (v.size() >= 2 && v.startsWith('"') && v.endsWith('"')) v = v.mid(1, v.size() - 2);
		return v;
	}

	Parsed parseScript(const QString& t)
	{
		Parsed p;
		static const QRegularExpression rxDesc("^[ \\t]*#DESCRIPTION\\b(.*)$", QRegularExpression::MultilineOption);
		static const QRegularExpression rxVer("^[ \\t]*#VERSION\\b[ \\t]*(\\d+)", QRegularExpression::MultilineOption);
		auto m = rxDesc.match(t);
		if (m.hasMatch()) { p.hasDescription = true; p.description = unquote(m.captured(1)); }
		m = rxVer.match(t);
		if (m.hasMatch()) { p.hasVersion = true; p.version = m.captured(1).toInt(); }

		// the first function declaration at code level (a function called main is preferred)
		struct Cand { int start, open, close; };
		QList<Cand> cands;
		for (int i = 0; i < t.size();)
		{
			const int j = skipNonCode(t, i);
			if (j != i) { i = j; continue; }
			const bool boundary = i == 0 || !(t[i - 1].isLetterOrNumber() || t[i - 1] == '_' || t[i - 1] == '.' || t[i - 1] == '$');
			if (boundary && t.mid(i, 8) == "function" && i + 8 < t.size() && t[i + 8].isSpace())
			{
				int k = i + 8, open = -1;
				while (k < t.size()) { const int s2 = skipNonCode(t, k); if (s2 != k) { k = s2; continue; } if (t[k] == '(') { open = k; break; } if (t[k] == '{' || t[k] == ';') break; ++k; }
				if (open > 0)
				{
					int c = open + 1, close = -1;
					while (c < t.size()) { const int s2 = skipNonCode(t, c); if (s2 != c) { c = s2; continue; } if (t[c] == ')') { close = c; break; } ++c; }
					if (close > 0) { cands.append({ i, open, close }); i = close + 1; continue; }
				}
			}
			++i;
		}
		if (cands.isEmpty()) { p.error = QObject::tr("No function declaration was found in the file."); return p; }
		Cand c = cands.first();
		for (const Cand& x : cands)
		{
			const QString pre = t.mid(x.start + 8, x.open - x.start - 8).trimmed();
			if (pre == "main" || pre.endsWith(" main") || pre.endsWith("\tmain") || pre.endsWith("|main")) { c = x; break; }
		}
		p.fnStart = c.start; p.fnEnd = c.close + 1;
		// return types and the name
		QString pre = t.mid(c.start + 8, c.open - c.start - 8);
		pre.remove(QRegularExpression("//[^\\n]*")).remove(QRegularExpression("/\\*.*?\\*/", QRegularExpression::DotMatchesEverythingOption));
		pre = pre.simplified();
		const int sp = pre.lastIndexOf(' ');
		p.function = sp < 0 ? pre : pre.mid(sp + 1);
		QString rets = sp < 0 ? QString() : pre.left(sp);
		rets.remove(' ');
		if (rets.compare("void", Qt::CaseInsensitive) == 0) p.returns = { "DATATYPE_NULL" };
		else if (!rets.isEmpty()) p.returns = rets.split('|', Qt::SkipEmptyParts);
		if (p.function.isEmpty()) { p.error = QObject::tr("The function has no name."); return p; }
		// the arguments: TYPE $name "description", separated by commas outside quotes
		const QString inner = t.mid(c.open + 1, c.close - c.open - 1);
		QStringList parts;
		QString cur;
		bool q = false;
		for (QChar ch : inner)
		{
			if (ch == '"') q = !q;
			if (ch == ',' && !q) { parts << cur; cur.clear(); } else cur += ch;
		}
		if (!cur.trimmed().isEmpty() || !parts.isEmpty()) parts << cur;
		for (const QString& raw : parts)
		{
			const QString a = raw.trimmed();
			const int d = a.indexOf('$');
			if (d < 0) { p.error = QObject::tr("Could not read the argument \"%1\".").arg(a); return p; }
			int e = d + 1;
			while (e < a.size() && !a[e].isSpace()) ++e;
			Arg x;
			x.type = a.left(d).simplified().remove(' ');
			x.name = a.mid(d, e - d);
			x.description = unquote(a.mid(e));
			if (x.type.isEmpty()) { p.error = QObject::tr("The argument %1 has no type.").arg(x.name); return p; }
			p.args.append(x);
		}
		p.ok = true;
		return p;
	}

	QString applyDetails(const QString& text, const Parsed& p, int version, const QString& description, const QStringList& returns, const QString& function, const QList<Arg>& args)
	{
		QString s = text;
		// the function header first (it is after the directives, so its offsets are still right)
		s.replace(p.fnStart, p.fnEnd - p.fnStart, signature(returns, function, args));
		QString d = description.trimmed();
		d.replace('"', '\'').replace('\n', ' ');
		static const QRegularExpression rxDesc("^[ \\t]*#DESCRIPTION\\b.*$\\n?", QRegularExpression::MultilineOption);
		static const QRegularExpression rxVer("^([ \\t]*)#VERSION\\b.*$", QRegularExpression::MultilineOption);
		const QString verLine = "#VERSION " + QString::number(version);
		const QString descLine = d.isEmpty() ? QString() : "#DESCRIPTION \"" + d + "\"\n";
		if (p.hasDescription) s.replace(rxDesc, QString());   // removed here, written again just before the version
		if (p.hasVersion)
		{
			auto m = rxVer.match(s);
			s.replace(m.capturedStart(), m.capturedLength(), descLine.isEmpty() ? verLine : descLine + verLine);
		}
		else s.prepend(descLine + verLine + "\n" + (s.startsWith('\n') ? "" : "\n"));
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

		// edit mode: read the existing file first
		const bool editing = !opt.editFile.isEmpty();
		QString origText;
		Parsed P;
		bool origCrlf = false, origBom = false;
		if (editing)
		{
			QFile rf(opt.editFile);
			if (!rf.open(QIODevice::ReadOnly)) { QMessageBox::warning(parent, QObject::tr("Edit details"), QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(opt.editFile))); return false; }
			QByteArray raw = rf.readAll();
			rf.close();
			origBom = raw.startsWith("\xEF\xBB\xBF");
			if (origBom) raw.remove(0, 3);
			origCrlf = raw.contains("\r\n");
			origText = QString::fromUtf8(raw);
			if (origText.contains(QChar::ReplacementCharacter)) origText = QString::fromLatin1(raw);   // not UTF-8: read as Latin-1, written back as UTF-8
			origText.replace("\r\n", "\n");
			P = parseScript(origText);
			if (!P.ok) { QMessageBox::warning(parent, QObject::tr("Edit details"), QObject::tr("%1 cannot be edited here:\n%2").arg(QDir::toNativeSeparators(opt.editFile), P.error)); return false; }
		}

		QDialog dlg(parent);
		dlg.setWindowTitle(editing ? QObject::tr("Edit details - %1").arg(QFileInfo(opt.editFile).fileName()) : QObject::tr("New script"));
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

		// the script's compile settings: kept in the project
		auto* settings = new QGroupBox(QObject::tr("Compile settings"));
		auto* sform = new QFormLayout(settings);
		auto* outFmt = new QComboBox;
		outFmt->addItem(QObject::tr("Project default (%1)").arg(opt.projectFormat == "pck" ? QObject::tr("packed .pck") : QObject::tr("XML .xml")), QString());
		outFmt->addItem(QObject::tr("XML (.xml)"), "xml");
		outFmt->addItem(QObject::tr("Packed (.pck)"), "pck");
		outFmt->setCurrentIndex(qMax(0, outFmt->findData(opt.outputFormat)));
		sform->addRow(QObject::tr("Output format"), outFmt);
		auto* autoVer = new QComboBox;
		autoVer->addItem(QObject::tr("Project setting (%1)").arg(opt.projectAutoVersion ? QObject::tr("on") : QObject::tr("off")), QString());
		autoVer->addItem(QObject::tr("Always"), "on");
		autoVer->addItem(QObject::tr("Never"), "off");
		autoVer->setCurrentIndex(qMax(0, autoVer->findData(opt.autoVersion)));
		autoVer->setToolTip(QObject::tr("Raise #VERSION when the script has changed since it was last compiled"));
		sform->addRow(QObject::tr("Auto version"), autoVer);
		left->addWidget(settings);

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
			if (editing) {}
			else if (name->text().trimmed().isEmpty()) bad = QObject::tr("Enter a name.");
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
			if (editing) preview->setPlainText(applyDetails(origText, P, version->value(), desc->text(), selectedReturns(), fn->text().trimmed(), args));
			else preview->setPlainText(buildScript(version->value(), desc->text(), selectedReturns(), fn->text().trimmed(), args));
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
			settings->setEnabled(!lib);   // a library is not compiled by itself
			if (editing) { update(); return; }
			fn->setEnabled(lib);
			if (!lib) fn->setText("main"); else if (fn->text() == "main") fn->setText("myFunction");
			fillFolders(lib);
			update();
		};
		QObject::connect(kindLib, &QRadioButton::toggled, &dlg, kindChanged);
		QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
		QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
			const QString path = editing ? opt.editFile : folder->currentData().toString() + "/" + fileName();
			QDir().mkpath(QFileInfo(path).absolutePath());
			if (editing && preview->toPlainText() == origText)   // only compile settings changed: leave the file alone
			{
				if (out) { out->file = path; out->library = kindLib->isChecked(); out->openAfter = false; out->outputFormat = outFmt->currentData().toString(); out->autoVersion = autoVer->currentData().toString(); }
				dlg.accept();
				return;
			}
			QFile f(path);
			QString outText = preview->toPlainText();
			if (editing && origCrlf) outText.replace("\n", "\r\n");
			QByteArray bytes = outText.toUtf8();
			if (editing && origBom) bytes.prepend("\xEF\xBB\xBF");
			if (!f.open(editing ? (QIODevice::WriteOnly | QIODevice::Truncate) : (QIODevice::WriteOnly | QIODevice::NewOnly)) || f.write(bytes) < 0)
			{
				QMessageBox::warning(&dlg, QObject::tr("New script"), QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(path)));
				return;
			}
			f.close();
			if (out) { out->file = path; out->library = kindLib->isChecked(); out->openAfter = openAfter->isChecked(); out->outputFormat = outFmt->currentData().toString(); out->autoVersion = autoVer->currentData().toString(); }
			dlg.accept();
		});
		if (editing)
		{
			{
				QSignalBlocker b1(kindScript), b2(kindLib);
				kindLib->setChecked(opt.editLibrary); kindScript->setChecked(!opt.editLibrary);
			}
			settings->setEnabled(!opt.editLibrary);
			name->setText(QFileInfo(opt.editFile).fileName()); name->setEnabled(false);
			{
				QSignalBlocker sb(folder);
				folder->clear();
				folder->addItem(QDir::toNativeSeparators(QFileInfo(opt.editFile).absolutePath()), QFileInfo(opt.editFile).absolutePath());
			}
			folder->setEnabled(false);
			fn->setText(P.function);
			fn->setEnabled(opt.editLibrary || P.function != "main");
			fn->setToolTip(QObject::tr("The name of the function that is edited (a script's entry point is main)."));
			version->setValue(P.version);
			desc->setText(P.description);
			for (const QString& r : P.returns)
			{
				const QString up = r.toUpper();
				bool found = false;
				for (int i = 0; i < rets->count() && !found; ++i)
				{
					const QString code = rets->item(i)->data(Qt::UserRole).toString();
					if (code.compare(r, Qt::CaseInsensitive) == 0 || code.compare("DATATYPE_" + up, Qt::CaseInsensitive) == 0) { rets->item(i)->setData(Qt::UserRole, r); rets->item(i)->setCheckState(Qt::Checked); found = true; }   // keeps the spelling used in the file
				}
				if (!found)
				{
					auto* it = new QListWidgetItem(r, rets);
					it->setData(Qt::UserRole, r);
					it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
					it->setCheckState(Qt::Checked);
				}
			}
			for (const Arg& a : P.args) { addRow(a.type, a.name); table->item(table->rowCount() - 1, 2)->setText(a.description); }
			bb->button(QDialogButtonBox::Ok)->setText(QObject::tr("Save"));
			openAfter->setVisible(false);
		}
		update();
		name->setFocus();
		return dlg.exec() == QDialog::Accepted;
	}

	bool editFile(const QString& file, const Options& opt, Result* out, QWidget* parent)
	{
		Options o = opt;
		o.editFile = file;
		return run(parent, o, out);
	}
}
