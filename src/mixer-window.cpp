/*
Church Control: the Audio Mixer in a window of its own, opened from the top
bar, with a loudness meter for what goes out and one-click broadcast sound.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "mixer-window.hpp"

#include "audio-watch.hpp"
#include "church-style.hpp"
#include "hub.hpp"
#include "mixer-strips.hpp"
#include "panel-docks.hpp"
#include "protection.hpp"

#include <QAction>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QScreen>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>
#include <util/config-file.h>

#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

namespace church {
namespace {

constexpr const char *kSection = "StudioUI";
constexpr const char *kOpenKey = "MixerWindow";

/* The meter's scale and its "good" zone. YouTube plays everything at about
   -14 LUFS, so speech and songs between -20 and -10 come out even. */
constexpr float kFloor = -48.0f;
constexpr float kQuiet = -20.0f;
constexpr float kLoud = -10.0f;

/* The marker that says a filter is one Broadcast sound added. */
constexpr const char *kMarker = "church_broadcast";

QMainWindow *mainWindow()
{
	return static_cast<QMainWindow *>(obs_frontend_get_main_window());
}

config_t *config()
{
	return obs_frontend_get_user_config();
}

QString number(float value)
{
	return QString::number(double(value), 'f', 0).replace('-', QChar(0x2212));
}

} // namespace

LoudnessMeter::LoudnessMeter(QWidget *parent) : QWidget(parent)
{
	setMinimumHeight(14);
	setMaximumHeight(14);
	setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void LoudnessMeter::setLevels(float shortTerm, float momentary)
{
	if (shortTerm == shortTerm_ && momentary == momentary_)
		return;
	shortTerm_ = shortTerm;
	momentary_ = momentary;
	update();
}

void LoudnessMeter::paintEvent(QPaintEvent *)
{
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	const QRectF bar = QRectF(rect());
	const qreal radius = bar.height() / 2;
	auto x = [&](float lufs) {
		const float clamped = std::clamp(lufs, kFloor, 0.0f);
		return bar.left() + qreal((clamped - kFloor) / -kFloor) * bar.width();
	};

	QPainterPath shape;
	shape.addRoundedRect(bar, radius, radius);
	painter.setClipPath(shape);
	painter.fillRect(bar, kMeterOff);
	/* The good zone, as the meters draw green: dark behind, bright in front. */
	painter.fillRect(QRectF(QPointF(x(kQuiet), bar.top()), QPointF(x(kLoud), bar.bottom())), kGoodDim);
	if (shortTerm_ > kFloor) {
		const QColor fill = shortTerm_ < kQuiet ? kYellow : shortTerm_ > kLoud ? kLive : kGood;
		painter.fillRect(QRectF(bar.topLeft(), QPointF(x(shortTerm_), bar.bottom())), fill);
	}
	if (momentary_ > kFloor) {
		painter.setPen(QPen(kText, 2));
		painter.drawLine(QPointF(x(momentary_), bar.top()), QPointF(x(momentary_), bar.bottom()));
	}
}

LoudnessStrip::LoudnessStrip(QWidget *parent) : QWidget(parent)
{
	auto *head = new QLabel(text("Mixer.GoingOut"), this);
	head->setProperty("role", "head");
	status_ = new QLabel(this);
	status_->setProperty("role", "mini");
	meter_ = new LoudnessMeter(this);
	meter_->setAccessibleName(text("Mixer.GoingOut"));
	numbers_ = new QLabel(this);
	numbers_->setProperty("role", "detail");

	auto *broadcast = new QPushButton(text("Mixer.Broadcast"), this);
	broadcast->setProperty("role", "bar");
	broadcast->setFocusPolicy(Qt::TabFocus);
	broadcast->setCursor(Qt::PointingHandCursor);
	broadcast->setToolTip(text("Mixer.BroadcastTip"));
	connect(broadcast, &QPushButton::clicked, this, [this]() { showBroadcastSound(window()); });

	auto *top = new QHBoxLayout();
	top->setSpacing(8);
	top->addWidget(head);
	top->addStretch(1);
	top->addWidget(status_);
	auto *bottom = new QHBoxLayout();
	bottom->setSpacing(8);
	bottom->addWidget(numbers_, 1);
	bottom->addWidget(broadcast);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(14, 10, 14, 10);
	layout->setSpacing(8);
	layout->addLayout(top);
	layout->addWidget(meter_);
	layout->addLayout(bottom);

	connect(&timer_, &QTimer::timeout, this, &LoudnessStrip::tick);
	/* Nobody sees the meter while OBS is minimised. */
	connect(Hub::instance(), &Hub::minimizedChanged, this, [this](bool minimized) {
		if (minimized)
			timer_.stop();
		else if (isVisible())
			timer_.start(100);
	});
	tick();
}

void LoudnessStrip::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	if (!Hub::instance()->minimized())
		timer_.start(100);
	tick();
}

