#pragma once

#include <QMainWindow>
#include <QWidget>
#include <QListWidgetItem>
#include <QListWidget>
#include <QAbstractButton>
#include <QJsonObject>
#include <QTreeWidget>
#include <QTime>
#include <QElapsedTimer>
#include <QLabel>
#include <QPlainTextEdit>
#include <QStackedWidget>
#include <QPointer>
#include <QTabWidget>
#include <QTextBrowser>
#include <QScrollArea>
#include <QHash>
#include <QFrame>
#include "WorkPlanes.h"
#include "RoRAnimation.h"
#include <QPointer>
#include <QVBoxLayout>
#include <QDialog>
#include <QLineEdit>
#include <functional>
#include <functional>
#include <QTimer>
#include <QAction>
#include <QDialog>

#include "NodeBeam.h"
#include "beamdefaultsdialog.h"
#include "settings.h"
#include "htmlinputdialog.h"
#include "jbeamtextbox.h"

namespace Ui {
class MainWindow;

}


class GLWidget;
class GLWidgetOrtho;
class NodeBeam;
class MainWindow : public QMainWindow
{
    Q_OBJECT
    
public:
    explicit MainWindow(QWidget *parent = 0);
    ~MainWindow();

//    NodeBeam *ActiveNodeBeams;
    settings * AppSettings;
    QLabel * StatusBar_info;
    QLabel * StatusBar_mode;
    QLabel * StatusBar_nodecount;
    QLabel * StatusBar_beamcount;

    bool *TexboxOutdated;

    void OpenJBEAM_cmdargument(QString fileName);

public slots:
    void MainNodeBeamUpdated();
    void SettingsUpdated();
    void UpdateSelection();
    void Picked3D(int node, int beam, int kind, int index, int mode);
    void CinecamRectSelected(int index);
    void RoRElementActivated(int kind, int index);
    void RoRElementMoved(int kind, int index);
    void PointerSelectClicked();
    QStringList RoRFileFilters(bool open);
    void ShowContextMenu_Beams(const QPoint &position);
    void JBEAM_AddNode();
    void JBEAM_AddBeam();
    void JBEAM_AddArrayItem(int ListType_id);
    int JBEAM_AddComment(int CursorPos, QString Comment);
    void JBEAM_UpdateSelectedNodes();
    void JBEAM_UpdateAllNodes();
    void JBEAM_Update();
    void AdjustBlueprint(int WidgetID);
    void LUA_message(QString msg);
    void PrintNodePicked(int node_id);
    void LUA_JBEAM_Get(); //Returns jbeam textbox contents
    void LUA_JBEAM_Set(QString text);
    void htmlinputdialog(QString html);

    void nodeCountChanged(int count);
    void beamCountChanged(int count);

signals:
    void ZoomChanged();

private slots:
    //oid on_pushButton_clicked();

    //void on_pushButton_2_clicked();

    void on_actionOpen_triggered();
    void on_actionNew_triggered();
    void on_pushButton_6_clicked();
    void on_lineEdit_zcoordinate_textChanged(const QString &arg1);
    void on_checkBox_gridsnap_stateChanged(int arg1);
    void on_treeWidget_itemSelectionChanged();
    void on_pushButton_5_clicked();
    void on_pushButton_13_clicked();
    void on_treeWidget_itemCollapsed(QTreeWidgetItem *item);
    void on_treeWidget_itemExpanded(QTreeWidgetItem *item);
    void on_treeWidget_2_itemCollapsed(QTreeWidgetItem *item);
    void on_treeWidget_2_itemExpanded(QTreeWidgetItem *item);
    void on_actionExport_to_BeamNG_triggered();
    void on_treeWidget_2_itemSelectionChanged();
    void on_spinBox_valueChanged(int arg1);
    void on_pushButton_16_clicked();
    void on_comboBox_currentIndexChanged(const QString &arg1);
    void on_comboBox_currentIndexChanged(int index);
    void on_comboBox_2_currentIndexChanged(const QString &arg1);
    void on_pushButton_19_clicked();
    void on_pushButton_9_clicked();
    void on_pushButton_20_clicked();
    void on_pushButton_21_hidebeams_clicked();
    void on_pushButton_22_shownodenumbers_clicked();
    void on_actionImport_BeamNG_triggered();
    void on_actionImport_OBJ_triggered();
    void ImportOBJ(const QString &fileName);
    void on_actionImport_Rigs_of_Rods_triggered();
    void on_pushButton_3_clicked();
    void on_pushButton_DeleteNode_clicked();
    void on_actionExit_triggered();


