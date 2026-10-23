/*
Church Control: the Studio layout ("Studio — OBS, reimagined").
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "layout.hpp"

#include "church-style.hpp"
#include "mixer-link.hpp"
#include "mixer-window.hpp"
#include "options.hpp"
#include "panel-docks.hpp"
#include "panel-group.hpp"
#include "scenes-dock.hpp"
#include "switcher.hpp"

#include <QAbstractItemView>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QBoxLayout>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QScreen>
#include <QTimer>

#include <util/config-file.h>

#include <cstring>
#include <iterator>
#include <vector>

namespace church {
namespace {

constexpr const char *kSection = "StudioUI";
constexpr const char *kKey = "StudioLayout";
constexpr const char *kOriginalKey = "OriginalDockState";
/* Set when the layout locked the docks, so turning it off only unlocks what
   it locked itself. */
constexpr const char *kLockedKey = "StudioLayoutLockedDocks";
/* Bumped when the arrangement changes, so it is applied again once.
   2: Wirecast style (Sources left; scene tiles and the mixer along the bottom).
   3: scene tiles left; Sources and the mixer (30%) along the bottom.
   4: the mixer left; scene tiles then Sources along the bottom.
   5: the updated design: the mixer right of Program; scene cards then
      Sources (under the mixer) along the bottom.
   6: the top bar moves into the menu row and Transition goes under the
      screens, so the screens get the height the bar used.
   7: compact: Transition joins the Properties / Filters bar; the bottom
      row is 30% of the height.
   8: Church Sources (with each source's Properties, Filters and main
      setting) replaces OBS's Sources list and its Properties / Filters
      bar; Transition gets a slim row under the screens.
   9: two independent columns: the screens over Scenes on the left, the
      mixer over Sources on the right, so resizing one side's split never
      moves the other's.
  10: the mixer moves to a window of its own (top bar → Mixer); the right
      column is Sources alone.
  11: presets (top bar → Layout): Studio as 10, Split and Quad; the Console,
      Mixer and Multiview are panels that dock (panel-docks.cpp).
  12: the pairs: Scenes beside Sources, the Audio Mixer over the Console, in
      every preset; Studio docks everything (the sound column on the right).
      Arrangements saved under 11 are dropped once.
  13: two rows in one window: the screens with Scenes over Sources on the
      right, the Audio Mixer beside the Sound Desk along the bottom, in three
      weightings (Full, Sound, Picture). */
constexpr const char *kVersionKey = "StudioLayoutVersion";
/* The 1–9 and T keys can be turned off on their own (Tools menu). */
constexpr const char *kKeysKey = "SceneKeys";
constexpr int kLayoutVersion = 13;
/* Which preset, and each preset's arrangement as the user last left it. */
constexpr const char *kPresetKey = "StudioPreset";
constexpr const char *kPresetStateKey = "StudioPresetState-";
/* Every preset, in the Layout menu's (and Ctrl+Alt+1 to 5's) order. */
constexpr LayoutPreset kPresets[] = {LayoutPreset::Studio, LayoutPreset::Sound, LayoutPreset::Picture,
				     LayoutPreset::Split, LayoutPreset::Quad};
/* Split: share of the window's height for Scenes and Sources (under the screens). */
constexpr int kBottomPercent = 30;

/* The one-window presets' proportions: the sound row's share of the height,
   the Scenes / Sources column's share of the width (and its least width),
   and the Audio Mixer's share of the sound row (the Sound Desk has the rest). */
struct Rows {
	int soundPercent;
	int sidePercent;
	int mixerPercent;
};
constexpr int kSideMinWidth = 380;
/* Scenes' share of the right column; Sources has the rest. */
constexpr int kScenesPercent = 55;

Rows rowsFor(LayoutPreset preset)
{
	switch (preset) {
	case LayoutPreset::Sound:
		return {60, 24, 30};
	case LayoutPreset::Picture:
		/* Room for the Going out meter and a few mixer strips. */
		return {22, 26, 100};
	default:
		return {40, 26, 34};
	}
}

/* Split and Quad put panels in windows of their own; the rest are one window. */
bool windowed(LayoutPreset preset)
{
	return preset == LayoutPreset::Split || preset == LayoutPreset::Quad;
}

constexpr const char *kScenesId = "studio-ui-scenes";
constexpr const char *kSourcesId = "studio-ui-sources";
/* The top bar is not a dock: it sits in the menu row's empty right end. */
constexpr const char *kTopBarName = "studioUiTopBar";

/* OBS's own panels that a Church panel replaces (object names from OBS's
   OBSBasic.ui and OBSBasic.cpp). The Audio Mixer stays, in its own window
   (mixer-window.cpp). */
constexpr const char *kReplacedDocks[] = {"scenesDock", "sourcesDock", "transitionsDock", "controlsDock"};

