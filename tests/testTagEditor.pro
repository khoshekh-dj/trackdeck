# Round trip tests for writing tags, so editing never damages a file.
# Build: qmake tests/testTagEditor.pro && make && ./testTagEditor
QT += testlib
CONFIG += console testcase c++17 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTagEditor
PKGCONFIG += taglib
# TagLib also as a system include where qmake can run pkg-config itself (not on Windows),
# so warnings inside its headers don't fail -Werror builds: GCC and clang treat a folder
# given with both -I and -isystem as a system folder
TAGLIB_CFLAGS = $$system(pkg-config --cflags-only-I taglib)
QMAKE_CXXFLAGS += $$replace(TAGLIB_CFLAGS, -I, -isystem)
SRC = $$PWD/../src
INCLUDEPATH += $$SRC $$SRC/plugins $$SRC/interfaces $$SRC/plugins/pluginTaglib
DEFINES += TEST_DATA_DIR=\\\"$$PWD/data/tags\\\"
HEADERS += $$SRC/plugins/pluginTaglib/tagReaderTaglib.h
SOURCES += testTagEditor.cpp $$SRC/plugins/pluginTaglib/tagReaderTaglib.cpp
