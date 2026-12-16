#include "slide-deck-dock.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QCollator>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QImageReader>
#include <QPainter>
#include <QPixmap>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <cstring>

static SlideDeckDock *g_dock = nullptr;

static bool enum_image_sources(void *param, obs_source_t *source)
{
	auto *combo = static_cast<QComboBox *>(param);
	const char *id = obs_source_get_id(source);
	if (id && std::strcmp(id, "image_source") == 0) {
		const char *name = obs_source_get_name(source);
		if (name) {
			combo->addItem(QString::fromUtf8(name));
		}
	}
	return true;
}

static void on_frontend_event(enum obs_frontend_event event, void *)
{
	if (!g_dock)
		return;

	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING ||
	    event == OBS_FRONTEND_EVENT_SCENE_CHANGED ||
	    event == OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED) {
		g_dock->refreshSources();
	}
}

SlideDeckDock::SlideDeckDock(QWidget *parent) : QWidget(parent)
{
	setStyleSheet(
		"SlideDeckDock { background-color: #181920; color: #e6e8ef; }"
		"QLabel { color: #cbd2e1; font-size: 12px; }"
		"QComboBox {"
		"  background-color: #242631; color: #f0f2f8; border: 1px solid #353849;"
		"  border-radius: 5px; padding: 4px 8px; min-height: 22px;"
		"}"
		"QComboBox:hover { border-color: #4f7df3; }"
		"QComboBox:disabled { color: #676c7e; background-color: #1d1f28; }"
		"QPushButton {"
		"  background-color: #262936; color: #eef0f6; border: 1px solid #383c4e;"
		"  border-radius: 5px; padding: 5px 11px; font-weight: 600;"
		"}"
		"QPushButton:hover { background-color: #313546; border-color: #4f7df3; }"
		"QPushButton:pressed { background-color: #1f222d; }"
		"QPushButton#primaryNextBtn {"
		"  background-color: #2563eb; border: 1px solid #3b82f6; color: #ffffff;"
		"  padding: 5px 16px;"
		"}"
		"QPushButton#primaryNextBtn:hover { background-color: #1d4ed8; }"
		"QPushButton#primaryNextBtn:pressed { background-color: #1e40af; }"
		"QListWidget {"
		"  background-color: #13141a; border: 1px solid #2a2d3a; border-radius: 6px;"
		"  padding: 6px; outline: none;"
		"}"
		"QListWidget::item {"
		"  background-color: #1e2029; border: 1px solid #2c2f3e; border-radius: 6px;"
		"  color: #d8dce8; padding: 4px; margin: 3px;"
		"}"
		"QListWidget::item:hover {"
		"  background-color: #262936; border-color: #4f7df3;"
		"}"
		"QListWidget::item:selected {"
		"  background-color: #1f2d27; border: 1px solid #2ecc71; color: #ffffff;"
		"}");

	auto *mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(10, 10, 10, 10);
	mainLayout->setSpacing(8);

	// Row 1: Target OBS Image Source selector
	auto *sourceRow = new QHBoxLayout();
	sourceRow->setSpacing(6);
	auto *targetLabel = new QLabel("Target Source:", this);
	targetLabel->setStyleSheet("font-weight: 600; color: #9aa3b8;");
	sourceCombo = new QComboBox(this);
	sourceCombo->setToolTip("Select the OBS Image Source to control");
	refreshBtn = new QPushButton("Refresh", this);
	refreshBtn->setToolTip("Refresh list of OBS Image Sources");
	sourceRow->addWidget(targetLabel);
	sourceRow->addWidget(sourceCombo, 1);
	sourceRow->addWidget(refreshBtn);
	mainLayout->addLayout(sourceRow);

	// Row 2: Folder button + Transition settings + Prev / Next controls
	auto *controlRow = new QHBoxLayout();
	controlRow->setSpacing(6);

	loadFolderBtn = new QPushButton("Open Folder...", this);

	transitionCombo = new QComboBox(this);
	transitionCombo->addItem("Dissolve");
	transitionCombo->addItem("Hard Cut");
	transitionCombo->setToolTip("Slide transition style");

	durationCombo = new QComboBox(this);
	durationCombo->addItem("300 ms", 300);
	durationCombo->addItem("500 ms", 500);
	durationCombo->addItem("800 ms", 800);
	durationCombo->addItem("1.2 s", 1200);
	durationCombo->setCurrentIndex(1);
	durationCombo->setToolTip("Dissolve duration");

	prevBtn = new QPushButton("Prev", this);
	nextBtn = new QPushButton("Next Slide", this);
	nextBtn->setObjectName("primaryNextBtn");

	controlRow->addWidget(loadFolderBtn);
	controlRow->addWidget(transitionCombo);
	controlRow->addWidget(durationCombo);
	controlRow->addStretch();
	controlRow->addWidget(prevBtn);
	controlRow->addWidget(nextBtn);
	mainLayout->addLayout(controlRow);

	// Row 3: Status bar
	statusLabel = new QLabel("No folder loaded — click Open Folder to load slides.", this);
	statusLabel->setStyleSheet(
		"background-color: #20222c; border: 1px solid #2e3140; border-radius: 5px;"
		"padding: 5px 9px; font-weight: 600; color: #b7c0d4;");
	mainLayout->addWidget(statusLabel);

	// Row 4: ProPresenter-style thumbnail grid
	slideList = new QListWidget(this);
	slideList->setViewMode(QListView::IconMode);
	slideList->setIconSize(QSize(180, 101));
	slideList->setGridSize(QSize(198, 138));
	slideList->setResizeMode(QListView::Adjust);
	slideList->setMovement(QListView::Static);
	slideList->setWrapping(true);
	slideList->setWordWrap(true);
	slideList->setSpacing(4);
	mainLayout->addWidget(slideList, 1);

	thumbTimer = new QTimer(this);
	thumbTimer->setInterval(10);

	transitionTimer = new QTimer(this);
	transitionTimer->setInterval(16);

	connect(refreshBtn, &QPushButton::clicked, this, &SlideDeckDock::refreshSources);
	connect(loadFolderBtn, &QPushButton::clicked, this, &SlideDeckDock::onLoadFolder);
	connect(transitionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
		this, &SlideDeckDock::onTransitionModeChanged);
	connect(prevBtn, &QPushButton::clicked, this, &SlideDeckDock::onPrevSlide);
	connect(nextBtn, &QPushButton::clicked, this, &SlideDeckDock::onNextSlide);
	connect(slideList, &QListWidget::itemClicked, this, &SlideDeckDock::onSlideClicked);
	connect(thumbTimer, &QTimer::timeout, this, &SlideDeckDock::loadNextThumbnailBatch);
	connect(transitionTimer, &QTimer::timeout, this, &SlideDeckDock::onTransitionTick);

	refreshSources();
}

