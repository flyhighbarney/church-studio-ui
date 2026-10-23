/*
Church Control: dark title bars on every OBS window.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "titlebars.hpp"

#include "options.hpp"

#include <QAction>
#include <QApplication>
#include <QEvent>
#include <QMenu>
#include <QPointer>
#include <QWidget>

#include <obs-frontend-api.h>
#include <obs-module.h>
#include <util/config-file.h>

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#endif

namespace church {
namespace {

constexpr const char *kSection = "StudioUI";
constexpr const char *kKey = "DarkTitleBars";

#ifdef _WIN32
/* DWM attributes (Windows 11 build 22000+; older Windows ignores them). */
constexpr DWORD kImmersiveDarkMode = 20;
constexpr DWORD kBorderColour = 34;
constexpr DWORD kCaptionColour = 35;
constexpr DWORD kTextColour = 36;
constexpr COLORREF kDefaultColour = 0xFFFFFFFF;

/* The Studio theme's colours: black bar, light text, a hairline edge. */
constexpr COLORREF kCaption = RGB(0x00, 0x00, 0x00);
constexpr COLORREF kText = RGB(0xF5, 0xF5, 0xF5);
constexpr COLORREF kBorder = RGB(0x24, 0x24, 0x24);
#endif

bool enabled = true;
QPointer<QAction> menuAction;

/* Real windows and dialogs only: not menus, tooltips or floating docks,
   which have no system title bar. */
bool hasTitleBar(QWidget *widget)
{
	if (!widget->isWindow())
		return false;
	const Qt::WindowType type = widget->windowType();
	return type == Qt::Window || type == Qt::Dialog;
}

void colour(QWidget *widget, bool on)
{
#ifdef _WIN32
	auto hwnd = reinterpret_cast<HWND>(widget->winId());
	if (!hwnd)
		return;
	const BOOL dark = TRUE;
	DwmSetWindowAttribute(hwnd, kImmersiveDarkMode, &dark, sizeof(dark));
	const COLORREF caption = on ? kCaption : kDefaultColour;
	const COLORREF text = on ? kText : kDefaultColour;
	const COLORREF border = on ? kBorder : kDefaultColour;
	DwmSetWindowAttribute(hwnd, kCaptionColour, &caption, sizeof(caption));
	DwmSetWindowAttribute(hwnd, kTextColour, &text, sizeof(text));
	DwmSetWindowAttribute(hwnd, kBorderColour, &border, sizeof(border));
#else
	(void)widget;
	(void)on;
#endif
}

void colourAll(bool on)
{
	for (QWidget *widget : QApplication::topLevelWidgets()) {
		if (hasTitleBar(widget) && widget->isVisible())
			colour(widget, on);
	}
}

/* Colours each window as it appears, so dialogs opened later match too. */
class Watcher : public QObject {
public:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (enabled && event->type() == QEvent::Show && watched->isWidgetType()) {
			auto *widget = static_cast<QWidget *>(watched);
			if (hasTitleBar(widget))
				colour(widget, true);
		}
		return false;
	}
};

Watcher *watcher = nullptr;

config_t *config()
{
	return obs_frontend_get_user_config();
}

void setEnabled(bool on)
{
	enabled = on;
	if (config_t *cfg = config()) {
		config_set_string(cfg, kSection, kKey, on ? "on" : "off");
		config_save_safe(cfg, "tmp", nullptr);
	}
	colourAll(on);
	if (menuAction)
		menuAction->setChecked(on);
}

void onEvent(enum obs_frontend_event event, void *)
{
	if (event != OBS_FRONTEND_EVENT_FINISHED_LOADING)
		return;
	const char *saved = config_get_string(config(), kSection, kKey);
	enabled = !saved || strcmp(saved, "off") != 0;
	if (menuAction)
		menuAction->setChecked(enabled);
	colourAll(enabled);
}

} // namespace

void initTitleBars()
{
	QAction *action = churchMenu()->addAction(obs_module_text("TitleBars.Menu"));
	action->setCheckable(true);
	action->setChecked(true);
	QObject::connect(action, &QAction::triggered, [](bool checked) { setEnabled(checked); });
	menuAction = action;

	watcher = new Watcher();
	qApp->installEventFilter(watcher);
	obs_frontend_add_event_callback(onEvent, nullptr);
}

void shutdownTitleBars()
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
	if (watcher) {
		qApp->removeEventFilter(watcher);
		delete watcher;
		watcher = nullptr;
	}
}

} // namespace church
