#include "settings.h"
#include "ui_settings.h"
#include <QSettings>
#include <QFile>
#include <QFileDialog>
#include <QColorDialog>
#include "colorwheeldialog.h"
#include <QListWidget>
#include <QListWidgetItem>
#include <QRadioButton>
#include <QLabel>
#include <QFrame>
#include <QButtonGroup>
#include <QGroupBox>
#include <QPushButton>
#include "NodeBeam.h"

settings::settings(QWidget *parent) :
    QDialog(parent),
    ui(new Ui::settings)
{
    ui->setupUi(this);

    appsett = new EditorSettings(qApp->applicationDirPath() + "/editor.ini", qApp->applicationDirPath() + "/user.ini");
    ui->lineEdit->setText(appsett->value("author").toString());
    ui->lineEdit_2->setText(appsett->value("beamnglocation").toString());
    ui->lineEdit_3->setText(appsett->value("currentvehicle").toString());
    ui->lineEdit_4->setText(appsett->value("currentlevel").toString());
    ui->lineEdit_5->setText(appsett->value("rorlocation").toString());
    ui->lineEdit_6->setText(appsett->value("rorveh").toString());
    ui->lineEdit_7->setText(appsett->value("rormap").toString());



    //EditorMode
    if(appsett->value("editor_mode") == "1")
    {
        ui->radioButton->setChecked(1);
        ui->radioButton_2->setChecked(0);
    }
    else    //"2" or not set: Rigs of Rods axes are the standard
    {
        ui->radioButton->setChecked(0);
        ui->radioButton_2->setChecked(1);
    }


    //Vehicle type: what the editor shows (menus, tabs) after the start
    {
        QWidget *page = ui->frame_3->parentWidget();
        QFrame *frame = new QFrame(page);
        frame->setGeometry(0, ui->frame_3->geometry().bottom() + 10, ui->frame_3->width(), 70);
        QLabel *label = new QLabel(tr("Vehicle type (menus and tabs at the start)"), frame);
        label->setGeometry(0, 0, 251, 20);
        VehicleRoR = new QRadioButton(tr("Rigs of Rods"), frame);
        VehicleRoR->setGeometry(260, 0, 161, 30);
        VehicleBeamNG = new QRadioButton(tr("BeamNG"), frame);
        VehicleBeamNG->setGeometry(260, 40, 161, 30);
        QButtonGroup *group = new QButtonGroup(frame);
        group->addButton(VehicleRoR);
        group->addButton(VehicleBeamNG);
        const bool ror = appsett->value("vehicle_mode", "ror").toString() != "beamng";   //RoR unless BeamNG was chosen
        VehicleRoR->setChecked(ror);
        VehicleBeamNG->setChecked(!ror);
        if(page->minimumHeight() < frame->geometry().bottom() + 10) page->setMinimumHeight(frame->geometry().bottom() + 10);
    }

    //Color buttons
    QString stylesheet;
    bg_color.setRgb(appsett->value("bg_color_r").toInt(),appsett->value("bg_color_g").toInt(),appsett->value("bg_color_b").toInt());
    grid_color.setRgb(appsett->value("grid_color_r").toInt(),appsett->value("grid_color_g").toInt(),appsett->value("grid_color_b").toInt());
    stylesheet = QString("background-color: %1").arg(bg_color.name());
    ui->pushButton_2->setStyleSheet(stylesheet);
    stylesheet = QString("background-color: %1").arg(grid_color.name());
    ui->pushButton_3->setStyleSheet(stylesheet);

    //More colors: label + color button in two columns in the Colors group
    {
        QGroupBox *g = ui->groupBox_3;
        g->setGeometry(g->x(), g->y(), 471, 280);
        auto place = [](QFrame *f, QLabel *l, QPushButton *b, int row, int col)
        {
            f->setGeometry(10 + col*230, 22 + row*36, 225, 31);
            l->setGeometry(0, 0, 185, 31);
            b->setGeometry(192, 0, 31, 31);
        };
        place(ui->frame, ui->label_8, ui->pushButton_2, 0, 0);
        place(ui->frame_2, ui->label_9, ui->pushButton_3, 0, 1);
        const QVector<EditorColorDef> &defs = EditorColorDefs();
        for(int i=0; i<defs.size(); i++)
        {
            QFrame *f = new QFrame(g);
            f->setFrameShape(ui->frame->frameShape());
            f->setFrameShadow(ui->frame->frameShadow());
            QLabel *l = new QLabel(tr(defs.at(i).label), f);
            l->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            QPushButton *b = new QPushButton(f);
            place(f, l, b, (i + 2)/2, (i + 2)%2);
            const QString key = QString::fromLatin1(defs.at(i).key);
            const QString label = tr(defs.at(i).label);
            ColorButtons.insert(key, b);
            connect(b, &QPushButton::clicked, this, [this, key, label]()
            {
                const QColor c = ColorWheelDialog::getColor(EditColors.value(key), this, tr("Choose color: %1").arg(label), true);
                if(c.isValid()) { EditColors[key] = c; UpdateColorButtons(); } //cancel keeps the old color
            });
        }
        QPushButton *reset = new QPushButton(tr("Default colors"), g);
        reset->setToolTip(tr("Back to the standard colors (not background and grid)"));
        reset->setGeometry(10, 22 + ((defs.size() + 3)/2)*36 + 2, 140, 28);
        connect(reset, &QPushButton::clicked, this, [this]()
        {
            for(const EditorColorDef &d : EditorColorDefs()) EditColors[QString::fromLatin1(d.key)] = QColor(QString::fromLatin1(d.def));
            UpdateColorButtons();
        });
        LoadColors();
    }

    QVector <QString> pages;
    pages.resize(3);
    pages[0] = "General";
    pages[1] = "Testing";
    pages[2] = "UI";

    for(int i=0; i<pages.size(); i++)
    {
        QListWidgetItem *item5 = new QListWidgetItem;
        item5->setText(pages[i]);
        ui->listWidget->addItem(item5);

    }
}