    void on_pushButton_21_clicked();
    void on_actionExport_to_Rigs_of_Rods_triggered();
    void on_actionSave_As_triggered();
    void on_pushButton_14_clicked();
    void on_toolButton_clicked();
    void on_toolButton_2_clicked();
    void on_toolButton_3_clicked();
    void on_toolButton_4_clicked();
    void on_toolButton_7_clicked();
    void on_toolButton_6_clicked();
    void on_toolButton_5_clicked();
    void on_pushButton_17_clicked();
    void on_toolButton_8_clicked();
    void on_toolButton_9_clicked();
    void on_toolButton_11_clicked();
    void on_toolButton_12_clicked();
    void on_toolButton_13_clicked();
    void on_checkBox_clicked();
    void on_toolButton_10_clicked();
    void on_toolButton_14_clicked();
    void on_lineEdit_editingFinished();
    void on_lineEdit_textChanged(const QString &arg1);

    void keyPressEvent(QKeyEvent * eventti);
    void keyReleaseEvent(QKeyEvent *eventti);
    void dropEvent(QDropEvent * dropevent);
    void dragEnterEvent(QDragEnterEvent *event);

    void on_comboBox_3_views_activated(int index);

    void on_checkBox_2_clicked();

    void on_toolButton_17_clicked();

    void on_lineEdit_bluep_scale_textEdited(const QString &arg1);

    void on_lineEdit_9_bpoffY_textEdited(const QString &arg1);

    void on_lineEdit_9_bpoffX_textEdited(const QString &arg1);

    void on_toolButton_18_clicked();

    void on_actionSettings_triggered();

    void on_toolButton_19_clicked();

    void on_listWidget_activated(const QModelIndex &index);

    void on_pushButton_clicked();

    void on_pushButton_2_clicked();

    void on_horizontalSlider_sliderMoved(int position);

    void on_toolButton_20_clicked();

    void on_actionAbout_triggered();

    void on_doubleSpinBox_editingFinished();

    void on_doubleSpinBox_valueChanged(double arg1);

    void on_checkBox_3_clicked();

    void on_toolButton_21_clicked();

    void on_toolButton_22_clicked();

    void on_toolButton_16_clicked();

    void on_toolButton_26_clicked();

    void on_toolButton_25_clicked();

    void on_toolButton_27_clicked();

    void on_actionRigs_of_Rods_Wiki_triggered();

    void on_actionBeamNG_Wiki_triggered();

    void on_actionRun_triggered();

    void on_checkBox_5_clicked();

    void on_pushButton_SetNodeCursor_clicked();

    void on_pushButton_SetBeamCursor_clicked();

    void on_JBEAM_textChanged();

    void on_toolButton_29_clicked();

    void on_toolButton_28_clicked();

    void on_actionRun_again_triggered();

    void on_actionReload_triggered();

    void on_actionSave_triggered();

    void on_listWidget_2_itemActivated(QListWidgetItem *item);

    void on_toolButton_30_clicked();

    void on_listWidget_2_currentItemChanged(QListWidgetItem *current, QListWidgetItem *previous);

    void on_toolButton_31_clicked();

    void on_toolButton_32_clicked();

    void on_toolButton_15_clicked();

    void on_toolButton_33_clicked();

    void on_toolButton_35_clicked();

