/*
Church Control: the Audio Mixer's strips, in the Mixing Console's look.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "mixer-strips.hpp"

#include "church-style.hpp"
#include "console/console.hpp"
#include "console/widgets.hpp"
#include "hub.hpp"
#include "mixer-link.hpp"
#include "protection.hpp"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace church {
namespace {

constexpr int kGlobalChannels = 6; /* Desktop Audio 1-2, Mic/Aux 1-4 */
constexpr float kNoLevel = -120.0f;

bool privateBool(obs_source_t *source, const char *key)
{
	obs_data_t *settings = obs_source_get_private_settings(source);
	const bool value = obs_data_get_bool(settings, key);
	obs_data_release(settings);
	return value;
}

/* As OBS's own mixer decides (frontend/widgets/AudioMixer.cpp). */
bool inMixer(obs_source_t *source)
{
	return source && (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO) && obs_source_active(source) &&
	       obs_source_audio_active(source) && !privateBool(source, "mixer_hidden");
}

void setHidden(obs_source_t *source, bool hidden)
{
	obs_data_t *settings = obs_source_get_private_settings(source);
	obs_data_set_bool(settings, "mixer_hidden", hidden);
	obs_data_release(settings);
}

float volumeDb(obs_source_t *source)
{
	const float mul = obs_source_get_volume(source);
	return mul <= 0.0f ? console::kSilentDb - 1.0f : obs_mul_to_db(mul);
}

bool isConsoleOut(obs_source_t *source)
{
	const char *id = obs_source_get_unversioned_id(source);
	return id && strcmp(id, "studio_mixer_out") == 0;
}

QPushButton *toolButton(QWidget *parent, const char *iconName, const QString &tip)
{
	auto *b = new QPushButton(parent);
	b->setProperty("console", "tiny");
	b->setIcon(icon(iconName, kIcon, 14));
	b->setIconSize(QSize(14, 14));
	b->setToolTip(tip);
	b->setAccessibleName(tip);
	b->setFocusPolicy(Qt::TabFocus);
	return b;
}

/* The menus live apart from the strips and keep their own reference: the
   list may drop a strip (its source left the scene) while a menu is open. */
QMenu *newMenu(QWidget *owner)
{
	auto *menu = new QMenu(owner->window());
	menu->setAttribute(Qt::WA_DeleteOnClose);
	return menu;
}

void addSourceActions(QMenu *menu, obs_source_t *source)
{
	const OBSSource s = source;
	menu->addAction(text("Sources.Filters"), [s]() {
		if (!refuseIfLocked())
			obs_frontend_open_source_filters(s);
	});
	menu->addAction(text("Sources.Properties"), [s]() {
		if (!refuseIfLocked())
			obs_frontend_open_source_properties(s);
	});
	menu->addSeparator();
	menu->addAction(text("Mixer.Hide"), [s]() {
		if (!refuseIfLocked())
			setHidden(s, true);
	});
}

void addMixerActions(QMenu *menu)
{
	menu->addAction(text("Mixer.UnhideAll"), []() {
		if (!refuseIfLocked())
			unhideAllInMixer();
	});
	menu->addAction(text("Mixer.AdvancedAudio"), []() {
		if (!refuseIfLocked())
			openAdvancedAudio();
	});
}

} // namespace

void openAdvancedAudio()
{
	auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	if (QAction *action = main->findChild<QAction *>(QStringLiteral("actionAdvAudioProperties")))
		action->trigger();
}

void unhideAllInMixer()
{
	obs_enum_sources(
		[](void *, obs_source_t *source) {
			if (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO)
				setHidden(source, false);
			return true;
		},
		nullptr);
}

/* ---------------------------------------------------------------- SourceStrip */

