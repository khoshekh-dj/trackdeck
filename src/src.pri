QT += script gui svg core-private

INCLUDEPATH += $$SRC_DIR $$SRC_DIR/interfaces

HEADERS += $$SRC_DIR/*.h
SOURCES += $$files($$SRC_DIR/*.cpp)
SOURCES -= $$SRC_DIR/main.cpp

FORMS += $$SRC_DIR/*.ui

CONFIG += app_bundle

include($$SRC_DIR/func.pri)
include($$PROJECT_DIR/3rdParty/qxt-696423b-patched/qxtglobalshortcut.pri)
include($$PROJECT_DIR/3rdParty/qtsingleapplication-8fd81b2/src/qtsingleapplication.pri)
include($$PROJECT_DIR/3rdParty/qtiocompressor-2.3.1/src/qtiocompressor.pri)
include($$SRC_DIR/i18n/i18n.pri)
include($$SRC_DIR/platform/trash.pri)
win32:include($$SRC_DIR/platform/w7TaskBar.pri)
mac:include($$SRC_DIR/platform/macDock.pri)
mac:include($$SRC_DIR/platform/macMediaKeys.pri)
unix:!mac:include($$SRC_DIR/platform/xcb.pri)

# zlib
!mac {
    CONFIG += link_pkgconfig
    PKGCONFIG += zlib
} else {
    LIBS += -L/usr/lib -lz
}

unix:!mac:PKGCONFIG += x11

# qmake -config no-skins
!no-skins {
    include($$SRC_DIR/skins/skins.pri)
    QT += uitools
    INCLUDEPATH += $$SRC_DIR/widgetCollection
    LIBS += -L$$SRC_DIR/widgetCollection -lwidget_collection
    PRE_TARGETDEPS += $$SRC_DIR/widgetCollection/libwidget_collection.a
    RESOURCES += $$SRC_DIR/native-skin-embedded.qrc
} else {
    DEFINES += _N_NO_SKINS_

    HEADERS -= $$SRC_DIR/skinFileSystem.h   $$SRC_DIR/skinLoader.h
    SOURCES -= $$SRC_DIR/skinFileSystem.cpp $$SRC_DIR/skinLoader.cpp

    HEADERS += $$files($$SRC_DIR/widgetCollection/*.h)
    SOURCES += $$files($$SRC_DIR/widgetCollection/*.cpp)
    HEADERS -= $$SRC_DIR/widgetCollection/widgetCollection.h
    SOURCES -= $$SRC_DIR/widgetCollection/widgetCollection.cpp

    DEPENDPATH +=  $$SRC_DIR/widgetCollection
    INCLUDEPATH += $$SRC_DIR/widgetCollection

    RESOURCES += $$SRC_DIR/no-skins.qrc
    FORMS += $$SRC_DIR/skins/native/form.ui
}

no-update-check:DEFINES += _N_NO_UPDATE_CHECK_

include(version.pri)
# The version goes into a generated header (rewritten only when it changes)
# rather than a -D flag: make doesn't rebuild objects when flags change, so
# local builds kept reporting an old version.
N_VERSION_HEADER = $$TMP_DIR/n_version.h
N_VERSION_CONTENT = "$${LITERAL_HASH}define _N_VERSION_ \"$${N_VERSION}\""
N_VERSION_EXISTING = $$cat($$N_VERSION_HEADER, lines)
!equals(N_VERSION_EXISTING, $$N_VERSION_CONTENT) {
    write_file($$N_VERSION_HEADER, N_VERSION_CONTENT)|error("cannot write $$N_VERSION_HEADER")
}
build_pass:CONFIG(static, static|shared) {
    DEFINES += _N_STATIC_BUILD_
} else {
    DEFINES += _N_SHARED_BUILD_
}

system(cp $$SRC_DIR/icons/icon.svg $$TMP_DIR/)
system(cp $$SRC_DIR/icons/icons.qrc $$TMP_DIR/)
RESOURCES += $$TMP_DIR/icons.qrc
# "-background none" keeps the SVG's transparent corners transparent
# (ImageMagick otherwise renders them white, giving icons a white edge)
CONVERT_CMD = convert -background none
win32 {
    # plain "magick": "magick convert" and "magick composite" are deprecated, and
    # ImageMagick 7.1.2.37 made them fail the build
    CONVERT_CMD = magick -background none
}

ico.depends = $$SRC_DIR/icons/icon.svg
ico.target = $$TMP_DIR/icon.ico
ico.commands = $$CONVERT_CMD $$ico.depends -define icon:auto-resize $$ico.target
PRE_TARGETDEPS += $$ico.target
QMAKE_EXTRA_TARGETS += ico
system($$ico.commands)

win32 {
    file_ico.depends = $$SRC_DIR/icons/file.svg $$SRC_DIR/icons/icon.svg
    file_ico.target = $$TMP_DIR/file.ico
    # two steps instead of "\\( ... \\)" grouping, which needs a POSIX shell
    file_ico.commands = $$CONVERT_CMD $$SRC_DIR/icons/icon.svg -resize 50% $$TMP_DIR/file_overlay.png && \
                        $$CONVERT_CMD $$SRC_DIR/icons/file.svg $$TMP_DIR/file_overlay.png -gravity center -composite -define icon:auto-resize $$file_ico.target
    PRE_TARGETDEPS += $$file_ico.target
    QMAKE_EXTRA_TARGETS += file_ico
    system($$file_ico.commands)
}

system(cp $$SRC_DIR/icons/icon.rc $$TMP_DIR/)
win32:RC_FILE = $$TMP_DIR/icon.rc

mac {
    # bundle id: com.khoshekh.<TARGET>
    QMAKE_TARGET_BUNDLE_PREFIX = com.khoshekh
    system($$QMAKE_MKDIR $$TMP_DIR/icon.iconset)
    SIZES = 16 32 128 256 512
    for(size, SIZES) {
        system($$CONVERT_CMD $$SRC_DIR/icons/icon.svg -density 72 -resize $${size}x$${size} -units PixelsPerInch $$TMP_DIR/icon.iconset/icon_$${size}x$${size}.png)
    }
    system(iconutil -c icns -o $$TMP_DIR/icon.icns $$TMP_DIR/icon.iconset)
    ICON = $$TMP_DIR/icon.icns
}

unix:!mac {
    # qmake "PREFIX=/usr"
    target.path = $$PREFIX/bin
    INSTALLS += target

    system(cp $$SRC_DIR/icons/icon.svg $$TMP_DIR/$${APP_NAME}.svg)
    icon.files = $$TMP_DIR/$${APP_NAME}.svg
    icon.path = $$PREFIX/share/icons/hicolor/scalable/apps
    INSTALLS += icon

    desktop.files = ../$${APP_NAME}.desktop
    desktop.path = $$PREFIX/share/applications
    INSTALLS += desktop
}

mac {
    xcode_override.name = "CONFIGURATION_BUILD_DIR"
    xcode_override.value = $$TMP_DIR
    QMAKE_MAC_XCODE_SETTINGS += xcode_override
}
