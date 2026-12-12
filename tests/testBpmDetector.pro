# Accuracy tests for the BPM detector, on generated drum patterns at known tempos.
# Build: qmake tests/testBpmDetector.pro && make && ./testBpmDetector
QT += testlib
QT -= gui
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testBpmDetector
PKGCONFIG += aubio
SRC = $$PWD/../src
INCLUDEPATH += $$SRC/plugins/pluginGstreamer
SOURCES += testBpmDetector.cpp $$SRC/plugins/pluginGstreamer/bpmDetector.cpp
