// SPDX-License-Identifier: GPL-2.0-only
#include "MainWindow.h"
#include "ContourPresentation.h"
#include "CurvePlot.h"
#include "DesktopIcons.h"
#include "Viewport.h"

#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QProcess>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>

namespace {
constexpr int sectionSteps = 1000;
using SectionAxis = Viewport::SectionAxis;
constexpr std::array sectionAxes{SectionAxis::X, SectionAxis::Y, SectionAxis::Z};

double sectionMidpoint(const std::array<double, 2>& bounds)
{
    return 0.5 * bounds[0] + 0.5 * bounds[1];
}

using ccxvis::componentName;
using ccxvis::fieldName;

using ccxvis::desktopIcon;
using ccxvis::Icon;

class ResultsToolbar : public QToolBar {
public:
    explicit ResultsToolbar(QWidget* parent) : QToolBar("Result shortcuts", parent)
    {
        setObjectName("resultsToolbar");
        setMovable(false);
        setIconSize(QSize(24, 24));
        setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    }

protected:
    void resizeEvent(QResizeEvent* event) override
    {
        // Reserve space for the three selectors before showing button captions.
        if (toolButtonStyle() == Qt::ToolButtonTextUnderIcon) expandedWidth_ = sizeHint().width();
        const bool compact = event->size().width() < expandedWidth_;
        setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextUnderIcon);
        setIconSize(compact ? QSize(20, 20) : QSize(24, 24));
        QToolBar::resizeEvent(event);
    }

private:
    int expandedWidth_ = 0;
};

void addToolbarMenu(QToolBar* toolbar, QMenu* menu)
{
    toolbar->addAction(menu->menuAction());
    auto* button = qobject_cast<QToolButton*>(toolbar->widgetForAction(menu->menuAction()));
    button->setPopupMode(QToolButton::InstantPopup);
    button->setMinimumWidth(48);
}

QString chooseFrdFile(QWidget* parent)
{
    QFileDialog dialog(parent);
    dialog.setOption(QFileDialog::DontUseNativeDialog);
    dialog.setStyleSheet("QToolButton { padding: 4px; }");
    dialog.setWindowTitle("Open CalculiX results");
    dialog.setFileMode(QFileDialog::ExistingFile);
    dialog.setNameFilter("FRD results (*.frd *.FRD)");

    // Reuse Qt's navigation buttons and their existing shortcuts and tooltips.
    const auto setIcon = [&dialog](const QString& name, Icon symbol) {
        if (auto* button = dialog.findChild<QToolButton*>(name)) {
            button->setIcon(desktopIcon(symbol));
            button->setIconSize(QSize(24, 24));
            button->setFixedSize(40, 40);
            button->setAccessibleName(button->toolTip());
        }
    };
    setIcon("backButton", Icon::BackFolder);
    setIcon("forwardButton", Icon::ForwardFolder);
    setIcon("toParentButton", Icon::ParentFolder);
    setIcon("newFolderButton", Icon::NewFolder);
    setIcon("listModeButton", Icon::ListView);
    setIcon("detailModeButton", Icon::DetailView);

    if (dialog.exec() != QDialog::Accepted) return {};
    return dialog.selectedFiles().first();
}

