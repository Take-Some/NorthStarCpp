#include "qt_editor_command_palette.hpp"
#include "qt_editor_keyboard_shortcuts.hpp"

#include <QApplication>
#include <QToolBar>

using namespace northstarcpp::editor;

static void check(bool condition, const char* message) {
    if (!condition)
        qFatal("Command search: %s", message);
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QMainWindow editor;
    auto* file = editor.menuBar()->addMenu("&File")->addMenu("Maps && Scenes");
    auto* window = editor.menuBar()->addMenu("&Window");
    auto* first = file->addAction("&Pin");
    first->setObjectName("pinScene");
    first->setShortcut(QKeySequence("Ctrl+1"));
    auto* second = window->addAction("&Pin");
    second->setObjectName("pinPanel");
    second->setShortcut(QKeySequence("Ctrl+2"));
    auto* toolbar = editor.addToolBar("Authoring");
    toolbar->addAction(first);
    toolbar->addAction("Frame Selection");
    file->addAction("Unavailable")->setEnabled(false);
    file->addAction("Invisible")->setVisible(false);
    int invocations = 0;
    QObject::connect(first, &QAction::triggered, [&] { ++invocations; });
    {
        QtEditorCommandPalette palette(&editor);
        auto* search = palette.findChild<QLineEdit*>("commandPaletteSearch");
        auto* results = palette.findChild<QListWidget*>("commandPaletteResults");
        auto* feedback = palette.findChild<QLabel*>("commandPaletteCount");
        check(search && results && feedback, "missing palette controls");
        search->setText("pin");
        check(results->count() == 2, "shared menu and toolbar action listed twice");
        search->setText("FRame");
        check(results->count() == 1, "toolbar command missing");
        for (auto query : {"Unavailable", "Invisible", "File Ctrl+2"}) {
            search->setText(query);
            check(results->count() == 0 && feedback->text().contains("No matching"),
                  "unavailable or mismatched command offered");
        }
        search->setText("  ctRL+1   PIN  sCenes  ");
        check(results->count() == 1 && results->currentItem()->text().contains("File > Maps & Scenes"),
              "menu and binding did not disambiguate two identically named commands");
        search->returnPressed();
        QCoreApplication::processEvents();
        check(invocations == 1, "selecting a result must invoke the original action exactly once");
    }
    QTimer::singleShot(0, &editor, [&] {
        auto* dialog = editor.findChild<QDialog*>("keyboardShortcutsDialog");
        check(dialog, "missing keyboard shortcuts dialog");
        auto* search = dialog->findChild<QLineEdit*>("shortcutSearch");
        auto* tree = dialog->findChild<QTreeWidget*>("shortcutActionTree");
        auto* sequence = dialog->findChild<QKeySequenceEdit*>("shortcutSequenceInput");
        auto* assign = dialog->findChild<QPushButton*>("assignShortcut");
        auto* clear = dialog->findChild<QPushButton*>("unbindShortcut");
        auto* reset = dialog->findChild<QPushButton*>("resetSelectedShortcut");
        check(search && tree && sequence && assign && clear && reset, "missing shortcut controls");
        search->setText("piNscEnE FILE");
        check(tree->currentItem() && tree->currentItem()->text(1) == "Ctrl+1",
              "action ID and menu lookup failed");
        search->setText("  ctRL+2  pIN   wIndow ");
        check(tree->currentItem() && tree->currentItem()->text(1) == "Ctrl+2" &&
              sequence->keySequence() == second->shortcut(), "a filtered-out command is still selected");
        clear->click();
        check(!tree->currentItem() && !assign->isEnabled() && !clear->isEnabled() &&
              !reset->isEnabled() && !sequence->isEnabled(),
              "editing the binding must refresh the filter and clear the hidden target");
        search->clear();
        check(tree->currentItem() && assign->isEnabled(), "clearing search failed to restore editing");
        dialog->reject();
    });
    shortcuts::openEditor(&editor);
    check(first->shortcut() == QKeySequence("Ctrl+1") && second->shortcut() == QKeySequence("Ctrl+2"),
          "cancel changed a live binding");
    return 0;
}
