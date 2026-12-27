#include "DecompilePage.h"
#include "LibBridge.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QThread>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

static const char* kFilter = "Compiled scripts (*.xml *.pck);;All files (*)";

DecompilePage::DecompilePage(QWidget* parent) : QWidget(parent)
{
	setAcceptDrops(true);
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(16, 14, 16, 12);
	auto* head = new QLabel(tr("Decompile scripts"));
	QFont hf = head->font(); hf.setPointSizeF(hf.pointSizeF() * 1.3); hf.setBold(true); head->setFont(hf);
	v->addWidget(head);
	auto* note = new QLabel(tr("Turns compiled game scripts (.xml or .pck) back into XScript source (.xs). The data file has to be the one the scripts were made for. "
		"Add several scripts (or drop them here); each one is reported as succeeded or failed."));
	note->setWordWrap(true);
	note->setObjectName("muted");
	v->addWidget(note);

	auto* r1 = new QHBoxLayout;
	r1->addWidget(new QLabel(tr("Data file")));
	_data = new QLineEdit;
	_data->setPlaceholderText(tr("the .dat file (the project's data file by default)"));
	auto* b1 = new QPushButton(tr("Browse..."));
	r1->addWidget(_data, 1); r1->addWidget(b1);
	v->addLayout(r1);

	v->addWidget(new QLabel(tr("<b>Scripts to decompile</b>")));
	_list = new QListWidget;
	_list->setSelectionMode(QAbstractItemView::ExtendedSelection);
	_list->setMaximumHeight(150);
	v->addWidget(_list);
	auto* r2 = new QHBoxLayout;
	auto* addF = new QPushButton(tr("Add files..."));
	auto* addD = new QPushButton(tr("Add folder..."));
	addD->setToolTip(tr("Adds every .xml and .pck file in the folder and its sub-folders"));
	_remove = new QPushButton(tr("Remove"));
	_clear = new QPushButton(tr("Clear"));
	r2->addWidget(addF); r2->addWidget(addD); r2->addWidget(_remove); r2->addWidget(_clear); r2->addStretch(1);
	v->addLayout(r2);

	auto* r3 = new QHBoxLayout;
	r3->addWidget(new QLabel(tr("Output folder")));
	_out = new QLineEdit;
	_out->setPlaceholderText(tr("where the .xs files are written"));
	auto* b3 = new QPushButton(tr("Browse..."));
	_pick = new QComboBox;
	_pick->setToolTip(tr("Project script and library folders"));
	_pick->setVisible(false);
	connect(_pick, QOverload<int>::of(&QComboBox::activated), this, [this](int i) { const QString d = _pick->itemData(i).toString(); if (!d.isEmpty()) setOutputDir(d); });
	r3->addWidget(_out, 1); r3->addWidget(_pick); r3->addWidget(b3);
	v->addLayout(r3);
	auto* r4 = new QHBoxLayout;
	_ns = new QCheckBox(tr("Use namespaces (Utils::random instead of random)"));
	_over = new QCheckBox(tr("Overwrite existing files"));
	_run = new QPushButton(tr("Decompile"));
	_run->setDefault(true);
	r4->addWidget(_ns); r4->addWidget(_over); r4->addStretch(1); r4->addWidget(_run);
	v->addLayout(r4);

	_bar = new QProgressBar;
	_bar->setTextVisible(true);
	_bar->setVisible(false);
	v->addWidget(_bar);
	_summary = new QLabel;
	_summary->setWordWrap(true);
	v->addWidget(_summary);
	_results = new QTreeWidget;
	_results->setColumnCount(3);
	_results->setHeaderLabels({ tr("Script"), tr("Result"), tr("Details") });
	_results->setRootIsDecorated(false);
	_results->setUniformRowHeights(true);
	_results->setColumnWidth(0, 260);
	_results->setColumnWidth(1, 90);
	_results->setContextMenuPolicy(Qt::CustomContextMenu);
	v->addWidget(_results, 1);

	QSettings st;
	_ns->setChecked(st.value("decompile/namespace", false).toBool());
	_over->setChecked(st.value("decompile/overwrite", false).toBool());
	connect(_ns, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("decompile/namespace", on); });
	connect(_over, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("decompile/overwrite", on); });
	connect(b1, &QPushButton::clicked, this, [this] {
		const QString f = QFileDialog::getOpenFileName(this, tr("Data file"), _data->text(), tr("Data files (*.dat);;All files (*)"));
		if (!f.isEmpty()) setDataFile(f);
	});
	connect(b3, &QPushButton::clicked, this, [this] {
		const QString d = QFileDialog::getExistingDirectory(this, tr("Output folder"), _out->text());
		if (!d.isEmpty()) setOutputDir(d);
	});
	connect(addF, &QPushButton::clicked, this, [this] {
		const QString start = QSettings().value("decompile/lastDir").toString();
		const QStringList f = QFileDialog::getOpenFileNames(this, tr("Compiled scripts"), start, tr(kFilter));
		if (f.isEmpty()) return;
		QSettings().setValue("decompile/lastDir", QFileInfo(f.first()).absolutePath());
		addFiles(f);
	});
	connect(addD, &QPushButton::clicked, this, [this] {
		const QString d = QFileDialog::getExistingDirectory(this, tr("Folder with compiled scripts"), QSettings().value("decompile/lastDir").toString());
		if (d.isEmpty()) return;
		QSettings().setValue("decompile/lastDir", d);
		addFolder(d);
	});
	connect(_remove, &QPushButton::clicked, this, [this] { qDeleteAll(_list->selectedItems()); updateButtons(); });
	connect(_clear, &QPushButton::clicked, this, [this] { _list->clear(); updateButtons(); });
	connect(_list, &QListWidget::itemSelectionChanged, this, [this] { updateButtons(); });
	connect(_run, &QPushButton::clicked, this, [this] { start(); });
	connect(_results, &QTreeWidget::itemDoubleClicked, this, [](QTreeWidgetItem* it, int) {
		const QString f = it->data(0, Qt::UserRole + 1).toString();
		if (it->data(0, Qt::UserRole + 2).toBool() && QFileInfo::exists(f)) QDesktopServices::openUrl(QUrl::fromLocalFile(f));
	});
	connect(_results, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& p) {
		QTreeWidgetItem* it = _results->itemAt(p);
		if (!it) return;
		const QString out = it->data(0, Qt::UserRole + 1).toString();
		QMenu m(this);
		QAction* open = m.addAction(tr("Open the .xs file"), this, [out] { QDesktopServices::openUrl(QUrl::fromLocalFile(out)); });
		open->setEnabled(it->data(0, Qt::UserRole + 2).toBool() && QFileInfo::exists(out));
		m.addAction(tr("Show the output folder"), this, [out] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(out).absolutePath())); });
		m.exec(_results->viewport()->mapToGlobal(p));
	});
	updateButtons();
}

