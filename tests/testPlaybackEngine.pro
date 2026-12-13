# Tests for the GStreamer playback engine: play, pause, seek, stop, the end of a track,
# the gapless hand-over to the next one, volume, speed, broken and missing files, and the
# spectrum and level meters. _TESTS_ makes the engine play into a fakesink that keeps real
# time, so no sound card is needed.
# Build: qmake tests/testPlaybackEngine.pro && make && ./testPlaybackEngine
QT += testlib
QT += gui
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testPlaybackEngine
PKGCONFIG += gstreamer-1.0 gstreamer-pbutils-1.0
mac:LIBS += -framework CoreAudio
DEFINES += _TESTS_
SRC = $$PWD/../src
P = $$SRC/plugins/pluginGstreamer
INCLUDEPATH += $$SRC $$SRC/interfaces $$SRC/plugins $$P
HEADERS += $$P/playbackEngineGstreamer.h $$SRC/interfaces/playbackEngineInterface.h
SOURCES += testPlaybackEngine.cpp $$P/playbackEngineGstreamer.cpp