SlideDeckDock::~SlideDeckDock()
{
	finishActiveTransition();
}

void SlideDeckDock::onTransitionModeChanged(int index)
{
	durationCombo->setEnabled(index == 0);
}

void SlideDeckDock::refreshSources()
{
	const QString previousSelection = sourceCombo->currentText();
	sourceCombo->clear();
	obs_enum_sources(enum_image_sources, sourceCombo);

	if (!previousSelection.isEmpty()) {
		const int idx = sourceCombo->findText(previousSelection);
		if (idx >= 0) {
			sourceCombo->setCurrentIndex(idx);
		}
	}
}

void SlideDeckDock::onLoadFolder()
{
	const QString folder = QFileDialog::getExistingDirectory(
		this, "Select Slideshow Image Folder");
	if (folder.isEmpty())
		return;

	finishActiveTransition();
	thumbTimer->stop();
	slideList->clear();
	slidePaths.clear();
	rawThumbnails.clear();
	currentIndex = -1;
	nextThumbToLoad = 0;
	currentLiveFilePath.clear();

	QDir dir(folder);
	const QStringList filters = {"*.png", "*.jpg", "*.jpeg", "*.webp", "*.bmp"};
	QStringList files = dir.entryList(filters, QDir::Files | QDir::Readable);

	// Natural sort so Slide 2 comes before Slide 10
	QCollator collator;
	collator.setNumericMode(true);
	collator.setCaseSensitivity(Qt::CaseInsensitive);
	std::sort(files.begin(), files.end(), collator);

	for (const QString &fileName : files) {
		slidePaths.append(dir.filePath(fileName));
	}

	const int count = static_cast<int>(slidePaths.size());
	rawThumbnails.resize(count);

	for (int i = 0; i < count; ++i) {
		const QFileInfo info(slidePaths[i]);
		auto *item = new QListWidgetItem(info.fileName());
		item->setIcon(renderSlideIcon(i));
		item->setToolTip(QString("Slide %1: %2").arg(i + 1).arg(info.fileName()));
		slideList->addItem(item);
	}

	if (count > 0) {
		statusLabel->setText(
			QString("Loaded %1 slides from \"%2\" — click any slide to project.")
				.arg(count)
				.arg(dir.dirName()));
		thumbTimer->start();
	} else {
		statusLabel->setText("No supported images found in that folder.");
	}
}

