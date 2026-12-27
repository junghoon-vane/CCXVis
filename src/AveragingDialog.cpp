// SPDX-License-Identifier: GPL-2.0-only
#include "MainWindow.h"
#include "IntegrationPoints.h"
#include "ShellGeometry.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTextStream>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace {
using namespace ccxvis;

class AveragingDialog : public QDialog {
public:
    AveragingDialog(QWidget* parent, std::shared_ptr<const FrdDocument> document,
                    const QString& path, std::optional<double> time, const QByteArray& deck)
        : QDialog(parent), document_(std::move(document)), source_(path)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setObjectName("averagingDialog");
        setWindowTitle("Integration Point Averaging — " + source_.fileName());
        resize(1100,720);
        auto* layout = new QVBoxLayout(this);
        auto* top = new QHBoxLayout;
        auto* open = new QPushButton("Open DAT…");
        file_->setTextFormat(Qt::PlainText);
        top->addWidget(open);
        top->addWidget(file_,1);
        auto* fit = new QPushButton("Fit");
        top->addWidget(fit);
        top->addWidget(save_);
        layout->addLayout(top);

        auto* form = new QFormLayout;
        field_->setObjectName("ipBlock");
        component_->setObjectName("ipComponent");
        method_->setObjectName("ipMethod");
        threshold_->setObjectName("ipThreshold");
        method_->addItems({"Average at nodes","Extrapolate without averaging","Element mean"});
        threshold_->setRange(0,100);
        threshold_->setValue(75);
        threshold_->setSuffix(" %");
        threshold_->setToolTip("Keep discontinuities when the spread at a node exceeds this fraction of the region range");
        auto* choices = new QHBoxLayout;
        choices->addWidget(field_,2);
        merge_->setMenu(sets_);
        sets_->setObjectName("ipMergeMenu");
        merge_->setToolTip("Add element sets from this DAT output with the same field, components and time");
        merge_->setEnabled(false);
        choices->addWidget(merge_);
        choices->addWidget(component_,1);
        form->addRow("DAT block",choices);
        section_->setObjectName("ipShellPoint");
        ply_->setObjectName("ipShellPly");
        auto* sectionLayout = new QHBoxLayout(sectionRow_);
        sectionLayout->setContentsMargins(0,0,0,0);
        sectionLayout->addWidget(new QLabel("Shell section point"));
        sectionLayout->addWidget(section_);
        sectionLayout->addWidget(ply_);
        sectionLayout->addStretch();
        sectionRow_->hide();
        form->addRow(sectionRow_);
        auto* controls = new QHBoxLayout;
        controls->addWidget(method_);
        controls->addWidget(new QLabel("Threshold"));
        controls->addWidget(threshold_);
        controls->addWidget(across_);
        controls->addWidget(after_);
        controls->addStretch();
        form->addRow("Method",controls);
        layout->addLayout(form);
        auto* status = new QHBoxLayout;
        coverage_->setObjectName("ipCoverage");
        coverage_->setTextFormat(Qt::PlainText);
        coverage_->setWordWrap(true);
        grey_->setObjectName("ipShowMissing");
        grey_->setChecked(true);
        grey_->setEnabled(false);
        boundary_->setObjectName("ipAveragePartial");
        boundary_->setToolTip("Clear to keep element contributions separate at nodes shared with unprinted elements");
        boundary_->setChecked(true);
        boundary_->setEnabled(false);
        status->addWidget(coverage_,1);
        status->addWidget(grey_);
        status->addWidget(boundary_);
        layout->addLayout(status);
        view_->setObjectName("ipViewport");
        layout->addWidget(view_,1);
        summary_->setTextFormat(Qt::PlainText);
        summary_->setWordWrap(true);
        layout->addWidget(summary_);
        layout->addWidget(probe_);
        view_->setProbing(true);
        view_->onNodePicked([this](std::optional<std::size_t> point) {
            if (!point || *point >= output_.values.size()) return;
            const auto i = *point;
            const auto contributors = output_.contributors[i];
            const auto origin = contributors > 1 ? QString("%1 elements").arg(contributors)
                                                 : QString("Element %1").arg(output_.sourceElement[i]);
            const auto warning = output_.partial[i] ? QString("Partial coverage · ") : QString{};
            probe_->setText(warning + sectionLabel() + QString("Node %1 · %2 · %3 = %4")
                .arg(output_.mesh.nodes[i].id).arg(origin,component_->currentText())
                .arg(output_.values[i],0,'g',10));
            view_->markNode(i);
        });
        connect(open,&QPushButton::clicked,this,[this] {
            const auto selected = QFileDialog::getOpenFileName(this,"Open integration-point results",
                source_.absolutePath(),"CalculiX DAT (*.dat *.DAT);;All files (*)");
            if (!selected.isEmpty()) load(selected,{});
        });
        connect(fit,&QPushButton::clicked,view_,&Viewport::fit);
        connect(save_,&QPushButton::clicked,this,[this]{ save(); });
        connect(field_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{ selectBlock(); });
        connect(component_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{ updateField(); });
        connect(section_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{ updateField(); });
        connect(ply_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{ updateField(); });
        connect(method_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{ updateField(); });
        connect(threshold_,qOverload<int>(&QSpinBox::valueChanged),this,[this]{ updateField(); });
        connect(grey_,&QCheckBox::toggled,this,[this]{
            if (grey_->isChecked()) view_->setMissingElements(activeMesh(),output_.uncoveredElements);
            else view_->setMissingElements(activeMesh(),{});
            view_->fit();
        });
        for (auto* option : {across_,after_,boundary_})
            connect(option,&QCheckBox::toggled,this,[this]{ updateField(); });

