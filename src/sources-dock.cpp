/*
Church Control: Sources panel. Each source with its type, name, eye and lock;
the picked one also shows Filters and Properties and opens up to show its
main setting (camera, microphone, file, address…) right there, so OBS's
Properties / Filters bar under the screens isn't needed.
Copyright (C) 2026 Glad Tidings Media. GPL-2.0-or-later, see LICENSE.
*/

#include "sources-dock.hpp"

#include "church-style.hpp"
#include "hub.hpp"
#include "protection.hpp"
#include "source-look.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QScrollArea>

#include <obs-frontend-api.h>

#include <algorithm>
#include <cstring>
#include <functional>
#include <vector>

using church::icon;
using church::setStyleProp;
using church::text;

namespace {

struct Item {
	int64_t id;
	QString name;
	QString type;
	int depth;
	bool visible;
	bool locked;
	bool selected;
};

/* The scene being worked on, as in OBS's own Sources list: Preview in
   Studio Mode, otherwise the current scene. Returns a new reference. */
obs_source_t *workingScene()
{
	return obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
							  : obs_frontend_get_current_scene();
}

/* Items top-first, as OBS lists them (the last added is drawn on top). */
std::vector<obs_sceneitem_t *> itemsOf(obs_scene_t *scene)
{
	std::vector<obs_sceneitem_t *> items;
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			static_cast<std::vector<obs_sceneitem_t *> *>(param)->push_back(item);
			return true;
		},
		&items);
	std::reverse(items.begin(), items.end());
	return items;
}

/* Every item, group contents included, depth-first in list order. */
void forEachItem(obs_scene_t *scene, int depth, const std::function<void(obs_sceneitem_t *, int)> &visit)
{
	for (obs_sceneitem_t *item : itemsOf(scene)) {
		visit(item, depth);
		if (obs_sceneitem_is_group(item)) {
			if (obs_scene_t *group = obs_sceneitem_group_get_scene(item))
				forEachItem(group, depth + 1, visit);
		}
	}
}

std::vector<Item> readItems(obs_scene_t *scene)
{
	std::vector<Item> items;
	forEachItem(scene, 0, [&](obs_sceneitem_t *item, int depth) {
		obs_source_t *source = obs_sceneitem_get_source(item);
		items.push_back({obs_sceneitem_get_id(item), QString::fromUtf8(obs_source_get_name(source)),
				 QString::fromUtf8(obs_source_get_unversioned_id(source)), depth,
				 obs_sceneitem_visible(item), obs_sceneitem_locked(item),
				 obs_sceneitem_selected(item)});
	});
	return items;
}

obs_sceneitem_t *findItem(obs_scene_t *scene, int64_t id)
{
	obs_sceneitem_t *found = nullptr;
	forEachItem(scene, 0, [&](obs_sceneitem_t *item, int) {
		if (!found && obs_sceneitem_get_id(item) == id)
			found = item;
	});
	return found;
}

/* Runs f on the item while the scene is held, so the item stays valid. */
void withItem(int64_t id, const std::function<void(obs_scene_t *, obs_sceneitem_t *)> &f)
{
	obs_source_t *sceneSource = workingScene();
	obs_scene_t *scene = sceneSource ? obs_scene_from_source(sceneSource) : nullptr;
	if (scene) {
		if (obs_sceneitem_t *item = findItem(scene, id))
			f(scene, item);
	}
	obs_source_release(sceneSource);
}

const char *typeIcon(const QString &type)
{
	if (type == "dshow_input" || type == "ndi_source")
		return "cam";
	if (type == "wasapi_input_capture")
		return "mic";
	if (type.startsWith("wasapi_"))
		return "speaker";
	if (type == "monitor_capture" || type == "window_capture")
		return "monitor";
	if (type == "game_capture")
		return "game";
	if (type == "image_source" || type == "slideshow" || type == "color_source")
		return "image";
	if (type == "ffmpeg_source" || type == "vlc_source")
		return "play";
	if (type == "browser_source")
		return "globe";
	if (type.startsWith("text_"))
		return "text";
	if (type == "scene" || type == "group")
		return "layers";
	return "square";
}

