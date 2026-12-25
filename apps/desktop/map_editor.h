#pragma once
#include "problem_location.h"
#include "brush_clipboard.h"
#include "selection_curve.h"
#include "stroke_drag.h"
#include "core/map_core/freehand.h"
#include "brush_selection.h"
#include "map_models.h"
#include "editor_sky.h"
#include "editor_layers.h"
#include "editor_paths.h"
#include "view_renderer.h"
#include "walk_controls.h"
#include "target_links.h"
#include "core/map_core/entity_link.h"
#include <QHash>
#include <QElapsedTimer>
#include <QTimer>
#include <QFutureWatcher>
#include <QImage>
#include <QPointer>
#include <QWidget>
#include <functional>

class QMenu;
class QMimeData;
class QToolBar;
class QActionGroup;
class QSettings;
class QMainWindow;
class QLabel;
class QComboBox;
class QCheckBox;
class QLineEdit;
class QSpinBox;
class QDoubleSpinBox;
class QFormLayout;
class QVBoxLayout;
class QDockWidget;
class QScrollArea;
class QPushButton;

namespace gams {
class EntityStudio;
class EntityGuide;
class DoorLesson;
class BuildEvidence;
namespace guidance { enum class Action; }
class AssistantQuestions;
class CarveReview;
class InteriorTexture;
struct TutorialAnswer;
class ToolPractice;
class TutorPanel;
enum class LessonCourse;
class EditorMaterials;
class MapViewport;
class QuickShapePanel;
class ViewportLayout;
class SurfacePanel;
class DistanceTool;
class ShapeLibrary;
class MapEditor final : public QWidget {
  public:
    explicit MapEditor(EntityStudio& studio, QWidget* parent = nullptr, QString shapeLibraryDirectory = {});
    ~MapEditor() override;
    int selectedEntity() const;
    const BrushKeys& selectedBrushes() const { return solids; }
    const BrushScene& brushScene() const { return scene; }
    ShapeLibrary entityLibrary() const;
    std::function<void(const MapDraft&, const QByteArray&, const PastedSelection&)> kitPlaced;
    void showEntityGuide();
    void showDoorLesson();
    void showQuestions();
    void refreshBuildAnswers();
    void showTutorPanel();
    std::function<QStringList()> compilerIssues;
    const BuildEvidence* lessonBuild{};
    std::function<void(LessonCourse, bool, bool)> openPractice;
    void openLessonPractice();
    void startBeginnerPractice(unsigned plan = 0);
    void startToolPractice();
    void startPointLinkPractice();
    void startPractice(LessonCourse course, bool room, bool inChat, unsigned plan = 0,
                       QList<LessonCourse> stages = {});
    QList<LessonCourse> remainingStages() const;
    unsigned currentRoomPlan() const;
    void populateCommandBar(QToolBar*, QMenu* windows, QAction* build);
    void addBrushActions(QMenu*);
    void beginPaste(const QMimeData* mime);
    void specialPaste(const QMimeData* mime);
    bool hasPendingEdit() const { return bool(pendingSelection); }
    void saveSelectionSnapshot(std::function<void(std::shared_ptr<MapDraft>)>);
    QAction* distanceAction() const;
    void installLayoutMenu(QMenu*, QSettings&, QMainWindow*);
    void saveSessionLayout();
    void revealDocument();
    bool locateProblem(const ProblemLocation& location);
    void openLocatedSource(int owner, int index);
    void listUnrenderableBrushes();
    ViewportLayout* viewportLayout() const { return workspace; }
    void restoreConfiguration(const QSettings&);
    void refreshPointClasses();
    void refreshFgd();
    void refreshLanguageLabels();
    void centerSelection(bool perspective);
    void refresh();
    Result<MapDocument> visibleCompileMap() const;
    Result<QByteArray> pendingCurveBrushes() const;
    std::function<QString()> mdlProjectRoot;
    enum class WadRequest { Choose, Reload };
    std::function<void(WadRequest)> requestWads;
    std::function<void(const QString&)> editTextureLight;
    QWidget* beginTextureLightPreview();
    void previewTextureLights(const QHash<QString, QVector3D>& emission, int bounces);
    void endTextureLightPreview();
    std::function<bool()> supportsSolidHint;
    std::function<QString(QWidget*)> addTextureImage;
    std::function<Result<bool>(const QString&)> useMaterialSource;
    std::function<Result<bool>(const QStringList&, const QList<SurfaceEdit>&)> paintWithMaterialSources;
    QStringList setWads(const QStringList& paths, bool reuseArchives = false);
    bool currentMaterialSource(const QString& path) const;
    bool hasMaterial(const QString& name) const;
    void selectMaterial(const QString& name);
    Result<bool> removeImportedTexture(const QString& path, const QString& name);
    void setPreviewRadPath(const QString& path) { previewRadPath = path; }
    void frame();
    void setPerspectivePose(QVector3D eye, float yaw, float pitch, float horizontalFov);
    void setModelRoots(const QStringList& roots, const QStringList& installedRoots);
    void rememberPickedAsset(int entity, const QString& reference, const QString& path);
    void locateEntity(int id, bool centerViews);
    void previewDoorMotion(int id, const struct DoorFields* fields);
    void setEntityHidden(int id, bool hidden);
    QString visibilityGroupText(int entity) const;
    bool isEntityHidden(int id) const { return hiddenEntities.contains(id); }
    void preview();
    void setViewRenderer(ViewRenderer renderer);
    void setStaticBrushCacheEnabled(bool enabled);
    std::function<void(const QString&)> reportWalkRenderer;
    void showModelLoad();
    void openViewportLab();
    void showFgdAssetReport();
    void stopPreview();
    std::optional<QVector3D> walkingPosition() const;
    std::function<void()> previewChanged;
    void interruptHeldGestures();
    void undo(bool forward);
    void erase();
    std::function<void()> properties;

