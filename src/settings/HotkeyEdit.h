#pragma once
// Key-capture field for a global hotkey.
//
// QKeySequenceEdit cannot record PrintScreen on Windows: the system sends no WM_KEYDOWN for
// VK_SNAPSHOT, and the application's own low-level hook swallows the configured combinations.
// While this field has focus it installs its own WH_KEYBOARD_LL hook (the most recently
// installed hook runs first), records PrintScreen with the current modifiers and swallows it.
// Other keys arrive through the normal key events.

#include <QLineEdit>
#include <QString>

namespace aa::settings {

class HotkeyEdit : public QLineEdit {
    Q_OBJECT
public:
    explicit HotkeyEdit(QWidget* parent = nullptr);
    ~HotkeyEdit() override;

    // QKeySequence portable text ("Print", "Ctrl+Print"), empty = disabled.
    QString sequence() const { return sequence_; }
    void setSequence(const QString& portableText);
    void clearSequence() { setSequence(QString()); }

    // Records a key with modifiers (Qt::Key | Qt::KeyboardModifiers). Public for the hook and tests.
    void recordKey(int key, Qt::KeyboardModifiers modifiers);

    // Removes the keyboard hook if this field owns it (focus out, hide, dialog closed).
    void removeHook();

signals:
    void sequenceChanged(const QString& portableText);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void installHook();
    void showSequence();

    QString sequence_;
};

}  // namespace aa::settings
