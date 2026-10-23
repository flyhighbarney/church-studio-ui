/*
Church Control: is the stream all right? A health light for the top bar
and a check before going live.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "health.hpp"

#include "audio-watch.hpp"
#include "church-style.hpp"
#include "hub.hpp"

#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>
#include <media-io/video-io.h>
#include <util/config-file.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace church {
namespace {

/* Silence this long while live is an alarm, not a pause in the sermon. */
constexpr qint64 kSilentAlarmMs = 15000;
/* The window the rates are measured over. */
constexpr qint64 kWindowMs = 10000;

QString pct(double value)
{
	return QString::number(value, 'f', value < 10.0 ? 1 : 0);
}

QString lufs(float value)
{
	/* A real minus sign, as on the meters. */
	return QString::number(double(value), 'f', 0).replace('-', QChar(0x2212));
}

/* Sources that may rightly show nothing yet: a video waiting to be played. */
bool mayBeEmpty(const char *id)
{
	return id && (strcmp(id, "ffmpeg_source") == 0 || strcmp(id, "vlc_source") == 0 ||
		      strcmp(id, "slideshow") == 0 || strcmp(id, "image_source") == 0);
}

void findDark(obs_scene_t *scene, QStringList &names, int depth);

struct DarkSearch {
	QStringList *names;
	int depth;
};

bool checkItem(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
	auto *search = static_cast<DarkSearch *>(param);
	if (!obs_sceneitem_visible(item))
		return true;
	obs_source_t *source = obs_sceneitem_get_source(item);
	if (obs_sceneitem_is_group(item)) {
		findDark(obs_sceneitem_group_get_scene(item), *search->names, search->depth + 1);
	} else if (obs_scene_t *inner = obs_scene_from_source(source)) {
		findDark(inner, *search->names, search->depth + 1);
	} else {
		const uint32_t flags = obs_source_get_output_flags(source);
		const bool camera = (flags & OBS_SOURCE_ASYNC_VIDEO) == OBS_SOURCE_ASYNC_VIDEO;
		if (camera && !mayBeEmpty(obs_source_get_unversioned_id(source)) && obs_source_get_width(source) == 0) {
			const QString name = QString::fromUtf8(obs_source_get_name(source));
			if (!search->names->contains(name))
				search->names->append(name);
		}
	}
	return true;
}

/* Cameras, capture cards and NDI feeds in what goes out that have no
   picture (OBS has had no frame from them). */
void findDark(obs_scene_t *scene, QStringList &names, int depth)
{
	if (!scene || depth > 8)
		return;
	DarkSearch search{&names, depth};
	obs_scene_enum_items(scene, checkItem, &search);
}

bool profileBool(const char *section, const char *key)
{
	config_t *profile = obs_frontend_get_profile_config();
	return profile && config_get_bool(profile, section, key);
}

} // namespace

Health *Health::instance()
{
	static Health *health = new Health();
	return health;
}

Health::Health()
{
	clock_.start();
	connect(Hub::instance(), &Hub::frontendEvent, this, &Health::onFrontendEvent);
	connect(&timer_, &QTimer::timeout, this, &Health::tick);
}

void Health::onFrontendEvent(int event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		ready_ = true;
		AudioWatch::instance().start();
		break;
	case OBS_FRONTEND_EVENT_PROFILE_CHANGED:
	case OBS_FRONTEND_EVENT_STREAMING_STARTING:
		/* The stream's audio track may have changed in Settings. */
		if (ready_)
			AudioWatch::instance().start();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		streamClean_ = true;
		[[fallthrough]];
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
		samples_.clear();
		clips_.clear();
		silentSince_.invalidate();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		ready_ = false;
		timer_.stop();
		AudioWatch::instance().stop();
		return;
	default:
		break;
	}
	if (!ready_)
		return;
	const bool busy = obs_frontend_streaming_active() || obs_frontend_recording_active();
	if (busy && !timer_.isActive()) {
		timer_.start(1000);
		tick();
	} else if (!busy && timer_.isActive()) {
		timer_.stop();
		samples_.clear();
		set(Level::Off, QString(), {});
	}
}

