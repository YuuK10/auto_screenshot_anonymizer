// Window-modal dialog helpers (src/ui/Dialogs.h): a dialog must block only its own window, so a
// capture overlay or another editor opened meanwhile still gets input (docs/PLAN.md §3.14).
#include "Dialogs.h"

#include <QApplication>
#include <QColorDialog>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <functional>

namespace {

// Runs `check` on the modal dialog once its nested event loop runs, then closes the dialog.
// The dialog is closed even if `check` finds nothing, so a failing test cannot hang.
void whenModal(const std::function<void(QWidget*)>& check) {
    QTimer::singleShot(0, qApp, [check] {
        QWidget* modal = QApplication::activeModalWidget();
        check(modal);
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()); dialog && dialog->isVisible())
            dialog->reject();
    });
}

// A click sent through the window system path, which applies Qt's modal blocking (the QWidget
// overload of QTest::mouseClick bypasses it).
void clickWindow(QWidget* window) {
    QTest::mouseClick(window->windowHandle(), Qt::LeftButton, Qt::NoModifier,
                      QPoint(window->width() / 2, window->height() / 2));
}

}  // namespace

class TestDialogs : public QObject {
    Q_OBJECT
private slots:
    void init() {
        owner_ = new QWidget;
        owner_->setWindowTitle(QStringLiteral("owner"));
        owner_->setGeometry(0, 0, 200, 100);
        owner_->show();
        other_ = new QPushButton(QStringLiteral("other"));  // stands for the capture overlay
        other_->setGeometry(300, 0, 120, 40);
        other_->show();
        QVERIFY(QTest::qWaitForWindowExposed(owner_));
        QVERIFY(QTest::qWaitForWindowExposed(other_));
        clicks_ = 0;
        connect(other_, &QPushButton::clicked, this, [this] { ++clicks_; });
    }

    void cleanup() {
        delete other_;
        delete owner_;
    }

    // Control: proves that clickWindow() sees Qt's modal blocking at all.
    void applicationModalExecBlocksOtherWindows() {
        QDialog dialog(owner_);
        Qt::WindowModality modality = Qt::NonModal;
        whenModal([&](QWidget* modal) {
            if (modal) modality = modal->windowModality();
            clickWindow(other_);
        });
        dialog.exec();
        QCOMPARE(modality, Qt::ApplicationModal);
        QCOMPARE(clicks_, 0);
    }

    void execWindowModalLeavesOtherWindowsUsable() {
        QDialog dialog(owner_);
        Qt::WindowModality modality = Qt::NonModal;
        int ownerClicks = 0;
        auto* ownerButton = new QPushButton(owner_);
        ownerButton->setGeometry(0, 0, 200, 100);
        ownerButton->show();
        connect(ownerButton, &QPushButton::clicked, ownerButton, [&] { ++ownerClicks; });
        whenModal([&](QWidget* modal) {
            if (modal) modality = modal->windowModality();
            clickWindow(other_);   // another window: not blocked
            clickWindow(owner_);   // the dialog's own window: blocked
        });
        QCOMPARE(aa::ui::execWindowModal(dialog), int(QDialog::Rejected));
        QCOMPARE(modality, Qt::WindowModal);
        QCOMPARE(clicks_, 1);
        QCOMPARE(ownerClicks, 0);
    }

    void showWarningIsWindowModal() {
        bool seen = false;
        whenModal([&](QWidget* modal) {
            auto* box = qobject_cast<QMessageBox*>(modal);
            seen = box && box->windowModality() == Qt::WindowModal && box->parentWidget() == owner_ &&
                   box->text() == QStringLiteral("text");
            clickWindow(other_);
        });
        aa::ui::showWarning(owner_, QStringLiteral("title"), QStringLiteral("text"));
        QVERIFY(seen);
        QCOMPARE(clicks_, 1);
    }

    void pickColorReturnsChoiceOrInvalid() {
        bool seen = false;
        whenModal([&](QWidget* modal) {
            auto* dialog = qobject_cast<QColorDialog*>(modal);
            seen = dialog && dialog->windowModality() == Qt::WindowModal &&
                   dialog->currentColor() == QColor(Qt::blue) && dialog->windowTitle() == QStringLiteral("Pick");
            clickWindow(other_);
            if (dialog) {
                dialog->setCurrentColor(Qt::red);
                dialog->accept();
            }
        });
        QCOMPARE(aa::ui::pickColor(owner_, Qt::blue, QStringLiteral("Pick")), QColor(Qt::red));
        QVERIFY(seen);
        QCOMPARE(clicks_, 1);

        whenModal([](QWidget*) {});  // closed with reject()
        QVERIFY(!aa::ui::pickColor(owner_, Qt::blue, QStringLiteral("Pick")).isValid());
    }

    void pickSaveFileNameKeepsFilterAndPath() {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = QDir(dir.path()).filePath(QStringLiteral("shot.jpg"));
        const QString png = QStringLiteral("PNG image (*.png)");
        const QString jpg = QStringLiteral("JPEG image (*.jpg *.jpeg)");
        QString selected = jpg;
        bool seen = false;
        whenModal([&](QWidget* modal) {
            auto* dialog = qobject_cast<QFileDialog*>(modal);
            seen = dialog && dialog->windowModality() == Qt::WindowModal &&
                   dialog->acceptMode() == QFileDialog::AcceptSave && dialog->selectedNameFilter() == jpg;
            clickWindow(other_);
            if (dialog) {
                dialog->selectFile(path);
                // QFileDialog::accept() is protected; the public QDialog::accept() dispatches to it.
                static_cast<QDialog*>(dialog)->accept();
            }
        });
        const QString result = aa::ui::pickSaveFileName(owner_, QStringLiteral("Save as"), path,
                                                        png + QStringLiteral(";;") + jpg, &selected);
        QVERIFY(seen);
        QCOMPARE(clicks_, 1);
        QCOMPARE(QDir::cleanPath(result), QDir::cleanPath(path));
        QCOMPARE(selected, jpg);

        whenModal([](QWidget*) {});  // closed with reject()
        QVERIFY(aa::ui::pickSaveFileName(owner_, QStringLiteral("Save as"), path, png).isEmpty());
    }

private:
    QWidget* owner_ = nullptr;
    QPushButton* other_ = nullptr;
    int clicks_ = 0;
};

QTEST_MAIN(TestDialogs)
#include "test_dialogs.moc"
