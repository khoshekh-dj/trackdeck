# App-level tests: the real player with each built-in skin, Preferences, the menus and
# the playlist window, run offscreen with a temporary settings folder.
#
# Needs the app built first in the same tree, for the plugins, skins and widget library:
#   ./configure && qmake && make
#   mkdir build-tests && cd build-tests && qmake ../tests/testApp.pro && make
#   QT_QPA_PLATFORM=offscreen ./testApp
QT += testlib
CONFIG += testcase c++11

# the tree's build settings (PROJECT_DIR, APP_NAME, which plugins), but objects of our own
include($$PWD/../.qmake.cache)
TMP_DIR = $$OUT_PWD/tmp
OBJECTS_DIR = $$TMP_DIR
MOC_DIR = $$TMP_DIR
RCC_DIR = $$TMP_DIR
UI_DIR = $$TMP_DIR
mkpath($$TMP_DIR)

TEMPLATE = app
TARGET = testApp
include($$SRC_DIR/src.pri)
CONFIG -= app_bundle
DEFINES += N_LIBDIR=\""\\\"$${LIBDIR}\\\""\"

# where the built app keeps its plugins and skins
mac: DEFINES += N_TEST_APP_DIR=\\\"$$PROJECT_DIR/$${APP_NAME}.app/Contents/MacOS\\\"
else: DEFINES += N_TEST_APP_DIR=\\\"$$PROJECT_DIR\\\"
DEFINES += N_TEST_SRC_DIR=\\\"$$SRC_DIR\\\"

HEADERS += testRadioServer.h
SOURCES += testApp.cpp
