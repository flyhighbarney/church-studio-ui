/*
Church Control: Scenes panel as a wall of shots, the way Wirecast shows
them. A live picture of each scene, its name, its 1–9 key, and an outline
for its state: blue in Preview, red for what goes out ("Live": outlined,
filled while streaming).
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "scenes-dock.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "protection.hpp"
#include "switcher.hpp"
#include "thumbnails.hpp"

#include <QColorDialog>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <obs-frontend-api.h>
#include <obs.h>

#include <algorithm>

using church::setStyleProp;
using church::text;

namespace {

constexpr int kSpacing = church::kGapM;
/* Card padding and its 2px border on each side. */
constexpr int kInset = 2 * (church::kGapS + 2);

/* A scene's group colour lives in its private settings, so it is saved
   with the scene collection and travels with it. */
constexpr const char *kColourKey = "churchColour";

struct SceneInfo {
	QString uuid;
	QString name;
	QColor colour; /* invalid: not picked yet */
};

/* Until one is picked, the design gives each scene a colour from its
   palette, in turn. */
QColor defaultColour(int index)
{
	static const QColor palette[] = {church::kYellow, church::kBlue, QColor(0xED, 0xED, 0xED)};
	return palette[index % 3];
}

/* The colours offered for grouping scenes. Live red is left out so a
   group never looks like what goes out. */
struct Preset {
	const char *key;
	QColor colour;
};
const Preset kPresets[] = {
	{"Colour.Yellow", QColor(0xFF, 0xC9, 0x3C)}, {"Colour.Orange", QColor(0xFF, 0x8A, 0x3D)},
	{"Colour.Pink", QColor(0xFF, 0x6F, 0xB5)},   {"Colour.Purple", QColor(0xA7, 0x8B, 0xFA)},
	{"Colour.Blue", QColor(0x4D, 0x9D, 0xFF)},   {"Colour.Teal", QColor(0x2D, 0xD4, 0xBF)},
	{"Colour.Green", QColor(0x30, 0xD1, 0x58)},  {"Colour.White", QColor(0xED, 0xED, 0xED)},
	{"Colour.Grey", QColor(0x8F, 0x8F, 0x8F)},
};

/* The colour's name for screen readers and menus: a preset's name, or its
   hex value for a custom one. */
QString colourName(const QColor &colour)
{
	for (const Preset &preset : kPresets) {
		if (preset.colour == colour)
			return text(preset.key);
	}
	return colour.name(QColor::HexRgb).toUpper();
}

QColor pickedColour(obs_source_t *source)
{
	obs_data_t *data = obs_source_get_private_settings(source);
	const QColor colour(QString::fromUtf8(obs_data_get_string(data, kColourKey)));
	obs_data_release(data);
	return colour;
}

/* A rounded square of the colour, crisp at 100-200% scaling. */
QIcon swatchIcon(const QColor &colour, int size)
{
	QIcon result;
	for (qreal scale : {1.0, 1.5, 2.0}) {
		const int px = int(size * scale);
		QPixmap pixmap(px, px);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(colour);
		painter.drawRoundedRect(QRectF(0, 0, px, px), 3 * scale, 3 * scale);
		painter.end();
		pixmap.setDevicePixelRatio(scale);
		result.addPixmap(pixmap);
	}
	return result;
}

std::vector<SceneInfo> readScenes()
{
	std::vector<SceneInfo> scenes;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; ++i) {
		obs_source_t *source = list.sources.array[i];
		scenes.push_back({QString::fromUtf8(obs_source_get_uuid(source)),
				  QString::fromUtf8(obs_source_get_name(source)), pickedColour(source)});
	}
	obs_frontend_source_list_free(&list);
	return scenes;
}

QString uuidOf(obs_source_t *source)
{
	return source ? QString::fromUtf8(obs_source_get_uuid(source)) : QString();
}

} // namespace

