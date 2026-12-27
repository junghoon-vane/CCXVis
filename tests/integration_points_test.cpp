// SPDX-License-Identifier: GPL-2.0-only
#include "CurveData.h"
#include "IntegrationPoints.h"
#include "ShellGeometry.h"
#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCheckBox>
#include <QLabel>
#include <QMenu>
#include <vtkActor.h>
#include <vtkActorCollection.h>
#include <vtkPolyDataMapper.h>
#include <vtkPolyData.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {
using namespace ccxvis;

void check(bool ok, const char* message)
{
    if (!ok) throw std::runtime_error(message);
}

double at(const RecoveredField& result, std::size_t element, std::size_t local)
{
    return result.values.at(result.mesh.elements.at(element).points.at(local));
}

void testAverages()
{
    Mesh mesh;
    for (int i = 0; i < 10; ++i) mesh.nodes.push_back({i+1,{}});
    mesh.elements = {{8,3,{0,1,2,3},4},{17,3,{4,1,2,3},4},{99,3,{5,6,7,8},4}};
    const auto blocks = parseIntegrationPoints(
        "stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set TEST and time 1D0\n"
        "17 1 -10 0 0 0 0 0\n8 1 10 0 0 0 0 0\n99 1 90 0 0 0 0 0\n");
    const auto& field = blocks.at(0);
    check(field.time == 1 && field.set == "TEST" && field.dataset.components.at(4) == "SXZ",
          "Parse the actual DAT component order");
    AverageOptions options;
    options.threshold = 19;
    auto result = recoverField(mesh,field,0,options);
    check(result.split == 3 && result.mesh.nodes.size() == 12 &&
          at(result,0,1) == 10 && at(result,1,1) == -10, "Preserve jumps over regional threshold");
    options.threshold = 21;
    result = recoverField(mesh,field,0,options);
    check(result.averaged == 3 && result.mesh.nodes.size() == 9 && at(result,0,1) == 0 &&
          at(result,0,0) == 10, "Equal element weights at shared nodes only");
    options.threshold = 0;
    check(recoverField(mesh,field,0,options).averaged == 0, "Zero disables averaging");
    options.threshold = 100;
    mesh.elements[1].material = 5;
    check(at(recoverField(mesh,field,0,options),0,1) == 10, "Preserve material boundaries");
    options.acrossMaterials = true;
    const int mises = static_cast<int>(Derived::Mises);
    check(std::abs(at(recoverField(mesh,field,mises,options),0,1)-10) < 1e-12, "Average von Mises");
    options.invariantAfter = true;
    options.threshold = 0;
    check(at(recoverField(mesh,field,mises,options),0,1) == 0, "Calculate von Mises after tensor averaging");
    options.method = Recovery::Extrapolated;
    check(at(recoverField(mesh,field,0,options),1,1) == -10, "Unaveraged values remain distinct");
    for (const auto& bad : {"8 1 7\n8 1 9\n","8 2 7\n","8 1 7 OR\n","101 1 7\n","8 1 7\n8 2 8\n"}) {
        const auto invalid = parseIntegrationPoints(QString("stresses (elem, integ.pnt.,sxx) for set E and time 1\n")+bad);
        bool rejected = false;
        try { recoverField(mesh,invalid.at(0),0); } catch (const std::runtime_error&) { rejected = true; }
        check(rejected,"Reject duplicate, missing, local, unmatched and unsupported integration data");
    }
}

void testPartialCoverage()
{
    Mesh mesh;
    mesh.nodes.resize(7);
    mesh.elements = {{8,3,{0,1,2,3}}, {17,3,{0,1,2,4}}, {99,3,{0,1,5,6}}};
    auto block = parseIntegrationPoints(
        "stresses (elem, integ.pnt.,sxx) for set EALL and time 1\n8 1 10\n17 1 30\n").at(0);
    AverageOptions o;
    o.threshold = 100;
    auto r = recoverField(mesh,block,0,o);
    check(r.uncoveredElements == std::vector<std::size_t>{2} && r.mesh.elements.size()==2 &&
          r.partialNodes==2 && r.averaged==3 && at(r,0,0)==20,
          "Average only the available contributions and count distinct boundary nodes");
    o.averagePartial = false;
    r = recoverField(mesh,block,0,o);
    check(r.split==2 && r.averaged==1 && at(r,0,0)==10 && at(r,1,0)==30 &&
          at(r,0,2)==20 && r.partial.at(r.mesh.elements[0].points[0]) &&
          !r.partial.at(r.mesh.elements[0].points[2]), "Split only partially covered nodes");
    block.samples[99][1] = {50};
    r = recoverField(mesh,block,0,o);
    check(r.uncoveredElements.empty() && r.partialNodes==0 && at(r,0,0)==30,
          "Restoring coverage permits averaging again");
}