void addInstalledLegendFonts(QComboBox& selector)
{
    // VTK's FreeType file loader opens face zero. List directly usable scalable faces.
    QProcess fonts;
    fonts.start("fc-list", {"-f", "%{family[0]}\t%{weight}\t%{slant}\t%{file}\n", ":scalable=true:index=0"});
    if (!fonts.waitForFinished(2000)) {
        if (fonts.state() != QProcess::NotRunning) {
            fonts.kill();
            fonts.waitForFinished();
        }
        return;
    }
    if (fonts.exitStatus() != QProcess::NormalExit || fonts.exitCode() != 0) return;

    QMap<QString, std::pair<int, QString>> families;
    for (const auto& line : QString::fromUtf8(fonts.readAllStandardOutput()).split('\n', Qt::SkipEmptyParts)) {
        const auto fields = line.split('\t');
        if (fields.size() != 4 || fields[0].isEmpty() || !QFileInfo(fields[3]).isAbsolute()) continue;
        // Prefer the upright regular face and OpenType/TrueType over other formats at equal weight.
        const auto suffix = QFileInfo(fields[3]).suffix().toLower();
        const int score = 2 * std::abs(fields[1].toInt() - 80) + 500 * (fields[2].toInt() != 0) +
                          (suffix != "ttf" && suffix != "otf" && suffix != "ttc");
        const auto face = std::make_pair(score, fields[3]);
        const auto current = families.constFind(fields[0]);
        if (current == families.cend() || face < current.value()) families.insert(fields[0], face);
    }
    for (auto font = families.cbegin(); font != families.cend(); ++font)
        selector.addItem(font.key(), font.value().second);
}
}

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    setWindowTitle("CCXVis");
    setWindowIcon(desktopIcon(Icon::Isometric));
    resize(1280, 800);
    reader_.setMaxThreadCount(1);

    auto* menus = menuBar();
    const auto addMenu = [menus](const QString& title, const QString& name) {
        auto* menu = menus->addMenu(title);
        menu->setObjectName(name);
        return menu;
    };
    auto* fileMenu = addMenu("&File", "fileMenu");
    auto* resultMenu = addMenu("&Result", "resultMenu");
    auto* plotMenu = addMenu("&Plot", "plotMenu");
    auto* toolsMenu = addMenu("&Tools", "toolsMenu");
    auto* animateMenu = addMenu("A&nimate", "animateMenu");
    auto* optionsMenu = addMenu("&Options", "optionsMenu");

    open_ = fileMenu->addAction(desktopIcon(Icon::Open), "Open FRD…");
    open_->setShortcut(QKeySequence::Open);
    export_ = fileMenu->addAction(desktopIcon(Icon::Export), "Export PNG…");
    export_->setIconText("PNG");
    export_->setToolTip("Export the viewport as a PNG image (Ctrl+Shift+S)");
    export_->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_S));
    addAction(export_);

    auto* commands = new ResultsToolbar(this);
    addToolBar(commands);

    fit_ = commands->addAction(desktopIcon(Icon::Fit), "Fit");
    fit_->setShortcut(QKeySequence(Qt::Key_F));
    fit_->setToolTip("Fit the entire model (F)");
    addAction(fit_);

    auto* viewMenu = new QMenu("&View", commands);
    viewMenu->setObjectName("viewMenu");
    viewMenu->setIcon(desktopIcon(Icon::Isometric));
    view_ = viewMenu->menuAction();
    view_->setToolTip("View manipulation · Camera orientation and projection");
    addToolbarMenu(commands, viewMenu);
    using CameraPreset = Viewport::CameraPreset;
    const auto addView = [this, viewMenu](const QString& name, Icon icon, CameraPreset preset) {
        viewMenu->addAction(desktopIcon(icon), name, this, [this, preset] { viewport_->view(preset); });
    };
    addView("Isometric", Icon::Isometric, CameraPreset::Isometric);
    addView("Front (+Y)", Icon::Front, CameraPreset::Front);
    addView("Back (−Y)", Icon::Back, CameraPreset::Back);
    addView("Right (+X)", Icon::Right, CameraPreset::Right);
    addView("Left (−X)", Icon::Left, CameraPreset::Left);
    addView("Top (+Z)", Icon::Top, CameraPreset::Top);
    addView("Bottom (−Z)", Icon::Bottom, CameraPreset::Bottom);
    viewMenu->addSeparator();
    auto* orthogonal = viewMenu->addAction("Orthogonal");
    orthogonal->setCheckable(true);
    orthogonal->setChecked(true);

    result_ = resultMenu->menuAction();
    stepFrame_ = resultMenu->addAction(desktopIcon(Icon::Frames), "Step/Frame…");
    fields_ = resultMenu->addMenu(desktopIcon(Icon::Legend), "Field Output");
    fields_->setObjectName("fieldsMenu");
    fieldChoices_ = new QActionGroup(fields_);
    averaging_ = resultMenu->addAction("Integration Point Averaging…", this, &MainWindow::showAveraging);
    averaging_->setObjectName("integrationAveraging");

    plot_ = plotMenu->menuAction();
    plotMenu->setToolTipsVisible(true);
    auto* visualizationGroup = new QActionGroup(plotMenu);
    auto* styleMenu = new QMenu("Style", commands);
    styleMenu->setObjectName("displayStyleMenu");
    styleMenu->setIcon(desktopIcon(Icon::Mesh));
    style_ = styleMenu->menuAction();
    style_->setToolTip("Display style · Surface, wireframe and mesh overlays");
    addToolbarMenu(commands, styleMenu);
    using Mode = Viewport::Visualization;
    const auto addVisualization = [&](const QString& name, Icon icon, Mode mode) {
        auto* action = plotMenu->addAction(desktopIcon(icon), name, this, [this, mode] {
            viewport_->setVisualization(mode);
        });
        styleMenu->addAction(action);
        action->setCheckable(true);
        visualizationGroup->addAction(action);
        action->setChecked(mode == Mode::Surface);
    };
    addVisualization("Surface", Icon::Surface, Mode::Surface);
    addVisualization("Edge", Icon::Edge, Mode::Edge);
    addVisualization("Mesh", Icon::Mesh, Mode::Mesh);
    addVisualization("Featured Edge", Icon::FeaturedEdge, Mode::FeaturedEdge);
    addVisualization("Featured Edge with Mesh", Icon::FeaturedMesh, Mode::FeaturedEdgeWithMesh);
    plotMenu->addSeparator();
    deform_ = plotMenu->addAction(desktopIcon(Icon::Deform), "Show deformation");
    deform_->setIconText("Deform");
    deform_->setObjectName("deformation");
    deform_->setCheckable(true);

    commands->addSeparator();
    const auto addSelector = [commands](const QString& title, const QString& name,
                                        const QString& accessibleName, int minimumWidth, int maximumWidth) {
        auto* group = new QWidget(commands);
        auto* layout = new QVBoxLayout(group);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(3);
        auto* label = new QLabel(title, group);
        auto* selector = new QComboBox(group);
        selector->setObjectName(name);
        selector->setAccessibleName(accessibleName);
        selector->setMaxVisibleItems(18);
        selector->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        selector->setMinimumWidth(minimumWidth);
        selector->setMaximumWidth(maximumWidth);
        label->setBuddy(selector);
        layout->addWidget(label);
        layout->addWidget(selector);
        commands->addWidget(group);
        return selector;
    };
    step_ = addSelector("Fra&me", "frames", "Result frame", 248, 340);
    field_ = addSelector("Fiel&d", "resultField", "Result field", 154, 220);
    component_ = addSelector("&Component", "resultComponent", "Result component", 142, 200);

    auto* space = new QWidget(commands);
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    commands->addWidget(space);
    commands->addSeparator();

    options_ = optionsMenu->menuAction();
    optionsMenu->setToolTipsVisible(true);

    auto* scaleRow = new QWidget;
    auto* scaleLayout = new QHBoxLayout(scaleRow);
    scaleLayout->setContentsMargins(12, 4, 12, 4);
    auto* scaleLabel = new QLabel("Deformation &scale", scaleRow);
    scale_ = new QDoubleSpinBox(scaleRow);
    scale_->setObjectName("deformationScale");
    scale_->setAccessibleName("Deformation scale");
    scale_->setRange(0.000001, 1000000.);
    scale_->setDecimals(6);
    scale_->setValue(1.);
    scale_->setKeyboardTracking(false);
    scaleLabel->setBuddy(scale_);
    scaleLayout->addWidget(scaleLabel);
    scaleLayout->addWidget(scale_, 1);
    auto* scaleOption = new QWidgetAction(optionsMenu);
    scaleOption->setDefaultWidget(scaleRow);
    optionsMenu->addAction(scaleOption);
    scaleOption_ = scaleOption;
    auto* strength = optionsMenu->addAction("Yield Strength…");
    strength->setToolTip("Set the uniform strength used for the von Mises factor of safety");
    connect(optionsMenu, &QMenu::aboutToShow, this, [this, strength] {
        strength->setEnabled(document_ && !opening_ && !reading_);
    });
    connect(strength, &QAction::triggered, this, [this] {
        bool ok = false;
        const auto input = QInputDialog::getText(this, "Factor of safety",
            "Uniform yield strength in model stress units (blank to disable)", QLineEdit::Normal,
            yieldStrength_ ? QString::number(yieldStrength_, 'g', 15) : QString(), &ok).trimmed();
        if (!ok) return;
        const double value = input.toDouble(&ok);
        if (!input.isEmpty() && (!ok || !std::isfinite(value) || value <= 0)) {
            QMessageBox::warning(this, "Yield strength", "Enter a positive finite number.");
            return;
        }
        yieldStrength_ = value;
        if (document_) rebuildFields(step_->currentIndex(), true);
    });

    optionsMenu->addSeparator();
    auto* palettes = optionsMenu->addMenu(desktopIcon(Icon::Palette), "Colormap");
    palettes->setObjectName("colormapMenu");
    auto* paletteGroup = new QActionGroup(palettes);
    using ColorMap = Viewport::ColorMap;
    const auto addPalette = [&](const QString& name, ColorMap map) {
        auto* action = palettes->addAction(name, this, [this, map] { viewport_->setColorMap(map); });
        action->setCheckable(true);
        paletteGroup->addAction(action);
        action->setChecked(map == ColorMap::Rainbow);
    };
    addPalette("Viridis", ColorMap::Viridis);
    addPalette("Inferno", ColorMap::Inferno);
    addPalette("Rainbow", ColorMap::Rainbow);
    addPalette("Cool-to-Warm", ColorMap::CoolToWarm);
    addPalette("Jet", ColorMap::Jet);
    addPalette("Plasma", ColorMap::Plasma);

    auto* backgrounds = optionsMenu->addMenu("Background Color");
    backgrounds->setObjectName("backgroundColorMenu");
    auto* backgroundChoices = new QActionGroup(backgrounds);
    for (const auto& [name, shade] : std::array<std::pair<const char*, int>, 10>{{
            {"White", 255}, {"White Smoke", 245}, {"Gainsboro", 220}, {"Light Gray", 190},
            {"Silver", 160}, {"Gray", 128}, {"Dark Gray", 96}, {"Dim Gray", 64},
            {"Charcoal", 32}, {"Black", 0}}}) {
        auto* preset = backgrounds->addAction(name, this, [this, shade] { viewport_->setBackgroundShade(shade); });
        QPixmap swatch(18, 14);
        swatch.fill(QColor(112, 112, 112));
        {
            QPainter painter(&swatch);
            painter.fillRect(1, 1, 16, 12, QColor(shade, shade, shade));
        }
        preset->setIcon(QIcon(swatch));
        preset->setCheckable(true);
        backgroundChoices->addAction(preset);
        preset->setChecked(shade == Viewport::defaultBackgroundShade);
    }

    auto* legendMenu = optionsMenu->addMenu(desktopIcon(Icon::Legend), "Legend");
    legendMenu->setObjectName("legendMenu");
    auto* legendSettings = new QWidget;
    auto* legendLayout = new QFormLayout(legendSettings);
    legendLayout->setContentsMargins(12, 6, 12, 6);
    auto* legendScale = new QComboBox(legendSettings);
    legendScale->setObjectName("legendScale");
    legendScale->setAccessibleName("Legend scale");
    legendScale->addItem("Continuous", false);
    legendScale->addItem("Discrete", true);
    auto* colorSteps = new QSpinBox(legendSettings);
    colorSteps->setObjectName("colorSteps");
    colorSteps->setAccessibleName("Number of color steps");
    colorSteps->setToolTip("Divide the contour range into this many equal-width bands");
    colorSteps->setRange(Viewport::minimumColorSteps, Viewport::maximumColorSteps);
    colorSteps->setValue(11);
    colorSteps->setKeyboardTracking(false);
    colorSteps->setEnabled(false);
    auto* legendFont = new QComboBox(legendSettings);
    legendFont->setObjectName("legendFontFamily");
    legendFont->setAccessibleName("Legend font");
    legendFont->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    legendFont->setMinimumContentsLength(19);
    legendFont->addItem("Built-in Sans");
    addInstalledLegendFonts(*legendFont);
    auto* legendSize = new QSpinBox(legendSettings);
    legendSize->setObjectName("legendFontSize");
    legendSize->setAccessibleName("Legend font size");
    legendSize->setSuffix(" pt");
    legendSize->setRange(Viewport::minimumLegendFontSize, Viewport::maximumLegendFontSize);
    legendSize->setValue(Viewport::defaultLegendFontSize);
    legendSize->setKeyboardTracking(false);
    legendLayout->addRow("Scale", legendScale);
    legendLayout->addRow("Steps", colorSteps);
    legendLayout->addRow("Font", legendFont);
    legendLayout->addRow("Size", legendSize);
    auto* legendOption = new QWidgetAction(legendMenu);
    legendOption->setDefaultWidget(legendSettings);
    legendMenu->addAction(legendOption);
    const auto updateLegendScale = [this, legendScale, colorSteps] {
        const bool discrete = legendScale->currentData().toBool();
        colorSteps->setEnabled(discrete);
        viewport_->setColorSteps(discrete ? std::optional{colorSteps->value()} : std::nullopt);
    };
    connect(legendScale, qOverload<int>(&QComboBox::currentIndexChanged), this, updateLegendScale);
    connect(colorSteps, qOverload<int>(&QSpinBox::valueChanged), this, updateLegendScale);
    connect(legendFont, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, legendFont] {
        viewport_->setLegendFontFile(legendFont->currentData().toString());
    });
    connect(legendSize, qOverload<int>(&QSpinBox::valueChanged), this, [this](int points) {
        viewport_->setLegendFontSize(points);
    });

    probeAction_ = toolsMenu->addAction(desktopIcon(Icon::Probe), "Probe");
    probeAction_->setToolTip("Probe a node's coordinates and result value");
    probeAction_->setCheckable(true);
    sectionAction_ = toolsMenu->addAction(desktopIcon(Icon::Section), "Section View");
    sectionAction_->setObjectName("sectionView");
    sectionAction_->setIconText("Section");
    sectionAction_->setToolTip("Cut the model with a section plane");
    sectionAction_->setCheckable(true);
    toolsMenu->addSeparator();
    auto* xyPlot = toolsMenu->addAction(desktopIcon(Icon::Chart), "XY Plot…");
    xyPlot->setObjectName("xyPlot");
    connect(xyPlot, &QAction::triggered, this, [this] {
        const auto files = QFileDialog::getOpenFileNames(this, "Open XY Plot", {},
            "Plot data (*.csv *.CSV *.dat *.DAT *.sta *.STA *.cvg *.CVG *.txt *.TXT);;All files (*)");
        for (const auto& file : files) openCurvePlot(this, file);
    });
    modifyDeck_ = toolsMenu->addAction(desktopIcon(Icon::Edit), "&Modify input deck…");
    modifyDeck_->setObjectName("modifyInputDeck");
    animate_ = animateMenu->addAction(desktopIcon(Icon::Animate), "Contour Animation…",
                                       this, &MainWindow::showAnimation);
    animate_->setObjectName("contourAnimation");
    animate_->setIconText("Animate");
    animate_->setToolTip("Preview contour animation or export an MP4");

    commands->addAction(deform_);
    commands->addAction(sectionAction_);
    commands->addAction(probeAction_);
    commands->addSeparator();
    commands->addAction(animate_);
    commands->addAction(export_);

    viewport_ = new Viewport(this);
    viewport_->setObjectName("viewport");
    viewport_->setAccessibleName("Simulation results viewport");
    setCentralWidget(viewport_);
    setupResultTools(plotMenu, animateMenu);

    auto* welcome = new QWidget(viewport_);
    welcome->setObjectName("openResultsPrompt");
    auto* welcomeLayout = new QVBoxLayout(welcome);
    welcomeLayout->setSpacing(20);
    auto* mesh = new QLabel(welcome);
    mesh->setPixmap(ccxvis::meshIllustration());
    welcomeLayout->addWidget(mesh, 0, Qt::AlignCenter);
    auto* start = new QToolButton(welcome);
    start->setObjectName("openResultsButton");
    start->setDefaultAction(open_);
    start->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    start->setIconSize(QSize(22, 22));
    start->setCursor(Qt::PointingHandCursor);
    start->setToolTip("Open CalculiX results (Ctrl+O)");
    welcomeLayout->addWidget(start, 0, Qt::AlignCenter);
    auto* viewportLayout = new QVBoxLayout(viewport_);
    viewportLayout->addWidget(welcome, 0, Qt::AlignCenter);

    sectionBar_ = new QToolBar("Section View", this);
    sectionBar_->setObjectName("sectionControls");
    sectionBar_->setMovable(false);
    sectionBar_->toggleViewAction()->setVisible(false);
    addToolBar(Qt::BottomToolBarArea, sectionBar_);
    sectionBar_->hide();

    auto* axisLabel = new QLabel("&Axis", sectionBar_);
    sectionAxis_ = new QComboBox(sectionBar_);
    sectionAxis_->setObjectName("sectionAxis");
    sectionAxis_->addItems({"X", "Y", "Z"});
    axisLabel->setBuddy(sectionAxis_);
    sectionBar_->addWidget(axisLabel);
    sectionBar_->addWidget(sectionAxis_);

    auto* positionLabel = new QLabel("Pos&ition", sectionBar_);
    sectionPosition_ = new QSlider(Qt::Horizontal, sectionBar_);
    sectionPosition_->setObjectName("sectionPosition");
    sectionPosition_->setAccessibleName("Section position slider");
    sectionPosition_->setRange(0, sectionSteps);
    sectionPosition_->setPageStep(sectionSteps / 10);
    sectionPosition_->setMinimumWidth(100);
    sectionPosition_->setMaximumWidth(220);
    sectionCoordinate_ = new QLineEdit(sectionBar_);
    sectionCoordinate_->setObjectName("sectionCoordinate");
    sectionCoordinate_->setAccessibleName("Section coordinate in model units");
    sectionCoordinate_->setToolTip("Plane coordinate in model units");
    sectionCoordinate_->setMaximumWidth(175);
    positionLabel->setBuddy(sectionCoordinate_);
    sectionBar_->addWidget(positionLabel);
    sectionBar_->addWidget(sectionPosition_);
    sectionBar_->addWidget(sectionCoordinate_);

    sectionFlip_ = new QToolButton(sectionBar_);
    sectionFlip_->setObjectName("sectionFlip");
    sectionFlip_->setText("Flip Side");
    sectionFlip_->setToolTip("Keep the opposite side of the plane");
    sectionFlip_->setCheckable(true);
    sectionBar_->addWidget(sectionFlip_);
    sectionNotice_ = new QLabel(sectionBar_);
    sectionBar_->addWidget(sectionNotice_);

    probe_ = new QLabel(statusBar());
    probe_->setObjectName("probeValue");
    probe_->setTextFormat(Qt::PlainText);
    probe_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusBar()->addPermanentWidget(probe_);

    connect(open_, &QAction::triggered, this, [this] {
        const auto file = chooseFrdFile(this);
        if (!file.isEmpty()) openFile(file);
    });
    connect(modifyDeck_, &QAction::triggered, this, [this] {
        ccxvis::InputDeckEditor editor(inputDeck_, this);
        editor.exec();
    });
    connect(fit_, &QAction::triggered, viewport_, &Viewport::fit);
    connect(orthogonal, &QAction::toggled, viewport_, &Viewport::setOrthogonal);
    connect(export_, &QAction::triggered, this, &MainWindow::exportPng);
    connect(stepFrame_, &QAction::triggered, this, [this] {
        QStringList frames;
        for (int i = 0; i < step_->count(); ++i) frames << step_->itemText(i);
        bool accepted = false;
        const auto frame = QInputDialog::getItem(this, "Step/Frame", "&Frame", frames,
                                                 step_->currentIndex(), false, &accepted);
        if (!accepted || !step_->isEnabled()) return;
        const int index = step_->findText(frame);
        if (index >= 0) step_->setCurrentIndex(index);
    });
    connect(probeAction_, &QAction::toggled, this, [this](bool active) {
        viewport_->setProbing(active);
        if (!active) picked_.reset();
        updateProbe();
    });
    viewport_->onNodePicked([this](std::optional<std::size_t> point) {
        picked_ = point;
        updateProbe();
    });
    connect(step_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, [this](int frame) { rebuildFields(frame, true); });
    connect(field_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (auto* group = field_->currentData().value<QMenu*>()) group->actions().front()->trigger();
    });
    connect(component_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
        if (auto* item = component_->currentData().value<QAction*>()) item->trigger();
    });
    connect(deform_, &QAction::toggled, this, &MainWindow::updateDeformation);
    connect(scale_, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::updateDeformation);

    sectionTimer_.setInterval(16);
    sectionTimer_.setSingleShot(true);
    connect(&sectionTimer_, &QTimer::timeout, this, [this] { applySection(true); });
    connect(sectionAction_, &QAction::toggled, this, &MainWindow::setSectionEnabled);
    connect(sectionAxis_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int index) {
        section_->axis = sectionAxes.at(index);
        section_->coordinate = sectionMidpoint(viewport_->sectionBounds(section_->axis));
        applySection(true);
    });
    connect(sectionPosition_, &QSlider::valueChanged, this, [this](int value) {
        const auto bounds = viewport_->sectionBounds(section_->axis);
        const double fraction = static_cast<double>(value) / sectionSteps;
        section_->coordinate = (1. - fraction) * bounds[0] + fraction * bounds[1];
        sectionCoordinate_->setText(QString::number(section_->coordinate, 'g', 16));
        if (!sectionTimer_.isActive()) sectionTimer_.start();
    });
    connect(sectionCoordinate_, &QLineEdit::editingFinished, this, [this] {
        bool valid = false;
        const double coordinate = QLocale::c().toDouble(sectionCoordinate_->text(), &valid);
        if (valid && std::isfinite(coordinate)) section_->coordinate = coordinate;
        applySection(valid && std::isfinite(coordinate));
    });
    connect(sectionFlip_, &QToolButton::toggled, this, [this](bool flipped) {
        section_->keepPositive = !flipped;
        applySection(true);
    });

    connect(&importer_, &QFutureWatcher<Import>::finished, this, [this, welcome] {
        opening_ = false;
        auto import = importer_.result();
        if (!import.document) {
            rebuildFields(displayed_.selection.frame, true, false);
            statusBar()->showMessage(import.error);
            QMessageBox::warning(this, "Could not open FRD", import.error);
            updateControls();
            return;
        }
        sectionAction_->setChecked(false);
        welcome->hide();
        section_.reset();
        document_ = std::move(import.document);
        frdPath_ = import.filename;
        yieldStrength_ = 0;
        inputDeck_ = std::move(import.inputDeck);
        setWindowTitle(QFileInfo(import.filename).fileName() + " — CCXVis");
        viewport_->setMesh(document_->mesh());
        displayed_ = {};
        warped_ = false;
        picked_.reset();
        probeAction_->setChecked(false);
        deform_->setChecked(false);
        {
            const QSignalBlocker blocker(step_);
            step_->clear();
            step_->addItems(ccxvis::frameLabels(document_->frames()));
        }
        rebuildFields(step_->currentIndex(), false, false);
        if (import.initial.selection.frame >= 0) {
            showResult(std::move(import.initial));
        } else {
            statusBar()->showMessage(document_->skippedDatasets() ?
                "Mesh loaded · No supported nodal fields" : "Mesh loaded");
        }
        if (inputDeck_.path.isEmpty() || !inputDeck_.error.isEmpty()) {
            const auto notice = inputDeck_.error.isEmpty() ? QString("No matching input deck") : inputDeck_.error;
            statusBar()->showMessage(statusBar()->currentMessage() + " · " + notice);
        }
        updateProbe();
        updateControls();
    });

    connect(&fieldReader_, &QFutureWatcher<Result>::finished, this, [this] {
        reading_ = false;
        auto result = fieldReader_.result();
        if (opening_) return;
        if (queued_) {
            fetchResult();
            return;
        }
        if (fieldDocument_.lock() != document_) {
            updateControls();
            return;
        }
        if (!result.error.isEmpty()) {
            if (displayed_.selection.frame >= 0) rebuildFields(displayed_.selection.frame, true, false);
            statusBar()->showMessage(result.error);
            updateControls();
            return;
        }
        showResult(std::move(result));
    });

    updateProbe();
    updateControls();
    statusBar()->showMessage("Ready");
}

