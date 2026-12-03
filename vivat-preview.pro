QT += core gui qml quick quickcontrols2 dbus

CONFIG += c++17 release link_pkgconfig
PKGCONFIG += poppler-qt6
LIBS += -lz
TARGET = vivat-preview
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/cli.h \
    src/filepicker.h \
    src/imageops.h \
    src/inspector.h \
    src/markup.h \
    src/pdfdocument.h \
    src/portalfilepicker.h \
    src/presetstore.h \
    src/printrenderer.h \
    src/projectfile.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/backend.cpp \
    src/cli.cpp \
    src/imageops.cpp \
    src/inspector.cpp \
    src/main.cpp \
    src/markup.cpp \
    src/pdfdocument.cpp \
    src/portalfilepicker.cpp \
    src/presetstore.cpp \
    src/printrenderer.cpp \
    src/projectfile.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