/* The one setting worth having at hand for each kind of source; the rest
   stay in Properties. */
const char *mainSettingKey(obs_source_t *source, obs_properties_t *props)
{
	const char *id = obs_source_get_unversioned_id(source);
	if (!id)
		return nullptr;
	struct Entry {
		const char *type;
		const char *key;
	};
	static const Entry entries[] = {
		{"dshow_input", "video_device_id"},
		{"wasapi_input_capture", "device_id"},
		{"wasapi_output_capture", "device_id"},
		{"wasapi_process_output_capture", "window"},
		{"monitor_capture", "monitor_id"},
		{"window_capture", "window"},
		{"game_capture", "capture_mode"},
		{"image_source", "file"},
		{"ffmpeg_source", "local_file"},
		{"browser_source", "url"},
		{"text_gdiplus", "text"},
		{"text_ft2_source", "text"},
		{"ndi_source", "ndi_source_name"},
	};
	for (const Entry &entry : entries) {
		if (strcmp(entry.type, id) != 0)
			continue;
		if (strcmp(id, "monitor_capture") == 0 && !obs_properties_get(props, "monitor_id"))
			return "monitor"; /* the older GDI display capture */
		if (strcmp(id, "ffmpeg_source") == 0) {
			obs_data_t *settings = obs_source_get_settings(source);
			const bool local = obs_data_get_bool(settings, "is_local_file");
			obs_data_release(settings);
			return local ? "local_file" : "input";
		}
		return entry.key;
	}
	return nullptr;
}

/* Writes one setting to the source, found again by uuid in case it went. */
void applySetting(const QString &uuid, const std::function<void(obs_data_t *)> &set)
{
	obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData());
	if (!source)
		return;
	obs_data_t *data = obs_data_create();
	set(data);
	obs_source_update(source, data);
	obs_data_release(data);
	obs_source_release(source);
}

/* Names a control inside a row, so focus can find it again after the rows
   are rebuilt. */
constexpr const char *kFocusKey = "churchFocusKey";

QPushButton *smallButton(QWidget *parent, const char *iconName, const QString &label, const char *focusKey = nullptr)
{
	auto *button = new QPushButton(parent);
	button->setProperty("role", "iconbtn");
	button->setProperty("small", true);
	button->setProperty(kFocusKey, focusKey);
	/* Tab only, so the focus ring is for keyboard use, not left by a click. */
	button->setFocusPolicy(Qt::TabFocus);
	button->setCursor(Qt::PointingHandCursor);
	button->setIcon(icon(iconName, church::kIcon, 16));
	button->setIconSize(QSize(16, 16));
	button->setToolTip(label);
	button->setAccessibleName(label);
	/* Fixed here as well: OBS's theme widens buttons the style sheet alone
	   doesn't hold back. */
	button->setFixedSize(24, 24);
	return button;
}

} // namespace

SourceRow::SourceRow(int64_t id, QWidget *parent) : QFrame(parent), id_(id)
{
	setProperty("role", "srcrow");
	setFocusPolicy(Qt::TabFocus);
	setCursor(Qt::PointingHandCursor);
}

void SourceRow::paintEvent(QPaintEvent *event)
{
	QFrame::paintEvent(event);
	church::paintFocusRing(this, 1, church::kControlRadius);
}

void SourceRow::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit picked(id_);
	QFrame::mousePressEvent(event);
}

void SourceRow::mouseDoubleClickEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		emit opened(id_);
	QFrame::mouseDoubleClickEvent(event);
}

void SourceRow::contextMenuEvent(QContextMenuEvent *event)
{
	emit picked(id_);
	emit menuRequested(id_, event->globalPos());
}

