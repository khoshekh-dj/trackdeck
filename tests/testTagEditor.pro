# Round trip tests for writing tags, so editing never damages a file.
# Build: qmake tests/testTagEditor.pro && make && ./testTagEditor
QT += testlib
CONFIG += console testcase c++11 link_pkgconfig
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTagEditor
PKGCONFIG += taglib
SRC = $$PWD/../src
INCLUDEPATH += $$SRC $$SRC/plugins $$SRC/interfaces $$SRC/plugins/pluginTaglib
DEFINES += TEST_DATA_DIR=\\\"$$PWD/data/tags\\\"
HEADERS += $$SRC/plugins/pluginTaglib/tagReaderTaglib.h
SOURCES += testTagEditor.cpp $$SRC/plugins/pluginTaglib/tagReaderTaglib.cpp
