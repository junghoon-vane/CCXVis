// SPDX-License-Identifier: GPL-2.0-only
#include "CurveData.h"
#include "FrdDocument.h"
#include "welding_expectations.h"

#include <QFile>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <optional>
#include <set>
#include <vector>

using namespace ccxvis;
using namespace welding;

namespace {
constexpr std::array<const char*, 3> datAxes{"vx", "vy", "vz"};
constexpr std::array<const char*, 3> displacementAxes{"U1", "U2", "U3"};

std::string timeText(double time)
{
    return QString::number(time, 'g', 16).toStdString();
}

int named(const CurveData& data, const QString& name)
{
    int found = -1;
    for (std::size_t i = 0; i < data.series.size(); ++i) {
        if (data.series[i].name != name) continue;
        require(found < 0, "duplicate DAT series " + name.toStdString());
        found = static_cast<int>(i);
    }
    require(found >= 0, "missing DAT series " + name.toStdString());
    return found;
}

void validateHistory(const CurveData& data, int seriesIndex)
{
    const auto& series = data.series.at(seriesIndex);
    const auto context = " in " + series.name.toStdString();
    const auto blockCount = data.blockCounts.at(series.group);
    const auto& samples = series.samples;
    std::set<double> times;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& sample = samples[i];
        const auto location = context + " at time=" + timeText(sample.time);
        require(std::isfinite(sample.time) && std::isfinite(sample.value),
                "nonfinite DAT sample" + location);
        require(sample.time >= 0. && sample.time <= dt.size() + timeTol,
                "DAT sample outside the cycle" + location);
        const auto duplicate = times.lower_bound(sample.time - timeTol);
        if (i > 0) {
            require(sample.block != samples[i - 1].block, "duplicate DAT sample" + location);
            require(duplicate == times.end() || std::abs(*duplicate - sample.time) > timeTol,
                    "duplicate DAT timestamp" + location);
            require(sample.time > samples[i - 1].time, "nonchronological DAT timestamp" + location);
        }
        require(sample.block == i,
                "missing DAT sample" + context + " at block=" + std::to_string(i + 1));
        times.insert(sample.time);
    }
    require(samples.size() == blockCount,
            "missing DAT sample" + context + " at block=" + std::to_string(samples.size() + 1));

    const auto history = pairCurve(data, -1, seriesIndex);
    require(history.points.size() == blockCount, "wrong number of DAT Time-axis points" + context);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto& point = history.points[i];
        require(point && point->x() == samples[i].time && point->y() == samples[i].value,
                "incorrect DAT Time-axis point" + context + " at time=" + timeText(samples[i].time));
    }
}

const CurveSample& sampleAt(const CurveSeries& series, double time)
{
    const CurveSample* found = nullptr;
    const auto location = " in " + series.name.toStdString() + " at time=" + timeText(time);
    for (const auto& sample : series.samples) {
        if (std::abs(sample.time - time) > timeTol) continue;
        require(found == nullptr, "duplicate DAT timestamp" + location);
        found = &sample;
    }
    require(found != nullptr, "missing DAT timestamp" + location);
    return *found;
}

void validateTemperatureTimes(const CurveSeries& reference, const CurveSeries& series)
{
    const auto context = " in " + series.name.toStdString();
    require(series.samples.size() == reference.samples.size(), "inconsistent DAT temperature history" + context);
    for (std::size_t i = 0; i < series.samples.size(); ++i) {
        require(series.samples[i].time == reference.samples[i].time,
                "inconsistent DAT temperature timestamp" + context + " at block=" + std::to_string(i + 1));
    }
}

void validatePairing(const CurveData& data, int temperatureIndex, int displacementIndex)
{
    const auto& temperature = data.series.at(temperatureIndex);
    const auto& displacement = data.series.at(displacementIndex);
    const auto context = " in " + displacement.name.toStdString();
    const auto paired = pairCurve(data, temperatureIndex, displacementIndex);
    require(paired.unmatchedTimes == 0 && paired.ambiguousTimes == 0 &&
                paired.points.size() == displacement.samples.size(),
            "DAT temperature/displacement time mismatch" + context);
    for (std::size_t i = 0; i < paired.points.size(); ++i) {
        const auto& sample = displacement.samples[i];
        const auto& point = paired.points[i];
        const auto& tempSample = sampleAt(temperature, sample.time);
        require(point && point->x() == tempSample.value && point->y() == sample.value,
                "incorrect DAT temperature/displacement point" + context + " at time=" + timeText(sample.time));
    }
}