settings::~settings()
{
    delete ui;
}

QString settings::readsetting(QString key1)
{
    QString setting;
    setting = appsett->value(key1).toString();
    return setting;
}

void settings::SaveSettings()
{
    appsett->setValue("author", ui->lineEdit->text());
    appsett->setValue("beamnglocation", ui->lineEdit_2->text());
    appsett->setValue("currentvehicle", ui->lineEdit_3->text());
    appsett->setValue("currentlevel", ui->lineEdit_4->text());
    appsett->setValue("bg_color_r", bg_color.red());
    appsett->setValue("bg_color_g", bg_color.green());
    appsett->setValue("bg_color_b", bg_color.blue());
    appsett->setValue("grid_color_r", grid_color.red());
    appsett->setValue("grid_color_g", grid_color.green());
    appsett->setValue("grid_color_b", grid_color.blue());
    for(auto it = EditColors.constBegin(); it != EditColors.constEnd(); ++it)
        appsett->setValue("color_" + it.key(), it.value().name(QColor::HexArgb));
    if(ui->radioButton->isChecked())
    {
        appsett->setValue("editor_mode", "1");
    }
    else if(ui->radioButton_2->isChecked())
    {
        appsett->setValue("editor_mode", "2");
    }

    if(VehicleRoR) appsett->setValue("vehicle_mode", VehicleRoR->isChecked() ? "ror" : "beamng");
    appsett->setValue("rorlocation", ui->lineEdit_5->text());
    appsett->setValue("rorveh", ui->lineEdit_6->text());
    appsett->setValue("rormap", ui->lineEdit_7->text());
}

void settings::on_buttonBox_accepted()
{
    SaveSettings();
    emit SettingsUpdated();
}

/* Locate BeamNG exe */
void settings::on_pushButton_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this);
    if (!fileName.isEmpty())
    {
        ui->lineEdit_2->setText(fileName);
    }
}

//Background color chooser
void settings::on_pushButton_2_clicked()
{
    QString stylesheet;
    const QColor chosen = ColorWheelDialog::getColor(bg_color, this, "Choose background color", true);
    if(chosen.isValid()) //cancel keeps the old color
    {
        bg_color = chosen;
        stylesheet = QString("background-color: %1").arg(bg_color.name());
        ui->pushButton_2->setStyleSheet(stylesheet);

    }
}