MainWindow::~MainWindow()
{
    shutdownAnimation();
    reader_.waitForDone();
}

void MainWindow::openFile(const QString& path)
{
    if (opening_ || animationActive_ || path.isEmpty()) return;
    opening_ = true;
    queued_ = false;
    statusBar()->showMessage("Opening " + QFileInfo(path).fileName() + "…");
    updateControls();
    const auto filename = QFileInfo(path).absoluteFilePath();
    importer_.setFuture(QtConcurrent::run(&reader_, [filename] {
        Import result;
        result.filename = filename;
        try {
            auto document = ccxvis::FrdDocument::open(QFile::encodeName(filename).constData());
            if (!document.frames().empty()) {
                const auto id = document.frames().front().datasets.front();
                const auto& dataset = document.datasets()[id];
                const auto choices = ccxvis::derivedChoices(dataset);
                const int component = choices.empty() || dataset.field == "CONTACT" ?
                    0 : static_cast<int>(choices.front().kind);
                result.initial = readResult(document, {0, id, component});
                if (!result.initial.error.isEmpty()) {
                    result.error = result.initial.error;
                    return result;
                }
            }
            result.document = std::make_shared<ccxvis::FrdDocument>(std::move(document));
        } catch (const std::exception& error) {
            result.error = QString::fromLocal8Bit(error.what());
        }
        if (result.document) result.inputDeck = ccxvis::readCompanionInputDeck(filename);
        return result;
    }));
}

