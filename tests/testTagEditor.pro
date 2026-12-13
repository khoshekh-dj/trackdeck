# Round trip tests for writing tags, so editing never damages a file.
# Build: qmake tests/testTagEditor.pro && make && ./testTagEditor
QT += testlib
CONFIG += console testcase c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTagEditor
# TagLib as a system include, so warnings inside its headers don't fail -Werror builds
TAGLIB_CFLAGS = $$system(pkg-config --cflags-only-I taglib)
QMAKE_CXXFLAGS += $$replace(TAGLIB_CFLAGS, -I, -isystem)
LIBS += $$system(pkg-config --libs taglib)
SRC = $$PWD/../src
INCLUDEPATH += $$SRC $$SRC/plugins $$SRC/interfaces $$SRC/plugins/pluginTaglib
DEFINES += TEST_DATA_DIR=\\\"$$PWD/data/tags\\\"
HEADERS += $$SRC/plugins/pluginTaglib/tagReaderTaglib.h
SOURCES += testTagEditor.cpp $$SRC/plugins/pluginTaglib/tagReaderTaglib.cpp