void testSetMerge()
{
    const auto blocks = parseIntegrationPoints(
        "INCREMENT 1\nstresses (elem, integ.pnt.,sxx) for set LEFT and time 1\n8 1 10\n"
        "stresses (elem, integ.pnt.,sxx) for set RIGHT and time 1\n17 1 30\n"
        "stresses (elem, integ.pnt.,sxx) for set BOTH and time 1\n8 1 10\n17 1 30\n"
        "stresses (elem, integ.pnt.,sxx) for set BAD and time 1\n8 1 20\n"
        "stresses (elem, integ.pnt.,syy) for set OTHER and time 1\n8 1 10\n"
        "strains (elem, integ.pnt.,exx) for set RIGHT and time 1\n17 1 0.1\n"
        "INCREMENT 2\nstresses (elem, integ.pnt.,sxx) for set RIGHT and time 1\n17 1 40\n"
        "stresses (elem, integ.pnt.,sxx) for set RIGHT and time 2\n17 1 40\n");
    const auto merged = mergeIntegrationBlocks({&blocks.at(0),&blocks.at(1),&blocks.at(2)});
    check(merged.samples.size()==2 && merged.samples.at(17).at(1).front()==30 &&
          blocks[0].samples.size()==1, "Union of overlapping sets counts each element only once");
    for (int index : {3,4,5,6,7}) {
        bool rejected = false;
        try { mergeIntegrationBlocks({&blocks[0],&blocks.at(index)}); }
        catch (const std::runtime_error&) { rejected = true; }
        check(rejected, "Reject conflicting values, components, fields, increments and times");
    }
}

void testRepeatedOutputsAndMissingSamples()
{
    const auto blocks = parseIntegrationPoints(
        "stresses (elem, integ.pnt.,sxx) for set LEFT and time 1\n8 1 *****\n"
        "stresses (elem, integ.pnt.,sxx) for set RIGHT and time 1\n8 1 *****\n17 1 30\n"
        "stresses (elem, integ.pnt.,sxx) for set LEFT and time 1\n8 1 40\n"
        "stresses (elem, integ.pnt.,sxx) for set RIGHT and time 1\n17 1 50\n");
    check(!compatibleBlocks(blocks.at(0),blocks.at(3)) && compatibleBlocks(blocks[2],blocks[3]),
          "Keep repeated outputs separate even without explicit increment headers");
    const auto merged = mergeIntegrationBlocks({&blocks[0],&blocks[1]});
    check(merged.samples.size()==2 && std::isnan(merged.samples.at(8).at(1)[0]),
          "Identical missing channels in overlapping sets must stay missing");
}

