QT += core gui qml quick quickcontrols2 dbus xml

CONFIG += c++17 release
TARGET = truss
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/cli.h \
    src/filepicker.h \
    src/ganttpainter.h \
    src/ganttview.h \
    src/msproject.h \
    src/pdfexport.h \
    src/portalfilepicker.h \
    src/project.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/cli.cpp \
    src/ganttpainter.cpp \
    src/ganttview.cpp \
    src/msproject.cpp \
    src/pdfexport.cpp \
    src/portalfilepicker.cpp \
    src/project.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc
