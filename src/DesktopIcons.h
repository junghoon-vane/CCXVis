// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <QIcon>

namespace ccxvis {

enum class Icon {
    Open, Export, Fit, Isometric, Front, Back, Right, Left, Top, Bottom,
    Surface, Edge, Mesh, FeaturedEdge, FeaturedMesh, Deform, Section, Probe,
    Animate, Chart, Edit, Frames, Legend, Palette,
    BackFolder, ForwardFolder, ParentFolder, NewFolder, ListView, DetailView
};

QIcon desktopIcon(Icon symbol);
QPixmap meshIllustration();

}
