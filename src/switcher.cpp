/*
Church Control: the transition row under the screens in Studio Mode. One
slim blue Transition button (a yellow line runs along its foot while the
transition plays) and a line naming the transition and its duration;
clicking that line picks another.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "switcher.hpp"

#include "church-style.hpp"
#include "hub.hpp"

#include <QActionGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>

namespace {

constexpr int kPresetsMs[] = {150, 300, 500, 1000, 2000};
/* Room kept on the button's right for the T key (matches its padding). */
constexpr int kKeyRoom = 28;

QString currentName()
{
	obs_source_t *current = obs_frontend_get_current_transition();
	const QString name = current ? QString::fromUtf8(obs_source_get_name(current)) : QString();
	obs_source_release(current);
	return name;
}

bool currentIsFixed()
{
	obs_source_t *current = obs_frontend_get_current_transition();
	const bool fixed = current && obs_transition_fixed(current);
	obs_source_release(current);
	return fixed;
}

QString durationLabel(int ms)
{
	return ms < 1000 || ms % 1000 ? QStringLiteral("%1 ms").arg(ms) : QStringLiteral("%1 s").arg(ms / 1000);
}

} // namespace

TakeButton::TakeButton(QWidget *parent) : QPushButton(parent)
{
	animation_.setStartValue(0.0);
	animation_.setEndValue(1.0);
	connect(&animation_, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
		progress_ = value.toReal();
		update();
	});
	connect(&animation_, &QVariantAnimation::finished, this, [this]() {
		progress_ = 0.0;
		update();
	});
}

void TakeButton::playProgress(int durationMs)
{
	animation_.stop();
	if (durationMs <= 0)
		return;
	animation_.setDuration(durationMs);
	animation_.start();
}

void TakeButton::paintEvent(QPaintEvent *event)
{
	QPushButton::paintEvent(event);

	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);

	/* The "T" key cap after the label, as in the design */
	const QFontMetrics metrics(font());
	const qreal start = (width() - kKeyRoom - metrics.horizontalAdvance(text())) / 2.0;
	const qreal labelEnd = start + metrics.horizontalAdvance(text());
	const QRectF key(labelEnd + 8, (height() - 20) / 2.0, 20, 20);
	p.setPen(Qt::NoPen);
	QColor cap = church::kInk;
	cap.setAlpha(40);
	p.setBrush(cap);
	p.drawRoundedRect(key, church::kTagRadius, church::kTagRadius);
	QFont keyFont = font();
	keyFont.setPixelSize(church::kTextMeta);
	keyFont.setWeight(QFont::DemiBold);
	p.setFont(keyFont);
	p.setPen(isEnabled() ? church::kInk : church::kDisabled);
	p.drawText(key, Qt::AlignCenter, QStringLiteral("T"));

	/* Progress: a yellow line along the foot while the transition plays */
	if (progress_ > 0.0) {
		QPainterPath clip;
		/* The button's own corners, so the line ends where the button does. */
		clip.addRoundedRect(QRectF(rect()), church::kControlRadius, church::kControlRadius);
		p.setClipPath(clip);
		p.fillRect(QRectF(0, height() - 3, width() * progress_, 3), church::kYellow);
	}
}