QPointer<QAction> menuAction;
QPointer<QAction> keysAction;
std::vector<QPointer<QShortcut>> shortcuts;

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

QDockWidget *dock(const char *name)
{
	return mainWindow()->findChild<QDockWidget *>(QString::fromUtf8(name));
}

config_t *config()
{
	return obs_frontend_get_user_config();
}

bool isOn()
{
	const char *value = config_get_string(config(), kSection, kKey);
	return value && strcmp(value, "on") == 0;
}

QAction *lockAction()
{
	return mainWindow()->findChild<QAction *>(QStringLiteral("lockDocks"));
}

/* Studio Mode's middle column (Transition button, Quick Transitions, T-bar)
   is rebuilt each time Studio Mode turns on. It has no name; its T-bar is
   the slider OBS gives the "slider-tbar" class, and the column is its parent. */
QWidget *studioColumn()
{
	for (QSlider *slider : mainWindow()->findChildren<QSlider *>()) {
		if (slider->property("class").toString().contains("slider-tbar"))
			return slider->parentWidget();
	}
	return nullptr;
}

/* The Transition row: a slim row in OBS's centre column right under the
   screens ("canvasEditor"). Made once. */
QWidget *switcherRow(bool create)
{
	QWidget *central = mainWindow()->centralWidget();
	if (!central)
		return nullptr;
	auto *existing = central->findChild<QWidget *>(QString::fromLatin1(Switcher::kObjectName));
	if (existing || !create)
		return existing;

	auto *column = qobject_cast<QBoxLayout *>(central->layout());
	auto *screens = central->findChild<QWidget *>(QStringLiteral("canvasEditor"), Qt::FindDirectChildrenOnly);
	if (!column || !screens || column->indexOf(screens) < 0)
		return nullptr;
	auto *row = new Switcher(central);
	column->insertWidget(column->indexOf(screens) + 1, row);
	return row;
}

/* On: OBS's middle column goes, so Preview and Program sit side by side at
   full size, and the Transition row shows under them in Studio Mode.
   OBS's Properties / Filters bar goes too: Church Sources has those for the
   picked source. Off: the bar comes back as View → Source Toolbar has it. */
void setSwitcher(bool on)
{
	if (QWidget *column = studioColumn())
		column->setVisible(!on);
	if (QWidget *row = switcherRow(on))
		row->setVisible(on && obs_frontend_preview_program_mode_active());
	if (QWidget *central = mainWindow()->centralWidget()) {
		if (auto *bar = central->findChild<QWidget *>(QStringLiteral("contextContainer"))) {
			config_set_default_bool(config(), "BasicWindow", "ShowContextToolbars", true);
			bar->setVisible(!on && config_get_bool(config(), "BasicWindow", "ShowContextToolbars"));
		}
	}
}

/* The top bar's buttons in the menu row's empty right end, or away. */
void setTopBar(bool on)
{
	QMainWindow *main = mainWindow();
	auto *bar = main->findChild<QWidget *>(QString::fromLatin1(kTopBarName));
	if (!bar)
		return;
	QMenuBar *menu = main->menuBar();
	if (on) {
		if (menu->cornerWidget(Qt::TopRightCorner) != bar)
			menu->setCornerWidget(bar, Qt::TopRightCorner);
		bar->show();
	} else {
		if (menu->cornerWidget(Qt::TopRightCorner) == bar)
			menu->setCornerWidget(nullptr, Qt::TopRightCorner);
		bar->hide();
	}
}

/* The layout (at any depth) that holds this widget, so it can be aligned. */
QLayout *layoutHolding(QLayout *layout, QWidget *widget)
{
	if (!layout)
		return nullptr;
	for (int i = 0; i < layout->count(); ++i) {
		QLayoutItem *item = layout->itemAt(i);
		if (item->widget() == widget)
			return layout;
		if (QLayout *found = layoutHolding(item->layout(), widget))
			return found;
	}
	return nullptr;
}

/* A tag is a small pill, not a full-width bar: keep it to its text. */
void setPill(QLabel *label, bool on)
{
	for (QWidget *w = label->parentWidget(); w; w = w->parentWidget()) {
		if (QLayout *layout = layoutHolding(w->layout(), label)) {
			layout->setAlignment(label, on ? Qt::AlignLeft : Qt::Alignment());
			return;
		}
	}
}

/* In Studio Mode OBS writes "Program: <scene>" into the label again every
   time it updates the indicators (OBSBasic::UpdatePreviewProgramIndicators:
   scene and preview changes, transitions, renames, Reset UI), with no
   signal of its own. A new text means a repaint, so this puts "Live" back
   just before the label paints, and keeps OBS's newest text for when the
   layout is turned off. */
