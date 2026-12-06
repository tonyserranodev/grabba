QT += core gui qml quick quickcontrols2 testlib
CONFIG += c++17 testcase
TARGET = grabba_tests
TEMPLATE = app
INCLUDEPATH += ../src
HEADERS += ../src/backend.h ../src/theme.h ../src/translator.h
SOURCES += grabba_tests.cpp ../src/backend.cpp ../src/settings.cpp ../src/theme.cpp ../src/translator.cpp
