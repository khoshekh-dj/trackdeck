# Only the playlist storage code, so this doesn't pull in the whole app
TEMPLATE = app
mac:CONFIG -= app_bundle
DESTDIR = ..
QT += testlib

TARGET = testPlaylistStorage
SRC_DIR = ../src
INCLUDEPATH += $$SRC_DIR
HEADERS += $$SRC_DIR/playlistStorage.h $$SRC_DIR/playlistDataItem.h
SOURCES += testPlaylistStorage.cpp $$SRC_DIR/playlistStorage.cpp $$SRC_DIR/playlistDataItem.cpp
