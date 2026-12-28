#pragma once
#include <QFontMetrics>
#include <QGridLayout>
#include <QLabel>
#include <QMap>
#include <QProgressBar>
#include <QStringList>
#include <QWidget>

// A list of the steps of a long action, each with its own progress bar, the thing being worked on, and its state.
// States: 0 waiting, 1 running, 2 done, 3 failed. fraction < 0 = busy (not known); otherwise 0..1.
class StepPanel : public QWidget
{
public:
	explicit StepPanel(QWidget* parent = nullptr) : QWidget(parent)
	{
		_grid = new QGridLayout(this);
		_grid->setContentsMargins(4, 4, 4, 4);
		_grid->setHorizontalSpacing(10);
		_grid->setVerticalSpacing(4);
		_grid->setColumnStretch(1, 1);
		_grid->setColumnMinimumWidth(0, 200);
		setVisible(false);
	}

	void clear()
	{
		for (Row& r : _rows) { delete r.title; delete r.bar; }
		_rows.clear();
		_order.clear();
		setVisible(false);
	}

	void setStep(const QString& id, const QString& title, int state, const QString& detail, double fraction, const QString& parent = QString())
	{
		Row* r = _rows.contains(id) ? &_rows[id] : nullptr;
		if (!r)
		{
			Row n;
			n.title = new QLabel;
			n.bar = new QProgressBar;
			n.bar->setTextVisible(true);
			n.bar->setRange(0, 1000);
			n.bar->setFixedHeight(parent.isEmpty() ? 18 : 12);
			n.parent = parent;
			const int row = _order.size();
			if (!parent.isEmpty())
			{
				n.title->setContentsMargins(22, 0, 0, 0);
				QFont f = n.title->font(); f.setPointSizeF(f.pointSizeF() * 0.9); n.title->setFont(f);
				QFont g = n.bar->font(); g.setPointSizeF(g.pointSizeF() * 0.8); n.bar->setFont(g);
			}
			_grid->addWidget(n.title, row, 0);
			_grid->addWidget(n.bar, row, 1);
			_rows.insert(id, n);
			_order << id;
			r = &_rows[id];
			setVisible(true);
		}
		if (r->parent.isEmpty() && state == 2)   // a finished step folds its parts away
			for (Row& c : _rows) if (c.parent == id) { c.title->setVisible(false); c.bar->setVisible(false); }
		static const char* glyph[] = { "\xE2\x97\x8B", "\xE2\x96\xB6", "\xE2\x9C\x94", "\xE2\x9C\x96" };      // ○ ▶ ✔ ✖
		static const char* color[] = { "#7a7a7a", "#1d4ed8", "#15803d", "#b3261e" };
		const int s = state < 0 ? 0 : state > 3 ? 3 : state;
		r->title->setText(QString::fromUtf8(glyph[s]) + "  " + title);
		r->title->setStyleSheet(QString("color:%1;%2").arg(color[s], s == 1 ? "font-weight:600;" : ""));
		if (state == 1 && fraction < 0) { r->bar->setRange(0, 0); r->bar->setFormat(QString()); }
		else
		{
			r->bar->setRange(0, 1000);
			const double f = fraction < 0 ? 0 : fraction > 1 ? 1 : fraction;
			r->bar->setValue(state == 2 || state == 3 ? 1000 : state == 0 ? 0 : (int)(f * 1000));
			const QString pct = QStringLiteral("%1%").arg((int)(r->bar->value() / 10));
			// the text of the bar: what is being worked on, and how far
			r->bar->setFormat(state == 0 ? QString() : state == 3 ? QStringLiteral("failed") : (state == 1 && !detail.isEmpty() ? detail + QStringLiteral("  -  ") + pct : pct));
		}
		r->bar->setStyleSheet(QString("QProgressBar{text-align:center;} QProgressBar::chunk{background:%1;}").arg(color[s]));
		if (state == 1 && fraction < 0) r->bar->setFormat(QString());
		r->bar->setToolTip(state == 1 ? detail : QString());
	}

private:
	struct Row { QLabel* title = nullptr; QProgressBar* bar = nullptr; QString parent; };
	QGridLayout* _grid = nullptr;
	QMap<QString, Row> _rows;
	QStringList _order;
};
