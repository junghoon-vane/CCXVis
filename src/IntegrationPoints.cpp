// SPDX-License-Identifier: GPL-2.0-only
#include "IntegrationPoints.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace ccxvis {
namespace {
using Matrix = std::vector<std::vector<double>>;
constexpr auto missing = std::numeric_limits<double>::quiet_NaN();

// Lagrange interpolation from Gauss abscissae to a natural coordinate.
// CalculiX gauss3d2/3 enumerate xi fastest, then eta, then zeta.
std::array<double,3> line(double x, int order)
{
    if (order == 2) {
        const double t = x * std::sqrt(3.);
        return {(1-t)/2, (1+t)/2, 0};
    }
    const double t = x * std::sqrt(5./3.);
    return {t*(t-1)/2, 1-t*t, t*(t+1)/2};
}

// The integration point sequence is ply, thickness station, then in-plane point.
// S4 expands to C3D8I, S8(R) to C3D20(R), S3/S6 to C3D6/C3D15.
struct ShellRule {
    int inPlane, stations, plies;
};

ShellRule shellRule(int type, std::size_t count)
{
    if (type == 7 && count == 2) return {1,2,1};
    if (type == 9 && count == 1) return {1,1,1};
    if (type == 9 && count == 8) return {4,2,1};
    if (type == 8 && count == 9) return {3,3,1};
    if (type == 10 && count == 27) return {9,3,1};
    if (type == 8 && count && count % 6 == 0) return {3,2,static_cast<int>(count/6)};
    if (type == 10 && count && count % 8 == 0) return {4,2,static_cast<int>(count/8)};
    throw std::runtime_error("Unsupported shell integration rule. Check element type, ply count and *EL PRINT data.");
}

std::array<double,3> depthWeights(int stations, ShellPoint position)
{
    switch (position) {
    case ShellPoint::Lower: if (stations > 1) return {1,0,0}; break;
    case ShellPoint::Upper:
        if (stations == 2) return {0,1,0};
        if (stations == 3) return {0,0,1};
        break;
    case ShellPoint::Middle:
        if (stations == 1) return {1,0,0};
        if (stations == 3) return {0,1,0};
        return {.5,.5,0};
    case ShellPoint::Bottom: if (stations > 1) return line(-1,stations); break;
    case ShellPoint::Top: if (stations > 1) return line(1,stations); break;
    }
    throw std::runtime_error("The selected section point is unavailable in this shell.");
}

Matrix shellWeights(int type, std::size_t count, const AverageOptions& options)
{
    const auto rule = shellRule(type,count);
    if (options.ply < 1 || options.ply > rule.plies)
        throw std::runtime_error("The selected ply is unavailable in this shell.");
    const auto depth = depthWeights(rule.stations,options.section);
    const bool triangle = type == 7 || type == 8;
    const int nodes = triangle ? (type == 7 ? 3 : 6) : (type == 9 ? 4 : 8);
    constexpr Point barycentric[] = {{1,0,0},{0,1,0},{0,0,1},{.5,.5,0},{0,.5,.5},{.5,0,.5}};
    constexpr double corners[][2] = {{-1,-1},{1,-1},{1,1},{-1,1},{0,-1},{1,0},{0,1},{-1,0}};
    Matrix matrix(nodes,std::vector<double>(count));
    for (int i = 0; i < nodes; ++i) {
        std::vector<double> plane(rule.inPlane,1./rule.inPlane);
        if (options.method != Recovery::ElementMean && rule.inPlane > 1) {
            if (triangle) {
                for (int j = 0; j < 3; ++j) plane[j] = 2*barycentric[i][j]-1./3;
            } else {
                const int n = rule.inPlane == 4 ? 2 : 3;
                const auto x = line(corners[i][0],n), y = line(corners[i][1],n);
                for (int j = 0; j < rule.inPlane; ++j) plane[j] = x[j%n]*y[j/n];
            }
        }
        for (int k = 0; k < rule.stations; ++k) {
            const auto offset = ((options.ply-1)*rule.stations+k)*rule.inPlane;
            for (int j = 0; j < rule.inPlane; ++j) matrix[i][offset+j] = depth[k]*plane[j];
        }
    }
    return matrix;
}

Matrix weights(int type, std::size_t count)
{
    if ((type == 1 || type == 3) && count == 1)
        return Matrix(type == 1 ? 8 : 4, {1.});
    if ((type == 1 && count == 8) || (type == 4 && (count == 8 || count == 27))) {
        // FRD puts the four vertical midside nodes before the upper face midsides.
        constexpr Point nodes[] = {
            {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},
            {-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1},
            {0,-1,-1},{1,0,-1},{0,1,-1},{-1,0,-1},
            {-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0},
            {0,-1,1},{1,0,1},{0,1,1},{-1,0,1}
        };
        const int order = count == 8 ? 2 : 3;
        Matrix m(type == 1 ? 8 : 20);
        for (std::size_t i = 0; i < m.size(); ++i) {
            const auto x = line(nodes[i][0],order);
            const auto y = line(nodes[i][1],order);
            const auto z = line(nodes[i][2],order);
            for (int c = 0; c < order; ++c)
                for (int b = 0; b < order; ++b)
                    for (int a = 0; a < order; ++a)
                        m[i].push_back(x[a]*y[b]*z[c]);
        }
        return m;
    }
    if (type == 6 && count == 4) {
        // Invert the four symmetric barycentric samples, then interpolate edge midpoints.
        const double scale = std::sqrt(5.);
        Matrix m(10, std::vector<double>(4,(1-scale)/4));
        constexpr int edges[][2] = {{0,1},{1,2},{2,0},{0,3},{1,3},{2,3}};
        for (int i = 0; i < 4; ++i) m[i][i] += scale;
        for (int i = 0; i < 6; ++i)
            for (int end : edges[i]) m[i+4][end] += scale/2;
        return m;
    }
    if (type == 2 && count == 2) {
        Matrix m(6);
        for (int i = 0; i < 6; ++i) {
            const auto z = line(i < 3 ? -1 : 1,2);
            m[i] = {z[0],z[1]};
        }
        return m;
    }
    if (type == 5 && count == 9) {
        // Linear interpolation in each triangle, quadratic along the prism.
        Matrix m(15);
        constexpr int triangle[] = {0,1,2,0,1,2,3,4,5,0,1,2,3,4,5};
        constexpr Point barycentric[] = {{1,0,0},{0,1,0},{0,0,1},{.5,.5,0},{0,.5,.5},{.5,0,.5}};
        for (int i = 0; i < 15; ++i) {
            const int z = i < 3 || (i >= 6 && i < 9) ? -1 : i >= 9 && i < 12 ? 0 : 1;
            for (double weight : line(z,3))
                for (double lambda : barycentric[triangle[i]])
                    m[i].push_back(weight*(2*lambda-1./3));
        }
        return m;
    }
    return {};
}

struct Range {
    double low = std::numeric_limits<double>::infinity(), high = -low;
    void add(double v) {
        if (std::isfinite(v)) {
            low = std::min(low,v);
            high = std::max(high,v);
        }
    }
    double span() const { return high-low; }
};

struct Contribution {
    std::size_t element, local, sample;
};

bool sameSamples(const IntegrationBlock::ElementSamples& a, const IntegrationBlock::ElementSamples& b)
{
    // The DAT parser represents an unavailable component as NaN.
    const auto sameValue = [](double x, double y) {
        return x == y || (std::isnan(x) && std::isnan(y));
    };
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[&](const auto& x, const auto& y) {
        return x.first == y.first && std::equal(x.second.begin(),x.second.end(),
                                                y.second.begin(),y.second.end(),sameValue);
    });
}

} // namespace