void SourceRow::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		emit opened(id_);
		return;
	}
	if (event->key() == Qt::Key_Space) {
		emit picked(id_);
		return;
	}
	QFrame::keyPressEvent(event);
}

SourcesDock::SourcesDock(QWidget *parent) : QWidget(parent)
{
	QWidget *root = church::makePanel(this);

	list_ = new QWidget();
	rows_ = new QVBoxLayout(list_);
	rows_->setContentsMargins(0, 0, 0, 0);
	rows_->setSpacing(2);
	rows_->addStretch(1);

	auto *scroll = new QScrollArea(root);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	scroll->setWidget(list_);

	/* In the heading, as in Scenes: add, remove, properties | up, down */
	auto *add = add_ = smallButton(root, "plus", text("Sources.Add"));
	remove_ = smallButton(root, "trash", text("Sources.Remove"));
	properties_ = smallButton(root, "gear", text("Sources.Properties"));
	up_ = smallButton(root, "up", text("Sources.Up"));
	down_ = smallButton(root, "down", text("Sources.Down"));

	connect(add, &QPushButton::clicked, this, []() {
		if (church::refuseIfLocked())
			return;
		/* OBS's own Add menu, the same as its Sources "+". */
		auto *main = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		if (QAction *action = main->findChild<QAction *>(QStringLiteral("actionAddSource")))
			action->trigger();
	});
	connect(remove_, &QPushButton::clicked, this, [this]() { remove(selectedId()); });
	connect(properties_, &QPushButton::clicked, this, [this]() { openProperties(selectedId()); });
	connect(up_, &QPushButton::clicked, this, [this]() { move(selectedId(), OBS_ORDER_MOVE_UP); });
	connect(down_, &QPushButton::clicked, this, [this]() { move(selectedId(), OBS_ORDER_MOVE_DOWN); });

	QWidget *head = church::makeHeading(root, text("Sources.Title"), {add, remove_, properties_, nullptr, up_, down_});

	auto *layout = new QVBoxLayout(root);
	church::setPanelMargins(layout);
	layout->addWidget(head);
	layout->addWidget(scroll, 1);

	setMinimumWidth(240);

	/* OBS loads plugins before it has created its scenes, so nothing reads
	   OBS state until it says it has finished loading. */
	connect(Hub::instance(), &Hub::frontendEvent, this, &SourcesDock::onFrontendEvent);
	connect(Hub::instance(), &Hub::sourceRenamed, this, [this]() { refresh(); });
	connect(church::Protection::instance(), &church::Protection::lockChanged, this, [this]() {
		detailStale_ = true;
		refresh(true);
	});
	connect(Hub::instance(), &Hub::minimizedChanged, this, &SourcesDock::updateIdle);

	/* The working scene says when its list changes; the picked source says
	   when its settings change, which only marks its setting row for a
	   rebuild. The slow timer catches what they miss (items inside groups). */
	sceneWatch_ = new SignalWatch({"item_add", "item_remove", "reorder", "refresh", "item_visible", "item_locked",
				       "item_select", "item_deselect"},
				      this);
	connect(sceneWatch_, &SignalWatch::changed, this, [this]() { refresh(); });
	detailWatch_ = new SignalWatch({"update"}, this);
	connect(detailWatch_, &SignalWatch::changed, this, [this]() { detailStale_ = true; });
	timer_.setInterval(3000);
	connect(&timer_, &QTimer::timeout, this, [this]() { refresh(); });
}

bool SourcesDock::idle() const
{
	return !isVisible() || Hub::instance()->minimized();
}

void SourcesDock::updateIdle()
{
	if (!idle() && dirty_)
		refresh(true);
}

void SourcesDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	updateIdle();
}

void SourcesDock::hideEvent(QHideEvent *event)
{
	QWidget::hideEvent(event);
	updateIdle();
}

