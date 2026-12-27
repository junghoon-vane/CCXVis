// SPDX-License-Identifier: GPL-2.0-only
#include "FrdDocument.h"
#include "welding_expectations.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace ccxvis;
using namespace welding;
namespace fs = std::filesystem;

enum class Rejection {
    MissingTermination,
    MissingTemperature,
    IncompleteValues,
    MissingPeak,
    InvalidFrame,
    DuplicateField,
    NonfiniteValue,
};

class OracleFailure : public std::runtime_error {
public:
    OracleFailure(Rejection reason, const std::string& message)
        : std::runtime_error(message), reason(reason) {}

    Rejection reason;
};

FrdDocument openFrd(const fs::path& path)
{
    try {
        return FrdDocument::open(path);
    } catch (const std::runtime_error& error) {
        if (std::string_view(error.what()) == "FRD: missing end-of-file marker (file may still be written)")
            throw OracleFailure(Rejection::MissingTermination, error.what());
        throw;
    }
}

void checkMesh(const Mesh& mesh, std::size_t nodes, ErrorSummary& errors)
{
    require(mesh.nodes.size() == nodes, "wrong mesh node count");
    require(mesh.elements.size() == 1, "wrong mesh element count");
    const auto& element = mesh.elements.front();
    require(element.id == 1 && element.type == (nodes == 8 ? 1 : 4) && element.points.size() == nodes,
            "wrong brick metadata (element ID, type, or connectivity length)");

    std::set<Id> ids;
    const std::array<std::string, 3> axes{"x", "y", "z"};
    for (const auto& node : mesh.nodes) {
        require(node.id >= 1 && node.id <= static_cast<Id>(nodes),
                "unexpected mesh node ID " + std::to_string(node.id));
        require(ids.insert(node.id).second, "duplicate mesh node ID " + std::to_string(node.id));
        for (std::size_t axis = 0; axis < axes.size(); ++axis)
            errors.compare("FRD mesh coordinate [mm]", node.position[axis], xyz.at(node.id - 1)[axis],
                           coordinateTol, 0., label(axes[axis], 0, static_cast<int>(node.id)));
    }

    // CalculiX FRD puts the quadratic brick's vertical edges before its upper face edges.
    constexpr std::array<Id, 20> connectivity{
        1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 17, 18, 19, 20, 13, 14, 15, 16
    };
    for (std::size_t local = 0; local < nodes; ++local) {
        const auto point = element.points[local];
        require(point < mesh.nodes.size(), "invalid brick mesh index");
        const auto actual = mesh.nodes[point].id;
        require(actual == connectivity[local],
                "wrong FRD brick connectivity at local node " + std::to_string(local + 1)
                + ": actual ID=" + std::to_string(actual)
                + ", expected ID=" + std::to_string(connectivity[local]));
    }
}

std::string frameLabel(const Frame& frame)
{
    std::ostringstream label;
    label << "step=" << frame.step << " increment=" << frame.increment
          << " t=" << std::setprecision(16) << frame.parameter;
    return label.str();
}

void checkFrameGroups(const FrdDocument& doc)
{
    using StepIncrement = std::pair<int, int>;
    struct Group {
        double time;
        std::set<std::string> fields;
    };

    std::map<StepIncrement, Group> groups;
    std::vector<bool> attached(doc.datasets().size());
    for (const auto& frame : doc.frames()) {
        const auto metadata = frameLabel(frame);
        const bool validTimeline = frame.parameter == 0.
            ? frame.step >= 0 && frame.step <= 1 && frame.increment >= 0
            : frame.step >= 1 && frame.step <= static_cast<int>(dt.size()) && frame.increment >= 1
                && frame.parameter > frame.step - 1. && frame.parameter <= frame.step + timeTol;
        if (!validTimeline)
            throw OracleFailure(Rejection::InvalidFrame, "invalid time/step: " + metadata);

        require(frame.mode == 0 && frame.diameter == -1 && frame.subcase == 0 && frame.analysis == 0
                    && frame.analysisName.empty(),
                "unexpected static/thermal frame metadata: " + metadata);
        require(!frame.datasets.empty(), "empty FRD frame: " + metadata);

        const StepIncrement identity{frame.step, frame.increment};
        auto [it, inserted] = groups.emplace(identity, Group{frame.parameter, {}});
        auto& group = it->second;
        if (group.time != frame.parameter)
            throw OracleFailure(Rejection::InvalidFrame, "invalid time/step: inconsistent times for " + metadata);
        for (const auto id : frame.datasets) {
            const auto& name = doc.datasets().at(id).field;
            if (!group.fields.insert(name).second)
                throw OracleFailure(Rejection::DuplicateField, "duplicate field " + name + ": " + metadata);
            require(!attached.at(id), "dataset assigned to multiple FRD frames: " + name);
            attached[id] = true;
        }
        require(inserted, "split FRD frame for " + metadata);
    }
    require(std::all_of(attached.begin(), attached.end(), [](bool found) { return found; }),
            "unassigned FRD dataset");
}

