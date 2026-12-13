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
#include "EditorPrefs.h"
#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QCheckBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QDialogButtonBox>
#include <QDir>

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

    BuildPages();
    QVector <QString> pages = { tr("General"), tr("Rigs of Rods"), tr("BeamNG"), tr("Editing"), tr("Saving"), tr("View"), tr("Colors") };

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
    for(const Bind &b : Binds) b.save();
    appsett->sync();
    LoadEditorPrefs(appsett);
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
    LoadBinds();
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
                                      "rorveh", "rormap", "ror_mesh_folders", "ror_user_folder", "new_vehicle_type" };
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

/* ===== Pages Rigs of Rods, Editing, Saving, View; start on General ===== */

void LoadEditorPrefs(EditorSettings *ini)
{
    EditorPrefs &p = Prefs();
    p.UndoSteps = qBound(1, ini->value("undo_steps", 100).toInt(), 1000);
    p.MoveStep = float(qBound(0.0001, ini->value("move_step", 0.1).toDouble(), 10.0));
    p.ConfirmDelete = ini->value("confirm_delete", true).toBool();
    p.AutosaveMinutes = qBound(0, ini->value("autosave_minutes", 0).toInt(), 120);
    p.BackupCount = qBound(0, ini->value("backup_count", 1).toInt(), 9);
    p.NodeDecimals = qBound(1, ini->value("node_decimals", 4).toInt(), 6);
    p.LineEndings = qBound(0, ini->value("line_endings", 0).toInt(), 2);
    p.EditorComments = ini->value("editor_comments", true).toBool();
    p.RightRotates = ini->value("view_right_rotates", true).toBool();
    p.ZoomInvert = ini->value("view_zoom_invert", false).toBool();
    p.ZoomSpeed = float(qBound(0.1, ini->value("view_zoom_speed", 1.0).toDouble(), 5.0));
    p.FitView = ini->value("view_fit", true).toBool();
    p.Antialiasing = ini->value("view_antialiasing", 0).toInt();
    p.TextureMax = ini->value("texture_max", 0).toInt();
}

void settings::LoadBinds()
{
    for(const Bind &b : Binds) b.load();
}