SceneTile::SceneTile(const QString &uuid, int index, const QString &name, const QColor &colour, QWidget *parent)
	: QFrame(parent),
	  uuid_(uuid),
	  thumb_(new QLabel(this)),
	  tag_(new QLabel(thumb_)),
	  swatch_(new QPushButton(this)),
	  bar_(new QFrame(this)),
	  name_(name)
{
	setProperty("role", "tile");
	/* Tab only: the ring is for keyboard use, not left by a click. */
	setFocusPolicy(Qt::TabFocus);
	setCursor(Qt::PointingHandCursor);
	setAccessibleName(name);

	thumb_->setProperty("role", "thumb");
	thumb_->setScaledContents(true);

	/* The group colour as a bar across the top, like a Console strip's. */
	bar_->setFixedHeight(4);

	/* State tag in the picture's corner, as well as the outline, so the state
	   never rests on colour alone. */
	tag_->setProperty("role", "mini");
	tag_->move(4, 4);
	tag_->setVisible(false);

	/* The colour square is a button: click it to pick the scene's group
	   colour. The square stays small; the button around it is easy to hit. */
	swatch_->setProperty("role", "swatch");
	swatch_->setFocusPolicy(Qt::TabFocus);
	swatch_->setCursor(Qt::PointingHandCursor);
	swatch_->setIconSize(QSize(10, 10));
	swatch_->setFixedSize(church::kControlM, church::kControlM);
	connect(swatch_, &QPushButton::clicked, this, [this]() {
		emit colourRequested(uuid_, church::menuPos(swatch_));
	});
	setColour(colour);
	auto *label = new QLabel(name, this);
	label->setProperty("role", "tilename");
	label->setToolTip(name);
	label->setMinimumWidth(10);

	auto *foot = new QHBoxLayout();
	foot->setContentsMargins(0, 0, 4, 0);
	foot->setSpacing(2);
	foot->addWidget(swatch_, 0, Qt::AlignVCenter);
	foot->addWidget(label, 1);
	if (index < 9) {
		auto *key = new QLabel(QString::number(index + 1), this);
		key->setProperty("role", "kbd");
		key->setToolTip(text("Scenes.KeyTip").arg(index + 1));
		foot->addWidget(key, 0, Qt::AlignVCenter);
	}

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(church::kGapS, church::kGapS, church::kGapS, church::kGapS);
	layout->setSpacing(church::kGapS);
	layout->addWidget(bar_);
	layout->addWidget(thumb_);
	layout->addLayout(foot);
	setTileWidth(kMinWidth);
}

void SceneTile::setTileWidth(int width)
{
	setFixedWidth(width);
	const int inner = std::max(1, width - kInset);
	thumb_->setFixedSize(inner, inner * 9 / 16);
}

void SceneTile::setState(bool preview, bool program, bool live, bool studioMode)
{
	/* Runs every second; restyle only when something changed. */
	const int key = (preview ? 1 : 0) | (program ? 2 : 0) | (live ? 4 : 0) | (studioMode ? 8 : 0);
	if (key == stateKey_)
		return;
	stateKey_ = key;

	QString state;
	QString tag;
	if (program) {
		state = live ? "live" : "program";
		tag = text("Scenes.Live");
	} else if (studioMode && preview) {
		state = "preview";
		tag = text("Scenes.Preview");
	}
	setStyleProp(this, "state", state);
	setStyleProp(tag_, "kind", state);
	tag_->setText(tag);
	tag_->adjustSize();
	tag_->setVisible(!tag.isEmpty());
	/* The tag is only drawn; screen readers get the state from here. */
	setAccessibleDescription(tag);
	setToolTip(studioMode ? text("Scenes.TipStudio") : text("Scenes.TipNormal"));
}

void SceneTile::paintEvent(QPaintEvent *event)
{
	QFrame::paintEvent(event);
	/* Inside the state outline, so focus shows on a blue or red card too:
	   white there, blue on a plain card. */
	church::paintFocusRing(this, 3, church::kCardRadius, property("state").toString().isEmpty() ? church::kBlue : church::kText);
}

