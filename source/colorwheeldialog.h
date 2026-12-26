#ifndef COLORWHEELDIALOG_H
#define COLORWHEELDIALOG_H

/* Color chooser with a hue/saturation wheel, brightness and alpha sliders,
   RGBA as 0-255 and 0-1 (Rigs of Rods uses 0-1), hex and presets.
   Header only (no Q_OBJECT), so no build files have to change. */

#include <QDialog>
#include <QWidget>
#include <QPainter>
#include <QConicalGradient>
#include <QRadialGradient>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QSlider>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QDialogButtonBox>
#include <QSignalBlocker>
#include <QtMath>
#include <functional>

/* Hue (angle) and saturation (radius) wheel */
class ColorWheelWidget : public QWidget
{
public:
    explicit ColorWheelWidget(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(220, 220);
        setCursor(Qt::CrossCursor);
    }
    float Hue = 0.0f, Saturation = 0.0f, Value = 1.0f; //0..1
    std::function<void()> Changed;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(2, 2, -2, -2);
        const QPointF c = r.center();
        //hue around the circle, red at the right, counter-clockwise like Qt's hue
        QConicalGradient hue(c, 0);
        for(int i=0; i<=6; i++) hue.setColorAt(i/6.0, QColor::fromHsvF(fmod(i/6.0, 1.0), 1.0, Value));
        p.setPen(Qt::NoPen);
        p.setBrush(hue);
        p.drawEllipse(r);
        //white to the center = less saturation
        QRadialGradient sat(c, r.width()/2);
        QColor white = QColor::fromHsvF(0, 0, Value);
        sat.setColorAt(0, white);
        white.setAlphaF(0);
        sat.setColorAt(1, white);
        p.setBrush(sat);
        p.drawEllipse(r);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(120, 120, 120), 1));
        p.drawEllipse(r);
        //marker
        const double a = Hue*2.0*M_PI;
        const QPointF m(c.x() + qCos(a)*Saturation*r.width()/2, c.y() - qSin(a)*Saturation*r.height()/2);
        p.setPen(QPen(Qt::black, 3));
        p.drawEllipse(m, 7, 7);
        p.setPen(QPen(Qt::white, 2));
        p.drawEllipse(m, 7, 7);
    }
    void mousePressEvent(QMouseEvent *e) override { pick(e->pos()); }
    void mouseMoveEvent(QMouseEvent *e) override { if(e->buttons() & Qt::LeftButton) pick(e->pos()); }

private:
    void pick(const QPointF &pos)
    {
        const QPointF c = QRectF(rect()).center();
        const double dx = pos.x() - c.x(), dy = c.y() - pos.y();
        double angle = qAtan2(dy, dx);
        if(angle < 0) angle += 2.0*M_PI;
        Hue = float(angle/(2.0*M_PI));
        Saturation = float(qMin(1.0, qSqrt(dx*dx + dy*dy)/(width()/2.0 - 2)));
        update();
        if(Changed) Changed();
    }
};

