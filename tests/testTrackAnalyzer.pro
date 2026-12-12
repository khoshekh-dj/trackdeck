# Unit tests for the track analyser (loudness, dynamic range, clipping).
# Build: qmake tests/testTrackAnalyzer.pro && make && ./testTrackAnalyzer
QT += testlib
QT -= gui
CONFIG += console testcase c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTrackAnalyzer
SRC = $$PWD/../src
INCLUDEPATH += $$SRC
SOURCES += testTrackAnalyzer.cpp $$SRC/trackAnalyzer.cpp