void settings::on_listWidget_currentRowChanged(int currentRow)
{
    ui->stackedWidget->setCurrentIndex(currentRow);
}


void settings::showEvent(QShowEvent *)
{
    LoadColors(); //Cancel keeps the stored colors
    //show the stored vehicle type again (Cancel keeps the old one)
    if(VehicleRoR)
    {
        const bool ror = appsett->value("vehicle_mode", "ror").toString() != "beamng";   //RoR unless BeamNG was chosen
        VehicleRoR->setChecked(ror);
        VehicleBeamNG->setChecked(!ror);
    }

}

/* Change grid color */
void settings::on_pushButton_3_clicked()
{
    QString stylesheet;
    const QColor chosen = ColorWheelDialog::getColor(grid_color, this, "Choose grid color", true);
    if(chosen.isValid()) //cancel keeps the old color
    {
        grid_color = chosen;
        stylesheet = QString("background-color: %1").arg(grid_color.name());
        ui->pushButton_3->setStyleSheet(stylesheet);

    }
}

/* Locate RoR exe */
void settings::on_pushButton_4_clicked()
{
    QString fileName = QFileDialog::getOpenFileName(this);
    if (!fileName.isEmpty())
    {
        ui->lineEdit_5->setText(fileName);
    }
}

/* Editor colors: stored value or the default */
void settings::LoadColors()
{
    for(const EditorColorDef &d : EditorColorDefs())
    {
        const QString key = QString::fromLatin1(d.key);
        QColor c(appsett->value("color_" + key).toString());
        if(!c.isValid()) c = QColor(QString::fromLatin1(d.def));
        EditColors[key] = c;
    }
    UpdateColorButtons();
}

void settings::UpdateColorButtons()
{
    for(auto it = ColorButtons.constBegin(); it != ColorButtons.constEnd(); ++it)
    {
        const QColor c = EditColors.value(it.key());
        it.value()->setStyleSheet(QString("background-color: rgba(%1, %2, %3, %4); border: 1px solid #808080")
                                  .arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha()));
        it.value()->setToolTip(c.name(QColor::HexArgb));
    }
}

/* ===== editor.ini and user.ini ===== */

EditorSettings::EditorSettings(const QString &editorPath, const QString &userPath)
{
    Editor = new QSettings(editorPath, QSettings::IniFormat);
    User = new QSettings(userPath, QSettings::IniFormat);
    //older versions kept everything in editor.ini: the user's part moves to user.ini
    bool moved = false;
    for(const QString &k : Editor->allKeys())
    {
        if(!IsUserKey(k)) continue;
        if(!User->contains(k)) User->setValue(k, Editor->value(k));
        Editor->remove(k);
        moved = true;
    }
    if(moved) { User->sync(); Editor->sync(); }
}

EditorSettings::~EditorSettings()
{
    sync();
    delete Editor;
    delete User;
}

/* What belongs to the user, not to the editor */
bool EditorSettings::IsUserKey(const QString &key)
{
    static const QStringList user = { "author", "beamnglocation", "currentvehicle", "currentlevel", "rorlocation",
                                      "rorveh", "rormap", "ror_mesh_folders", "new_vehicle_type" };
    const QString name = key.section('/', -1);
    return user.contains(key) || name.startsWith("last_") || key.contains("recent");
}

QVariant EditorSettings::value(const QString &key, const QVariant &defaultValue) const { return For(key)->value(key, defaultValue); }
void EditorSettings::setValue(const QString &key, const QVariant &value) { For(key)->setValue(key, value); }
void EditorSettings::remove(const QString &key) { Editor->remove(key); User->remove(key); }
bool EditorSettings::contains(const QString &key) const { return For(key)->contains(key); }
void EditorSettings::sync() { Editor->sync(); User->sync(); }
void EditorSettings::beginGroup(const QString &prefix) { Groups << prefix; Editor->beginGroup(prefix); User->beginGroup(prefix); }
void EditorSettings::endGroup() { if(!Groups.isEmpty()) Groups.removeLast(); Editor->endGroup(); User->endGroup(); }
QStringList EditorSettings::childGroups() const
{
    QStringList g = Editor->childGroups();
    for(const QString &x : User->childGroups()) if(!g.contains(x)) g << x;
    return g;
}
