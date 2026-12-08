QT += core gui qml quick quickcontrols2
CONFIG += c++17 release
TARGET = grabba
TEMPLATE = app
win32: RC_ICONS = packaging/windows/grabba.ico
HEADERS += \
    src/backend.h \
    src/cli.h \
    src/settings.h \
    src/theme.h \
    src/translator.h
SOURCES += \
    src/main.cpp \
    src/cli.cpp \
    src/backend.cpp \
    src/settings.cpp \
    src/theme.cpp \
    src/translator.cpp
RESOURCES += src/resources.qrc