void DecompilePage::updateButtons()
{
	_remove->setEnabled(!_list->selectedItems().isEmpty() && !_running);
	_clear->setEnabled(_list->count() > 0 && !_running);
	_run->setEnabled(_list->count() > 0 && !_running);
}

void DecompilePage::setRunning(bool on)
{
	_running = on;
	_bar->setVisible(on);
	_data->setEnabled(!on); _out->setEnabled(!on); _pick->setEnabled(!on); _list->setEnabled(!on);
	updateButtons();
}

void DecompilePage::refreshDefaults()
{
	_pick->clear();
	const auto ch = _choices ? _choices() : QList<QPair<QString, QString>>();
	if (!ch.isEmpty())
	{
		_pick->addItem(tr("Project folders..."), QString());
		for (const auto& c : ch) _pick->addItem(c.first, c.second);
	}
	_pick->setVisible(!ch.isEmpty());
	if (_data->text().trimmed().isEmpty())
	{
		QString d = _defData ? _defData() : QString();
		if (d.isEmpty()) d = QSettings().value("decompile/data").toString();
		if (!d.isEmpty()) _data->setText(QDir::toNativeSeparators(d));
	}
	if (_out->text().trimmed().isEmpty())
	{
		QString d = _defOut ? _defOut() : QString();
		if (d.isEmpty()) d = QSettings().value("decompile/out").toString();
		if (!d.isEmpty()) _out->setText(QDir::toNativeSeparators(d));
	}
}

