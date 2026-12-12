# Tests for the waveform builder (decoding with GStreamer): a normal waveform, and giving up
# cleanly on a file GStreamer can't decode.
# Build: qmake tests/testWaveformBuilder.pro && make && ./testWaveformBuilder
QT += testlib
QT += gui
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testWaveformBuilder
PKGCONFIG += gstreamer-1.0 aubio
SRC = $$PWD/../src
P = $$SRC/plugins/pluginGstreamer
QM_DIR = $$SRC/../3rdParty/qm-dsp
INCLUDEPATH += $$SRC $$SRC/interfaces $$SRC/plugins $$P $$QM_DIR $$QM_DIR/ext/kissfft $$QM_DIR/ext/kissfft/tools
DEFINES += kiss_fft_scalar=double
HEADERS += $$P/trackScannerGstreamer.h $$P/waveformBuilderGstreamer.h $$SRC/interfaces/waveformBuilderInterface.h
SOURCES += testWaveformBuilder.cpp $$P/waveformBuilderGstreamer.cpp $$P/trackScannerGstreamer.cpp \
    $$SRC/plugins/abstractWaveformBuilder.cpp $$SRC/waveformPeaks.cpp $$P/bpmDetector.cpp \
    $$P/keyDetector.cpp $$SRC/trackAnalyzer.cpp \
    $$QM_DIR/dsp/keydetection/GetKeyMode.cpp $$QM_DIR/dsp/chromagram/Chromagram.cpp \
    $$QM_DIR/dsp/chromagram/ConstantQ.cpp $$QM_DIR/dsp/rateconversion/Decimator.cpp \
    $$QM_DIR/dsp/transforms/FFT.cpp $$QM_DIR/maths/MathUtilities.cpp $$QM_DIR/base/Pitch.cpp \
    $$QM_DIR/ext/kissfft/kiss_fft.c $$QM_DIR/ext/kissfft/tools/kiss_fftr.c
