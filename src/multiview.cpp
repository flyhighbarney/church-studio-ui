/*
Church Control: the Multiview panel.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "multiview.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "panel-docks.hpp"
#include "scenes-dock.hpp"
#include "switcher.hpp"

#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <algorithm>

namespace church {
namespace {

/* OBS's safe areas (frontend/utility/display-helpers.hpp). */
constexpr float kActionSafe = 0.035f;
constexpr float kGraphicsSafe = 0.05f;
constexpr float kFourByThreeSafe = 0.1625f;
constexpr float kLineLength = 0.1f;

constexpr int kNameHeight = 22;

QString uuidOf(obs_source_t *source)
{
	return source ? QString::fromUtf8(obs_source_get_uuid(source)) : QString();
}

/* The scene in Preview: Studio Mode's preview, else what is live. */
OBSSourceAutoRelease previewScene()
{
	if (obs_frontend_preview_program_mode_active())
		return obs_frontend_get_current_preview_scene();
	return obs_frontend_get_current_scene();
}

/* A scene marked "Hide in Multiview" in OBS's Scenes list stays out. */
bool shownInMultiview(obs_source_t *scene)
{
	OBSDataAutoRelease settings = obs_source_get_private_settings(scene);
	obs_data_set_default_bool(settings, "show_in_multiview", true);
	return obs_data_get_bool(settings, "show_in_multiview");
}

/* OBS's Multiview layouts (frontend/components/Multiview.hpp), as a grid of
   equal 16:9 cells: where Preview and Live sit (row, column, rows, columns;
   none when scenes only) and which cells take the scenes, in order. */
struct Cell {
	int row, col, rows, cols;
};

struct Arrangement {
	int rows = 4, cols = 4;
	bool screens = true;
	Cell preview{0, 0, 2, 2};
	Cell program{0, 2, 2, 2};
	std::vector<Cell> scenes;
};

Arrangement arrangementFor(int layout)
{
	Arrangement a;
	auto fill = [&a](int rowFrom, int rowTo, int colFrom, int colTo) {
		for (int r = rowFrom; r <= rowTo; ++r)
			for (int c = colFrom; c <= colTo; ++c)
				a.scenes.push_back({r, c, 1, 1});
	};
	switch (layout) {
	case 1: /* Preview and Live below 8 scenes */
		a.preview = {2, 0, 2, 2};
		a.program = {2, 2, 2, 2};
		fill(0, 1, 0, 3);
		break;
	case 2: /* 8 scenes on the left */
		a.preview = {0, 2, 2, 2};
		a.program = {2, 2, 2, 2};
		fill(0, 3, 0, 1);
		break;
	case 3: /* 8 scenes on the right */
		a.preview = {0, 0, 2, 2};
		a.program = {2, 0, 2, 2};
		fill(0, 3, 2, 3);
		break;
	case 4: /* 24 scenes under small screens */
		a.rows = a.cols = 6;
		a.preview = {0, 1, 2, 2};
		a.program = {0, 3, 2, 2};
		fill(2, 5, 0, 5);
		break;
	case 5: /* 18 scenes under the screens */
		a.rows = a.cols = 6;
		a.preview = {0, 0, 3, 3};
		a.program = {0, 3, 3, 3};
		fill(3, 5, 0, 5);
		break;
	case 6:
	case 7:
	case 8:
	case 9: { /* scenes only: 2×2, 3×3, 4×4, 5×5 */
		const int n = layout - 4;
		a.rows = a.cols = n;
		a.screens = false;
		fill(0, n - 1, 0, n - 1);
		break;
	}
	default: /* Preview and Live above 8 scenes */
		fill(2, 3, 0, 3);
		break;
	}
	return a;
}

/* Graphics thread. The guides are built once, in a 1×1 square, and scaled
   to the picture each frame. */
