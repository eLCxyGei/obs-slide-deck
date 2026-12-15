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
	auto *mainLayout = new QVBoxLayout(this);
	mainLayout->setContentsMargins(8, 8, 8, 8);
	mainLayout->setSpacing(6);

	// Top row: Target OBS Image Source picker
	auto *sourceRow = new QHBoxLayout();
	sourceCombo = new QComboBox(this);
	sourceCombo->setToolTip("Select the OBS Image Source to control");
	refreshBtn = new QPushButton("Refresh", this);
	refreshBtn->setToolTip("Refresh list of OBS Image Sources");
	sourceRow->addWidget(new QLabel("Target:", this));
	sourceRow->addWidget(sourceCombo, 1);
	sourceRow->addWidget(refreshBtn);
	mainLayout->addLayout(sourceRow);

	// Second row: Folder loader + Prev / Next controls
	auto *controlRow = new QHBoxLayout();
	loadFolderBtn = new QPushButton("Load Folder...", this);
	prevBtn = new QPushButton("Prev", this);
	nextBtn = new QPushButton("Next", this);
	controlRow->addWidget(loadFolderBtn);
	controlRow->addStretch();
	controlRow->addWidget(prevBtn);
	controlRow->addWidget(nextBtn);
	mainLayout->addLayout(controlRow);

	// Status indicator bar
	statusLabel = new QLabel("Load a folder of slides to begin.", this);
	statusLabel->setStyleSheet("font-weight: bold; padding: 2px 0;");
	mainLayout->addWidget(statusLabel);

	// Thumbnail grid (ProPresenter style)
	slideList = new QListWidget(this);
	slideList->setViewMode(QListView::IconMode);
	slideList->setIconSize(QSize(160, 90));
	slideList->setGridSize(QSize(176, 124));
	slideList->setResizeMode(QListView::Adjust);
	slideList->setMovement(QListView::Static);
	slideList->setWrapping(true);
	slideList->setWordWrap(true);
	slideList->setSpacing(4);
	mainLayout->addWidget(slideList, 1);

	thumbTimer = new QTimer(this);
	thumbTimer->setInterval(10);

	connect(refreshBtn, &QPushButton::clicked, this, &SlideDeckDock::refreshSources);
	connect(loadFolderBtn, &QPushButton::clicked, this, &SlideDeckDock::onLoadFolder);
	connect(prevBtn, &QPushButton::clicked, this, &SlideDeckDock::onPrevSlide);
	connect(nextBtn, &QPushButton::clicked, this, &SlideDeckDock::onNextSlide);
	connect(slideList, &QListWidget::itemClicked, this, &SlideDeckDock::onSlideClicked);
	connect(thumbTimer, &QTimer::timeout, this, &SlideDeckDock::loadNextThumbnailBatch);

	refreshSources();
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

	thumbTimer->stop();
	slideList->clear();
	slidePaths.clear();
	rawThumbnails.clear();
	currentIndex = -1;
	nextThumbToLoad = 0;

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
		auto *item = new QListWidgetItem(
			QString("#%1 %2").arg(i + 1).arg(info.fileName()));
		item->setIcon(renderSlideIcon(i));
		item->setToolTip(info.fileName());
		slideList->addItem(item);
	}

	if (count > 0) {
		statusLabel->setText(
			QString("Loaded %1 slides | Next: #1").arg(count));
		updateItemVisual(0); // Highlight Slide #1 as NEXT before going live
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
				origSize.scaled(160, 90, Qt::KeepAspectRatio));
		} else {
			reader.setScaledSize(QSize(160, 90));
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
	const int prevNext = (currentIndex < 0) ? 0 : currentIndex + 1;

	currentIndex = index;
	const int newNext = currentIndex + 1;

	pushSlideToObsSource(slidePaths[currentIndex]);

	updateItemVisual(prevCurrent);
	updateItemVisual(prevNext);
	updateItemVisual(currentIndex);
	updateItemVisual(newNext);

	slideList->setCurrentRow(currentIndex);
	if (newNext < total) {
		slideList->scrollToItem(slideList->item(newNext));
		statusLabel->setText(
			QString("Active: #%1  |  Next: #%2")
				.arg(currentIndex + 1)
				.arg(newNext + 1));
	} else {
		statusLabel->setText(
			QString("Active: #%1  |  End of Slideshow")
				.arg(currentIndex + 1));
	}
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
	QPixmap canvas(160, 90);
	canvas.fill(QColor(28, 28, 34));

	QPainter painter(&canvas);
	painter.setRenderHint(QPainter::Antialiasing, true);

	if (index >= 0 && index < rawThumbnails.size() &&
	    !rawThumbnails[index].isNull()) {
		const QImage &img = rawThumbnails[index];
		const QSize scaled =
			img.size().scaled(152, 82, Qt::KeepAspectRatio);
		const int x = (160 - scaled.width()) / 2;
		const int y = (90 - scaled.height()) / 2;
		painter.drawImage(QRect(x, y, scaled.width(), scaled.height()),
				  img);
	}

	const bool isCurrent = (index == currentIndex);
	const bool isNext = (currentIndex < 0 && index == 0) ||
			    (currentIndex >= 0 && index == currentIndex + 1);

	if (isCurrent) {
		painter.setPen(QPen(QColor(46, 204, 113), 4));
		painter.drawRect(2, 2, 156, 86);

		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(46, 204, 113));
		painter.drawRoundedRect(6, 6, 44, 18, 4, 4);

		painter.setPen(Qt::black);
		QFont f = painter.font();
		f.setBold(true);
		f.setPointSize(8);
		painter.setFont(f);
		painter.drawText(QRect(6, 6, 44, 18), Qt::AlignCenter, "ACTIVE");
	} else if (isNext) {
		painter.setPen(QPen(QColor(243, 156, 18), 4));
		painter.drawRect(2, 2, 156, 86);

		painter.setPen(Qt::NoPen);
		painter.setBrush(QColor(243, 156, 18));
		painter.drawRoundedRect(6, 6, 42, 18, 4, 4);

		painter.setPen(Qt::black);
		QFont f = painter.font();
		f.setBold(true);
		f.setPointSize(8);
		painter.setFont(f);
		painter.drawText(QRect(6, 6, 42, 18), Qt::AlignCenter, "NEXT");
	}

	// Slide number badge in bottom-right
	painter.setPen(Qt::NoPen);
	painter.setBrush(QColor(0, 0, 0, 180));
	painter.drawRoundedRect(122, 68, 32, 16, 3, 3);
	painter.setPen(Qt::white);
	QFont numFont = painter.font();
	numFont.setBold(true);
	numFont.setPointSize(8);
	painter.setFont(numFont);
	painter.drawText(QRect(122, 68, 32, 16), Qt::AlignCenter,
			 QString("#%1").arg(index + 1));

	return QIcon(canvas);
}

void SlideDeckDock::pushSlideToObsSource(const QString &filePath)
{
	const QString sourceName = sourceCombo->currentText();
	if (sourceName.isEmpty())
		return;

	obs_source_t *source =
		obs_get_source_by_name(sourceName.toUtf8().constData());
	if (!source)
		return;

	obs_data_t *settings = obs_source_get_settings(source);
	obs_data_set_string(settings, "file", filePath.toUtf8().constData());
	obs_source_update(source, settings);
	obs_data_release(settings);
	obs_source_release(source);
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