class KeepLiveText : public QObject {
public:
	using QObject::QObject;

	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (event->type() != QEvent::Paint)
			return false;
		auto *label = qobject_cast<QLabel *>(watched);
		if (!label || label->property("churchTag").toString().isEmpty())
			return false;
		const QString live = QString::fromUtf8(obs_module_text("Scenes.Live"));
		if (label->text() != live) {
			label->setProperty("churchObsText", label->text());
			label->setText(live);
		}
		return false;
	}
};

QPointer<KeepLiveText> keepLiveText;

/* Preview / Program labels as the design's tags: blue Preview, red "Live"
   (outlined, filled while streaming). The theme draws them from the churchTag
   property; without it they look as OBS draws them, with OBS's own text. */
void setTags(bool on)
{
	QMainWindow *main = mainWindow();
	auto *preview = main->findChild<QLabel *>(QStringLiteral("previewLabel"));
	QLabel *program = nullptr;
	for (QLabel *label : main->findChildren<QLabel *>()) {
		if (label != preview && label->property("class").toString().contains("label-preview-title"))
			program = label;
	}
	const bool live = obs_frontend_streaming_active();
	if (preview) {
		setStyleProp(preview, "churchTag", on ? QStringLiteral("preview") : QString());
		setPill(preview, on);
	}
	if (program) {
		setStyleProp(program, "churchTag",
			     on ? (live ? QStringLiteral("live") : QStringLiteral("program")) : QString());
		const QVariant obsText = program->property("churchObsText");
		if (on) {
			if (!obsText.isValid())
				program->setProperty("churchObsText", program->text());
			program->setText(QString::fromUtf8(obs_module_text("Scenes.Live")));
			/* OBS makes a new label each time Studio Mode turns on, and
			   installing again on the same label only moves the filter. */
			if (!keepLiveText)
				keepLiveText = new KeepLiveText(main);
			program->installEventFilter(keepLiveText);
		} else {
			if (keepLiveText)
				program->removeEventFilter(keepLiveText);
			if (obsText.isValid()) {
				program->setText(obsText.toString());
				program->setProperty("churchObsText", QVariant());
			}
		}
		setPill(program, on);
	}
}

bool keysOn()
{
	config_set_default_bool(config(), kSection, kKeysKey, true);
	return config_get_bool(config(), kSection, kKeysKey);
}

/* On with the Studio layout, unless the scene keys are turned off. */
void setShortcutsEnabled(bool on)
{
	on = on && keysOn();
	for (const QPointer<QShortcut> &shortcut : shortcuts) {
		if (shortcut)
			shortcut->setEnabled(on);
	}
}

/* A drop-down, list or number box uses typed digits and letters itself
   (jump to an item, type a value). Claiming the key for it there means a
   "2" typed into a camera list never switches what goes out. */
class KeysToFocusedControl : public QObject {
public:
	using QObject::QObject;

	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (event->type() != QEvent::ShortcutOverride)
			return false;
		auto *key = static_cast<QKeyEvent *>(event);
		const bool ours = key->modifiers() == Qt::NoModifier &&
				  ((key->key() >= Qt::Key_1 && key->key() <= Qt::Key_9) || key->key() == Qt::Key_T);
		if (ours && (qobject_cast<QComboBox *>(watched) || qobject_cast<QAbstractSpinBox *>(watched) ||
			     qobject_cast<QAbstractItemView *>(watched)))
			event->accept();
		return false;
	}
};

LayoutPreset currentPreset()
{
	const char *value = config_get_string(config(), kSection, kPresetKey);
	if (value && strcmp(value, "sound") == 0)
		return LayoutPreset::Sound;
	if (value && strcmp(value, "picture") == 0)
		return LayoutPreset::Picture;
	if (value && strcmp(value, "split") == 0)
		return LayoutPreset::Split;
	if (value && strcmp(value, "quad") == 0)
		return LayoutPreset::Quad;
	return LayoutPreset::Studio;
}

const char *presetId(LayoutPreset preset)
{
	switch (preset) {
	case LayoutPreset::Sound:
		return "sound";
	case LayoutPreset::Picture:
		return "picture";
	case LayoutPreset::Split:
		return "split";
	case LayoutPreset::Quad:
		return "quad";
	default:
		return "studio";
	}
}

QByteArray presetStateKey(LayoutPreset preset)
{
	return QByteArray(kPresetStateKey) + presetId(preset);
}

/* The proportions of each preset.
   Full, Sound, Picture: the sound row along the bottom (rowsFor()), the
   Audio Mixer beside the Sound Desk; Scenes over Sources on the right of
   the screens (Scenes kScenesPercent of the top row).
   Split: Scenes beside Sources under the screens (Scenes 60%),
   kBottomPercent of the height; the sound panels are a window.
   Quad: everything is a window, placed by arrange(). */