void drawSafeAreas(float w, float h, gs_vertbuffer_t *(&lines)[6])
{
	if (!lines[0]) {
		auto box = [](float x0, float y0, float x1, float y1) {
			gs_render_start(true);
			gs_vertex2f(x0, y0);
			gs_vertex2f(x0, y1);
			gs_vertex2f(x1, y1);
			gs_vertex2f(x1, y0);
			gs_vertex2f(x0, y0);
			return gs_render_save();
		};
		auto line = [](float x0, float y0, float x1, float y1) {
			gs_render_start(true);
			gs_vertex2f(x0, y0);
			gs_vertex2f(x1, y1);
			return gs_render_save();
		};
		lines[0] = box(kActionSafe, kActionSafe, 1 - kActionSafe, 1 - kActionSafe);
		lines[1] = box(kGraphicsSafe, kGraphicsSafe, 1 - kGraphicsSafe, 1 - kGraphicsSafe);
		lines[2] = box(kFourByThreeSafe, kGraphicsSafe, 1 - kFourByThreeSafe, 1 - kGraphicsSafe);
		lines[3] = line(0.0f, 0.5f, kLineLength, 0.5f);
		lines[4] = line(0.5f, 0.0f, 0.5f, kLineLength);
		lines[5] = line(1.0f, 0.5f, 1 - kLineLength, 0.5f);
	}
	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *color = gs_effect_get_param_by_name(solid, "color");
	gs_matrix_push();
	gs_matrix_scale3f(w, h, 1.0f);
	for (gs_vertbuffer_t *vb : lines) {
		if (!vb)
			continue;
		gs_load_vertexbuffer(vb);
		gs_effect_set_color(color, 0xFFD0D0D0);
		while (gs_effect_loop(solid, "Solid"))
			gs_draw(GS_LINESTRIP, 0, 0);
	}
	gs_load_vertexbuffer(nullptr);
	gs_matrix_pop();
}

} // namespace

/* ---------------------------------------------------------------- SceneDisplay */

SceneDisplay::SceneDisplay(Kind kind, QWidget *parent) : QWidget(parent), kind_(kind)
{
	/* OBS draws into this window itself, as its own preview does. */
	setAttribute(Qt::WA_PaintOnScreen);
	setAttribute(Qt::WA_StaticContents);
	setAttribute(Qt::WA_NoSystemBackground);
	setAttribute(Qt::WA_OpaquePaintEvent);
	setAttribute(Qt::WA_DontCreateNativeAncestors);
	/* Native only once shown (create()): made native while its panel was
	   not yet on screen, Qt would make OBS's other windows native too. */
	setCursor(Qt::PointingHandCursor);
	connect(Hub::instance(), &Hub::minimizedChanged, this, [this](bool) { enable(); });
}

SceneDisplay::~SceneDisplay()
{
	/* Removing the callback waits for a draw in progress. */
	if (display_) {
		obs_display_remove_draw_callback(display_, &SceneDisplay::draw, this);
		obs_display_destroy(display_);
	}
	if (safeLines_[0]) {
		obs_enter_graphics();
		for (gs_vertbuffer_t *vb : safeLines_)
			gs_vertexbuffer_destroy(vb);
		obs_leave_graphics();
	}
}

void SceneDisplay::enable()
{
	if (display_)
		obs_display_set_enabled(display_, isVisible() && !Hub::instance()->minimized());
}

void SceneDisplay::setSource(obs_source_t *source)
{
	OBSWeakSourceAutoRelease weak = obs_source_get_weak_source(source);
	std::lock_guard<std::mutex> lock(mutex_);
	source_ = weak.Get();
}

void SceneDisplay::create()
{
	if (display_)
		return;
	setAttribute(Qt::WA_NativeWindow);
	if (!windowHandle())
		return;
	const qreal ratio = devicePixelRatioF();
	gs_init_data info = {};
	info.cx = static_cast<uint32_t>(std::max(1.0, width() * ratio));
	info.cy = static_cast<uint32_t>(std::max(1.0, height() * ratio));
	info.format = GS_BGRA;
	info.zsformat = GS_ZS_NONE;
#ifdef _WIN32
	info.window.hwnd = reinterpret_cast<void *>(winId());
#endif
	display_ = obs_display_create(&info, 0x0A0A0A);
	if (display_)
		obs_display_add_draw_callback(display_, &SceneDisplay::draw, this);
}

void SceneDisplay::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	create();
	enable();
}

void SceneDisplay::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	if (display_)
		obs_display_set_enabled(display_, false);
}

void SceneDisplay::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	const qreal ratio = devicePixelRatioF();
	if (display_)
		obs_display_resize(display_, static_cast<uint32_t>(std::max(1.0, width() * ratio)),
				   static_cast<uint32_t>(std::max(1.0, height() * ratio)));
}

void SceneDisplay::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
		emit clicked();
}

void SceneDisplay::mouseDoubleClickEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit doubleClicked();
}

