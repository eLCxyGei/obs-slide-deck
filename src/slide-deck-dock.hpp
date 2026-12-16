#pragma once

#ifdef __cplusplus
#include <obs.h>

#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QStringList>
#include <QTimer>
#include <QVector>
#include <QWidget>

class SlideDeckDock : public QWidget {
	Q_OBJECT

public:
	explicit SlideDeckDock(QWidget *parent = nullptr);
	~SlideDeckDock() override;
	void refreshSources();

private slots:
	void onLoadFolder();
	void onPrevSlide();
	void onNextSlide();
	void onSlideClicked(QListWidgetItem *item);
	void onTransitionModeChanged(int index);
	void loadNextThumbnailBatch();
	void onTransitionTick();

private:
	void selectSlide(int index);
	void updateItemVisual(int index);
	QIcon renderSlideIcon(int index) const;
	void pushSlideToObsSource(const QString &filePath);
	void finishActiveTransition();

	QComboBox *sourceCombo = nullptr;
	QPushButton *refreshBtn = nullptr;
	QPushButton *loadFolderBtn = nullptr;
	QComboBox *transitionCombo = nullptr;
	QComboBox *durationCombo = nullptr;
	QPushButton *prevBtn = nullptr;
	QPushButton *nextBtn = nullptr;
	QLabel *statusLabel = nullptr;
	QListWidget *slideList = nullptr;

	QStringList slidePaths;
	QVector<QImage> rawThumbnails;
	QTimer *thumbTimer = nullptr;
	int nextThumbToLoad = 0;
	int currentIndex = -1;
	QString currentLiveFilePath;

	QTimer *transitionTimer = nullptr;
	obs_source_t *overlaySource = nullptr;
	obs_source_t *opacityFilter = nullptr;
	obs_sceneitem_t *overlayItem = nullptr;
	int transitionElapsedMs = 0;
	int transitionDurationMs = 500;
};

extern "C" {
#endif

void slide_deck_dock_init(void);
void slide_deck_dock_destroy(void);

#ifdef __cplusplus
}
#endif
