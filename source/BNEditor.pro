#-------------------------------------------------
#
# Project created by QtCreator 2013-08-11T20:03:52
#
#-------------------------------------------------

QT       += core gui
qtHaveModule(webkitwidgets) {
    QT += webkitwidgets
    DEFINES += HAVE_WEBKIT
}
QT       += opengl
greaterThan(QT_MAJOR_VERSION, 5) {
    QT += openglwidgets   # Qt 6: QOpenGLWidget
    CONFIG += c++17       # Qt 6 needs C++17
}
#QT       += testlib

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = BNEditor
TEMPLATE = app

# Build output goes to <repo>/Build instead of into the source folder:
#   Build/release, Build/debug       the exe (plus the Qt DLLs and data next to it)
#   Build/obj/release, obj/debug     objects and generated moc, rcc and ui files
CONFIG(debug, debug|release) {
    BUILD_MODE = debug
} else {
    BUILD_MODE = release
}
DESTDIR     = $$clean_path($$PWD/../Build/$$BUILD_MODE)
BUILD_TMP   = $$clean_path($$PWD/../Build/obj/$$BUILD_MODE)
OBJECTS_DIR = $$BUILD_TMP
MOC_DIR     = $$BUILD_TMP/moc
RCC_DIR     = $$BUILD_TMP/rcc
UI_DIR      = $$BUILD_TMP/ui

DEFINES *= QT_USE_QSTRINGBUILDER

#CONFIG += RELEASE
#CONFIG += build_all
#CONFIG += console

INCLUDEPATH += . \
    Generators \

SOURCES += main.cpp\
    GLView.cpp \
        mainwindow.cpp \
        glwidget.cpp \
        glwidgetOrtho.cpp \
        newprojectdialog.cpp \
        inputdialog.cpp \
        beamdefaultsdialog.cpp \
        settings.cpp \
        NodeBeam.cpp \
        NodeBeam_LUA.cpp \
        NodeBeam_JBEAM.cpp \
        blueprints.cpp \
        colladadae.cpp \
        htmlinputdialog.cpp \
    jbeamtextbox.cpp \
    processbar.cpp


HEADERS  += mainwindow.h \
    GLView.h \
    colorwheeldialog.h \
    RoRPhysics.h \
    RoRSyntax.h \
    RoRSections.h \
    RoRTexture.h \
    WorkPlanes.h \
    EditorPrefs.h \
    glwidget.h \
    glwidgetOrtho.h \
    newprojectdialog.h \
    inputdialog.h \
    beamdefaultsdialog.h \
    settings.h \
    NodeBeam.h \
    blueprints.h \
    colladadae.h \
    htmlinputdialog.h \
    jbeamtextbox.h \
    processbar.h


FORMS    += mainwindow.ui \
    newprojectdialog.ui \
    inputdialog.ui \
    beamdefaultsdialog.ui \
    settings.ui \
    blueprints.ui \
    htmlinputdialog.ui \
    processbar.ui

RESOURCES += \
    icons.qrc

RC_FILE = BNE.rc

# Lua 5.2.3 wird direkt mitkompiliert (keine vorgebaute lua52-Bibliothek mehr noetig)
INCLUDEPATH += $$PWD/lua
DEPENDPATH += $$PWD/lua
LUA_C = $$files($$PWD/lua/*.c)
SOURCES += $$LUA_C
DEFINES += LUA_COMPAT_ALL
win32: DEFINES += _CRT_SECURE_NO_WARNINGS
win32: LIBS += -lopengl32
unix {
    DEFINES += LUA_USE_LINUX
    LIBS += -ldl -lGL
}
