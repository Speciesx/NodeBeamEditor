#ifndef GLVIEW_H
#define GLVIEW_H

/* Base of the 3D and orthographic views: QOpenGLWidget
   with what the views used from the old QGLWidget:
   - updateGL(): draws at once (picking reads the result right after it)
   - renderText(): text in window coordinates (logical pixels), drawn over
     the picture at the end of paintGL with QPainter
   - bindTexture(): a texture of a QImage, kept for the image (shared contexts)
   The views keep drawing with the fixed-function OpenGL of a compatibility
   profile (see SetDefaultGLFormat). */

#include <QOpenGLWidget>
#include <QOpenGLFunctions>
#include <QColor>
#include <QFont>
#include <QImage>
#include <QVector>
#include <QHash>

/* OpenGL counts the rows of a picture from the bottom */
inline QImage RowsFromBottom(const QImage &image)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return image.flipped(Qt::Vertical);
#else
    return image.mirrored();
#endif
}

class GLView : public QOpenGLWidget
{
    Q_OBJECT
public:
    explicit GLView(QWidget *parent = nullptr);

    void renderText(int x, int y, const QString &text, const QFont &font = QFont());
    GLuint bindTexture(const QImage &image);         //linear, mipmaps, picture the right way up

    //format of all views: compatibility profile (fixed-function OpenGL); before QApplication
    static void SetDefaultGLFormat();
    void SetSamples(int samples);                     //antialiasing of this view (before it is shown)
    int BufferSamples();                              //samples of the view's buffer (bound, in paintGL)

public slots:
    void updateGL();                                  //draw now (synchronous, like QGLWidget)

protected:
    void paintEvent(QPaintEvent *event) override;
    void FlushText();                                 //end of paintGL: the queued texts
    void BeginFrame();                                //start of paintGL: the state QPainter left behind
    bool InPaintEvent = false;

private:
    struct TextItem { int x, y; QString text; QFont font; QColor color; };
    QVector<TextItem> TextQueue;
};

#endif // GLVIEW_H
