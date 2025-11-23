QT       += core gui widgets

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++17

# FFmpeg配置
win32 {
    # FFmpeg头文件路径
    INCLUDEPATH += "C:/Program Files/ffmpeg-master-latest-win64-gpl-shared/include"

    # FFmpeg库文件路径
    LIBS += -L"C:/Program Files/ffmpeg-master-latest-win64-gpl-shared/lib"

    # FFmpeg库文件
    LIBS += -lavcodec
    LIBS += -lavformat
    LIBS += -lavutil
    LIBS += -lswscale
    LIBS += -lswresample

    # Windows多媒体库
    LIBS += -lwinmm
}

SOURCES += \
    main.cpp \
    mainwindow.cpp

HEADERS += \
    mainwindow.h

FORMS += \
    mainwindow.ui
