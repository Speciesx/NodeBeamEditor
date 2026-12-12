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
#QT       += testlib

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = BNEditor
TEMPLATE = app

DEFINES *= QT_USE_QSTRINGBUILDER

#CONFIG += RELEASE
#CONFIG += build_all
#CONFIG += console

INCLUDEPATH += . \
    Generators \

SOURCES += main.cpp\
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
    colorwheeldialog.h \
    RoRPhysics.h \
    RoRSyntax.h \
    RoRTexture.h \
    WorkPlanes.h \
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
    LIBS += -ldl
}
