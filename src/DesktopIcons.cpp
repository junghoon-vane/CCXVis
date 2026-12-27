// SPDX-License-Identifier: GPL-2.0-only
#include "DesktopIcons.h"

#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace ccxvis {
namespace {

// Draw on a 24-unit grid so menu and toolbar icons share the same proportions.
void drawIcon(QPainter& painter, Icon symbol, bool disabled)
{
    const QColor ink(disabled ? "#929ba6" : "#263c51");
    const QColor accent(disabled ? "#8b9ca6" : "#00748b");
    const QColor shade(disabled ? "#dde2e6" : "#a8dce5");
    const auto pen = [](QColor color, double width = 1.7) {
        return QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    };
    const auto line = [&](std::initializer_list<QPointF> path) {
        painter.drawPolyline(path.begin(), static_cast<int>(path.size()));
    };
    const auto face = [&](std::initializer_list<QPointF> path, QColor fill) {
        painter.setBrush(fill);
        painter.drawPolygon(path.begin(), static_cast<int>(path.size()));
        painter.setBrush(Qt::NoBrush);
    };

    painter.setPen(pen(ink));
    switch (symbol) {
    case Icon::BackFolder:
    case Icon::ForwardFolder:
    case Icon::ParentFolder:
        painter.translate(12, 12);
        if (symbol == Icon::ForwardFolder) painter.rotate(180);
        if (symbol == Icon::ParentFolder) painter.rotate(90);
        painter.setPen(pen(ink, 2.2));
        line({{0, -7}, {-7, 0}, {0, 7}});
        painter.drawLine(-7, 0, 8, 0);
        break;
    case Icon::NewFolder:
        line({{10, 19}, {3, 19}, {3, 5}, {10, 5}, {12, 8}, {21, 8}, {21, 11}});
        painter.setPen(pen(accent, 2.2));
        painter.drawLine(13, 17, 21, 17);
        painter.drawLine(17, 13, 17, 21);
        break;
    case Icon::ListView:
        for (const int y : {5, 12, 19}) {
            painter.setPen(pen(accent, 3));
            painter.drawPoint(4, y);
            painter.setPen(pen(ink, 2));
            painter.drawLine(9, y, 20, y);
        }
        break;
    case Icon::DetailView:
        painter.drawRoundedRect(QRectF(2.5, 4, 19, 16), 1.5, 1.5);
        painter.drawLine(14, 9, 14, 20);
        painter.drawLine(3, 14, 21, 14);
        painter.setPen(pen(accent, 2));
        painter.drawLine(3, 9, 21, 9);
        break;
    case Icon::Open:
        line({{3, 18}, {3, 5}, {9, 5}, {12, 8}, {20, 8}, {20, 11}});
        painter.setPen(pen(accent));
        face({{3, 19}, {6, 11}, {22, 11}, {19, 19}}, shade);
        break;
    case Icon::Export:
        painter.drawRoundedRect(QRectF(2.5, 5, 19, 15), 2, 2);
        painter.setPen(pen(accent));
        painter.drawEllipse(QPointF(8, 10), 1.5, 1.5);
        line({{3, 18}, {8, 14}, {11, 16}, {16, 11}, {21, 16}});
        break;
    case Icon::Fit:
        for (int x : {-1, 1}) {
            for (int y : {-1, 1}) {
                const QPointF corner(12 + 9 * x, 12 + 9 * y);
                line({corner + QPointF(-5 * x, 0), corner, corner + QPointF(0, -5 * y)});
            }
        }
        painter.setPen(pen(accent));
        painter.setBrush(shade);
        painter.drawRoundedRect(QRectF(7, 8, 10, 8), 1, 1);
        break;
    case Icon::Isometric:
        painter.setPen(pen(ink, 1.5));
        face({{3, 7}, {12, 2}, {21, 7}, {12, 12}}, accent);
        face({{3, 7}, {12, 12}, {12, 22}, {3, 17}}, shade);
        line({{21, 7}, {21, 17}, {12, 22}});
        break;
    case Icon::Front:
    case Icon::Back:
    case Icon::Right:
    case Icon::Left:
    case Icon::Top:
    case Icon::Bottom: {
        if (symbol == Icon::Left || symbol == Icon::Back) {
            painter.translate(24, 0);
            painter.scale(-1, 1);
        }
        if (symbol == Icon::Bottom) {
            painter.translate(0, 24);
            painter.scale(1, -1);
        }
        painter.setPen(pen(ink, 1.4));
        const QColor empty(Qt::transparent);
        face({{3, 8}, {9, 3}, {21, 3}, {15, 8}}, symbol == Icon::Top || symbol == Icon::Bottom ? accent : empty);
        face({{15, 8}, {21, 3}, {21, 16}, {15, 21}}, symbol == Icon::Right || symbol == Icon::Left ? accent : empty);
        if (symbol == Icon::Front || symbol == Icon::Back) painter.setBrush(symbol == Icon::Front ? accent : shade);
        painter.drawRect(QRectF(3, 8, 12, 13));
        break;
    }
    case Icon::Surface:
    case Icon::Edge:
    case Icon::Mesh:
    case Icon::FeaturedEdge:
    case Icon::FeaturedMesh: {
        const bool featured = symbol == Icon::FeaturedEdge || symbol == Icon::FeaturedMesh;
        painter.setPen(pen(featured ? accent : ink, featured ? 2.4 : 1.6));
        face({{2, 17}, {7, 5}, {22, 7}, {17, 19}}, symbol == Icon::Edge ? QColor(Qt::transparent) : shade);
        if (symbol == Icon::Mesh || symbol == Icon::FeaturedMesh || symbol == Icon::Edge) {
            painter.setPen(pen(featured ? ink : accent, 1.3));
            line({{4.5, 11}, {19.5, 13}});
            line({{12, 5.7}, {7, 17.7}});
            line({{17, 6.3}, {12, 18.3}});
        }
        break;
    }
    case Icon::Deform: {
        painter.setPen(QPen(ink, 1.4, Qt::DashLine));
        painter.drawRect(QRectF(3, 5, 18, 7));
        QPainterPath shape(QPointF(3, 5));
        shape.cubicTo(12, 5, 16, 9, 21, 15);
        shape.lineTo(16, 20);
        shape.cubicTo(12, 15, 8, 12, 3, 12);
        shape.closeSubpath();
        painter.setPen(pen(accent));
        painter.setBrush(shade);
        painter.drawPath(shape);
        break;
    }
    case Icon::Section:
        line({{5, 11}, {5, 6}, {12, 2}, {19, 6}, {19, 11}});
        line({{5, 6}, {12, 10}, {19, 6}});
        line({{12, 10}, {12, 14}});
        line({{5, 14}, {5, 18}, {12, 22}, {19, 18}, {19, 14}});
        painter.setPen(pen(accent));
        face({{2, 12}, {5, 10}, {12, 14}, {19, 10}, {22, 12}, {12, 18}}, shade);
        break;
    case Icon::Probe:
        painter.drawEllipse(QPointF(12, 12), 7, 7);
        painter.setPen(pen(accent));
        for (int angle = 0; angle < 360; angle += 90) {
            painter.drawLine(12, 2, 12, 7);
            painter.translate(12, 12);
            painter.rotate(90);
            painter.translate(-12, -12);
        }
        painter.setBrush(accent);
        painter.drawEllipse(QPointF(12, 12), 1.5, 1.5);
        break;
    case Icon::Animate:
        painter.drawEllipse(QPointF(12, 12), 9, 9);
        painter.setPen(pen(accent, 1.3));
        face({{10, 8}, {16, 12}, {10, 16}}, accent);
        break;
    case Icon::Chart:
        line({{3, 3}, {3, 20}, {22, 20}});
        painter.setPen(pen(accent));
        line({{6, 15}, {11, 9}, {15, 12}, {21, 5}});
        break;
    case Icon::Edit:
        line({{13, 3}, {4, 3}, {4, 21}, {18, 21}, {18, 15}});
        painter.setPen(pen(accent));
        face({{8, 16}, {9, 12}, {18, 3}, {21, 6}, {12, 15}}, shade);
        break;
    case Icon::Frames:
        painter.drawRoundedRect(QRectF(3, 3, 18, 14), 2, 2);
        painter.setPen(pen(accent));
        painter.drawLine(6, 21, 18, 21);
        line({{10, 7}, {14, 10}, {10, 13}});
        break;
    case Icon::Legend:
        painter.drawRect(QRectF(4, 3, 6, 18));
        painter.setPen(pen(accent));
        for (int y : {4, 12, 20}) painter.drawLine(14, y, 20, y);
        break;
    case Icon::Palette:
        painter.setPen(Qt::NoPen);
        for (int i = 0; i < 5; ++i) {
            const auto color = disabled ? ink : QColor::fromHsv(230 - 55 * i, 178, 245);
            painter.fillRect(QRect(2 + 4 * i, 5, 4, 14), color);
        }
        break;
    }
}
}

