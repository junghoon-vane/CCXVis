// SPDX-License-Identifier: GPL-2.0-only
#include "MainWindow.h"
#include "Harmonics.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QMenu>
#include <QPushButton>
#include <QSlider>
#include <QStatusBar>

#include <algorithm>
#include <cmath>

void MainWindow::setupResultTools(QMenu* plot, QMenu* animate)
{
    plot->addSeparator();
    arrows_ = plot->addAction("Vector Arrows", this, [this]{ showDirections(-1); });
    streamlines_ = plot->addAction("Velocity Streamlines", this, [this]{ showDirections(-1,true); });
    axes_ = plot->addMenu("Principal Directions");
    int axis = 0;
    for (const auto* name : {"Maximum", "Intermediate", "Minimum"}) {
        axes_->addAction(name, this, [this,axis]{ showDirections(axis); });
        ++axis;
    }
    plot->addAction("Clear Overlay", viewport_, &Viewport::clearOverlay);
    harmonic_ = animate->addAction("Harmonic Response…", this, &MainWindow::previewHarmonics);
    harmonic_->setObjectName("harmonicResponse");
}

void MainWindow::updateResultTools(bool available)
{
    const auto& s = displayed_.selection;
    const auto* d = available ? &document_->datasets().at(s.dataset) : nullptr;
    arrows_->setEnabled(d && ccxvis::vectorComponents(*d));
    streamlines_->setEnabled(arrows_->isEnabled() && (d->field == "V3DF" || d->field == "VELO"));
    const auto choices = d ? ccxvis::derivedChoices(*d) : std::vector<ccxvis::DerivedChoice>{};
    axes_->setEnabled(std::any_of(choices.begin(), choices.end(), [](const auto& c) {
        return c.kind == ccxvis::Derived::Maximum;
    }));
    harmonic_->setEnabled(d && ccxvis::harmonicField(*document_,s.frame,s.dataset));
}

void MainWindow::showDirections(int axis, bool streamlines)
try {
    const auto id = displayed_.selection.dataset;
    const auto& d = document_->datasets()[id];
    const auto field = document_->readField(id);
    std::vector<ccxvis::Point> vectors;
    if (axis >= 0) vectors = ccxvis::principalDirections(d,field,axis);
    else {
        const auto xyz = ccxvis::vectorComponents(d).value();
        vectors.resize(document_->mesh().nodes.size());
        for (std::size_t i = 0; i < vectors.size(); ++i)
            for (int k = 0; k < 3; ++k) vectors[i][k] = field.components[xyz[k]][i];
    }
    const auto mode = streamlines ? Viewport::Overlay::Streamlines : axis < 0 ? Viewport::Overlay::Arrows : Viewport::Overlay::Axes;
    const bool visible = viewport_->setOverlay(vectors,mode);
    if (streamlines) {
        statusBar()->showMessage(visible ? "Velocity streamlines · steady field at current frame" :
                                 "No streamlines · requires a volume mesh with complete, nonzero velocity");
        return;
    }
    statusBar()->showMessage(!visible ? "No nonzero, well-defined directions" :
        axis < 0 ? "Vector arrows scaled to the largest magnitude" :
                   "Principal directions · repeated eigenvalues omitted");
} catch (const std::exception& error) {
    statusBar()->showMessage(QString::fromUtf8(error.what()));
}

