#include "XmlEditorPage.h"
#include "LibBridge.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <thread>

namespace
{
	const int kRole = Qt::UserRole + 1;
	const int kMaxUndo = 40;
}

XmlEditorPage::XmlEditorPage(QWidget* parent) : QWidget(parent)
{
	auto* v = new QVBoxLayout(this);
	v->setContentsMargins(14, 12, 14, 10);

	auto* top = new QHBoxLayout;
	auto* open = new QPushButton(tr("Open XML..."));
	_btnSave = new QPushButton(tr("Save"));
	_btnUndo = new QPushButton(tr("Undo"));
	_btnRedo = new QPushButton(tr("Redo"));
	_btnCheck = new QPushButton(tr("Check"));
	_btnCheck->setToolTip(tr("Runs the library's loader on the edited data (nothing is written to your file)"));
	_fileLabel = new QLabel(tr("No XML file loaded"));
	_fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
	for (auto* b : { open, _btnSave, _btnUndo, _btnRedo, _btnCheck }) top->addWidget(b);
	top->addWidget(_fileLabel, 1);
	_search = new QLineEdit;
	_search->setPlaceholderText(tr("Filter tree (matches names, attributes and text)"));
	_search->setClearButtonEnabled(true);
	_search->setFixedWidth(320);
	top->addWidget(_search);
	v->addLayout(top);

	auto* hsplit = new QSplitter(Qt::Horizontal);
	_tree = new QTreeWidget;
	_tree->setHeaderHidden(true);
	_tree->setContextMenuPolicy(Qt::CustomContextMenu);
	_tree->setUniformRowHeights(true);
	hsplit->addWidget(_tree);

	auto* right = new QWidget;
	auto* rv = new QVBoxLayout(right);
	rv->setContentsMargins(0, 0, 0, 0);
	_pathLabel = new QLabel;
	_pathLabel->setStyleSheet("color:#556");
	_pathLabel->setWordWrap(true);
	rv->addWidget(_pathLabel);

	auto* tools = new QHBoxLayout;
	_btnAddChild = new QPushButton(tr("Add child"));
	_btnAddSibling = new QPushButton(tr("Add sibling"));
	_btnDup = new QPushButton(tr("Duplicate"));
	_btnDel = new QPushButton(tr("Delete"));
	_btnUp = new QPushButton(tr("Move up"));
	_btnDown = new QPushButton(tr("Move down"));
	for (auto* b : { _btnAddChild, _btnAddSibling, _btnDup, _btnDel, _btnUp, _btnDown }) tools->addWidget(b);
	tools->addStretch(1);
	rv->addLayout(tools);

	auto* attrHead = new QHBoxLayout;
	attrHead->addWidget(new QLabel(tr("<b>Attributes</b>")));
	_btnAddAttr = new QPushButton(tr("+"));
	_btnDelAttr = new QPushButton(tr("-"));
	_btnAddAttr->setFixedWidth(34); _btnDelAttr->setFixedWidth(34);
	attrHead->addStretch(1);
	attrHead->addWidget(_btnAddAttr);
	attrHead->addWidget(_btnDelAttr);
	rv->addLayout(attrHead);
	_attrs = new QTableWidget(0, 2);
	_attrs->setHorizontalHeaderLabels({ tr("Name"), tr("Value") });
	_attrs->horizontalHeader()->setStretchLastSection(true);
	_attrs->verticalHeader()->setVisible(false);
	_attrs->setColumnWidth(0, 160);
	_attrs->setSelectionBehavior(QAbstractItemView::SelectRows);
	rv->addWidget(_attrs, 3);
	rv->addWidget(new QLabel(tr("<b>Text</b>")));
	_text = new QPlainTextEdit;
	_text->setPlaceholderText(tr("Element text (only for elements without children)"));
	rv->addWidget(_text, 1);
	hsplit->addWidget(right);
	hsplit->setStretchFactor(0, 2);
	hsplit->setStretchFactor(1, 3);
	hsplit->setSizes({ 520, 640 });

	auto* vsplit = new QSplitter(Qt::Vertical);
	vsplit->addWidget(hsplit);
	_log = new QPlainTextEdit;
	_log->setReadOnly(true);
	_log->setMaximumBlockCount(2000);
	_log->setPlaceholderText(tr("Check results appear here"));
	vsplit->addWidget(_log);
	vsplit->setStretchFactor(0, 4);
	vsplit->setStretchFactor(1, 1);
	v->addWidget(vsplit, 1);

	connect(open, &QPushButton::clicked, this, &XmlEditorPage::browse);
	connect(_btnSave, &QPushButton::clicked, this, [this] { save(); });
	connect(_btnUndo, &QPushButton::clicked, this, &XmlEditorPage::undo);
	connect(_btnRedo, &QPushButton::clicked, this, &XmlEditorPage::redo);
	connect(_btnCheck, &QPushButton::clicked, this, &XmlEditorPage::check);
	connect(_search, &QLineEdit::textChanged, this, &XmlEditorPage::applySearch);
	connect(_tree, &QTreeWidget::currentItemChanged, this, &XmlEditorPage::onCurrentChanged);
	connect(_tree, &QTreeWidget::customContextMenuRequested, this, &XmlEditorPage::showMenu);
	connect(_attrs, &QTableWidget::cellChanged, this, &XmlEditorPage::onAttrChanged);
	connect(_text, &QPlainTextEdit::textChanged, this, &XmlEditorPage::onTextChanged);
	connect(_btnAddAttr, &QPushButton::clicked, this, &XmlEditorPage::addAttr);
	connect(_btnDelAttr, &QPushButton::clicked, this, &XmlEditorPage::removeAttr);
	connect(_btnAddChild, &QPushButton::clicked, this, &XmlEditorPage::addChild);
	connect(_btnAddSibling, &QPushButton::clicked, this, &XmlEditorPage::addSibling);
	connect(_btnDup, &QPushButton::clicked, this, &XmlEditorPage::duplicateNode);
	connect(_btnDel, &QPushButton::clicked, this, &XmlEditorPage::deleteNode);
	connect(_btnUp, &QPushButton::clicked, this, &XmlEditorPage::moveUp);
	connect(_btnDown, &QPushButton::clicked, this, &XmlEditorPage::moveDown);
	new QShortcut(QKeySequence::Undo, this, SLOT(undo()), nullptr, Qt::WidgetWithChildrenShortcut);
	new QShortcut(QKeySequence::Redo, this, SLOT(redo()), nullptr, Qt::WidgetWithChildrenShortcut);
	updateButtons();
}

