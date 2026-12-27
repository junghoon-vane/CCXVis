// SPDX-License-Identifier: GPL-2.0-only
#include "ShellGeometry.h"

#include <QRegularExpression>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

namespace ccxvis {
namespace {
struct Form {
    int type, nodes, points;
};
const std::map<QString,Form> forms{
    {"S3",{7,3,2}}, {"S4",{9,4,8}}, {"S4R",{9,4,1}},
    {"S6",{8,6,9}}, {"S8",{10,8,27}}, {"S8R",{10,8,8}}
};

QString parameter(const QStringList& fields, const QString& key)
{
    for (const auto& f : fields)
        if (f.startsWith(key+"=")) return f.mid(key.size()+1);
    return {};
}

void addElement(ShellGeometry& model, const QString& type, const QStringList& row)
{
    const auto form = forms.find(type);
    if (form == forms.end() || row.size() != form->second.nodes+1) return;
    const auto id = row.front().toLongLong();
    if (id <= 0) return;
    ShellGeometry::Definition definition{form->second.type,static_cast<std::size_t>(form->second.points),{},{}};
    for (int i = 1; i < row.size(); ++i) {
        const auto node = row[i].toLongLong();
        if (node <= 0) return;
        definition.nodes.push_back(node);
    }
    model.definitions.emplace(id,std::move(definition));
}
}

ShellGeometry ShellGeometry::read(const QByteArray& deck, const QByteArray& expansion)
{
    ShellGeometry model;
    // The solver's .12d log retains original connectivity even for included elements.
    const QRegularExpression header(R"re(^ELEMENT (\d+) with label "(S[3468]R?) *" and with nodes:)re");
    const auto lines = QString::fromUtf8(expansion).split('\n');
    for (int i = 0; i+1 < lines.size(); ++i) {
        const auto match = header.match(lines[i].simplified());
        if (!match.hasMatch()) continue;
        auto nodes = lines[i+1].simplified().split(' ');
        nodes.prepend(match.captured(1));
        addElement(model,match.captured(2),nodes);
    }
    // Use the input deck for expanded elements without a log, and for composite
    // reference geometry. Composite FRD cell IDs differ from the DAT element IDs.
    const auto upper = deck.toUpper();
    const bool composite = upper.contains("COMPOSITE");
    if (!composite && !upper.contains("SHELL") && !upper.contains("TYPE=S")) return model;
    QString keyword, type, set;
    bool layered = false, generate = false;
    std::map<QString,std::vector<Id>> sets;
    std::map<QString,std::vector<int>> layers;
    std::map<QString,int> materials;
    for (auto row : QString::fromUtf8(upper).split('\n')) {
        row = row.simplified().remove(' ');
        if (row.isEmpty() || row.startsWith("**")) continue;
        auto fields = row.split(',');
        if (row.startsWith('*')) {
            keyword = fields.first();
            type = parameter(fields,"TYPE");
            set = parameter(fields,"ELSET");
            generate = fields.contains("GENERATE");
            layered = keyword == "*SHELLSECTION" && fields.contains("COMPOSITE") && !set.isEmpty();
            continue;
        }
        if (keyword == "*ELEMENT" && forms.count(type)) {
            while (fields.size() > 1 && fields.last().isEmpty()) fields.removeLast();
            addElement(model,type,fields);
            if (composite && !set.isEmpty()) sets[set].push_back(fields.first().toLongLong());
        } else if (composite && keyword == "*ELSET" && !set.isEmpty()) {
            if (generate) {
                const Id first = fields.value(0).toLongLong(), last = fields.value(1).toLongLong();
                const Id step = fields.value(2).isEmpty() ? 1 : fields[2].toLongLong();
                if (first <= 0 || step <= 0) continue;
                for (auto it = model.definitions.lower_bound(first); it != model.definitions.end() && it->first <= last; ++it)
                    if ((it->first-first)%step == 0) sets[set].push_back(it->first);
            } else {
                for (const auto& item : fields) if (item.toLongLong() > 0) sets[set].push_back(item.toLongLong());
            }
        } else if (composite && keyword == "*NODE" && fields.size() >= 3) {
            Point p{};
            bool valid = true;
            for (int j = 0; j < 3; ++j) {
                auto coordinate = fields.value(j+1);
                if (coordinate.isEmpty()) continue;
                bool ok;
                p[j] = coordinate.replace('D','E').toDouble(&ok);
                valid &= ok && std::isfinite(p[j]);
            }
            if (valid) model.coordinates.emplace(fields.first().toLongLong(),p);
        } else if (layered && fields.size() >= 3 && !fields.at(2).isEmpty()) {
            const auto material = materials.emplace(fields.at(2),-1-static_cast<int>(materials.size()));
            layers[set].push_back(material.first->second);
        }
    }
    for (const auto& [name,plies] : layers) {
        for (auto id : sets[name]) {
            auto found = model.definitions.find(id);
            if (found == model.definitions.end()) continue;
            auto& def = found->second;
            def.materials = plies;
            if (def.type == 8) def.pointsPerPly = 6;
        }
    }
    return model;
}

std::optional<Mesh> ShellGeometry::project(const Mesh& mesh, const IntegrationBlock& block, int ply) const
{
    if (definitions.empty()) return {};
    std::unordered_map<Id,std::size_t> indices;
    for (std::size_t i = 0; i < mesh.elements.size(); ++i) indices.emplace(mesh.elements[i].id,i);
    std::optional<Mesh> projected;
    std::map<Id,std::size_t> originalNodes;
    std::vector<int> layerTypes;
    // Project both sides of an ELSET boundary so unprinted shells share the
    // same reference nodes as the printed ones.
    for (const auto& [id,def] : definitions) {
        const auto sample = block.samples.find(id);
        const bool printed = sample != block.samples.end();
        const auto cell = indices.find(id);
        const auto* original = cell == indices.end() ? nullptr : &mesh.elements[cell->second];
        const auto label = "Shell " + std::to_string(id);
        const bool composite = !def.materials.empty();
        const auto plies = composite ? def.materials.size() : 1;
        if (printed && sample->second.size() != plies*def.pointsPerPly)
            throw std::runtime_error(label + " has an unexpected integration-point count. Check the deck and ply definitions.");
        if (original && original->type == def.type && !composite) continue;
        if (printed && (ply < 1 || static_cast<std::size_t>(ply) > plies))
            throw std::runtime_error(label + " does not contain the selected ply.");
        const bool triangle = def.type == 7 || def.type == 8;
        const int corners = triangle ? 3 : 4;
        const int expandedType = triangle ? (def.type == 7 ? 2 : 5) : (def.type == 9 ? 1 : 4);
        if (!composite && (!original || original->type != expandedType)) {
            if (!printed) continue;
            throw std::runtime_error(label + " does not match the FRD mesh.");
        }
        if (composite && !original) layerTypes.insert(layerTypes.end(),plies,expandedType);
        if (!projected) projected = mesh;
        Element shell{id,def.type,{},composite ? def.materials[printed ? ply-1 : 0] : original->material};
        for (int j = 0; j < static_cast<int>(def.nodes.size()); ++j) {
            const Id node = def.nodes[j];
            auto [at,fresh] = originalNodes.emplace(node,projected->nodes.size());
            if (fresh) {
                Point p;
                if (composite) {
                    const auto xyz = coordinates.find(node);
                    if (xyz == coordinates.end())
                        throw std::runtime_error("Composite shells need explicit reference nodes in the input deck.");
                    p = xyz->second;
                } else {
                    // FRD places vertical midsides between bottom and top edge midsides.
                    const auto lo = j < corners ? j : j+corners;
                    const auto hi = j < corners ? j+corners : j+3*corners;
                    const auto& a = mesh.nodes.at(original->points.at(lo)).position;
                    const auto& b = mesh.nodes.at(original->points.at(hi)).position;
                    for (int k = 0; k < 3; ++k) p[k] = (a[k]+b[k])/2;
                }
                projected->nodes.push_back({node,p});
            }
            shell.points.push_back(at->second);
        }
        if (original) projected->elements[cell->second] = std::move(shell);
        else projected->elements.push_back(std::move(shell));
    }
    if (!layerTypes.empty()) {
        // CalculiX frd.c numbers generated ply cells consecutively after the
        // highest original element ID, in shell ID and then ply order.
        Id last = 0;
        for (const auto& element : mesh.elements) last = std::max(last,element.id);
        const Id base = last - static_cast<Id>(layerTypes.size());
        if (base < definitions.rbegin()->first)
            throw std::runtime_error("Cannot match composite ply IDs. Check the FRD and input deck.");
        for (std::size_t i = 0; i < layerTypes.size(); ++i) {
            const auto cell = indices.find(base+1+static_cast<Id>(i));
            if (cell == indices.end() || mesh.elements[cell->second].type != layerTypes[i])
                throw std::runtime_error("Cannot match composite ply cells. Check the FRD and input deck.");
        }
        auto& cells = projected->elements;
        cells.erase(std::remove_if(cells.begin(),cells.end(),
                    [base](const Element& e) { return e.id > base; }),cells.end());
    }
    return projected;
}
}