void Health::tick()
{
	const bool streaming = obs_frontend_streaming_active();
	const bool recording = obs_frontend_recording_active();
	if (!streaming && !recording) {
		set(Level::Off, QString(), {});
		return;
	}
	const qint64 now = clock_.elapsed();

	/* Counters. */
	Sample sample{now, 0, 0, 0, 0, 0, 0, 0};
	bool reconnecting = false;
	float congestion = 0.0f;
	if (streaming) {
		if (obs_output_t *output = obs_frontend_get_streaming_output()) {
			sample.frames = obs_output_get_total_frames(output);
			sample.dropped = obs_output_get_frames_dropped(output);
			sample.bytes = obs_output_get_total_bytes(output);
			reconnecting = obs_output_reconnecting(output);
			congestion = obs_output_get_congestion(output);
			obs_output_release(output);
		}
	}
	if (video_t *video = obs_get_video()) {
		sample.skipped = video_output_get_skipped_frames(video);
		sample.encoded = video_output_get_total_frames(video);
	}
	sample.lagged = obs_get_lagged_frames();
	sample.rendered = obs_get_total_frames();

	/* A reconnect starts the output's counters again. */
	if (!samples_.empty() &&
	    (sample.frames < samples_.back().frames || sample.dropped < samples_.back().dropped ||
	     sample.bytes < samples_.back().bytes))
		samples_.clear();
	samples_.push_back(sample);
	while (samples_.size() > 1 && now - samples_.front().at > kWindowMs)
		samples_.pop_front();
	const Sample &old = samples_.front();
	const qint64 span = now - old.at;

	const int frames = sample.frames - old.frames;
	const double dropped = frames > 0 ? 100.0 * (sample.dropped - old.dropped) / frames : 0.0;
	const qint64 kbps = span > 0 ? qint64((sample.bytes - old.bytes) * 8 / uint64_t(span)) : 0;
	const uint32_t rendered = sample.rendered - old.rendered;
	const uint32_t encoded = sample.encoded - old.encoded;
	const double late = std::max(rendered ? 100.0 * (sample.lagged - old.lagged) / rendered : 0.0,
				     encoded ? 100.0 * (sample.skipped - old.skipped) / encoded : 0.0);

	/* Sound. */
	const AudioWatch::Reading sound = AudioWatch::instance().read();
	const bool measured = sound.blocks >= 30;
	const bool silent = measured && sound.shortTerm < AudioWatch::kSilent;
	if (silent && !silentSince_.isValid())
		silentSince_.start();
	else if (!silent)
		silentSince_.invalidate();
	const qint64 silentMs = silentSince_.isValid() ? silentSince_.elapsed() : 0;
	clips_.emplace_back(now, sound.clips);
	while (clips_.size() > 1 && now - clips_.front().first > kWindowMs)
		clips_.pop_front();
	const uint32_t clipped = clips_.back().second - clips_.front().second;

	QStringList details;
	if (!streaming)
		details << text("Health.InternetIdle");
	else if (reconnecting)
		details << text("Health.InternetReconnect");
	else
		details << text("Health.Internet").arg(QLocale().toString(kbps), pct(dropped));
	details << (late >= 5.0 ? text("Health.ComputerLate").arg(pct(late)) : text("Health.Computer"));
	if (!measured)
		details << text("Health.SoundWaiting");
	else if (silentMs >= kSilentAlarmMs)
		details << text("Health.SoundSilent").arg(silentMs / 1000);
	else if (clipped >= 3)
		details << text("Health.SoundClipping");
	else
		details << text("Health.Sound").arg(lufs(sound.shortTerm));

	if (streaming && (sample.dropped > 0 || reconnecting))
		streamClean_ = false;

	if (reconnecting)
		set(Level::Bad, text("Health.Reconnecting"), details);
	else if (silentMs >= kSilentAlarmMs)
		set(Level::Bad, text("Health.NoSound"), details);
	else if (streaming && dropped >= 10.0)
		set(Level::Bad, text("Health.SlowInternet"), details);
	else if (streaming && (dropped >= 1.0 || congestion >= 0.5f))
		set(Level::Warn, text("Health.WeakInternet"), details);
	else if (late >= 5.0)
		set(Level::Warn, text("Health.Overloaded"), details);
	else if (clipped >= 3)
		set(Level::Warn, text("Health.Loud"), details);
	else
		set(Level::Good, streaming ? text("Health.Good") : text("Health.RecordingGood"), details);
}

void Health::set(Level level, const QString &headline, const QStringList &details)
{
	if (level == level_ && headline == headline_ && details == details_)
		return;
	const bool worse = level > level_ && level >= Level::Warn;
	if (level >= Level::Warn && obs_frontend_streaming_active())
		streamClean_ = false;
	level_ = level;
	headline_ = headline;
	details_ = details;
	if (worse)
		blog(LOG_WARNING, "[church-control] stream health: %s", headline.toUtf8().constData());
	emit changed();
}

