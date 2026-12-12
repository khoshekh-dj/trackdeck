# Accuracy report on real tracks listed in tests/local/tracks.tsv (gitignored, so it skips itself
# when the file isn't there, as on CI). Needs ffmpeg.
# Build: qmake tests/testRealTracks.pro && make && ./testRealTracks
QT += testlib
QT -= gui
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testRealTracks
PKGCONFIG += aubio
SRC = $$PWD/../src
INCLUDEPATH += $$SRC $$SRC/plugins/pluginGstreamer
DEFINES += LOCAL_DIR=\\\"$$PWD/local\\\"
SOURCES += testRealTracks.cpp $$SRC/trackAnalyzer.cpp $$SRC/plugins/pluginGstreamer/bpmDetector.cpp
