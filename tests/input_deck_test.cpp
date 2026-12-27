// SPDX-License-Identifier: GPL-2.0-only
#include "MainWindow.h"
#include "DesktopTheme.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QTemporaryDir>
#include <QTextCursor>
#include <QThread>
#include <QTimer>

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

void writeFile(const QString& path, const QByteArray& contents)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size(), "Write fixture");
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "Open saved deck");
    return file.readAll();
}

void awaitFile(MainWindow& window, const QString& filename)
{
    QElapsedTimer timer;
    timer.start();
    while (!window.windowTitle().startsWith(filename + " —") && timer.elapsed() < 5000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    require(window.windowTitle().startsWith(filename + " —"), "Load FRD asynchronously");
}

void chooseSavePath(QDialog& editor, QPushButton& save, const QString& path)
{
    QTimer::singleShot(0, &editor, [&editor, path] {
        auto* picker = editor.findChild<QFileDialog*>();
        if (!picker) return;
        picker->setOption(QFileDialog::DontConfirmOverwrite);
        picker->selectFile(path);
        static_cast<QDialog*>(picker)->accept();
        if (picker->isVisible()) picker->reject();
    });
    save.click();
}

void editDeck(MainWindow& window, QAction& modify, const QString& source, const QString& destination)
{
    bool loaded = false;
    bool protectedSource = false;
    bool saved = false;
    bool savedAgain = false;
    QTimer::singleShot(0, &window, [&] {
        auto* editor = window.findChild<QDialog*>("inputDeckEditor");
        if (!editor) return;
        auto* text = editor->findChild<QPlainTextEdit*>("inputDeckText");
        auto* save = editor->findChild<QPushButton*>("saveInputDeckAs");
        auto* status = editor->findChild<QLabel*>("inputDeckStatus");
        if (text && save && status) {
            loaded = editor->windowTitle().contains("beam.v1.Inp") &&
                text->toPlainText().contains("*NODE\n1, 0., 0., 0.");
            auto load = text->document()->find("2, 2, -100.");
            if (!load.isNull()) load.insertText("2, 2, -250.");
            chooseSavePath(*editor, *save, source);
            protectedSource = status->text().contains("keep the original input deck");
            chooseSavePath(*editor, *save, destination);
            saved = status->text().startsWith("Saved ") && !text->document()->isModified();
            chooseSavePath(*editor, *save, destination + "-copy");
            savedAgain = status->text().startsWith("Saved ");
        }
        editor->done(QDialog::Accepted);
    });
    modify.trigger();
    require(loaded, "The editor shows the automatically loaded input deck");
    require(protectedSource, "Save As rejects the original deck path");
    require(saved && savedAgain, "Save As publishes the edited text and supports saving a second copy");
}

}

int main(int argc, char** argv)
try {
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication application(argc, argv);
    ccxvis::applyDesktopTheme(application);
    const QTemporaryDir temp;
    require(temp.isValid(), "Create fixture directory");
    const QByteArray frd = "    1C\n    2C\n -1    1           0           0           0\n -3\n 9999\n";
    const QByteArray inp = "\xef\xbb\xbf" "*HEADING\r\n** Test \xc2\xb5m\r\n"
        "*NODE\r\n1, 0., 0., 0.\r\n2, 1., 0., 0.\r\n*ELEMENT, TYPE=T3D2\r\n1, 1, 2\r\n"
        "*BOUNDARY\r\n1, 1, 3\r\n*STEP\r\n*STATIC\r\n*CLOAD\r\n2, 2, -100.\r\n*END STEP\r\n";
    const auto source = temp.filePath("beam.v1.Inp");
    const auto destination = temp.filePath("beam new load");
    const auto results = temp.filePath("beam.v1.FRD");
    writeFile(source, inp);
    writeFile(results, frd);

    MainWindow window;
    auto* tools = window.findChild<QMenu*>("toolsMenu");
    auto* modify = tools ? tools->findChild<QAction*>("modifyInputDeck") : nullptr;
    require(modify && !modify->isEnabled() && tools->actions().contains(modify),
            "The Tools menu has a disabled input deck editor before opening a result");
    window.openFile(results);
    awaitFile(window, "beam.v1.FRD");
    require(modify->isEnabled(), "A same-stem mixed-case INP enables the editor");

    editDeck(window, *modify, source, destination);
    auto expected = inp;
    expected.replace("2, 2, -100.", "2, 2, -250.");
    require(readFile(source) == inp, "Preserve the original deck byte for byte");
    require(readFile(destination + ".inp") == expected && readFile(destination + "-copy.inp") == expected,
            "Save changed loads with unchanged mesh rows, BOM, and CRLF line endings");

    const auto alone = temp.filePath("results-only.frd");
    writeFile(alone, frd);
    window.openFile(alone);
    awaitFile(window, "results-only.frd");
    require(!modify->isEnabled() && window.statusBar()->currentMessage().contains("No matching input deck"),
            "Missing companion leaves only the new FRD open");

    const auto invalid = temp.filePath("invalid-deck.frd");
    writeFile(invalid, frd);
    writeFile(temp.filePath("invalid-deck.inp"), QByteArray("a\0b", 3));
    window.openFile(invalid);
    awaitFile(window, "invalid-deck.frd");
    require(!modify->isEnabled() && window.statusBar()->currentMessage().contains("text input deck"),
            "A companion that is not text does not block FRD import");
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
