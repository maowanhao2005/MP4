#include "mainwindow.h"
#include <QPainter>
#include <QTime>
#include <QDebug>

VideoWidget::VideoWidget(QWidget *parent)
    : QWidget(parent)
{
    setMinimumSize(320, 240);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void VideoWidget::displayFrame(const QImage &image)
{
    m_currentFrame = image;
    update();
}

void VideoWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);

    if (!m_currentFrame.isNull()) {
        QImage scaledImage = m_currentFrame.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        int x = (width() - scaledImage.width()) / 2;
        int y = (height() - scaledImage.height()) / 2;
        painter.fillRect(rect(), Qt::black);
        painter.drawImage(x, y, scaledImage);
    } else {
        painter.fillRect(rect(), Qt::black);
        painter.setPen(Qt::white);
        painter.drawText(rect(), Qt::AlignCenter, "请打开视频文件");
    }
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , videoWidget(new VideoWidget(this))
    , playTimer(new QTimer(this))
    , formatContext(nullptr)
    , videoCodecContext(nullptr)
    , videoStreamIndex(-1)
    , audioStreamIndex(-1)
    , swsContext(nullptr)
    , isPlaying(false)
    , isPaused(false)
    , currentPosition(0)
    , totalDuration(0)
    , playbackRate(1.0)
    , frameRate(30.0)
{
    qDebug() << "初始化播放器...";

    if (!initFFmpeg()) {
        QMessageBox::critical(this, "错误", "FFmpeg初始化失败！");
    }

    setupUI();
    setupConnections();

    setWindowTitle("Qt FFmpeg 视频播放器");
    resize(800, 600);
}

MainWindow::~MainWindow()
{
    cleanupFFmpeg();
}

bool MainWindow::initFFmpeg()
{
    avformat_network_init();
    qDebug() << "FFmpeg初始化成功";
    return true;
}

void MainWindow::cleanupFFmpeg()
{
    qDebug() << "清理FFmpeg资源";

    if (swsContext) {
        sws_freeContext(swsContext);
        swsContext = nullptr;
    }

    if (videoCodecContext) {
        avcodec_free_context(&videoCodecContext);
    }

    if (formatContext) {
        avformat_close_input(&formatContext);
    }
}

void MainWindow::setupUI()
{
    QWidget *centralWidget = new QWidget(this);
    setCentralWidget(centralWidget);

    QVBoxLayout *mainLayout = new QVBoxLayout(centralWidget);
    mainLayout->addWidget(videoWidget);

    statusLabel = new QLabel("就绪", this);
    mainLayout->addWidget(statusLabel);

    QHBoxLayout *controlLayout = new QHBoxLayout();

    openButton = new QPushButton("打开文件", this);
    playButton = new QPushButton("播放", this);
    pauseButton = new QPushButton("暂停", this);
    stopButton = new QPushButton("停止", this);
    forwardButton = new QPushButton("前进10s", this);
    backwardButton = new QPushButton("后退10s", this);
    speedButton = new QPushButton("1.0x", this);

    positionSlider = new QSlider(Qt::Horizontal, this);
    positionSlider->setRange(0, 100);

    volumeSlider = new QSlider(Qt::Horizontal, this);
    volumeSlider->setRange(0, 100);
    volumeSlider->setValue(80);

    volumeLabel = new QLabel("音量:", this);
    timeLabel = new QLabel("00:00 / 00:00", this);

    controlLayout->addWidget(openButton);
    controlLayout->addWidget(playButton);
    controlLayout->addWidget(pauseButton);
    controlLayout->addWidget(stopButton);
    controlLayout->addWidget(backwardButton);
    controlLayout->addWidget(forwardButton);
    controlLayout->addWidget(speedButton);
    controlLayout->addWidget(volumeLabel);
    controlLayout->addWidget(volumeSlider);
    controlLayout->addWidget(timeLabel);

    mainLayout->addWidget(positionSlider);
    mainLayout->addLayout(controlLayout);

    updatePlaybackControls();
}