void SceneDisplay::draw(void *param, uint32_t cx, uint32_t cy)
{
	auto *self = static_cast<SceneDisplay *>(param);
	obs_video_info ovi;
	if (!obs_get_video_info(&ovi) || !ovi.base_width || !ovi.base_height)
		return;
	OBSSourceAutoRelease source;
	if (self->kind_ == Kind::Source) {
		std::lock_guard<std::mutex> lock(self->mutex_);
		source = obs_weak_source_get_source(self->source_);
		if (!source)
			return;
	}
	/* Fitted and centred: the canvas (16:9), or the source's own size. */
	uint32_t baseW = ovi.base_width, baseH = ovi.base_height;
	if (self->fitToSource_ && source) {
		baseW = obs_source_get_width(source);
		baseH = obs_source_get_height(source);
		if (!baseW || !baseH)
			return;
	}
	const float scale = std::min(float(cx) / float(baseW), float(cy) / float(baseH));
	const int w = int(float(baseW) * scale), h = int(float(baseH) * scale);
	gs_viewport_push();
	gs_projection_push();
	gs_set_viewport((int(cx) - w) / 2, (int(cy) - h) / 2, w, h);
	gs_ortho(0.0f, float(baseW), 0.0f, float(baseH), -100.0f, 100.0f);
	if (self->kind_ == Kind::Program)
		obs_render_main_texture();
	else
		obs_source_video_render(source);
	if (self->safeAreas_)
		drawSafeAreas(float(baseW), float(baseH), self->safeLines_);
	gs_projection_pop();
	gs_viewport_pop();
}

/* ---------------------------------------------------------------- MultiviewTile */

MultiviewTile::MultiviewTile(SceneDisplay::Kind kind, obs_source_t *scene, QWidget *parent)
	: QFrame(parent),
	  scene_(scene),
	  display_(new SceneDisplay(kind, this)),
	  name_(new QLabel(this))
{
	setProperty("role", "tile");
	/* As tall as its picture and name, however tall the grid's row. */
	setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Maximum);
	if (scene)
		display_->setSource(scene);
	name_->setProperty("role", "tilename");
	name_->setFixedHeight(kNameHeight - 4);
	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(kGapS, kGapS, kGapS, kGapS);
	layout->setSpacing(kGapS);
	layout->addWidget(display_, 0, Qt::AlignHCenter);
	layout->addWidget(name_);
	layout->addStretch(1);
	if (scene)
		setName(QString::fromUtf8(obs_source_get_name(scene)));
}

void MultiviewTile::setName(const QString &name)
{
	if (name_->toolTip() == name)
		return;
	name_->setToolTip(name);
	name_->setText(name);
	setAccessibleName(name);
}

void MultiviewTile::setNameShown(bool shown)
{
	name_->setVisible(shown);
}

void MultiviewTile::setTag(const QString &text, const char *kind)
{
	name_->setProperty("role", "mini");
	setStyleProp(name_, "kind", QString::fromLatin1(kind));
	name_->setText(text);
	name_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
	setAccessibleName(text);
}

void MultiviewTile::setPictureWidth(int width)
{
	/* The card hugs its picture, so a small panel shows small cards, not
	   wide cards round small pictures. */
	display_->setFixedSize(width, width * 9 / 16);
	setFixedWidth(width + 2 * (kGapS + 2)); /* padding and the 2px border */
}

void MultiviewTile::setState(bool preview, bool program, bool live)
{
	const QString state = program ? (live ? "live" : "program") : preview ? "preview" : QString();
	if (state == stateKey_ && property("state").isValid())
		return;
	stateKey_ = state;
	setStyleProp(this, "state", state);
}

/* ---------------------------------------------------------------- Multiview */

Multiview::Multiview(QWidget *parent) : QWidget(parent)
{
	root_ = makePanel(this);
	auto *layout = new QVBoxLayout(root_);
	layout->setContentsMargins(10, 10, 10, 10);
	area_ = new QWidget(root_);
	/* The pictures follow the panel (place()); they never hold it open. */
	area_->setMinimumSize(1, 1);
	grid_ = new QGridLayout(area_);
	grid_->setContentsMargins(0, 0, 0, 0);
	grid_->setSpacing(8);
	grid_->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
	layout->addWidget(area_, 1);

	/* OBS sends nothing when its Multiview settings change: look now and
	   then while the panel is on screen. */
	settingsTimer_.setInterval(2000);
	connect(&settingsTimer_, &QTimer::timeout, this, [this]() {
		if (!(readSettings() == settings_))
			rebuild();
	});

	connect(Hub::instance(), &Hub::frontendEvent, this, [this](int event) {
		switch (event) {
		case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
		case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
			rebuild();
			break;
		case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		case OBS_FRONTEND_EVENT_EXIT:
			/* Let go of the scenes before OBS frees them. */
			clear();
			break;
		case OBS_FRONTEND_EVENT_SCENE_CHANGED:
		case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
		case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
		case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
		case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
			updateStates();
			break;
		default:
			break;
		}
	});
}

Multiview::Settings Multiview::readSettings()
{
	config_t *config = obs_frontend_get_user_config();
	Settings s;
	s.layout = static_cast<int>(config_get_int(config, "BasicWindow", "MultiviewLayout"));
	s.names = config_get_bool(config, "BasicWindow", "MultiviewDrawNames");
	s.areas = config_get_bool(config, "BasicWindow", "MultiviewDrawAreas");
	s.mouse = config_get_bool(config, "BasicWindow", "MultiviewMouseSwitch");
	return s;
}

