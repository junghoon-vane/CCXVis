// SPDX-License-Identifier: GPL-2.0-only
#include "ShellGeometry.h"

#include <QFile>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ccxvis;

QByteArray read(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error("Cannot open " + path.toStdString());
    return file.readAll();
}

struct Example {
    FrdDocument doc;
    std::vector<IntegrationBlock> blocks;

    explicit Example(const QString& stem)
        : doc(FrdDocument::open(stem.toStdString()+".frd")),
          blocks(parseIntegrationPoints(QString::fromUtf8(read(stem+".dat"))))
    {
        std::cout << stem.toStdString() << std::endl;
    }

    const IntegrationBlock& stress(const QString& set, double time = 1) const
    {
        for (const auto& b : blocks)
            if (b.label == "Stresses" && b.set == set && b.time == time) return b;
        throw std::runtime_error("Missing stress block for " + set.toStdString());
    }
};

void coverage(const RecoveredField& result, std::size_t printed, std::size_t total, std::size_t boundary)
{
    if (result.mesh.elements.size()!=printed || result.uncoveredElements.size()!=total-printed ||
        result.partialNodes!=boundary) throw std::runtime_error("Unexpected element coverage or boundary count");
}

void expect(const RecoveredField& result, Id element, Id node, double value, std::size_t count)
{
    for (const auto& e : result.mesh.elements) {
        if (e.id != element) continue;
        for (auto i : e.points) {
            if (result.mesh.nodes.at(i).id != node) continue;
            if (result.contributors.at(i)==count && std::abs(result.values.at(i)-value)<1e-4) return;
            throw std::runtime_error("Unexpected value or contribution count at node " + std::to_string(node) +
                                     " of element " + std::to_string(element));
        }
    }
    throw std::runtime_error("Missing element or node");
}

void plate()
{
    Example ex("01-plate/plate");
    const auto& frame = ex.stress("EALL");
    AverageOptions o{Recovery::NodalAverage,100};
    auto r = recoverField(ex.doc.mesh(),frame,0,o);
    coverage(r,20,24,16);
    expect(r,2,45,70./3,3);
    o.averagePartial = false;
    r = recoverField(ex.doc.mesh(),frame,0,o);
    expect(r,2,45,20,1);
    expect(r,3,45,30,1);
    expect(r,1,44,15,4);
    r = recoverField(ex.doc.mesh(),mergeIntegrationBlocks({&frame,&ex.stress("CORE")}),0,o);
    coverage(r,24,24,0);
    expect(r,2,45,25,4);
    expect(r,9,53,35,4);
}

void overlap()
{
    Example ex("02-overlap/overlap");
    const auto& pair = ex.stress("PAIR");
    AverageOptions o{Recovery::NodalAverage,100,true};
    auto r = recoverField(ex.doc.mesh(),pair,2,o);
    coverage(r,2,3,4);
    expect(r,1,1,15,2);
    o.averagePartial = false;
    r = recoverField(ex.doc.mesh(),pair,2,o);
    expect(r,1,2,10,1);
    expect(r,2,2,20,1);
    for (auto set : {"LAST","OVERLAP"}) {
        r = recoverField(ex.doc.mesh(),mergeIntegrationBlocks({&pair,&ex.stress(set)}),2,o);
        coverage(r,3,3,0);
        expect(r,1,1,20,3);
    }
    const auto all = mergeIntegrationBlocks({&pair,&ex.stress("LAST"),&ex.stress("OVERLAP")});
    expect(recoverField(ex.doc.mesh(),all,2,o),1,2,20,3);
}

void loadSteps()
{
    Example ex("03-load-steps/steps");
    if (compatibleBlocks(ex.stress("LEFT",.5),ex.stress("RIGHT",1)))
        throw std::runtime_error("Different load steps offered for merging");
    for (auto time : {.5,1.}) {
        const auto& left = ex.stress("LEFT",time);
        const auto both = mergeIntegrationBlocks({&left,&ex.stress("RIGHT",time)});
        AverageOptions o{Recovery::NodalAverage,100};
        coverage(recoverField(ex.doc.mesh(),left,0,o),1,2,4);
        auto r = recoverField(ex.doc.mesh(),both,0,o);
        coverage(r,2,2,0);
        expect(r,1,2,10*time,1);
        expect(r,2,2,30*time,1);
        o.acrossMaterials = true;
        expect(recoverField(ex.doc.mesh(),both,0,o),1,2,20*time,2);
    }
}

void shell()
{
    Example ex("04-shell/shell");
    const auto model = ShellGeometry::read(read("04-shell/shell.inp"),read("04-shell/shell.12d"));
    const auto& root = ex.stress("ROOT");
    AverageOptions o{Recovery::NodalAverage,100};
    o.section = ShellPoint::Lower;
    auto mesh = model.project(ex.doc.mesh(),root,1).value();
    auto r = recoverField(mesh,root,0,o);
    coverage(r,1,2,2);
    expect(r,1,2,-10.23146,1);
    const auto both = mergeIntegrationBlocks({&root,&ex.stress("TIP")});
    mesh = model.project(ex.doc.mesh(),both,1).value();
    r = recoverField(mesh,both,0,o);
    coverage(r,2,2,0);
    expect(r,1,2,-6.85743,2);
    o.section = ShellPoint::Upper;
    expect(recoverField(mesh,both,0,o),1,2,6.85743,2);
    o.section = ShellPoint::Middle;
    expect(recoverField(mesh,both,0,o),1,2,0,2);
}
}

int main()
try {
    plate();
    overlap();
    loadSteps();
    shell();
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