void sizeDocks()
{
	QMainWindow *main = mainWindow();
	QDockWidget *scenes = dock(kScenesId);
	QDockWidget *sources = dock(kSourcesId);
	const LayoutPreset preset = currentPreset();
	if (!scenes || !sources || preset == LayoutPreset::Quad)
		return;
	const int w = main->width(), h = main->height();
	if (preset == LayoutPreset::Split) {
		main->resizeDocks({scenes}, {h * kBottomPercent / 100}, Qt::Vertical);
		main->resizeDocks({scenes, sources}, {w * 60 / 100, w * 40 / 100}, Qt::Horizontal);
		return;
	}
	const Rows rows = rowsFor(preset);
	QDockWidget *mixer = panelDock(kMixerDockId);
	QDockWidget *console = panelDock(kConsoleDockId);
	const bool mixerDocked = mixer && !mixer->isFloating();
	const int sound = h * rows.soundPercent / 100;
	if (mixerDocked) {
		main->resizeDocks({mixer}, {sound}, Qt::Vertical);
		if (console && console->isVisible() && !console->isFloating())
			main->resizeDocks({mixer, console},
					  {w * rows.mixerPercent / 100, w * (100 - rows.mixerPercent) / 100},
					  Qt::Horizontal);
	}
	const int top = h - (mixerDocked ? sound : 0);
	main->resizeDocks({scenes}, {std::max(kSideMinWidth, w * rows.sidePercent / 100)}, Qt::Horizontal);
	main->resizeDocks({scenes, sources}, {top * kScenesPercent / 100, top * (100 - kScenesPercent) / 100},
			  Qt::Vertical);
}

/* The bottom row (the sound row, or Split's Scenes and Sources) runs the
   full width; the right column (Scenes over Sources) only spans the top,
   which keeps the two rows' splits apart. */
void setCorners()
{
	QMainWindow *main = mainWindow();
	main->setCorner(Qt::BottomLeftCorner, Qt::BottomDockWidgetArea);
	main->setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
	main->setCorner(Qt::TopRightCorner, Qt::RightDockWidgetArea);
}

/* Re-applies the proportions when the window changes size shortly after
   the layout was set (e.g. OBS maximising itself at start-up). After that,
   sizes the user drags are left alone. */
class SizeAgainOnResize : public QObject {
public:
	static void watch(QMainWindow *main)
	{
		auto *watcher = new SizeAgainOnResize(main);
		main->installEventFilter(watcher);
		QTimer::singleShot(5000, watcher, [watcher, main]() {
			main->removeEventFilter(watcher);
			watcher->deleteLater();
		});
	}

	bool eventFilter(QObject *, QEvent *event) override
	{
		if (event->type() == QEvent::Resize)
			QTimer::singleShot(0, this, sizeDocks);
		return false;
	}

private:
	using QObject::QObject;
};

/* Puts a window's outer frame (title bar included) on `r`, and again a
   moment later: Windows gives a new window its frame (and restores a
   window that was maximised) only once it is shown. */
void placeFrame(QWidget *window, const QRect &r)
{
	auto place = [window, r]() {
		const QRect frame = window->frameGeometry(), inner = window->geometry();
		const QMargins margins(inner.left() - frame.left(), inner.top() - frame.top(),
				       frame.right() - inner.right(), frame.bottom() - inner.bottom());
		window->setGeometry(r.marginsRemoved(margins));
	};
	place();
	QTimer::singleShot(150, window, place);
}

/* The screen OBS is on, without the taskbar. */
QRect workArea()
{
	QMainWindow *main = mainWindow();
	QScreen *screen = main->screen();
	return screen ? screen->availableGeometry() : main->frameGeometry();
}

/* Places every panel for a preset, at its own proportions. Full, Sound and
   Picture: one OBS window, everything docked (Picture's Sound Desk aside).
   Split and Quad: OBS's window and windows of their own tiling the screen,
   so any one can be closed and something else (a browser with the YouTube
   chat, say) snapped into its place. */
