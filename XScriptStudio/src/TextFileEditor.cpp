#include "TextFileEditor.h"
#include "LibBridge.h"
#include <QApplication>
#include <QDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QIntValidator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QSet>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QFontDatabase>
#include <QMap>
#include <QList>
#include <QPair>

namespace texteditor
{
	namespace
	{
		struct Row { int page = 0, id = 0; QString text; };
		struct Doc
		{
			int language = 0;
			QMap<int, QList<QPair<QString, QString>>> pageAttributes;   // page id -> its attributes (title, descr, voice ...), kept as they are
			QList<int> pageOrder;
			QList<Row> rows;
		};

		// <language id="44"><page id="399620" title="..." voice="N"><t id="5">text</t></page></language>
		bool readDoc(const QString& file, Doc& d, QString* error)
		{
			std::wstring content;
			if (!bridge::readCompiledScript(QDir::toNativeSeparators(file).toStdWString(), content)) { *error = QObject::tr("Could not read %1").arg(QDir::toNativeSeparators(file)); return false; }
			QXmlStreamReader xr(QString::fromStdWString(content));
			int page = 0;
			while (!xr.atEnd())
			{
				xr.readNext();
				if (!xr.isStartElement()) continue;
				if (xr.name() == QLatin1String("language")) d.language = xr.attributes().value("id").toInt();
				else if (xr.name() == QLatin1String("page"))
				{
					page = xr.attributes().value("id").toInt();
					if (!d.pageAttributes.contains(page))
					{
						d.pageOrder << page;
						QList<QPair<QString, QString>> attrs;
						for (const QXmlStreamAttribute& a : xr.attributes()) if (a.name() != QLatin1String("id")) attrs << qMakePair(a.name().toString(), a.value().toString());
						d.pageAttributes.insert(page, attrs);
					}
				}
				else if (xr.name() == QLatin1String("t"))
				{
					Row r; r.page = page; r.id = xr.attributes().value("id").toInt();
					r.text = xr.readElementText(QXmlStreamReader::IncludeChildElements);
					d.rows << r;
				}
			}
			if (xr.hasError() && d.rows.isEmpty()) { *error = QObject::tr("%1 is not valid XML:\n%2").arg(QDir::toNativeSeparators(file), xr.errorString()); return false; }
			return true;
		}