void testExtrapolation()
{
    Mesh mesh;
    mesh.nodes.resize(20);
    mesh.elements.push_back({32,1,{0,1,2,3,4,5,6,7}});
    IntegrationBlock b;
    b.dataset = {"Stresses",{"SXX"}};
    for (int i = 0; i < 8; ++i) {
        const double g = 1/std::sqrt(3.);
        b.samples[32][i+1] = {3+g*((i&1?1:-1)+(i&2?2:-2)+(i&4?4:-4))};
    }
    const auto brick = recoverField(mesh,b,0);
    check(std::abs(at(brick,0,6)-10)<1e-10 && std::abs(at(brick,0,3)-0)<1e-10,
          "Recover a linear brick gradient in FRD ordering");
    const auto mean = recoverField(mesh,b,0,{Recovery::ElementMean});
    for (auto v : mean.values) check(std::abs(v-3)<1e-10,"Element IP mean");

    mesh.elements.front().type = 4;
    for (int i = 8; i < 20; ++i) mesh.elements.front().points.push_back(i);
    for (int i = 0; i < 27; ++i) {
        double x = (i%3-1)*std::sqrt(.6), z = (i/9-1)*std::sqrt(.6);
        b.samples[32][i+1] = {x*x+2*z};
    }
    const auto quadratic = recoverField(mesh,b,0);
    check(std::abs(at(quadratic,0,12)-1)<1e-10 && std::abs(at(quadratic,0,16)-2)<1e-10,
          "Distinguish the vertical and top edge midsides");

    mesh.elements.front() = {32,6,{0,1,2,3,4,5,6,7,8,9}};
    b.samples[32].clear();
    for (int i = 1; i <= 4; ++i) b.samples[32][i] = {i == 2 ? .585410196624968 : .138196601125011};
    const auto tet = recoverField(mesh,b,0);
    check(std::abs(at(tet,0,1)-1)<1e-10 && std::abs(at(tet,0,4)-.5)<1e-10,"Tetrahedron midside");
    mesh.elements.front() = {32,2,{0,1,2,3,4,5}};
    b.samples[32] = {{1,{-1/std::sqrt(3.)}},{2,{1/std::sqrt(3.)}}};
    const auto prism = recoverField(mesh,b,0);
    check(std::abs(at(prism,0,0)+1)<1e-10 && std::abs(at(prism,0,5)-1)<1e-10,"Wedge extrapolation");
}

void testShellRecovery()
{
    Mesh mesh;
    mesh.nodes.resize(6);
    mesh.elements = {{1,9,{0,1,4,3},1},{2,9,{1,2,5,4},1}};
    IntegrationBlock b;
    b.dataset = {"STRESS",{"SXX","SYY","SZZ","SXY","SXZ","SYZ"}};
    for (int e : {1,2})
        for (int i = 1; i <= 8; ++i)
            b.samples[e][i] = {(i <= 4 ? -1. : 1.) * 10*e,0,0,0,0,0};
    AverageOptions o;
    o.threshold = 100;
    auto checkValue = [&](ShellPoint point, double expected) {
        o.section = point;
        auto r = recoverField(mesh,b,0,o);
        check(r.averaged == 2 && std::abs(at(r,0,1)-expected)<1.e-10 &&
              std::abs(at(r,1,0)-expected)<1.e-10,"Average only the selected shell section");
    };
    checkValue(ShellPoint::Lower,-15);
    checkValue(ShellPoint::Upper,15);
    checkValue(ShellPoint::Middle,0);
    checkValue(ShellPoint::Bottom,-15*std::sqrt(3.));
    checkValue(ShellPoint::Top,15*std::sqrt(3.));
    o.section = ShellPoint::Upper;
    o.threshold = 75;
    check(recoverField(mesh,b,0,o).split == 2,"Threshold uses selected station range");
    o.threshold = 100;
    b.samples[1][1][0] = std::numeric_limits<double>::quiet_NaN();
    checkValue(ShellPoint::Upper,15);
    o.method = Recovery::ElementMean;
    check(at(recoverField(mesh,b,0,o),0,1)==10,"Element mean within a single station only");
    o.method = Recovery::Extrapolated;
    check(std::abs(at(recoverField(mesh,b,0,o),1,0)-20)<1e-10,"Unaveraged upper station");

    mesh.elements.resize(1);
    mesh.nodes.resize(8);
    mesh.elements[0] = {1,10,{0,1,2,3,4,5,6,7}};
    b.samples.clear();
    for (int k = 0; k < 27; ++k) {
        const double x = (k%3-1)*std::sqrt(.6), z = (k/9-1)*std::sqrt(.6);
        b.samples[1][k+1] = {1+x*x+3*z+2*z*z,0,0,0,0,0};
    }
    o.section = ShellPoint::Top;
    const auto top = recoverField(mesh,b,0,o);
    check(std::abs(at(top,0,0)-7)<1e-10 && std::abs(at(top,0,4)-6)<1e-10,
          "Quadratic S8 interpolation at face and midside");
    o.section = ShellPoint::Middle;
    check(std::abs(at(recoverField(mesh,b,0,o),0,4)-1)<1e-10,"S8 middle station is measured");

    b.samples.clear();
    for (int i = 0; i < 16; ++i) b.samples[1][i+1] = {double(1+i/4),0,0,0,0,0};
    o.ply = 2;
    o.section = ShellPoint::Lower;
    check(shellSections(mesh,b).plies==2 && std::abs(at(recoverField(mesh,b,0,o),0,0)-3)<1e-10,
          "Separate S8R composite ply values");
    mesh.elements[0] = {1,8,{0,1,2,3,4,5}};
    b.samples.clear();
    for (int i = 0; i < 9; ++i) b.samples[1][i+1] = {(i%3 == 0 ? 2./3 : 1./6) + (i/3),0,0,0,0,0};
    o.ply = 1;
    o.section = ShellPoint::Lower;
    const auto tri = recoverField(mesh,b,0,o);
    check(std::abs(at(tri,0,0)-1)<1e-10 && std::abs(at(tri,0,3)-.5)<1e-10,
          "S6 barycentric interpolation");
    mesh.elements[0] = {1,7,{0,1,2}};
    b.samples[1] = {{1,{-4,0,0,0,0,0}},{2,{6,0,0,0,0,0}}};
    check(at(recoverField(mesh,b,0,o),0,2)==-4,"S3 lower station");
    mesh.elements[0] = {1,9,{0,1,2,3}};
    b.samples[1].erase(2);
    check(shellSections(mesh,b).singleStation,"S4R exposes only its measured center");
    bool rejected = false;
    try { recoverField(mesh,b,0,o); } catch (const std::runtime_error&) { rejected = true; }
    check(rejected,"Do not manufacture a lower station for S4R");
}