// ── file handling ───────────────────────────────────────────────────────────────────────────────
void XmlEditorPage::browse()
{
	if (!maybeSave()) return;
	QSettings st;
	QString dir = st.value("xml/lastDir", QFileInfo(_file).absolutePath()).toString();
	QString f = QFileDialog::getOpenFileName(this, tr("Open game data XML"), dir, tr("XML files (*.xml);;All files (*)"));
	if (f.isEmpty()) return;
	st.setValue("xml/lastDir", QFileInfo(f).absolutePath());
	loadFile(f);
}

bool XmlEditorPage::loadFile(const QString& file)
{
	QFile f(file);
	if (!f.open(QIODevice::ReadOnly)) { emit statusMessage(tr("Cannot open %1").arg(file)); return false; }
	QApplication::setOverrideCursor(Qt::WaitCursor);
	XmlDoc doc;
	QString err;
	bool ok = doc.parse(f.readAll(), &err);
	QApplication::restoreOverrideCursor();
	if (!ok)
	{
		QMessageBox::warning(this, tr("XML Editor"), tr("%1 is not valid XML:\n%2").arg(QFileInfo(file).fileName(), err));
		return false;
	}
	_doc = std::move(doc);
	_file = file;
	_undo.clear(); _redo.clear(); _lastEdit = nullptr;
	_fileLabel->setText(QDir::toNativeSeparators(file));
	QSettings().setValue("xml/lastFile", file);
	rebuildTree(nullptr);
	setModified(false);
	log(tr("Loaded %1").arg(QFileInfo(file).fileName()));
	emit statusMessage(tr("Loaded %1").arg(QFileInfo(file).fileName()));
	return true;
}

