#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSlider>
#include <QPushButton>
#include <QLabel>
#include <QTimer>
#include <QImage>
#include <QBoxLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QMenu>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
#include <libavutil/avutil.h>
#include <libavutil/imgutils.h>
}

class VideoWidget : public QWidget
{
    Q_OBJECT

public:
    explicit VideoWidget(QWidget *parent = nullptr);
    void displayFrame(const QImage &image);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QImage m_currentFrame;
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void openFile();
    void play();
    void pause();
    void stop();
    void seekForward();
    void seekBackward();
    void setPlaybackRate(double rate);
    void setVolume(int volume);
    void updateVideo();
    void seek(int position);
    void updateTimeDisplay();

private:
    void setupUI();
    void setupConnections();
    bool initFFmpeg();
    void cleanupFFmpeg();
    bool loadVideoFile(const QString &filename);
    bool decodeVideoFrame();
    bool seekToPosition(qint64 position);
    QImage convertFrameToImage(AVFrame *frame);
    void updatePlaybackControls();

    VideoWidget *videoWidget;
    QTimer *playTimer;

    // FFmpeg变量
    AVFormatContext *formatContext;
    AVCodecContext *videoCodecContext;
    int videoStreamIndex;
    int audioStreamIndex;
    SwsContext *swsContext;

    // 播放状态
    bool isPlaying;
    bool isPaused;
    qint64 currentPosition;
    qint64 totalDuration;
    double playbackRate;
    double frameRate;

    // 控件
    QPushButton *openButton;
    QPushButton *playButton;
    QPushButton *pauseButton;
    QPushButton *stopButton;
    QPushButton *forwardButton;
    QPushButton *backwardButton;
    QPushButton *speedButton;

    QSlider *positionSlider;
    QSlider *volumeSlider;

    QLabel *timeLabel;
    QLabel *volumeLabel;
    QLabel *statusLabel;
};

#endif // MAINWINDOW_H