void LoudnessStrip::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	timer_.stop();
}

void LoudnessStrip::tick()
{
	const AudioWatch::Reading sound = AudioWatch::instance().read();
	if (sound.clips != clips_) {
		clips_ = sound.clips;
		sinceClip_.start();
	}
	const bool clipping = sinceClip_.isValid() && sinceClip_.elapsed() < 3000;
	const bool measured = sound.blocks >= 30;

	QString word;
	QString kind;
	if (!measured) {
		word = text("Mixer.Measuring");
	} else if (sound.shortTerm < AudioWatch::kSilent) {
		word = text("Mixer.NoSound");
		kind = QStringLiteral("warn");
	} else if (clipping) {
		word = text("Mixer.Clipping");
		kind = QStringLiteral("bad");
	} else if (sound.shortTerm > kLoud) {
		word = text("Mixer.Loud");
		kind = QStringLiteral("bad");
	} else if (sound.shortTerm < kQuiet) {
		word = text("Mixer.Quiet");
		kind = QStringLiteral("warn");
	} else {
		word = text("Mixer.Good");
		kind = QStringLiteral("good");
	}
	if (status_->text() != word)
		status_->setText(word);
	setStyleProp(status_, "kind", kind);

	meter_->setLevels(measured ? sound.shortTerm : -120.0f, measured ? sound.momentary : -120.0f);
	const QString numbers =
		measured ? text("Mixer.Numbers").arg(number(std::max(sound.shortTerm, -99.0f)), number(std::max(sound.peakDb, -99.0f)))
			 : text("Mixer.Aim");
	if (numbers_->text() != numbers)
		numbers_->setText(numbers);
	meter_->setAccessibleDescription(word + ". " + numbers);
}

MixerWindow *MixerWindow::instance()
{
	static QPointer<MixerWindow> window;
	if (!window)
		window = new MixerWindow(mainWindow());
	return window;
}

MixerWindow::MixerWindow(QWidget *parent) : QWidget(parent)
{
	setObjectName("churchMixerWindow");
	setAttribute(Qt::WA_StyledBackground, true);
	setStyleSheet(themed(QStringLiteral("#churchMixerWindow { background: @window; }")));
	setWindowTitle(text("Mixer.Title"));

	auto *holder = new QWidget(this);
	QWidget *root = makePanel(holder);
	auto *rootLayout = new QVBoxLayout(root);
	rootLayout->setContentsMargins(0, 0, 0, 0);
	rootLayout->addWidget(new LoudnessStrip(root));

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(8);
	layout->addWidget(holder);
	layout->addWidget(new MixerStrips(this), 1);

	connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
		if (event != OBS_FRONTEND_EVENT_EXIT)
			return;
		quitting_ = true;
	});
}

void MixerWindow::remember()
{
	if (quitting_)
		return;
	config_set_string(config(), kSection, kOpenKey, isVisible() ? "open" : "closed");
	config_save_safe(config(), "tmp", nullptr);
}

void MixerWindow::setOpen(bool open)
{
	/* Wide enough for six strips. */
	if (open && adopted_)
		showPanel(kMixerDockId, true, QSize(660, 560));
	else if (!open)
		showPanel(kMixerDockId, false, {});
	remember();
}

void MixerWindow::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	emit openChanged(true);
}

void MixerWindow::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	emit openChanged(false);
	if (adopted_)
		QTimer::singleShot(0, this, [this]() { remember(); });
}

void MixerWindow::adopt(bool on)
{
	QDockWidget *dock = mainWindow()->findChild<QDockWidget *>(QStringLiteral("mixerDock"));
	if (!dock)
		return;
	if (on) {
		adopted_ = true;
		if (dock_ != dock) {
			dock_ = dock;
			/* Docks → Mixer opens the window; the empty dock stays hidden,
			   also when OBS's Reset UI shows it again. */
			connect(dock->toggleViewAction(), &QAction::triggered, this, [this](bool) {
				if (!adopted_)
					return;
				QTimer::singleShot(0, this, [this]() {
					if (dock_)
						dock_->setVisible(false);
					setOpen(true);
				});
			});
			connect(dock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
				if (adopted_ && visible)
					QTimer::singleShot(0, this, [this]() {
						if (adopted_ && dock_)
							dock_->setVisible(false);
					});
			});
		}
		dock->setVisible(false);
		const char *open = config_get_string(config(), kSection, kOpenKey);
		if (open && strcmp(open, "open") == 0 && !isVisible())
			setOpen(true);
		return;
	}

	if (!adopted_)
		return;
	const bool wasOpen = isVisible();
	adopted_ = false;
	showPanel(kMixerDockId, false, {});
	/* Remember it as it was, for when the layout comes back. */
	config_set_string(config(), kSection, kOpenKey, wasOpen ? "open" : "closed");
	dock->setVisible(true);
}

