QT += core gui qml quick quickcontrols2 testlib
CONFIG += c++17 testcase
TARGET = ui_tests
TEMPLATE = app
INCLUDEPATH += ../src
HEADERS += ../src/backend.h ../src/theme.h ../src/translator.h
SOURCES += ui_tests.cpp ../src/backend.cpp ../src/settings.cpp ../src/theme.cpp ../src/translator.cpp
RESOURCES += ../src/resources.qrc