void MainWindow::rebuildFields(int frame, bool preserve, bool load)
{
    const QSignalBlocker blockFrame(step_), blockField(field_), blockComponent(component_);
    step_->setCurrentIndex(frame);
    step_->setToolTip(step_->currentText());
    field_->clear();
    component_->clear();
    field_->setToolTip({});
    component_->setToolTip({});
    for (auto* action : fields_->actions()) delete action->menu();
    if (!document_ || frame < 0) return;
    QAction* first = nullptr;
    QAction* firstInPreviousField = nullptr;
    QAction* previous = nullptr;
    const auto& datasets = document_->datasets();
    const auto selection = load && reading_ && fieldDocument_.lock() == document_ ?
        nextSelection_ : displayed_.selection;
    const auto* previousDataset = preserve && selection.frame >= 0 ? &datasets.at(selection.dataset) : nullptr;
    const auto previousComponent = previousDataset ? componentName(*previousDataset, selection.component) : QString{};
    for (const auto id : document_->frames().at(frame).datasets) {
        const auto& dataset = datasets[id];
        const bool sameField = previousDataset && dataset.field == previousDataset->field;
        auto* group = fields_->addMenu(fieldName(dataset.field));
        group->menuAction()->setData(QVariant::fromValue<qulonglong>(id));
        field_->addItem(group->title(), QVariant::fromValue(group));
        const auto add = [&](int index) {
            auto* item = group->addAction(componentName(dataset, index));
            item->setData(index);
            item->setCheckable(true);
            fieldChoices_->addAction(item);
            connect(item, &QAction::triggered, this, [this, item] { selectField(item); });
            if (!first) first = item;
            if (sameField) {
                if (!firstInPreviousField) firstInPreviousField = item;
                if (item->text() == previousComponent) previous = item;
            }
        };
        const auto raw = [&] {
            for (std::size_t i = 0; i < dataset.components.size(); ++i) add(static_cast<int>(i));
        };
        if (dataset.field == "CONTACT") raw();
        for (const auto& choice : ccxvis::derivedChoices(dataset))
            if (choice.kind != ccxvis::Derived::Safety || yieldStrength_ > 0)
                add(static_cast<int>(choice.kind));
        if (dataset.field != "CONTACT") raw();
    }
    auto* preferred = previous ? previous : firstInPreviousField;
    if (auto* item = preferred ? preferred : first) selectField(item, load);
}