  private:
    friend class MapViewport;
    friend class ToolPractice;
    friend class MountainDemo;
    friend class CarveReview;
    friend class InteriorTexture;
    InteriorTexture* interiorTexture{};
    CarveReview* carveReview{};
    ToolPractice* toolPractice{};
    void prepareBeginnerViews();
    QPoint practicePixel(QWidget* pane, QVector3D world) const;
    void fitPracticeViews();
    friend class SurfacePanel;
    bool eventFilter(QObject* watched, QEvent* event) override;
    EntityStudio& studio;
    const QString shapeLibraryDirectory_;
    BrushScene scene;
    // Rendering only. A point-origin edit changes the MAP digest, not the mesh.
    QList<SceneBrush> pointRenderBrushes;
    std::unique_ptr<class DoorPreviews> doorPreviews;
    BrushMeshCache meshCache;
    DistanceTool* ruler{};
    struct SelectionRefresh;
    SelectionRefresh* selectionRefresh{};
    BrushScene* preparedBrushScene{};
    int movedPoint{-1};
    bool preparingSelection{};
    QPointer<QFutureWatcherBase> pendingSelection;
    QVector3D queuedNudge;
    using SelectionEdit = std::function<Result<PastedSelection>(MapDraft&, const BrushScene&, BrushScene&)>;
    enum class SelectionAction { Move, Copy, Transform };
    enum class SelectionGesture { Command, Drag, Axis, QueuedGrab };
    void startSelectionEdit(QVector3D delta, SelectionAction action, SelectionEdit edit,
                            const ComponentTransform* stretch = nullptr, SelectionGesture gesture = SelectionGesture::Command);
    template<class Edit> auto runBrushEdit(const QString& label, Edit edit) -> std::invoke_result_t<Edit, MapDraft&>;
    QElapsedTimer editNavigationClock;
    bool lastNavigationInCamera{};
    QString previewRadPath;
    std::optional<QHash<QString, QVector3D>> liveTextureLights;
    int texturePreviewBounces{1};
    ViewRenderer viewRenderer{ViewRenderer::Vulkan};
    void setRayAvailable(bool available);
    bool staticBrushCacheEnabled{};
    MapModels models;
    QFutureWatcher<FgdAssetCache> fgdPreload;
    QList<ScenePoint> modelPoints;
    void refreshModels(const MapDraft&);
    QAction* modelWarning{};
    EditorSky sky;
    void loadSky();
    bool gridModels{}, animateModels{}, preciseModels{}, dragScaleModels{};
    int modelDistance{500};
    QSet<int> hiddenEntities;
    EditorLayers layers;
    QString isolatedGroup;
    QSet<int> regionPoints; // Point members of the current region, alongside the brush selection.
    BrushKeys regionRenderKeys; // Combined brush and point keys shared by all four panes.
    BrushKeys regionMembers() const;
    void selectRegion(BrushKeys members, bool additive = false);
    void storeNumberedGroup(int number);
    void showNumberedGroup(int number);
    bool outsideNumberedGroup(int owner, int index) const;
    static QString numberedGroupName(int number);
    static QString groupDisplayName(const QString& name);
    QMenu *layerMenu{}, *underlayMenu{}, *pathMenu{};
    void addLayerMenus(QMenu*);
    void manageLayers();
    void editUnderlay(int plane);
    bool applyLayers(const EditorLayers&, quint64 expected);
    void editPath(PathCommand);
    BrushKeys hiddenBrushes;
    QHash<QPair<int,int>,QByteArray> hiddenBrushIdentity;
    bool visibilityRefresh{}, clearingAfterEdit{};
    QSettings* barSettings{};
    bool textureMoveLock{true}, textureScaleLock{true}, vertexUvLock{}, faceAxes{};
    bool strictVertices{true}, weldVertices{true}, mergeCoplanar{true}, maskedTextures{true};
    bool gridSnap{true};
    bool grid3d{}, uvGrid{}, ignoreGroups{}, drawLinks{}, selectOnHover{};
    bool showSoundRange{true};
    bool cordonEnabled{}, cordonViews{true}, dynamicSky{}, entityOpacity{};
    bool transparentToolTextures{};
    QVector3D cordonLow{-256,-256,-256}, cordonHigh{256,256,256};
    TargetLinks entityLinks;
    void rebuildTargetLinks(bool pointEdit = false);
    void selectTargetLinks();
    void configureViewTimers();
    void rebuildVisibility();
    void hideSelection(bool others);
    void editCordon();
    void mergeBrushes();
    void refreshBarFlags();
    QList<QAction*> alignCommands, flipCommands;
    QAction *mergeCommand{}, *hideCommand{}, *isolateCommand{};
    QHash<QString,QAction*> displayCommands;
    QSet<QUuid> hiddenMemberGroups;
    void rebuildScene(const MapDraft&);