void MainWindow::previewHarmonics()
try {
    const auto s = displayed_.selection;
    const auto field = ccxvis::harmonicField(*document_,s.frame,s.dataset).value();
    const auto values = ccxvis::readHarmonics(*document_,field);
    const auto& mesh = document_->mesh();
    QDialog dialog(this);
    dialog.setWindowTitle("Harmonic response");
    dialog.setObjectName("harmonicDialog");
    QFormLayout layout(&dialog);
    QComboBox component, mode;
    for (const auto& c : field.channels) {
        component.addItem(QString::fromStdString(c.name));
        if (s.component >= 0 && static_cast<std::size_t>(s.component) ==
            (s.dataset == field.primary ? c.first : c.second)) component.setCurrentIndex(component.count()-1);
    }
    mode.addItems({"Instantaneous", "Amplitude", "Phase (degrees)"});
    QSlider angle(Qt::Horizontal);
    angle.setRange(0,359);
    QCheckBox deform("Animate displacement");
    QDoubleSpinBox factor;
    factor.setRange(0,1e9);
    factor.setDecimals(5);
    factor.setValue(scale_->value());
    bool canDeform = field.channels.size() == 3;
    for (int k = 0; canDeform && k < 3; ++k) {
        canDeform = field.channels[k].name == "D"+std::to_string(k+1) &&
            std::all_of(values[k].begin(),values[k].end(),[](auto p){ return std::isfinite(p.amplitude); });
    }
    QPushButton play("Play cycle");
    play.setCheckable(true);
    play.setAutoDefault(false);
    QDialogButtonBox close(QDialogButtonBox::Close);
    layout.addRow("Component", &component);
    layout.addRow("Display", &mode);
    layout.addRow("Cycle angle", &angle);
    if (canDeform) {
        layout.addRow(&deform);
        layout.addRow("Scale", &factor);
    }
    layout.addRow(&play);
    layout.addRow(&close);
    QTimer timer;
    timer.setInterval(50);
    const auto original = ccxvis::undeformedPositions(mesh);
    bool moved = warped_;
    auto draw = [&] {
        const auto index = component.currentIndex();
        const int type = mode.currentIndex();
        const bool instantaneous = type == 0;
        play.setEnabled(instantaneous);
        angle.setEnabled(instantaneous);
        deform.setEnabled(instantaneous);
        factor.setEnabled(instantaneous && deform.isChecked());
        if (!instantaneous) play.setChecked(false);
        double peak = 0;
        std::vector<double> scalars;
        scalars.reserve(mesh.nodes.size());
        for (const auto& p : values[index]) {
            if (std::isfinite(p.amplitude)) peak = std::max(peak, std::abs(p.amplitude));
            scalars.push_back(instantaneous ? p.at(angle.value()) : type == 1 ? p.amplitude : p.phase);
        }
        std::vector<ccxvis::Point> positions;
        if (instantaneous && deform.isChecked()) {
            std::vector<ccxvis::Point> displacement(mesh.nodes.size());
            for (std::size_t i = 0; i < displacement.size(); ++i)
                for (int k = 0; k < 3; ++k) displacement[i][k] = values[k][i].at(angle.value());
            if (!ccxvis::deformPositions(mesh,displacement,factor.value(),&positions)) positions.clear();
        }
        if (!positions.empty() || moved) viewport_->setPositions(positions.empty() ? original : positions);
        moved = !positions.empty();
        viewport_->setResult(scalars, component.currentText() + " · " + mode.currentText(),
            instantaneous && peak > 0 ? std::optional{std::array{-peak,peak}} : std::nullopt);
        viewport_->setAnimationLabel(instantaneous ? QString("Cycle %1°").arg(angle.value()) : QString());
    };
    connect(&timer,&QTimer::timeout,&dialog,[&]{ angle.setValue((angle.value()+5)%360); });
    connect(&play,&QPushButton::toggled,&dialog,[&](bool active){
        play.setText(active ? "Pause" : "Play cycle");
        if (active) timer.start(); else timer.stop();
    });
    connect(&angle,&QSlider::valueChanged,&dialog,draw);
    connect(&mode,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,draw);
    connect(&component,qOverload<int>(&QComboBox::currentIndexChanged),&dialog,draw);
    connect(&factor,qOverload<double>(&QDoubleSpinBox::valueChanged),&dialog,draw);
    connect(&deform,&QCheckBox::toggled,&dialog,draw);
    connect(&close,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    viewport_->beginAnimation();
    viewport_->markNode(std::nullopt);
    draw();
    dialog.move(mapToGlobal(QPoint(24,140)));
    dialog.exec();
    timer.stop();
    if (moved) viewport_->setPositions(original);
    viewport_->setResult(displayed_.scalars,displayed_.name);
    viewport_->endAnimation();
    updateDeformation();
} catch (const std::exception& error) {
    statusBar()->showMessage(QString::fromUtf8(error.what()));
}