void settings::BuildPages()
{
    //a larger dialog for the pages
    resize(880, 620);
    setMinimumSize(880, 620);
    ui->listWidget->setGeometry(10, 10, 161, 620 - 66);
    ui->stackedWidget->setGeometry(180, 10, 880 - 190, 620 - 66);
    ui->buttonBox->setGeometry(10, 620 - 48, 880 - 20, 40);

    auto page = [this](int index, const QString &title) -> QVBoxLayout*
    {
        QScrollArea *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        QWidget *w = new QWidget;
        QVBoxLayout *v = new QVBoxLayout(w);
        v->setContentsMargins(4, 0, 10, 4);
        v->addWidget(new QLabel("<b style='font-size:13pt'>" + title + "</b>"));
        scroll->setWidget(w);
        ui->stackedWidget->insertWidget(index, scroll);
        return v;
    };
    auto group = [](QVBoxLayout *v, const QString &title) -> QFormLayout*
    {
        QGroupBox *g = new QGroupBox(title);
        QFormLayout *f = new QFormLayout(g);
        f->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        v->addWidget(g);
        return f;
    };
    auto note = [](QFormLayout *f, const QString &text)
    {
        QLabel *l = new QLabel(text);
        l->setWordWrap(true);
        l->setStyleSheet("color: #666;");
        f->addRow(QString(), l);
    };
    //fields bound to a key (page: its index in the list on the left)
    auto check = [this](QFormLayout *f, int pg, const QString &text, const QString &key, bool def, const QString &tip)
    {
        QCheckBox *c = new QCheckBox(text);
        c->setToolTip(tip);
        f->addRow(QString(), c);
        Binds.append({ pg, [=]() { c->setChecked(appsett->value(key, def).toBool()); },
                           [=]() { appsett->setValue(key, c->isChecked()); },
                           [=]() { c->setChecked(def); } });
        return c;
    };
    auto spin = [this](QFormLayout *f, int pg, const QString &text, const QString &key, int def, int mn, int mx,
                       const QString &suffix, const QString &special)
    {
        QSpinBox *s = new QSpinBox;
        s->setRange(mn, mx);
        s->setSuffix(suffix);
        if(!special.isEmpty()) s->setSpecialValueText(special);
        s->setMaximumWidth(140);
        f->addRow(text, s);
        Binds.append({ pg, [=]() { s->setValue(appsett->value(key, def).toInt()); },
                           [=]() { appsett->setValue(key, s->value()); },
                           [=]() { s->setValue(def); } });
        return s;
    };
    auto dspin = [this](QFormLayout *f, int pg, const QString &text, const QString &key, double def, double mn, double mx,
                        double step, int dec, const QString &suffix)
    {
        QDoubleSpinBox *s = new QDoubleSpinBox;
        s->setRange(mn, mx); s->setSingleStep(step); s->setDecimals(dec); s->setSuffix(suffix);
        s->setMaximumWidth(140);
        f->addRow(text, s);
        Binds.append({ pg, [=]() { s->setValue(appsett->value(key, def).toDouble()); },
                           [=]() { appsett->setValue(key, s->value()); },
                           [=]() { s->setValue(def); } });
        return s;
    };
    typedef QList<QPair<QString, QVariant>> Items;
    auto combo = [this](QFormLayout *f, int pg, const QString &text, const QString &key, const QVariant &def, const Items &items)
    {
        QComboBox *c = new QComboBox;
        for(const auto &it : items) c->addItem(it.first, it.second);
        c->setMaximumWidth(300);
        f->addRow(text, c);
        auto pick = [c](const QVariant &val)
        {
            int at = 0;
            for(int i=0; i<c->count(); i++) if(c->itemData(i).toString() == val.toString()) at = i;
            c->setCurrentIndex(at);
        };
        Binds.append({ pg, [=]() { pick(appsett->value(key, def)); },
                           [=]() { appsett->setValue(key, c->currentData()); },
                           [=]() { pick(def); } });
        return c;
    };
    auto pathRow = [this](QLineEdit *edit, bool folder, const QString &title) -> QWidget*
    {
        QWidget *w = new QWidget;
        QHBoxLayout *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        QPushButton *b = new QPushButton("...");
        b->setFixedWidth(32);
        h->addWidget(edit, 1);
        h->addWidget(b);
        connect(b, &QPushButton::clicked, this, [=]()
        {
            const QString p = folder ? QFileDialog::getExistingDirectory(this, title, edit->text())
                                     : QFileDialog::getOpenFileName(this, title, edit->text());
            if(!p.isEmpty()) edit->setText(QDir::toNativeSeparators(p));
        });
        return w;
    };
    const QString userTip = tr("Stored in user.ini (not passed on with the editor)");

    /* General: start (the page is laid out by hand) */
    {
        QWidget *general = ui->stackedWidget->widget(0);
        QGroupBox *g = new QGroupBox(tr("Start"), general);
        g->setGeometry(0, general->minimumHeight() + 4, 461, 96);
        QFormLayout *f = new QFormLayout(g);
        combo(f, 0, tr("At the start"), "start_open_last", false,
              Items{ { tr("Start page"), false }, { tr("Open the last vehicle or project"), true } });
        spin(f, 0, tr("Recently opened"), "recent_max", 10, 5, 30, tr(" files"), QString())->setToolTip(userTip);
        general->setMinimumHeight(g->geometry().bottom() + 10);
    }

    /* Rigs of Rods */
    {
        QVBoxLayout *v = page(1, tr("Rigs of Rods"));
        QFormLayout *game = group(v, tr("Game"));
        ui->lineEdit_5->setToolTip(userTip);
        game->addRow(tr("RoR program (RoR.exe)"), pathRow(ui->lineEdit_5, false, tr("RoR.exe")));
        QLineEdit *userFolder = new QLineEdit;
        userFolder->setPlaceholderText(tr("Documents\\My Games\\Rigs of Rods"));
        userFolder->setToolTip(userTip);
        game->addRow(tr("User folder"), pathRow(userFolder, true, tr("RoR user folder")));
        Binds.append({ 1, [=]() { userFolder->setText(QDir::toNativeSeparators(appsett->value("ror_user_folder").toString())); },
                          [=]() { appsett->setValue("ror_user_folder", QDir::fromNativeSeparators(userFolder->text().trimmed())); },
                          [=]() { userFolder->setText(QDir::toNativeSeparators(QDir(QDir::homePath()).filePath("Documents/My Games/Rigs of Rods"))); } });
        note(game, tr("Its mods, vehicles and packs folders are searched for meshes and textures; a test can copy the vehicle into its mods folder."));

        QFormLayout *mesh = group(v, tr("Meshes and textures"));
        QPlainTextEdit *folders = new QPlainTextEdit;
        folders->setPlaceholderText(tr("one folder per line, e.g. the resources folder of RoR"));
        folders->setFixedHeight(72);
        folders->setToolTip(userTip);
        QPushButton *addFolder = new QPushButton(tr("Add folder ..."));
        QWidget *fw = new QWidget;
        QVBoxLayout *fv = new QVBoxLayout(fw);
        fv->setContentsMargins(0, 0, 0, 0);
        fv->addWidget(folders);
        fv->addWidget(addFolder, 0, Qt::AlignLeft);
        mesh->addRow(tr("Search folders"), fw);
        connect(addFolder, &QPushButton::clicked, this, [=]()
        {
            const QString d = QFileDialog::getExistingDirectory(this, tr("Mesh folder"));
            if(!d.isEmpty()) folders->appendPlainText(QDir::toNativeSeparators(d));
        });
        Binds.append({ 1, [=]()
                          {
                              QStringList l;
                              for(const QString &x : appsett->value("ror_mesh_folders").toStringList()) l << QDir::toNativeSeparators(x);
                              folders->setPlainText(l.join("\n"));
                          },
                          [=]()
                          {
                              QStringList l;
                              for(const QString &x : folders->toPlainText().split('\n')) if(!x.trimmed().isEmpty()) l << QDir::fromNativeSeparators(x.trimmed());
                              appsett->setValue("ror_mesh_folders", l);
                          },
                          [=]() { folders->clear(); } });
        check(mesh, 1, tr("Textures on at the start"), "ror_view/Textures", true, QString());
        combo(mesh, 1, tr("Max. texture size"), "texture_max", 0,
              Items{ { tr("as large as the graphics card allows"), 0 }, { "4096 px", 4096 }, { "2048 px", 2048 }, { "1024 px", 1024 }, { "512 px", 512 } });
        note(mesh, tr("Smaller textures need less graphics memory (old drivers, many meshes). Applies to textures loaded afterwards."));

        QFormLayout *test = group(v, tr("Test in the game (File > Test in Rigs of Rods, Ctrl+T)"));
        QLineEdit *args = new QLineEdit;
        test->addRow(tr("Command line"), args);
        Binds.append({ 1, [=]() { args->setText(appsett->value("ror_test_args", "-map %map% -truck %truck%").toString()); },
                          [=]() { appsett->setValue("ror_test_args", args->text()); },
                          [=]() { args->setText("-map %map% -truck %truck%"); } });
        ui->lineEdit_6->setPlaceholderText(tr("empty: the open vehicle"));
        ui->lineEdit_6->setToolTip(userTip);
        ui->lineEdit_7->setToolTip(userTip);
        test->addRow(tr("Vehicle (%truck%)"), ui->lineEdit_6);
        test->addRow(tr("Map (%map%)"), ui->lineEdit_7);
        check(test, 1, tr("Save the vehicle before starting"), "ror_test_save", true, QString());
        check(test, 1, tr("Copy the vehicle's folder into the mods folder first"), "ror_test_copy_mods", false,
              tr("Only when the vehicle is not in the RoR user folder already"));
        v->addStretch();
        ui->groupBox_4->hide();   //its fields moved here
    }

    /* Editing */
    {
        QVBoxLayout *v = page(3, tr("Editing"));
        QFormLayout *f = group(v, tr("Editing"));
        spin(f, 3, tr("Undo steps"), "undo_steps", 100, 10, 1000, QString(), QString());
        dspin(f, 3, tr("Move step with Ctrl"), "move_step", 0.1, 0.001, 10.0, 0.01, 3, " m");
        check(f, 3, tr("Ask before deleting more than one node or beam"), "confirm_delete", true, QString());
        v->addStretch();
    }

    /* Saving */
    {
        QVBoxLayout *v = page(4, tr("Saving"));
        QFormLayout *f = group(v, tr("Project"));
        spin(f, 4, tr("Save automatically every"), "autosave_minutes", 0, 0, 120, tr(" min"), tr("off"));
        note(f, tr("Only a RoR project that has a file (saved once with File > Save project)."));
        QFormLayout *veh = group(v, tr("Vehicle file"));
        spin(veh, 4, tr("Backups before overwriting"), "backup_count", 1, 0, 9, QString(), tr("none"))
            ->setToolTip(tr("file.truck.bak is the newest, .bak2 ... the older ones"));
        spin(veh, 4, tr("Decimals of new nodes"), "node_decimals", 4, 1, 6, QString(), QString());
        combo(veh, 4, tr("Line endings"), "line_endings", 0,
              Items{ { tr("as in the file"), 0 }, { tr("Windows (CRLF)"), 1 }, { tr("Unix (LF)"), 2 } });
        check(veh, 4, tr("Comments \";added nodes (NodeBeam Editor)\" ..."), "editor_comments", true, QString());
        v->addStretch();
    }

    /* View */
    {
        QVBoxLayout *v = page(5, tr("View"));
        QFormLayout *f = group(v, tr("Mouse"));
        check(f, 5, tr("Right button rotates as well (the middle one always)"), "view_right_rotates", true, QString());
        check(f, 5, tr("Invert the zoom of the wheel"), "view_zoom_invert", false, QString());
        dspin(f, 5, tr("Zoom speed"), "view_zoom_speed", 1.0, 0.2, 5.0, 0.1, 1, " x");
        QFormLayout *d = group(v, tr("3D view"));
        check(d, 5, tr("Whole vehicle in view on load and Isometric"), "view_fit", true, QString());
        combo(d, 5, tr("Antialiasing (after a restart)"), "view_antialiasing", 0,
              Items{ { tr("off"), 0 }, { "2x", 2 }, { "4x", 4 }, { "8x", 8 } });
        note(d, tr("Grid size and the other display options are in the Display tab."));
        v->addStretch();
    }

    for(QLabel *l : ui->page_2->findChildren<QLabel*>()) if(l->text() == "Testing") l->setText("<b>BeamNG</b>");
        /* buttons: defaults of the page, apply */
    QPushButton *defaults = ui->buttonBox->addButton(tr("Defaults for this page"), QDialogButtonBox::ResetRole);
    connect(defaults, &QPushButton::clicked, this, [this]()
    {
        const int pg = ui->stackedWidget->currentIndex();
        for(const Bind &b : Binds) if(b.page == pg) b.reset();
    });
    QPushButton *apply = ui->buttonBox->addButton(QDialogButtonBox::Apply);
    connect(apply, &QPushButton::clicked, this, [this]() { SaveSettings(); emit SettingsUpdated(); });
    LoadBinds();
    LoadEditorPrefs(appsett);
}
