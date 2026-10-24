QT += core gui qml quick quickcontrols2 testlib dbus xml
CONFIG += c++17 testcase
TARGET = truss_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += \
    ../src/backend.h \
    ../src/cli.h \
    ../src/filepicker.h \
    ../src/ganttpainter.h \
    ../src/msproject.h \
    ../src/pdfexport.h \
    ../src/project.h \
    ../src/theme.h \
    ../src/translator.h

SOURCES += \
    truss_tests.cpp \
    ../src/backend.cpp \
    ../src/cli.cpp \
    ../src/ganttpainter.cpp \
    ../src/msproject.cpp \
    ../src/pdfexport.cpp \
    ../src/project.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp

RESOURCES += ../src/resources.qrc
