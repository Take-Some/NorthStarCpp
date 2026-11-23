// NorthStar unified Qt editor shell, dockable panels and scene authoring.
#pragma once
#include "editor_tools.hpp"
#include <northstarcpp/scene.hpp>
#include <northstarcpp/world_foundation.hpp>
#include <northstarcpp/geometry_plugin.h>
#include <northstarcpp/engine_api_registry.hpp>
#include <northstarcpp/editor_component_reflection_api.hpp>
#include <northstarcpp/editor_scene_api.hpp>
#include <northstarcpp/editor_scene_query_api.hpp>
#include <northstarcpp/editor_scene_data_api.hpp>
#include <northstarcpp/editor_commands_api.hpp>
#include <northstarcpp/editor_materials_api.hpp>
#include <northstarcpp/editor_asset_transactions_api.hpp>
#include <northstarcpp/editor_runtime_data_api.hpp>
#include <northstarcpp/editor_vehicles_api.hpp>
#include <QMainWindow>
#include <QElapsedTimer>
#include <QVector3D>
#include <QString>
#include <QStringList>
#include <QHash>
#include <QImage>
#include <QVariant>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>
#include <array>
#include <atomic>
#include <optional>
#include <unordered_set>
#include <cstddef>
class QDockWidget;
class QGroupBox;
class QTreeWidget;
class QTreeWidgetItem;
class QStackedWidget;
class QLineEdit;
class QComboBox;
class QPushButton;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QPlainTextEdit;
class QAction;
class QToolButton;
class QMenu;
class QProcess;
class QDialog;
class QFutureWatcherBase;
class QSettings;
namespace northstarcpp::editor {
class QtContentBrowser;
class QtEditorViewport;
class QtPlaySurface;
class QtPlaceActorsPanel;
class QtTextAssetWorkspace;
class QtEditorScriptConsole;
class NativeUIPreview;
class QtEditorExtensionController;
class EditorAssetTransactions;
class QtSceneLoadingDialog;
class QtEditorWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit QtEditorWindow(QWidget* parent=nullptr);
    ~QtEditorWindow() override;
    bool openScene(QString const& file,QtSceneLoadingDialog* startupLoader=nullptr);
    bool saveScene(QString file={});
    // Store a real viewport GPU frame beside the project's manifest.
    bool captureProjectThumbnail(QString* diagnostic=nullptr);
    bool runSmoke(QString const& root);
    bool runPlaceActorsSmoke();
    bool runPawnSwitchGuiSmoke(QString const& root);
    bool runGpuSmoke(QString const& root);
    bool runVisualPrefabGpuSmoke(); // real native mesh, mouse ID picking, DPI
    bool runPlayerCheckSmoke(QString const& root);
    QString playerExecutable() const;
    // Timings for heavy Qt editor initialization phases (milliseconds).
    QString startupBreakdown() const {
        return QString("setup_ui_ms=%1 restore_workspace_ms=%2 "
                       "initial_refresh_ms=%3")
            .arg(startup_phase_ms_[0],0,'f',3)
            .arg(startup_phase_ms_[1],0,'f',3)
            .arg(startup_phase_ms_[2],0,'f',3);
    }
    void playGame();
    void playGameStandalone();
    void stopGame();
    void pauseGame();
    void resumeGame();
    void stepGame();
    void ejectGame();
    void possessGame();
    void updatePieControls();
    bool sendPieCommand(wchar_t const* command);
    bool runEmbeddedPlaySmoke(QString const& playerExecutable);
    bool runEmbeddedRenderSmoke(QString const& playerExecutable,
                                QString const& scene);
    int objectCount() const noexcept {return static_cast<int>(scene_.objects.size());}
    QtContentBrowser* contentBrowser() const {return browser_;}
    QtEditorScriptConsole* scriptConsole() const noexcept {return scriptConsole_;}
    // Native trusted extensions share the editor host's service scope.
    std::shared_ptr<api::EngineApiRegistry> engineApiRegistry() const noexcept {
        return engine_api_registry_;
    }
    // Editor-owned Content Browser: no external process or second window.
    void showContentBrowser(QString const& virtualReference={});
protected:
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
private:
    Scene scene_;
    std::filesystem::path file_;
    editor_tools::History history_;
    struct AuthoringCheckpoint {
        bool scene=false;
        std::string asset_reference;
    };
    std::vector<AuthoringCheckpoint> authoring_history_;
    std::size_t authoring_cursor_=0;
    editor_tools::GizmoOptions gizmoOptions_;
    int selection_=-1;
    std::unordered_set<std::uint64_t> selectedActorIds_;
    // Explicit per-property user edits; never infer batch dirtiness from
    // the primary actor when selected objects contain mixed values.
    std::unordered_set<QDoubleSpinBox*> inspectorDirtyScalars_;
    std::unordered_set<QCheckBox*> inspectorDirtyChecks_;
    bool dirty_=false, uiSync_=false;
    std::optional<Scene> gizmoBefore_;
    bool gizmoChanged_=false;
    float gizmoRawTotal_=0.f, gizmoAppliedTotal_=0.f;
    QElapsedTimer gizmoInspectorTimer_;
    std::array<double,3> startup_phase_ms_{};
    QtEditorViewport* viewport_{};
    QtContentBrowser* browser_{};
    std::shared_ptr<api::EngineApiRegistry> engine_api_registry_ =
        std::make_shared<api::EngineApiRegistry>();
    api::EngineApiRegistry::Lease reflection_api_lease_;
    api::EngineApiRegistry::Lease scene_api_lease_;
    api::EngineApiRegistry::Lease scene_query_api_lease_;
    api::EngineApiRegistry::Lease scene_data_api_lease_;
    api::EngineApiRegistry::Lease commands_api_lease_;
    api::EngineApiRegistry::Lease materials_api_lease_;
    api::EngineApiRegistry::Lease assets_api_lease_;
    std::shared_ptr<EditorAssetTransactions> asset_transactions_;
    std::filesystem::path asset_transactions_root_;
    api::EngineApiRegistry::Lease runtime_data_api_lease_;
    api::EngineApiRegistry::Lease vehicles_api_lease_;
    std::shared_ptr<std::atomic<bool>> scene_api_alive_ =
        std::make_shared<std::atomic<bool>>(true);
    std::uint64_t scene_api_revision_=1;

