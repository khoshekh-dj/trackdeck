unix:TARGET = plugin_taglib
win32:TARGET = PluginTagLib

# TagLib 2 headers need C++17
CONFIG += c++17

include(../plugin.pri)

CONFIG += link_pkgconfig
PKGCONFIG += taglib

HEADERS += $$files(*.h)
SOURCES += $$files(*.cpp)

