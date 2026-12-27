// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "FrdDocument.h"
#include <QString>
#include <map>

namespace ccxvis {

struct IntegrationBlock {
    QString label, set;
    double time = 0;
    Dataset dataset;
    // Original element and integration point IDs. Separate blocks even at repeated times.
    using ElementSamples = std::map<Id, std::vector<double>>;
    std::map<Id, ElementSamples> samples;
    QString error;
    std::size_t outputGroup = 0; // Distinguish repeated times and increments in a DAT file.
};

std::vector<IntegrationBlock> parseIntegrationPoints(QString text);

bool compatibleBlocks(const IntegrationBlock& a, const IntegrationBlock& b);
IntegrationBlock mergeIntegrationBlocks(const std::vector<const IntegrationBlock*>& blocks);

enum class Recovery { NodalAverage, Extrapolated, ElementMean };
enum class ShellPoint { Lower, Middle, Upper, Bottom, Top };
struct ShellSections {
    int plies = 0;
    bool singleStation = false;
    bool interpolatedMiddle = false;
};

QString shellStationName(int type, std::size_t count, Id ip);
ShellSections shellSections(const Mesh& mesh, const IntegrationBlock& block);

struct AverageOptions {
    Recovery method = Recovery::NodalAverage;
    int threshold = 75;
    bool acrossMaterials = false;
    bool invariantAfter = false;
    ShellPoint section = ShellPoint::Middle;
    int ply = 1;
    bool averagePartial = true;
};

struct RecoveredField {
    Mesh mesh;
    std::vector<double> values;
    // One point per element contribution where a discontinuity must be preserved.
    std::vector<Id> sourceElement;
    std::vector<std::size_t> contributors;
    // Indices in the input mesh. Unprinted elements never enter the result mesh.
    std::vector<std::size_t> uncoveredElements;
    std::vector<bool> partial; // Per recovered point, including split copies.
    std::size_t partialNodes = 0;
    std::size_t averaged = 0, split = 0;
};

RecoveredField recoverField(const Mesh& mesh, const IntegrationBlock& block,
                            int component, AverageOptions options = {});
}
