#pragma once
// Undo commands of the editor. An item outside the scene is owned by exactly one command:
// the AddItemsCommand while it is undone, or the RemoveItemsCommand while it is done. That
// command deletes it. The window clears its undo stack before its scene dies.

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
    bool done_ = false;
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
    bool done_ = false;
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