namespace {

bool isBroadcastFilter(obs_source_t *filter)
{
	obs_data_t *settings = obs_source_get_settings(filter);
	const bool ours = obs_data_get_bool(settings, kMarker);
	obs_data_release(settings);
	return ours;
}

std::vector<obs_source_t *> broadcastFilters(obs_source_t *source)
{
	std::vector<obs_source_t *> found;
	obs_source_enum_filters(
		source,
		[](obs_source_t *, obs_source_t *filter, void *param) {
			if (isBroadcastFilter(filter))
				static_cast<std::vector<obs_source_t *> *>(param)->push_back(obs_source_get_ref(filter));
		},
		&found);
	return found;
}

void releaseAll(std::vector<obs_source_t *> &sources)
{
	for (obs_source_t *source : sources)
		obs_source_release(source);
	sources.clear();
}

/* A filter name the source doesn't use yet. */
QString freeName(obs_source_t *source, const QString &base)
{
	QString name = base;
	for (int n = 2; n < 100; ++n) {
		obs_source_t *existing = obs_source_get_filter_by_name(source, name.toUtf8().constData());
		if (!existing)
			return name;
		obs_source_release(existing);
		name = QStringLiteral("%1 %2").arg(base).arg(n);
	}
	return name;
}

void addFilter(obs_source_t *source, const char *id, const char *nameKey, obs_data_t *settings)
{
	obs_data_set_bool(settings, kMarker, true);
	const QString name = freeName(source, text(nameKey));
	obs_source_t *filter = obs_source_create(id, name.toUtf8().constData(), settings, nullptr);
	if (filter) {
		obs_source_filter_add(source, filter);
		obs_source_release(filter);
	}
	obs_data_release(settings);
}

void addBroadcast(obs_source_t *source)
{
	/* RNNoise: steady fan and air-conditioning hiss out, voices kept. */
	obs_data_t *noise = obs_data_create();
	obs_data_set_string(noise, "method", "rnnoise");
	addFilter(source, "noise_suppress_filter", "Broadcast.Noise", noise);

	/* Evens out a preacher who steps back from the mic, then lifts it all a
	   little so speech sits near YouTube's level. */
	obs_data_t *compressor = obs_data_create();
	obs_data_set_double(compressor, "ratio", 3.0);
	obs_data_set_double(compressor, "threshold", -24.0);
	obs_data_set_int(compressor, "attack_time", 6);
	obs_data_set_int(compressor, "release_time", 60);
	obs_data_set_double(compressor, "output_gain", 4.0);
	addFilter(source, "compressor_filter", "Broadcast.Compressor", compressor);

	/* Last, so nothing goes past it: no clipping on a shout or a cymbal. */
	obs_data_t *limiter = obs_data_create();
	obs_data_set_double(limiter, "threshold", -1.5);
	obs_data_set_int(limiter, "release_time", 60);
	addFilter(source, "limiter_filter", "Broadcast.Limiter", limiter);
}

/* Filters still named the way Broadcast sound named them ("Broadcast:
   compressor", maybe with " 2" added to be unique) get the Mic clean-up
   name, once. Ours are found by their marker; a name someone typed is kept. */
void renameOldFilters()
{
	static const QRegularExpression old(QStringLiteral("^Broadcast: (noise suppression|compressor|limiter)( \\d+)?$"));
	std::vector<obs_source_t *> sources;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			if (obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO)
				static_cast<std::vector<obs_source_t *> *>(param)->push_back(obs_source_get_ref(source));
			return true;
		},
		&sources);
	for (obs_source_t *source : sources) {
		std::vector<obs_source_t *> filters = broadcastFilters(source);
		for (obs_source_t *filter : filters) {
			const QRegularExpressionMatch m = old.match(QString::fromUtf8(obs_source_get_name(filter)));
			if (!m.hasMatch())
				continue;
			const QString kind = m.captured(1);
			const char *key = kind == QLatin1String("noise suppression") ? "Broadcast.Noise"
					  : kind == QLatin1String("compressor")      ? "Broadcast.Compressor"
										     : "Broadcast.Limiter";
			const QString fresh = freeName(source, text(key));
			blog(LOG_INFO, "[church-control] renamed filter '%s' on '%s' to '%s'", obs_source_get_name(filter),
			     obs_source_get_name(source), fresh.toUtf8().constData());
			obs_source_set_name(filter, fresh.toUtf8().constData());
		}
		releaseAll(filters);
	}
	releaseAll(sources);
}