void SceneTile::contextMenuEvent(QContextMenuEvent *event)
{
	emit menuRequested(uuid_, event->globalPos());
}

void SceneTile::setColour(const QColor &colour)
{
	swatch_->setIcon(swatchIcon(colour, 10));
	bar_->setStyleSheet(QStringLiteral("background: %1; border: none; border-radius: 2px;").arg(colour.name()));
	const QString label = text("Scenes.ColourFor").arg(name_, colourName(colour));
	swatch_->setToolTip(label);
	swatch_->setAccessibleName(label);
}

void SceneTile::setThumbnail(const QImage &image)
{
	thumb_->setPixmap(QPixmap::fromImage(image));
}

void SceneTile::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
		emit picked(uuid_);
	QFrame::mouseReleaseEvent(event);
}

void SceneTile::mouseDoubleClickEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit doubleClicked(uuid_);
	QFrame::mouseDoubleClickEvent(event);
}

void SceneTile::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter || event->key() == Qt::Key_Space) {
		emit picked(uuid_);
		return;
	}
	QFrame::keyPressEvent(event);
}

ScenesDock::ScenesDock(QWidget *parent) : QWidget(parent), thumbnailer_(new Thumbnailer(this))
{
	QWidget *root = church::makePanel(this);

	auto *add = new QPushButton(root);
	add->setProperty("role", "iconbtn");
	add->setProperty("small", true);
	add->setIcon(church::icon("plus", church::kIcon));
	add->setToolTip(text("Scenes.Add"));
	add->setAccessibleName(text("Scenes.Add"));
	add->setCursor(Qt::PointingHandCursor);
	add->setIconSize(QSize(16, 16));
	add->setFixedSize(24, 24);
	connect(add, &QPushButton::clicked, this, &ScenesDock::addScene);
	add->setFocusPolicy(Qt::TabFocus);
	remove_ = new QPushButton(root);
	remove_->setProperty("role", "iconbtn");
	remove_->setProperty("small", true);
	/* The bin, as for every Remove (sources, effects). */
	remove_->setIcon(church::icon("trash", church::kIcon));
	remove_->setToolTip(text("Scenes.Remove"));
	remove_->setAccessibleName(text("Scenes.Remove"));
	remove_->setCursor(Qt::PointingHandCursor);
	remove_->setFocusPolicy(Qt::TabFocus);
	remove_->setIconSize(QSize(16, 16));
	remove_->setFixedSize(24, 24);
	connect(remove_, &QPushButton::clicked, this, [this]() { removeScene(removeTarget()); });

	QWidget *head = church::makeHeading(root, text("Scenes.Title"), {add, remove_});

	grid_ = new QWidget();
	gridLayout_ = new QGridLayout(grid_);
	gridLayout_->setContentsMargins(0, 0, 0, 0);
	gridLayout_->setHorizontalSpacing(kSpacing);
	gridLayout_->setVerticalSpacing(kSpacing);
	gridLayout_->setAlignment(Qt::AlignLeft | Qt::AlignTop);

	auto *scroll = new QScrollArea(root);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setWidget(grid_);
	/* The tiles wrap to the panel's width, Wirecast style. */
	viewport_ = scroll->viewport();
	viewport_->installEventFilter(this);

	auto *layout = new QVBoxLayout(root);
	church::setPanelMargins(layout);
	layout->addWidget(head);
	layout->addWidget(scroll, 1);

	setMinimumWidth(220);

	connect(thumbnailer_, &Thumbnailer::thumbnailReady, this, [this](const QString &uuid, const QImage &image) {
		if (SceneTile *tile = byUuid_.value(uuid))
			tile->setThumbnail(image);
	});

	/* OBS loads plugins before it has created its scene list, so nothing
	   reads OBS state until it says it has finished loading. */
	connect(Hub::instance(), &Hub::frontendEvent, this, &ScenesDock::onFrontendEvent);
	connect(Hub::instance(), &Hub::sourceRenamed, this, &ScenesDock::refresh);
	connect(Hub::instance(), &Hub::minimizedChanged, this, &ScenesDock::updateIdle);
	/* OBS's events and the rename signal say when to refresh; this slow
	   check only catches anything they miss. */
	timer_.setInterval(5000);
	connect(&timer_, &QTimer::timeout, this, &ScenesDock::refresh);
}

