# Tests for Move To Trash: one question for the whole selection, Cancel keeps everything,
# the iCloud/OneDrive warning, and only the files that are really gone come back.
# Build: qmake tests/testTrash.pro && make && QT_QPA_PLATFORM=offscreen ./testTrash
# On macOS the test files go to your Trash; the test removes its own files from it at the end.
QT += testlib widgets
CONFIG += console testcase c++11
CONFIG -= app_bundle
TEMPLATE = app
TARGET = testTrash
SRC = $$PWD/../src
P = $$SRC/platform
INCLUDEPATH += $$SRC $$P
HEADERS += $$SRC/settings.h
SOURCES += testTrash.cpp $$P/trash.cpp
win32: SOURCES += $$P/trash_win.cpp
win32: LIBS += -ladvapi32 -lshell32
mac: OBJECTIVE_SOURCES += $$P/trash_mac.mm
mac: LIBS += -framework Foundation -framework Cocoa
unix:!mac: SOURCES += $$P/trash_x11.cpp