std::size_t field(const FrdDocument& doc, const Frame& frame, const std::string& name)
{
    for (const auto id : frame.datasets) {
        const auto& dataset = doc.datasets().at(id);
        if (dataset.field == name) {
            require(!dataset.complex, "unexpected complex field " + name + ": " + frameLabel(frame));
            return id;
        }
    }

    const auto message = "missing field " + name + ": " + frameLabel(frame);
    if (name == "NDTEMP") throw OracleFailure(Rejection::MissingTemperature, message);
    throw std::runtime_error(message);
}

std::size_t component(const Dataset& dataset, const std::string& name)
{
    const auto index = std::find(dataset.components.begin(), dataset.components.end(), name);
    require(index != dataset.components.end(), "missing component " + name + " in " + dataset.field);
    require(std::count(dataset.components.begin(), dataset.components.end(), name) == 1,
            "duplicate component " + name + " in " + dataset.field);
    return static_cast<std::size_t>(index - dataset.components.begin());
}

bool asciiResultHeader(std::string_view line)
{
    if (line.substr(0, 6) != "  100C" || line.size() < 75) return false;
    const auto format = line.substr(73, 2);
    return format == "  " || format == " 0" || format == " 1";
}

std::size_t asciiNodalRows(const fs::path& path, std::size_t datasetId)
{
    // readField represents both absent rows and explicit nonfinite values as NaN.
    // Count raw nodal records only when a nonfinite value needs a more specific diagnostic.
    std::ifstream input(path);
    std::string record;
    for (std::size_t ordinal = 0; std::getline(input, record);) {
        if (!asciiResultHeader(record) || ordinal++ != datasetId) continue;
        std::size_t rows = 0;
        while (std::getline(input, record)) {
            if (record.compare(0, 3, " -3") == 0) return rows;
            if (record.compare(0, 3, " -1") == 0) ++rows;
        }
    }
    throw std::runtime_error("could not read ASCII nodal row count for dataset " + std::to_string(datasetId));
}

FieldValues readComplete(FrdDocument& doc, const fs::path& path, const Frame& frame, std::size_t id)
{
    const auto& dataset = doc.datasets().at(id);
    auto values = doc.readField(id);
    const auto& nodes = doc.mesh().nodes;
    require(values.components.size() == dataset.components.size() && !values.components.empty(),
            "wrong channel count for " + dataset.field + ": " + frameLabel(frame));
    for (std::size_t channel = 0; channel < values.components.size(); ++channel) {
        const auto& valuesAtNodes = values.components[channel];
        require(valuesAtNodes.size() == nodes.size(),
                "wrong channel length for " + dataset.field + ": " + frameLabel(frame));
        const auto missing = std::find_if(valuesAtNodes.begin(), valuesAtNodes.end(),
                                          [](double value) { return !std::isfinite(value); });
        if (missing == valuesAtNodes.end()) continue;

        const auto index = static_cast<std::size_t>(missing - valuesAtNodes.begin());
        const auto where = dataset.field + ' '
            + label(dataset.components[channel], frame.step, static_cast<int>(nodes[index].id));
        const auto rows = asciiNodalRows(path, id);
        if (rows < nodes.size())
            throw OracleFailure(Rejection::IncompleteValues, "incomplete nodal values in " + where
                                + ": rows=" + std::to_string(rows) + ", expected=" + std::to_string(nodes.size()));
        throw OracleFailure(Rejection::NonfiniteValue, "nonfinite nodal value in " + where);
    }
    return values;
}