QString DecompilePage::outputDir() const { return QDir::cleanPath(QDir::fromNativeSeparators(_out->text().trimmed())); }

void DecompilePage::setDataFile(const QString& f) { _data->setText(QDir::toNativeSeparators(f)); QSettings().setValue("decompile/data", f); }
void DecompilePage::setOutputDir(const QString& d) { _out->setText(QDir::toNativeSeparators(d)); QSettings().setValue("decompile/out", d); }

void DecompilePage::addFiles(const QStringList& files)
{
	QSet<QString> have;
	for (int i = 0; i < _list->count(); ++i) have.insert(_list->item(i)->data(Qt::UserRole).toString());
	for (const QString& f : files)
	{
		const QString p = QDir::cleanPath(QFileInfo(f).absoluteFilePath());
		if (have.contains(p) || !QFileInfo(p).isFile()) continue;
		have.insert(p);
		auto* it = new QListWidgetItem(QDir::toNativeSeparators(p), _list);
		it->setData(Qt::UserRole, p);
	}
	updateButtons();
}

void DecompilePage::addFolder(const QString& dir)
{
	QStringList f;
	QDirIterator it(dir, { "*.xml", "*.pck" }, QDir::Files, QDirIterator::Subdirectories);
	while (it.hasNext()) f << it.next();
	f.sort(Qt::CaseInsensitive);
	addFiles(f);
}

void DecompilePage::dragEnterEvent(QDragEnterEvent* e) { if (e->mimeData()->hasUrls()) e->acceptProposedAction(); }
void DecompilePage::dropEvent(QDropEvent* e)
{
	QStringList files;
	for (const QUrl& u : e->mimeData()->urls())
	{
		const QString p = u.toLocalFile();
		if (QFileInfo(p).isDir()) addFolder(p); else files << p;
	}
	addFiles(files);
}

QTreeWidgetItem* DecompilePage::rowFor(const QString& file) const
{
	for (int i = 0; i < _results->topLevelItemCount(); ++i)
		if (_results->topLevelItem(i)->data(0, Qt::UserRole).toString() == file) return _results->topLevelItem(i);
	return nullptr;
}

