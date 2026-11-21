QT += core gui qml quick quickcontrols2 testlib
CONFIG += c++17 testcase
TARGET = grabba_tests
TEMPLATE = app
INCLUDEPATH += ../src
HEADERS += ../src/backend.h
SOURCES += grabba_tests.cpp ../src/backend.cpp