void Multiview::clear()
{
	for (MultiviewTile *tile : tiles_)
		delete tile;
	tiles_.clear();
	delete preview_;
	delete program_;
	preview_ = program_ = nullptr;
}

void Multiview::rebuild()
{
	clear();
	settings_ = readSettings();
	const Arrangement a = arrangementFor(settings_.layout);
	if (a.screens) {
		preview_ = new MultiviewTile(SceneDisplay::Kind::Source, nullptr, area_);
		preview_->setTag(text("Scenes.Preview"), "preview");
		program_ = new MultiviewTile(SceneDisplay::Kind::Program, nullptr, area_);
		program_->setTag(text("Scenes.Live"), "program");
		for (MultiviewTile *screen : {preview_, program_}) {
			screen->display()->setSafeAreas(settings_.areas);
			screen->setNameShown(settings_.names);
		}
	}
	obs_frontend_source_list scenes = {};
	obs_frontend_get_scenes(&scenes);
	for (size_t i = 0; i < scenes.sources.num && tiles_.size() < a.scenes.size(); ++i) {
		obs_source_t *scene = scenes.sources.array[i];
		if (!shownInMultiview(scene))
			continue;
		auto *tile = new MultiviewTile(SceneDisplay::Kind::Source, scene, area_);
		tile->setNameShown(settings_.names);
		const QString uuid = uuidOf(scene);
		connect(tile->display(), &SceneDisplay::clicked, this, [this, uuid]() {
			if (settings_.mouse)
				ScenesDock::pickUuid(uuid);
		});
		connect(tile->display(), &SceneDisplay::doubleClicked, this, [this, uuid]() {
			if (!settings_.mouse)
				return;
			ScenesDock::pickUuid(uuid);
			Switcher::take();
		});
		tiles_.push_back(tile);
	}
	obs_frontend_source_list_free(&scenes);
	place();
	updateStates();
}

void Multiview::place()
{
	const Arrangement a = arrangementFor(settings_.layout);
	const int sp = grid_->spacing();
	const int names = settings_.names ? kNameHeight : 0;
	/* Cells as large as the panel allows, all 16:9 (plus a name row). */
	const int byWidth = (area_->width() - (a.cols - 1) * sp) / a.cols;
	/* A card's padding and border round its picture. */
	constexpr int frame = 2 * (kGapS + 2);
	const int byHeight = ((area_->height() - (a.rows - 1) * sp) / a.rows - names - frame) * 16 / 9;
	const int cell = std::max(48, std::min(byWidth, byHeight));
	auto put = [&](MultiviewTile *tile, const Cell &c) {
		grid_->removeWidget(tile);
		tile->setPictureWidth(c.cols * cell + (c.cols - 1) * sp - frame);
		grid_->addWidget(tile, c.row, c.col, c.rows, c.cols);
	};
	if (preview_ && program_) {
		put(preview_, a.preview);
		put(program_, a.program);
	}
	for (size_t i = 0; i < tiles_.size(); ++i)
		put(tiles_[i], a.scenes[i]);
}

void Multiview::updateStates()
{
	OBSSourceAutoRelease preview = previewScene();
	OBSSourceAutoRelease program = obs_frontend_get_current_scene();
	const bool studio = obs_frontend_preview_program_mode_active();
	const bool live = obs_frontend_streaming_active();
	if (preview_)
		preview_->display()->setSource(preview);
	if (program_)
		program_->setTag(text("Scenes.Live"), live ? "live" : "program");
	for (MultiviewTile *tile : tiles_) {
		tile->setState(studio && tile->scene() == preview.Get(), tile->scene() == program.Get(), live);
		tile->setName(QString::fromUtf8(obs_source_get_name(tile->scene())));
	}
}

void Multiview::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	if (!(readSettings() == settings_) || (tiles_.empty() && !preview_))
		rebuild();
	settingsTimer_.start();
}

void Multiview::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	settingsTimer_.stop();
}

void Multiview::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	/* Cells follow the size; wait for the layout to settle first. */
	QTimer::singleShot(0, this, [this]() { place(); });
}

namespace {
QPointer<QWidget> thePanel;
}

void initMultiview()
{
	/* No parent until OBS docks it, so nothing in it goes native early. */
	auto *panel = new Multiview(nullptr);
	thePanel = panel;
	addPanelDock(kMultiviewDockId, "Dock.Multiview", panel);
}

QWidget *multiviewPanel()
{
	return thePanel;
}

} // namespace church
