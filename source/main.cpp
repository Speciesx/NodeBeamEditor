#include "mainwindow.h"
#include <QApplication>
#include "NodeBeam.h"
#include <QSplashScreen>
#include <QDebug>
#include "settings.h"
#include "EditorPrefs.h"
#include "GLView.h"


int main(int argc, char *argv[])
{
    // Scale the UI with the Windows display scaling (e.g. 150% on 1440p/4K)
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);   //always on in Qt 6
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    //the views share textures and buffers (one OpenGL context group); the
    //format must be set before QApplication makes the shared context
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    GLView::SetDefaultGLFormat();
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);

    QApplication a(argc, argv);
    {
        //settings that the views need before they are made (antialiasing)
        EditorSettings ini(a.applicationDirPath() + "/editor.ini", a.applicationDirPath() + "/user.ini");
        LoadEditorPrefs(&ini);
    }
    QPixmap pixmap(":/images/images/logo.png");
    QSplashScreen splash(pixmap);
    splash.show();

    MainWindow w;
    w.show();
    splash.finish(&w);

    if(argc>1)
    {
        w.OpenJBEAM_cmdargument(QString::fromLatin1(argv[1]));
    }

    return a.exec();


}