bool compatibleBlocks(const IntegrationBlock& a, const IntegrationBlock& b)
{
    return a.error.isEmpty() && b.error.isEmpty() && !a.samples.empty() && !b.samples.empty() &&
           a.outputGroup == b.outputGroup && a.time == b.time && a.label == b.label &&
           a.dataset.field == b.dataset.field && a.dataset.components == b.dataset.components &&
           a.set.compare(b.set,Qt::CaseInsensitive) != 0;
}

IntegrationBlock mergeIntegrationBlocks(const std::vector<const IntegrationBlock*>& blocks)
{
    if (blocks.empty()) throw std::runtime_error("Select an integration-point block.");
    const auto& base = *blocks.front();
    auto merged = base;
    for (std::size_t i = 1; i < blocks.size(); ++i) {
        const auto& next = *blocks[i];
        if (!compatibleBlocks(base,next))
            throw std::runtime_error("Merge requires different sets with the same output, time, field and components.");
        for (const auto& [id,rows] : next.samples) {
            const auto [it,inserted] = merged.samples.try_emplace(id,rows);
            if (!inserted && !sameSamples(it->second,rows))
                throw std::runtime_error("Conflicting integration-point data for element " + std::to_string(id) +
                                         ". Deselect the overlapping set in Merge ELSETs.");
        }
        merged.set += " + " + next.set;
    }
    return merged;
}

