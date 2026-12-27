// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "IntegrationPoints.h"
#include <QByteArray>

namespace ccxvis {
// CalculiX can expand a shell into a brick or prism, or one element per ply.
// Retain the original shell IDs for matching DAT records and probing.
struct ShellGeometry {
    struct Definition {
        int type;
        std::size_t pointsPerPly;
        std::vector<Id> nodes;
        std::vector<int> materials;
    };
    std::map<Id,Definition> definitions;
    std::map<Id,Point> coordinates;
    static ShellGeometry read(const QByteArray& deck, const QByteArray& expansion);

    // An absent override means the native FRD topology can be used directly.
    std::optional<Mesh> project(const Mesh& mesh, const IntegrationBlock& block, int ply) const;
};
}