void SlideDeckDock::loadNextThumbnailBatch()
{
	const int total = static_cast<int>(slidePaths.size());
	const int batchSize = 6;
	int processed = 0;

	while (nextThumbToLoad < total && processed < batchSize) {
		QImageReader reader(slidePaths[nextThumbToLoad]);
		reader.setAutoTransform(true);

		const QSize origSize = reader.size();
		if (origSize.isValid()) {
			reader.setScaledSize(
				origSize.scaled(180, 101, Qt::KeepAspectRatio));
		} else {
			reader.setScaledSize(QSize(180, 101));
		}

		rawThumbnails[nextThumbToLoad] = reader.read();
		updateItemVisual(nextThumbToLoad);

		++nextThumbToLoad;
		++processed;
	}

	if (nextThumbToLoad >= total) {
		thumbTimer->stop();
	}
}

void SlideDeckDock::onPrevSlide()
{
	if (currentIndex > 0) {
		selectSlide(currentIndex - 1);
	}
}

void SlideDeckDock::onNextSlide()
{
	const int total = static_cast<int>(slidePaths.size());
	if (total == 0)
		return;

	const int target = (currentIndex < 0) ? 0 : currentIndex + 1;
	if (target < total) {
		selectSlide(target);
	}
}

void SlideDeckDock::onSlideClicked(QListWidgetItem *item)
{
	const int row = slideList->row(item);
	if (row >= 0) {
		selectSlide(row);
	}
}

void SlideDeckDock::selectSlide(int index)
{
	const int total = static_cast<int>(slidePaths.size());
	if (index < 0 || index >= total)
		return;

	const int prevCurrent = currentIndex;
	currentIndex = index;

	pushSlideToObsSource(slidePaths[currentIndex]);

	updateItemVisual(prevCurrent);
	updateItemVisual(currentIndex);

	slideList->setCurrentRow(currentIndex);
	slideList->scrollToItem(slideList->item(currentIndex));

	const QFileInfo info(slidePaths[currentIndex]);
	statusLabel->setText(
		QString("LIVE: Slide %1 of %2  —  %3")
			.arg(currentIndex + 1)
			.arg(total)
			.arg(info.fileName()));
}

void SlideDeckDock::updateItemVisual(int index)
{
	if (index < 0 || index >= slideList->count())
		return;

	QListWidgetItem *item = slideList->item(index);
	if (item) {
		item->setIcon(renderSlideIcon(index));
	}
}

QIcon SlideDeckDock::renderSlideIcon(int index) const
{
	constexpr int w = 180;
	constexpr int h = 101;

	QPixmap canvas(w, h);
	canvas.fill(QColor(20, 22, 29));

	QPainter painter(&canvas);
	painter.setRenderHint(QPainter::Antialiasing, true);

	if (index >= 0 && index < rawThumbnails.size() &&
	    !rawThumbnails[index].isNull()) {
		const QImage &img = rawThumbnails[index];
		const QSize scaled =
			img.size().scaled(w - 6, h - 6, Qt::KeepAspectRatio);
		const int x = (w - scaled.width()) / 2;
		const int y = (h - scaled.height()) / 2;
		painter.drawImage(QRect(x, y, scaled.width(), scaled.height()),
				  img);
	}

	const bool isCurrent = (index == currentIndex);

	if (isCurrent) {
		painter.setPen(QPen(QColor(46, 204, 113), 3));
		painter.drawRoundedRect(1, 1, w - 3, h - 3, 4, 4);

		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(46, 204, 113));
		painter.drawRoundedRect(6, 6, 40, 18, 4, 4);

		painter.setPen(QColor(12, 20, 15));
		QFont f = painter.font();
		f.setBold(true);
		f.setPointSize(8);
		painter.setFont(f);
		painter.drawText(QRect(6, 6, 40, 18), Qt::AlignCenter, "LIVE");
	} else {
		painter.setPen(QPen(QColor(48, 52, 68), 1));
		painter.drawRoundedRect(0, 0, w - 1, h - 1, 4, 4);
	}

	// Clean slide number pill in bottom-right
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(10, 12, 16, 195));
	painter.drawRoundedRect(w - 38, h - 22, 32, 16, 4, 4);

	painter.setPen(QColor(235, 238, 245));
	QFont numFont = painter.font();
	numFont.setBold(true);
	numFont.setPointSize(8);
	painter.setFont(numFont);
	painter.drawText(QRect(w - 38, h - 22, 32, 16), Qt::AlignCenter,
			 QString::number(index + 1));

	return QIcon(canvas);
}

void SlideDeckDock::finishActiveTransition()
{
	if (transitionTimer && transitionTimer->isActive()) {
		transitionTimer->stop();
	}

	if (overlayItem) {
		obs_sceneitem_remove(overlayItem);
		overlayItem = nullptr;
	}

	if (overlaySource && opacityFilter) {
		obs_source_filter_remove(overlaySource, opacityFilter);
	}

	if (opacityFilter) {
		obs_source_release(opacityFilter);
		opacityFilter = nullptr;
	}

	if (overlaySource) {
		obs_source_release(overlaySource);
		overlaySource = nullptr;
	}
}

