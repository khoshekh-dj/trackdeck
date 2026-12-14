TARGET = plugin_gstreamer
unix:TARGET = plugin_gstreamer
win32:TARGET = PluginGStreamer

include($$SRC_DIR/plugins/plugin.pri)

CONFIG += link_pkgconfig
PKGCONFIG += gstreamer-1.0 gstreamer-pbutils-1.0 gio-2.0 aubio
mac:LIBS += -framework CoreAudio
# online radio over HTTPS: the system's root certificates, as Qt finds them
QT += network

HEADERS += $$files(*.h) $$SRC_DIR/trackAnalyzer.h
SOURCES += $$files(*.cpp) $$SRC_DIR/trackAnalyzer.cpp

# Key detection: the chroma and key-profile code from QM-DSP (GPL-2+), with its kissfft
QM_DIR = $$SRC_DIR/../3rdParty/qm-dsp
INCLUDEPATH += $$QM_DIR $$QM_DIR/ext/kissfft $$QM_DIR/ext/kissfft/tools
DEFINES += kiss_fft_scalar=double
HEADERS += $$QM_DIR/dsp/keydetection/GetKeyMode.h
SOURCES += \
    $$QM_DIR/dsp/keydetection/GetKeyMode.cpp \
    $$QM_DIR/dsp/chromagram/Chromagram.cpp \
    $$QM_DIR/dsp/chromagram/ConstantQ.cpp \
    $$QM_DIR/dsp/rateconversion/Decimator.cpp \
    $$QM_DIR/dsp/transforms/FFT.cpp \
    $$QM_DIR/maths/MathUtilities.cpp \
    $$QM_DIR/base/Pitch.cpp \
    $$QM_DIR/ext/kissfft/kiss_fft.c \
    $$QM_DIR/ext/kissfft/tools/kiss_fftr.c

gstreamer-tagreader {
    DEFINES += _N_GSTREAMER_TAGREADER_PLUGIN_
} else {
    HEADERS -= tagReaderGstreamer.h
    SOURCES -= tagReaderGstreamer.cpp
}