const Frame& frameAt(const FrdDocument& frd, int step)
{
    const Frame* found = nullptr;
    const auto location = " at step=" + std::to_string(step) + " time=" + std::to_string(step);
    for (const auto& frame : frd.frames()) {
        require(std::isfinite(frame.parameter), "nonfinite FRD timestamp in DAT comparison");
        if (std::abs(frame.parameter - step) > timeTol) continue;
        require(found == nullptr, "duplicate FRD timestamp" + location);
        found = &frame;
    }
    require(found != nullptr, "missing FRD timestamp" + location);
    require(found->step == step, "incorrect FRD step" + location);
    return *found;
}

std::size_t fieldAt(const FrdDocument& frd, const Frame& frame, const std::string& name)
{
    std::optional<std::size_t> found;
    const auto location = " " + name + " at time=" + timeText(frame.parameter);
    for (const auto index : frame.datasets) {
        if (frd.datasets().at(index).field != name) continue;
        require(!found, "duplicate FRD field" + location);
        found = index;
    }
    require(found.has_value(), "missing FRD field" + location);
    return *found;
}

struct NodeHistory {
    std::size_t meshIndex;
    int temperature;
    std::array<int, 3> displacement;
};

ErrorSummary validateDat(const std::string& caseName, const QString& input, FrdDocument& frd)
{
    const int nodeCount = count(caseName);
    const bool hasDisplacement = mechanical(caseName);
    const auto data = parseCurveData(input, false);
    require(data.native, "expected native DAT nodal histories");
    const auto& meshNodes = frd.mesh().nodes;
    std::vector<NodeHistory> histories;
    for (int id = 1; id <= nodeCount; ++id) {
        const auto node = std::find_if(meshNodes.begin(), meshNodes.end(), [id](const Node& n) { return n.id == id; });
        require(node != meshNodes.end(), "missing FRD node " + std::to_string(id));
        NodeHistory history{
            static_cast<std::size_t>(node - meshNodes.begin()),
            named(data, QString("Temperature · NALL · Node %1").arg(id)),
            {}
        };
        validateHistory(data, history.temperature);
        if (!histories.empty()) {
            validateTemperatureTimes(data.series.at(histories.front().temperature), data.series.at(history.temperature));
        }
        if (hasDisplacement) {
            for (std::size_t axis = 0; axis < datAxes.size(); ++axis) {
                const int index = named(data, QString("Displacement · NALL · Node %1 · %2").arg(id).arg(datAxes[axis]));
                validateHistory(data, index);
                validatePairing(data, history.temperature, index);
                history.displacement[axis] = index;
            }
        }
        histories.push_back(history);
    }

    ErrorSummary errors;
    for (std::size_t k = 0; k < dt.size(); ++k) {
        const int step = static_cast<int>(k) + 1;
        const auto& frame = frameAt(frd, step);
        const auto tempIndex = fieldAt(frd, frame, "NDTEMP");
        require(frd.datasets().at(tempIndex).components == std::vector<std::string>{"T"},
                "wrong FRD temperature component at time=" + timeText(frame.parameter));
        const auto frdTemperature = frd.readField(tempIndex);
        FieldValues frdDisplacement;
        std::array<std::size_t, 3> components{};
        if (hasDisplacement) {
            const auto index = fieldAt(frd, frame, "DISP");
            const auto mapping = displacementComponents(frd.datasets().at(index));
            require(mapping.has_value(), "missing FRD displacement components at time=" + timeText(frame.parameter));
            components = *mapping;
            frdDisplacement = frd.readField(index);
        }

        for (int id = 1; id <= nodeCount; ++id) {
            const auto& history = histories.at(id - 1);
            const auto& coordinates = xyz.at(id - 1);
            const auto location = label("time=" + std::to_string(step), step, id);
            const double actualTemperature = sampleAt(data.series.at(history.temperature), step).value;
            errors.compare("DAT temperature vs analytical", actualTemperature,
                           temperature(caseName, coordinates, dt[k]),
                           tempTol, tempRelTol, "DAT/analytical T " + location);
            errors.compare("DAT temperature vs FRD", actualTemperature,
                           frdTemperature.components.at(0).at(history.meshIndex),
                           tempTol, tempRelTol, "DAT/FRD T " + location);

            if (hasDisplacement) {
                const auto expected = displacement(caseName, coordinates, dt[k]);
                for (std::size_t axis = 0; axis < displacementAxes.size(); ++axis) {
                    const auto component = std::string(displacementAxes[axis]) + " " + location;
                    const double actualDisplacement = sampleAt(data.series.at(history.displacement[axis]), step).value;
                    errors.compare("DAT displacement vs analytical", actualDisplacement, expected[axis],
                                   uTol, uRelTol, "DAT/analytical " + component);
                    errors.compare("DAT displacement vs FRD", actualDisplacement,
                                   frdDisplacement.components.at(components[axis]).at(history.meshIndex),
                                   uTol, uRelTol, "DAT/FRD " + component);
                }
            }
        }
    }
    return errors;
}

