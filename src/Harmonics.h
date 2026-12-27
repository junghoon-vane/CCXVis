// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include "FrdDocument.h"

namespace ccxvis {
struct HarmonicChannel {
    std::string name;
    std::size_t first, second;
};
struct HarmonicField {
    std::size_t primary, companion;
    bool polar;
    std::vector<HarmonicChannel> channels;
};
struct Phasor {
    double amplitude, phase;
    double at(double degrees) const;
};
std::optional<HarmonicField> harmonicField(const FrdDocument& doc, int frame, std::size_t dataset);
std::vector<std::vector<Phasor>> readHarmonics(FrdDocument& doc, const HarmonicField& field);
}
