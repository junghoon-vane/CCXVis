// SPDX-License-Identifier: GPL-2.0-only
#include "DesktopTheme.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <QStyleFactory>

namespace ccxvis {

void applyDesktopTheme(QApplication& application)
{
    application.setStyle(QStyleFactory::create("Fusion"));

    QPalette palette;
    palette.setColor(QPalette::Window, QColor("#f5f5f5"));
    palette.setColor(QPalette::Base, QColor("#ffffff"));
    palette.setColor(QPalette::AlternateBase, QColor("#f0f4f7"));
    palette.setColor(QPalette::Button, QColor("#edf1f4"));
    palette.setColor(QPalette::WindowText, QColor("#1e2b38"));
    palette.setColor(QPalette::Text, QColor("#142332"));
    palette.setColor(QPalette::ButtonText, QColor("#1e2b38"));
    palette.setColor(QPalette::PlaceholderText, QColor("#606d7a"));
    palette.setColor(QPalette::Light, QColor("#ffffff"));
    palette.setColor(QPalette::Midlight, QColor("#d9dfe5"));
    palette.setColor(QPalette::Mid, QColor("#adb9c4"));
    palette.setColor(QPalette::Dark, QColor("#687987"));
    palette.setColor(QPalette::Shadow, QColor("#465461"));
    palette.setColor(QPalette::Highlight, QColor("#006e84"));
    palette.setColor(QPalette::HighlightedText, QColor("#ffffff"));
    palette.setColor(QPalette::Link, QColor("#00697e"));
    palette.setColor(QPalette::LinkVisited, QColor("#5749a2"));
    palette.setColor(QPalette::ToolTipBase, QColor("#ffffff"));
    palette.setColor(QPalette::ToolTipText, QColor("#142332"));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::PlaceholderText})
        palette.setColor(QPalette::Disabled, role, QColor("#78838e"));
    palette.setColor(QPalette::Disabled, QPalette::Base, QColor("#f2f3f4"));
    palette.setColor(QPalette::Disabled, QPalette::Button, QColor("#eff1f3"));
    application.setPalette(palette);

    auto font = application.font();
    if (font.pointSizeF() > 0 && font.pointSizeF() < 10.) font.setPointSizeF(10.);
    application.setFont(font);

    application.setStyleSheet(QStringLiteral(R"(
        QMenuBar {
            background: palette(window);
            border-bottom: 1px solid palette(midlight);
            spacing: 4px;
            padding: 4px 12px;
        }
        QMenuBar::item {
            background: transparent;
            padding: 5px 10px;
            border-radius: 5px;
        }
        QMenuBar::item:selected, QMenuBar::item:pressed {
            background: #d7eff4;
        }
        QMenu {
            background: palette(window);
            border: 1px solid palette(mid);
            padding: 5px;
        }
        QMenu::item {
            padding: 7px 26px 7px 12px;
            border-radius: 5px;
        }
        QMenu::item:checked {
            background: #d7eff4;
            color: palette(link);
        }
        QMenu::item:selected {
            background: #c3e6ed;
            color: palette(window-text);
        }
        QMenu::separator {
            height: 1px;
            margin: 4px 8px;
            background: palette(midlight);
        }

        QToolBar {
            background: palette(window);
            border: 0;
            spacing: 8px;
            padding: 9px 14px;
        }
        QToolBar#resultsToolbar {
            padding: 7px 8px;
            border-bottom: 1px solid palette(mid);
        }
        QToolBar#sectionControls { border-top: 1px solid palette(mid); }
        QToolBar::separator {
            width: 1px;
            margin: 3px 0;
            background: palette(mid);
        }
        QToolBar QLabel {
            color: #495c6d;
            font-size: 10pt;
            font-weight: 600;
        }
        QToolBar#resultsToolbar QToolButton {
            background: transparent;
            border: 1px solid transparent;
            border-radius: 7px;
            padding: 5px;
            font-size: 10pt;
        }
        QToolBar#resultsToolbar QToolButton::menu-indicator {
            subcontrol-origin: padding;
            subcontrol-position: top right;
            top: 10px;
            right: 0;
        }
        QToolBar#resultsToolbar QToolButton:hover {
            background: palette(button);
            border-color: palette(mid);
        }
        QToolBar#resultsToolbar QToolButton:checked,
        QToolBar#resultsToolbar QToolButton:pressed {
            background: #d7eff4;
            border-color: #5f9fac;
            color: palette(link);
        }
        QToolBar#resultsToolbar QToolButton:focus { border-color: palette(link); }
        QToolButton#openResultsButton {
            padding: 10px 20px;
            background: #e2f4f7;
            border: 1px solid #5f9fac;
            color: #00586b;
            font-weight: 600;
        }
        QToolButton#openResultsButton:hover, QToolButton#openResultsButton:focus {
            background: #c3e6ed;
            border-color: palette(link);
        }

        QPushButton, QToolButton {
            background: palette(button);
            color: palette(button-text);
            border: 1px solid palette(mid);
            border-radius: 6px;
            padding: 6px 12px;
        }
        QPushButton:hover, QToolButton:hover {
            background: #e0e9ef;
        }
        QPushButton:pressed, QToolButton:pressed, QToolButton:checked {
            background: #d7eff4;
            color: palette(link);
            border-color: palette(link);
        }
        QPushButton#saveInputDeckAs:enabled, QPushButton#animationExport:enabled {
            background: palette(link);
            color: palette(base);
            border-color: palette(link);
            font-weight: 600;
        }
        QPushButton#saveInputDeckAs:hover, QPushButton#animationExport:hover {
            background: #00576a;
        }
        QPushButton#saveInputDeckAs:pressed, QPushButton#animationExport:pressed {
            background: #004556;
        }
        QPushButton:disabled, QToolButton:disabled {
            color: #78838e;
            border-color: palette(midlight);
        }

        QComboBox, QLineEdit, QPlainTextEdit, QListWidget {
            background: palette(base);
            color: palette(text);
            border: 1px solid palette(mid);
            border-radius: 6px;
        }
        QComboBox, QLineEdit { padding: 5px 8px; }
        QAbstractSpinBox QLineEdit {
            padding: 3px 5px;
            border: 0;
            background: transparent;
        }
        QPlainTextEdit { padding: 7px; }
        QComboBox QAbstractItemView {
            background: palette(window);
            border: 1px solid palette(mid);
            padding: 3px;
            selection-background-color: palette(highlight);
            selection-color: palette(highlighted-text);
        }
        QListWidget::item { padding: 5px 4px; }
        QListWidget::indicator:unchecked {
            width: 12px;
            height: 12px;
            background: palette(base);
            border: 1px solid palette(mid);
            border-radius: 3px;
        }
        QScrollBar:vertical, QScrollBar:horizontal {
            background: palette(base);
            border: 0;
            margin: 2px;
        }
        QScrollBar:vertical { width: 11px; }
        QScrollBar:horizontal { height: 11px; }
        QScrollBar::handle {
            background: palette(mid);
            border-radius: 3px;
        }
        QScrollBar::handle:vertical { min-height: 28px; }
        QScrollBar::handle:horizontal { min-width: 28px; }
        QScrollBar::handle:hover { background: palette(dark); }
        QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
        QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
        QComboBox:hover, QLineEdit:hover { border-color: palette(dark); }
        QComboBox:disabled, QLineEdit:disabled { border-color: palette(midlight); }
        QPushButton:focus, QToolButton:focus, QComboBox:focus,
        QLineEdit:focus, QPlainTextEdit:focus, QListWidget:focus {
            border-color: palette(link);
        }

        QProgressBar {
            background: palette(base);
            border: 1px solid palette(mid);
            border-radius: 5px;
            text-align: center;
        }
        QProgressBar::chunk {
            background: palette(highlight);
            border-radius: 4px;
        }
        QStatusBar {
            background: palette(window);
            border-top: 1px solid palette(midlight);
            padding: 4px 10px;
        }
        QStatusBar::item { border: 0; }
        QStatusBar QLabel#probeValue { color: palette(link); }
        QToolTip {
            background: palette(tool-tip-base);
            color: palette(tool-tip-text);
            border: 1px solid palette(mid);
            padding: 5px 8px;
        }
    )"));
}

}
