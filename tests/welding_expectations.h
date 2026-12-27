// SPDX-License-Identifier: GPL-2.0-only
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <ostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace welding {

using P = std::array<double, 3>;
inline constexpr std::array<P, 20> xyz{{
    {0, 0, 0}, {100, 0, 0}, {100, 10, 0}, {0, 10, 0},
    {0, 0, 10}, {100, 0, 10}, {100, 10, 10}, {0, 10, 10},
    {50, 0, 0}, {100, 5, 0}, {50, 10, 0}, {0, 5, 0},
    {50, 0, 10}, {100, 5, 10}, {50, 10, 10}, {0, 5, 10},
    {0, 0, 5}, {100, 0, 5}, {100, 10, 5}, {0, 10, 5}
}};
inline constexpr std::array<double, 4> dt{100, 200, 100, 0};
inline constexpr double E = 210000., nu = .3, alpha = 1.e-5, L = 100.;
inline constexpr double timeTol = 1.e-6, coordinateTol = 1.e-6;
inline constexpr double tempTol = .02, uTol = 2.e-5, stressTol = .15;
inline constexpr double tempRelTol = 1.e-6, uRelTol = 1.e-4, stressRelTol = 2.e-4;

inline void require(bool ok, const std::string& message)
{
    if (!ok) throw std::runtime_error(message);
}

inline void near(double got, double want, double absTol, double relTol, const std::string& message)
{
    const auto absolute = std::abs(got - want);
    if (!std::isfinite(got) || !std::isfinite(want) || absolute > absTol + relTol * std::abs(want)) {
        std::ostringstream s;
        s << std::setprecision(16) << message << ": actual=" << got << ", expected=" << want
          << ", abs_error=" << absolute << ", atol=" << absTol << ", rtol=" << relTol;
        if (want != 0.) s << ", rel_error=" << absolute / std::abs(want);
        throw std::runtime_error(s.str());
    }
}

class ErrorSummary {
public:
    void compare(const std::string& group, double got, double want, double absTol, double relTol,
                 const std::string& location)
    {
        near(got, want, absTol, relTol, location);
        auto& maxima = groups_[group];
        const double absolute = std::abs(got - want);
        update(maxima.absolute, absolute, location);
        if (want != 0.) update(maxima.relative, absolute / std::abs(want), location);
    }

    void print(std::ostream& out) const
    {
        std::ostringstream report;
        report << std::setprecision(12);
        for (const auto& [group, maxima] : groups_) {
            report << group << ": max_abs=" << maxima.absolute->error << " ("
                   << maxima.absolute->location << "), max_rel=";
            if (maxima.relative)
                report << maxima.relative->error << " (" << maxima.relative->location << ')';
            else
                report << "n/a (all expected values are zero)";
            report << '\n';
        }
        out << report.str();
    }

private:
    struct Sample {
        double error;
        std::string location;
    };

    struct Maxima {
        std::optional<Sample> absolute;
        std::optional<Sample> relative;
    };

    static void update(std::optional<Sample>& maximum, double error, const std::string& location)
    {
        if (!maximum || error > maximum->error) maximum = Sample{error, location};
    }

    std::map<std::string, Maxima> groups_;
};

inline bool mechanical(const std::string& caseName)
{
    return caseName != "conduction";
}

inline int count(const std::string& caseName)
{
    require(caseName == "free" || caseName == "gradient" || caseName == "conduction", "unknown case " + caseName);
    return caseName == "free" ? 8 : 20;
}

inline double temperature(const std::string& caseName, const P& point, double delta)
{
    return 300. + delta * (caseName == "free" ? 1. : point[0] / L);
}

inline P displacement(const std::string& caseName, const P& point, double delta)
{
    if (caseName == "free") return {alpha * delta * point[0], alpha * delta * point[1], alpha * delta * point[2]};
    return {alpha * (1. + nu) / (1. - nu) * delta * point[0] * point[0] / (2. * L), 0., 0.};
}

inline double lateralStress(const std::string& caseName, const P& point, double delta)
{
    return caseName == "free" ? 0. : -E * alpha * delta * point[0] / ((1. - nu) * L);
}

inline std::string label(const std::string& field, int step, int id)
{
    return field + " step=" + std::to_string(step) + " node=" + std::to_string(id);
}

}
