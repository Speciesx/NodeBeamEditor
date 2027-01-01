#-------------------------------------------------
#
# Project created by QtCreator 2013-08-11T20:03:52
#
#-------------------------------------------------

lessThan(QT_MAJOR_VERSION, 6): error("The NodeBeam Editor needs Qt 6 (this qmake belongs to Qt $$QT_VERSION)")

QT       += core gui widgets opengl openglwidgets
CONFIG   += c++17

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
        inputdialog.cpp \
        settings.cpp \
        NodeBeam.cpp \
        blueprints.cpp


HEADERS  += mainwindow.h \
    GLView.h \
    colorwheeldialog.h \
    RoRPhysics.h \
    RoRSyntax.h \
    RoRSections.h \
    RoRWheels.h \
    RoRAnimation.h \
    RoREvents.h \
    RoRTexture.h \
    WorkPlanes.h \
    EditorPrefs.h \
    glwidget.h \
    glwidgetOrtho.h \
    inputdialog.h \
    settings.h \
    NodeBeam.h \
    blueprints.h


FORMS    += mainwindow.ui \
    inputdialog.ui \
    settings.ui \
    blueprints.ui

RESOURCES += \
    icons.qrc

RC_FILE = BNE.rc

win32: LIBS += -lopengl32
unix: LIBS += -lGL