struct AudioSource {
	QString name;
	bool mic;
};

std::vector<AudioSource> audioSources()
{
	std::vector<AudioSource> list;
	obs_enum_sources(
		[](void *param, obs_source_t *source) {
			if (!(obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO))
				return true;
			const char *id = obs_source_get_unversioned_id(source);
			const bool mic = id && (strcmp(id, "wasapi_input_capture") == 0 ||
						strcmp(id, "coreaudio_input_capture") == 0 ||
						strcmp(id, "pulse_input_capture") == 0);
			static_cast<std::vector<AudioSource> *>(param)->push_back(
				{QString::fromUtf8(obs_source_get_name(source)), mic});
			return true;
		},
		&list);
	/* Mics first: that is where broadcast sound belongs. */
	std::stable_sort(list.begin(), list.end(), [](const AudioSource &a, const AudioSource &b) {
		if (a.mic != b.mic)
			return a.mic;
		return a.name.localeAwareCompare(b.name) < 0;
	});
	return list;
}

} // namespace

void showBroadcastSound(QWidget *parent)
{
	/* It adds and removes filters: setup. */
	if (refuseIfLocked())
		return;
	QDialog dialog(parent);
	dialog.setWindowTitle(text("Broadcast.Title"));
	dialog.setMinimumWidth(460);

	auto *intro = new QLabel(text("Broadcast.Intro"), &dialog);
	intro->setWordWrap(true);
	auto *pick = new QComboBox(&dialog);
	pick->setAccessibleName(text("Broadcast.Pick"));
	for (const AudioSource &source : audioSources())
		pick->addItem(source.name);
	auto *state = new QLabel(&dialog);
	state->setWordWrap(true);

	auto *add = new QPushButton(text("Broadcast.Add"), &dialog);
	auto *remove = new QPushButton(text("Broadcast.Remove"), &dialog);
	auto *filters = new QPushButton(text("Broadcast.Filters"), &dialog);
	auto *close = new QPushButton(text("Broadcast.Close"), &dialog);
	add->setDefault(true);

	auto withSource = [pick](auto &&action) {
		const QByteArray name = pick->currentText().toUtf8();
		if (name.isEmpty())
			return;
		if (obs_source_t *source = obs_get_source_by_name(name.constData())) {
			action(source);
			obs_source_release(source);
		}
	};
	auto refresh = [=]() {
		bool has = false;
		bool any = pick->count() > 0;
		withSource([&](obs_source_t *source) {
			std::vector<obs_source_t *> ours = broadcastFilters(source);
			has = !ours.empty();
			releaseAll(ours);
		});
		state->setText(!any  ? text("Broadcast.None")
			       : has ? text("Broadcast.On").arg(pick->currentText())
				     : text("Broadcast.Off").arg(pick->currentText()));
		add->setEnabled(any && !has);
		remove->setEnabled(has);
		filters->setEnabled(any);
	};

	QObject::connect(pick, &QComboBox::currentIndexChanged, &dialog, refresh);
	QObject::connect(add, &QPushButton::clicked, &dialog, [=]() {
		withSource([](obs_source_t *source) {
			std::vector<obs_source_t *> ours = broadcastFilters(source);
			if (ours.empty())
				addBroadcast(source);
			releaseAll(ours);
		});
		obs_frontend_save();
		refresh();
	});
	QObject::connect(remove, &QPushButton::clicked, &dialog, [=]() {
		withSource([](obs_source_t *source) {
			std::vector<obs_source_t *> ours = broadcastFilters(source);
			for (obs_source_t *filter : ours)
				obs_source_filter_remove(source, filter);
			releaseAll(ours);
		});
		obs_frontend_save();
		refresh();
	});
	QObject::connect(filters, &QPushButton::clicked, &dialog,
			 [=]() { withSource([](obs_source_t *source) { obs_frontend_open_source_filters(source); }); });
	QObject::connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);

	auto *buttons = new QHBoxLayout();
	buttons->addWidget(add);
	buttons->addWidget(remove);
	buttons->addWidget(filters);
	buttons->addStretch(1);
	buttons->addWidget(close);

	auto *layout = new QVBoxLayout(&dialog);
	layout->setSpacing(12);
	layout->addWidget(intro);
	layout->addWidget(pick);
	layout->addWidget(state);
	layout->addLayout(buttons);

	refresh();
	dialog.exec();
}

void initMixerWindow()
{
	addPanelDock(kMixerDockId, "Mixer.Title", MixerWindow::instance());
	QObject::connect(Hub::instance(), &Hub::frontendEvent, Hub::instance(), [](int event) {
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING || event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED)
			renameOldFilters();
	});
}

} // namespace church