void MainWindow::selectField(QAction* choice, bool load)
{
    if (opening_ || animationActive_) return;
    const QSignalBlocker blockField(field_), blockComponent(component_);
    auto* group = static_cast<QMenu*>(choice->parent());
    const auto choices = group->actions();
    field_->setCurrentIndex(field_->findData(QVariant::fromValue(group)));
    if (component_->itemData(0).value<QAction*>() != choices.front()) {
        component_->clear();
        for (auto* item : choices) component_->addItem(item->text(), QVariant::fromValue(item));
    }
    component_->setCurrentIndex(component_->findData(QVariant::fromValue(choice)));
    field_->setToolTip(field_->currentText());
    component_->setToolTip(component_->currentText());
    choice->setChecked(true);
    if (!load) return;
    const auto dataset = static_cast<std::size_t>(group->menuAction()->data().toULongLong());
    nextSelection_ = {step_->currentIndex(), dataset, choice->data().toInt(), yieldStrength_};
    queued_ = true;
    if (!reading_) fetchResult();
}

void MainWindow::fetchResult()
{
    queued_ = false;
    reading_ = true;
    const auto selection = nextSelection_;
    const auto document = document_;
    fieldDocument_ = document;
    const auto& dataset = document->datasets()[selection.dataset];
    auto name = fieldName(dataset.field) + " · " + componentName(dataset, selection.component);
    statusBar()->showMessage("Loading " + name + "…");
    updateControls();
    fieldReader_.setFuture(QtConcurrent::run(&reader_, [document, selection] {
        return readResult(*document, selection);
    }));
}

