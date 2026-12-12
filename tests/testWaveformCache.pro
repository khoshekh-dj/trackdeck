# Tests for the waveform cache (one file per track on disk, the most recent in memory).
# Build: qmake tests/testWaveformCache.pro && make && ./testWaveformCache
QT += testlib
QT -= gui
CONFIG += console testcase c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testWaveformCache
SRC = $$PWD/../src
INCLUDEPATH += $$SRC $$SRC/plugins
SOURCES += testWaveformCache.cpp $$SRC/plugins/abstractWaveformBuilder.cpp $$SRC/waveformPeaks.cpp