    class QtContentDrawer* contentDrawer_{};
    QTreeWidget* outliner_{};
    // Optional CEF presentation; the existing Qt tree and scene API remain
    // authoritative. No duplicate scene model or command implementation.
    QStackedWidget* outlinerStack_{};
    NativeUIPreview* cefOutliner_{};
    std::uint64_t cefOutlinerSignature_=0;
    bool cefOutlinerValid_=false;
    std::uint64_t outlinerContentHash_=0;
    bool outlinerContentValid_=false;
    QHash<quint64,QTreeWidgetItem*> outlinerItemsById_;
    QTreeWidget* dependencies_{};
    QTreeWidget* providers_{};
    QTreeWidget* publicApis_{};
    QDockWidget* scriptConsoleDock_{};
    QtEditorScriptConsole* scriptConsole_{};
    QtEditorExtensionController* extensionController_{};
    QTreeWidget* components_{};
    QLineEdit* outlinerSearch_{};
    QAction* outlinerFollowViewport_{};
    QToolButton* outlinerLocateSelection_{};
    QLineEdit* objectName_{};
    QLineEdit* assetPath_{};
    QLineEdit* visualPrefabPath_{};
    QPushButton* visualPrefabApply_{};
    // Engine-owned modular appearance slots, authored as Scene V3 components.
    std::array<QLineEdit*,6> appearanceSlots_{};
    QPushButton* appearanceApply_{};
    QComboBox* materialPicker_{};
    QPushButton* materialEditButton_{};
    QStringList cachedMaterials_;
    QString cachedMaterialRoot_;
    QHash<QString,QImage> materialSpheres_;
    QFutureWatcherBase* materialPreviewWatcher_{};
    std::uint64_t materialPreviewRevision_=0;
    int materialPreviewFocus_=1;
    QDoubleSpinBox *px_{},*py_{},*pz_{},*size_{},*mass_{};
    QDoubleSpinBox *rx_{},*ry_{},*rz_{},*sx_{},*sy_{},*sz_{};
    QCheckBox *visible_{},*collision_{};
    QGroupBox* lightSettings_{};
    QComboBox* lightType_{};
    QDoubleSpinBox *lightIntensity_{},*lightRange_{},*lightCone_{};
    QDoubleSpinBox *lightR_{},*lightG_{},*lightB_{};
    QDoubleSpinBox *lightDirX_{},*lightDirY_{},*lightDirZ_{};
    QPushButton* lightApply_{};
    QComboBox* colliderShape_{};
    QComboBox* colliderObjectType_{};
    QSpinBox* colliderSplits_{};
    QComboBox* colliderHullPreview_{};
    bool collisionHullPreviewForcedProxy_=false;
    std::array<QComboBox*,16> colliderResponses_{};
    QComboBox* colliderPreset_{};
    QPushButton* colliderSavePreset_{};
    QPushButton* colliderEditChannels_{};
    QPushButton* colliderGenerate_{};
    QDoubleSpinBox *colliderX_{},*colliderY_{},*colliderZ_{};
    QDoubleSpinBox *colliderOffsetX_{},*colliderOffsetY_{},*colliderOffsetZ_{};
    QPlainTextEdit* messages_{};
    QDockWidget *outlinerDock_{},*detailsDock_{},*contentDock_{},*dependencyDock_{},*providerDock_{},*placeActorsDock_{};
    QtPlaceActorsPanel* placeActors_{};
    QAction *undoAction_{},*redoAction_{},*saveAction_{};
    QAction *playAction_{},*stopAction_{};
    QAction *pauseAction_{},*resumeAction_{},*stepAction_{},*ejectAction_{};
    QProcess* playerProcess_{};
    QtPlaySurface* playSurface_{};
    QByteArray immersiveWorkspaceBefore_{};
    bool immersiveViewport_=false;
    QByteArray playWorkspaceBefore_{};
    bool playMenuWasVisible_=false;
    bool playStatusWasVisible_=false;
    bool embeddedPlay_=false;
    bool piePaused_=false;
    bool pieEjected_=false;
    QString configuredPlayerPath_;
    QAction* exploreModeAction_{};
    QAction* fpsModeAction_{};
    QLineEdit* detailsSearch_{};
    std::function<void()> updateDetailsFilter_;

