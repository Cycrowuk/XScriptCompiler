#include "PatchPage.h"
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTreeWidget>
#include <QVBoxLayout>

PatchPage::PatchPage(QWidget* parent) : QWidget(parent)
{
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(16, 14, 16, 12);
	auto* head = new QLabel(tr("Build a patch"));
	head->setObjectName("pageTitle");
	QFont hf = head->font(); hf.setPointSizeF(hf.pointSizeF() * 1.3); hf.setBold(true); head->setFont(hf);
	v->addWidget(head);
	auto* note = new QLabel(tr("Load a complete, modified game XML. It is compared with the base game XML, the differences are listed, and a patch is generated from the ones you keep ticked. "
		"Entries are matched by their id / name / code, so reordering is not reported."));
	note->setWordWrap(true);
	note->setObjectName("muted");
	v->addWidget(note);

	auto* row1 = new QHBoxLayout;
	row1->addWidget(new QLabel(tr("Base XML")));
	_base = new QLineEdit;
	_base->setPlaceholderText(tr("the original game XML (the project's game XML by default)"));
	auto* b1 = new QPushButton(tr("Browse..."));
	row1->addWidget(_base, 1); row1->addWidget(b1);
	v->addLayout(row1);
	auto* row2 = new QHBoxLayout;
	row2->addWidget(new QLabel(tr("Modified XML")));
	_modified = new QLineEdit;
	_modified->setPlaceholderText(tr("the complete XML containing your changes"));
	auto* b2 = new QPushButton(tr("Browse..."));
	auto* go = new QPushButton(tr("Compare"));
	go->setDefault(true);
	row2->addWidget(_modified, 1); row2->addWidget(b2); row2->addWidget(go);
	v->addLayout(row2);

	_summary = new QLabel;
	_summary->setWordWrap(true);
	v->addWidget(_summary);

	auto* split = new QSplitter(Qt::Horizontal);
	_list = new QTreeWidget;
	_list->setColumnCount(3);
	_list->setHeaderLabels({ tr("Change"), tr("Type"), tr("Details") });
	_list->setRootIsDecorated(false);
	_list->setUniformRowHeights(true);
	_list->header()->setSectionResizeMode(0, QHeaderView::Interactive);
	_list->setColumnWidth(0, 300);
	_list->setColumnWidth(1, 70);
	split->addWidget(_list);
	_preview = new QPlainTextEdit;
	_preview->setReadOnly(true);
	_preview->setLineWrapMode(QPlainTextEdit::NoWrap);
	QFont mono("monospace"); mono.setStyleHint(QFont::Monospace); _preview->setFont(mono);
	split->addWidget(_preview);
	split->setStretchFactor(0, 3);
	split->setStretchFactor(1, 2);
	v->addWidget(split, 1);

	auto* row3 = new QHBoxLayout;
	auto* all = new QPushButton(tr("Select all"));
	auto* none = new QPushButton(tr("Select none"));
	_btnSave = new QPushButton(tr("Save patch..."));
	_btnUse = new QPushButton(tr("Save and use in project..."));
	_btnUse->setToolTip(tr("Saves the patch and sets it as the patch file of the open project"));
	row3->addWidget(all); row3->addWidget(none); row3->addStretch(1); row3->addWidget(_btnSave); row3->addWidget(_btnUse);
	v->addLayout(row3);
	_btnSave->setEnabled(false);
	_btnUse->setEnabled(false);
	_btnUse->setVisible(false);

	connect(b1, &QPushButton::clicked, this, [this] {
		const QString f = QFileDialog::getOpenFileName(this, tr("Base game XML"), _base->text(), tr("XML (*.xml);;All files (*)"));
		if (!f.isEmpty()) _base->setText(QDir::toNativeSeparators(f));
	});
	connect(b2, &QPushButton::clicked, this, [this] {
		const QString f = QFileDialog::getOpenFileName(this, tr("Modified game XML"), _modified->text().isEmpty() ? _base->text() : _modified->text(), tr("XML (*.xml);;All files (*)"));
		if (!f.isEmpty()) { _modified->setText(QDir::toNativeSeparators(f)); onCompare(); }
	});
	connect(go, &QPushButton::clicked, this, &PatchPage::onCompare);
	connect(_modified, &QLineEdit::returnPressed, this, &PatchPage::onCompare);
	connect(all, &QPushButton::clicked, this, [this] { setAllChecked(true); });
	connect(none, &QPushButton::clicked, this, [this] { setAllChecked(false); });
	connect(_list, &QTreeWidget::itemChanged, this, [this] { onItemChanged(); });
	connect(_btnSave, &QPushButton::clicked, this, [this] { savePatch(false); });
	connect(_btnUse, &QPushButton::clicked, this, [this] { savePatch(true); });
}

void PatchPage::setProjectAvailable(bool on) { _btnUse->setVisible(on); }

void PatchPage::refreshBase()
{
	if (_base->text().trimmed().isEmpty() && _baseProvider) _base->setText(QDir::toNativeSeparators(_baseProvider()));
}

static QByteArray readAll(const QString& f, QString* err)
{
	QFile file(f);
	if (!file.open(QIODevice::ReadOnly)) { *err = QObject::tr("Could not open %1").arg(QDir::toNativeSeparators(f)); return {}; }
	return file.readAll();
}

