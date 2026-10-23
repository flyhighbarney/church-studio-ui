/*
Church Control: the layouts' windows.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "panel-group.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "panel-docks.hpp"

#include <QDataStream>
#include <QDockWidget>
#include <QIODevice>
#include <QMainWindow>
#include <QPointer>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include <obs-frontend-api.h>

#include <algorithm>
#include <cstring>
#include <vector>

namespace church {
namespace {

/* Each window's panels in rows, top to bottom, with each row's share of
   the height; a row's panels sit side by side. */
struct Row {
	std::vector<const char *> dockIds;
	int share;
};

struct Spec {
	LayoutWindow which;
	const char *titleKey;
	std::vector<Row> rows;
};

const std::vector<Spec> &specs()
{
	static const std::vector<Spec> list = {
		{LayoutWindow::Pair, "Group.Pair", {{{"studio-ui-scenes", "studio-ui-sources"}, 100}}},
		{LayoutWindow::Sound, "Group.Sound", {{{kMixerDockId}, 35}, {{kConsoleDockId}, 65}}},
		{LayoutWindow::Multiview, "Dock.Multiview", {{{kMultiviewDockId}, 100}}},
	};
	return list;
}

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

class PanelWindow : public QWidget {
public:
	PanelWindow(const Spec &spec, QWidget *parent) : QWidget(parent, Qt::Window), spec_(spec)
	{
		setObjectName("churchPanelWindow");
		setAttribute(Qt::WA_StyledBackground, true);
		setStyleSheet(themed(QStringLiteral("#churchPanelWindow { background: @window; }"
						    "#churchPanelWindow QSplitter::handle { background: @window; }")));
		setWindowTitle(text(spec.titleKey));
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(6, 6, 6, 6);
		splitter_ = new QSplitter(Qt::Vertical, this);
		splitter_->setHandleWidth(8);
		splitter_->setChildrenCollapsible(false);
		layout->addWidget(splitter_);
	}

	LayoutWindow which() const { return spec_.which; }
	bool holding() const { return !borrowed_.empty(); }

	bool holds(const char *dockId) const
	{
		for (const auto &[dock, content] : borrowed_)
			if (dock && dock->objectName() == QLatin1String(dockId))
				return true;
		return false;
	}

	void borrow()
	{
		if (holding())
			return;
		QList<int> sizes;
		for (const Row &row : spec_.rows) {
			/* Several panels: side by side, with a divider between them. */
			QSplitter *across = nullptr;
			if (row.dockIds.size() > 1) {
				across = new QSplitter(Qt::Horizontal, splitter_);
				across->setHandleWidth(8);
				across->setChildrenCollapsible(false);
			}
			bool any = false;
			for (const char *id : row.dockIds) {
				QDockWidget *dock = panelDock(id);
				QWidget *content = dock ? dock->widget() : nullptr;
				if (!content)
					continue;
				borrowed_.push_back({dock, content});
				if (across)
					across->addWidget(content);
				else
					splitter_->addWidget(content);
				content->show();
				dock->setVisible(false);
				any = true;
			}
			if (across && !any)
				delete across;
			else if (across)
				splitter_->addWidget(across);
			if (any)
				sizes.push_back(row.share * 10);
		}
		splitter_->setSizes(sizes);
	}

	void giveBack()
	{
		hide();
		for (auto &[dock, content] : borrowed_)
			if (dock && content)
				dock->setWidget(content);
		borrowed_.clear();
		/* The emptied side-by-side rows. */
		while (splitter_->count() > 0)
			delete splitter_->widget(0);
	}

private:
	const Spec &spec_;
	QSplitter *splitter_;
	std::vector<std::pair<QPointer<QDockWidget>, QPointer<QWidget>>> borrowed_;
};

std::vector<QPointer<PanelWindow>> &windows()
{
	static std::vector<QPointer<PanelWindow>> list;
	if (list.empty()) {
		for (const Spec &spec : specs())
			list.emplace_back(new PanelWindow(spec, mainWindow()));
		/* Before OBS lets go of its docks, they get their panels back. */
		QObject::connect(Hub::instance(), &Hub::frontendEvent, Hub::instance(), [](int event) {
			if (event == OBS_FRONTEND_EVENT_EXIT)
				ungroupPanels();
		});
	}
	return list;
}

PanelWindow *windowFor(LayoutWindow which)
{
	for (auto &w : windows())
		if (w && w->which() == which)
			return w;
	return nullptr;
}

PanelWindow *windowHolding(const char *dockId)
{
	for (auto &w : windows())
		if (w && w->holds(dockId))
			return w;
	return nullptr;
}

} // namespace

void usePanelWindows(std::initializer_list<LayoutWindow> use)
{
	/* Give back first, so a panel moving between windows is free. */
	for (auto &w : windows())
		if (w && std::find(use.begin(), use.end(), w->which()) == use.end())
			w->giveBack();
	for (auto &w : windows())
		if (w && std::find(use.begin(), use.end(), w->which()) != use.end())
			w->borrow();
}

void ungroupPanels()
{
	for (auto &w : windows())
		if (w)
			w->giveBack();
}

bool panelsGrouped()
{
	for (auto &w : windows())
		if (w && w->holding())
			return true;
	return false;
}

bool panelInQuadWindow(const char *dockId)
{
	return windowHolding(dockId) != nullptr;
}

void showPanelWindow(const char *dockId, bool open)
{
	PanelWindow *w = windowHolding(dockId);
	if (!w)
		return;
	if (!open) {
		w->hide();
		return;
	}
	w->show();
	w->raise();
	w->activateWindow();
}

void placeLayoutWindow(LayoutWindow which, const QRect &frame)
{
	PanelWindow *w = windowFor(which);
	if (!w || !w->holding())
		return;
	w->show();
	auto place = [w, frame]() {
		const QRect outer = w->frameGeometry(), inner = w->geometry();
		w->setGeometry(frame.adjusted(inner.left() - outer.left(), inner.top() - outer.top(),
					      inner.right() - outer.right(), inner.bottom() - outer.bottom()));
	};
	place();
	/* Again once Windows has given it its frame. */
	QTimer::singleShot(150, w, place);
}

void showLayoutWindows()
{
	for (auto &w : windows())
		if (w && w->holding() && !w->isVisible())
			w->show();
}

QByteArray layoutWindowsGeometry()
{
	QByteArray data;
	QDataStream out(&data, QIODevice::WriteOnly);
	for (auto &w : windows())
		out << (w ? w->saveGeometry() : QByteArray());
	return data;
}

void restoreLayoutWindowsGeometry(const QByteArray &geometry)
{
	if (geometry.isEmpty())
		return;
	QDataStream in(geometry);
	for (auto &w : windows()) {
		QByteArray one;
		in >> one;
		if (w && !one.isEmpty())
			w->restoreGeometry(one);
	}
}

} // namespace church