bool XmlEditorPage::save()
{
	if (!_doc.root) return true;
	if (_file.isEmpty()) return saveAs();
	QFile f(_file);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		QMessageBox::warning(this, tr("XML Editor"), tr("Cannot write %1:\n%2").arg(_file, f.errorString()));
		return false;
	}
	f.write(_doc.serialize());
	f.close();
	setModified(false);
	emit statusMessage(tr("Saved %1").arg(QFileInfo(_file).fileName()));
	return true;
}

bool XmlEditorPage::saveAs()
{
	QString f = QFileDialog::getSaveFileName(this, tr("Save XML as"), _file, tr("XML files (*.xml)"));
	if (f.isEmpty()) return false;
	_file = f;
	_fileLabel->setText(QDir::toNativeSeparators(f));
	return save();
}

bool XmlEditorPage::maybeSave()
{
	if (!_modified) return true;
	auto r = QMessageBox::question(this, tr("XML Editor"), tr("Save changes to %1?").arg(QFileInfo(_file).fileName()),
		QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
	if (r == QMessageBox::Cancel) return false;
	if (r == QMessageBox::Save) return save();
	return true;
}

void XmlEditorPage::setModified(bool m)
{
	_modified = m;
	_fileLabel->setText(QDir::toNativeSeparators(_file) + (m ? "  *" : ""));
	updateButtons();
	emit modifiedChanged(m);
}

// ── tree ────────────────────────────────────────────────────────────────────────────────────────
XNode* XmlEditorPage::nodeOf(QTreeWidgetItem* it) const
{
	return it ? reinterpret_cast<XNode*>(it->data(0, kRole).value<quintptr>()) : nullptr;
}
XNode* XmlEditorPage::current() const { return nodeOf(_tree->currentItem()); }

QTreeWidgetItem* XmlEditorPage::addItems(XNode* n, QTreeWidgetItem* parent)
{
	auto* it = parent ? new QTreeWidgetItem(parent) : new QTreeWidgetItem(_tree);
	it->setText(0, XmlDoc::label(*n));
	it->setData(0, kRole, QVariant::fromValue<quintptr>(reinterpret_cast<quintptr>(n)));
	if (n->kind == XNode::Comment) it->setForeground(0, QColor("#7a8aa0"));
	for (auto& k : n->kids) addItems(k.get(), it);
	return it;
}

QTreeWidgetItem* XmlEditorPage::findItem(XNode* n) const
{
	if (!n) return nullptr;
	QList<int> path = pathOf(n);
	QTreeWidgetItem* it = _tree->topLevelItem(0);
	for (int i = 0; it && i < path.size(); i++) it = it->child(path[i]);
	return it;
}

QList<int> XmlEditorPage::pathOf(XNode* n) const
{
	QList<int> p;
	for (XNode* c = n; c && c->parent; c = c->parent) p.prepend(c->indexInParent());
	return p;
}
XNode* XmlEditorPage::nodeAt(const QList<int>& path) const
{
	XNode* n = _doc.root.get();
	for (int i : path) { if (!n || i < 0 || i >= static_cast<int>(n->kids.size())) return n; n = n->kids[i].get(); }
	return n;
}

void XmlEditorPage::rebuildTree(XNode* select)
{
	_loading = true;
	_tree->setUpdatesEnabled(false);
	_tree->clear();
	if (_doc.root)
	{
		QTreeWidgetItem* root = addItems(_doc.root.get(), nullptr);
		root->setExpanded(true);
		for (int i = 0; i < root->childCount(); i++) root->child(i)->setExpanded(false);
		if (select)
		{
			// expand the chain down to the selected node
			QTreeWidgetItem* it = findItem(select);
			for (QTreeWidgetItem* p = it ? it->parent() : nullptr; p; p = p->parent()) p->setExpanded(true);
			_tree->setCurrentItem(it);
		}
		else _tree->setCurrentItem(root);
	}
	_tree->setUpdatesEnabled(true);
	_loading = false;
	onCurrentChanged();
	if (!_search->text().isEmpty()) applySearch();
	if (QTreeWidgetItem* it = _tree->currentItem()) _tree->scrollToItem(it);
}

void XmlEditorPage::refreshLabel(XNode* n)
{
	if (QTreeWidgetItem* it = findItem(n)) it->setText(0, XmlDoc::label(*n));
}

void XmlEditorPage::onCurrentChanged()
{
	if (_loading) return;
	XNode* n = current();
	_loading = true;
	_attrs->setRowCount(0);
	_text->clear();
	if (n)
	{
		QStringList chain;
		for (XNode* c = n; c; c = c->parent) chain.prepend(c->kind == XNode::Comment ? "#comment" : c->name);
		_pathLabel->setText(chain.join(" / ") + (n->parent ? QString("   [%1 of %2]").arg(n->indexInParent() + 1).arg(n->parent->kids.size()) : QString()));
		if (n->kind == XNode::Element)
		{
			_attrs->setRowCount(n->attrs.size());
			for (int i = 0; i < n->attrs.size(); i++)
			{
				_attrs->setItem(i, 0, new QTableWidgetItem(n->attrs[i].first));
				_attrs->setItem(i, 1, new QTableWidgetItem(n->attrs[i].second));
			}
		}
		_text->setPlainText(n->text);
		_text->setReadOnly(n->kind == XNode::Element && !n->kids.empty());
		_text->setPlaceholderText(n->kind == XNode::Comment ? tr("Comment text") : tr("Element text (only for elements without children)"));
	}
	else _pathLabel->clear();
	_loading = false;
	_lastEdit = nullptr;
	updateButtons();
}

void XmlEditorPage::updateButtons()
{
	XNode* n = current();
	bool has = n != nullptr;
	bool elem = has && n->kind == XNode::Element;
	bool nonRoot = has && n->parent;
	_btnAddChild->setEnabled(elem);
	_btnAddSibling->setEnabled(nonRoot);
	_btnDup->setEnabled(nonRoot);
	_btnDel->setEnabled(nonRoot);
	_btnUp->setEnabled(nonRoot && n->indexInParent() > 0);
	_btnDown->setEnabled(nonRoot && n->indexInParent() + 1 < static_cast<int>(n->parent->kids.size()));
	_btnAddAttr->setEnabled(elem);
	_btnDelAttr->setEnabled(elem);
	_attrs->setEnabled(elem);
	_btnUndo->setEnabled(!_undo.isEmpty());
	_btnRedo->setEnabled(!_redo.isEmpty());
	_btnSave->setEnabled(_modified);
	_btnCheck->setEnabled(_doc.root != nullptr);
}

// ── undo ────────────────────────────────────────────────────────────────────────────────────────
void XmlEditorPage::pushUndo()
{
	_undo.append(_doc.serialize());
	if (_undo.size() > kMaxUndo) _undo.removeFirst();
	_redo.clear();
	setModified(true);
}

void XmlEditorPage::restore(const QByteArray& state, const QList<int>& path)
{
	XmlDoc d;
	QString err;
	if (!d.parse(state, &err)) return;
	_doc = std::move(d);
	_lastEdit = nullptr;
	rebuildTree(nodeAt(path));
}

void XmlEditorPage::undo()
{
	if (_undo.isEmpty()) return;
	QList<int> path = pathOf(current());
	_redo.append(_doc.serialize());
	QByteArray s = _undo.takeLast();
	restore(s, path);
	setModified(true);
}
void XmlEditorPage::redo()
{
	if (_redo.isEmpty()) return;
	QList<int> path = pathOf(current());
	_undo.append(_doc.serialize());
	QByteArray s = _redo.takeLast();
	restore(s, path);
	setModified(true);
}

// ── editing ─────────────────────────────────────────────────────────────────────────────────────
void XmlEditorPage::onAttrChanged(int row, int)
{
	XNode* n = current();
	if (_loading || !n || row < 0 || row >= n->attrs.size()) return;
	QString name = _attrs->item(row, 0)->text().trimmed();
	QString value = _attrs->item(row, 1)->text();
	if (name.isEmpty()) { QMessageBox::information(this, tr("XML Editor"), tr("An attribute needs a name. Use - to remove it.")); _loading = true; _attrs->item(row, 0)->setText(n->attrs[row].first); _loading = false; return; }
	for (int i = 0; i < n->attrs.size(); i++)
		if (i != row && n->attrs[i].first == name)
		{
			QMessageBox::information(this, tr("XML Editor"), tr("This element already has an attribute called '%1'.").arg(name));
			_loading = true; _attrs->item(row, 0)->setText(n->attrs[row].first); _loading = false; return;
		}
	if (n->attrs[row].first == name && n->attrs[row].second == value) return;
	pushUndo();
	n->attrs[row] = { name, value };
	refreshLabel(n);
}

void XmlEditorPage::onTextChanged()
{
	XNode* n = current();
	if (_loading || !n) return;
	if (n->kind == XNode::Element && !n->kids.empty()) return;
	QString t = _text->toPlainText();
	if (t == n->text) return;
	if (_lastEdit != n) { pushUndo(); _lastEdit = n; }
	n->text = t;
	setModified(true);
	refreshLabel(n);
}

void XmlEditorPage::addAttr()
{
	XNode* n = current();
	if (!n || n->kind != XNode::Element) return;
	bool ok = false;
	QString name = QInputDialog::getText(this, tr("Add attribute"), tr("Attribute name:"), QLineEdit::Normal, QString(), &ok).trimmed();
	if (!ok || name.isEmpty()) return;
	if (!n->attr(name).isNull() || [&] { for (auto& a : n->attrs) if (a.first == name) return true; return false; }())
	{ QMessageBox::information(this, tr("XML Editor"), tr("That attribute already exists.")); return; }
	pushUndo();
	n->attrs.append({ name, QString("") });
	onCurrentChanged();
	_attrs->setCurrentCell(n->attrs.size() - 1, 1);
	_attrs->editItem(_attrs->item(n->attrs.size() - 1, 1));
}

void XmlEditorPage::removeAttr()
{
	XNode* n = current();
	int r = _attrs->currentRow();
	if (!n || r < 0 || r >= n->attrs.size()) return;
	pushUndo();
	n->attrs.removeAt(r);
	onCurrentChanged();
	refreshLabel(n);
}

QStringList XmlEditorPage::knownChildNames(XNode* parent) const
{
	// names used as children of elements called the same as `parent` anywhere in the document
	QSet<QString> names;
	std::function<void(XNode*)> walk = [&](XNode* n) {
		if (n->kind != XNode::Element) return;
		if (n->name == parent->name) for (auto& k : n->kids) if (k->kind == XNode::Element) names.insert(k->name);
		for (auto& k : n->kids) walk(k.get());
	};
	if (_doc.root) walk(_doc.root.get());
	QStringList l = names.values();
	l.sort(Qt::CaseInsensitive);
	return l;
}

// Adds an element named `name` under `parent` at `at`, copying attribute names from `like` (values left empty) so it has the usual shape
void XmlEditorPage::insertNew(XNode* parent, int at, const QString& name, XNode* like)
{
	if (!like)
		for (auto& k : parent->kids) if (k->kind == XNode::Element && k->name == name) { like = k.get(); break; }
	pushUndo();
	auto n = std::make_unique<XNode>();
	n->name = name;
	if (like) for (auto& a : like->attrs) n->attrs.append({ a.first, QString("") });
	XNode* raw = parent->add(std::move(n), at);
	parent->text.clear();
	rebuildTree(raw);
}

void XmlEditorPage::addChild()
{
	XNode* n = current();
	if (!n || n->kind != XNode::Element) return;
	QStringList names = knownChildNames(n);
	names << tr("(other...)");
	bool ok = false;
	QString pick = QInputDialog::getItem(this, tr("Add child element"), tr("Element name (copies the usual attributes):"), names, 0, true, &ok).trimmed();
	if (!ok || pick.isEmpty()) return;
	if (pick == tr("(other...)"))
	{
		pick = QInputDialog::getText(this, tr("Add child element"), tr("Element name:"), QLineEdit::Normal, QString(), &ok).trimmed();
		if (!ok || pick.isEmpty()) return;
	}
	insertNew(n, -1, pick, nullptr);
}

void XmlEditorPage::addSibling()
{
	XNode* n = current();
	if (!n || !n->parent) return;
	insertNew(n->parent, n->indexInParent() + 1, n->kind == XNode::Element ? n->name : QStringLiteral("Element"), n->kind == XNode::Element ? n : nullptr);
}

void XmlEditorPage::duplicateNode()
{
	XNode* n = current();
	if (!n || !n->parent) return;
	pushUndo();
	XNode* copy = n->parent->add(n->clone(), n->indexInParent() + 1);
	rebuildTree(copy);
}

void XmlEditorPage::deleteNode()
{
	XNode* n = current();
	if (!n || !n->parent) return;
	if (!n->kids.empty() && QMessageBox::question(this, tr("Delete"), tr("Delete '%1' and its %2 child element(s)?").arg(n->name).arg(n->kids.size())) != QMessageBox::Yes) return;
	pushUndo();
	XNode* parent = n->parent;
	int idx = n->indexInParent();
	parent->take(idx);
	XNode* next = parent->kids.empty() ? parent : parent->kids[std::min<int>(idx, static_cast<int>(parent->kids.size()) - 1)].get();
	rebuildTree(next);
}

void XmlEditorPage::moveUp()
{
	XNode* n = current();
	if (!n || !n->parent || n->indexInParent() == 0) return;
	pushUndo();
	XNode* p = n->parent; int i = n->indexInParent();
	std::swap(p->kids[i], p->kids[i - 1]);
	rebuildTree(n);
}
void XmlEditorPage::moveDown()
{
	XNode* n = current();
	if (!n || !n->parent || n->indexInParent() + 1 >= static_cast<int>(n->parent->kids.size())) return;
	pushUndo();
	XNode* p = n->parent; int i = n->indexInParent();
	std::swap(p->kids[i], p->kids[i + 1]);
	rebuildTree(n);
}

void XmlEditorPage::showMenu(const QPoint& pos)
{
	QTreeWidgetItem* it = _tree->itemAt(pos);
	if (!it) return;
	_tree->setCurrentItem(it);
	QMenu m(this);
	m.addAction(tr("Add child..."), this, &XmlEditorPage::addChild)->setEnabled(_btnAddChild->isEnabled());
	m.addAction(tr("Add sibling"), this, &XmlEditorPage::addSibling)->setEnabled(_btnAddSibling->isEnabled());
	m.addAction(tr("Duplicate"), this, &XmlEditorPage::duplicateNode)->setEnabled(_btnDup->isEnabled());
	m.addAction(tr("Delete"), this, &XmlEditorPage::deleteNode)->setEnabled(_btnDel->isEnabled());
	m.addSeparator();
	m.addAction(tr("Move up"), this, &XmlEditorPage::moveUp)->setEnabled(_btnUp->isEnabled());
	m.addAction(tr("Move down"), this, &XmlEditorPage::moveDown)->setEnabled(_btnDown->isEnabled());
	m.addSeparator();
	m.addAction(tr("Expand all below"), this, [this, it] { std::function<void(QTreeWidgetItem*)> f = [&](QTreeWidgetItem* i) { i->setExpanded(true); for (int k = 0; k < i->childCount() && k < 500; k++) f(i->child(k)); }; f(it); });
	m.addAction(tr("Collapse"), this, [it] { it->setExpanded(false); });
	m.exec(_tree->viewport()->mapToGlobal(pos));
}

// ── search ──────────────────────────────────────────────────────────────────────────────────────
void XmlEditorPage::setSearch(const QString& text) { _search->setText(text); }

void XmlEditorPage::applySearch()
{
	const QStringList terms = _search->text().toLower().split(' ', Qt::SkipEmptyParts);
	// returns true when the item or any descendant matches; non-matching branches are hidden
	std::function<bool(QTreeWidgetItem*)> walk = [&](QTreeWidgetItem* it) -> bool {
		XNode* n = nodeOf(it);
		bool self = terms.isEmpty();
		if (!self && n)
		{
			QString hay = (n->name + ' ' + n->text).toLower();
			for (auto& a : n->attrs) hay += ' ' + a.first.toLower() + '=' + a.second.toLower();
			self = true;
			for (const QString& t : terms) if (!hay.contains(t)) { self = false; break; }
		}
		bool any = false;
		for (int i = 0; i < it->childCount(); i++) if (walk(it->child(i))) any = true;
		bool show = terms.isEmpty() || self || any;
		it->setHidden(!show);
		if (!terms.isEmpty()) it->setExpanded(any);
		return show;
	};
	_tree->setUpdatesEnabled(false);
	if (_tree->topLevelItemCount()) walk(_tree->topLevelItem(0));
	_tree->setUpdatesEnabled(true);
}

void XmlEditorPage::selectPath(const QString& slashPath)
{
	// each part is Name or Name[n] (n is 1-based among children with that name)
	XNode* n = _doc.root.get();
	for (const QString& part : slashPath.split('/', Qt::SkipEmptyParts))
	{
		QString name = part; int idx = 1;
		int b = part.indexOf('[');
		if (b > 0) { name = part.left(b); idx = part.mid(b + 1, part.size() - b - 2).toInt(); }
		XNode* hit = nullptr; int seen = 0;
		for (auto& k : n->kids) if (k->kind == XNode::Element && k->name == name && ++seen == idx) { hit = k.get(); break; }
		if (!hit) break;
		n = hit;
	}
	rebuildTree(n);
}

// ── check ───────────────────────────────────────────────────────────────────────────────────────
void XmlEditorPage::log(const QString& line, const QString& color)
{
	QString html = line.toHtmlEscaped();
	if (!color.isEmpty()) html = "<span style='color:" + color + "'>" + html + "</span>";
	_log->appendHtml(html);
}

void XmlEditorPage::check()
{
	if (!_doc.root) return;
	if (_file.isEmpty()) { QMessageBox::information(this, tr("XML Editor"), tr("Open or save the XML first - the loader reads game text files next to it.")); return; }
	// the loader finds its Data folder next to the xml, so the edited copy goes in the same folder and is removed afterwards
	QFileInfo fi(_file);
	QString tmpXml = fi.absolutePath() + "/" + fi.completeBaseName() + ".studio-check.xml";
	QString tmpDat = QDir::tempPath() + "/xscript-studio-check.dat";
	QFile f(tmpXml);
	if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { QMessageBox::warning(this, tr("XML Editor"), tr("Cannot write a temporary file next to the XML:\n%1").arg(f.errorString())); return; }
	f.write(_doc.serialize());
	f.close();

	_log->clear();
	log(tr("Checking the edited data (your file is not changed)..."), "#0f3460");
	_btnCheck->setEnabled(false);
	QApplication::setOverrideCursor(Qt::BusyCursor);

	bridge::BuildRequest req;
	req.gameXml = tmpXml.toStdWString();
	req.output = tmpDat.toStdWString();
	BuildSettings s = _settings ? _settings() : BuildSettings();
	req.gameDir = s.gameDir.trimmed().toStdWString();
	req.gameMod = s.gameDir.trimmed().isEmpty() ? std::wstring() : s.gameMod.trimmed().toStdWString();

	QPointer<XmlEditorPage> self(this);
	std::thread([self, req, tmpXml, tmpDat]() {
		bool ok = bridge::runBuild(req, [self](const std::wstring& line) {
			QString l = QString::fromStdWString(line);
			if (self) QMetaObject::invokeMethod(self.data(), [self, l] {
				if (!self) return;
				QString c;
				if (l.contains("FAILED") || l.startsWith("Error", Qt::CaseInsensitive) || l.contains("Syntax Error")) c = "#c0392b";
				else if (l.startsWith("Warning", Qt::CaseInsensitive)) c = "#b9770e";
				self->log(l, c);
			}, Qt::QueuedConnection);
		});
		QFile::remove(tmpXml);
		QFile::remove(tmpDat);
		if (self) QMetaObject::invokeMethod(self.data(), [self, ok] {
			if (!self) return;
			QApplication::restoreOverrideCursor();
			self->_btnCheck->setEnabled(true);
			self->log(ok ? tr("Check passed: the data loads without errors.") : tr("Check failed - see the messages above."), ok ? "#1e8449" : "#c0392b");
			emit self->statusMessage(ok ? tr("XML check passed") : tr("XML check failed"));
		}, Qt::QueuedConnection);
	}).detach();
}