MainWindow::Result MainWindow::readResult(ccxvis::FrdDocument& document, Selection selection, bool readDisplacements)
{
    Result result;
    result.selection = selection;
    const auto& metadata = document.datasets().at(selection.dataset);
    result.name = fieldName(metadata.field) + " · " + componentName(metadata, selection.component);
    try {
        auto values = ccxvis::readContourValues(document, selection, readDisplacements);
        result.scalars = std::move(values.scalars);
        result.displacements = std::move(values.displacements);
    } catch (const std::exception& error) {
        result.error = QString::fromLocal8Bit(error.what());
    }
    return result;
}

void MainWindow::showResult(Result result)
{
    viewport_->clearOverlay();
    displayed_ = std::move(result);
    viewport_->setResult(displayed_.scalars, displayed_.name);
    updateDeformation();
    QString message = QString("%1 nodes · %2 elements")
        .arg(document_->mesh().nodes.size()).arg(document_->mesh().elements.size());
    if (document_->skippedDatasets())
        message += QString(" · %1 unsupported result blocks").arg(document_->skippedDatasets());
    if (document_->extraElements()) message += " · More elements than declared in FRD header";
    const auto& field = document_->datasets().at(displayed_.selection.dataset);
    if (displayed_.selection.component == static_cast<int>(ccxvis::Derived::Safety))
        message += QString(" · Yield strength %1").arg(displayed_.selection.yieldStrength);
    if (field.offMeshRows) message += QString(" · %1 rows outside mesh ignored").arg(field.offMeshRows);
    if (field.empty) message += " · Empty result block in FRD";
    else if (std::none_of(displayed_.scalars.begin(), displayed_.scalars.end(),
                     [](double value) { return std::isfinite(value); }))
        message += " · No values for this component";
    statusBar()->showMessage(message);
    updateControls();
}

