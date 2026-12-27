// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include "ContourSequence.h"

#include <QStringList>

namespace ccxvis {

QString frameLabel(const Frame& frame, int ordinal);
QStringList frameLabels(const std::vector<Frame>& frames);
QString fieldName(const std::string& name);
QString componentName(const Dataset& dataset, int component);

}