class ColorWheelDialog : public QDialog
{
public:
    ColorWheelDialog(const QColor &initial, const QString &title, bool alpha, QWidget *parent = nullptr)
        : QDialog(parent), Old(initial), UseAlpha(alpha)
    {
        setWindowTitle(title);
        QHBoxLayout *main = new QHBoxLayout;
        QVBoxLayout *left = new QVBoxLayout;
        Wheel = new ColorWheelWidget;
        left->addWidget(Wheel);
        left->addWidget(new QLabel(tr("Brightness")));
        ValueSlider = new QSlider(Qt::Horizontal);
        ValueSlider->setRange(0, 1000);
        left->addWidget(ValueSlider);
        AlphaLabel = new QLabel(alpha ? tr("Alpha") : tr("Alpha (not used here)"));
        left->addWidget(AlphaLabel);
        AlphaSlider = new QSlider(Qt::Horizontal);
        AlphaSlider->setRange(0, 255);
        AlphaSlider->setEnabled(alpha);
        left->addWidget(AlphaSlider);
        left->addStretch();
        main->addLayout(left);

        QVBoxLayout *right = new QVBoxLayout;
        QHBoxLayout *previews = new QHBoxLayout;
        OldPreview = new QLabel;
        NewPreview = new QLabel;
        for(QLabel *l : {OldPreview, NewPreview})
        {
            l->setMinimumSize(70, 32);
            l->setFrameStyle(QFrame::Box);
        }
        QVBoxLayout *o = new QVBoxLayout; o->addWidget(new QLabel(tr("Old"))); o->addWidget(OldPreview);
        QVBoxLayout *n = new QVBoxLayout; n->addWidget(new QLabel(tr("New"))); n->addWidget(NewPreview);
        previews->addLayout(o);
        previews->addLayout(n);
        right->addLayout(previews);

        QGridLayout *grid = new QGridLayout;
        grid->addWidget(new QLabel("0-255"), 0, 1);
        grid->addWidget(new QLabel(tr("0-1 (RoR)")), 0, 2);
        const char *names[] = {"R", "G", "B", "A"};
        for(int i=0; i<4; i++)
        {
            Int[i] = new QSpinBox;
            Int[i]->setRange(0, 255);
            Float[i] = new QDoubleSpinBox;
            Float[i]->setRange(0.0, 1.0);
            Float[i]->setDecimals(3);
            Float[i]->setSingleStep(0.05);
            grid->addWidget(new QLabel(names[i]), i+1, 0);
            grid->addWidget(Int[i], i+1, 1);
            grid->addWidget(Float[i], i+1, 2);
            if(i == 3 && !alpha) { Int[i]->setEnabled(false); Float[i]->setEnabled(false); }
        }
        right->addLayout(grid);
        QHBoxLayout *hexRow = new QHBoxLayout;
        hexRow->addWidget(new QLabel(tr("Hex")));
        Hex = new QLineEdit;
        Hex->setMaxLength(alpha ? 9 : 7);
        hexRow->addWidget(Hex);
        right->addLayout(hexRow);
        right->addWidget(new QLabel(tr("Presets")));
        QHBoxLayout *presets = new QHBoxLayout;
        const QColor colors[] = { QColor(255, 128, 0), QColor(255, 208, 0), QColor(255, 0, 0), QColor(0, 80, 255),
                                  QColor(0, 200, 60), QColor(255, 255, 255), QColor(0, 0, 0) };
        for(const QColor &c : colors)
        {
            QPushButton *b = new QPushButton;
            b->setFixedSize(26, 26);
            b->setToolTip(c.name());
            b->setStyleSheet(QString("background-color: %1; border: 1px solid #555;").arg(c.name()));
            QObject::connect(b, &QPushButton::clicked, this, [this, c]()
            {
                QColor nc = c;
                nc.setAlpha(Current.alpha());
                setColor(nc);
            });
            presets->addWidget(b);
        }
        presets->addStretch();
        right->addLayout(presets);
        right->addStretch();
        main->addLayout(right);

        QVBoxLayout *outer = new QVBoxLayout(this);
        outer->addLayout(main);
        QDialogButtonBox *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        QObject::connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
        QObject::connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
        outer->addWidget(box);

        //wiring
        Wheel->Changed = [this]()
        {
            QColor c = QColor::fromHsvF(Wheel->Hue, Wheel->Saturation, Wheel->Value);
            c.setAlpha(Current.alpha());
            setColor(c, true);
        };
        QObject::connect(ValueSlider, &QSlider::valueChanged, this, [this](int v)
        {
            Wheel->Value = v/1000.0f;
            QColor c = QColor::fromHsvF(Wheel->Hue, Wheel->Saturation, Wheel->Value);
            c.setAlpha(Current.alpha());
            setColor(c, true);
        });
        QObject::connect(AlphaSlider, &QSlider::valueChanged, this, [this](int v)
        {
            QColor c = Current;
            c.setAlpha(v);
            setColor(c, true);
        });
        for(int i=0; i<4; i++)
        {
            QObject::connect(Int[i], QOverload<int>::of(&QSpinBox::valueChanged), this, [this, i](int v)
            {
                QColor c = Current;
                if(i == 0) c.setRed(v); else if(i == 1) c.setGreen(v); else if(i == 2) c.setBlue(v); else c.setAlpha(v);
                setColor(c);
            });
            QObject::connect(Float[i], QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, [this, i](double v)
            {
                QColor c = Current;
                if(i == 0) c.setRedF(v); else if(i == 1) c.setGreenF(v); else if(i == 2) c.setBlueF(v); else c.setAlphaF(v);
                setColor(c);
            });
        }
        QObject::connect(Hex, &QLineEdit::editingFinished, this, [this]()
        {
            QString t = Hex->text().trimmed();
            if(!t.startsWith('#')) t.prepend('#');
            QColor c;
            if(t.size() == 9) { c = QColor::fromString("#" + t.mid(7, 2) + t.mid(1, 6)); } //#RRGGBBAA
            else c = QColor::fromString(t);
            if(c.isValid()) { if(!UseAlpha) c.setAlpha(255); setColor(c); }
        });

        QColor start = initial.isValid() ? initial : QColor(Qt::white);
        if(!alpha) start.setAlpha(255);
        OldPreview->setStyleSheet(QString("background-color: %1;").arg(start.name()));
        setColor(start);
    }

    QColor color() const { return Current; }

    /* Like QColorDialog::getColor: invalid color on cancel */
    static QColor getColor(const QColor &initial, QWidget *parent, const QString &title, bool alpha)
    {
        ColorWheelDialog d(initial, title, alpha, parent);
        if(d.exec() != QDialog::Accepted) return QColor();
        return d.color();
    }

private:
    void setColor(const QColor &c, bool fromWheel = false)
    {
        Current = c;
        if(!fromWheel)
        {
            const float h = float(c.hsvHueF()), s = float(c.hsvSaturationF()), v = float(c.valueF());
            if(h >= 0) Wheel->Hue = float(h); //achromatic colors keep the hue
            Wheel->Saturation = float(s);
            Wheel->Value = float(v);
            Wheel->update();
        }
        QSignalBlocker b1(ValueSlider), b2(AlphaSlider), b3(Hex);
        ValueSlider->setValue(qRound(Wheel->Value*1000));
        AlphaSlider->setValue(c.alpha());
        const int iv[] = {c.red(), c.green(), c.blue(), c.alpha()};
        for(int i=0; i<4; i++)
        {
            QSignalBlocker bi(Int[i]), bf(Float[i]);
            Int[i]->setValue(iv[i]);
            Float[i]->setValue(iv[i]/255.0);
        }
        QString hex = c.name().toUpper();
        if(UseAlpha) hex += QString("%1").arg(c.alpha(), 2, 16, QChar('0')).toUpper();
        Hex->setText(hex);
        NewPreview->setStyleSheet(QString("background-color: %1;").arg(c.name()));
    }

    QColor Old, Current;
    bool UseAlpha;
    ColorWheelWidget *Wheel;
    QSlider *ValueSlider, *AlphaSlider;
    QLabel *AlphaLabel, *OldPreview, *NewPreview;
    QSpinBox *Int[4];
    QDoubleSpinBox *Float[4];
    QLineEdit *Hex;
};

#endif // COLORWHEELDIALOG_H