bool ScenesDock::idle() const
{
	return !isVisible() || Hub::instance()->minimized();
}

void ScenesDock::updateIdle()
{
	const bool now = idle();
	thumbnailer_->setPaused(now);
	if (!now && dirty_)
		refresh();
}

/* Streaming or recording: thumbnails refresh less, and only what shows. */
void ScenesDock::updateBusy()
{
	thumbnailer_->setBusy(obs_frontend_streaming_active() || obs_frontend_recording_active());
}

void ScenesDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	updateIdle();
}

void ScenesDock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	updateIdle();
}

bool ScenesDock::eventFilter(QObject *watched, QEvent *event)
{
	if (watched == viewport_ && event->type() == QEvent::Resize)
		placeTiles();
	return QWidget::eventFilter(watched, event);
}

void ScenesDock::placeTiles()
{
	if (!viewport_)
		return;
	/* As many columns as fit at the minimum width, then the cards share the
	   leftover space, so the row is always filled edge to edge. */
	const int available = std::max(SceneTile::kMinWidth, viewport_->width());
	const int columns = std::max(1, (available + kSpacing) / (SceneTile::kMinWidth + kSpacing));
	const int width = (available - kSpacing * (columns - 1)) / columns;
	for (SceneTile *tile : tiles_)
		tile->setTileWidth(width);
	if (columns == columns_ && gridLayout_->count() == int(tiles_.size()))
		return;
	columns_ = columns;
	for (SceneTile *tile : tiles_)
		gridLayout_->removeWidget(tile);
	for (size_t i = 0; i < tiles_.size(); ++i)
		gridLayout_->addWidget(tiles_[i], int(i) / columns, int(i) % columns);
}

void ScenesDock::pickUuid(const QString &uuid)
{
	obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!source)
		return;
	if (obs_frontend_preview_program_mode_active())
		obs_frontend_set_current_preview_scene(source);
	else
		obs_frontend_set_current_scene(source);
	obs_source_release(source);
}

void ScenesDock::pick(int index)
{
	const std::vector<SceneInfo> scenes = readScenes();
	if (index >= 0 && index < int(scenes.size()))
		pickUuid(scenes[size_t(index)].uuid);
}

void ScenesDock::onFrontendEvent(int event)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		ready_ = true;
		timer_.start();
		updateBusy();
		updateIdle();
		refresh();
		return;
	}
	if (!ready_)
		return;

	switch (event) {
	case OBS_FRONTEND_EVENT_EXIT:
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		ready_ = false;
		timer_.stop();
		thumbnailer_->stop();
		return;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		/* The old collection's scenes are about to go away. */
		thumbnailer_->setScenes({});
		signature_.clear();
		return;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		updateBusy();
		updateStates();
		return;
	case OBS_FRONTEND_EVENT_RECORDING_STARTED:
	case OBS_FRONTEND_EVENT_RECORDING_STOPPED:
		updateBusy();
		return;
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		refresh();
		return;
	default:
		return;
	}
}

