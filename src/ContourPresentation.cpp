// SPDX-License-Identifier: GPL-2.0-only
#include "ContourPresentation.h"

#include <QSet>

namespace ccxvis {

QString frameLabel(const Frame& frame, int ordinal)
{
    QString label;
    if (frame.mode > 0)
        label = QString("Mode %1").arg(frame.mode);
    else if (frame.step > 0 || frame.increment > 0)
        label = QString("Step %1 · Increment %2").arg(frame.step).arg(frame.increment);
    else
        label = QString("Frame %1").arg(ordinal + 1);
    if (frame.diameter >= 0) label += QString(" · ND %1").arg(frame.diameter);
    if (frame.subcase) label += QString(" · Subcase %1").arg(frame.subcase);
    if (frame.mode || frame.analysis == 1 || frame.parameter != 0)
        label += QString("  (%1)").arg(frame.parameter, 0, 'g', 8);
    return label;
}

QStringList frameLabels(const std::vector<Frame>& frames)
{
    QStringList labels;
    QSet<QString> seen;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        auto label = frameLabel(frames[i], static_cast<int>(i));
        if (seen.contains(label)) label += QString(" · Frame %1").arg(i + 1);
        seen.insert(label);
        labels.push_back(label);
    }
    return labels;
}

QString fieldName(const std::string& name)
{
    if (name == "CONTACT") return "Contact";
    if (name == "V3DF") return "Fluid velocity";
    if (name == "VELO") return "Velocity";
    if (name == "DISP") return "Displacement";
    if (name == "STRESS") return "Stress";
    if (name == "NDTEMP") return "Temperature";
    if (name == "TOSTRAIN") return "Total strain";
    return QString::fromStdString(name);
}

QString componentName(const Dataset& dataset, int component)
{
    if (component < 0)
        for (const auto& choice : derivedChoices(dataset))
            if (static_cast<int>(choice.kind) == component) return choice.label;
    return QString::fromStdString(dataset.components.at(component));
}

}
