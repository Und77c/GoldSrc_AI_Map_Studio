#pragma once
#include "ui_language.h"
#include "build_evidence.h"
#include "entity_browser.h"
#include "entity_studio.h"
#include "game_fgd_profiles.h"
#include "game_playtest.h"
#include "services/compiler/build.h"
#include "services/ipc/preview.h"
#include <array>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QFutureWatcher>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMainWindow>
#include <QMutex>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTimer>
#include <QTemporaryDir>
#include <QTreeWidget>
namespace gams {
class AssetManager;
class ResourceBrowser;
class MapEditor;
class MapWorkspace;
struct GraphCopy;
enum class CompileAction;
struct BuildHistoryRow {
    QString directory, started, status, profile;
    QDateTime modified;
    qint64 bytes;
    bool release;
};
struct JobView {
    QString kind, status, path, details;
    Report report;
    QList<BuildHistoryRow> history;
    quint64 historyGeneration{};
};
class Window final : public QMainWindow {
  public:
    explicit Window(MapWorkspace* workspace = nullptr);
    Result<bool> openProject(const QString&);
    Result<QString> importTextureImage(const QString& path, QString name, const QString& directory);
    Result<bool> createProject(const Project&);
    void inspect(const QString&);
    void probe();
    void compile();
    bool busy() const { return busy_; }
    QVariantMap compilerUpdateContext() const;
    bool activateCompilerUpdate(const QVariantMap& context, Family next, const QString& path, bool preserveOverrides);

  protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

  private:
    friend class MapWorkspace;
    MapWorkspace* mapWorkspace;
    QList<Window*> mapWindows() const;
    bool mapDirty{};
    MapEditor* editor{};
    QDockWidget* compileMessages{};
    QTemporaryDir untitled, packedResources;
    QHash<QString, QString> packedWads;
    QTimer autosaveTimer;
    QUuid autosavedDocument;
    QString autosavedHash, autosavedDirectory, autosavedPath;
    void configureAutosave();
    void showEntityReport();
    void showEntityGraph();
    std::shared_ptr<const GraphCopy> graphClipboard;
    bool showMapProperties(int entity, QWidget* parent = nullptr);
    void showOperationStatistics();
    void recordOperation(const QString& operation);

