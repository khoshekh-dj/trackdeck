TEMPLATE = app
TARGET = $$APP_NAME
DESTDIR = $$PROJECT_DIR

include($$SRC_DIR/src.pri)
DEFINES += N_LIBDIR=\""\\\"$${LIBDIR}\\\""\"
SOURCES += $$SRC_DIR/main.cpp

mac {
    # qmake's Info.plist has no version: add it, for Finder's Get Info and anything that checks it
    N_PLIST = $$shell_quote($$DESTDIR/$${TARGET}.app/Contents/Info.plist)
    QMAKE_POST_LINK += plutil -replace CFBundleShortVersionString -string $$N_VERSION $$N_PLIST $$escape_expand(\\n\\t)
    QMAKE_POST_LINK += plutil -replace CFBundleVersion -string $$N_VERSION $$N_PLIST $$escape_expand(\\n\\t)
}