HealthLight::HealthLight(QWidget *parent) : QPushButton(parent)
{
	setProperty("role", "health");
	setFocusPolicy(Qt::TabFocus);
	setCursor(Qt::PointingHandCursor);
	setIconSize(QSize(10, 10));
	setVisible(false);
	connect(Health::instance(), &Health::changed, this, &HealthLight::refresh);
	connect(this, &QPushButton::clicked, this, &HealthLight::showDetails);
}

void HealthLight::refresh()
{
	const Health *health = Health::instance();
	const Health::Level level = health->level();
	setVisible(level != Health::Level::Off);
	if (level == Health::Level::Off)
		return;
	const char *name = level == Health::Level::Good ? "good" : level == Health::Level::Warn ? "warn" : "bad";
	if (property("level").toString() != QLatin1String(name)) {
		setStyleProp(this, "level", QString::fromLatin1(name));
		const QColor dot = level == Health::Level::Good   ? kGood
				   : level == Health::Level::Warn ? kInk
								  : kLive;
		setIcon(church::icon("rec", dot, 10));
	}
	setText(health->headline());
	const QString all = health->details().join('\n');
	setToolTip(all);
	setAccessibleName(church::text("Health.Title") + ": " + health->headline());
	setAccessibleDescription(all);
}

void HealthLight::showDetails()
{
	auto *popup = new QWidget(this, Qt::Popup);
	popup->setAttribute(Qt::WA_DeleteOnClose);
	QWidget *root = makePanel(popup);
	auto *layout = new QVBoxLayout(root);
	layout->setContentsMargins(14, 12, 14, 12);
	layout->setSpacing(6);
	auto *head = new QLabel(church::text("Health.Title"), root);
	head->setProperty("role", "head");
	layout->addWidget(head);
	for (const QString &line : Health::instance()->details()) {
		auto *label = new QLabel(line, root);
		label->setProperty("role", "detail");
		label->setWordWrap(true);
		layout->addWidget(label);
	}
	popup->setFixedWidth(340);
	popup->adjustSize();
	popup->move(church::menuPos(this));
	popup->show();
}

QStringList preflightProblems()
{
	QStringList problems;

	const AudioWatch::Reading sound = AudioWatch::instance().read();
	if (sound.blocks >= 30 && sound.shortTerm < AudioWatch::kSilent)
		problems << text("Check.NoSound");

	QStringList dark;
	if (obs_source_t *program = obs_frontend_get_current_scene()) {
		findDark(obs_scene_from_source(program), dark, 0);
		obs_source_release(program);
	}
	for (const QString &name : dark)
		problems << text("Check.NoPicture").arg(name);

	if (obs_service_t *service = obs_frontend_get_streaming_service()) {
		const char *id = obs_service_get_id(service);
		const char *key = obs_service_get_connect_info(service, OBS_SERVICE_CONNECT_INFO_STREAM_KEY);
		if (id && strcmp(id, "rtmp_common") == 0 && (!key || !*key)) {
			/* With a connected YouTube account OBS sets up the broadcast,
			   and its key, when going live. */
			obs_data_t *settings = obs_service_get_settings(service);
			const bool youtube = strstr(obs_data_get_string(settings, "service"), "YouTube") != nullptr;
			obs_data_release(settings);
			if (!youtube)
				problems << text("Check.NoKey");
		}
	}

	if (!profileBool("Output", "Reconnect"))
		problems << text("Check.NoReconnect");
	return problems;
}

bool preflight(QWidget *parent)
{
	const QStringList problems = preflightProblems();
	if (problems.isEmpty())
		return true;

	QString body = text("Check.Intro") + "\n\n";
	for (const QString &problem : problems)
		body += QStringLiteral("•  ") + problem + "\n";
	if (!profileBool("Output", "DynamicBitrate"))
		body += "\n" + text("Check.TipDynamic");

	QMessageBox box(QMessageBox::Warning, text("Check.Title"), body.trimmed(), QMessageBox::NoButton, parent);
	QPushButton *go = box.addButton(text("Check.GoAnyway"), QMessageBox::AcceptRole);
	QPushButton *cancel = box.addButton(text("Check.Cancel"), QMessageBox::RejectRole);
	box.setDefaultButton(cancel);
	box.exec();
	return box.clickedButton() == go;
}

} // namespace church