void MainWindow::setupConnections()
{
    connect(openButton, &QPushButton::clicked, this, &MainWindow::openFile);
    connect(playButton, &QPushButton::clicked, this, &MainWindow::play);
    connect(pauseButton, &QPushButton::clicked, this, &MainWindow::pause);
    connect(stopButton, &QPushButton::clicked, this, &MainWindow::stop);
    connect(forwardButton, &QPushButton::clicked, this, &MainWindow::seekForward);
    connect(backwardButton, &QPushButton::clicked, this, &MainWindow::seekBackward);

    connect(playTimer, &QTimer::timeout, this, &MainWindow::updateVideo);
    connect(positionSlider, &QSlider::sliderMoved, this, &MainWindow::seek);
    connect(volumeSlider, &QSlider::valueChanged, this, &MainWindow::setVolume);

    connect(speedButton, &QPushButton::clicked, [this]() {
        QMenu menu(this);
        menu.addAction("0.5x", [this]() { setPlaybackRate(0.5); });
        menu.addAction("1.0x", [this]() { setPlaybackRate(1.0); });
        menu.addAction("1.5x", [this]() { setPlaybackRate(1.5); });
        menu.addAction("2.0x", [this]() { setPlaybackRate(2.0); });
        menu.exec(speedButton->mapToGlobal(QPoint(0, speedButton->height())));
    });
}

void MainWindow::openFile()
{
    QString fileName = QFileDialog::getOpenFileName(this,
                                                    "打开视频文件",
                                                    "",
                                                    "视频文件 (*.mp4 *.avi *.mkv *.mov *.wmv *.flv);;所有文件 (*.*)");

    if (!fileName.isEmpty()) {
        qDebug() << "打开文件:" << fileName;
        if (loadVideoFile(fileName)) {
            play();
        } else {
            QMessageBox::critical(this, "错误", "无法打开或解码视频文件！");
        }
    }
}

bool MainWindow::loadVideoFile(const QString &filename)
{
    cleanupFFmpeg();

    qDebug() << "加载视频文件...";

    // 打开视频文件
    if (avformat_open_input(&formatContext, filename.toLocal8Bit().data(), nullptr, nullptr) != 0) {
        qDebug() << "无法打开文件";
        return false;
    }

    // 获取流信息
    if (avformat_find_stream_info(formatContext, nullptr) < 0) {
        qDebug() << "无法获取流信息";
        avformat_close_input(&formatContext);
        return false;
    }

    // 查找视频流
    videoStreamIndex = -1;
    audioStreamIndex = -1;

    for (unsigned int i = 0; i < formatContext->nb_streams; i++) {
        AVCodecParameters *codecParams = formatContext->streams[i]->codecpar;

        if (codecParams->codec_type == AVMEDIA_TYPE_VIDEO && videoStreamIndex == -1) {
            videoStreamIndex = i;
            qDebug() << "找到视频流:" << i;

            // 计算帧率
            AVRational frame_rate = formatContext->streams[i]->avg_frame_rate;
            if (frame_rate.den != 0) {
                frameRate = (double)frame_rate.num / frame_rate.den;
                qDebug() << "视频帧率:" << frameRate << "fps";
            }
        } else if (codecParams->codec_type == AVMEDIA_TYPE_AUDIO && audioStreamIndex == -1) {
            audioStreamIndex = i;
            qDebug() << "找到音频流:" << i;
        }
    }

    if (videoStreamIndex == -1) {
        qDebug() << "未找到视频流";
        avformat_close_input(&formatContext);
        return false;
    }

    // 初始化视频解码器
    AVCodecParameters *videoCodecParams = formatContext->streams[videoStreamIndex]->codecpar;
    const AVCodec *videoCodec = avcodec_find_decoder(videoCodecParams->codec_id);

    if (!videoCodec) {
        qDebug() << "找不到视频解码器";
        avformat_close_input(&formatContext);
        return false;
    }

    videoCodecContext = avcodec_alloc_context3(videoCodec);
    if (avcodec_parameters_to_context(videoCodecContext, videoCodecParams) < 0) {
        qDebug() << "无法创建视频解码器上下文";
        avformat_close_input(&formatContext);
        return false;
    }

    if (avcodec_open2(videoCodecContext, videoCodec, nullptr) < 0) {
        qDebug() << "无法打开视频解码器";
        avcodec_free_context(&videoCodecContext);
        avformat_close_input(&formatContext);
        return false;
    }

    qDebug() << "视频解码器初始化成功，分辨率:" << videoCodecContext->width << "x" << videoCodecContext->height;

    // 创建图像转换上下文
    swsContext = sws_getContext(
        videoCodecContext->width, videoCodecContext->height, videoCodecContext->pix_fmt,
        videoCodecContext->width, videoCodecContext->height, AV_PIX_FMT_RGB32,
        SWS_BILINEAR, nullptr, nullptr, nullptr
        );

    if (!swsContext) {
        qDebug() << "无法创建图像转换上下文";
        avcodec_free_context(&videoCodecContext);
        avformat_close_input(&formatContext);
        return false;
    }

    // 获取视频时长
    if (formatContext->duration != AV_NOPTS_VALUE) {
        totalDuration = formatContext->duration / 1000;
        qDebug() << "视频时长:" << totalDuration << "ms";
    } else {
        totalDuration = 0;
        qDebug() << "无法获取视频时长";
    }

    positionSlider->setRange(0, totalDuration);
    updatePlaybackControls();

    QString statusText = QString("已加载: %1 | 分辨率: %2x%3 | 帧率: %4 fps")
                             .arg(filename.split("/").last())
                             .arg(videoCodecContext->width)
                             .arg(videoCodecContext->height)
                             .arg(frameRate, 0, 'f', 2);

    if (audioStreamIndex != -1) {
        statusText += " | 音频: 有(暂未启用)";
    } else {
        statusText += " | 音频: 无";
    }

    statusLabel->setText(statusText);

    qDebug() << "视频文件加载成功";
    return true;
}