void checkDerived(const std::vector<double>& data, const Mesh& mesh, const Frame& frame,
                  const std::string& componentName)
{
    require(data.size() == mesh.nodes.size(), "wrong derived " + componentName + " channel length");
    for (std::size_t node = 0; node < data.size(); ++node)
        require(std::isfinite(data[node]), "nonfinite derived value in "
                + label(componentName, frame.step, static_cast<int>(mesh.nodes[node].id)));
}

ErrorSummary checkFrd(const std::string& caseName, const fs::path& path)
{
    const auto nodes = static_cast<std::size_t>(count(caseName));
    auto doc = openFrd(path);
    ErrorSummary errors;
    checkMesh(doc.mesh(), nodes, errors);
    require(doc.skippedDatasets() == 0, "unexpected skipped FRD datasets");
    checkFrameGroups(doc);

    const std::array<std::string, 3> displacementNames{"D1", "D2", "D3"};
    std::array<int, dt.size()> hits{};
    double previous = -std::numeric_limits<double>::infinity();
    std::pair<int, int> previousIdentity{-1, -1};
    for (const auto& frame : doc.frames()) {
        const std::pair<int, int> identity{frame.step, frame.increment};
        if (frame.parameter <= previous || identity <= previousIdentity)
            throw OracleFailure(Rejection::InvalidFrame,
                                "invalid time/step: nonmonotonic or duplicate frame " + frameLabel(frame));
        previous = frame.parameter;
        previousIdentity = identity;
        const bool endpoint = frame.step > 0 && std::abs(frame.parameter - frame.step) <= timeTol;
        const auto step = endpoint ? static_cast<std::size_t>(frame.step - 1) : 0;
        if (endpoint) {
            ++hits[step];
            errors.compare("FRD frame time [s]", frame.parameter, frame.step, timeTol, 0.,
                           "time " + frameLabel(frame));
        }

        const auto temperatureId = field(doc, frame, "NDTEMP");
        const auto& temperatureDataset = doc.datasets().at(temperatureId);
        require(temperatureDataset.components == std::vector<std::string>{"T"},
                "NDTEMP must have exactly one T channel: " + frameLabel(frame));
        const auto temperatures = readComplete(doc, path, frame, temperatureId);

        if (endpoint) {
            for (std::size_t index = 0; index < nodes; ++index) {
                const auto id = static_cast<int>(doc.mesh().nodes[index].id);
                const auto& point = xyz.at(id - 1);
                errors.compare("FRD temperature [K]", temperatures.components[0][index],
                               temperature(caseName, point, dt[step]), tempTol, tempRelTol,
                               label("T", frame.step, id));
            }
        }

        if (mechanical(caseName)) {
            const auto displacementId = field(doc, frame, "DISP");
            const auto stressId = field(doc, frame, "STRESS");
            require(frame.displacement == displacementId,
                    "frame displacement association incorrect: " + frameLabel(frame));
            const auto& displacementDataset = doc.datasets().at(displacementId);
            const auto& stressDataset = doc.datasets().at(stressId);
            require(displacementDataset.components.size() == displacementNames.size(),
                    "DISP must have exactly three nodal channels: " + frameLabel(frame));
            const auto displacementChannels = displacementComponents(displacementDataset);
            require(displacementChannels.has_value(), "missing DISP channels: " + frameLabel(frame));

            const bool usesSxz = std::find(stressDataset.components.begin(), stressDataset.components.end(), "SXZ")
                != stressDataset.components.end();
            const std::array<std::string, 6> stressNames{"SXX", "SYY", "SZZ", "SXY", "SYZ",
                                                         usesSxz ? "SXZ" : "SZX"};
            require(stressDataset.components.size() == stressNames.size(),
                    "STRESS must have exactly six nodal channels: " + frameLabel(frame));
            require(canComputeMises(stressDataset), "missing STRESS channels: " + frameLabel(frame));
            std::array<std::size_t, 6> stressChannels{};
            for (std::size_t k = 0; k < stressNames.size(); ++k)
                stressChannels[k] = component(stressDataset, stressNames[k]);

            const auto displacements = readComplete(doc, path, frame, displacementId);
            const auto stresses = readComplete(doc, path, frame, stressId);
            const auto magnitude = derive(displacementDataset, displacements, Derived::Magnitude);
            const auto mises = derive(stressDataset, stresses, Derived::Mises);
            checkDerived(magnitude, doc.mesh(), frame, "Magnitude");
            checkDerived(mises, doc.mesh(), frame, "Mises");

            for (std::size_t index = 0; endpoint && index < nodes; ++index) {
                const auto id = static_cast<int>(doc.mesh().nodes[index].id);
                const auto& point = xyz.at(id - 1);
                const auto expectedDisplacement = displacement(caseName, point, dt[step]);
                const auto lateral = lateralStress(caseName, point, dt[step]);
                const std::array<double, 6> expectedStress{0., lateral, lateral, 0., 0., 0.};
                for (std::size_t axis = 0; axis < displacementNames.size(); ++axis) {
                    const double actual = displacements.components[(*displacementChannels)[axis]][index];
                    const auto where = label(displacementNames[axis], frame.step, id);
                    const bool constrained = caseName == "free" ? point[axis] == 0. : axis != 0 || point[0] == 0.;
                    if (step + 1 == dt.size() && constrained)
                        errors.compare("FRD final support displacement [mm]", actual, 0., uTol, 0., where);
                    errors.compare("FRD displacement [mm]",
                                   actual, expectedDisplacement[axis], uTol, uRelTol, where);
                }
                for (std::size_t k = 0; k < stressNames.size(); ++k)
                    errors.compare("FRD stress [MPa]", stresses.components[stressChannels[k]][index],
                                   expectedStress[k], stressTol, stressRelTol, label(stressNames[k], frame.step, id));
                errors.compare("FRD Mises [MPa]", mises[index], std::abs(lateral), stressTol, stressRelTol,
                               label("Mises", frame.step, id));
                errors.compare("FRD displacement magnitude [mm]", magnitude[index],
                               std::hypot(expectedDisplacement[0], expectedDisplacement[1], expectedDisplacement[2]),
                               uTol, uRelTol, label("Magnitude", frame.step, id));
            }
        } else {
            require(!frame.displacement, "unexpected displacement in conduction: " + frameLabel(frame));
        }

        // Revisit the temperature block after reading the other fields.
        require(doc.readField(temperatureId).components == temperatures.components,
                "temperature lazy re-read changed values: " + frameLabel(frame));
    }

    if (hits[1] == 0) throw OracleFailure(Rejection::MissingPeak, "missing peak frame at t=2");
    for (std::size_t step = 0; step < hits.size(); ++step)
        require(hits[step] == 1, "expected exactly one complete target frame at t=" + std::to_string(step + 1));
    near(previous, static_cast<double>(dt.size()), timeTol, 0., "final FRD frame time");
    return errors;
}