void SourcesDock::onFrontendEvent(int event)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		ready_ = true;
		timer_.start();
		refresh(true);
		return;
	case OBS_FRONTEND_EVENT_EXIT:
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		ready_ = false;
		timer_.stop();
		sceneWatch_->watch(nullptr);
		detailWatch_->watch(nullptr);
		return;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		refresh(true);
		return;
	default:
		return;
	}
}

int64_t SourcesDock::selectedId() const
{
	int64_t id = -1;
	obs_source_t *sceneSource = workingScene();
	if (obs_scene_t *scene = sceneSource ? obs_scene_from_source(sceneSource) : nullptr) {
		for (const Item &item : readItems(scene)) {
			if (item.selected) {
				id = item.id;
				break;
			}
		}
	}
	obs_source_release(sceneSource);
	return id;
}

void SourcesDock::refresh(bool force)
{
	if (!ready_)
		return;
	if (idle()) {
		dirty_ = true;
		return;
	}
	dirty_ = false;

	obs_source_t *sceneSource = workingScene();
	sceneWatch_->watch(sceneSource);
	obs_scene_t *scene = sceneSource ? obs_scene_from_source(sceneSource) : nullptr;
	const std::vector<Item> items = scene ? readItems(scene) : std::vector<Item>{};

	/* Rebuild only when something shown changed, so an open drop-down or a
	   half-typed address is never thrown away. */
	QString signature = sceneSource ? QString::fromUtf8(obs_source_get_uuid(sceneSource)) : QString();
	for (const Item &item : items)
		signature += QStringLiteral("|%1:%2:%3:%4%5%6").arg(item.id).arg(item.name).arg(item.depth)
				     .arg(item.visible).arg(item.locked).arg(item.selected);
	if (!force && signature == signature_) {
		obs_source_release(sceneSource);
		return;
	}
	signature_ = signature;

	/* The rows are about to be replaced: note which one (and which of its
	   controls) has keyboard focus, to give it back afterwards. */
	int64_t focusRow = -1;
	QByteArray focusKey;
	if (QWidget *focused = QApplication::focusWidget(); focused && list_->isAncestorOf(focused)) {
		for (QWidget *w = focused; w && w != list_; w = w->parentWidget()) {
			if (auto *row = qobject_cast<SourceRow *>(w)) {
				focusRow = row->id();
				break;
			}
		}
		focusKey = focused->property(kFocusKey).toByteArray();
	}
	QWidget *refocus = nullptr;

	/* Keep the setting row out of the old rows' way, to reuse it below:
	   building it again lists every camera, microphone or display the
	   source could use. */
	QWidget *kept = nullptr;
	if (detail_ && !detailStale_) {
		kept = detail_;
		kept->hide();
		kept->setParent(list_);
	}

	while (rows_->count() > 1) {
		QLayoutItem *old = rows_->takeAt(0);
		if (QWidget *widget = old->widget()) {
			widget->hide();
			widget->deleteLater();
		}
		delete old;
	}

	bool anySelected = false;
	int index = 0;
	for (const Item &item : items) {
		auto *row = new SourceRow(item.id, list_);
		setStyleProp(row, "sel", item.selected);
		row->setAccessibleName(item.name);
		/* Hidden is shown by a dim name and the crossed eye; say it too. */
		QStringList states;
		if (!item.visible)
			states << text("Sources.StateHidden");
		if (item.locked)
			states << text("Sources.StateLocked");
		if (item.selected)
			states << text("Sources.StateSelected");
		row->setAccessibleDescription(states.join(QStringLiteral(", ")));

		auto *iconLabel = new QLabel(row);
		iconLabel->setProperty("role", "srcicon");
		iconLabel->setPixmap(icon(typeIcon(item.type), church::kIcon, 15).pixmap(15, 15));
		auto *name = new QLabel(item.name, row);
		name->setProperty("role", "srcname");
		name->setProperty("off", !item.visible);
		name->setMinimumWidth(10);

		auto *line = new QHBoxLayout();
		line->setContentsMargins(6 + item.depth * 16, 0, 2, 0);
		line->setSpacing(10);
		line->addWidget(iconLabel);
		line->addWidget(name, 1);

		const int64_t id = item.id;
		if (item.selected) {
			anySelected = true;
			auto *filters = smallButton(row, "filter", text("Sources.Filters"), "filters");
			auto *props = smallButton(row, "gear", text("Sources.Properties"), "props");
			connect(filters, &QPushButton::clicked, this, [this, id]() { openFilters(id); });
			connect(props, &QPushButton::clicked, this, [this, id]() { openProperties(id); });
			line->addWidget(filters);
			line->addWidget(props);
		}
		auto *eye = smallButton(row, item.visible ? "eye" : "eyeOff",
					item.visible ? text("Sources.Hide").arg(item.name) : text("Sources.Show").arg(item.name),
					"eye");
		auto *lock = smallButton(row, item.locked ? "lock" : "unlock",
					 item.locked ? text("Sources.Unlock").arg(item.name) : text("Sources.Lock").arg(item.name),
					 "lock");
		connect(eye, &QPushButton::clicked, this, [this, id]() { toggleVisible(id); });
		connect(lock, &QPushButton::clicked, this, [this, id]() { toggleLocked(id); });
		line->addWidget(eye);
		line->addWidget(lock);

		auto *rowLayout = new QVBoxLayout(row);
		rowLayout->setContentsMargins(0, 6, 4, 6);
		rowLayout->setSpacing(8);
		rowLayout->addLayout(line);

		if (item.selected && scene) {
			if (obs_sceneitem_t *sceneItem = findItem(scene, id)) {
				obs_source_t *source = obs_sceneitem_get_source(sceneItem);
				const QString uuid = QString::fromUtf8(obs_source_get_uuid(source));
				QWidget *detail = nullptr;
				if (uuid == detailUuid_ && !detailStale_) {
					/* Same source, unchanged: the kept row (or none). */
					detail = kept;
					kept = nullptr;
				} else {
					detail = buildDetail(source);
					detailUuid_ = uuid;
					detailStale_ = false;
					detailWatch_->watch(source);
				}
				detail_ = detail;
				if (detail) {
					/* Locked: the setting shows, but can't be changed. */
					detail->setEnabled(!church::Protection::instance()->locked());
					detail->setParent(row);
					rowLayout->addWidget(detail);
					detail->show();
				}
			}
		}

		connect(row, &SourceRow::picked, this, &SourcesDock::pick);
		connect(row, &SourceRow::opened, this, &SourcesDock::openProperties);
		connect(row, &SourceRow::menuRequested, this, &SourcesDock::showMenu);
		rows_->insertWidget(index++, row);

		if (item.id == focusRow) {
			refocus = row;
			if (!focusKey.isEmpty()) {
				for (QWidget *child : row->findChildren<QWidget *>()) {
					if (child->property(kFocusKey).toByteArray() == focusKey) {
						refocus = child;
						break;
					}
				}
			}
		}
	}
	if (kept)
		kept->deleteLater();
	if (!anySelected) {
		detail_ = nullptr;
		detailUuid_.clear();
		detailWatch_->watch(nullptr);
	}
	if (refocus)
		refocus->setFocus(Qt::OtherFocusReason);
	if (items.empty()) {
		auto *empty = new QLabel(text("Sources.Empty"), list_);
		empty->setProperty("role", "muted");
		empty->setAlignment(Qt::AlignCenter);
		empty->setWordWrap(true);
		empty->setContentsMargins(16, 24, 16, 24);
		rows_->insertWidget(0, empty);
	}
	obs_source_release(sceneSource);

	const bool open = !church::Protection::instance()->locked();
	add_->setEnabled(open);
	remove_->setEnabled(anySelected && open);
	properties_->setEnabled(anySelected && open);
	up_->setEnabled(anySelected && open);
	down_->setEnabled(anySelected && open);
}