    void autosave();
    QStringList editorWads, paletteWads;
    CompilerResources toolResources;
    void refreshCompilerResources();
    QStringList configuredWads() const;
    QStringList packageWads;
    QString editorPackageDirectory;
    quint64 resourceCheckGeneration{};
    void refreshEditorRoots();
    QHash<QString,QString> knownWads;
    QStringList editorAssetRoots;
    Project editorAssetProject() const;
    QString editorRadPath() const;
    void editTextureLight(const QString& selected);
    void rememberWads(const QStringList& paths);
    Result<bool> addMapWad(const QString& path);
    Result<bool> addMapWads(const QStringList& paths, const QList<SurfaceEdit>& edits, bool fromPalette = false);
    QString chooseTextureImage(QWidget* parent);
    Result<QString> storeTextureImage(const QByteArray& bytes, const QString& name);
    void syncEditorWads(bool reload=false);
    QUuid wadDocument;
    bool saveEditorCopy(bool repeat=false, bool shortcut=false, bool saveAs=false);
    void finishMapSave(const PendingMapCopy& saved, MapSaveMode saveMode, const QString& path, bool refresh);
    void buildEditor();
    void startBuild(BuildRequest req, std::optional<GamePlaytest> playtest = {});
    QMap<Stage, StageBackend> selectedStageBackends() const;
    void launchBuild(BuildRequest req, Family toolFamily, std::optional<GamePlaytest> playtest = {});
    void applyEditorStages(BuildRequest& request) const;
    void restoreHistorySettings(bool rerun);
    void configureEditorBuild();
    void showConfiguration(bool compilerPage, const QString& toolPage = {});
    static void applyAppearance(const QSettings& preferences);
    void changeDisplayLanguage(const QString& code);
    void refreshReportLabels();
    void showReportPage();
    QString untitledMapPath;
    static void updateAppearanceStyle();
    bool reviewEditorBuild(CompileAction action, const QString& visMode, const QString& radMode,
                           const QString& historicalProfile = {}, std::optional<GamePlaytest>* playtest = nullptr,
                           bool* terrainLayers = nullptr);
    QPair<QString, QString> editorBuildModes() const;
    void setupEditor(QMenu* file);
    void saveLastWindow();
    void chooseMapFiles(bool entityPage);
    Result<bool> loadMapFile(const QString& path, const QString& filter);
    Window* showMapFile(const QString& path, const QString& filter, bool entityPage);
    Result<Window*> openInMapWindow(const std::function<Result<bool>(Window&)>& load);
    void activateMapWindow();
    void updateMapWindowTitle();
    void populateMapMenu(QMenu* menu);
    void bindProject(const Project& input, const QString& path);
    void newDialog();
    void applyReport(const Report&);
    void loadProjectHistory();
    void updateHistory(const QList<BuildHistoryRow>& rows);
    void showHistory();
    void historyDetails();
    void compareHistoryVisibility();
    void compareHistoryTextures();
    void viewFrozenMap();
    void showStageLogs();
    void bindProblemLog(QPlainTextEdit& view, const QString& archive = {}, QDialog* dialog = nullptr);
    bool locateLogLine(const QString& line, const QString& archive);
    QString logArchive, liveMapHash;
    void openBuildAssets(const QString& path);
    AssetManager* assetsPanel{};
    ResourceBrowser* resourceBrowser{};
    QDialog* mcpDialog{};
    void setBusy(bool);
    void launch(std::function<JobView()> job);
    QMap<Stage, QString> stagePaths(const QString& key) const;
    void flushLog();
    QMutex logMutex;
    QStringList pendingLog;
    QString pendingLogPath;
    qsizetype pendingChars{};
    bool droppedLog{};
    quint64 reportGeneration{};
    QTimer logTimer;
    QSettings settings;
    PreviewSession preview;
    QString previewPath;
    QStringList previewWads;
    Project project;
    QString historyRoot;
    QList<BuildHistoryRow> historyRows;
    quint64 historyGeneration{};
    Report currentReport;
    BuildEvidence lastEditorBuild;
    void addToolWindow(QWidget* content, const QString& title);
    static void showToolWindow(QWidget* content);
    QLineEdit previewExe;
    QLabel previewStatus;
    EntityStudio studio;
    QTreeWidget explorer;
    QComboBox family, mode, stage, buildInput;
    QSpinBox threads, timeout;
    QComboBox visQuality;
    QCheckBox extraRad{uiText("提高 RAD 光照采样质量")};
    QLineEdit toolDir, seedDir;
    std::array<QComboBox, 4> stageFamilies;
    std::array<QLineEdit, 4> stageDirectories;
    QLabel status, inspected, resourceSummary;
    QPlainTextEdit toolInfo, console;
    QTableWidget lumps;
    QTextBrowser qa;
    QPushButton previousPage{uiText("上一页")}, nextPage{uiText("下一页")};
    QSpinBox reportPage;
    QLabel reportRange;
    QListWidget history, issues;
    QPushButton compareVisibility{uiText("同视点比较 BSP…")};
    QPushButton compareTextures{uiText("按纹理比较世界面…")};
    QTableWidget provenance;
    QPushButton frozenMap{uiText("查看快照 MAP…")}, historyLogs{uiText("查看阶段日志…")};
    QPushButton reuseQuality{uiText("复用 F9 设置…")};
    QPushButton restoreSettings{uiText("恢复完整编译设置")};
    QPushButton rerunHistory{uiText("按原样重跑")};
    EntityBrowser browser{this};
    QPushButton openEntities{uiText("查看 BSP 实体…")};
    QListWidget entityWarnings;
    QPushButton run{uiText("开始编译")}, stop{uiText("取消编译")}, detect{uiText("检测编译器")}, loadBsp{uiText("打开 BSP…")},
        exportQa{uiText("保存检查报告…")};
    QAction* createAction{};
    QAction* openAction{};
    QAction* cancelBuildAction{};
    std::shared_ptr<CompilerAdapter> adapter;
    QFutureWatcher<JobView> watcher;
    bool busy_{}, closePending_{};
};
} // namespace gams