using Records = std::vector<std::string>;

struct Block {
    std::size_t begin;
    std::size_t end;
    int step;
    std::string field;
};

std::vector<Block> resultBlocks(const Records& records)
{
    std::vector<Block> blocks;
    for (std::size_t first = 0; first < records.size(); ++first) {
        if (records[first].compare(0, 10, "    1PSTEP") != 0) continue;
        require(asciiResultHeader(records.at(first + 1)), "expected ASCII 100CL header");
        require(records.at(first + 2).compare(0, 3, " -4") == 0, "expected FRD field definition");
        const auto name = records[first + 2].substr(5, 8);
        auto end = first + 3;
        while (end < records.size() && records[end].compare(0, 3, " -3") != 0) ++end;
        require(end < records.size(), "result block has no -3 record");
        blocks.push_back({first, end + 1, std::stoi(records[first].substr(48, 12)),
                          name.substr(0, name.find_last_not_of(' ') + 1)});
        first = end;
    }
    return blocks;
}

void replaceColumn(std::string& record, std::size_t offset, std::size_t width, const std::string& value)
{
    require(value.size() <= width && record.size() >= offset + width, "invalid FRD mutation column");
    record.replace(offset, width, std::string(width - value.size(), ' ') + value);
}

void expectRejection(const fs::path& source, const fs::path& output, const std::string& name,
                     const Records& records, Rejection expected)
{
    const auto path = output / (name + ".frd");
    require(!fs::exists(path) || !fs::equivalent(source, path), "mutation would overwrite the source FRD");
    std::ofstream file(path, std::ios::binary);
    for (const auto& record : records) file << record << '\n';
    file.close();
    require(static_cast<bool>(file), "could not write mutation " + path.string());
    try {
        checkFrd("free", path);
    } catch (const OracleFailure& error) {
        require(error.reason == expected, name + ": rejected for an unexpected reason: " + error.what());
        std::cout << name << ": rejected (" << error.what() << ")\n";
        return;
    } catch (const std::exception& error) {
        throw std::runtime_error(name + ": rejected for an unexpected reason: " + error.what());
    }
    throw std::runtime_error(name + ": oracle accepted the mutation");
}