QWidget *SourcesDock::buildDetail(obs_source_t *source)
{
	/* Kinds without a main setting skip the (slow) property listing. */
	if (!mainSettingKey(source, nullptr))
		return nullptr;
	obs_properties_t *props = obs_source_properties(source);
	if (!props)
		return nullptr;
	const char *key = mainSettingKey(source, props);
	obs_property_t *prop = key ? obs_properties_get(props, key) : nullptr;
	if (!prop || !obs_property_visible(prop)) {
		obs_properties_destroy(props);
		return nullptr;
	}

	const QString uuid = QString::fromUtf8(obs_source_get_uuid(source));
	const QString settingKey = QString::fromUtf8(key);
	obs_data_t *settings = obs_source_get_settings(source);

	auto *box = new QWidget();
	auto *layout = new QHBoxLayout(box);
	layout->setContentsMargins(42, 0, 2, 0);
	layout->setSpacing(12);
	auto *label = new QLabel(QString::fromUtf8(obs_property_description(prop)), box);
	label->setProperty("role", "detail");
	layout->addWidget(label);

	QWidget *editor = nullptr;
	switch (obs_property_get_type(prop)) {
	case OBS_PROPERTY_LIST: {
		auto *combo = new QComboBox(box);
		/* Long device or display names must not widen the list and push the
		   eye and lock off the edge: the box takes the room it is given. */
		combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
		combo->setMinimumContentsLength(6);
		combo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		const enum obs_combo_format format = obs_property_list_format(prop);
		const QByteArray k = settingKey.toUtf8();
		const size_t count = obs_property_list_item_count(prop);
		int current = -1;
		for (size_t i = 0; i < count; ++i) {
			if (obs_property_list_item_disabled(prop, i))
				continue;
			const QString itemName = QString::fromUtf8(obs_property_list_item_name(prop, i));
			QVariant value;
			bool isCurrent = false;
			if (format == OBS_COMBO_FORMAT_INT) {
				value = qlonglong(obs_property_list_item_int(prop, i));
				isCurrent = obs_data_get_int(settings, k.constData()) == value.toLongLong();
			} else if (format == OBS_COMBO_FORMAT_FLOAT) {
				value = obs_property_list_item_float(prop, i);
				isCurrent = obs_data_get_double(settings, k.constData()) == value.toDouble();
			} else if (format == OBS_COMBO_FORMAT_BOOL) {
				value = obs_property_list_item_bool(prop, i);
				isCurrent = obs_data_get_bool(settings, k.constData()) == value.toBool();
			} else {
				value = QString::fromUtf8(obs_property_list_item_string(prop, i));
				isCurrent = value.toString() == QString::fromUtf8(obs_data_get_string(settings, k.constData()));
			}
			combo->addItem(itemName, value);
			if (isCurrent)
				current = combo->count() - 1;
		}
		combo->setPlaceholderText(text("Sources.Choose"));
		combo->setCurrentIndex(current);
		combo->setAccessibleName(label->text());
		combo->setProperty(kFocusKey, "editor");
		connect(combo, &QComboBox::activated, this, [combo, uuid, settingKey, format](int index) {
			const QVariant value = combo->itemData(index);
			applySetting(uuid, [&](obs_data_t *data) {
				const QByteArray key = settingKey.toUtf8();
				if (format == OBS_COMBO_FORMAT_INT)
					obs_data_set_int(data, key.constData(), value.toLongLong());
				else if (format == OBS_COMBO_FORMAT_FLOAT)
					obs_data_set_double(data, key.constData(), value.toDouble());
				else if (format == OBS_COMBO_FORMAT_BOOL)
					obs_data_set_bool(data, key.constData(), value.toBool());
				else
					obs_data_set_string(data, key.constData(), value.toString().toUtf8().constData());
			});
		});
		editor = combo;
		break;
	}
	case OBS_PROPERTY_TEXT: {
		const QString value = QString::fromUtf8(obs_data_get_string(settings, key));
		auto *edit = new QLineEdit(value, box);
		edit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		edit->setAccessibleName(label->text());
		edit->setProperty(kFocusKey, "editor");
		/* Several lines can't be edited in one line without losing them;
		   those stay in Properties. */
		if (obs_property_text_type(prop) == OBS_TEXT_MULTILINE && value.contains('\n')) {
			edit->setText(text("Sources.MultiLine"));
			edit->setReadOnly(true);
		} else {
			connect(edit, &QLineEdit::editingFinished, this, [edit, uuid, settingKey]() {
				applySetting(uuid, [&](obs_data_t *data) {
					obs_data_set_string(data, settingKey.toUtf8().constData(),
							    edit->text().toUtf8().constData());
				});
			});
		}
		editor = edit;
		break;
	}
	case OBS_PROPERTY_PATH: {
		const QString path = QString::fromUtf8(obs_data_get_string(settings, key));
		auto *pathBox = new QWidget(box);
		auto *pathLayout = new QHBoxLayout(pathBox);
		pathLayout->setContentsMargins(0, 0, 0, 0);
		pathLayout->setSpacing(6);
		auto *shown = new QLineEdit(QFileInfo(path).fileName(), pathBox);
		shown->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		shown->setReadOnly(true);
		shown->setToolTip(path);
		shown->setAccessibleName(label->text());
		auto *browse = new QPushButton(text("Sources.Browse"), pathBox);
		browse->setProperty("role", "bar");
		browse->setProperty(kFocusKey, "browse");
		browse->setFocusPolicy(Qt::TabFocus);
		browse->setCursor(Qt::PointingHandCursor);
		const QString filter = QString::fromUtf8(obs_property_path_filter(prop));
		const QString caption = label->text();
		connect(browse, &QPushButton::clicked, this, [this, shown, uuid, settingKey, filter, caption, path]() {
			const QString picked = QFileDialog::getOpenFileName(this, caption, path, filter);
			if (picked.isEmpty())
				return;
			shown->setText(QFileInfo(picked).fileName());
			shown->setToolTip(picked);
			applySetting(uuid, [&](obs_data_t *data) {
				obs_data_set_string(data, settingKey.toUtf8().constData(), picked.toUtf8().constData());
			});
		});
		pathLayout->addWidget(shown, 1);
		pathLayout->addWidget(browse);
		editor = pathBox;
		break;
	}
	default:
		break;
	}

	obs_data_release(settings);
	obs_properties_destroy(props);
	if (!editor) {
		delete box;
		return nullptr;
	}
	layout->addWidget(editor, 1);
	return box;
}

