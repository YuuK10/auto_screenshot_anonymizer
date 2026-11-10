#include "EditorCommands.h"

#include "EditorItems.h"
#include "EditorScene.h"

namespace aa::editor {

namespace {

void addAll(EditorScene* scene, const QList<QGraphicsItem*>& items) {
    for (QGraphicsItem* item : items) {
        if (item->scene() != scene) scene->addItem(item);
    }
}

void removeAll(EditorScene* scene, const QList<QGraphicsItem*>& items) {
    for (QGraphicsItem* item : items) {
        if (item->scene() == scene) {
            item->setSelected(false);
            scene->removeItem(item);
        }
    }
}

void deleteDetached(const QList<QGraphicsItem*>& items) {
    for (QGraphicsItem* item : items) {
        if (!item->scene()) delete item;
    }
}

}  // namespace

AddItemsCommand::AddItemsCommand(EditorScene* scene, const QList<QGraphicsItem*>& items,
                                 const QString& text)
    : QUndoCommand(text), scene_(scene), items_(items) {}

AddItemsCommand::~AddItemsCommand() {
    if (!done_) deleteDetached(items_);
}

void AddItemsCommand::redo() {
    addAll(scene_, items_);
    done_ = true;
}

void AddItemsCommand::undo() {
    removeAll(scene_, items_);
    done_ = false;
}

RemoveItemsCommand::RemoveItemsCommand(EditorScene* scene, const QList<QGraphicsItem*>& items,
                                       const QString& text)
    : QUndoCommand(text), scene_(scene), items_(items) {}

RemoveItemsCommand::~RemoveItemsCommand() {
    if (done_) deleteDetached(items_);
}

void RemoveItemsCommand::redo() {
    removeAll(scene_, items_);
    done_ = true;
}

void RemoveItemsCommand::undo() {
    addAll(scene_, items_);
    done_ = false;
}

SetStatesCommand::SetStatesCommand(const QVector<StateChange>& changes, const QString& text)
    : QUndoCommand(text), changes_(changes) {}

void SetStatesCommand::redo() {
    for (const StateChange& c : changes_) {
        if (AnnotItem* a = asAnnot(c.item)) a->setState(c.after);
    }
}

void SetStatesCommand::undo() {
    for (const StateChange& c : changes_) {
        if (AnnotItem* a = asAnnot(c.item)) a->setState(c.before);
    }
}

ImageOpCommand::ImageOpCommand(EditorScene* scene, const QImage& before, const QImage& after,
                               const QVector<StateChange>& changes, const QString& text)
    : QUndoCommand(text), scene_(scene), before_(before), after_(after), changes_(changes) {}

void ImageOpCommand::redo() {
    scene_->setBaseImage(after_);
    for (const StateChange& c : changes_) {
        if (AnnotItem* a = asAnnot(c.item)) a->setState(c.after);
    }
}

void ImageOpCommand::undo() {
    scene_->setBaseImage(before_);
    for (const StateChange& c : changes_) {
        if (AnnotItem* a = asAnnot(c.item)) a->setState(c.before);
    }
}

}  // namespace aa::editor
