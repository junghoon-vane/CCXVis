// SPDX-License-Identifier: GPL-2.0-only
#include "ContourSequence.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ccxvis {
namespace {
bool sameSeries(const Frame& frame, const Frame& active)
{
    return frame.analysis == active.analysis && frame.analysisName == active.analysisName &&
           frame.subcase == active.subcase && (frame.mode > 0) == (active.mode > 0);
}

std::optional<int> matchedComponent(const Dataset& dataset, const Dataset& active, int component)
{
    if (dataset.field != active.field || dataset.complex != active.complex) return std::nullopt;
    if (component < 0) {
        for (const auto& choice : derivedChoices(dataset))
            if (static_cast<int>(choice.kind) == component) return component;
        return std::nullopt;
    }
    const auto found = std::find(dataset.components.begin(), dataset.components.end(),
                                 active.components.at(component));
    if (found == dataset.components.end()) return std::nullopt;
    return static_cast<int>(found - dataset.components.begin());
}
}

ContourValues readContourValues(FrdDocument& document, ContourSelection selection, bool readDisplacements)
{
    ContourValues result;
    auto values = document.readField(selection.dataset);
    const auto displacement = document.frames().at(selection.frame).displacement;
    if (readDisplacements && displacement) {
        const auto xyz = *displacementComponents(document.datasets().at(*displacement));
        try {
            const auto vectors = *displacement == selection.dataset ?
                FieldValues{} : document.readField(*displacement);
            const auto& channels = *displacement == selection.dataset ? values.components : vectors.components;
            const auto count = document.mesh().nodes.size();
            result.displacements.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                const Point point{channels[xyz[0]][i], channels[xyz[1]][i], channels[xyz[2]][i]};
                if (!std::all_of(point.begin(), point.end(), [](double v) { return std::isfinite(v); })) {
                    result.displacements.clear();
                    break;
                }
                result.displacements.push_back(point);
            }
        } catch (const std::runtime_error&) {
            // The selected scalar field remains viewable if its companion cannot be read.
        }
    }
    if (selection.component >= 0)
        result.scalars = std::move(values.components.at(selection.component));
    else
        result.scalars = derive(document.datasets().at(selection.dataset), values,
                                static_cast<Derived>(selection.component), selection.yieldStrength);
    return result;
}

ContourSequence compatibleFrames(const std::vector<Frame>& frames, const std::vector<Dataset>& datasets,
                                 ContourSelection active)
{
    ContourSequence sequence;
    const auto& origin = frames.at(active.frame);
    const auto& dataset = datasets.at(active.dataset);
    int first = active.frame;
    while (first > 0 && sameSeries(frames[first - 1], origin)) --first;
    for (int i = first; i < static_cast<int>(frames.size()) && sameSeries(frames[i], origin); ++i) {
        const auto before = sequence.frames.size();
        for (const auto id : frames[i].datasets) {
            if (auto component = matchedComponent(datasets[id], dataset, active.component)) {
                sequence.frames.push_back({i, id, *component, active.yieldStrength});
                break;
            }
        }
        if (sequence.frames.size() == before) ++sequence.missing;
    }
    return sequence;
}

bool deformPositions(const Mesh& mesh, const std::vector<Point>& displacements, double scale,
                     std::vector<Point>* positions)
{
    if (mesh.nodes.empty() || mesh.nodes.size() != displacements.size()) return false;
    if (positions) {
        positions->clear();
        positions->reserve(mesh.nodes.size());
    }
    for (std::size_t i = 0; i < mesh.nodes.size(); ++i) {
        auto point = mesh.nodes[i].position;
        for (int axis = 0; axis < 3; ++axis) {
            point[axis] += scale * displacements[i][axis];
            if (!std::isfinite(point[axis])) return false;
        }
        if (positions) positions->push_back(point);
    }
    return true;
}

std::vector<Point> undeformedPositions(const Mesh& mesh)
{
    std::vector<Point> positions;
    positions.reserve(mesh.nodes.size());
    for (const auto& node : mesh.nodes) positions.push_back(node.position);
    return positions;
}

void ScalarExtent::include(const std::vector<double>& values)
{
    for (const auto value : values) {
        if (!std::isfinite(value)) continue;
        if (!range_) range_ = std::array{value, value};
        else {
            (*range_)[0] = std::min((*range_)[0], value);
            (*range_)[1] = std::max((*range_)[1], value);
        }
    }
}
}