SourceStrip::SourceStrip(obs_source_t *source, bool flat, QWidget *parent)
	: QFrame(parent),
	  source_(obs_source_get_ref(source)),
	  meter_(obs_volmeter_create(OBS_FADER_LOG))
{
	peak_[0] = kNoLevel;
	peak_[1] = kNoLevel;
	setProperty("console", "strip");
	/* Upright: a Console strip. Flat: one row, the fader lying down. */
	if (flat)
		setFixedHeight(54);
	else
		setFixedWidth(console::kStripWidth);
	auto *layout = new QBoxLayout(flat ? QBoxLayout::LeftToRight : QBoxLayout::TopToBottom, this);
	/* As the Sound Desk's strips, so the two line up. */
	layout->setContentsMargins(flat ? QMargins(kGapM, kGapS, kGapM, kGapS) : QMargins(kGapS, kGapM, kGapS, kGapM));
	layout->setSpacing(flat ? kGapM : kGapS);

	/* The Console's outputs are white, like its Master; OBS's own sources blue. */
	auto *bar = new QFrame(this);
	if (flat)
		bar->setFixedWidth(4);
	else
		bar->setFixedHeight(4);
	bar->setStyleSheet(QStringLiteral("background: %1; border-radius: 2px;")
				   .arg((isConsoleOut(source_) ? kText : kBlue).name()));
	layout->addWidget(bar);

	name_ = new QLabel(this);
	name_->setProperty("console", "title");
	if (flat)
		name_->setFixedWidth(120);
	layout->addWidget(name_);

	fader_ = new console::Fader(this);
	fader_->setAccessibleName(text("Console.Volume"));
	connect(fader_, &console::Fader::dbChanged, this, [this](float db) {
		obs_source_set_volume(source_, db <= console::kSilentDb ? 0.0f : obs_db_to_mul(db));
	});
	fader_->setHorizontal(flat);
	layout->addWidget(fader_, 1, flat ? Qt::AlignVCenter : Qt::AlignHCenter);
	db_ = new QLabel(this);
	db_->setProperty("console", "value");
	db_->setAlignment(Qt::AlignCenter);
	if (flat)
		db_->setFixedWidth(56);
	layout->addWidget(db_);

	auto *buttons = new QHBoxLayout();
	buttons->setSpacing(8);
	mute_ = console::stateButton(QStringLiteral("M"), text("Console.Mute"), "mute", this);
	connect(mute_, &QPushButton::toggled, this, [this](bool on) { obs_source_set_muted(source_, on); });
	monitor_ = console::stateButton(QString(), text("Mixer.MonitorTip"), "monitor", this);
	monitor_->setIcon(toggleIcon("headphones", kText, kInk, 14));
	monitor_->setIconSize(QSize(14, 14));
	connect(monitor_, &QPushButton::toggled, this, [this](bool on) {
		/* A Sound Desk output: the mixer's own Listen (its checks, and the
		   interface's outputs when Listen plays there). */
		if (isConsoleOut(source_) && MixerLink::instance()->listening(source_) >= 0) {
			const bool now = MixerLink::instance()->requestListen(source_, on);
			if (now != on) {
				const QSignalBlocker block(monitor_);
				monitor_->setChecked(now);
			}
			return;
		}
		obs_source_set_monitoring_type(source_, on ? OBS_MONITORING_TYPE_MONITOR_AND_OUTPUT
							   : OBS_MONITORING_TYPE_NONE);
	});
	/* Centred under an upright strip; packed at the end of a flat row. */
	if (!flat)
		buttons->addStretch(1);
	buttons->addWidget(mute_);
	buttons->addWidget(monitor_);
	if (!flat)
		buttons->addStretch(1);
	layout->addLayout(buttons);

	/* Setup: Filters and Properties wait for the PIN. */
	auto *tools = new QHBoxLayout();
	tools->setSpacing(4);
	auto *filters = toolButton(this, "filter", text("Sources.Filters"));
	auto *properties = toolButton(this, "gear", text("Sources.Properties"));
	connect(filters, &QPushButton::clicked, this, [this]() {
		if (!refuseIfLocked())
			obs_frontend_open_source_filters(source_);
	});
	connect(properties, &QPushButton::clicked, this, [this]() {
		if (!refuseIfLocked())
			obs_frontend_open_source_properties(source_);
	});
	if (!flat)
		tools->addStretch(1);
	tools->addWidget(filters);
	tools->addWidget(properties);
	if (!flat)
		tools->addStretch(1);
	layout->addLayout(tools);

	obs_volmeter_attach_source(meter_, source_);
	obs_volmeter_add_callback(meter_, &SourceStrip::levels, this);
	tick(true);
}