		bool writeDoc(const QString& file, const Doc& d, QString* error)
		{
			QByteArray xml;
			{
				QXmlStreamWriter w(&xml);
				w.setAutoFormatting(false);
				w.writeStartDocument(QStringLiteral("1.0"), true);
				w.writeCharacters(QStringLiteral("\n"));
				w.writeStartElement("language");
				w.writeAttribute("id", QString::number(d.language));
				QList<int> pages = d.pageOrder;
				for (const Row& r : d.rows) if (!pages.contains(r.page)) pages << r.page;   // a page added in the editor
				for (int pg : pages)
				{
					bool any = false;
					for (const Row& r : d.rows) if (r.page == pg) { any = true; break; }
					if (!any) continue;
					w.writeCharacters(QStringLiteral("\n "));
					w.writeStartElement("page");
					w.writeAttribute("id", QString::number(pg));
					const auto attrs = d.pageAttributes.value(pg);
					if (attrs.isEmpty()) { w.writeAttribute("title", QString()); w.writeAttribute("descr", QString()); w.writeAttribute("voice", "N"); }
					for (const auto& a : attrs) w.writeAttribute(a.first, a.second);
					QList<Row> inPage;
					for (const Row& r : d.rows) if (r.page == pg) inPage << r;
					std::stable_sort(inPage.begin(), inPage.end(), [](const Row& a, const Row& b) { return a.id < b.id; });
					for (const Row& r : inPage)
					{
						w.writeCharacters(QStringLiteral("\n  "));
						w.writeStartElement("t");
						w.writeAttribute("id", QString::number(r.id));
						w.writeCharacters(r.text);
						w.writeEndElement();
					}
					w.writeCharacters(QStringLiteral("\n "));
					w.writeEndElement();
				}
				w.writeCharacters(QStringLiteral("\n"));
				w.writeEndElement();
				w.writeEndDocument();
			}
			QSaveFile out(file);
			if (!out.open(QIODevice::WriteOnly)) { *error = QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(file)); return false; }
			out.write(xml);
			if (!out.commit()) { *error = QObject::tr("Could not write %1").arg(QDir::toNativeSeparators(file)); return false; }
			if (file.endsWith(".pck", Qt::CaseInsensitive) && !bridge::compressPck(QDir::toNativeSeparators(file).toStdWString())) { *error = QObject::tr("Could not pack %1").arg(QDir::toNativeSeparators(file)); return false; }
			return true;
		}
	}

	bool readTexts(const QString& file, int* language, QList<TextChange>& out, QString* error)
	{
		Doc doc; QString err;
		if (!readDoc(file, doc, &err)) { if (error) *error = err; return false; }
		if (language) *language = doc.language;
		for (const Row& r : doc.rows) out.append({ r.page, r.id, r.text });
		return true;
	}

	bool writeTexts(const QString& file, int language, const QList<TextChange>& texts, const QString& attributesFrom, QString* error)
	{
		Doc src; QString err;
		if (!attributesFrom.isEmpty() && !readDoc(attributesFrom, src, &err)) { if (error) *error = err; return false; }
		Doc d;
		d.language = language;
		d.pageAttributes = src.pageAttributes;
		d.pageOrder = src.pageOrder;
		for (const TextChange& c : texts) { Row r; r.page = c.page; r.id = c.id; r.text = c.text; d.rows << r; }
		QDir().mkpath(QFileInfo(file).absolutePath());
		if (!writeDoc(file, d, &err)) { if (error) *error = err; return false; }
		return true;
	}

	bool setTexts(const QString& file, const QList<TextChange>& changes, QString* error)
	{
		Doc doc;
		QString err;
		if (!readDoc(file, doc, &err)) { if (error) *error = err; return false; }
		for (const TextChange& c : changes)
		{
			bool found = false;
			for (Row& r : doc.rows) if (r.page == c.page && r.id == c.id) { r.text = c.text; found = true; break; }
			if (!found) { Row r; r.page = c.page; r.id = c.id; r.text = c.text; doc.rows << r; }
		}
		if (!writeDoc(file, doc, &err)) { if (error) *error = err; return false; }
		return true;
	}

	bool edit(QWidget* parent, const QString& file)
	{
		Doc doc;
		QString err;
		if (!readDoc(file, doc, &err)) { QMessageBox::warning(parent, QObject::tr("Edit texts"), err); return false; }

		QDialog dlg(parent);
		dlg.setWindowTitle(QObject::tr("Edit texts - %1").arg(QFileInfo(file).fileName()));
		auto* lay = new QVBoxLayout(&dlg);
		auto* info = new QLabel(QObject::tr("Language %1 - %2. The pages are as they are written in the file (with the game's text prefix). The file is saved in its own format (%3).")
			.arg(doc.language).arg(QDir::toNativeSeparators(file), file.endsWith(".pck", Qt::CaseInsensitive) ? QObject::tr("packed .pck") : QObject::tr("XML")));
		info->setWordWrap(true);
		info->setObjectName("muted");
		lay->addWidget(info);
		auto* filter = new QLineEdit;
		filter->setPlaceholderText(QObject::tr("Search the texts - or a page number, or page:id"));
		filter->setClearButtonEnabled(true);
		lay->addWidget(filter);

		auto* table = new QTableWidget(0, 3);
		table->setHorizontalHeaderLabels({ QObject::tr("Page"), QObject::tr("ID"), QObject::tr("Text") });
		table->verticalHeader()->setVisible(false);
		table->verticalHeader()->setDefaultSectionSize(22);
		table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
		table->setColumnWidth(0, 80); table->setColumnWidth(1, 60);
		table->setSelectionBehavior(QAbstractItemView::SelectRows);
		table->setSelectionMode(QAbstractItemView::ExtendedSelection);
		table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
		auto* detail = new QPlainTextEdit;
		detail->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
		detail->setPlaceholderText(QObject::tr("Select a text to edit all of it (several lines too)."));
		detail->setMaximumHeight(130);
		auto* split = new QSplitter(Qt::Vertical);
		split->addWidget(table); split->addWidget(detail);
		split->setStretchFactor(0, 1);
		lay->addWidget(split, 1);

		auto* buttons = new QHBoxLayout;
		auto* add = new QPushButton(QObject::tr("Add text"));
		auto* addPage = new QComboBox;   // the page the text is added to: one of the pages of the file, or a new number typed in
		addPage->setEditable(true);
		addPage->setValidator(new QIntValidator(0, 99999999, addPage));
		addPage->setMinimumWidth(110);
		addPage->setToolTip(QObject::tr("The page the new text is added to (a new page number can be typed). It gets the next id after the highest one on that page."));
		auto* del = new QPushButton(QObject::tr("Delete selected"));
		del->setEnabled(false);
		auto* count = new QLabel;
		buttons->addWidget(add); buttons->addWidget(new QLabel(QObject::tr("to page"))); buttons->addWidget(addPage); buttons->addWidget(del); buttons->addWidget(count, 1);
		lay->addLayout(buttons);
		auto* bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
		lay->addWidget(bb);

		auto textOf = [](const QString& t) { QString s = t; s.replace('\n', QStringLiteral(" \u23CE ")); return s; };   // one line in the table
		bool loading = true;
		auto fillRow = [&](int r, const Row& x) {
			auto* p = new QTableWidgetItem; p->setData(Qt::EditRole, x.page); p->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
			auto* i = new QTableWidgetItem; i->setData(Qt::EditRole, x.id); i->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
			auto* t = new QTableWidgetItem(textOf(x.text)); t->setData(Qt::UserRole, x.text); t->setFlags(t->flags() & ~Qt::ItemIsEditable);   // the text is edited below
			table->setItem(r, 0, p); table->setItem(r, 1, i); table->setItem(r, 2, t);
		};
		table->setRowCount(doc.rows.size());
		for (int r = 0; r < doc.rows.size(); ++r) fillRow(r, doc.rows[r]);
		loading = false;
		// the pages of the file in the drop down (the text typed in stays)
		auto refreshPages = [&] {
			const QString typed = addPage->currentText();
			QList<int> pages;
			for (int r = 0; r < table->rowCount(); ++r) { const int p = table->item(r, 0)->data(Qt::EditRole).toInt(); if (!pages.contains(p)) pages << p; }
			std::sort(pages.begin(), pages.end());
			addPage->clear();
			for (int p : pages) addPage->addItem(QString::number(p));
			addPage->setCurrentText(!typed.isEmpty() ? typed : (pages.isEmpty() ? QStringLiteral("0") : QString::number(pages.last())));
		};
		auto refreshCount = [&] { count->setText(QObject::tr("%n text(s)", "", table->rowCount())); refreshPages(); };
		refreshCount();
		QObject::connect(table, &QTableWidget::itemChanged, &dlg, [&](QTableWidgetItem* it) { if (!loading && it->column() == 0) refreshPages(); });

		auto applyFilter = [&] {
			const QString f = filter->text().trimmed();
			static const QRegularExpression pairRe(QStringLiteral("^(\\d+)\\s*[:,]\\s*(\\d+)$"));
			const auto m = pairRe.match(f);
			bool num = false; const int n = f.toInt(&num);
			for (int r = 0; r < table->rowCount(); ++r)
			{
				bool show = f.isEmpty();
				if (!show)
				{
					const int pg = table->item(r, 0)->data(Qt::EditRole).toInt(), id = table->item(r, 1)->data(Qt::EditRole).toInt();
					if (m.hasMatch()) show = pg == m.captured(1).toInt() && id == m.captured(2).toInt();
					else show = (num && (pg == n || id == n)) || table->item(r, 2)->data(Qt::UserRole).toString().contains(f, Qt::CaseInsensitive);
				}
				table->setRowHidden(r, !show);
			}
		};
		QObject::connect(filter, &QLineEdit::textChanged, &dlg, applyFilter);

		QObject::connect(table, &QTableWidget::currentCellChanged, &dlg, [&](int row) {
			loading = true;
			detail->setEnabled(row >= 0);
			detail->setPlainText(row >= 0 ? table->item(row, 2)->data(Qt::UserRole).toString() : QString());
			loading = false;
		});
		QObject::connect(detail, &QPlainTextEdit::textChanged, &dlg, [&] {
			const int row = table->currentRow();
			if (loading || row < 0) return;
			const QString t = detail->toPlainText();
			table->item(row, 2)->setData(Qt::UserRole, t);
			table->item(row, 2)->setText(textOf(t));
		});
		QObject::connect(table, &QTableWidget::itemSelectionChanged, &dlg, [&] { del->setEnabled(!table->selectedItems().isEmpty()); });
		QObject::connect(add, &QPushButton::clicked, &dlg, [&] {
			const int page = addPage->currentText().toInt();
			int id = 1;   // the next id after the highest one on that page
			for (int r = 0; r < table->rowCount(); ++r) if (table->item(r, 0)->data(Qt::EditRole).toInt() == page) id = qMax(id, table->item(r, 1)->data(Qt::EditRole).toInt() + 1);
			filter->clear();
			const int r = table->rowCount();
			table->insertRow(r);
			Row x; x.page = page; x.id = id;
			fillRow(r, x);
			table->setCurrentCell(r, 2);
			table->scrollToBottom();
			detail->setFocus();
			refreshCount();
		});
		QObject::connect(del, &QPushButton::clicked, &dlg, [&] {
			QList<int> rows;
			for (auto* it : table->selectedItems()) if (it->column() == 0 && !rows.contains(it->row())) rows << it->row();
			std::sort(rows.begin(), rows.end(), std::greater<int>());
			if (rows.isEmpty()) return;
			if (QMessageBox::question(&dlg, QObject::tr("Edit texts"), QObject::tr("Delete %n selected text(s)?", "", rows.size())) != QMessageBox::Yes) return;
			for (int r : rows) table->removeRow(r);
			refreshCount();
		});
		QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
		QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
			// the same page and id twice would make one of the texts unreachable
			QSet<QPair<int, int>> seen;
			Doc out = doc;
			out.rows.clear();
			for (int r = 0; r < table->rowCount(); ++r)
			{
				Row x; x.page = table->item(r, 0)->data(Qt::EditRole).toInt(); x.id = table->item(r, 1)->data(Qt::EditRole).toInt();
				x.text = table->item(r, 2)->data(Qt::UserRole).toString();
				if (seen.contains(qMakePair(x.page, x.id)))
				{
					QMessageBox::warning(&dlg, QObject::tr("Edit texts"), QObject::tr("The page %1 with the id %2 is used twice.").arg(x.page).arg(x.id));
					table->setCurrentCell(r, 0);
					return;
				}
				seen.insert(qMakePair(x.page, x.id));
				out.rows << x;
			}
			QString e;
			if (!writeDoc(file, out, &e)) { QMessageBox::warning(&dlg, QObject::tr("Edit texts"), e); return; }
			dlg.accept();
		});
		dlg.resize(820, 560);
		return dlg.exec() == QDialog::Accepted;
	}
}