void MainWindow::updateDeformation()
{
    if (!document_) return;
    bool active = deform_->isChecked() && !displayed_.displacements.empty();
    if (active || warped_) {
        viewport_->clearOverlay();
        const auto& mesh = document_->mesh();
        std::vector<ccxvis::Point> positions;
        if (active && !ccxvis::deformPositions(mesh, displayed_.displacements, scale_->value(), &positions)) {
            active = false;
            statusBar()->showMessage("Deformation scale exceeds the coordinate range");
        }
        if (!active) positions = ccxvis::undeformedPositions(mesh);
        viewport_->setPositions(positions);
        applySection(false);
    }
    warped_ = active;
    updateProbe();
    updateControls();
}

void MainWindow::setSectionEnabled(bool enabled)
{
    sectionBar_->setVisible(enabled);
    if (!enabled) {
        sectionTimer_.stop();
        viewport_->setSection(std::nullopt);
    } else {
        if (!section_) {
            auto axis = SectionAxis::X;
            for (const auto candidate : sectionAxes) {
                const auto bounds = viewport_->sectionBounds(candidate);
                if (bounds[0] < bounds[1]) {
                    axis = candidate;
                    break;
                }
            }
            section_ = Viewport::SectionPlane{axis, sectionMidpoint(viewport_->sectionBounds(axis)), true};
        }
        applySection(true);
    }
}