void arrange(LayoutPreset preset)
{
	QMainWindow *main = mainWindow();
	QDockWidget *scenes = dock(kScenesId);
	QDockWidget *sources = dock(kSourcesId);
	QDockWidget *console = panelDock(kConsoleDockId);
	QDockWidget *mixer = panelDock(kMixerDockId);
	QDockWidget *multiview = panelDock(kMultiviewDockId);
	if (!scenes || !sources)
		return;
	auto dockAt = [main](QDockWidget *panel, Qt::DockWidgetArea area) {
		/* A window again docks first (into its old place), then comes out
		   of the layout and goes where the preset wants it, so one dropped
		   onto another (tabs) comes back on its own. */
		if (panel->isFloating())
			panel->setFloating(false);
		main->removeDockWidget(panel);
		main->addDockWidget(area, panel);
		panel->setVisible(true);
	};

	/* Panels that belong together stay together, in every layout: Scenes
	   with Sources, the Audio Mixer with the Sound Desk. Split has Scenes
	   beside Sources under the screens. */
	auto pairScenesSources = [&]() {
		dockAt(scenes, Qt::BottomDockWidgetArea);
		dockAt(sources, Qt::BottomDockWidgetArea);
		main->splitDockWidget(scenes, sources, Qt::Horizontal);
	};
	/* The Sound Desk starts where it is on screen. Picture keeps it closed:
	   it starts there only if the collection already has one, or once it is
	   opened from the top bar. */
	if (preset != LayoutPreset::Picture)
		MixerLink::instance()->ensureRunning();
	const QRect area = workArea();
	const int halfW = area.width() / 2, halfH = area.height() / 2;
	const QRect left(area.left(), area.top(), halfW, area.height());
	const QRect right(area.left() + halfW, area.top(), area.width() - halfW, area.height());
	switch (preset) {
	case LayoutPreset::Split:
		/* Two halves of the screen. Left: OBS, the screens with Scenes and
		   Sources side by side under them. Right: the Audio Mixer over the
		   Mixing Console, in one window. */
		usePanelWindows({LayoutWindow::Sound});
		main->showNormal();
		placeFrame(main, left);
		pairScenesSources();
		placeLayoutWindow(LayoutWindow::Sound, right);
		if (multiview)
			multiview->setVisible(false);
		break;
	case LayoutPreset::Quad:
		/* Four quarters: top left OBS (the screens and Transition), top right
		   Scenes beside Sources, bottom left the Multiview, bottom right the
		   Audio Mixer over the Mixing Console. */
		usePanelWindows({LayoutWindow::Pair, LayoutWindow::Sound, LayoutWindow::Multiview});
		main->showNormal();
		placeFrame(main, QRect(area.left(), area.top(), halfW, halfH));
		placeLayoutWindow(LayoutWindow::Pair, QRect(area.left() + halfW, area.top(), area.width() - halfW, halfH));
		placeLayoutWindow(LayoutWindow::Multiview, QRect(area.left(), area.top() + halfH, halfW, area.height() - halfH));
		placeLayoutWindow(LayoutWindow::Sound,
				  QRect(area.left() + halfW, area.top() + halfH, area.width() - halfW, area.height() - halfH));
		break;
	default:
		/* One OBS window in two rows. Top: the screens and Transition, with
		   Scenes over Sources on the right. Bottom, the full width: the Audio
		   Mixer beside the Sound Desk. Picture keeps the bottom row to the
		   Audio Mixer; its Sound Desk opens from the top bar as a window over
		   the lower right of the screen. */
		ungroupPanels();
		dockAt(scenes, Qt::RightDockWidgetArea);
		dockAt(sources, Qt::RightDockWidgetArea);
		main->splitDockWidget(scenes, sources, Qt::Vertical);
		if (mixer)
			dockAt(mixer, Qt::BottomDockWidgetArea);
		if (console && preset == LayoutPreset::Picture) {
			if (!console->isFloating())
				console->setFloating(true);
			console->setVisible(false);
			const int w = area.width() * 60 / 100, h = area.height() * 60 / 100;
			console->setGeometry(area.right() - w - 40, area.bottom() - h - 40, w, h);
		} else if (console && mixer) {
			dockAt(console, Qt::BottomDockWidgetArea);
			main->splitDockWidget(mixer, console, Qt::Horizontal);
		}
		if (multiview)
			multiview->setVisible(false);
		/* Full screen. Qt may already count the window as maximised at a
		   smaller size (restored from a Split or Quad session), and then
		   showMaximized() does nothing: back to normal first, and look again
		   once Windows has settled. */
		main->showNormal();
		main->showMaximized();
		QTimer::singleShot(150, main, [main]() {
			const QScreen *screen = main->screen();
			if (screen && main->frameGeometry().width() < screen->availableGeometry().width() * 9 / 10) {
				main->showNormal();
				main->showMaximized();
			}
		});
		break;
	}
}

void applyOn()
{
	QMainWindow *main = mainWindow();
	QDockWidget *scenes = dock(kScenesId);
	if (!scenes)
		return;

	/* Unlock while moving things, or OBS refuses to re-dock them. */
	QAction *lock = lockAction();
	if (lock && lock->isChecked())
		lock->trigger();

	for (const char *name : kReplacedDocks) {
		if (QDockWidget *replaced = dock(name))
			replaced->setVisible(false);
	}

	setCorners();
	/* OBS's own mixer dock stays docked (and hidden) for when the layout
	   is turned off; ours stands in for it. */
	if (QDockWidget *mixer = dock("mixerDock")) {
		mixer->setFloating(false);
		main->addDockWidget(Qt::RightDockWidgetArea, mixer);
	}
	MixerWindow::instance()->adopt(true);
	arrange(currentPreset());

	/* Sizes only stick once Qt has laid the moved docks out, so set them on
	   the next turn of the event loop, and again if the window is maximised
	   in the next few seconds (Qt would give all the new width to Sources). */
	QTimer::singleShot(0, main, sizeDocks);
	SizeAgainOnResize::watch(main);
	config_set_int(config(), kSection, kVersionKey, kLayoutVersion);

	setTopBar(true);
	setSwitcher(true);
	setTags(true);
	setShortcutsEnabled(true);

	if (lock && !lock->isChecked()) {
		lock->trigger();
		config_set_bool(config(), kSection, kLockedKey, true);
	}
}

