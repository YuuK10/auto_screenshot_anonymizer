#pragma once
// One editor window: canvas, tools, properties bar, undo stack, image operations, output and
// the analysis hook (IEditorDocument).

#include "AppSettings.h"
#include "EditorApi.h"
#include "EditorTypes.h"

#include <QHash>
#include <QMainWindow>
#include <QMargins>

#include <functional>

class QAction;
class QActionGroup;
class QComboBox;
class QFontComboBox;
class QLabel;
class QMenu;
class QToolBar;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QToolButton;
class QUndoCommand;
class QUndoStack;
class QGraphicsItem;

namespace aa::ui {
class ColorButton;
}

namespace aa::editor {

class EditorScene;
class EditorView;
class TextItem;

// Handler set by aa::setAnalysisHandler (EditorApi.cpp).
const AnalysisHandler& analysisHandler();

class EditorWindow : public QMainWindow, public IEditorDocument {
public:
    EditorWindow(const QImage& image, const EditorOptions& options, const AppSettings& settings,
                 QWidget* parent = nullptr);
    ~EditorWindow() override;

    // Number of EditorWindow objects alive.
    static int openCount();

    EditorScene* editorScene() const { return scene_; }
    EditorView* view() const { return view_; }
    QUndoStack* undoStack() const { return undo_; }
    // Settings this window was opened with.
    const AppSettings& settings() const { return settings_; }

    // Annotation items, bottom to top.
    QList<QGraphicsItem*> annotationItems() const;
    QList<QGraphicsItem*> selectedAnnotations() const;

    // Tools and their default properties.
    void setTool(Tool tool);
    Tool tool() const;
    ItemProps toolProps(Tool tool) const;

    // Undoable edits.
    void push(QUndoCommand* command);
    QGraphicsItem* addItem(const ItemState& state, const QString& undoText = QStringLiteral("Add"));
    void deleteSelected();
    void bringForward();
    void sendBackward();
    void copyItems();
    void pasteItems();
    void textEditingFinished(TextItem* item, const ItemState& before);

    // Image operations (undoable). Return false when nothing changes.
    bool cropTo(const QRect& rect);
    bool applyCropTool();
    bool scaleTo(const QSize& size);
    bool expandCanvas(const QMargins& margins, const QColor& color);

    // Output.
    QImage renderExport();
    void copyImage();
    QString quickSave();  // returns the written path, empty on error
    void saveAs();
    bool saveTo(const QString& path);

    void zoomChanged();

    // IEditorDocument
    QImage baseImage() const override;
    quint64 baseGeneration() const override;
    void addRedactions(const QVector<RedactionSpec>& redactions, const QString& undoText) override;
    void setAnalysisProgress(bool running, int percent, const QString& text) override;
    void showStatus(const QString& message, int timeoutMs = 5000) override;
    QWidget* window() override { return this; }
    AnalysisChoice analysisChoice() const override { return analysisChoice_; }
    void setAnalysisChoice(const AnalysisChoice& choice);
    // Called when the shared Ollama model list was (re)loaded.
    void modelListUpdated();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void buildToolRail();
    void buildActions();
    void buildPropertiesBar();
    void buildStatusBar();
    void refreshProperties();
    void updatePropertyVisibility(bool hasSelection);
    void updateSelectionActions();
    void applyTheme();
    // Shows or hides the text of Copy / Save / Analyze depending on the window width.
    void fitActionLabels();
    void rebuildAnalyzeMenu();
    void applyZoomText(const QString& text);
    void applyProperty(const std::function<void(ItemProps&)>& change, const QString& undoText);
    void imageOperation(const QImage& after, const std::function<void(ItemState&)>& transform,
                        const QString& undoText);
    void afterOutput();
    void callClosing();
    void startAnalysis();
    ui::ColorButton* colorButton(const QString& title, bool allowNone, bool allowAlpha,
                                 const std::function<void(const QColor&)>& set);
    // Ends inline text editing so the text is committed before an image operation or export.
    void finishTextEditing();

    AppSettings settings_;
    EditorOptions options_;
    EditorScene* scene_ = nullptr;
    EditorView* view_ = nullptr;
    QUndoStack* undo_ = nullptr;
    QHash<int, ItemProps> toolProps_;
    QHash<int, QAction*> toolActions_;
    QActionGroup* toolGroup_ = nullptr;
    QAction* analyzeAction_ = nullptr;
    QToolBar* actionsBar_ = nullptr;
    QToolBar* propsBar_ = nullptr;
    QToolBar* toolRail_ = nullptr;
    QToolButton* copyButton_ = nullptr;
    QToolButton* saveButton_ = nullptr;
    QToolButton* analyzeButton_ = nullptr;
    QMenu* analyzeMenu_ = nullptr;
    AnalysisChoice analysisChoice_;
    QList<QAction*> selectionActions_;  // enabled only with a selection
    int labelsWidth_ = 0;               // actions bar width with the labels shown
    bool firstShow_ = true;
    bool closingCalled_ = false;
    bool updatingProps_ = false;

    // Properties bar: one toolbar action per group (label + control), shown only when the
    // current tool or selection uses that property.
    ItemProps shownProps_;
    ui::ColorButton* strokeButton_ = nullptr;
    ui::ColorButton* fillButton_ = nullptr;
    QSpinBox* widthSpin_ = nullptr;
    QComboBox* arrowCombo_ = nullptr;
    QFontComboBox* fontCombo_ = nullptr;
    QComboBox* fontSizeCombo_ = nullptr;
    QToolButton* boldButton_ = nullptr;
    ui::ColorButton* textBgButton_ = nullptr;
    QComboBox* redactionStyleCombo_ = nullptr;
    QSpinBox* pixelSizeSpin_ = nullptr;
    ui::ColorButton* redactionColorButton_ = nullptr;
    QLabel* strokeLabel_ = nullptr;
    QLabel* hintLabel_ = nullptr;
    QAction* strokeGroup_ = nullptr;
    QAction* fillGroup_ = nullptr;
    QAction* widthGroup_ = nullptr;
    QAction* arrowsGroup_ = nullptr;
    QAction* fontGroup_ = nullptr;
    QAction* fontSizeGroup_ = nullptr;
    QAction* boldGroup_ = nullptr;
    QAction* textBgGroup_ = nullptr;
    QAction* redactionStyleGroup_ = nullptr;
    QAction* pixelSizeGroup_ = nullptr;
    QAction* boxColorGroup_ = nullptr;
    QAction* cropGroup_ = nullptr;
    QAction* hintGroup_ = nullptr;

    // Status bar
    QComboBox* zoomCombo_ = nullptr;

    // Analysis progress (status bar)
    QWidget* progressBox_ = nullptr;
    QLabel* progressLabel_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QPushButton* cancelButton_ = nullptr;
};

}  // namespace aa::editor