    QUuid document;
    quint64 revision{};
    int entity{-1}, brush{-1};
    BrushKeys solids;
    QList<BrushKeys> selectionBatches;
    QVector3D selectionDelta;
    std::optional<QMatrix4x4> modelRotationPreview;
    std::optional<float> scalePreview;
    QAction *groupAction{}, *ungroupAction{};
    QAction* linkAction{};
    std::optional<DoorConnection> doorLink;
    void connectSelectedEntities();
    void setSelection(BrushKeys keys, int point = -1, std::optional<DoorConnection> link = {}, bool additive = false,
                      QSet<int> points = {});
    BrushKeys expandGroups(BrushKeys keys) const;
    void selectHit(int owner, int index, bool toggle, bool keepMembers);
    void groupSelection(bool ungroup);
    void finishSelectionEdit(const Result<bool>& result, QSet<int> points = {});
    void transformSelection(QVector3D delta, int quarterTurns, SelectionGesture gesture = SelectionGesture::Command);
    QVector3D center;
    QPointer<QWidget> lastCameraView;
    QPointer<MapViewport> grabView;
    MapViewport* trackedCamera() const;
    QComboBox *tool, *grid, *pointClass, *primitive, *brushClass;
    QuickShapePanel* quickShapes{};
    QActionGroup* toolActions{};
    QSpinBox* sides;
    QPushButton* rerollShape{};
    quint32 primitiveSeed{};
    void renewPrimitiveSeed();
    QPushButton *toWorld, *toEntity;
    bool showGrid{true}, showEntityNames{true};
    int entityNameZoom{10};
    bool dashedGrid{}, hideSmallGrid{true}, drawDimensions{true}, invertMouseY{};
    int highlightEvery{};
    float mouseTurn{0.35f};
    WalkControls walkControls;
    bool walkMouseLook{true};
    bool crosshair{}, drawVertices{}, drawCamera{true}, groupColors{}, centerOnly{}, followCamera{};
    int worldSize{262144}, flySpeed{1000}, flyAcceleration{500}, rotationStep{15};
    double defaultTextureScale{1.};
    bool restoreCut{}, fractionalPrimitives{true};
    struct CutSource { BrushKeys brushes; int point; };
    std::optional<CutSource> pendingCut;
    Result<PastedSelection> pasteClipboard(const BrushClipboard&, const PasteSeries&);
    void selectPasted(const PastedSelection&);
    bool rotatePointAngles{true}, preserveMissingAngles{}, relinkClones{};
    bool viewScrollbars{}, tabletPen{}, fixedRotation{}, autoConfirmSelection{true};
    bool snapSelection{true}, escapeClears{}, arrowNudge{}, resizeAfterCreate{}, mouseNavigation{true};
    bool textureAnimation{}, powerSaving{}, nativePixels{}, supersample{}, dragSelection{true};
    bool moveAxes{true}, scaleHandle{};
    int historyLevels{64}, maxFps{};
    int hiddenGroups{};
    struct Bounds {
        QVector3D low, high;
    };
    std::optional<Bounds> boundsPreview;
    enum class HandleMode { Scale, Rotate, Shear };
    HandleMode handleMode{HandleMode::Scale};
    void setHandleMode(HandleMode mode);
    std::optional<Bounds> selectionBounds;
    std::optional<ComponentTransform> handlePreview;
    std::optional<int> pendingPrimitiveAxis;
    QList<QPair<QVector3D, QVector3D>> previewEdges, visibleCurveEdges;
    QSpinBox* segmentInput{};
    QFormLayout* creationForm{};
    std::optional<PrimitiveParameters> selectedPrimitive;
    std::optional<BrushReshape> segmentPreview;
    bool editingSegments() const;
    void previewSelectedSegments();
    void applySelectedSegments();
    void confirmPrimitive();
    void createPattern(QVector3D anchor, int axis);
    void createBrushes(const std::function<Result<bool>(MapDraft&, const QString&)>& generate, bool block = false);
    const char* creationInstructions() const;
    std::optional<FreehandStroke> stroke;
    std::optional<StrokeExtension> strokeExtension;
    QString extensionWarning;
    void showExtensionError(const QString& reason);
    StrokeDragCache strokeDragCache;
    QFutureWatcherBase* strokeValidation{};
    bool confirmAfterValidation{};
    void cancelStrokeValidation();
    void refreshExtension(const MapDraft&);
    double extensionPickDistance{};
    bool extensionSelected() const;
    std::optional<StoredRidge> editingRidge;
    bool reopenRidge(int owner, int brush);
    void syncStrokeControls();
    bool strokeFinished{};
    struct StrokePreviewStep {
        FreehandStroke stroke;
        int selectedPoint;
    };
    QList<StrokePreviewStep> strokeHistory;
    qsizetype strokeHistoryIndex = -1;
    bool deferStrokeHistory = false;
    void recordStrokeStep();
    void stepStrokeHistory(bool forward);
    QTimer strokePreviewTimer;
    QList<QPair<QVector3D,QVector3D>> strokeEdges;
    QList<QPair<QVector3D,QVector3D>> strokeSeams;
    QList<QList<QVector3D>> strokeSurfaces;
    QList<PrimitivePoint> strokeCrests;
    QDoubleSpinBox* strokeWidth{};
    QDoubleSpinBox* strokePointHeight{};
    int selectedStrokePoint = -1;
    QComboBox* strokeMode{};
    QSpinBox* strokeSmoothing{};
    QCheckBox* showStrokeSeams{};
    void showStrokeControls(bool visible);
    void refreshStroke();
    TutorialAnswer checkDrawing(bool repair);
    bool freehandSelected() const;
    QList<QVector3D> pathNodes;
    QList<std::pair<QVector3D, QVector3D>> pathLinks;
    void finishPath();
    void convertSelection(bool world);
    EditorMaterials* materials;
    QPushButton* materialButton;
    QPushButton* surfacePropertiesButton{};
    QPushButton* materialPreview{};
    QLabel* materialSwatch{};
    Result<bool> attachMaterial(const QString& name);
    void browseMaterial();
    void openTextureReplacement(const QString& find, const QString& replacement = {});
    QList<FaceKey> textureFaces;
    bool selectionForFacePaint{};
    SurfacePreview surfacePreview;
    void repaintSurfaceViews();
    bool hideFaceMask{};
    SurfacePanel* surfacePanel{};
    QDockWidget* propertiesDock{};
    QScrollArea* textureToolScroll{};
    QWidget* createSurfacePanel(QWidget* parent);
    void syncSurfaceProperties();
    bool finishSurfaceEdits();
    bool hasSurfacePreviewStep(bool forward) const;
    void stepSurfacePreview(bool forward);
    void updateSurfaceTextureHistory(const QUuid&, const QHash<QString, int>&);
    void recordTextureUse(const QString& texture);
    void openSurfaceProperties(FaceKey picked);
    void clickSurface(FaceKey picked, const BrushSurface&, const EditorCamera&);
    bool surfaceModeKey(QEvent*);
    bool event(QEvent*) override;
    void refreshMaterialImages();
    void updateMaterialButton();
    QLineEdit* material;
    QDoubleSpinBox* thickness;
    QLabel *selection, *hint, *filename;
    QLabel *cursorStatus{}, *selectionStatus{}, *gridStatus{};
    QPushButton *walkButton, *deleteButton, *hollowButton;
    QPushButton *sizeButton, *entityPropertiesButton;
    EntityGuide* entityGuide{};
    DoorLesson* doorLesson{};
    bool chatLesson{};
    void ensureDoorLesson();
    QList<LessonCourse> goalStages;
    int stageIndex{};
    bool canStartNextStage() const;
    void beginChatLesson(LessonCourse course, unsigned plan = 0, QList<LessonCourse> stages = {}, int index = -1);
    void endChatLesson();
    AssistantQuestions* questions{};
    void setupQuestions(QMainWindow* frame);
    TutorPanel* tutorPanel{};
    void guideDoorPair(int subject, int peer);
    QUuid practiceRoom;
    void refreshDoorLesson();
    quint64 lessonMaterialRevision{};
    void reportLessonResult(guidance::Action action, const QUuid& source, quint64 before,
                            const QString& error = {}, FaceKey face = {-1,-1,-1});
    void hideEvent(QHideEvent* event) override;
    void refreshEntityGuide(bool rebuild = false);
    struct CurvePreview {
        QMap<QPair<int,int>, QByteArray> sources;
        SelectionCurve geometry;
        int radius, segments;
        bool right;
        CurveRoute route;
        int swing;
    };
    QList<CurvePreview> curves;
    BrushKeys curveControlsFor;
    QPushButton *curveButton{}, *confirmCurvesButton{}, *clearCurvesButton{}, *extendStrokeButton{};
    QPushButton* pointLinkButton{};
    QPushButton* vertexDockButton{};
    QLabel *pointLinkHelp{}, *pointLinkDescription{};
    void updatePointLinkHelp(bool missed = false);
    std::optional<QVector3D> pointLinkSource, pointLinkHover;
    int previousPrimitiveIndex{};
    bool pointLinkPractice{};
    QWidget* curveControls{};
    QSpinBox *curveRadius{}, *curveSegments{}, *curveSwing{};
    QComboBox *curveDirection{}, *curveRoute{};
    QLabel *curveRadiusLabel{}, *curveStatus{};
    bool curveVisible(const CurvePreview&) const;
    void createCurveControls(QVBoxLayout*);
    void syncCurveControls(bool editing);
    void previewSelectionCurve();
    void pruneCurves(const MapDraft&);
    QMenu* selectionMenu{};
    void convertToMdl();
    void openSelectionMenu(const QPoint& globalPosition, MapViewport* pane);
    void handleEntityChain(const QSet<int>& ids, bool save);
    QSet<int> selectedEntityIds() const;
    void openSelectionProperties();
    void goToBrush();
    void ensureProblemPanel();
    void selectProblemBrush(int row, int index, std::optional<QVector3D> point = {},
                            const QList<int>& sides = {});
    void editProblemSource();
    void centerProblem(QVector3D point, float distance);
    void clearProblem();
    QDockWidget* problemPanel{};
    QComboBox* problemCandidates{};
    QLabel* problemDetails{};
    QPushButton *problemSoloButton{}, *problemSourceButton{};
    std::optional<QPair<int,int>> problemTarget;
    QList<int> problemSides;
    std::optional<QVector3D> problemMarker;
    QHash<QPair<int,int>,QPair<QVector3D,QVector3D>> renderedBrushBounds;
    bool problemSolo{};
    int viewportHiddenGroups() const { return problemSolo ? 0 : hiddenGroups; }
    QList<MapViewport*> views;
    ViewportLayout* workspace{};
    void focusPlane(int plane);
    struct CutLine {
        int view;
        QVector3D start, end, extrusion;
    };
    std::optional<CutLine> cutLine;
    QList<QVector3D> handles, selectedVertices;
    QVector3D handleDelta;
    std::optional<BrushReshape> pendingShape;
    std::optional<BrushScene> shapePreview, rockPreview;
    QList<DockProfile> dockPreviewCandidates;
    int dockPreviewIndex{-1};
    QComboBox* clipSide;
    std::optional<BrushStamp> pasteStamp;
    std::optional<BrushClipboard> pasteSolids;
    bool batchSelection() const;
    void placeSolids(BrushClipboard, QVector3D delta);
    std::optional<PointStamp> pastePointStamp;
    bool placing() const { return bool(pasteStamp) || bool(pastePointStamp) || bool(pasteSolids); }
    void placePoint(const PointStamp&, const std::array<double, 3>& destination);
    Result<PointStamp> selectedPointStamp() const;
    std::optional<QVector3D> pasteOffset;
    QAction *copyAction{}, *pasteAction{}, *duplicateAction{}, *clockwiseAction{}, *counterClockwiseAction{};
    int activePlaneH{0}, activePlaneV{1};
    void updateBrushActions();
    bool copySelection();
    QPointer<QMimeData> lastSelectionWrite;
    void publishSelection(QMimeData* mime);
    bool writeSelectionClipboard(const char* format, const QByteArray& raw);
    QAction *cutAction{}, *propertiesAction{};
    QAction* specialPasteAction{};
    std::optional<PastePreview> specialPreview;
    QAction *bindAction{}, *detachAction{}, *componentAction{};
    void transformComponents();
    void editTriggerSetting();
    void openShapeLibrary();
    void focusPlacementGrid();
    QPushButton* libraryButton{};
    QPushButton* entityLibraryButton{};
    void previewPaste(QVector3D offset);
    void duplicateBrush();
    void duplicateSolids(QVector3D delta);
    QAction* carveAction{};
    void carveBrush();
    QAction* hollowAction{};
    void hollowBrush();
    void rotateBrush(bool clockwise);
    const SceneBrush* selectedSolid() const;
    void showShape(const Result<BrushReshape>&);
    void updateCut();
    void clearShape();
    void resetShape();
    bool commitShape();
    bool finishShapeCommit(const Result<bool>& result, BrushKeys resultKeys);
    void choose(int id, int index);
    void changed(const Result<bool>& result);
    void updateViews(bool movingBoundsOnly = false);
};
} // namespace gams