QIcon desktopIcon(Icon symbol)
{
    QIcon icon;
    for (const auto mode : {QIcon::Normal, QIcon::Disabled}) {
        for (const int size : {16, 20, 24, 32, 40, 48}) {
            QPixmap image(size, size);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.scale(size / 24., size / 24.);
            drawIcon(painter, symbol, mode == QIcon::Disabled);
            painter.end();
            icon.addPixmap(image, mode);
        }
    }
    return icon;
}

QPixmap meshIllustration()
{
    QPixmap image(560, 256);
    image.setDevicePixelRatio(2.);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);

    // Project a curved quadrilateral mesh and shade it across its span.
    constexpr int columns = 16;
    constexpr int rows = 7;
    const auto node = [](int i, int j) {
        const double u = static_cast<double>(i) / columns;
        const double v = static_cast<double>(j) / rows;
        const double wave = std::sin(6.28 * (u + .3 * v));
        return QPointF(6 + 212 * u + 56 * v, 84 - 43 * v + 31 * wave - 10 * u);
    };
    QLinearGradient colors(0, 0, 280, 0);
    colors.setColorAt(0, QColor("#7460e0"));
    colors.setColorAt(.36, QColor("#398cec"));
    colors.setColorAt(.7, QColor("#33d3cc"));
    colors.setColorAt(1, QColor("#c3ec85"));
    painter.setBrush(colors);
    painter.setPen(QPen(QColor("#153449"), .85));
    for (int j = rows - 1; j >= 0; --j) {
        for (int i = 0; i < columns; ++i) {
            const QPointF cell[] = {node(i, j), node(i + 1, j), node(i + 1, j + 1), node(i, j + 1)};
            painter.drawPolygon(cell, 4);
        }
    }
    return image;
}
}