void SourcesDock::pick(int64_t id)
{
	/* One source at a time, as OBS selects it (the preview shows it too). */
	obs_source_t *sceneSource = workingScene();
	if (obs_scene_t *scene = sceneSource ? obs_scene_from_source(sceneSource) : nullptr) {
		forEachItem(scene, 0, [id](obs_sceneitem_t *item, int) {
			const bool want = obs_sceneitem_get_id(item) == id;
			if (obs_sceneitem_selected(item) != want)
				obs_sceneitem_select(item, want);
		});
		/* A picture source also shows on its own over the Preview (picked
		   again, it goes back). */
		if (obs_sceneitem_t *item = findItem(scene, id))
			church::toggleSourceLook(obs_sceneitem_get_source(item));
	}
	obs_source_release(sceneSource);
	refresh();
}

void SourcesDock::toggleVisible(int64_t id)
{
	withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) {
		obs_sceneitem_set_visible(item, !obs_sceneitem_visible(item));
	});
	refresh();
}

void SourcesDock::toggleLocked(int64_t id)
{
	withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) {
		obs_sceneitem_set_locked(item, !obs_sceneitem_locked(item));
	});
	refresh();
}

void SourcesDock::openProperties(int64_t id)
{
	if (church::refuseIfLocked())
		return;
	withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) {
		obs_frontend_open_source_properties(obs_sceneitem_get_source(item));
	});
}

