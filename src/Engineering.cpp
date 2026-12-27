// SPDX-License-Identifier: GPL-2.0-only
#include "FrdDocument.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>

namespace ccxvis {
namespace {
using View = std::string_view;
constexpr auto missing = std::numeric_limits<double>::quiet_NaN();

template<std::size_t N>
std::optional<std::array<std::size_t, N>> components(
    const Dataset& dataset, const std::array<View, N>& names)
{
    std::array<std::size_t, N> result{};
    for (std::size_t i = 0; i < N; ++i) {
        const auto found = std::find(dataset.components.begin(), dataset.components.end(), names[i]);
        if (found == dataset.components.end()) return std::nullopt;
        result[i] = std::distance(dataset.components.begin(), found);
    }
    return result;
}

using Indices = std::array<std::size_t, 6>;

bool stress(const Dataset& d)
{
    return d.field == "STRESS" || d.field == "STRNEG" || d.field == "STRMID" || d.field == "STRPOS";
}

std::optional<Indices> tensor(const Dataset& d)
{
    if (d.complex) return {};
    std::string prefix;
    if (stress(d)) prefix = "S";
    else if (d.field == "TOSTRAIN") prefix = "E";
    else if (d.field == "MESTRAIN") prefix = "ME";
    else if (d.field == "THSTRAIN") prefix = "TH";
    else return {};
    auto result = components<6>(d, {prefix+"XX", prefix+"YY", prefix+"ZZ", prefix+"XY", prefix+"YZ", prefix+"ZX"});
    if (!result) result = components<6>(d, {prefix+"XX", prefix+"YY", prefix+"ZZ", prefix+"XY", prefix+"YZ", prefix+"XZ"});
    return result;
}

struct Principal {
    double value;
    Point direction;
};

// Jacobi rotations preserve orthogonal eigenvectors even near repeated roots.
std::array<Principal, 3> diagonalize(const std::array<double, 6>& t)
{
    double a[3][3] = {{t[0],t[3],t[5]}, {t[3],t[1],t[4]}, {t[5],t[4],t[2]}};
    std::array<Point,3> v{{{1,0,0},{0,1,0},{0,0,1}}};
    for (int sweep = 0; sweep < 12; ++sweep) {
        for (int p = 0; p < 2; ++p) for (int q = p+1; q < 3; ++q) {
            if (a[p][q] == 0) continue;
            const double half = a[q][q]*0.5 - a[p][p]*0.5;
            const double ratio = half / a[p][q];
            const double tan = std::copysign(1.0, ratio) / (std::abs(ratio) + std::hypot(1.0, ratio));
            const double c = 1 / std::hypot(1.0, tan), s = tan*c;
            a[p][p] -= tan*a[p][q];
            a[q][q] += tan*a[p][q];
            a[p][q] = a[q][p] = 0;
            const int r = 3 - p - q;
            const double x = a[r][p], y = a[r][q];
            a[r][p] = a[p][r] = c*x - s*y;
            a[r][q] = a[q][r] = s*x + c*y;
            for (int k = 0; k < 3; ++k) {
                const auto z = v[p][k];
                v[p][k] = c*z - s*v[q][k];
                v[q][k] = s*z + c*v[q][k];
            }
        }
    }
    std::array<Principal,3> axes{{{a[0][0],v[0]}, {a[1][1],v[1]}, {a[2][2],v[2]}}};
    std::sort(axes.begin(), axes.end(), [](const auto& x, const auto& y) { return x.value > y.value; });
    return axes;
}

template<std::size_t N>
bool sample(const FieldValues& values, const std::array<std::size_t,N>& indices,
            std::size_t i, std::array<double,N>& out)
{
    for (std::size_t j = 0; j < N; ++j) {
        out[j] = values.components.at(indices[j]).at(i);
        if (!std::isfinite(out[j])) return false;
    }
    return true;
}
}

std::optional<std::array<std::size_t,3>> displacementComponents(const Dataset& d)
{
    if (d.complex || d.field != "DISP") return {};
    return components<3>(d, {"D1","D2","D3"});
}

std::optional<std::array<std::size_t,3>> vectorComponents(const Dataset& d)
{
    if (d.complex) return {};
    if (d.field == "FORC" || d.field == "FLUX") return components<3>(d, {"F1","F2","F3"});
    if (d.field == "VELO" || d.field == "V3DF") return components<3>(d, {"V1","V2","V3"});
    if (d.field == "NORM") return components<3>(d, {"NORMX","NORMY","NORMZ"});
    if (d.field == "CURR") return components<3>(d, {"j1","j2","j3"});
    if (d.field == "EMFB") return components<3>(d, {"B1","B2","B3"});
    if (d.field == "EMFE") return components<3>(d, {"E1","E2","E3"});
    return displacementComponents(d);
}

bool canComputeMises(const Dataset& d) { return stress(d) && tensor(d).has_value(); }

std::vector<DerivedChoice> derivedChoices(const Dataset& d)
{
    using K = Derived;
    if (d.field == "CONTACT" && !d.complex) {
        std::vector<DerivedChoice> result;
        if (components<1>(d, {"CPRESS"})) result.push_back({K::Pressure, "positive_pressure", "Positive pressure only"});
        if (components<2>(d, {"CSLIP1","CSLIP2"})) result.push_back({K::Slip, "slip", "Tangential slip magnitude"});
        if (components<2>(d, {"CSHEAR1","CSHEAR2"})) result.push_back({K::Shear, "contact_shear", "Contact shear magnitude"});
        return result;
    }
    if (vectorComponents(d)) return {{K::Magnitude, "magnitude", "Magnitude"}};
    if (!tensor(d)) return {};
    std::vector<DerivedChoice> choices;
    if (stress(d)) choices.push_back({K::Mises, "mises", "von Mises"});
    choices.insert(choices.end(), {{K::Maximum, "principal_max", "Maximum principal"},
                                   {K::Intermediate, "principal_mid", "Intermediate principal"},
                                   {K::Minimum, "principal_min", "Minimum principal"}});
    if (stress(d)) choices.insert(choices.end(), {
        {K::MaxShear, "max_shear", "Maximum shear"}, {K::Tresca, "tresca", "Tresca"},
        {K::Mean, "mean", "Mean stress"}, {K::Triaxiality, "triaxiality", "Triaxiality"},
        {K::Safety, "safety_factor", "Factor of safety"}});
    return choices;
}

std::vector<Point> principalDirections(const Dataset& d, const FieldValues& values, int axis)
{
    const auto j = tensor(d);
    if (!j || axis < 0 || axis > 2) throw std::invalid_argument("Principal direction unavailable");
    std::vector<Point> out(values.components.at(0).size(), Point{missing,missing,missing});
    for (std::size_t i = 0; i < out.size(); ++i) {
        std::array<double,6> t;
        if (!sample(values,*j,i,t)) continue;
        const auto p = diagonalize(t);
        const double tol = 1e-12 * std::max(std::abs(p[0].value), std::abs(p[2].value));
        if ((axis && p[axis-1].value - p[axis].value <= tol) ||
            (axis < 2 && p[axis].value - p[axis+1].value <= tol)) continue;
        out[i] = p[axis].direction;
    }
    return out;
}

std::vector<double> derive(const Dataset& d, const FieldValues& values, Derived kind, double yieldStrength)
{
    using K = Derived;
    const auto choices = derivedChoices(d);
    if (std::none_of(choices.begin(), choices.end(), [kind](auto c){ return c.kind == kind; }))
        throw std::invalid_argument("Derived component unavailable");
    if (kind == K::Safety && (!(yieldStrength > 0) || !std::isfinite(yieldStrength)))
        throw std::invalid_argument("Enter a positive yield strength in model stress units");
    std::vector<double> out(values.components.at(0).size(), missing);
    if (kind == K::Pressure) {
        const auto& pressure = values.components.at((*components<1>(d, {"CPRESS"}))[0]);
        for (std::size_t i = 0; i < out.size(); ++i)
            if (std::isfinite(pressure.at(i)) && pressure[i] > 0) out[i] = pressure[i];
        return out;
    }
    if (kind == K::Slip || kind == K::Shear) {
        const auto j = kind == K::Slip ? *components<2>(d, {"CSLIP1","CSLIP2"}) :
                                         *components<2>(d, {"CSHEAR1","CSHEAR2"});
        std::array<double,2> v;
        for (std::size_t i = 0; i < out.size(); ++i)
            if (sample(values,j,i,v)) out[i] = std::hypot(v[0],v[1]);
        return out;
    }
    if (kind == K::Magnitude) {
        const auto j = *vectorComponents(d);
        Point v;
        for (std::size_t i = 0; i < out.size(); ++i)
            if (sample(values,j,i,v)) out[i] = std::hypot(v[0],v[1],v[2]);
        return out;
    }
    const auto j = *tensor(d);
    for (std::size_t i = 0; i < out.size(); ++i) {
        std::array<double,6> t;
        if (!sample(values,j,i,t)) continue;
        const auto [x,y,z,xy,yz,zx] = t;
        const auto mean = (x+y+z)/3;
        const auto mises = std::hypot(std::hypot(x-y,y-z,z-x)/std::sqrt(2.0),
                                      std::sqrt(3.0)*std::hypot(xy,yz,zx));
        if (kind == K::Mises) out[i] = mises;
        else if (kind == K::Mean) out[i] = mean;
        else if (kind == K::Triaxiality) { if (mises > 0) out[i] = mean/mises; }
        else if (kind == K::Safety) { if (mises > 0) out[i] = yieldStrength/mises; }
        else {
            const auto p = diagonalize(t);
            if (kind == K::Maximum) out[i] = p[0].value;
            if (kind == K::Intermediate) out[i] = p[1].value;
            if (kind == K::Minimum) out[i] = p[2].value;
            if (kind == K::MaxShear) out[i] = (p[0].value-p[2].value)/2;
            if (kind == K::Tresca) out[i] = p[0].value-p[2].value;
        }
    }
    return out;
}
}