void SlideDeckDock::pushSlideToObsSource(const QString &filePath)
{
	const QString sourceName = sourceCombo->currentText();
	if (sourceName.isEmpty())
		return;

	finishActiveTransition();

	obs_source_t *targetSource =
		obs_get_source_by_name(sourceName.toUtf8().constData());
	if (!targetSource)
		return;

	const bool useDissolve = (transitionCombo->currentIndex() == 0) &&
				 !currentLiveFilePath.isEmpty() &&
				 (currentLiveFilePath != filePath);

	if (useDissolve) {
		obs_source_t *sceneSource =
			obs_frontend_preview_program_mode_active()
				? obs_frontend_get_current_preview_scene()
				: obs_frontend_get_current_scene();

		if (sceneSource) {
			obs_scene_t *rootScene = obs_scene_from_source(sceneSource);
			obs_sceneitem_t *targetItem =
				rootScene
					? obs_scene_find_source_recursive(
						  rootScene,
						  sourceName.toUtf8().constData())
					: nullptr;

			if (targetItem) {
				obs_scene_t *itemScene =
					obs_sceneitem_get_scene(targetItem);

				obs_data_t *overlaySettings = obs_data_create();
				obs_data_set_string(
					overlaySettings, "file",
					currentLiveFilePath.toUtf8().constData());
				overlaySource = obs_source_create_private(
					"image_source",
					"Slide Deck Dissolve Overlay",
					overlaySettings);
				obs_data_release(overlaySettings);

				if (overlaySource && itemScene) {
					overlayItem = obs_scene_add(
						itemScene, overlaySource);
				}

				if (overlayItem) {
					struct obs_transform_info info = {};
					obs_sceneitem_get_info2(targetItem, &info);
					obs_sceneitem_set_info2(overlayItem, &info);

					struct obs_sceneitem_crop crop = {};
					obs_sceneitem_get_crop(targetItem, &crop);
					obs_sceneitem_set_crop(overlayItem, &crop);

					const int targetPos =
						obs_sceneitem_get_order_position(
							targetItem);
					obs_sceneitem_set_order_position(
						overlayItem, targetPos + 1);

					obs_data_t *filterSettings =
						obs_data_create();
					obs_data_set_double(filterSettings,
							    "opacity", 1.0);
					opacityFilter = obs_source_create_private(
						"color_filter_v2",
						"Slide Deck Dissolve Opacity",
						filterSettings);
					obs_data_release(filterSettings);

					if (opacityFilter) {
						obs_source_filter_add(
							overlaySource,
							opacityFilter);
					}
				} else {
					finishActiveTransition();
				}
			}

			obs_source_release(sceneSource);
		}
	}

	// Update the underlying target Image Source to the new slide
	obs_data_t *settings = obs_source_get_settings(targetSource);
	obs_data_set_string(settings, "file", filePath.toUtf8().constData());
	obs_source_update(targetSource, settings);
	obs_data_release(settings);
	obs_source_release(targetSource);

	currentLiveFilePath = filePath;

	if (overlayItem && opacityFilter) {
		transitionElapsedMs = 0;
		transitionDurationMs = durationCombo->currentData().toInt();
		if (transitionDurationMs <= 0) {
			transitionDurationMs = 500;
		}
		transitionTimer->start();
	}
}

void SlideDeckDock::onTransitionTick()
{
	if (!overlayItem || !opacityFilter) {
		finishActiveTransition();
		return;
	}

	transitionElapsedMs += 16;
	const double t = qBound(
		0.0,
		static_cast<double>(transitionElapsedMs) / transitionDurationMs,
		1.0);

	// Smooth ease-in-out curve for optical crossfade
	const double eased = t * t * (3.0 - 2.0 * t);
	const double alpha = 1.0 - eased;

	obs_data_t *filterSettings = obs_source_get_settings(opacityFilter);
	obs_data_set_double(filterSettings, "opacity", alpha);
	obs_source_update(opacityFilter, filterSettings);
	obs_data_release(filterSettings);

	if (t >= 1.0) {
		finishActiveTransition();
	}
}

extern "C" void slide_deck_dock_init(void)
{
	g_dock = new SlideDeckDock();
	obs_frontend_add_dock_by_id("obs_slide_deck_dock", "Slide Deck", g_dock);
	obs_frontend_add_event_callback(on_frontend_event, nullptr);
}

extern "C" void slide_deck_dock_destroy(void)
{
	obs_frontend_remove_event_callback(on_frontend_event, nullptr);
	obs_frontend_remove_dock("obs_slide_deck_dock");
	g_dock = nullptr;
}
