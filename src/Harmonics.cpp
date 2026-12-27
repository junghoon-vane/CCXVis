// SPDX-License-Identifier: GPL-2.0-only
#include "Harmonics.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace ccxvis {
namespace {
constexpr double radians = 0.017453292519943295;
}

double Phasor::at(double degrees) const
{
    return amplitude * std::cos((degrees + phase)*radians);
}

std::optional<HarmonicField> harmonicField(const FrdDocument& doc, int frame, std::size_t dataset)
{
    const auto& ids = doc.frames().at(frame).datasets;
    if (std::find(ids.begin(),ids.end(),dataset) == ids.end()) return {};
    const auto& d = doc.datasets().at(dataset);
    HarmonicField field{dataset,dataset,d.field == "PDISP" || d.field == "PSTRESS",{}};
    if (!field.polar) {
        static const std::map<std::string,std::string> pairs{{"DISP","DISPI"},{"STRESS","STRESSI"},
            {"TOSTRAIN","TOSTRAII"},{"EMFE","EMFEI"},{"EMFB","EMFBI"},{"FORC","FORCI"}};
        for (const auto& [real,imag] : pairs) {
            if (d.field != real && d.field != imag) continue;
            for (auto id : ids) {
                if (doc.datasets()[id].field == real) field.primary = id;
                if (doc.datasets()[id].field == imag) field.companion = id;
            }
        }
        if (field.primary == field.companion) return {};
    }
    const auto& a = doc.datasets()[field.primary].components;
    const auto& b = doc.datasets()[field.companion].components;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (field.polar && a[i].compare(0,3,"MAG") != 0) continue;
        const auto key = field.polar ? "PHA"+a[i].substr(3) : a[i];
        const auto it = std::find(b.begin(), b.end(), key);
        if (it != b.end()) field.channels.push_back({field.polar ? (d.field=="PDISP" ? "D" : "S")+a[i].substr(3) : a[i],
                                                    i,static_cast<std::size_t>(it-b.begin())});
    }
    if (field.channels.empty()) return {};
    return field;
}

std::vector<std::vector<Phasor>> readHarmonics(FrdDocument& doc, const HarmonicField& field)
{
    const auto a = doc.readField(field.primary);
    const auto b = field.polar ? FieldValues{} : doc.readField(field.companion);
    std::vector<std::vector<Phasor>> result;
    for (const auto& channel : field.channels) {
        const auto& x = a.components.at(channel.first);
        const auto& y = (field.polar ? a : b).components.at(channel.second);
        auto& values = result.emplace_back();
        values.reserve(x.size());
        for (std::size_t i = 0; i < x.size(); ++i) {
            if (!std::isfinite(x[i]) || !std::isfinite(y[i])) {
                const auto nan = std::numeric_limits<double>::quiet_NaN();
                values.push_back({nan,nan});
            } else if (field.polar) values.push_back({x[i],y[i]});
            else values.push_back({std::hypot(x[i],y[i]), std::atan2(y[i],x[i])/radians});
        }
    }
    return result;
}
}
