QT += core gui qml quick quickcontrols2
CONFIG += c++17 release
TARGET = grabba
TEMPLATE = app
HEADERS += src/backend.h
SOURCES += src/main.cpp src/backend.cpp
RESOURCES += src/resources.qrc
