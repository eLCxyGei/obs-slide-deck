#pragma once

#ifdef __cplusplus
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
	void refreshSources();

private slots:
	void onLoadFolder();
	void onPrevSlide();
	void onNextSlide();
	void onSlideClicked(QListWidgetItem *item);
	void loadNextThumbnailBatch();

private:
	void selectSlide(int index);
	void updateItemVisual(int index);
	QIcon renderSlideIcon(int index) const;
	void pushSlideToObsSource(const QString &filePath);

	QComboBox *sourceCombo = nullptr;
	QPushButton *refreshBtn = nullptr;
	QPushButton *loadFolderBtn = nullptr;
	QPushButton *prevBtn = nullptr;
	QPushButton *nextBtn = nullptr;
	QLabel *statusLabel = nullptr;
	QListWidget *slideList = nullptr;

	QStringList slidePaths;
	QVector<QImage> rawThumbnails;
	QTimer *thumbTimer = nullptr;
	int nextThumbToLoad = 0;
	int currentIndex = -1;
};

extern "C" {
#endif

void slide_deck_dock_init(void);
void slide_deck_dock_destroy(void);

#ifdef __cplusplus
}
#endif