void ScenesDock::refresh()
{
	if (!ready_)
		return;
	if (idle()) {
		dirty_ = true;
		return;
	}
	dirty_ = false;

	const std::vector<SceneInfo> scenes = readScenes();
	QString signature;
	for (const SceneInfo &scene : scenes)
		signature += scene.uuid + QChar(0x1f) + scene.name + QChar(0x1e);

	if (signature != signature_) {
		signature_ = signature;
		for (SceneTile *tile : tiles_) {
			gridLayout_->removeWidget(tile);
			tile->hide();
			tile->deleteLater();
		}
		tiles_.clear();
		byUuid_.clear();

		std::vector<std::string> uuids;
		int index = 0;
		for (const SceneInfo &scene : scenes) {
			auto *tile = new SceneTile(scene.uuid, index, scene.name,
						   scene.colour.isValid() ? scene.colour : defaultColour(index), grid_);
			tiles_.push_back(tile);
			byUuid_.insert(scene.uuid, tile);
			uuids.push_back(scene.uuid.toStdString());
			++index;
			connect(tile, &SceneTile::picked, this, &ScenesDock::pickUuid);
			connect(tile, &SceneTile::menuRequested, this, &ScenesDock::showMenu);
			connect(tile, &SceneTile::colourRequested, this, [this](const QString &uuid, const QPoint &at) {
				QMenu menu(this);
				addColourActions(&menu, uuid);
				menu.exec(at);
			});
			connect(tile, &SceneTile::doubleClicked, this, [](const QString &uuid) {
				/* In Studio Mode a double click sets it up and takes it. */
				if (!obs_frontend_preview_program_mode_active())
					return;
				pickUuid(uuid);
				Switcher::take();
			});
		}
		columns_ = 0;
		placeTiles();
		thumbnailer_->setScenes(uuids);
	}
	updateStates();
}

void ScenesDock::updateStates()
{
	if (idle()) {
		dirty_ = true;
		return;
	}
	const bool studio = obs_frontend_preview_program_mode_active();
	const bool live = obs_frontend_streaming_active();

	obs_source_t *program = obs_frontend_get_current_scene();
	const QString programUuid = uuidOf(program);
	obs_source_release(program);

	QString previewUuid;
	if (studio) {
		obs_source_t *preview = obs_frontend_get_current_preview_scene();
		previewUuid = uuidOf(preview);
		obs_source_release(preview);
	}

	for (SceneTile *tile : tiles_)
		tile->setState(tile->uuid() == previewUuid, tile->uuid() == programUuid, live, studio);

	/* Say which scene − acts on, since that changes with the mode. */
	obs_source_t *target = removeTarget();
	const QString label = target ? text("Scenes.RemoveNamed").arg(QString::fromUtf8(obs_source_get_name(target)))
				     : text("Scenes.Remove");
	obs_source_release(target);
	if (remove_->toolTip() != label) {
		remove_->setToolTip(label);
		remove_->setAccessibleName(label);
	}
}

void ScenesDock::addScene()
{
	if (church::refuseIfLocked())
		return;
	bool ok = false;
	const QString name =
		QInputDialog::getText(this, text("Scenes.Add"), text("Scenes.AddName"), QLineEdit::Normal, QString(), &ok)
			.trimmed();
	if (!ok || name.isEmpty())
		return;

	obs_source_t *existing = obs_get_source_by_name(name.toUtf8().constData());
	if (existing) {
		obs_source_release(existing);
		QMessageBox::warning(this, text("Scenes.Add"), text("Scenes.NameTaken").arg(name));
		return;
	}
	/* OBS adds any new scene to its scene list on its own. */
	obs_scene_t *scene = obs_scene_create(name.toUtf8().constData());
	obs_scene_release(scene);
	refresh();
}

obs_source_t *ScenesDock::removeTarget()
{
	return obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
							  : obs_frontend_get_current_scene();
}

void ScenesDock::showMenu(const QString &uuid, const QPoint &globalPos)
{
	QMenu menu(this);
	addColourActions(menu.addMenu(text("Scenes.Colour")), uuid);
	menu.addSeparator();
	menu.addAction(text("Scenes.Remove"), this,
		       [this, uuid]() { removeScene(obs_get_source_by_uuid(uuid.toUtf8().constData())); });
	menu.exec(globalPos);
}