SourceStrip::~SourceStrip()
{
	/* Removing the callback waits for a running one, so none reaches a
	   strip that is gone. */
	obs_volmeter_remove_callback(meter_, &SourceStrip::levels, this);
	obs_volmeter_destroy(meter_);
	obs_source_release(source_);
}

void SourceStrip::levels(void *param, const float[MAX_AUDIO_CHANNELS], const float peak[MAX_AUDIO_CHANNELS],
			 const float[MAX_AUDIO_CHANNELS])
{
	auto *self = static_cast<SourceStrip *>(param);
	const int channels = obs_volmeter_get_nr_channels(self->meter_);
	for (int ch = 0; ch < 2; ++ch) {
		/* A mono source shows its one side on both bars. */
		const float level = peak[channels > 1 ? ch : 0];
		float seen = self->peak_[ch].load(std::memory_order_relaxed);
		while (level > seen && !self->peak_[ch].compare_exchange_weak(seen, level, std::memory_order_relaxed)) {
		}
	}
}

void SourceStrip::tick(bool sync)
{
	const float l = peak_[0].exchange(kNoLevel), r = peak_[1].exchange(kNoLevel);
	auto linear = [](float db) { return db <= kNoLevel ? 0.0f : std::pow(10.0f, db / 20.0f); };
	fader_->setLevels(linear(l), linear(r));
	if (!sync)
		return;

	const QString name = QString::fromUtf8(obs_source_get_name(source_));
	if (name_->toolTip() != name) {
		name_->setToolTip(name);
		setAccessibleName(name);
	}
	const QString shown = name_->fontMetrics().elidedText(name, Qt::ElideRight, std::max(40, name_->width()));
	if (name_->text() != shown)
		name_->setText(shown);

	const float db = volumeDb(source_);
	if (!fader_->underMouse() || !(QApplication::mouseButtons() & Qt::LeftButton))
		fader_->setDb(db);
	db_->setText(console::dbText(db));
	/* OBS's "Lock volume" (Advanced Audio Properties) holds the fader. */
	fader_->setEnabled(!privateBool(source_, "volume_locked"));

	const bool muted = obs_source_muted(source_);
	if (mute_->isChecked() != muted) {
		const QSignalBlocker block(mute_);
		mute_->setChecked(muted);
	}
	const int listen = isConsoleOut(source_) ? MixerLink::instance()->listening(source_) : -1;
	const bool heard = listen >= 0 ? listen == 1 : obs_source_get_monitoring_type(source_) != OBS_MONITORING_TYPE_NONE;
	if (monitor_->isChecked() != heard) {
		const QSignalBlocker block(monitor_);
		monitor_->setChecked(heard);
	}
}

void SourceStrip::contextMenuEvent(QContextMenuEvent *event)
{
	QMenu *menu = newMenu(this);
	addSourceActions(menu, source_);
	menu->addSeparator();
	addMixerActions(menu);
	menu->popup(event->globalPos());
}

/* ---------------------------------------------------------------- MixerStrips */

MixerStrips::MixerStrips(QWidget *parent) : QFrame(parent)
{
	setProperty("console", "panel");
	setStyleSheet(console::consoleStyle());
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(8, 8, 8, 8);

	empty_ = new QLabel(text("Mixer.NoSources"), this);
	empty_->setProperty("console", "caption");
	empty_->setAlignment(Qt::AlignCenter);
	outer->addWidget(empty_);

	scroll_ = new QScrollArea(this);
	auto *scroll = scroll_;
	scroll->setWidgetResizable(true);
	scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *row = new QWidget(scroll);
	row_ = new QBoxLayout(QBoxLayout::LeftToRight, row);
	row_->setContentsMargins(0, 0, 0, 0);
	row_->setSpacing(6);
	row_->addStretch(1);
	scroll->setWidget(row);
	outer->addWidget(scroll, 1);

	timer_.setInterval(33);
	connect(&timer_, &QTimer::timeout, this, &MixerStrips::tick);
	/* Nobody sees the meters while OBS is minimised. */
	connect(Hub::instance(), &Hub::minimizedChanged, this, [this](bool minimized) {
		if (minimized)
			timer_.stop();
		else if (isVisible())
			timer_.start();
	});
}