QString shellStationName(int type, std::size_t count, Id ip)
{
    if (ip < 1 || static_cast<std::size_t>(ip) > count) return {};
    const auto rule = shellRule(type,count);
    const int plane = (ip-1)/rule.inPlane;
    const int station = plane%rule.stations;
    const auto ply = rule.plies > 1 ? QString("Ply %1 · ").arg(1+plane/rule.stations) : QString{};
    if (rule.stations == 1 || (rule.stations == 3 && station == 1)) return ply+"Middle Gauss point";
    return ply+(station ? "Upper Gauss point" : "Lower Gauss point");
}

ShellSections shellSections(const Mesh& mesh, const IntegrationBlock& block)
{
    ShellSections sections;
    for (const auto& element : mesh.elements) {
        if (element.type < 7 || element.type > 10) continue;
        const auto it = block.samples.find(element.id);
        if (it == block.samples.end()) continue;
        const auto rule = shellRule(element.type,it->second.size());
        sections.plies = sections.plies ? std::min(sections.plies,rule.plies) : rule.plies;
        sections.singleStation |= rule.stations == 1;
        sections.interpolatedMiddle |= rule.stations == 2;
    }
    return sections;
}

RecoveredField recoverField(const Mesh& mesh, const IntegrationBlock& block, int component,
                            AverageOptions options)
{
    if (!block.error.isEmpty()) throw std::runtime_error(block.error.toStdString());
    if (block.samples.empty()) throw std::runtime_error("No integration points in this block.");
    if (options.threshold < 0 || options.threshold > 100)
        throw std::invalid_argument("Averaging threshold must be between 0 and 100 percent.");
    const bool mean = options.method == Recovery::ElementMean;
    const bool average = options.method == Recovery::NodalAverage;
    const bool after = component < 0 && average && options.invariantAfter;
    const auto channels = block.dataset.components.size();
    if (component >= 0 && static_cast<std::size_t>(component) >= channels)
        throw std::invalid_argument("Component unavailable.");

    std::unordered_map<Id,const Element*> elements;
    for (const auto& element : mesh.elements) elements.emplace(element.id,&element);
    std::map<std::pair<int,std::size_t>,Matrix> cache;
    RecoveredField result;
    std::vector<bool> touchesMissing(mesh.nodes.size(),false);
    if (block.samples.size() < mesh.elements.size()) {
        for (std::size_t i = 0; i < mesh.elements.size(); ++i) {
            const auto& element = mesh.elements[i];
            if (block.samples.count(element.id)) continue;
            result.uncoveredElements.push_back(i);
            for (auto point : element.points) touchesMissing.at(point) = true;
        }
    }
    FieldValues extrapolated;
    extrapolated.components.resize(channels);
    // Shells and solids never share an averaging region. Gauss stations of
    // different orders also have different physical depths.
    using Region = std::pair<int,int>;
    using Key = std::pair<std::size_t,Region>;
    std::map<Key,std::vector<Contribution>> groups;
    for (const auto& [id,rows] : block.samples) {
        const auto found = elements.find(id);
        const auto label = "Element " + std::to_string(id);
        if (found == elements.end()) throw std::runtime_error(label + " is absent from this FRD mesh.");
        const auto& element = *found->second;
        Id expected = 1;
        for (const auto& [ip,row] : rows)
            if (ip != expected++ || row.size() != channels)
                throw std::runtime_error(label + " has incomplete integration-point data.");
        if (rows.empty()) throw std::runtime_error(label + " has no integration points.");
        const bool shell = element.type >= 7 && element.type <= 10;
        auto [entry,fresh] = cache.try_emplace(std::make_pair(element.type,rows.size()));
        if (fresh) {
            if (shell) entry->second = shellWeights(element.type,rows.size(),options);
            else if (mean) entry->second.assign(element.points.size(),std::vector<double>(rows.size(),1./rows.size()));
            else entry->second = weights(element.type,rows.size());
        }
        const auto& matrix = entry->second;
        if (matrix.size() != element.points.size())
            throw std::runtime_error(label + " has an unsupported layout (FRD type " +
                std::to_string(element.type) + ", " + std::to_string(rows.size()) + " points).");
        int station = shell ? 1 : 0;
        if (shell && (options.section == ShellPoint::Upper || options.section == ShellPoint::Lower))
            station = shellRule(element.type,rows.size()).stations;
        const Region region{station,options.acrossMaterials ? 0 : element.material};
        const auto cell = result.mesh.elements.size();
        result.mesh.elements.push_back(element);
        for (std::size_t j = 0; j < element.points.size(); ++j) {
            const auto node = element.points[j];
            groups[{node,region}].push_back(
                {cell,j,extrapolated.components.at(0).size()});
            for (std::size_t c = 0; c < channels; ++c) {
                double value = 0;
                // A missing value on a different station must not contaminate this one.
                for (const auto& [ip,row] : rows) {
                    const auto coefficient = matrix[j][ip-1];
                    if (coefficient != 0) value += coefficient*row[c];
                }
                extrapolated.components[c].push_back(std::isfinite(value) ? value : missing);
            }
        }
    }

    const auto scalar = component < 0 ? derive(block.dataset,extrapolated,static_cast<Derived>(component))
                                      : std::move(extrapolated.components[component]);
    std::map<Region,Range> ranges;
    for (const auto& [key,group] : groups)
        for (const auto& item : group) ranges[key.second].add(scalar[item.sample]);
    FieldValues tensors;
    if (after) tensors.components.resize(channels);
    std::optional<std::size_t> lastPartial;
    for (const auto& [key,group] : groups) {
        const bool partial = touchesMissing.at(key.first);
        // Groups are sorted by node, then by material and section.
        if (partial && key.first != lastPartial) {
            ++result.partialNodes;
            lastPartial = key.first;
        }
        Range local;
        bool complete = true;
        for (const auto& item : group) {
            const auto v = scalar[item.sample];
            local.add(v);
            if (!after && !std::isfinite(v)) complete = false;
            if (after)
                for (const auto& channel : extrapolated.components)
                    if (!std::isfinite(channel[item.sample])) complete = false;
        }
        const bool join = average && complete && (!partial || options.averagePartial) && (after || (options.threshold > 0 &&
            local.span()*100 <= ranges.at(key.second).span()*options.threshold));
        if (group.size() > 1) {
            if (join) ++result.averaged;
            else ++result.split;
        }
        const auto stride = join ? group.size() : std::size_t{1};
        for (std::size_t start = 0; start < group.size(); start += stride) {
            const auto index = result.mesh.nodes.size();
            result.mesh.nodes.push_back(mesh.nodes.at(key.first));
            result.contributors.push_back(stride);
            result.partial.push_back(partial);
            result.sourceElement.push_back(result.mesh.elements[group[start].element].id);
            auto reduce = [&](const std::vector<double>& values) {
                long double sum = 0;
                for (std::size_t k = start; k < start+stride; ++k) sum += values[group[k].sample];
                return static_cast<double>(sum/stride);
            };
            if (after) {
                for (std::size_t c = 0; c < channels; ++c)
                    tensors.components[c].push_back(reduce(extrapolated.components[c]));
            } else result.values.push_back(reduce(scalar));
            for (std::size_t k = start; k < start+stride; ++k) {
                const auto& item = group[k];
                result.mesh.elements[item.element].points[item.local] = index;
            }
        }
    }
    if (after) result.values = derive(block.dataset,tensors,static_cast<Derived>(component));
    return result;
}
}