bool MainWindow::decodeVideoFrame()
{
    if (videoStreamIndex == -1) return false;

    AVPacket packet;
    AVFrame *frame = av_frame_alloc();
    bool frameDecoded = false;
    int ret;

    while ((ret = av_read_frame(formatContext, &packet)) >= 0) {
        if (packet.stream_index == videoStreamIndex) {
            if (avcodec_send_packet(videoCodecContext, &packet) == 0) {
                while (avcodec_receive_frame(videoCodecContext, frame) == 0) {
                    // 成功解码一帧
                    QImage image = convertFrameToImage(frame);
                    if (!image.isNull()) {
                        videoWidget->displayFrame(image);
                        frameDecoded = true;

                        // 更新当前时间戳
                        if (frame->pts != AV_NOPTS_VALUE) {
                            currentPosition = av_rescale_q(frame->pts,
                                                           formatContext->streams[videoStreamIndex]->time_base,
                                                           AV_TIME_BASE_Q) / 1000;
                        }
                    }
                    av_frame_unref(frame);

                    if (frameDecoded) {
                        av_packet_unref(&packet);
                        av_frame_free(&frame);
                        return true;
                    }
                }
            }
        }
        av_packet_unref(&packet);

        if (frameDecoded) {
            break;
        }
    }

    av_frame_free(&frame);

    if (ret < 0) {
        // 文件结束或读取错误
        qDebug() << "视频文件读取结束或错误:" << ret;
        return false;
    }

    return frameDecoded;
}

QImage MainWindow::convertFrameToImage(AVFrame *frame)
{
    if (!frame || !swsContext) {
        qDebug() << "无效的帧或转换上下文";
        return QImage();
    }

    // 分配RGB32帧
    AVFrame *rgbFrame = av_frame_alloc();
    if (!rgbFrame) {
        qDebug() << "无法分配RGB帧";
        return QImage();
    }

    int bufferSize = av_image_get_buffer_size(AV_PIX_FMT_RGB32, frame->width, frame->height, 1);
    uint8_t *buffer = (uint8_t*)av_malloc(bufferSize);
    if (!buffer) {
        qDebug() << "无法分配图像缓冲区";
        av_frame_free(&rgbFrame);
        return QImage();
    }

    if (av_image_fill_arrays(rgbFrame->data, rgbFrame->linesize, buffer,
                             AV_PIX_FMT_RGB32, frame->width, frame->height, 1) < 0) {
        qDebug() << "无法填充图像数据";
        av_free(buffer);
        av_frame_free(&rgbFrame);
        return QImage();
    }

    // 转换格式
    int result = sws_scale(swsContext, frame->data, frame->linesize, 0,
                           frame->height, rgbFrame->data, rgbFrame->linesize);

    if (result <= 0) {
        qDebug() << "图像转换失败";
        av_free(buffer);
        av_frame_free(&rgbFrame);
        return QImage();
    }

    // 创建QImage
    QImage image(rgbFrame->data[0], frame->width, frame->height,
                 rgbFrame->linesize[0], QImage::Format_RGB32);

    QImage resultImage = image.copy();

    // 清理
    av_free(buffer);
    av_frame_free(&rgbFrame);

    return resultImage;
}

void MainWindow::updatePlaybackControls()
{
    bool hasVideo = (videoStreamIndex != -1);
    playButton->setEnabled(hasVideo);
    pauseButton->setEnabled(hasVideo);
    stopButton->setEnabled(hasVideo);
    forwardButton->setEnabled(hasVideo);
    backwardButton->setEnabled(hasVideo);
    speedButton->setEnabled(hasVideo);
    positionSlider->setEnabled(hasVideo);
}

