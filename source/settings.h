#ifndef SETTINGS_H
#define SETTINGS_H

#include <QDialog>
#include <QSettings>
#include <QString>
#include <QHash>
#include <QColor>
#include <functional>

namespace Ui {
class settings;
}

/* The settings in two files next to the program:
   editor.ini - how the editor works and looks (modes, colors, display);
                can be passed on with the editor
   user.ini   - what belongs to the user: author, game folders, mesh
                folders, recently opened files, last folders
   The keys go to their file by name (IsUserKey). */
class EditorSettings
{
public:
    EditorSettings(const QString &editorPath, const QString &userPath);
    ~EditorSettings();
    static bool IsUserKey(const QString &key);
    QVariant value(const QString &key, const QVariant &defaultValue = QVariant()) const;
    void setValue(const QString &key, const QVariant &value);
    void remove(const QString &key);
    bool contains(const QString &key) const;
    void sync();
    void beginGroup(const QString &prefix);
    void endGroup();
    QStringList childGroups() const;
private:
    QSettings *Editor, *User;
    QStringList Groups;
    QString Full(const QString &key) const { return Groups.isEmpty() ? key : Groups.join('/') + "/" + key; }
    QSettings *For(const QString &key) const { return IsUserKey(Full(key)) ? User : Editor; }
};

/* Settings used by the views and the file writer (EditorPrefs.h) from the ini */
void LoadEditorPrefs(EditorSettings *ini);

class settings : public QDialog
{
    Q_OBJECT
    
public:
    explicit settings(QWidget *parent = 0);
    ~settings();

    /* Save settings */
    void SaveSettings();
    QString readsetting(QString key1);

    EditorSettings *appsett;

signals:
    void SettingsUpdated();
private slots:
    void on_buttonBox_accepted();

    void on_pushButton_clicked();

    void on_pushButton_2_clicked();

    void on_listWidget_currentRowChanged(int currentRow);

    void on_pushButton_3_clicked();

    void on_pushButton_4_clicked();

private:
    Ui::settings *ui;
    /* Fields of the pages Rigs of Rods, Editing, Saving, View and General
       (start): read, written and reset per page */
    struct Bind { int page; std::function<void()> load, save, reset; };
    QList<Bind> Binds;
    void BuildPages();
    void LoadBinds();
    void showEvent(QShowEvent *);


    //Vehicle type the editor starts with: Rigs of Rods or BeamNG (menus, tabs)
    class QRadioButton *VehicleRoR = nullptr, *VehicleBeamNG = nullptr;

    //Colors
    QColor bg_color;
    QColor grid_color;
    //Editor colors (selection rectangle, nodes, ...), see EditorColorDefs()
    QHash<QString, QColor> EditColors;
    QHash<QString, class QPushButton*> ColorButtons;
    void LoadColors();
    void UpdateColorButtons();

};

#endif // SETTINGS_H