Switcher::Switcher(QWidget *parent) : QWidget(parent)
{
	setObjectName(kObjectName);
	setStyleSheet(QStringLiteral("#%1 { background: transparent; border: none; }").arg(kObjectName));

	/* Not a panel: a slim row under the screens, so the body carries the
	   styles but no box. */
	auto *body = new QWidget(this);
	body->setObjectName("churchSwitcherBody");
	body->setAttribute(Qt::WA_StyledBackground, true);
	body->setStyleSheet(church::styleSheet() + church::themed(QStringLiteral(
							   "#churchSwitcherBody { background: transparent; }"
							   "#churchSwitcherBody QWidget { font-family: @font; }")));

	take_ = new TakeButton(body);
	/* Padding on the right (in the style) moves the label left so the
	   painted T key fits after it. */
	take_->setText(church::text("Switch.Transition"));
	take_->setProperty("role", "take");
	take_->setCursor(Qt::PointingHandCursor);
	/* Tab only, so the focus ring is for keyboard use, not left by a click. */
	take_->setFocusPolicy(Qt::TabFocus);
	take_->setAccessibleName(church::text("Switch.TakeNamed"));
	connect(take_, &QPushButton::clicked, this, &Switcher::take);

	info_ = new church::MenuButton(body);
	info_->setProperty("role", "info");
	info_->setCursor(Qt::PointingHandCursor);
	info_->setFocusPolicy(Qt::TabFocus);
	info_->setToolTip(church::text("Switch.Change"));
	connect(info_, &QPushButton::clicked, this, &Switcher::showMenu);

	take_->setFixedSize(kButtonWidth, 32);

	/* Centred under the screens: the button, then what it will do. */
	auto *layout = new QHBoxLayout(body);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(10);
	layout->addStretch(1);
	layout->addWidget(take_);
	layout->addWidget(info_);
	layout->addStretch(1);

	auto *outer = new QHBoxLayout(this);
	outer->setContentsMargins(0, 4, 0, 4);
	outer->addWidget(body);
	setFixedHeight(40);

	connect(Hub::instance(), &Hub::frontendEvent, this, &Switcher::onFrontendEvent);
	updateInfo();
}

void Switcher::take()
{
	if (!obs_frontend_preview_program_mode_active())
		return;
	obs_frontend_preview_program_trigger_transition();
}

void Switcher::onFrontendEvent(int event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_TRANSITION_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_CHANGED:
	case OBS_FRONTEND_EVENT_TRANSITION_DURATION_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		updateInfo();
		return;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		/* Program just changed: a transition started (or a cut). */
		take_->playProgress(currentIsFixed() ? 0 : obs_frontend_get_transition_duration());
		return;
	default:
		return;
	}
}

void Switcher::updateInfo()
{
	const QString name = currentName();
	const QString text = currentIsFixed()
				     ? name
				     : QStringLiteral("%1, %2").arg(name, durationLabel(obs_frontend_get_transition_duration()));
	info_->setText(text);
	info_->setAccessibleName(church::text("Switch.InfoNamed").arg(text));
}

void Switcher::showMenu()
{
	/* Transition type and duration, one click away from the button. */
	QMenu menu(this);

	obs_source_t *current = obs_frontend_get_current_transition();
	const QString currentUuid = current ? QString::fromUtf8(obs_source_get_uuid(current)) : QString();
	obs_source_release(current);

	auto *types = new QActionGroup(&menu);
	obs_frontend_source_list list = {};
	obs_frontend_get_transitions(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *transition = list.sources.array[i];
		const QString uuid = QString::fromUtf8(obs_source_get_uuid(transition));
		QAction *action = menu.addAction(QString::fromUtf8(obs_source_get_name(transition)));
		action->setCheckable(true);
		action->setChecked(uuid == currentUuid);
		types->addAction(action);
		connect(action, &QAction::triggered, this, [uuid]() {
			obs_source_t *picked = obs_get_source_by_uuid(uuid.toUtf8().constData());
			if (!picked)
				return;
			obs_frontend_set_current_transition(picked);
			obs_source_release(picked);
		});
	}
	obs_frontend_source_list_free(&list);

	menu.addSeparator();
	QMenu *durations = menu.addMenu(church::text("Switch.Duration"));
	durations->setEnabled(!currentIsFixed());
	auto *lengths = new QActionGroup(durations);
	const int now = obs_frontend_get_transition_duration();
	for (int ms : kPresetsMs) {
		QAction *action = durations->addAction(durationLabel(ms));
		action->setCheckable(true);
		action->setChecked(ms == now);
		lengths->addAction(action);
		connect(action, &QAction::triggered, this, [ms]() { obs_frontend_set_transition_duration(ms); });
	}

	menu.exec(church::menuPos(info_));
}