bool MainWindow::seekToPosition(qint64 position)
{
    if (!formatContext || videoStreamIndex == -1) return false;

    // 清除解码器缓冲区
    avcodec_flush_buffers(videoCodecContext);

    // 跳转到指定位置
    int64_t target_pts = av_rescale_q(position * 1000, AV_TIME_BASE_Q,
                                      formatContext->streams[videoStreamIndex]->time_base);

    if (av_seek_frame(formatContext, videoStreamIndex, target_pts, AVSEEK_FLAG_BACKWARD) < 0) {
        qDebug() << "跳转失败";
        return false;
    }

    currentPosition = position;
    positionSlider->setValue(currentPosition);
    updateTimeDisplay();

    // 解码一帧以更新显示
    decodeVideoFrame();

    qDebug() << "成功跳转到:" << position << "ms";
    return true;
}

void MainWindow::play()
{
    if (!formatContext) {
        QMessageBox::warning(this, "警告", "请先打开视频文件！");
        return;
    }

    qDebug() << "开始播放";
    isPlaying = true;
    isPaused = false;

    // 根据帧率设置定时器间隔
    int interval = (frameRate > 0) ? qMax(1, (int)(1000 / frameRate)) : 33;
    playTimer->start(interval);

    statusLabel->setText("播放中...");
}

void MainWindow::pause()
{
    isPaused = !isPaused;
    if (isPaused) {
        qDebug() << "暂停播放";
        playTimer->stop();
        statusLabel->setText("已暂停");
    } else {
        qDebug() << "继续播放";
        int interval = (frameRate > 0) ? qMax(1, (int)(1000 / frameRate)) : 33;
        playTimer->start(interval);
        statusLabel->setText("播放中...");
    }
}

void MainWindow::stop()
{
    qDebug() << "停止播放";
    isPlaying = false;
    isPaused = false;
    playTimer->stop();

    currentPosition = 0;
    positionSlider->setValue(0);
    timeLabel->setText("00:00 / 00:00");
    videoWidget->displayFrame(QImage());
    statusLabel->setText("已停止");

    // 重置播放位置
    if (formatContext) {
        seekToPosition(0);
    }
}

void MainWindow::seekForward()
{
    if (!formatContext) return;

    qint64 newPosition = qMin(totalDuration, currentPosition + 10000);
    seekToPosition(newPosition);
}

void MainWindow::seekBackward()
{
    if (!formatContext) return;

    qint64 newPosition = qMax(0LL, currentPosition - 10000);
    seekToPosition(newPosition);
}

void MainWindow::setPlaybackRate(double rate)
{
    playbackRate = rate;
    speedButton->setText(QString("%1x").arg(rate));

    // 根据播放速率调整定时器间隔
    if (isPlaying && !isPaused) {
        int baseInterval = (frameRate > 0) ? qMax(1, (int)(1000 / frameRate)) : 33;
        int actualInterval = qMax(1, (int)(baseInterval / playbackRate));
        playTimer->setInterval(actualInterval);
    }

    qDebug() << "设置播放速率:" << rate;
}

void MainWindow::setVolume(int volume)
{
    // 音量控制占位
    qDebug() << "设置音量:" << volume;
}

void MainWindow::updateVideo()
{
    if (!isPlaying || isPaused || !formatContext) return;

    // 解码视频帧
    if (decodeVideoFrame()) {
        positionSlider->setValue(currentPosition);
        updateTimeDisplay();

        if (currentPosition >= totalDuration) {
            qDebug() << "视频播放完成";
            stop();
            QMessageBox::information(this, "提示", "视频播放完成！");
            return;
        }
    } else {
        // 解码失败或文件结束
        qDebug() << "视频解码结束";
        stop();
        QMessageBox::information(this, "提示", "视频播放完成！");
    }
}

void MainWindow::seek(int position)
{
    seekToPosition(position);
}

void MainWindow::updateTimeDisplay()
{
    QTime currentTime(0, 0, 0, 0);
    currentTime = currentTime.addMSecs(currentPosition);

    QTime totalTime(0, 0, 0, 0);
    totalTime = totalTime.addMSecs(totalDuration);

    QString format = "mm:ss";
    if (totalDuration > 3600000) {
        format = "hh:mm:ss";
    }

    timeLabel->setText(currentTime.toString(format) + " / " + totalTime.toString(format));
}