/* With docks unlocked for the move, then locked again as the layout had them. */
template<typename Move> void unlocked(Move &&move)
{
	QAction *lock = lockAction();
	const bool wasLocked = lock && lock->isChecked();
	if (wasLocked)
		lock->trigger();
	move();
	if (wasLocked)
		lock->trigger();
}

void applyOff()
{
	for (const char *name : kReplacedDocks) {
		if (QDockWidget *replaced = dock(name))
			replaced->setVisible(true);
	}
	ungroupPanels();
	if (QDockWidget *own = dock(kSourcesId))
		own->setVisible(false);
	MixerWindow::instance()->adopt(false);
	/* Every dock back in the main window: now the user's own arrangement. */
	if (const char *original = config_get_string(config(), kSection, kOriginalKey)) {
		unlocked([original]() { mainWindow()->restoreState(QByteArray::fromBase64(original)); });
		config_remove_value(config(), kSection, kOriginalKey);
	}
	setTopBar(false);
	setSwitcher(false);
	setTags(false);
	setShortcutsEnabled(false);

	QAction *lock = lockAction();
	if (lock && lock->isChecked() && config_get_bool(config(), kSection, kLockedKey))
		lock->trigger();
	config_set_bool(config(), kSection, kLockedKey, false);
}

void setOn(bool on);

void savePresetState()
{
	if (!isOn())
		return;
	config_set_string(config(), kSection, presetStateKey(currentPreset()).constData(),
			  mainWindow()->saveState().toBase64().constData());
	config_set_string(config(), kSection, (presetStateKey(currentPreset()) + "-window").constData(),
			  mainWindow()->saveGeometry().toBase64().constData());
	if (panelsGrouped())
		config_set_string(config(), kSection, (presetStateKey(currentPreset()) + "-group").constData(),
				  layoutWindowsGeometry().toBase64().constData());
}

void setOn(bool on)
{
	/* The user's own arrangement, from before the Studio layout took over
	   (first run on an OBS already set up), so turning it off gives it back. */
	if (on && !isOn() && !config_get_string(config(), kSection, kOriginalKey))
		config_set_string(config(), kSection, kOriginalKey, mainWindow()->saveState().toBase64().constData());
	config_set_string(config(), kSection, kKey, on ? "on" : "off");
	if (on)
		applyOn();
	else
		applyOff();
	config_save_safe(config(), "tmp", nullptr);
	if (menuAction)
		menuAction->setChecked(on);
}

/* Our docks never show OBS's title strip: each panel has its own heading. */
/* Docked, Scenes and Sources show their own heading only; as windows of
   their own (Quad) they get OBS's title strip back, to move and close them. */
/* Scenes' and Sources' handle while docked: a slim strip with a dotted grip
   in the middle. Dragging it moves the panel (QDockWidget takes the mouse
   events the strip leaves alone), double-clicking floats it. */
class GripBar : public QWidget {
public:
	explicit GripBar(QWidget *parent) : QWidget(parent)
	{
		setFixedHeight(10);
		setCursor(Qt::SizeAllCursor);
		setToolTip(QString::fromUtf8(obs_module_text("Layout.DragTip")));
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(underMouse() ? kMuted : kHover);
		const int y = height() / 2;
		for (int i = -3; i <= 3; ++i)
			p.drawEllipse(QPointF(width() / 2.0 + i * 6, y), 1.5, 1.5);
	}
	void enterEvent(QEnterEvent *) override { update(); }
	void leaveEvent(QEvent *) override { update(); }
};

void setTitleBar(QDockWidget *own)
{
	if (own->isFloating()) {
		if (QWidget *grip = own->titleBarWidget()) {
			own->setTitleBarWidget(nullptr);
			grip->deleteLater();
		}
	} else if (!dynamic_cast<GripBar *>(own->titleBarWidget())) {
		QWidget *old = own->titleBarWidget();
		own->setTitleBarWidget(new GripBar(own));
		if (old)
			old->deleteLater();
	}
}

