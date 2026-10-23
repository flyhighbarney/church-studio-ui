/*
Studio UI: the link to the Studio Mixer plugin.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "mixer-link.hpp"

#include "hub.hpp"
#include "panel-docks.hpp"

#include <QDockWidget>
#include <QEvent>
#include <QTimer>

#include <obs.h>
#include <obs-frontend-api.h>
#include <callback/calldata.h>
#include <callback/proc.h>

namespace church {
namespace {

bool call(const char *name, calldata_t *cd)
{
	proc_handler_t *ph = obs_get_proc_handler();
	return ph && proc_handler_call(ph, name, cd);
}

} // namespace

MixerLink *MixerLink::instance()
{
	static auto *link = new MixerLink();
	return link;
}

MixerLink::MixerLink()
{
	/* The mixer adds its panel when it loads; plugins load in name order, so
	   look again once OBS has finished loading. */
	watchDock();
	connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING)
			watchDock();
	});
}

void MixerLink::watchDock()
{
	if (dock_)
		return;
	dock_ = panelDock(kConsoleDockId);
	if (!dock_)
		return;
	connect(dock_, &QDockWidget::visibilityChanged, this, [this](bool) { emit openChanged(isOpen()); });
	/* The Quad layout moves the content into a window of its own, where the
	   dock never hears it shown or hidden: watch the content itself. */
	if (QWidget *content = dock_->widget()) {
		content_ = content;
		content->installEventFilter(this);
	}
}

bool MixerLink::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == content_ && (event->type() == QEvent::Show || event->type() == QEvent::Hide))
		QTimer::singleShot(0, this, [this]() { emit openChanged(isOpen()); });
	return QObject::eventFilter(watched, event);
}

bool MixerLink::available() const
{
	calldata_t cd = {};
	const bool ok = call("studio_mixer_is_open", &cd);
	calldata_free(&cd);
	return ok;
}

bool MixerLink::isOpen() const
{
	calldata_t cd = {};
	bool open = false;
	if (call("studio_mixer_is_open", &cd))
		open = calldata_bool(&cd, "open");
	calldata_free(&cd);
	return open;
}

void MixerLink::setOpen(bool open)
{
	calldata_t cd = {};
	calldata_set_bool(&cd, "open", open);
	call("studio_mixer_set_open", &cd);
	calldata_free(&cd);
}

void MixerLink::ensureRunning()
{
	calldata_t cd = {};
	call("studio_mixer_ensure_running", &cd);
	calldata_free(&cd);
}

bool MixerLink::requestListen(obs_source_t *out, bool on)
{
	calldata_t cd = {};
	calldata_set_ptr(&cd, "source", out);
	calldata_set_bool(&cd, "on", on);
	bool listening = false;
	if (call("studio_mixer_listen", &cd))
		listening = calldata_bool(&cd, "listening");
	calldata_free(&cd);
	return listening;
}

int MixerLink::listening(obs_source_t *out) const
{
	calldata_t cd = {};
	calldata_set_ptr(&cd, "source", out);
	int state = -1;
	if (call("studio_mixer_is_listening", &cd) && calldata_bool(&cd, "known"))
		state = calldata_bool(&cd, "listening") ? 1 : 0;
	calldata_free(&cd);
	return state;
}

} // namespace church
