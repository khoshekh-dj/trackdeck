# Tests for the per-track cache (loudness, DR, clipping, BPM, key).
# Build: qmake tests/testTrackCache.pro && make && ./testTrackCache
QT += testlib
QT -= gui
CONFIG += console testcase c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTrackCache
SRC = $$PWD/../src
INCLUDEPATH += $$SRC
HEADERS += $$SRC/trackCache.h
SOURCES += testTrackCache.cpp $$SRC/trackCache.cpp