void checkNegatives(const fs::path& source, const fs::path& output)
{
    checkFrd("free", source);
    fs::create_directories(output);

    std::ifstream input(source, std::ios::binary);
    Records original;
    for (std::string record; std::getline(input, record);) {
        if (!record.empty() && record.back() == '\r') record.pop_back();
        original.push_back(std::move(record));
    }
    require(input.eof() && !input.bad(), "could not read source FRD " + source.string());
    const auto blocks = resultBlocks(original);
    const auto temperature = std::find_if(blocks.begin(), blocks.end(), [](const Block& block) {
        return block.step == 2 && block.field == "NDTEMP";
    });
    require(temperature != blocks.end(), "source FRD has no peak temperature result block");
    const auto termination = std::find(original.begin(), original.end(), " 9999");
    require(termination != original.end(), "source FRD has no 9999 termination record");

    auto mutated = original;
    mutated.erase(mutated.begin() + (termination - original.begin()));
    expectRejection(source, output, "missing-termination", mutated, Rejection::MissingTermination);

    mutated = original;
    mutated.erase(mutated.begin() + temperature->begin, mutated.begin() + temperature->end);
    expectRejection(source, output, "missing-temperature", mutated, Rejection::MissingTemperature);

    const auto node = std::find_if(original.begin() + temperature->begin, original.begin() + temperature->end,
                                  [](const std::string& record) { return record.compare(0, 13, " -1         7") == 0; });
    require(node != original.begin() + temperature->end, "source FRD has no peak temperature row for node 7");
    const auto row = node - original.begin();
    mutated = original;
    const auto countColumn = mutated[temperature->begin + 1].substr(24, 12);
    const auto rows = std::stoul(countColumn);
    require(rows > 1, "source FRD temperature block contains too few rows to remove one");
    replaceColumn(mutated[temperature->begin + 1], 24, 12, std::to_string(rows - 1));
    mutated.erase(mutated.begin() + row);
    expectRejection(source, output, "incomplete-values", mutated, Rejection::IncompleteValues);

    mutated = original;
    for (auto block = blocks.rbegin(); block != blocks.rend(); ++block)
        if (block->step == 2)
            mutated.erase(mutated.begin() + block->begin, mutated.begin() + block->end);
    expectRejection(source, output, "missing-peak", mutated, Rejection::MissingPeak);

    mutated = original;
    for (const auto& block : blocks)
        if (block.step == 2) replaceColumn(mutated[block.begin + 1], 12, 12, "2.500000000");
    expectRejection(source, output, "invalid-time", mutated, Rejection::InvalidFrame);

    mutated = original;
    for (const auto& block : blocks) {
        if (block.step != 2) continue;
        replaceColumn(mutated[block.begin], 48, 12, "5");
        replaceColumn(mutated[block.begin + 1], 58, 5, "5");
    }
    expectRejection(source, output, "invalid-step", mutated, Rejection::InvalidFrame);

    mutated = original;
    mutated.insert(mutated.begin() + temperature->end,
                   original.begin() + temperature->begin, original.begin() + temperature->end);
    expectRejection(source, output, "duplicate-field", mutated, Rejection::DuplicateField);

    mutated = original;
    replaceColumn(mutated[row], 13, 12, "NaN");
    expectRejection(source, output, "nan-value", mutated, Rejection::NonfiniteValue);
}

} // namespace

int main(int argc, char** argv) try {
    const std::string usage = "usage: welding_frd_test CASE FILE.frd | --negative FREE.frd [OUTPUT_DIR]";
    if (argc >= 2 && std::string_view(argv[1]) == "--negative") {
        require(argc == 3 || argc == 4, usage);
        const fs::path source(argv[2]);
        const auto output = argc == 4 ? fs::path(argv[3]) : source.parent_path() / "frd-negative";
        checkNegatives(source, output);
    } else {
        require(argc == 3, usage);
        const auto errors = checkFrd(argv[1], argv[2]);
        errors.print(std::cout);
        std::cout << argv[1] << ": FRD oracle checks passed\n";
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