void checkRejection(const QString& input, FrdDocument& frd, const std::string& expected)
{
    try {
        validateDat("free", input, frd);
    } catch (const std::runtime_error& error) {
        const std::string message = error.what();
        require(message.find(expected) != std::string::npos,
                "expected \"" + expected + "\", got \"" + message + "\"");
        std::cout << "Caught " << message << '\n';
        return;
    }
    throw std::runtime_error("accepted mutation expected to produce: " + expected);
}

void checkMutations(QString input, FrdDocument& frd)
{
    validateDat("free", input, frd);
    input.replace("\r\n", "\n");
    const auto lines = input.split('\n');
    const QRegularExpression heading(R"(^\s*temperatures for set NALL\s+and time\s+(\S+)\s*$)");
    const QRegularExpression node(R"(^\s*2\s+)");
    int block = -1;
    int row = -1;
    int end = -1;
    for (int i = 0; i < lines.size(); ++i) {
        const auto match = heading.match(lines.at(i));
        if (match.hasMatch() && match.captured(1).toDouble() == 2.) {
            require(block < 0, "multiple peak temperature blocks in mutation source");
            block = i;
            int j = i + 1;
            while (j < lines.size() && lines.at(j).trimmed().isEmpty()) ++j;
            for (; j < lines.size() && !lines.at(j).trimmed().isEmpty(); ++j) {
                if (node.match(lines.at(j)).hasMatch()) row = j;
            }
            end = j;
        }
    }
    require(block >= 0 && row > block && end > row && end < lines.size(),
            "missing free peak temperature row in mutation source");

    auto missing = lines;
    missing.removeAt(row);
    checkRejection(missing.join('\n'), frd,
                   "missing DAT sample in Temperature · NALL · Node 2 at block=2");

    auto duplicateSample = lines;
    duplicateSample.insert(row, lines.at(row));
    checkRejection(duplicateSample.join('\n'), frd,
                   "duplicate DAT sample in Temperature · NALL · Node 2 at time=2");

    // Copy the full block, including its blank separator, to retain native syntax.
    const auto insertTemperatureBlock = [&](int at, const QString& header) {
        auto copy = lines;
        copy.insert(at, header);
        for (int i = block + 1; i <= end; ++i) {
            copy.insert(at + i - block, lines.at(i));
        }
        return copy.join('\n');
    };
    checkRejection(insertTemperatureBlock(end + 1, lines.at(block)), frd,
                   "duplicate DAT timestamp in Temperature · NALL · Node 1 at time=2");

    // Model a saved mid-step temperature with no corresponding displacement block.
    auto intermediateHeader = lines.at(block);
    const auto printedTime = heading.match(intermediateHeader);
    intermediateHeader.replace(printedTime.capturedStart(1), printedTime.capturedLength(1), "0.1500000E+01");
    checkRejection(insertTemperatureBlock(block, intermediateHeader), frd,
                   "DAT temperature/displacement time mismatch in Displacement · NALL · Node 1 · vx");
}
}

int main(int argc, char** argv) try {
    require(argc == 4, "usage: welding_dat_test CASE FILE.dat FILE.frd | --negative FREE.dat FREE.frd");
    QFile file(QString::fromLocal8Bit(argv[2]));
    require(file.open(QIODevice::ReadOnly), "cannot read DAT");
    const auto input = QString::fromUtf8(file.readAll());
    auto frd = FrdDocument::open(argv[3]);
    if (std::string(argv[1]) == "--negative") checkMutations(input, frd);
    else {
        validateDat(argv[1], input, frd).print(std::cout);
        std::cout << argv[1] << ": DAT history checks passed\n";
    }
    return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