void MainWindow::applySection(bool clearProbe)
{
    sectionTimer_.stop();
    if (!sectionAction_->isChecked() || !section_) return;
    const auto bounds = viewport_->sectionBounds(section_->axis);
    const auto previous = section_->coordinate;
    section_->coordinate = std::clamp(previous, bounds[0], bounds[1]);

    const QSignalBlocker blockAxis(sectionAxis_);
    const QSignalBlocker blockPosition(sectionPosition_);
    const QSignalBlocker blockFlip(sectionFlip_);
    sectionAxis_->setCurrentIndex(static_cast<int>(section_->axis));
    sectionFlip_->setChecked(!section_->keepPositive);
    sectionCoordinate_->setText(QString::number(section_->coordinate, 'g', 16));
    const bool movable = bounds[0] < bounds[1];
    sectionPosition_->setEnabled(movable);
    if (movable) {
        const long double low = bounds[0], high = bounds[1];
        const auto fraction = (section_->coordinate - low) / (high - low);
        sectionPosition_->setValue(static_cast<int>(std::lround(fraction * sectionSteps)));
    }

    if ((clearProbe || previous != section_->coordinate) && picked_) {
        picked_.reset();
        updateProbe();
    }
    viewport_->setSection(section_);
    sectionNotice_->setText(viewport_->sectionIntersectsMesh() ? QString{} : "No intersection");
}

void MainWindow::updateProbe()
{
    viewport_->markNode(picked_);
    probe_->setVisible(probeAction_->isChecked());
    if (!picked_) {
        probe_->setText(probeAction_->isChecked() ? "Click a visible mesh node." : QString{});
        return;
    }
    const auto& node = document_->mesh().nodes.at(*picked_);
    auto label = QString("Node %1 · X %2   Y %3   Z %4").arg(node.id)
        .arg(node.position[0], 0, 'g', 8).arg(node.position[1], 0, 'g', 8)
        .arg(node.position[2], 0, 'g', 8);
    if (!displayed_.scalars.empty()) {
        const auto value = displayed_.scalars.at(*picked_);
        label += " · " + displayed_.name + "  " +
                 (std::isfinite(value) ? QString::number(value, 'g', 8) : "No value");
    }
    probe_->setText(label);
}

void MainWindow::updateControls()
{
    const bool present = static_cast<bool>(document_);
    const bool busy = opening_ || reading_ || animationActive_;
    const bool editable = present && !animationActive_;
    open_->setEnabled(!opening_ && !animationActive_);
    modifyDeck_->setEnabled(editable && !opening_ && !inputDeck_.path.isEmpty() && inputDeck_.error.isEmpty());
    modifyDeck_->setStatusTip(inputDeck_.path.isEmpty() ?
        QString("Open an FRD with a same-named input deck beside it") : inputDeck_.path);
    const bool canChooseFrame = editable && !opening_ && step_->count() > 0;
    const bool canChooseField = editable && !opening_ && field_->count() > 0;
    step_->setEnabled(canChooseFrame);
    stepFrame_->setEnabled(canChooseFrame);
    fields_->menuAction()->setEnabled(canChooseField);
    field_->setEnabled(canChooseField);
    component_->setEnabled(canChooseField && component_->count() > 0);
    averaging_->setEnabled(present && !busy && !document_->mesh().elements.empty());
    result_->setEnabled(canChooseFrame || canChooseField || averaging_->isEnabled());
    view_->setEnabled(editable);
    style_->setEnabled(editable);
    fit_->setEnabled(editable);
    plot_->setEnabled(editable);
    options_->setEnabled(!animationActive_);
    sectionAction_->setEnabled(editable && !opening_);
    sectionBar_->setEnabled(editable);
    export_->setEnabled(present && !busy);
    probeAction_->setEnabled(present && !busy);
    viewport_->setProbing(present && !busy && probeAction_->isChecked());
    deform_->setEnabled(!busy && !displayed_.displacements.empty());
    deform_->setToolTip(displayed_.displacements.empty() ? "This frame needs a complete displacement field."
                                                        : "Show the deformed mesh");
    scaleOption_->setEnabled(deform_->isEnabled() && deform_->isChecked());
    animate_->setEnabled(present && !opening_ && !reading_ && displayed_.selection.frame >= 0);
    updateResultTools(present && !busy && displayed_.selection.frame >= 0);
    refreshAnimation();
}

void MainWindow::exportPng()
{
    if (sectionTimer_.isActive()) applySection(true);
    auto path = QFileDialog::getSaveFileName(this, "Export viewport", "results.png", "PNG images (*.png)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".png", Qt::CaseInsensitive)) path += ".png";
    try {
        viewport_->saveImage(path);
        statusBar()->showMessage("Saved " + QFileInfo(path).fileName(), 5000);
    } catch (const std::exception& error) {
        QMessageBox::warning(this, "Export failed", QString::fromLocal8Bit(error.what()));
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    stopAnimation();
    QMainWindow::closeEvent(event);
}