    void on_actionImport_reference_model_from_OBJ_triggered();

    void on_actionJBEAM_triggered();

    void on_actionNode_triggered();

    void NewJbeamTextWidget(QString filename);

    void on_actionNew_JBEAM_triggered();

    void JBEAMtabwidget_tabchanged(int current_tab);

    void on_actionClose_triggered();

    void on_toolButton_36_clicked();

private:
    Ui::MainWindow *ui;
    GLWidget *glWidget;
    GLWidget *glWidgetViews[2];
    GLWidgetOrtho *glWidgetO;
    GLWidgetOrtho* glWidgetOViews[4];

    NodeBeam *CurrentNodeBeam;
    BeamDefaultsDialog *BeamProperties;
    BeamDefaultsDialog *HubWheelProperties;
    QTreeWidgetItem *item;
    QTreeWidgetItem *item2;
    QTabWidget *OpenGLViews;
    QStackedWidget *LeftStackWidget;
    QTabWidget *JBEAMtabwidget;
    QVector <JBEAM_TextBox*> JBEAMwidgets;

    JBEAM_TextBox *JBEAMtextbox;

    QElapsedTimer autosave;

    void loadFile(const QString &fileName);
    int CurrentBeamGroupi;
    int CurrentNodeGroupi;

    //Refresh OpenGL views
    void RefreshGLViews();

    /* Rigs of Rods display options (View menu) */
    void ShowRoRViewOptions();   //opens the RoR tab, page "Display"
    void ShowRoRPage(int page);   //0 Components, 1 Checks, 2 Info, 3 Display (top row)
    void LoadRoRViewOptions();
    void SaveRoRViewOptions();
    QPointer<QLabel> RoRViewSummary;
    /* "RoR" tab: tree of the imported Rigs of Rods components */
    QTreeWidget *RoRTree = nullptr;
    void UpdateRoRTree();
    /* RoR tabs (only visible after a RoR import): Components, Checks and
       Info in the left tab row, display settings as "RoR" in the top row */
    QWidget *RoRChecksPage = nullptr;      //panel on the left while the Checks tab on top is open
    QWidget *ChecksTopPage = nullptr;      //top tab "Checks": run, filter, highlight
    QHash<QString, QToolButton*> ChecksButtons;
    bool ChecksShow[3] = {true, true, true};   //info, warnings, errors in the list
    QTreeWidgetItem *ChecksGlowItem = nullptr; //message lit up in 3D
    void BuildChecksTab();
    void GlowCheckItem(QTreeWidgetItem *item);
    QWidget *RoRDisplayTab = nullptr;
    void UpdateRoRTabsVisible();
    QTreeWidget *RoRIssueTree = nullptr;
    QTextBrowser *RoRInfoView = nullptr;
    QString RoRInfoHtml;                    //overview shown at the end of the Vehicle tab
    /* Drivetrain: the top tab shows what the vehicle has, the left side
       only the drivetrain panel (no tabs); the former Engine tab */
    QScrollArea *RoREngineView = nullptr;   //drivetrain panel (left, editable values)
    void UpdateRoREngine();
    QWidget *DrivetrainTopPage = nullptr;
    QWidget *BuildDrivetrainTopPage();
    QHash<QString, QPointer<QFrame>> DrivetrainBlocks;   //key -> block in the panel
    QString DrivetrainHighlight;                        //block marked by a click on top
    void ShowDrivetrainBlock(const QString &key);
    /* Vehicle type (.truck, .boat, .airplane, ...) and the tabs it gets */
    QString RoRVehicleType() const;
    int RoRVehicleTabMode(const QString &tab) const;   //0 hidden, 1 brakes only, 2 shown
    bool AskVehicleType();                              //new project: which vehicle
    /* Start page (no vehicle open): no tabs, new / open / recently opened */
    QWidget *StartPage = nullptr;
    bool StartPageShown = false;
    bool StartPageLeft = false;                 //a file was opened (start page not shown on start-up then)
    std::function<void()> StartPageRefresh;
    void BuildStartPage();
    void ShowStartPage(bool on);
    void AddRecentFile(const QString &fileName);      //recently opened (10)
    void OpenRecentFile(const QString &path);
    /* Aircraft (0) and Boat (1): top tab with what the vehicle has, panel on the left */
    /* Tabs on top with a list panel on the left, like Drivetrain:
       0 Aircraft, 1 Boat, 2 Hydraulics, 3 Lights & Sounds, 4 Hooks & Ropes, 5 Cameras, 6 Meshes */
    enum { ListTabCount = 7 };
    QWidget *ListTopPages[ListTabCount] = {};
    QScrollArea *ListViews[ListTabCount] = {};
    QString ListHighlight[ListTabCount];
    int ListIndexOfTop(QWidget *top) const;
    QWidget *BuildListTopPage(int which);
    void UpdateListPanel(int which);
    void ShowListBlock(int which, const QString &key);
    /* Movement of the props (Meshes tab): the prop (n-th of the file) and its
       animation in the panel, the bar to try it out in 3D */
    int AnimProp = 0, AnimIndex = 0;
    bool AnimOn = false, AnimUp = true, AnimRest = true;
    RoRSyntax::AnimState AnimMotion;
    class QFrame *AnimBar = nullptr;
    class QSlider *AnimSlider = nullptr;
    class QPushButton *AnimPlay = nullptr;
    QLabel *AnimLow = nullptr, *AnimHigh = nullptr, *AnimText = nullptr;
    class QTimer *AnimTimer = nullptr;
    QElapsedTimer AnimClock;
    std::function<void()> AnimBarPlace;
    void BuildAnimationBlock(QVBoxLayout *bl);
    void BuildAnimBar();
    int CurrentAnimLine() const;
    void StopAnimPreview();
    void UpdateAnimBar();
    void ShowAnimPreview(double seconds);
    QWidget *LeftPanelOfTop(QWidget *top) const;       //panel shown on the left for a top tab (nullptr: none)
    void LoadRoRMeshesUI();
    void EditRoRMeshFolders();
    QVector<std::function<void()>> RoRDisplayRefresh; //update the Display page from the options
    QWidget *BuildRoRDisplayPage();
    void UpdateRoRIssues();
    void UpdateRoRInfo();
    void UpdateRoRAll();
    void RunRoRChecksUI();
    void ShowCheckDialog(QTreeWidgetItem *item);
    void SelectRoRNodes(const QStringList &names);

