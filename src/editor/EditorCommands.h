#pragma once
// Undo commands of the editor. Items removed from the scene are owned by the command that
// removed them and deleted with it; the window clears its undo stack before its scene dies.

#include "EditorTypes.h"

#include <QImage>
#include <QList>
#include <QUndoCommand>
#include <QVector>

class QGraphicsItem;

namespace aa::editor {

class EditorScene;

struct StateChange {
    QGraphicsItem* item = nullptr;
    ItemState before;
    ItemState after;
};

// Adds items (they may already be in the scene when the command is pushed: an item drawn
// interactively is added at mouse press and committed at release).
class AddItemsCommand : public QUndoCommand {
public:
    AddItemsCommand(EditorScene* scene, const QList<QGraphicsItem*>& items, const QString& text);
    ~AddItemsCommand() override;
    void redo() override;
    void undo() override;

private:
    EditorScene* scene_;
    QList<QGraphicsItem*> items_;
};

class RemoveItemsCommand : public QUndoCommand {
public:
    RemoveItemsCommand(EditorScene* scene, const QList<QGraphicsItem*>& items, const QString& text);
    ~RemoveItemsCommand() override;
    void redo() override;
    void undo() override;

private:
    EditorScene* scene_;
    QList<QGraphicsItem*> items_;
};

// Move, resize, property change, z-order: restores full item states.
class SetStatesCommand : public QUndoCommand {
public:
    SetStatesCommand(const QVector<StateChange>& changes, const QString& text);
    void redo() override;
    void undo() override;

private:
    QVector<StateChange> changes_;
};

// Crop, scale, expand: replaces the base image (incrementing the generation) and transforms
// the items.
class ImageOpCommand : public QUndoCommand {
public:
    ImageOpCommand(EditorScene* scene, const QImage& before, const QImage& after,
                   const QVector<StateChange>& changes, const QString& text);
    void redo() override;
    void undo() override;

private:
    EditorScene* scene_;
    QImage before_;
    QImage after_;
    QVector<StateChange> changes_;
};

}  // namespace aa::editor
