// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "ContourSequence.h"
#include "Viewport.h"

#include <QSize>

namespace ccxvis {

struct BatchView {
    Viewport::CameraPreset camera = Viewport::CameraPreset::Isometric;
    Viewport::ColorMap colormap = Viewport::ColorMap::Rainbow;
    Viewport::Visualization visualization = Viewport::Visualization::Surface;
    bool orthographic = true;
    std::optional<int> colorSteps;
    int background = Viewport::defaultBackgroundShade;
    QString legendFont;
    int legendSize = Viewport::defaultLegendFontSize;
    std::optional<double> deformationScale;
    std::optional<Viewport::SectionPlane> section;
    QSize size{1280, 800};
    std::optional<std::array<double, 2>> range;
};

struct BatchJob {
    QString input;
    QString output;
    std::string field;
    std::string component;
    bool movie = false;
    int first = 0;  // One-based FRD ordinal, zero denotes the last saved frame.
    int last = 0;
    int fps = 12;
    BatchView view;
    double yieldStrength = 0;
};

struct BatchSequence {
    std::vector<ContourSelection> frames;
    std::array<double, 2> range;
};

std::vector<BatchJob> loadBatchJobs(const QString& manifest);
BatchSequence prepareBatchSequence(FrdDocument& document, const BatchJob& job);
ContourValues readBatchFrame(FrdDocument& document, ContourSelection frame, bool deformed);

}
