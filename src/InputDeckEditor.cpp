// SPDX-License-Identifier: GPL-2.0-only
#include "InputDeckEditor.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QShortcut>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

#include <filesystem>

namespace ccxvis {
namespace {
constexpr auto utf8Bom = "\xef\xbb\xbf";

QFileInfo companionFile(const QFileInfo& results)
{
    const auto directory = results.absoluteDir();
    const auto name = results.completeBaseName();
    const QFileInfo exact(directory.filePath(name + ".inp"));
    if (exact.isFile()) return exact;
    for (const auto& candidate : directory.entryInfoList(QDir::Files | QDir::Hidden, QDir::Name))
        if (candidate.completeBaseName() == name && candidate.suffix().compare("inp", Qt::CaseInsensitive) == 0)
            return candidate;
    return {};
}

bool sameSource(const QString& path, const QString& source)
{
    if (QFileInfo(path).absoluteFilePath() == QFileInfo(source).absoluteFilePath()) return true;
    std::error_code error;
    return std::filesystem::equivalent(QFile::encodeName(path).constData(),
                                       QFile::encodeName(source).constData(), error);
}
}

InputDeck readCompanionInputDeck(const QString& resultsPath)
{
    const auto companion = companionFile(QFileInfo(resultsPath));
    if (companion.filePath().isEmpty() || companion.absoluteFilePath() == resultsPath) return {};
    QFile file(companion.absoluteFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return {file.fileName(), {}, "Could not read " + companion.fileName() + " (" + file.errorString() + ")"};
    auto bytes = file.readAll();
    if (file.error() != QFileDevice::NoError)
        return {file.fileName(), {}, "Could not read " + companion.fileName() + " (" + file.errorString() + ")"};
    if (bytes.contains('\0'))
        return {file.fileName(), {}, "Could not open " + companion.fileName() + " as a text input deck"};
    return {file.fileName(), std::move(bytes), {}};
}

InputDeckEditor::InputDeckEditor(const InputDeck& deck, QWidget* parent)
    : QDialog(parent), sourcePath_(deck.path), savedBytes_(deck.bytes)
{
    setObjectName("inputDeckEditor");
    setWindowTitle("Modify input deck — " + QFileInfo(deck.path).fileName());
    resize(880, 640);

    auto content = deck.bytes;
    utf8Bom_ = content.startsWith(utf8Bom);
    if (utf8Bom_) content.remove(0, 3);
    auto decoded = QString::fromUtf8(content);
    latin1_ = decoded.toUtf8() != content;
    if (latin1_) decoded = QString::fromLatin1(content);
    const auto firstBreak = decoded.indexOf(QRegularExpression("[\\r\\n]"));
    if (firstBreak >= 0 && decoded[firstBreak] == '\r')
        lineEnding_ = decoded.mid(firstBreak, 2) == "\r\n" ? "\r\n" : "\r";
    decoded.replace("\r\n", "\n").replace('\r', '\n');

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);
    auto* source = new QLabel(deck.path, this);
    source->setTextFormat(Qt::PlainText);
    source->setTextInteractionFlags(Qt::TextSelectableByMouse);
    source->setWordWrap(true);
    layout->addWidget(source);

    auto* findRow = new QHBoxLayout;
    findRow->setSpacing(8);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText("Find a keyword or value");
    search_->setAccessibleName("Find in input deck");
    auto* find = new QPushButton("Find Next", this);
    find->setAutoDefault(false);
    findRow->addWidget(search_, 1);
    findRow->addWidget(find);
    layout->addLayout(findRow);

    text_ = new QPlainTextEdit(this);
    text_->setObjectName("inputDeckText");
    text_->setAccessibleName("CalculiX input deck");
    auto editorFont = text_->font();
    editorFont.setFamilies({"Source Code Pro", "DejaVu Sans Mono", "monospace"});
    editorFont.setStyleHint(QFont::Monospace);
    editorFont.setFixedPitch(true);
    text_->setFont(editorFont);
    text_->setLineWrapMode(QPlainTextEdit::NoWrap);
    text_->setPlainText(decoded);
    layout->addWidget(text_, 1);
    status_ = new QLabel(this);
    status_->setObjectName("inputDeckStatus");
    status_->setTextFormat(Qt::PlainText);
    status_->setWordWrap(true);
    layout->addWidget(status_);

    auto* buttons = new QHBoxLayout;
    auto* save = new QPushButton("Save As…", this);
    save->setObjectName("saveInputDeckAs");
    save->setAutoDefault(false);
    auto* close = new QPushButton("Close", this);
    close->setAutoDefault(false);
    buttons->addStretch();
    buttons->addWidget(save);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    connect(find, &QPushButton::clicked, this, &InputDeckEditor::findNext);
    connect(search_, &QLineEdit::returnPressed, this, &InputDeckEditor::findNext);
    auto* findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this] {
        search_->setFocus();
        search_->selectAll();
    });
    connect(save, &QPushButton::clicked, this, &InputDeckEditor::saveAs);
    connect(close, &QPushButton::clicked, this, &InputDeckEditor::reject);
    text_->setFocus();
}

void InputDeckEditor::findNext()
{
    const auto query = search_->text();
    if (query.isEmpty()) return;
    auto found = text_->document()->find(query, text_->textCursor());
    if (found.isNull()) found = text_->document()->find(query);
    if (found.isNull()) {
        status_->setText("No match for " + query);
        return;
    }
    text_->setTextCursor(found);
    text_->ensureCursorVisible();
    status_->clear();
}

void InputDeckEditor::saveAs()
{
    const QFileInfo source(sourcePath_);
    const auto proposal = source.absoluteDir().filePath(source.completeBaseName() + "-modified.inp");
    QFileDialog picker(this, "Save Input Deck As", proposal, "CalculiX input decks (*.inp *.INP)");
    picker.setAcceptMode(QFileDialog::AcceptSave);
    picker.setDefaultSuffix("inp");
    if (picker.exec() != QDialog::Accepted) return;
    const auto path = picker.selectedFiles().first();
    if (sameSource(path, sourcePath_)) {
        status_->setText("Choose a new filename to keep the original input deck.");
        return;
    }

    auto bytes = savedBytes_;
    if (text_->document()->isModified()) {
        auto edited = text_->document()->toRawText().replace(QChar::ParagraphSeparator, '\n');
        if (lineEnding_ != "\n") edited.replace("\n", lineEnding_);
        bytes = latin1_ ? edited.toLatin1() : edited.toUtf8();
        if (latin1_ && QString::fromLatin1(bytes) != edited) {
            status_->setText("This input deck uses a legacy character encoding. Remove characters that it cannot store.");
            return;
        }
        if (utf8Bom_) bytes.prepend(utf8Bom);
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        status_->setText("Could not save " + path + " (" + file.errorString() + ")");
        return;
    }
    savedBytes_ = std::move(bytes);
    text_->document()->setModified(false);
    status_->setText("Saved " + path);
}

void InputDeckEditor::reject()
{
    if (text_->document()->isModified() &&
        QMessageBox::question(this, "Discard input deck edits?", "Close the editor and discard unsaved changes?",
                              QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard)
        return;
    QDialog::reject();
}
}