        save_->setEnabled(false);
        const auto stem = source_.absoluteDir().filePath(source_.completeBaseName());
        QFile expansion(stem+".12d");
        const auto log = expansion.open(QIODevice::ReadOnly) ? expansion.readAll() : QByteArray{};
        shells_ = ShellGeometry::read(deck,log);
        for (const auto& suffix : {".dat",".DAT"}) {
            if (QFileInfo(stem+suffix).isFile()) {
                load(stem+suffix,time);
                return;
            }
        }
        file_->setText("Choose the DAT file for this mesh.");
        summary_->setText(help);
    }

private:
    static constexpr auto help = "Request *EL PRINT, ELSET=EALL, GLOBAL=YES with S or E in CalculiX. "
                                 "FRD nodal values alone cannot recover integration-point data.";

    void load(const QString& path, std::optional<double> time)
    {
        const QSignalBlocker blocker(field_);
        sectionRow_->hide();
        field_->clear();
        component_->clear();
        sets_->clear();
        merge_->setEnabled(false);
        merged_.reset();
        blocks_.clear();
        clearResult();
        resetView_ = true;
        file_->setText(QFileInfo(path).fileName());
        file_->setToolTip(path);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            summary_->setText(file.errorString());
            return;
        }
        try {
            const auto bytes = file.readAll();
            if (file.error() != QFileDevice::NoError) {
                summary_->setText(file.errorString());
                return;
            }
            blocks_ = parseIntegrationPoints(QString::fromUtf8(bytes));
        } catch (const std::exception& error) {
            summary_->setText(QString::fromUtf8(error.what()));
            return;
        }
        if (blocks_.empty()) {
            summary_->setText("No integration-point rows found. " + QString(help));
            return;
        }
        int selected = -1;
        for (const auto& b : blocks_) {
            if (time && selected < 0 && std::abs(*time-b.time) <= 1e-7*std::abs(b.time))
                selected = field_->count();
            field_->addItem(QString("%1 · %2 · %3 · time %4").arg(field_->count()+1)
                            .arg(b.label,b.set).arg(b.time,0,'g',10));
        }
        field_->setCurrentIndex(std::max(0,selected));
        selectBlock();
    }

    const IntegrationBlock& activeBlock() const
    {
        return merged_ ? *merged_ : blocks_.at(field_->currentIndex());
    }

    void selectBlock(bool resetSets = true)
    {
        const auto& base = blocks_.at(field_->currentIndex());
        if (resetSets) {
            sets_->clear();
            for (std::size_t i = 0; i < blocks_.size(); ++i) {
                const auto& other = blocks_[i];
                if (!compatibleBlocks(base,other)) continue;
                auto* action = sets_->addAction(QString("%1 · %2 (%3 elements)")
                    .arg(i+1).arg(other.set).arg(other.samples.size()));
                action->setCheckable(true);
                action->setData(static_cast<int>(i));
                connect(action,&QAction::toggled,this,[this]{ selectBlock(false); });
            }
            merge_->setEnabled(!sets_->isEmpty());
        }
        std::vector<const IntegrationBlock*> selected{&base};
        for (auto* action : sets_->actions())
            if (action->isChecked()) selected.push_back(&blocks_.at(action->data().toInt()));
        merge_->setText(selected.size()==1 ? "Merge ELSETs" : QString("Merge ELSETs (%1)").arg(selected.size()));
        merged_.reset();
        const QSignalBlocker blocker(component_);
        const auto previous = component_->currentText();
        component_->clear();
        const auto& dataset = base.dataset;
        for (const auto& choice : derivedChoices(dataset))
            if (choice.kind != Derived::Safety) component_->addItem(choice.label,static_cast<int>(choice.kind));
        for (std::size_t i = 0; i < dataset.components.size(); ++i)
            component_->addItem(QString::fromStdString(dataset.components[i]),static_cast<int>(i));
        if (component_->findText(previous) >= 0) component_->setCurrentText(previous);
        const QSignalBlocker blockSection(section_), blockPly(ply_);
        const auto saved = section_->currentData();
        const int savedPly = ply_->currentIndex();
        section_->clear();
        ply_->clear();
        sectionRow_->hide();
        try {
            if (selected.size() > 1) merged_ = mergeIntegrationBlocks(selected);
            const auto& block = activeBlock();
            projected_ = shells_.project(document_->mesh(),block,1);
            const auto sections = shellSections(activeMesh(),block);
            if (sections.plies) {
                for (int i = 1; i <= sections.plies; ++i) ply_->addItem(QString("Ply %1").arg(i));
                ply_->setCurrentIndex(std::clamp(savedPly,0,sections.plies-1));
                ply_->setVisible(sections.plies > 1);
                const auto add = [&](const QString& name, ShellPoint point) {
                    section_->addItem(name,static_cast<int>(point));
                };
                if (!sections.singleStation) {
                    add("Lower Gauss point",ShellPoint::Lower);
                    add("Upper Gauss point",ShellPoint::Upper);
                }
                add(sections.interpolatedMiddle ? "Midplane (interpolated)" : "Middle Gauss point",ShellPoint::Middle);
                if (!sections.singleStation) {
                    add("Bottom face (extrapolated)",ShellPoint::Bottom);
                    add("Top face (extrapolated)",ShellPoint::Top);
                }
                if (saved.isValid() && section_->findData(saved) >= 0)
                    section_->setCurrentIndex(section_->findData(saved));
                sectionRow_->show();
            }
            projectionError_.clear();
            projectedPly_ = 1;
        } catch (const std::exception& error) {
            projectionError_ = QString::fromUtf8(error.what());
        }
        updateField();
    }

    const Mesh& activeMesh() const
    {
        return projected_ ? *projected_ : document_->mesh();
    }

    QString sectionLabel() const
    {
        if (section_->count() == 0) return {};
        const auto prefix = ply_->count() > 1 ? ply_->currentText() + " · " : QString{};
        return prefix + section_->currentText() + " · ";
    }

    void clearResult()
    {
        output_ = {};
        coverage_->clear();
        grey_->setEnabled(false);
        boundary_->setEnabled(false);
        save_->setEnabled(false);
        view_->setMesh({},false);
        view_->setResult({},{});
        probe_->clear();
    }

    void showCoverage(bool average)
    {
        const auto count = output_.mesh.elements.size();
        const auto total = activeMesh().elements.size();
        const auto missing = output_.uncoveredElements.size();
        const auto percent = 100.0 * count / total;
        auto fraction = QString::number(percent,'f',1);
        if (fraction.endsWith(".0")) fraction.chop(2);
        if (missing && fraction == "100") fraction = ">99.9";
        if (fraction == "0") fraction = "<0.1";
        QString label = QString("%1 / %2 elements (%3%)").arg(count).arg(total).arg(fraction);
        if (missing) {
            label = "Partial coverage · " + label + QString(" · %1 missing · %2 boundary nodes")
                    .arg(missing).arg(output_.partialNodes);
        } else label = "Full coverage · " + label;
        coverage_->setText(label);
        coverage_->setToolTip("Element sets · " + activeBlock().set);
        grey_->setEnabled(missing > 0);
        boundary_->setEnabled(average && output_.partialNodes > 0);
        if (missing && grey_->isChecked()) {
            view_->setMissingElements(activeMesh(),output_.uncoveredElements);
            if (resetView_) view_->fit();
        }
    }

    void updateField()
    {
        const auto method = static_cast<Recovery>(method_->currentIndex());
        const int channel = component_->currentData().toInt();
        const bool average = method == Recovery::NodalAverage;
        across_->setEnabled(average);
        after_->setEnabled(average && channel < 0);
        const bool after = after_->isEnabled() && after_->isChecked();
        threshold_->setEnabled(average && !after);
        if (field_->currentIndex() < 0) return;
        const auto& block = activeBlock();
        try {
            if (!projectionError_.isEmpty()) throw std::runtime_error(projectionError_.toStdString());
            AverageOptions options{method,threshold_->value(),across_->isChecked(),after};
            options.averagePartial = boundary_->isChecked();
            if (section_->count()) {
                options.section = static_cast<ShellPoint>(section_->currentData().toInt());
                options.ply = ply_->currentIndex()+1;
                if (options.ply != projectedPly_) {
                    projected_ = shells_.project(document_->mesh(),block,options.ply);
                    projectedPly_ = options.ply;
                }
            }
            output_ = recoverField(activeMesh(),block,channel,options);
            view_->setMesh(output_.mesh,resetView_);
            showCoverage(average);
            resetView_ = false;
            view_->setResult(output_.values,component_->currentText());
            summary_->setText(sectionLabel() + QString("%1 · %2 shared nodes averaged · %3 kept separate · %4")
                .arg(block.set).arg(output_.averaged).arg(output_.split)
                .arg(after ? "Components averaged before calculation" : method_->currentText()));
            probe_->setText("Click the mesh to probe a node.");
            save_->setEnabled(true);
        } catch (const std::exception& error) {
            clearResult();
            summary_->setText(QString::fromUtf8(error.what()));
        }
    }

    void save()
    {
        const auto path = QFileDialog::getSaveFileName(this,"Export element-node values",
            source_.absoluteDir().filePath(source_.completeBaseName()+"-averaged.csv"),"CSV (*.csv)");
        if (path.isEmpty()) return;
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            summary_->setText(file.errorString());
            return;
        }
        QTextStream out(&file);
        out.setRealNumberPrecision(17);
        out << "Time,Element,Node,Contributors,";
        if (section_->count()) out << "Ply,Section point,";
        out << component_->currentText() << '\n';
        for (const auto& cell : output_.mesh.elements) {
            for (auto point : cell.points) {
                out << blocks_[field_->currentIndex()].time << ',' << cell.id << ','
                    << output_.mesh.nodes[point].id << ',' << output_.contributors[point] << ',';
                if (section_->count()) {
                    if (cell.type >= 7 && cell.type <= 10)
                        out << ply_->currentIndex()+1 << ',' << section_->currentText() << ',';
                    else out << ",,";
                }
                if (std::isfinite(output_.values[point])) out << output_.values[point];
                out << '\n';
            }
        }
        out.flush();
        if (out.status() != QTextStream::Ok || !file.commit()) summary_->setText(file.errorString());
        else summary_->setText("Saved " + path);
    }

    std::shared_ptr<const FrdDocument> document_;
    QFileInfo source_;
    std::vector<IntegrationBlock> blocks_;
    std::optional<IntegrationBlock> merged_;
    QPushButton* merge_ = new QPushButton("Merge ELSETs");
    QMenu* sets_ = new QMenu(merge_);
    QLabel* coverage_ = new QLabel;
    QCheckBox* grey_ = new QCheckBox("Show missing in grey");
    QCheckBox* boundary_ = new QCheckBox("Average at partial nodes");
    RecoveredField output_;
    ShellGeometry shells_;
    std::optional<Mesh> projected_;
    int projectedPly_ = 1;
    QString projectionError_;
    QWidget* sectionRow_ = new QWidget;
    QComboBox* section_ = new QComboBox;
    QComboBox* ply_ = new QComboBox;
    bool resetView_ = true;
    QLabel* file_ = new QLabel;
    QLabel* summary_ = new QLabel;
    QLabel* probe_ = new QLabel;
    QComboBox* field_ = new QComboBox;
    QComboBox* component_ = new QComboBox;
    QComboBox* method_ = new QComboBox;
    QCheckBox* across_ = new QCheckBox("Across materials");
    QCheckBox* after_ = new QCheckBox("Compute invariant after averaging");
    QSpinBox* threshold_ = new QSpinBox;
    QPushButton* save_ = new QPushButton("Export CSV…");
    Viewport* view_ = new Viewport;
};
}

void MainWindow::showAveraging()
{
    std::optional<double> time;
    if (displayed_.selection.frame >= 0)
        time = document_->frames()[displayed_.selection.frame].parameter;
    (new AveragingDialog(this,document_,frdPath_,time,inputDeck_.bytes))->show();
}
