#ifndef RORTEXTURE_H
#define RORTEXTURE_H

/* Textures of Rigs of Rods vehicles: OGRE .material scripts (which texture
   a material uses) and the image files (DDS as RoR mostly uses them, TGA,
   and everything Qt reads). Header only. */

#include <QByteArray>
#include <cstring>
#include <functional>
#include <QHash>
#include <QImage>
#include <QString>
#include <QStringList>
#include <QRegularExpression>

namespace RoRTexture
{

/* ---------- material scripts ---------- */

struct Material
{
    QString Texture;        //first texture of the first pass that has one
    QString Parent;         //material Name : Parent
    bool AlphaTest = false, Blend = false;
    bool HasTexture = false;
};

/* Words of a material script: comments removed, braces separate, quotes kept together */
inline QStringList Words(const QString &text)
{
    QStringList words;
    const QStringList lines = text.split('\n');
    for(QString line : lines)
    {
        const int c = line.indexOf("//");
        if(c >= 0) line.truncate(c);
        line.replace('{', " { ").replace('}', " } ");
        QString word;
        bool quote = false;
        for(const QChar ch : line)
        {
            if(ch == '"') { quote = !quote; continue; }
            if(!quote && ch.isSpace()) { if(!word.isEmpty()) words << word; word.clear(); continue; }
            word += ch;
        }
        if(!word.isEmpty()) words << word;
        words << "\n";
    }
    return words;
}

inline bool IsImageName(const QString &name)
{
    static const QRegularExpression rx("\\.(dds|png|jpg|jpeg|tga|bmp)$", QRegularExpression::CaseInsensitiveOption);
    return rx.match(name).hasMatch();
}

/* All materials of a script, by lower case name */
inline void ParseMaterials(const QString &text, QHash<QString, Material> &out)
{
    const QStringList w = Words(text);
    int i = 0;
    while(i < w.size())
    {
        if(w.at(i) != "material") { i++; continue; }
        //material Name [: Parent] {
        QString name, parent;
        int j = i + 1;
        if(j < w.size() && w.at(j) != "\n") name = w.at(j++);
        if(j < w.size() && w.at(j) == ":" && j + 1 < w.size()) { parent = w.at(j + 1); j += 2; }
        else if(name.contains(':')) { parent = name.section(':', 1).trimmed(); name = name.section(':', 0, 0).trimmed(); }
        while(j < w.size() && w.at(j) != "{") j++;
        if(name.isEmpty() || j >= w.size()) { i = j + 1; continue; }
        Material m;
        m.Parent = parent;
        int depth = 0, passes = 0;
        QString alias;
        for(; j < w.size(); j++)
        {
            const QString &t = w.at(j);
            if(t == "{") { depth++; continue; }
            if(t == "}") { if(--depth == 0) break; continue; }
            if(t == "pass") passes++;
            auto next = [&](int k) -> QString { return (j + k < w.size() && w.at(j + k) != "\n") ? w.at(j + k) : QString(); };
            if(t == "texture" && !m.HasTexture && passes <= 1 && IsImageName(next(1))) { m.Texture = next(1); m.HasTexture = true; }
            else if(t == "set_texture_alias" && IsImageName(next(2)))
            {
                //NiceMetal and friends: the diffuse map is the texture to show
                const bool diffuse = next(1).contains("diff", Qt::CaseInsensitive) || next(1).contains("main", Qt::CaseInsensitive);
                if(alias.isEmpty() || diffuse) alias = next(2);
            }
            else if(t == "set" && IsImageName(next(2)) && alias.isEmpty()) alias = next(2);
            else if(t == "alpha_rejection" && passes <= 1) m.AlphaTest = true;
            else if(t == "scene_blend" && passes <= 1 && (next(1) == "alpha_blend" || next(1) == "src_alpha")) m.Blend = true;
        }
        if(!m.HasTexture && !alias.isEmpty()) { m.Texture = alias; m.HasTexture = true; }
        out.insert(name.toLower(), m);
        i = j + 1;
    }
}

/* Texture of a material, following the parents (at most 8 levels) */
inline Material Resolve(const QHash<QString, Material> &all, const QString &name)
{
    Material m = all.value(name.toLower());
    QString parent = m.Parent;
    for(int k=0; k<8 && !m.HasTexture && !parent.isEmpty(); k++)
    {
        const Material p = all.value(parent.toLower());
        if(p.HasTexture) { m.Texture = p.Texture; m.HasTexture = true; m.AlphaTest |= p.AlphaTest; m.Blend |= p.Blend; }
        parent = p.Parent;
    }
    return m;
}

/* ---------- images ---------- */

inline quint32 Le32(const uchar *p) { return quint32(p[0]) | quint32(p[1]) << 8 | quint32(p[2]) << 16 | quint32(p[3]) << 24; }
inline quint16 Le16(const uchar *p) { return quint16(p[0] | p[1] << 8); }

inline QRgb Rgb565(quint16 c)
{
    const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return qRgb((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
}

/* DXT1/3/5 colour block (8 bytes) into 16 pixels */
inline void ColourBlock(const uchar *b, QRgb px[16], bool dxt1)
{
    const quint16 c0 = Le16(b), c1 = Le16(b + 2);
    QRgb c[4];
    c[0] = Rgb565(c0); c[1] = Rgb565(c1);
    if(!dxt1 || c0 > c1)
    {
        c[2] = qRgb((2*qRed(c[0]) + qRed(c[1]))/3, (2*qGreen(c[0]) + qGreen(c[1]))/3, (2*qBlue(c[0]) + qBlue(c[1]))/3);
        c[3] = qRgb((qRed(c[0]) + 2*qRed(c[1]))/3, (qGreen(c[0]) + 2*qGreen(c[1]))/3, (qBlue(c[0]) + 2*qBlue(c[1]))/3);
    }
    else
    {
        c[2] = qRgb((qRed(c[0]) + qRed(c[1]))/2, (qGreen(c[0]) + qGreen(c[1]))/2, (qBlue(c[0]) + qBlue(c[1]))/2);
        c[3] = qRgba(0, 0, 0, 0);
    }
    const quint32 bits = Le32(b + 4);
    for(int k=0; k<16; k++) px[k] = c[(bits >> (2*k)) & 3];
}

/* DDS: DXT1, DXT3, DXT5 and uncompressed 32/24 bit (first mip level) */
inline QImage ReadDDS(const QByteArray &data)
{
    const uchar *d = reinterpret_cast<const uchar*>(data.constData());
    const int size = data.size();
    if(size < 128 || memcmp(d, "DDS ", 4) != 0 || Le32(d + 4) != 124) return QImage();
    const int h = int(Le32(d + 12)), w = int(Le32(d + 16));
    if(w <= 0 || h <= 0 || w > 16384 || h > 16384) return QImage();
    const quint32 pfFlags = Le32(d + 80);
    const QByteArray fourcc = data.mid(84, 4);
    const int bits = int(Le32(d + 88));
    const quint32 rMask = Le32(d + 92), gMask = Le32(d + 96), bMask = Le32(d + 100), aMask = Le32(d + 104);
    const uchar *p = d + 128;
    const qint64 left = size - 128;
    QImage img(w, h, QImage::Format_ARGB32);
    if(img.isNull()) return QImage();
    if(pfFlags & 0x4) //compressed
    {
        int type = 0;
        if(fourcc == "DXT1") type = 1; else if(fourcc == "DXT3") type = 3; else if(fourcc == "DXT5") type = 5;
        if(!type) return QImage();
        const int bw = (w + 3)/4, bh = (h + 3)/4, bs = type == 1 ? 8 : 16;
        if(qint64(bw)*bh*bs > left) return QImage();
        for(int by=0; by<bh; by++)
            for(int bx=0; bx<bw; bx++)
            {
                const uchar *b = p + (qint64(by)*bw + bx)*bs;
                QRgb px[16];
                ColourBlock(type == 1 ? b : b + 8, px, type == 1);
                if(type == 3)
                    for(int k=0; k<16; k++) { const int a = (b[k/2] >> (4*(k & 1))) & 15; px[k] = qRgba(qRed(px[k]), qGreen(px[k]), qBlue(px[k]), a*17); }
                else if(type == 5)
                {
                    int a[8]; a[0] = b[0]; a[1] = b[1];
                    if(a[0] > a[1]) for(int k=1; k<7; k++) a[k+1] = ((7 - k)*a[0] + k*a[1])/7;
                    else { for(int k=1; k<5; k++) a[k+1] = ((5 - k)*a[0] + k*a[1])/5; a[6] = 0; a[7] = 255; }
                    quint64 abits = 0;
                    for(int k=0; k<6; k++) abits |= quint64(b[2 + k]) << (8*k);
                    for(int k=0; k<16; k++) px[k] = qRgba(qRed(px[k]), qGreen(px[k]), qBlue(px[k]), a[(abits >> (3*k)) & 7]);
                }
                for(int k=0; k<16; k++)
                {
                    const int x = bx*4 + (k & 3), y = by*4 + k/4;
                    if(x < w && y < h) reinterpret_cast<QRgb*>(img.scanLine(y))[x] = px[k];
                }
            }
        return img;
    }
    if((pfFlags & 0x40) && (bits == 32 || bits == 24)) //RGB(A)
    {
        const int bpp = bits/8;
        if(qint64(w)*h*bpp > left) return QImage();
        auto channel = [](quint32 v, quint32 mask) -> int
        {
            if(!mask) return 255;
            int shift = 0; while(!((mask >> shift) & 1)) shift++;
            const quint32 top = mask >> shift;
            return int(((v & mask) >> shift)*255/top);
        };
        for(int y=0; y<h; y++)
        {
            QRgb *line = reinterpret_cast<QRgb*>(img.scanLine(y));
            for(int x=0; x<w; x++)
            {
                const uchar *q = p + (qint64(y)*w + x)*bpp;
                const quint32 v = bpp == 4 ? Le32(q) : (quint32(q[0]) | quint32(q[1]) << 8 | quint32(q[2]) << 16);
                line[x] = qRgba(channel(v, rMask), channel(v, gMask), channel(v, bMask), (pfFlags & 0x1) ? channel(v, aMask) : 255);
            }
        }
        return img;
    }
    return QImage();
}

/* TGA: uncompressed or RLE, 24/32 bit true colour, 8 bit grey */
inline QImage ReadTGA(const QByteArray &data)
{
    const uchar *d = reinterpret_cast<const uchar*>(data.constData());
    const int size = data.size();
    if(size < 18) return QImage();
    const int idLen = d[0], cmap = d[1], type = d[2];
    const int w = Le16(d + 12), h = Le16(d + 14), bpp = d[16], desc = d[17];
    if(cmap != 0 || (type != 2 && type != 3 && type != 10 && type != 11)) return QImage();
    const int bytes = bpp/8;
    if(w <= 0 || h <= 0 || !(bytes == 1 || bytes == 3 || bytes == 4)) return QImage();
    QImage img(w, h, QImage::Format_ARGB32);
    if(img.isNull()) return QImage();
    int p = 18 + idLen;
    const bool rle = type >= 9, top = desc & 0x20;
    auto pixel = [&](const uchar *q) -> QRgb
    {
        if(bytes == 1) return qRgb(q[0], q[0], q[0]);
        return qRgba(q[2], q[1], q[0], bytes == 4 ? q[3] : 255);
    };
    const qint64 total = qint64(w)*h;
    qint64 n = 0;
    auto put = [&](QRgb c) { const int y = int(n / w), x = int(n % w); reinterpret_cast<QRgb*>(img.scanLine(top ? y : h - 1 - y))[x] = c; n++; };
    while(n < total)
    {
        if(!rle) { if(p + bytes > size) return QImage(); put(pixel(d + p)); p += bytes; continue; }
        if(p + 1 > size) return QImage();
        const int head = d[p++], count = (head & 0x7F) + 1;
        if(head & 0x80)
        {
            if(p + bytes > size) return QImage();
            const QRgb c = pixel(d + p); p += bytes;
            for(int k=0; k<count && n<total; k++) put(c);
        }
        else
            for(int k=0; k<count && n<total; k++) { if(p + bytes > size) return QImage(); put(pixel(d + p)); p += bytes; }
    }
    return img;
}

/* Any supported image, scaled down to at most 1024 pixels (enough for the editor) */
inline QImage Read(const QByteArray &data, const QString &name)
{
    const QString lower = name.toLower();
    QImage img;
    if(lower.endsWith(".dds")) img = ReadDDS(data);
    else if(lower.endsWith(".tga")) img = ReadTGA(data);
    if(img.isNull()) img = QImage::fromData(data);
    if(img.isNull()) return QImage();
    if(img.width() > 1024 || img.height() > 1024) img = img.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return img.convertToFormat(QImage::Format_ARGB32);
}

/* Other names RoR finds for a texture: OGRE looks for the name as given;
   many mods name .png but ship .dds (and the other way round) */
inline QStringList Candidates(const QString &name)
{
    const QString lower = name.toLower().section('/', -1);
    QStringList c; c << lower;
    const QString base = lower.section('.', 0, -2);
    for(const char *ext : {".dds", ".png", ".jpg", ".tga"}) if(!c.contains(base + ext)) c << base + ext;
    return c;
}

}

#endif // RORTEXTURE_H