    /* Undo / redo: snapshots of all JBEAM text widgets */
    void UndoCheckpoint();
    void UndoReset();
    void UndoRestore(const QStringList &snapshot);
    void Undo();
    void Redo();
    QStringList UndoTakeSnapshot();
    QVector<QStringList> UndoStack, RedoStack;
    QStringList UndoCurrent;
    bool UndoRestoring = false;
    QTimer *UndoTimer = nullptr;
    QAction *UndoAction = nullptr;
    QAction *RedoAction = nullptr;
    void UndoUpdateActions();
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:

    //Don't refresh GUI
    bool RefreshLock;

    //Lift all nodes tab buttons up, except buttoni
    void ButtsUp(int buttoni);
    class QToolButton *PointerSelectButton = nullptr;

    /* RoR mode: a RoR file is open, BeamNG-only parts are hidden */
    bool RoRMode = false;
    QLabel *RoRModeChip = nullptr;
    QLabel *RoRBeamLegend = nullptr;       //Beams tab: meaning of the RoR beam options
    void SetRoRMode(bool on);
    /* Nodes and Beams in one tab "Structure": Select, Nodes, Beams, Transform, then the tool options */
    void BuildStructureTab();

    /* Wheels tab: add RoR wheels and axles by picking nodes */
    QWidget *RoRWheelPanel = nullptr;
    QList<class QToolButton*> RoRWheelButtons;
    class QLineEdit *RoRWheelRadius = nullptr, *RoRWheelRim = nullptr, *RoRWheelWidth = nullptr,
                    *RoRWheelRays = nullptr, *RoRWheelMass = nullptr;
    class QComboBox *RoRWheelBraking = nullptr, *RoRWheelPropulsion = nullptr, *RoRWheelSide = nullptr;
    QString RoRAddSection;          //section of the element being added, empty = none
    QStringList RoRAddPicks;        //picked nodes (wheel numbers for axles)
    bool RoRAddPointerWas = false;
    void BuildRoRWheelPanel();
    void StartRoRAdd(const QString &section);
    void StopRoRAdd(const QString &message);
    void RoRAddPrompt();
    void FinishRoRAdd();
    void FillRoRWheelPanel(int index);
    /* Wheels tab in RoR mode, like Drivetrain: wheel types and axles on top
       (count or "+ add"), the wheels and axles as tables on the left */
    QScrollArea *RoRWheelsView = nullptr;
    QString WheelsHighlight;               //block marked on the left (wheels, axles, ...)
    bool WheelsScrollTo = false;
    void UpdateWheelsPanel();
    /* Top tabs to create further RoR elements (Drivetrain, Hydraulics, ...) */
    int RoRAddSpec = -1;                   //element type being added (RoRCreateSpecs), -1 = wheels/axles
    QList<QWidget*> RoRCreatePages;
    QList<class QToolButton*> RoRCreateButtons;
    QHash<QString, class QLineEdit*> RoRCreateValues;
    void BuildRoRCreateTabs();
    void StartRoRCreate(int spec);
    void FinishRoRCreate();
    /* Left tab "Vehicle": globals, title, fileinfo, author, ... */
    QScrollArea *RoRVehicleView = nullptr;   //panel on the left while the Vehicle tab on top is open
    QWidget *VehicleTopPage = nullptr;       //top tab "Vehicle": name, type, size, file
    void BuildVehicleTopPage();
    void SortTopTabs();
    /* Tab "Section": cut the 3D views (planes, slab, box) */
    SectionState Section;

