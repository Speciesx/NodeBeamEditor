#include "GLView.h"
#include <QPainter>
#include <QSurfaceFormat>
#include <QOpenGLContext>

#ifndef GL_SAMPLES
#define GL_SAMPLES 0x80A9   //OpenGL 1.3 (Windows headers: 1.1)
#endif
#ifndef GL_GENERATE_MIPMAP
#define GL_GENERATE_MIPMAP 0x8191
#endif

GLView::GLView(QWidget *parent)
    : QOpenGLWidget(parent)
{
}

void GLView::SetDefaultGLFormat()
{
    QSurfaceFormat f;
    f.setRenderableType(QSurfaceFormat::OpenGL);
    f.setProfile(QSurfaceFormat::CompatibilityProfile);
    f.setVersion(2, 1);
    f.setDepthBufferSize(24);
    f.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(f);
}

/* format() reports the context (no samples in Qt 6), the buffer is what
   counts: a multisampled one cannot be read with glReadPixels */
int GLView::BufferSamples()
{
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    return samples;
}

void GLView::SetSamples(int samples)
{
    QSurfaceFormat f = format();
    f.setSamples(qMax(0, samples));
    setFormat(f);
}

void GLView::updateGL()
{
    //QGLWidget::updateGL drew at once; picking and dragging rely on that
    if(isVisible()) repaint();
    else update();
}

void GLView::paintEvent(QPaintEvent *event)
{
    InPaintEvent = true;
    QOpenGLWidget::paintEvent(event);
    InPaintEvent = false;
}

void GLView::renderText(int x, int y, const QString &text, const QFont &font)
{
    if(text.isEmpty()) return;
    GLfloat c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    glGetFloatv(GL_CURRENT_COLOR, c);
    TextItem t;
    t.x = x; t.y = y; t.text = text; t.font = font;
    t.color = QColor::fromRgbF(qBound(0.0f, c[0], 1.0f), qBound(0.0f, c[1], 1.0f), qBound(0.0f, c[2], 1.0f), qBound(0.0f, c[3], 1.0f));
    TextQueue.append(t);
}

void GLView::FlushText()
{
    if(TextQueue.isEmpty()) return;
    if(!InPaintEvent) { TextQueue.clear(); return; }   //drawn for picking/depth only: no QPainter there
    //QPainter needs its own state; the views set theirs again in BeginFrame
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    {
        QPainter p(this);
        p.setRenderHint(QPainter::TextAntialiasing);
        for(const TextItem &t : TextQueue)
        {
            p.setFont(t.font);
            p.setPen(t.color);
            p.drawText(t.x, t.y, t.text);
        }
    }
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    TextQueue.clear();
}

void GLView::BeginFrame()
{
    //QPainter (texts of the last frame) switches these off
    QOpenGLContext::currentContext()->functions()->glUseProgram(0);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_BLEND);
    glDisable(GL_TEXTURE_2D);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glBindTexture(GL_TEXTURE_2D, 0);
    TextQueue.clear();
}

GLuint GLView::bindTexture(const QImage &image)
{
    //one texture per picture for all views (the contexts are shared)
    static QHash<qint64, GLuint> cache;
    static QVector<qint64> order;
    const qint64 key = image.cacheKey();
    auto it = cache.constFind(key);
    if(it != cache.constEnd())
    {
        glBindTexture(GL_TEXTURE_2D, it.value());
        return it.value();
    }
    const QImage gl = RowsFromBottom(image.convertToFormat(QImage::Format_RGBA8888));   //OpenGL rows go up
    GLuint id = 0;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_GENERATE_MIPMAP, GL_TRUE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, gl.width(), gl.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE, gl.constBits());
    cache.insert(key, id);
    order.append(key);
    //only the newest pictures (blueprints change rarely)
    while(order.size() > 24)
    {
        const GLuint old = cache.take(order.takeFirst());
        glDeleteTextures(1, &old);
    }
    return id;
}
