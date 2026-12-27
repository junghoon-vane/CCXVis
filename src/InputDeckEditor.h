// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <QByteArray>
#include <QDialog>
#include <QString>

class QLabel;
class QLineEdit;
class QPlainTextEdit;

namespace ccxvis {

struct InputDeck {
    QString path;
    QByteArray bytes;
    QString error;
};

InputDeck readCompanionInputDeck(const QString& resultsPath);

class InputDeckEditor : public QDialog {
public:
    InputDeckEditor(const InputDeck& deck, QWidget* parent);

    void reject() override;

private:
    void findNext();
    void saveAs();

    QString sourcePath_;
    QByteArray savedBytes_;
    QString lineEnding_ = "\n";
    bool utf8Bom_ = false;
    bool latin1_ = false;
    QPlainTextEdit* text_;
    QLineEdit* search_;
    QLabel* status_;
};

}