    /* Tab "Physics": physics test after the RoR rules (RoRPhysics.h) */
    struct RoRPhysicsSim *Physics = nullptr;
    QWidget *PhysicsTopPage = nullptr, *PhysicsLeftPage = nullptr;
    class QTimer *PhysicsTimer = nullptr;
    int PhysicsRun = 0;                       //0 paused, 1 running, 2 settling (fast)
    bool PhysicsLiftAfterPick = false;
    std::function<void()> PhysicsUpdateUI;
    std::function<void()> PhysicsRebuildParts;    //rows of the components (Physics tab)
    void BuildPhysicsTabs();
    bool PhysicsBuild();
    QWidget *SectionTopPage = nullptr, *SectionLeftPage = nullptr;
    class QTreeWidget *SectionList = nullptr;
    QLabel *SectionStats = nullptr;
    QLineEdit *SectionOffsetEdit = nullptr, *SectionStepEdit = nullptr, *SectionAngleEdit = nullptr, *SectionThickEdit = nullptr;
    class QSlider *SectionSlider = nullptr;
    float SectionSliderMin = 0.0f, SectionSliderMax = 1.0f;
    bool SectionSliderBusy = false;
    QHash<QString, QToolButton*> SectionButtons;
    int SectionPickMode = 0;               //1 = plane through 3 nodes, 2 = measure
    QVector<int> SectionPicks;
    std::function<QVector<int>()> SectionCutBeams;
    void BuildSectionTabs();
    /* Construction planes X/Y/Z and rotation centre: small bar in the 3D view */
    WorkPlaneState WorkPlanes;
    QWidget *ViewBar = nullptr;
    QVector<std::function<void()>> ViewBarRefresh;
    void BuildViewBar();
    void ShowPlaneMenu(int axis, const QPoint &global);
    void SaveWorkPlanes();
    void BlueprintFit(int slot);               //blueprint as large as the vehicle
    void BackupFile(const QString &fileName);  //.bak copies (Settings > Saving)
    int RecentMax() const;                     //Settings > General
    QTimer *AutosaveTimer = nullptr;
    void ApplyEditorPrefs();                   //after Settings: autosave timer, views
    /* Structure tab, RoR mode: beam options and set_beam_defaults instead of
       the BeamNG group / arguments / organize */
    QList<QWidget*> BeamNGBeamTools, RoRBeamTools;
    QToolButton *RoRBeamChip[4] = {};
    QLabel *RoRBeamOptTitle = nullptr;
    class QDoubleSpinBox *RoRSupportLimit = nullptr;
    class QComboBox *RoRBeamDefCombo = nullptr;
    class QSpinBox *RoRDetacherSpin = nullptr;
    QString RoRBeamToolsSig;
    void UpdateRoRBeamTools(bool force = false);
    void ApplyRoRBeamChip(int chip);
    void RoRBeamDefaultsDialog();
    void RoRBeamsChanged();
    /* Top tab "Blueprints": all pictures, their size, position and look */
    QWidget *BlueprintsTopPage = nullptr, *BlueprintsLeftPage = nullptr;
    QListWidget *BlueprintList = nullptr;
    QHash<QString, QAbstractButton*> BlueprintButtons;
    std::function<void()> BlueprintFieldsRefresh;
    void BuildBlueprintsTab();
    void UpdateBlueprintsUI();
    void OpenBlueprintsTab(int slot);
    void LoadBlueprintPicture(int slot);
    QJsonObject ConstructionToJson(const QString &projectFile) const;      //planes, blueprints for the project
    QString ConstructionFromJson(const QJsonObject &o, const QString &projectFile);   //returns missing pictures
    void UpdateSectionUI();
    bool SectionPicked(int node);
    /* Projects and files */
    QString ProjectFile;                   //File > Save project writes here
    QString RefMeshPath;                   //reference model (saved with the project)
    QAction *SaveProjectAction = nullptr;
    QMenu *RoRRecentMenu = nullptr;        //File > Open Rigs of Rods: Browse + last 5 vehicles
    QString LastVehicleMode;
    int LastOrthoView = 0;                 //2D view clicked last (Align tools)
    class QGroupBox *AlignBox = nullptr;         //Nodes tab: align tools for the 2D views
    void BuildAlignPanel();
    void GridSizeChanged();
    void AlignNodes(const QString &op);
    bool PreferRoR() const;                //Settings > General: Rigs of Rods
    void OpenRoRFile(const QString &fileName, const QString *text = nullptr);
    void BuildRoRRecentMenu();
    void SaveProject();
    void SaveRoRProject(const QString &fileName);
    void OpenRoRProject(const QString &fileName);
    void UpdateRoRVehicle();

    /* Selecting and editing RoR elements */
    void SelectRoRElement(int kind, int index, bool fromTree);
    void OpenRoRElementDialog(int kind, int index);
    void BuildRoRAxleEditor(QDialog *d, QVBoxLayout *main, const QString &line, std::function<QLineEdit*()> lineEdit);
    QPointer<class QLineEdit> RoRPendingNodeField; //dialog field waiting for a node pick
    bool RoRPendingPointerWas = false;
    void SetViewsOverlay(const QString &text);

    QString AboutBox;

    bool EditorMode; //BeamNG or RoR Axises in use

    //Parse JBEAM TextEdit Box
    void JBEAM_ParseTextEdit();

    void JBEAM_AddFromTemp();
    void JBEAM_DeleteNodes();
    void JBEAM_DeleteBeams();

    QString EditorTitle;

    //Path to active working JBEAM file
    QString JBEAM_Filepath;

    //File name of previously ran script
    QString LastScript;

    //Empty JBEAM text template
    QString EmptyJbeamTextTemplate;

    //Toolbox current index
    int ListType_id;

    void OpenJbeams(QStringList fileNames);
};