void hideTitleBars()
{
	for (const char *id : {kScenesId, kSourcesId}) {
		QDockWidget *own = dock(id);
		if (!own)
			continue;
		setTitleBar(own);
		if (!own->property("churchTitleHooked").toBool()) {
			own->setProperty("churchTitleHooked", true);
			QObject::connect(own, &QDockWidget::topLevelChanged, own, [own](bool) {
				setTitleBar(own);
				keepPanelsMovable();
			});
		}
	}
}

void onEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		hideTitleBars();
		if (!config_get_string(config(), kSection, kKey)) {
			/* First run of this version: start with the Studio layout. */
			setOn(true);
		} else if (isOn() && config_get_int(config(), kSection, kVersionKey) < kLayoutVersion) {
			/* The arrangement changed since this PC last laid it out; what
			   was saved for the presets is of the old arrangement. */
			for (LayoutPreset preset : kPresets)
				for (const char *suffix : {"", "-window", "-group"})
					config_remove_value(config(), kSection, (presetStateKey(preset) + suffix).constData());
			setOn(true);
		} else if (isOn()) {
			/* OBS restored where the docks are; the Studio Mode column
			   and the labels are rebuilt by OBS, so redo those. */
			setCorners();
			MixerWindow::instance()->adopt(true);
			setTopBar(true);
			setSwitcher(true);
			setTags(true);
			setShortcutsEnabled(true);
		} else {
			setTopBar(false);
			setShortcutsEnabled(false);
		}
		if (menuAction)
			menuAction->setChecked(isOn());
		if (keysAction)
			keysAction->setChecked(keysOn());
		return;
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
		if (isOn()) {
			/* OBS builds the column right after this event. */
			QTimer::singleShot(0, []() {
				setSwitcher(true);
				setTags(true);
			});
		}
		return;
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
		if (isOn())
			setSwitcher(true);
		return;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		if (isOn())
			setTags(true);
		return;
	case OBS_FRONTEND_EVENT_EXIT:
		/* OBS keeps the arrangement itself; this keeps it for the preset too. */
		savePresetState();
		return;
	default:
		return;
	}
}

} // namespace

LayoutPreset layoutPreset()
{
	return currentPreset();
}

QString layoutPresetName(LayoutPreset preset)
{
	switch (preset) {
	case LayoutPreset::Sound:
		return QString::fromUtf8(obs_module_text("Layout.Sound"));
	case LayoutPreset::Picture:
		return QString::fromUtf8(obs_module_text("Layout.Picture"));
	case LayoutPreset::Split:
		return QString::fromUtf8(obs_module_text("Layout.Split"));
	case LayoutPreset::Quad:
		return QString::fromUtf8(obs_module_text("Layout.Quad"));
	default:
		return QString::fromUtf8(obs_module_text("Layout.Studio"));
	}
}

/* The panels a preset places. Picking the preset brings back any of them
   that was closed (to make room for a browser dock, say), where it was. */
std::vector<QDockWidget *> presetPanels(LayoutPreset preset)
{
	/* Split's and Quad's other panels sit in windows (showLayoutWindows). */
	if (preset == LayoutPreset::Quad)
		return {};
	std::vector<QDockWidget *> panels = {dock(kScenesId), dock(kSourcesId)};
	if (!windowed(preset))
		panels.push_back(panelDock(kMixerDockId));
	/* Picture's Sound Desk is a window opened from the top bar. */
	if (!windowed(preset) && preset != LayoutPreset::Picture)
		panels.push_back(panelDock(kConsoleDockId));
	return panels;
}

void showPresetPanels(LayoutPreset preset)
{
	if (windowed(preset)) {
		MixerLink::instance()->ensureRunning();
		showLayoutWindows();
	}
	for (QDockWidget *panel : presetPanels(preset)) {
		if (panel && !panel->isVisible())
			panel->setVisible(true);
	}
}

/* The top bar's Layout button names the layout as soon as it changes, from
   whichever way it was picked (menu, Ctrl+Alt+1–5, Tools). */
static void nameOnTopBar(LayoutPreset preset)
{
	if (auto *button = mainWindow()->findChild<QPushButton *>(QStringLiteral("studioUiLayoutButton")))
		button->setText(layoutPresetName(preset));
}