bool DecompilePage::start()
{
	if (_running || _list->count() == 0) return false;
	const QString dataFile = _data->text().trimmed();
	if (dataFile.isEmpty() || !QFileInfo::exists(dataFile))
	{
		_summary->setText(tr("<span style='color:#b3261e'>Choose an existing data file.</span>"));
		return false;
	}
	QString outDir = _out->text().trimmed();
	if (outDir.isEmpty()) { _summary->setText(tr("<span style='color:#b3261e'>Choose the output folder.</span>")); return false; }
	if (!QDir().mkpath(outDir)) { _summary->setText(tr("<span style='color:#b3261e'>Could not create %1</span>").arg(outDir.toHtmlEscaped())); return false; }
	QSettings().setValue("decompile/data", dataFile);
	QSettings().setValue("decompile/out", outDir);

	_results->clear();
	_failed = 0; _done = 0;
	bridge::DecompileRequest req;
	req.dataFile = dataFile.toStdWString();
	req.outDir = QDir(outDir).absolutePath().toStdWString();
	req.useNamespace = _ns->isChecked();
	const QIcon none;
	QStringList todo;
	QSet<QString> usedNames;   // two inputs with the same name would write the same .xs
	for (int i = 0; i < _list->count(); ++i)
	{
		const QString f = _list->item(i)->data(Qt::UserRole).toString();
		const QString out = QDir(outDir).absoluteFilePath(QFileInfo(f).completeBaseName() + ".xs");
		auto* row = new QTreeWidgetItem(_results);
		row->setText(0, QFileInfo(f).fileName());
		row->setToolTip(0, QDir::toNativeSeparators(f));
		row->setData(0, Qt::UserRole, f);
		row->setData(0, Qt::UserRole + 1, out);
		const QString key = out.toLower();
		if (usedNames.contains(key)) { row->setText(1, tr("Failed")); row->setForeground(1, QColor("#b3261e")); row->setText(2, tr("Another script has the same name; it would overwrite the same .xs.")); ++_failed; ++_done; continue; }
		usedNames.insert(key);
		if (!_over->isChecked() && QFileInfo::exists(out)) { row->setText(1, tr("Failed")); row->setForeground(1, QColor("#b3261e")); row->setText(2, tr("%1 already exists (turn on \"Overwrite existing files\").").arg(QDir::toNativeSeparators(out))); ++_failed; ++_done; continue; }
		row->setText(1, tr("Waiting"));
		req.files.push_back(f.toStdWString());
		todo << f;
	}
	_total = _list->count();
	_bar->setRange(0, _total);
	_bar->setValue(_done);
	setRunning(true);
	_summary->setText(tr("Decompiling..."));
	if (req.files.empty())
	{
		setRunning(false);
		_summary->setText(tr("<span style='color:#b3261e'>0 of %1 decompiled, %1 failed.</span>").arg(_total));
		emit finished(_failed);
		return true;
	}
	QThread* th = QThread::create([this, req] {
		const int rc = bridge::runDecompile(req, [](const std::wstring&) {}, [this](int, int, const std::wstring& file, bool done, const bridge::DecompileFileResult& r) {
			const QString f = QString::fromStdWString(file);
			const bool ok = r.ok;
			const QString msg = QString::fromStdWString(r.message);
			const QString out = QString::fromStdWString(r.output);
			QMetaObject::invokeMethod(this, [this, f, done, ok, msg, out] {
				QTreeWidgetItem* row = rowFor(f);
				if (!row) return;
				if (!done) { row->setText(1, tr("Working...")); return; }
				row->setText(1, ok ? tr("OK") : tr("Failed"));
				row->setForeground(1, QColor(ok ? "#15803d" : "#b3261e"));
				row->setData(0, Qt::UserRole + 2, ok);
				if (ok) row->setText(2, QDir::toNativeSeparators(out));
				else { row->setText(2, QString(msg).replace('\n', "  ")); row->setToolTip(2, msg); ++_failed; }
				_bar->setValue(++_done);
			}, Qt::QueuedConnection);
		});
		QMetaObject::invokeMethod(this, [this, rc] {
			setRunning(false);
			if (rc < 0)
			{
				_summary->setText(tr("<span style='color:#b3261e'>The data file could not be loaded; nothing was decompiled.</span>"));
				for (int i = 0; i < _results->topLevelItemCount(); ++i) if (_results->topLevelItem(i)->text(1) == tr("Waiting")) _results->topLevelItem(i)->setText(1, tr("Not run"));
				emit statusMessage(tr("Decompile failed: the data file could not be loaded"));
				emit finished(-1);
				return;
			}
			const int ok = _total - _failed;
			_summary->setText(QStringLiteral("<span style='color:%1'>%2</span>").arg(_failed ? "#b3261e" : "#15803d", tr("%1 of %2 decompiled, %3 failed.").arg(ok).arg(_total).arg(_failed)));
			emit statusMessage(tr("Decompiled %1 of %2 script(s)").arg(ok).arg(_total));
			emit finished(_failed);
		}, Qt::QueuedConnection);
	});
	connect(th, &QThread::finished, th, &QObject::deleteLater);
	th->start();
	return true;
}
