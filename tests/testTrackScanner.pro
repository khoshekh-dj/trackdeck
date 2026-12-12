# Tests for the background track scanner (decoding with GStreamer): a normal scan, cancelling,
# and giving up on a file that delivers no audio.
# Build: qmake tests/testTrackScanner.pro && make && ./testTrackScanner
QT += testlib
QT -= gui
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTrackScanner
PKGCONFIG += gstreamer-1.0 aubio
SRC = $$PWD/../src
P = $$SRC/plugins/pluginGstreamer
QM_DIR = $$SRC/../3rdParty/qm-dsp
INCLUDEPATH += $$SRC $$SRC/interfaces $$P $$QM_DIR $$QM_DIR/ext/kissfft $$QM_DIR/ext/kissfft/tools
DEFINES += kiss_fft_scalar=double
HEADERS += $$P/trackScannerGstreamer.h
SOURCES += testTrackScanner.cpp $$P/trackScannerGstreamer.cpp $$P/bpmDetector.cpp \
    $$P/keyDetector.cpp $$SRC/trackAnalyzer.cpp \
    $$QM_DIR/dsp/keydetection/GetKeyMode.cpp $$QM_DIR/dsp/chromagram/Chromagram.cpp \
    $$QM_DIR/dsp/chromagram/ConstantQ.cpp $$QM_DIR/dsp/rateconversion/Decimator.cpp \
    $$QM_DIR/dsp/transforms/FFT.cpp $$QM_DIR/maths/MathUtilities.cpp $$QM_DIR/base/Pitch.cpp \
    $$QM_DIR/ext/kissfft/kiss_fft.c $$QM_DIR/ext/kissfft/tools/kiss_fftr.c