void PatchPage::onCompare()
{
	QString b = _base->text().trimmed(), m = _modified->text().trimmed();
	if (b.isEmpty() && _baseProvider) { b = _baseProvider(); _base->setText(QDir::toNativeSeparators(b)); }
	if (b.isEmpty() || m.isEmpty()) { _summary->setText(tr("<span style='color:#b3261e'>Choose the base XML and the modified XML.</span>")); return; }
	compare(b, m);
}

bool PatchPage::compare(const QString& baseFile, const QString& modifiedFile)
{
	_list->clear();
	_preview->clear();
	_changes.clear();
	_baseFile = baseFile; _modFile = modifiedFile;
	_base->setText(QDir::toNativeSeparators(baseFile));
	_modified->setText(QDir::toNativeSeparators(modifiedFile));
	QString err;
	const QByteArray ba = readAll(baseFile, &err);
	if (!err.isEmpty()) { _summary->setText(QStringLiteral("<span style='color:#b3261e'>%1</span>").arg(err.toHtmlEscaped())); _btnSave->setEnabled(false); _btnUse->setEnabled(false); return false; }
	const QByteArray ma = readAll(modifiedFile, &err);
	if (!err.isEmpty()) { _summary->setText(QStringLiteral("<span style='color:#b3261e'>%1</span>").arg(err.toHtmlEscaped())); _btnSave->setEnabled(false); _btnUse->setEnabled(false); return false; }
	const xmlpatch::DiffResult r = xmlpatch::diff(ba, ma);
	if (!r.ok) { _summary->setText(QStringLiteral("<span style='color:#b3261e'>%1</span>").arg(r.error.toHtmlEscaped())); _btnSave->setEnabled(false); _btnUse->setEnabled(false); return false; }
	_changes = r.changes;
	_exact = r.exact;
	_blockUpdate = true;
	static const char* kinds[] = { "Set", "Add", "Remove", "Replace" };
	for (const xmlpatch::Change& c : _changes)
	{
		auto* it = new QTreeWidgetItem(_list);
		it->setText(0, c.summary);
		it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
		it->setCheckState(0, Qt::Checked);
		it->setText(1, QObject::tr(kinds[c.kind]));
		it->setText(2, QString(c.detail).replace('\n', "; "));
		it->setToolTip(0, c.path);
		it->setToolTip(2, c.detail);
	}
	_blockUpdate = false;
	if (_changes.isEmpty())
		_summary->setText(tr("The two files have no differences."));
	else if (_exact)
		_summary->setText(tr("%1 change(s). Applying the whole patch to the base XML gives exactly the modified XML.").arg(_changes.size()));
	else
	{
		QByteArray patched;
		xmlpatch::apply(ba, xmlpatch::assemble(_changes), &patched);
		QString first;
		xmlpatch::equivalent(patched, ma, &first);
		_summary->setText(tr("%1 change(s). <span style='color:#b3261e'>The patch does not reproduce the modified XML exactly</span> (probably entries that were moved%2).")
			.arg(_changes.size()).arg(first.isEmpty() ? QString() : tr(", first difference near %1").arg(first.toHtmlEscaped())));
	}
	updatePreview();
	emit statusMessage(tr("Compared %1 with %2: %3 change(s)").arg(QFileInfo(modifiedFile).fileName(), QFileInfo(baseFile).fileName()).arg(_changes.size()));
	return true;
}

void PatchPage::setAllChecked(bool on)
{
	_blockUpdate = true;
	for (int i = 0; i < _list->topLevelItemCount(); ++i) _list->topLevelItem(i)->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
	_blockUpdate = false;
	updatePreview();
}

void PatchPage::onItemChanged() { if (!_blockUpdate) updatePreview(); }

QByteArray PatchPage::patchText() const
{
	QList<xmlpatch::Change> sel;
	for (int i = 0; i < _list->topLevelItemCount() && i < _changes.size(); ++i)
		if (_list->topLevelItem(i)->checkState(0) == Qt::Checked) sel << _changes[i];
	return xmlpatch::assemble(sel, tr("Generated by XScript Studio: %1 compared with %2").arg(QFileInfo(_modFile).fileName(), QFileInfo(_baseFile).fileName()));
}

void PatchPage::updatePreview()
{
	int n = 0;
	for (int i = 0; i < _list->topLevelItemCount(); ++i) if (_list->topLevelItem(i)->checkState(0) == Qt::Checked) ++n;
	_preview->setPlainText(QString::fromUtf8(patchText()));
	_btnSave->setEnabled(n > 0);
	_btnUse->setEnabled(n > 0);
	_btnSave->setText(n > 0 && n < _changes.size() ? tr("Save patch (%1 of %2)...").arg(n).arg(_changes.size()) : tr("Save patch..."));
}

void PatchPage::savePatch(bool useInProject)
{
	QString start = _folder.isEmpty() ? QFileInfo(_modFile).absolutePath() : _folder + "/data";
	start += "/" + QFileInfo(_modFile).completeBaseName() + ".xspatch";
	const QString f = QFileDialog::getSaveFileName(this, tr("Save XML patch"), start, tr("XML patch (*.xspatch *.xml)"));
	if (f.isEmpty()) return;
	QDir().mkpath(QFileInfo(f).absolutePath());
	QFile out(f);
	if (!out.open(QIODevice::WriteOnly) || out.write(patchText()) < 0) { QMessageBox::warning(this, tr("Save XML patch"), tr("Could not write %1").arg(QDir::toNativeSeparators(f))); return; }
	out.close();
	emit statusMessage(tr("Saved %1").arg(QDir::toNativeSeparators(f)));
	if (useInProject) emit useAsProjectPatch(f);
}