void testExpandedShell()
{
    Mesh mesh;
    mesh.nodes.resize(8);
    for (int i = 0; i < 8; ++i) mesh.nodes[i].position = {double(i%4),0.,i<4 ? -1. : 1.};
    mesh.elements = {{1,1,{0,1,2,3,4,5,6,7},5}};
    IntegrationBlock b;
    for (int i = 1; i <= 8; ++i) b.samples[1][i] = {double(i)};
    const auto viaDeck = ShellGeometry::read("*Element, type=S4, ELSET=E\n1,10,20,30,40\n",{});
    const auto viaLog = ShellGeometry::read({}, " ELEMENT 1 with label \"S4      \" and with nodes:\n 10 20 30 40\n");
    for (const auto* source : {&viaDeck,&viaLog}) {
        auto surface = source->project(mesh,b,1);
        check(surface && surface->elements[0].type==9 && surface->elements[0].material==5,
              "Project expanded shell topology and material");
        const auto& node = surface->nodes.at(surface->elements[0].points.at(1));
        check(node.id==20 && node.position[2]==0,"Recover original node labels and midsurface position");
    }
    check(!ShellGeometry::read("*ELEMENT,TYPE=C3D8\n1,1,2,3,4,5,6,7,8",{}).project(mesh,b,1),
          "A brick alone is not a shell");
    auto adjacent = mesh;
    adjacent.elements.push_back({2,1,{0,1,2,3,4,5,6,7},5});
    b.dataset = {"STRESS",{"SXX"}};
    const auto pair = ShellGeometry::read("*Element, type=S4\n1,10,20,30,40\n2,20,50,60,30\n",{});
    auto projected = pair.project(adjacent,b,1);
    check(projected && projected->elements[1].type==9 && recoverField(*projected,b,0).partialNodes==2,
          "Unprinted expanded shells share original midsurface nodes with printed shells");
    b.samples[1].erase(8);
    bool rejected = false;
    try { viaDeck.project(mesh,b,1); } catch (const std::runtime_error&) { rejected = true; }
    check(rejected,"Reject truncated shell data when formulation is known");
}

void testCompositeCoverage()
{
    const auto composite = ShellGeometry::read(
        "*NODE\n1,0,0\n2,1,0\n3,1,1\n4,0,1\n5,.5,0\n6,1,.5\n7,.5,1\n8,0,.5\n"
        "*ELEMENT,TYPE=S8R,ELSET=SKIN\n1,1,2,3,4,5,6,7,8\n"
        "*SHELL SECTION,ELSET=SKIN,COMPOSITE\n.05,,A\n.10,,B\n",{});
    Mesh mesh;
    mesh.elements = {{2,4,{}},{3,4,{}}};
    IntegrationBlock b;
    b.dataset = {"STRESS",{"SXX"}};
    for (int ip=1; ip<=16; ++ip) b.samples[1][ip] = {double(ip)};
    const auto surface = composite.project(mesh,b,1);
    check(surface && surface->elements.size()==1 && recoverField(*surface,b,0).uncoveredElements.empty(),
          "Count the original composite once and omit its solver-generated layer cells");
}