void MixerStrips::showEvent(QShowEvent *event)
{
	QFrame::showEvent(event);
	refreshList();
	if (!Hub::instance()->minimized())
		timer_.start();
}

void MixerStrips::hideEvent(QHideEvent *event)
{
	QFrame::hideEvent(event);
	timer_.stop();
}

void MixerStrips::resizeEvent(QResizeEvent *event)
{
	QFrame::resizeEvent(event);
	/* Wide and short (Quad's window): a row per source with the fader lying
	   down, so every source shows. Room to stand: upright strips. A little
	   give either way, so it doesn't flip at the edge. */
	const double ratio = double(width()) / std::max(1, height());
	const bool flat = flat_ ? ratio > 1.8 : ratio > 2.2;
	if (flat == flat_)
		return;
	flat_ = flat;
	for (SourceStrip *strip : strips_)
		delete strip;
	strips_.clear();
	row_->setDirection(flat ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
	scroll_->setVerticalScrollBarPolicy(flat ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
	scroll_->setHorizontalScrollBarPolicy(flat ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
	refreshList();
}

void MixerStrips::contextMenuEvent(QContextMenuEvent *event)
{
	QMenu *menu = newMenu(this);
	addMixerActions(menu);
	menu->popup(event->globalPos());
}

void MixerStrips::tick()
{
	++ticks_;
	/* The list about once a second; values five times a second; meters every frame. */
	if (ticks_ % 30 == 0)
		refreshList();
	const bool sync = ticks_ % 6 == 0;
	for (SourceStrip *strip : strips_)
		strip->tick(sync);
}

void MixerStrips::refreshList()
{
	/* OBS's order: its global channels first, then the rest by name. */
	std::vector<obs_source_t *> wanted;
	for (uint32_t ch = 1; ch <= kGlobalChannels; ++ch) {
		obs_source_t *source = obs_get_output_source(ch);
		if (inMixer(source))
			wanted.push_back(source);
		else
			obs_source_release(source);
	}
	const size_t globals = wanted.size();
	struct Gather {
		std::vector<obs_source_t *> *list;
		size_t globals;
	} gather{&wanted, globals};
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			auto *g = static_cast<Gather *>(param);
			const auto end = g->list->begin() + static_cast<std::ptrdiff_t>(g->globals);
			if (inMixer(source) && std::find(g->list->begin(), end, source) == end)
				g->list->push_back(obs_source_get_ref(source));
			return true;
		},
		&gather);
	std::sort(wanted.begin() + static_cast<std::ptrdiff_t>(globals), wanted.end(), [](obs_source_t *a, obs_source_t *b) {
		return QString::fromUtf8(obs_source_get_name(a)).localeAwareCompare(QString::fromUtf8(obs_source_get_name(b))) < 0;
	});

	bool same = wanted.size() == strips_.size();
	for (size_t i = 0; same && i < wanted.size(); ++i)
		same = strips_[i]->source() == wanted[i];
	if (!same) {
		std::vector<SourceStrip *> next;
		for (obs_source_t *source : wanted) {
			auto it = std::find_if(strips_.begin(), strips_.end(),
					       [source](SourceStrip *s) { return s && s->source() == source; });
			if (it != strips_.end()) {
				next.push_back(*it);
				*it = nullptr;
			} else {
				next.push_back(new SourceStrip(source, flat_, row_->parentWidget()));
			}
		}
		for (SourceStrip *gone : strips_)
			delete gone;
		strips_ = std::move(next);
		/* Lay them out again in order, before the closing stretch. */
		for (SourceStrip *strip : strips_)
			row_->removeWidget(strip);
		for (size_t i = 0; i < strips_.size(); ++i)
			row_->insertWidget(static_cast<int>(i), strips_[i]);
	}
	for (obs_source_t *source : wanted)
		obs_source_release(source);
	empty_->setVisible(strips_.empty());
}

} // namespace church