void ScenesDock::addColourActions(QMenu *menu, const QString &uuid)
{
	obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!source)
		return;
	const QColor current = pickedColour(source);
	const QString name = QString::fromUtf8(obs_source_get_name(source));
	obs_source_release(source);

	for (const Preset &preset : kPresets) {
		QAction *action = menu->addAction(swatchIcon(preset.colour, 12), text(preset.key));
		action->setCheckable(true);
		action->setChecked(preset.colour == current);
		const QColor colour = preset.colour;
		connect(action, &QAction::triggered, this, [this, uuid, colour]() { setColour(uuid, colour); });
	}
	menu->addSeparator();
	menu->addAction(text("Scenes.ColourCustom"), this, [this, uuid, current, name]() {
		const QColor picked = QColorDialog::getColor(current.isValid() ? current : church::kBlue, this,
							     text("Scenes.ColourPick").arg(name));
		if (picked.isValid())
			setColour(uuid, picked);
	});
	QAction *reset = menu->addAction(text("Scenes.ColourDefault"), this,
					 [this, uuid]() { setColour(uuid, QColor()); });
	reset->setEnabled(current.isValid());
}

/* An invalid colour goes back to the default for the scene's place. */
void ScenesDock::setColour(const QString &uuid, const QColor &colour)
{
	obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!source)
		return;
	obs_data_t *data = obs_source_get_private_settings(source);
	if (colour.isValid())
		obs_data_set_string(data, kColourKey, colour.name(QColor::HexRgb).toUtf8().constData());
	else
		obs_data_erase(data, kColourKey);
	obs_data_release(data);
	obs_source_release(source);
	/* Write the scene collection now, so the colour survives a crash. */
	obs_frontend_save();

	if (SceneTile *tile = byUuid_.value(uuid)) {
		const auto at = std::find(tiles_.begin(), tiles_.end(), tile);
		tile->setColour(colour.isValid() ? colour : defaultColour(int(at - tiles_.begin())));
	}
}

/* Takes over the reference it is given. */
void ScenesDock::removeScene(obs_source_t *target)
{
	if (!target)
		return;
	if (church::refuseIfLocked()) {
		obs_source_release(target);
		return;
	}
	const std::vector<SceneInfo> scenes = readScenes();
	if (scenes.size() <= 1) {
		QMessageBox::information(this, text("Scenes.Remove"), text("Scenes.RemoveLast"));
		obs_source_release(target);
		return;
	}

	const bool studio = obs_frontend_preview_program_mode_active();
	obs_source_t *program = obs_frontend_get_current_scene();
	const bool isProgram = target == program;
	obs_source_release(program);
	const QString name = QString::fromUtf8(obs_source_get_name(target));

	/* Never cut what goes out. Outside Studio Mode the current scene is
	   always the Live one, so it may go only while nothing is going out. */
	const bool outputting = obs_frontend_streaming_active() || obs_frontend_recording_active() ||
				obs_frontend_virtualcam_active();
	if (isProgram && (studio || outputting)) {
		QMessageBox::information(this, text("Scenes.Remove"),
					 text(studio ? "Scenes.RemoveOnAirStudio" : "Scenes.RemoveOnAir").arg(name));
		obs_source_release(target);
		return;
	}

	if (church::confirm(this, text("Scenes.Remove"), text("Scenes.RemoveConfirm").arg(name), text("Scenes.Remove"))) {
		if (isProgram) {
			/* Move to the next scene first (the one before, at the end). */
			const QString uuid = uuidOf(target);
			const auto at = std::find_if(scenes.begin(), scenes.end(),
						     [&](const SceneInfo &scene) { return scene.uuid == uuid; });
			const size_t index = size_t(at - scenes.begin());
			pickUuid(scenes[index + 1 < scenes.size() ? index + 1 : index - 1].uuid);
		}
		obs_source_remove(target);
	}
	obs_source_release(target);
}