void testShellGui()
{
    QTemporaryDir dir;
    const auto shell = dir.filePath("shell.frd");
    {
        std::ofstream out(shell.toStdString());
        out << "    1C\n    2C\n";
        for (int i = 0; i < 4; ++i)
            out << " -1" << std::setw(5) << i+1 << std::setw(12) << (i==1 || i==2) << std::setw(12)
                << (i>1) << std::setw(12) << 0 << '\n';
        out << " -3\n    3C\n -1    1    9    0    5\n -2    1    2    3    4\n -3\n 9999\n";
        std::ofstream dat(dir.filePath("shell.dat").toStdString());
        dat << "stresses (elem, integ.pnt.,sxx) for set E and time 1\n";
        for (int i = 1; i <= 8; ++i) dat << "1 " << i << " " << i << '\n';
    }
    MainWindow shellWindow;
    shellWindow.openFile(shell);
    auto* show = shellWindow.findChild<QAction*>("integrationAveraging");
    QElapsedTimer timer;
    timer.start();
    while (!show->isEnabled() && timer.elapsed()<3000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    check(show->isEnabled(),"Shell averaging available");
    show->trigger();
    auto* popup = shellWindow.findChild<QDialog*>("averagingDialog");
    auto* section = popup->findChild<QComboBox*>("ipShellPoint");
    check(section && section->count()==5 && section->isVisible(),"Section chooser for S4");
    section->setCurrentIndex(1);
    check(section->currentText().contains("Upper"),"Select upper station");
    popup->close();
}

void testShellHistories()
{
    const auto model = ShellGeometry::read(
        "*ELEMENT,TYPE=S8R,ELSET=SKIN\n1,1,2,3,4,5,6,7,8\n"
        "*SHELL SECTION,ELSET=SKIN,COMPOSITE\n.05,,A\n.10,,B\n",{});
    QString text;
    for (int time : {1,2}) {
        text += QString("stresses (elem, integ.pnt.,sxx) for set SKIN and time %1\n").arg(time);
        for (int ip = 16; ip > 0; --ip) {
            if (ip == 11 && time == 2) continue;
            text += QString("1 %1 %2\n").arg(ip).arg(ip*time);
        }
    }
    const auto means = elementMeanSeries(parseCurveData(text,false),&model);
    check(means.size()==5,"Four stations plus the whole-element mean");
    for (const auto& series : means) {
        if (series.name.endsWith("Ply 2 · Lower Gauss point")) {
            check(series.samples[0].value==10.5 && std::isnan(series.samples[1].value),
                  "A missing sample makes a gap on its own ply");
        } else if (series.name.endsWith("Ply 1 · Upper Gauss point")) {
            check(series.samples[1].value==13,"Other stations remain complete");
        }
    }
}

void testHistories()
{
    const QString heading = "strains (elem, integ.pnt.,exx) for set E and time 1\n";
    const auto curves = parseCurveData(heading+"8 2 4\n8 1 2\n"+heading+"8 1 5\n"+
        heading+"8 1 8\n8 2 6\n",false);
    const auto means = elementMeanSeries(curves);
    check(means.size()==1 && means[0].samples.size()==3 && means[0].samples[0].value==3 &&
          std::isnan(means[0].samples[1].value) && means[0].samples[2].value==7,
          "IP mean respects repeated times, point identity and gaps");
}

void testGui()
{
    QTemporaryDir dir;
    const auto path = dir.filePath("solid.frd");
    {
        std::ofstream out(path.toStdString());
        out << "    1C\n    2C\n";
        for (int i=1; i<=5; ++i)
            out << " -1" << std::setw(5) << i << std::setw(12) << (i==2) << std::setw(12) << (i==3)
                << std::setw(12) << ((i==4)-(i==5)) << '\n';
        out << " -3\n    3C\n -1    8    3    0    5\n -2    1    2    3    4\n"
               " -1   17    3    0    5\n -2    1    3    2    5\n -3\n 9999\n";
        std::ofstream dat(dir.filePath("solid.dat").toStdString());
        dat << "stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set E and time 1\n8 1 10 0 0 0 0 0\n"
               "stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set B and time 1\n17 1 30 0 0 0 0 0\n"
               "stresses (elem, integ.pnt.,sxx,syy,szz,sxy,sxz,syz) for set C and time 2\n17 1 40 0 0 0 0 0\n";
    }
    check(FrdDocument::open(path.toStdString()).mesh().elements[0].material == 5,"Material ID from FRD");
    MainWindow window;
    window.openFile(path);
    auto* action = window.findChild<QAction*>("integrationAveraging");
    QElapsedTimer timer;
    timer.start();
    while (action && !action->isEnabled() && timer.elapsed()<3000) {
        QApplication::processEvents();
        QThread::msleep(5);
    }
    check(action && action->isEnabled(),"Mesh-only FRD can use a companion DAT");
    action->trigger();
    auto* dialog = window.findChild<QDialog*>("averagingDialog");
    check(dialog && dialog->findChild<QComboBox*>("ipComponent")->currentText()=="von Mises",
          "Read companion DAT and select a derived invariant");
    auto* coverage = dialog->findChild<QLabel*>("ipCoverage");
    auto* boundary = dialog->findChild<QCheckBox*>("ipAveragePartial");
    auto* grey = dialog->findChild<QCheckBox*>("ipShowMissing");
    check(coverage && coverage->text().contains("1 / 2") && coverage->text().contains("50%") &&
          coverage->text().contains("Partial") && boundary && boundary->isEnabled() &&
          grey && grey->isChecked(),"Warn on partial coverage and offer boundary controls");
    auto* viewport = dynamic_cast<Viewport*>(dialog->findChild<QWidget*>("ipViewport"));
    check(viewport,"Averaging viewport available");
    auto greyCells = [&]() -> vtkIdType {
        auto* actors = viewport->renderWindow()->GetRenderers()->GetFirstRenderer()->GetActors();
        actors->InitTraversal();
        while (auto* actor = actors->GetNextActor()) {
            auto* mapper = vtkPolyDataMapper::SafeDownCast(actor->GetMapper());
            if (!actor->GetVisibility() || actor->GetPickable() || !mapper || mapper->GetScalarVisibility()) continue;
            const auto* color = actor->GetProperty()->GetColor();
            if (color[0]!=color[1] || color[0]!=color[2] || actor->GetProperty()->GetOpacity()>=1) continue;
            mapper->Update();
            return mapper->GetInput()->GetNumberOfCells();
        }
        return 0;
    };
    check(greyCells()==4,"Show the four faces of the uncovered tet as non-pickable grey context");
    grey->click();
    check(greyCells()==0,"Hide missing cells on request");
    grey->click();
    auto* merge = dialog->findChild<QMenu*>("ipMergeMenu");
    check(merge && merge->actions().size()==1,"Only offer compatible sets at this time");
    merge->actions().front()->trigger();
    check(coverage->text().contains("2 / 2") && coverage->text().contains("100%") &&
          !coverage->text().contains("Partial") && !boundary->isEnabled() && greyCells()==0,
          "Merging the two sets removes partial coverage and the grey overlay");
    dialog->findChild<QComboBox*>("ipBlock")->setCurrentIndex(2);
    check(coverage->text().contains("1 / 2") && greyCells()==4,"Changing the base block resets the merge");
    auto* threshold = dialog->findChild<QSpinBox*>("ipThreshold");
    check(threshold->isEnabled() && threshold->value()==75,"Threshold is adjustable");
    dialog->findChild<QComboBox*>("ipMethod")->setCurrentIndex(2);
    check(!threshold->isEnabled(),"Mean ignores nodal threshold");
    check(dialog->findChild<QComboBox*>("ipShellPoint")->count()==0,"Solid has no shell options");
    dialog->close();
}
}

int main(int argc, char** argv)
try {
    QApplication app(argc,argv);
    testAverages();
    testPartialCoverage();
    testSetMerge();
    testRepeatedOutputsAndMissingSamples();
    testExtrapolation();
    testShellRecovery();
    testCompositeCoverage();
    testExpandedShell();
    testShellGui();
    testShellHistories();
    testHistories();
    testGui();
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
