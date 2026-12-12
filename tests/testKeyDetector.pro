# Tests for the key detector, on generated chord progressions in all 24 keys.
# Build: qmake tests/testKeyDetector.pro && make && ./testKeyDetector
QT += testlib
QT -= gui
CONFIG += console testcase c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testKeyDetector
SRC = $$PWD/../src
QM_DIR = $$SRC/../3rdParty/qm-dsp
INCLUDEPATH += $$SRC/plugins/pluginGstreamer $$QM_DIR $$QM_DIR/ext/kissfft $$QM_DIR/ext/kissfft/tools
DEFINES += kiss_fft_scalar=double
SOURCES += testKeyDetector.cpp $$SRC/plugins/pluginGstreamer/keyDetector.cpp \
    $$QM_DIR/dsp/keydetection/GetKeyMode.cpp $$QM_DIR/dsp/chromagram/Chromagram.cpp \
    $$QM_DIR/dsp/chromagram/ConstantQ.cpp $$QM_DIR/dsp/rateconversion/Decimator.cpp \
    $$QM_DIR/dsp/transforms/FFT.cpp $$QM_DIR/maths/MathUtilities.cpp $$QM_DIR/base/Pitch.cpp \
    $$QM_DIR/ext/kissfft/kiss_fft.c $$QM_DIR/ext/kissfft/tools/kiss_fftr.c
