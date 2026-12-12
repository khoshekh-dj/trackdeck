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
QM_DIR = $$SRC/../3rdParty/qm-dsp
INCLUDEPATH += $$QM_DIR $$QM_DIR/ext/kissfft $$QM_DIR/ext/kissfft/tools
DEFINES += kiss_fft_scalar=double
QM_SOURCES = $$QM_DIR/dsp/keydetection/GetKeyMode.cpp $$QM_DIR/dsp/chromagram/Chromagram.cpp \
    $$QM_DIR/dsp/chromagram/ConstantQ.cpp $$QM_DIR/dsp/rateconversion/Decimator.cpp \
    $$QM_DIR/dsp/transforms/FFT.cpp $$QM_DIR/maths/MathUtilities.cpp $$QM_DIR/base/Pitch.cpp \
    $$QM_DIR/ext/kissfft/kiss_fft.c $$QM_DIR/ext/kissfft/tools/kiss_fftr.c
SOURCES += testRealTracks.cpp $$SRC/trackAnalyzer.cpp $$SRC/plugins/pluginGstreamer/bpmDetector.cpp $$SRC/plugins/pluginGstreamer/keyDetector.cpp $$QM_SOURCES