void SourcesDock::openFilters(int64_t id)
{
	if (church::refuseIfLocked())
		return;
	withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) {
		obs_frontend_open_source_filters(obs_sceneitem_get_source(item));
	});
}

void SourcesDock::showMenu(int64_t id, const QPoint &globalPos)
{
	/* Every item in it changes the setup. */
	if (church::refuseIfLocked())
		return;
	QMenu menu(this);
	menu.addAction(text("Sources.Rename"), this, [this, id]() { rename(id); });
	menu.addAction(text("Sources.Properties"), this, [this, id]() { openProperties(id); });
	menu.addAction(text("Sources.Filters"), this, [this, id]() { openFilters(id); });
	menu.addAction(text("Sources.Transform"), this, [id]() {
		withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) { obs_frontend_open_sceneitem_edit_transform(item); });
	});
	menu.addSeparator();
	menu.addAction(text("Sources.Up"), this, [this, id]() { move(id, OBS_ORDER_MOVE_UP); });
	menu.addAction(text("Sources.Down"), this, [this, id]() { move(id, OBS_ORDER_MOVE_DOWN); });
	menu.addAction(text("Sources.Top"), this, [this, id]() { move(id, OBS_ORDER_MOVE_TOP); });
	menu.addAction(text("Sources.Bottom"), this, [this, id]() { move(id, OBS_ORDER_MOVE_BOTTOM); });
	menu.addSeparator();
	menu.addAction(text("Sources.Remove"), this, [this, id]() { remove(id); });
	menu.exec(globalPos);
}