    void wireAssetMutation(QtContentBrowser* browser);
    QtContentBrowser* createContentBrowserTab(QString const& dockId,
                                               bool activate=true,
                                               bool restorePosition=false);
    void choosePlayerExecutable();
    void launchGame(bool embedded);
    void hideEditorChromeForPlay();
    void restoreEditorChromeAfterPlay(bool clearSnapshot);
    QtPlaySurface* beginPlayOverlay();
    void endPlayOverlay();
    void resetLandscapeMode();
    // Scene-owned terrain remains visible regardless of the active editor tool.
    void syncLandscapeViewport();
    void syncLegacyTerrainViewport();
    void syncAuthoredTerrain(world::TerrainConfig const& config,
        std::string const& asset,std::string const& material,
        std::string signature);
    std::string landscapeViewportSignature_;
    void applyDefaultEditorLayout();
    void applyAssetEditorLayout();
    void toggleImmersiveViewport();
    static QSettings editorSettings(char const* application="NorthStarQtEditor");
    QVariantMap captureEditorLayout() const;
    bool restoreEditorLayout(QVariant const& layout);
    bool switchEditorLayout(QVariant const& layout);
    std::uint64_t editorLayoutRevision_=0;
    editor::EditorCommandReceipt applyCommandsViaApi(
        editor::EditorCommandBatch const& batch);
    editor::EditorSceneReceipt renameObjectViaApi(
        std::uint64_t id,std::string const& name);
    void setupUi();
    void setupScriptConsole(QMenu* viewMenu);
    void setupOutlinerPanel(std::function<QMenu*(QWidget*)> const& makePlaceActorMenu);
    void setupInspectorAndWorkspace(QMenu* viewMenu,QMenu* assetMenu,QAction* configureCharacter);
    void wireWorkspaceSignals(QPushButton* apply);
    void updateAll();
    void updateOutliner();
    void updateOutlinerSelectionControls();
    void revealOutlinerSelection();
    void updateCefOutliner();
    void updateInspector();
    void updateComponentInspector();
    void editComponent(bool create);
    void deleteComponent();
    void updateDependencies();
    void refreshProviderInspector();
    void chooseObject(int index,bool preserveMulti=false,bool scrollToActor=true);
    void selectActorsUsingAsset(QString const& reference,bool sharedAsset,
                                bool wholeContainer);
    std::uint64_t selectedPlayerBlueprintPawn() const;
    void editSelectedPlayerBlueprint();
    void renameSelected();
    void duplicateSelected();
    void setSelectedVisibility(bool visible);
    void moveSelectedToLayer(QString const& layer);
    void selectChildren();
    void deleteSelected();
    void editScene(std::function<void(Scene&)> change,int selectedAfter=-2);
    void createActor(QString const& asset,QVector3D position);
    void placeActorById(QString const& id,QVector3D position);
    void instantiatePrefab(QString const& reference,QVector3D position);
    void createProceduralActor(QString const& title,
                               NorthStarGeometryRequest request,
                               QVector3D position={0,0,0});
    void createMaterial();
    void refreshMaterialChoices(bool force=false);
    void queueMaterialPreviews(int nearIndex=1);
    void assignMaterial(int actor,QString const& reference);
    void openMaterialEditor(QString const& reference);
    void openTextAsset(QString const& physical,bool sharedAsset);
    void openUiAsset(QString const& physical,bool sharedAsset);
    void handleAssetDrop(QString const& reference,QVector3D position,int hitActor);
    void recordAuthoringChange(std::string asset_reference={});
    void undo();
    void redo();
    void log(QString const& line);
    bool confirmDiscard();
    void restoreWorkspace();
    void persistWorkspace() const;
    QString sceneTitle() const;
};
} // namespace northstarcpp::editor