void setLayoutPreset(LayoutPreset preset)
{
	nameOnTopBar(preset);
	if (isOn() && preset == currentPreset()) {
		/* The same preset again: its closed panels come back, nothing moves. */
		unlocked([preset]() { showPresetPanels(preset); });
		keepPanelsMovable();
		return;
	}
	savePresetState();
	config_set_string(config(), kSection, kPresetKey, presetId(preset));
	const char *saved = config_get_string(config(), kSection, presetStateKey(preset).constData());
	if (!isOn() || !saved || !*saved) {
		/* First time in this preset (or the layout was off): its own arrangement. */
		setOn(true);
		return;
	}
	/* As it was last left: the corners first (Qt doesn't save them), and
	   OBS's own window where this preset had it. */
	const char *window = config_get_string(config(), kSection, (presetStateKey(preset) + "-window").constData());
	const QByteArray geometry = window ? QByteArray::fromBase64(QByteArray(window)) : QByteArray();
	const char *group = config_get_string(config(), kSection, (presetStateKey(preset) + "-group").constData());
	const QByteArray groupGeometry = group ? QByteArray::fromBase64(QByteArray(group)) : QByteArray();
	unlocked([saved, preset, geometry, groupGeometry]() {
		/* Back in their docks first: the saved arrangement places docks. */
		ungroupPanels();
		setCorners();
		if (!geometry.isEmpty())
			mainWindow()->restoreGeometry(geometry);
		mainWindow()->restoreState(QByteArray::fromBase64(QByteArray(saved)));
		hideTitleBars();
		if (preset == LayoutPreset::Quad)
			usePanelWindows({LayoutWindow::Pair, LayoutWindow::Sound, LayoutWindow::Multiview});
		else if (preset == LayoutPreset::Split)
			usePanelWindows({LayoutWindow::Sound});
		if (windowed(preset)) {
			restoreLayoutWindowsGeometry(groupGeometry);
			showLayoutWindows();
		}
		for (const char *name : kReplacedDocks) {
			if (QDockWidget *replaced = dock(name))
				replaced->setVisible(false);
		}
		MixerWindow::instance()->adopt(true);
		showPresetPanels(preset);
	});
	keepPanelsMovable();
	config_save_safe(config(), "tmp", nullptr);
}

void resetLayoutPreset()
{
	config_set_string(config(), kSection, presetStateKey(currentPreset()).constData(), "");
	setOn(true);
}

void initLayout()
{
	QMainWindow *main = mainWindow();

	QAction *action = churchMenu()->addAction(obs_module_text("Layout.Menu"));
	action->setCheckable(true);
	QObject::connect(action, &QAction::triggered, [](bool checked) { setOn(checked); });
	menuAction = action;

	/* 1–9 pick a scene, T runs the transition. Window shortcuts only work
	   while OBS's main window has focus, and text fields, drop-downs and
	   lists take the keys first, so typing a name, a number or into a list
	   never switches anything. Tools → Church Studio → Scene keys turns
	   them off. */
	for (int i = 0; i < 9; ++i) {
		auto *shortcut = new QShortcut(QKeySequence(Qt::Key_1 + i), main);
		shortcut->setContext(Qt::WindowShortcut);
		QObject::connect(shortcut, &QShortcut::activated, [i]() { ScenesDock::pick(i); });
		shortcuts.emplace_back(shortcut);
	}
	/* Ctrl+Alt+1 to 5: Full, Sound, Picture, Split, Quad (the layout comes
	   on if it was off). Not taken from text fields: they don't use
	   Ctrl+Alt+digits. */
	for (int i = 0; i < static_cast<int>(std::size(kPresets)); ++i) {
		auto *pick = new QShortcut(QKeySequence(Qt::CTRL | Qt::ALT | (Qt::Key_1 + i)), main);
		pick->setContext(Qt::ApplicationShortcut);
		const LayoutPreset preset = kPresets[i];
		QObject::connect(pick, &QShortcut::activated, [preset]() { setLayoutPreset(preset); });
	}
	auto *take = new QShortcut(QKeySequence(Qt::Key_T), main);
	take->setContext(Qt::WindowShortcut);
	QObject::connect(take, &QShortcut::activated, []() { Switcher::take(); });
	shortcuts.emplace_back(take);
	setShortcutsEnabled(false);
	qApp->installEventFilter(new KeysToFocusedControl(main));

	QAction *keys = churchMenu()->addAction(obs_module_text("Keys.Menu"));
	keys->setCheckable(true);
	QObject::connect(keys, &QAction::triggered, [](bool checked) {
		config_set_bool(config(), kSection, kKeysKey, checked);
		config_save_safe(config(), "tmp", nullptr);
		setShortcutsEnabled(isOn());
	});
	keysAction = keys;

	/* View → Reset UI and Docks → Reset Docks bring back the Studio layout,
	   freshly sized: the Church panels are this setup's own UI. This runs
	   after OBS's own handler, which floats and hides plugin docks only when
	   the reset goes ahead (not when its "Are you sure" is answered No). */
	for (const char *name : {"resetUI", "resetDocks"}) {
		if (QAction *reset = main->findChild<QAction *>(QString::fromLatin1(name))) {
			QObject::connect(reset, &QAction::triggered, []() {
				QDockWidget *scenes = dock(kScenesId);
				if (scenes && scenes->isFloating() && !scenes->isVisible())
					setOn(true);
			});
		}
	}

	obs_frontend_add_event_callback(onEvent, nullptr);
}

void shutdownLayout()
{
	obs_frontend_remove_event_callback(onEvent, nullptr);
}

} // namespace church