void SourcesDock::rename(int64_t id)
{
	if (church::refuseIfLocked())
		return;
	QString current;
	QString uuid;
	withItem(id, [&](obs_scene_t *, obs_sceneitem_t *item) {
		obs_source_t *source = obs_sceneitem_get_source(item);
		current = QString::fromUtf8(obs_source_get_name(source));
		uuid = QString::fromUtf8(obs_source_get_uuid(source));
	});
	if (uuid.isEmpty())
		return;

	bool ok = false;
	const QString name = QInputDialog::getText(this, text("Sources.Rename"), text("Sources.RenameLabel"),
						   QLineEdit::Normal, current, &ok)
				     .trimmed();
	if (!ok || name.isEmpty() || name == current)
		return;
	if (obs_source_t *existing = obs_get_source_by_name(name.toUtf8().constData())) {
		obs_source_release(existing);
		QMessageBox::warning(this, text("Sources.Rename"), text("Sources.NameTaken").arg(name));
		return;
	}
	if (obs_source_t *source = obs_get_source_by_uuid(uuid.toUtf8().constData())) {
		obs_source_set_name(source, name.toUtf8().constData());
		obs_source_release(source);
	}
	refresh(true);
}

void SourcesDock::move(int64_t id, enum obs_order_movement movement)
{
	if (church::refuseIfLocked())
		return;
	if (id < 0)
		return;
	withItem(id, [movement](obs_scene_t *, obs_sceneitem_t *item) { obs_sceneitem_set_order(item, movement); });
	refresh(true);
}

void SourcesDock::remove(int64_t id)
{
	if (church::refuseIfLocked())
		return;
	if (id < 0)
		return;
	QString name;
	withItem(id, [&](obs_scene_t *, obs_sceneitem_t *item) {
		name = QString::fromUtf8(obs_source_get_name(obs_sceneitem_get_source(item)));
	});
	if (name.isEmpty())
		return;
	if (!church::confirm(this, text("Sources.Remove"), text("Sources.RemoveConfirm").arg(name), text("Sources.RemoveDo")))
		return;
	withItem(id, [](obs_scene_t *, obs_sceneitem_t *item) { obs_sceneitem_remove(item); });
	refresh(true);
}
