// SPDX-License-Identifier: GPL-2.0-only
#include "CurveData.h"
#include "IntegrationPoints.h"
#include "ShellGeometry.h"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

namespace ccxvis {
namespace {
constexpr double missing = std::numeric_limits<double>::quiet_NaN();

struct Row {
    int line;
    QStringList fields;
};

[[noreturn]] void malformed(int line, const QString& detail)
{
    throw std::runtime_error(QString("Line %1: %2").arg(line).arg(detail).toStdString());
}

const QRegularExpression whitespace("[ \\t]+");

std::optional<double> number(QString field)
{
    field = field.trimmed().toLower();
    if (field.isEmpty()) return missing;
    static const QRegularExpression special("^[+-]?(?:nan(?:\\([^)]*\\))?|inf(?:inity)?)$|^\\*+$");
    if (special.match(field).hasMatch()) return missing;
    field.replace('d', 'e');
    bool ok = false;
    const auto value = field.toDouble(&ok);
    if (ok) return std::isfinite(value) ? value : missing;
    // QString reports overflow as an infinity with ok == false.
    if (std::isinf(value)) return missing;
    return std::nullopt;
}

double valueAt(const QString& field, int line)
{
    if (const auto value = number(field)) return *value;
    malformed(line, "Expected a number, found “" + field + "”.");
}

std::vector<Row> csvRows(const QString& text)
{
    enum class State { Start, Plain, Quoted, Closed };
    auto state = State::Start;
    std::vector<Row> rows;
    Row row{1, {}};
    QString field;
    int line = 1;
    const auto endField = [&] {
        row.fields << field;
        field.clear();
        state = State::Start;
    };
    for (auto i = 0; i < text.size(); ++i) {
        const auto ch = text[i];
        if (state == State::Quoted) {
            if (ch == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    field += ch;
                    ++i;
                } else {
                    state = State::Closed;
                }
            } else {
                field += ch;
                if (ch == '\n') ++line;
            }
            continue;
        }
        if (ch == ',') {
            endField();
        } else if (ch == '\n') {
            if (state != State::Start || !row.fields.isEmpty()) endField();
            rows.push_back(std::move(row));
            row = {++line, {}};
        } else if (ch == '"') {
            if (state != State::Start) malformed(line, "Unexpected quote in CSV field.");
            state = State::Quoted;
        } else if (state == State::Closed) {
            if (!ch.isSpace()) malformed(line, "Unexpected text after a quoted CSV field.");
        } else if (state != State::Start || !ch.isSpace()) {
            state = State::Plain;
            field += ch;
        }
    }
    if (state == State::Quoted) malformed(row.line, "Unterminated quoted CSV field.");
    if (state != State::Start || !row.fields.isEmpty()) {
        endField();
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<Row> whitespaceRows(const QStringList& lines)
{
    std::vector<Row> rows;
    // A consistently tab-delimited table can represent an empty field explicitly.
    bool tabs = false;
    for (const auto& line : lines) {
        if (line.trimmed().isEmpty()) continue;
        const auto fields = line.split('\t');
        tabs = fields.size() > 1 && std::all_of(fields.begin(), fields.end(), [](const QString& field) {
            return !field.trimmed().contains(whitespace);
        });
        break;
    }
    for (int i = 0; i < lines.size(); ++i) {
        const auto trimmed = lines[i].trimmed();
        rows.push_back({i + 1, trimmed.isEmpty() ? QStringList{} :
            tabs && lines[i].contains('\t') ? lines[i].split('\t') : trimmed.split(whitespace)});
    }
    return rows;
}

CurveData tableData(const std::vector<Row>& rows)
{
    const auto hasFields = [](const Row& row) { return !row.fields.isEmpty(); };
    const auto first = std::find_if(rows.begin(), rows.end(), hasFields);
    if (first == rows.end()) throw std::runtime_error("The file has no tabular data.");
    const auto end = std::find_if(rows.rbegin(), rows.rend(), hasFields).base();
    const auto width = first->fields.size();
    if (width < 2) malformed(first->line, "An XY table needs at least two columns.");

    const bool header = std::none_of(first->fields.begin(), first->fields.end(), [](const QString& field) {
        return !field.trimmed().isEmpty() && number(field).has_value();
    }) && std::any_of(first->fields.begin(), first->fields.end(), [](const QString& field) {
        return !field.trimmed().isEmpty();
    });
    CurveData data;
    for (int i = 0; i < width; ++i) {
        const auto name = header ? first->fields[i].trimmed() : QString{};
        data.series.push_back({name.isEmpty() ? QString("Column %1").arg(i + 1) : name, {}});
    }
    if (header && first + 1 == end) malformed(first->line, "The table has a header but no sample rows.");
    for (auto row = first + header; row != end; ++row) {
        if (!row->fields.isEmpty() && row->fields.size() != width)
            malformed(row->line, QString("Expected %1 columns, found %2.").arg(width).arg(row->fields.size()));
        for (int i = 0; i < width; ++i) {
            const auto value = row->fields.isEmpty() ? missing : valueAt(row->fields[i], row->line);
            data.series[i].samples.push_back({value});
        }
    }
    return data;
}

enum class Location { Node, Element, Point, FacePoint };

struct ResultBlock {
    QString label;
    QStringList components;
    bool total = false;
    bool generalized = false;
    Location location = Location::Node;
};

std::optional<ResultBlock> classify(QString heading)
{
    heading = heading.simplified().toLower();
    const auto name = heading.section('(', 0, 0).trimmed();
    if (name == "displacements") return ResultBlock{"Displacement", {"vx", "vy", "vz"},
                                                   false, heading.contains("ndof")};
    if (name == "velocities") return ResultBlock{"Velocity", {"vx", "vy", "vz"}};
    if (name == "forces" || name == "total force")
        return ResultBlock{"Force", {"fx", "fy", "fz"}, name == "total force"};
    if (name == "temperatures") return ResultBlock{"Temperature", {QString{}}};
    if (name == "static temperatures")
        return ResultBlock{"Static temperature", {QString{}}};
    if (name == "total temperatures")
        return ResultBlock{"Total temperature", {QString{}}};
    if (name == "heat generation" || name == "total heat generation")
        return ResultBlock{"Heat generation", {QString{}}, name == "total heat generation"};
    if (name == "static pressures") return ResultBlock{"Static pressure", {QString{}}};
    if (name == "total pressures") return ResultBlock{"Total pressure", {QString{}}};
    if (name == "network pressures") return ResultBlock{"Network pressure", {QString{}}};
    if (name == "mass flows") return ResultBlock{"Mass flow", {QString{}}};
    if (name == "ductile damage initiation")
        return ResultBlock{"Ductile damage initiation", {""}, false, false, Location::Point};
    if (name == "change in depth") return ResultBlock{"Change in depth", {""}};
    if (name == "heat flux at the integration points")
        return ResultBlock{"Surface heat flux", {"q","x","y","z"}, false, false, Location::FacePoint};
    auto label = name;
    if (!label.isEmpty()) label[0] = label[0].toUpper();
    if (name == "total volume" || name == "total body heating" || name == "total mass" ||
        name == "total internal energy" || name == "total kinetic energy" || name == "total surface flux")
        return ResultBlock{label, {""}, true};
    if (name == "center of gravity") return ResultBlock{label, {"x","y","z"}, true};
    if (name.startsWith("total mass moment of inertia"))
        return ResultBlock{label, {"xx","yy","zz","xy","xz","yz"}, true};
    if (!heading.endsWith(')')) return {};
    auto columns = heading.section('(',1).chopped(1).remove(' ').split(',');
    const auto id = columns.takeFirst();
    if (id == "slavenode" && !columns.empty()) return ResultBlock{label,columns};
    if ((id != "elem" && id != "element") || columns.empty()) return {};
    const bool point = columns.first() == "integ.pnt.";
    if (point) columns.removeFirst();
    if (columns.empty()) return {};
    return ResultBlock{label, columns, false, false, point ? Location::Point : Location::Element};
}

const QRegularExpression nativeHeading("^\\s*(.*?)\\s*for\\s+(?:set\\s+)?(.+?)\\s+and\\s+time\\s+(.+?)\\s*$",
                                       QRegularExpression::CaseInsensitiveOption);

CurveData resultData(const QStringList& lines, std::vector<IntegrationBlock>* integration = nullptr)
{
    CurveData data;
    data.native = true;
    std::map<std::tuple<QString, QString, bool>, std::size_t> groups;
    std::map<std::tuple<std::size_t, QString, QString>, std::size_t> indices;
    std::optional<ResultBlock> block;
    QString set;
    double time = 0;
    std::size_t group = 0, ordinal = 0;
    bool hasRows = false;
    bool statistics = false;
    std::size_t outputGroup = 0;
    std::set<std::pair<QString,QString>> printedSets;

    for (int i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        const auto header = nativeHeading.match(line);
        const auto title = line.simplified();
        if (title.startsWith("S T E P ") || title.startsWith("INCREMENT ")) {
            ++outputGroup;
            printedSets.clear();
            statistics = false;
            block.reset();
            continue;
        }
        if (header.hasMatch()) {
            statistics = header.captured(1).trimmed() == "statistics";
            block = classify(header.captured(1));
            if (integration) {
                statistics = false;
                if (!block || block->location != Location::Point) {
                    block.reset();
                    continue;
                }
            }
            if (!block && !statistics) continue;
            set = header.captured(2).trimmed();
            time = valueAt(header.captured(3), i + 1);
            if (!std::isfinite(time)) malformed(i + 1, "A result block needs a finite recorded time.");
            if (integration) {
                // Older files can omit step headers. A repeated field/set starts
                // another output even when both printed times are identical.
                const auto key = std::make_pair(block->label,set.toUpper());
                if ((!integration->empty() && integration->back().time != time) || printedSets.count(key)) {
                    ++outputGroup;
                    printedSets.clear();
                }
                printedSets.insert(key);
                auto& field = integration->emplace_back();
                field.outputGroup = outputGroup;
                field.label = block->label;
                field.set = set;
                field.time = time;
                field.dataset.field = field.label == "Stresses" ? "STRESS" :
                                      field.label == "Strains" ? "TOSTRAIN" : field.label.toStdString();
            }
            if (statistics) continue;
        } else if (statistics && !title.isEmpty() && title.front().isLetter()) {
            if (title.startsWith("total surface force"))
                block = ResultBlock{"Surface resultant", {"fx","fy","fz","mx","my","mz"}, true};
            else if (title.startsWith("center of gravity and mean normal"))
                block = ResultBlock{"Surface geometry", {"x","y","z","nx","ny","nz"}, true};
            else if (title.startsWith("moment about the center of gravity"))
                block = ResultBlock{"Centroid moment", {"mx","my","mz"}, true};
            else if (title.startsWith("area, normal force")) {
                block = ResultBlock{"Surface", {"area","normal force","shear force"}, true};
                if (title.contains("torque")) block->components << "torque" << "bending moment";
            } else {
                block.reset();
                continue;
            }
        }
        if (header.hasMatch() || (statistics && block && !title.isEmpty() && title.front().isLetter())) {
            const auto [entry, fresh] = groups.emplace(std::make_tuple(block->label, set, block->total), groups.size());
            if (fresh) data.blockCounts.push_back(0);
            group = entry->second;
            ordinal = data.blockCounts[group]++;
            hasRows = false;
            continue;
        }
        if (!block) continue;
        const auto text = line.trimmed();
        if (text.isEmpty()) {
            if (hasRows) block.reset();
            continue;
        }
        hasRows = true;
        auto fields = text.split(whitespace);
        if (block->location == Location::FacePoint && text.startsWith("el ")) {
            hasRows = false;
            continue;
        }
        const auto readId = [&]() {
            bool ok = false;
            const auto id = fields.isEmpty() ? 0 : fields.takeFirst().toLongLong(&ok);
            if (!ok || id <= 0) malformed(i + 1, "Expected a positive result location ID.");
            return id;
        };
        Id element = 0, ip = 0;
        QString location;
        if (block->total) location = "Set total";
        else if (block->location == Location::Node) location = QString("Node %1").arg(readId());
        else {
            element = readId();
            location = QString("Element %1").arg(element);
            if (block->location == Location::FacePoint) location += QString(" · Face %1").arg(readId());
            if (block->location != Location::Element) {
                ip = readId();
                location += QString(" · IP %1").arg(ip);
            }
        }
        const bool state = block->components == QStringList{"values"};
        QString orientation;
        if (!fields.empty() && (fields.last() == "L" || fields.last() == "l" ||
            (block->location == Location::Point && fields.size() > block->components.size() && !number(fields.last()))))
            orientation = " (" + fields.takeLast() + ")";
        const auto count = fields.size();
        if (count < 1 || (block->generalized ? count > 6 : !state && count != block->components.size()))
            malformed(i + 1, "Wrong number of values in the result row.");

        if (integration) {
            auto& field = integration->back();
            if (!orientation.isEmpty())
                field.error = "Local results need a common basis. Request GLOBAL=YES on *EL PRINT.";
            if (field.dataset.components.empty()) {
                for (int j = 0; j < count; ++j) {
                    const auto name = state ? QString("SDV%1").arg(j+1) : block->components[j].toUpper();
                    field.dataset.components.push_back(name.isEmpty() ? field.dataset.field : name.toStdString());
                }
            }
            auto& row = field.samples[element][ip];
            if (!row.empty()) field.error = "Duplicate integration point in one element.";
            if (static_cast<std::size_t>(count) != field.dataset.components.size())
                field.error = "Inconsistent number of integration-point components.";
            for (const auto& cell : fields) row.push_back(valueAt(cell,i+1));
            continue;
        }
        for (int j = 0; j < count; ++j) {
            const auto value = valueAt(fields[j], i + 1);
            auto component = state ? QString("SDV%1").arg(j+1) :
                block->generalized ? QString("v%1").arg(j + 1) : block->components[j];
            const auto [at, fresh] = indices.emplace(std::make_tuple(group, location, component + orientation), data.series.size());
            if (fresh) {
                auto name = block->label + " · " + set + " · " + location;
                if (!component.isEmpty()) name += " · " + component;
                name += orientation;
                data.series.push_back({std::move(name), {}, group});
                if (block->location == Location::Point && orientation.isEmpty()) {
                    auto& series = data.series.back();
                    series.integrationPoint = ip;
                    series.elementId = element;
                    series.elementMeanName = block->label + " · " + set + QString(" · Element %1 · IP mean").arg(element);
                    if (!component.isEmpty()) series.elementMeanName += " · " + component;
                }
            }
            data.series[at->second].samples.push_back({value, time, ordinal});
        }
    }
    if (!integration && data.series.empty())
        throw std::runtime_error("No supported nodal, element or surface result samples were found.");
    return data;
}

// Modal tables have a mode axis, independent of DAT time histories.
CurveData modeTable(const QStringList& lines)
{
    CurveData data;
    bool header = false, buckling = false, cyclic = false;
    for (int i = 0; i < lines.size(); ++i) {
        const auto line = lines[i].simplified();
        if (!header) {
            buckling = line == "B U C K L I N G F A C T O R O U T P U T";
            header = buckling || line == "E I G E N V A L U E O U T P U T";
            continue;
        }
        if (line.startsWith("NODAL MODE NO")) cyclic = true;
        auto row = line.split(' ');
        if (cyclic && row.size() == 6) row.swapItemsAt(0,1);
        if (row.first().toInt() <= 0 || row.size() != (buckling ? 2 : cyclic ? 6 : 5)) {
            if (!data.series.empty()) break;
            if (line.startsWith("S T E P") || line.startsWith("INCREMENT")) break;
            continue;
        }
        if (data.series.empty()) {
            QStringList names = buckling ? QStringList{"Mode","Buckling factor"} :
                QStringList{"Mode","Eigenvalue","Real frequency (rad/time)","Frequency (cycles/time)","Imaginary frequency (rad/time)"};
            if (cyclic) {
                names.insert(1,"Nodal diameter");
                data.defaultColumn = 2;
            }
            for (const auto& name : names) data.series.push_back({name,{}});
        }
        for (int j = 0; j < row.size(); ++j) data.series[j].samples.push_back({valueAt(row[j],i+1)});
    }
    return data;
}

CurveData progressTable(const QStringList& lines, bool convergence)
{
    CurveData data;
    // An ordinal keeps repeated increments and rejected attempts distinct.
    QStringList columns{"Record","Step","Increment","Attempt","Iterations","Total time","Step time",
                        "Increment time","Unconverged (1 = yes)"};
    if (convergence) columns = QStringList{"Record","Step","Increment","Attempt","Iteration","Contact elements",
        "Force residual (%)","Displacement correction (%)","Flux residual (%)","Temperature correction (%)"};
    for (const auto& name : columns) data.series.push_back({name,{}});
    data.defaultColumn = convergence ? 6 : 4;
    int count = 0;
    for (int i = 0; i < lines.size(); ++i) {
        const auto row = lines[i].simplified();
        if (row.isEmpty()) continue;
        if (!count && (row.startsWith("SUMMARY OF ") || row.startsWith("STEP ") ||
                       row.startsWith("EL.") || row.startsWith("(#)"))) continue;
        auto cells = row.split(' ');
        if (cells.size() != (convergence ? 9 : 7))
            malformed(i+1, "Unexpected solver progress row.");
        if (!convergence) {
            const bool failed = cells[2].endsWith('U');
            if (failed) cells[2].chop(1);
            cells << (failed ? "1" : "0");
        }
        data.series[0].samples.push_back({static_cast<double>(++count)});
        for (int j = 0; j < cells.size(); ++j)
            data.series[j+1].samples.push_back({valueAt(cells[j],i+1)});
    }
    if (!count) throw std::runtime_error("The solver has not written any progress records.");
    return data;
}

std::optional<QPointF> point(double x, double y)
{
    if (std::isfinite(x) && std::isfinite(y)) return QPointF(x, y);
    return std::nullopt;
}

struct TimeMatch {
    const CurveSample* x = nullptr;
    std::size_t xCount = 0;
    std::size_t yCount = 0;
};
}

std::vector<IntegrationBlock> parseIntegrationPoints(QString text)
{
    std::vector<IntegrationBlock> result;
    text.replace("\r\n","\n");
    text.replace('\r','\n');
    resultData(text.split('\n'), &result);
    return result;
}

std::vector<CurveSeries> elementMeanSeries(const CurveData& data, const ShellGeometry* shells)
{
    using Key = std::pair<std::size_t, QString>;
    std::map<Key, std::vector<const CurveSeries*>> byElement;
    std::map<Key, std::size_t> expected;
    for (const auto& series : data.series) {
        if (!series.integrationPoint) continue;
        auto name = series.elementMeanName;
        if (shells && shells->definitions.count(series.elementId)) {
            const auto& def = shells->definitions.at(series.elementId);
            const auto count = def.pointsPerPly*std::max<std::size_t>(1,def.materials.size());
            const auto station = shellStationName(def.type,count,series.integrationPoint);
            if (station.isEmpty())
                throw std::runtime_error("Shell point number exceeds the companion deck's integration rule.");
            // Retain the existing whole-element history as an explicitly labelled choice.
            byElement[{series.group,name+" · "+station}].push_back(&series);
            name += " · All points";
            expected[{series.group,name}] = count;
        }
        byElement[{series.group,name}].push_back(&series);
    }
    if (shells) {
        for (const auto& [key,count] : expected)
            if (byElement.at(key).size() != count)
                throw std::runtime_error("Incomplete shell integration points. Check the matching DAT and input deck.");
    }
    std::vector<CurveSeries> result;
    for (const auto& [key, points] : byElement) {
        struct Sum {
            double time = 0;
            long double value = 0;
            std::size_t count = 0;
            bool valid = true;
        };
        std::map<std::size_t,Sum> blocks;
        for (const auto* point : points) {
            std::optional<std::size_t> previous;
            for (const auto& sample : point->samples) {
                auto& sum = blocks[sample.block];
                if (previous == sample.block || !std::isfinite(sample.value)) sum.valid = false;
                previous = sample.block;
                sum.time = sample.time;
                sum.value += sample.value;
                ++sum.count;
            }
        }
        CurveSeries mean{key.second,{},key.first};
        for (const auto& [ordinal,sum] : blocks) {
            const double value = sum.valid && sum.count == points.size() ?
                static_cast<double>(sum.value / sum.count) : missing;
            mean.samples.push_back({value,sum.time,ordinal});
        }
        result.push_back(std::move(mean));
    }
    return result;
}

CurveData parseCurveData(QString text, bool csv)
{
    if (text.startsWith(QChar(0xfeff))) text.remove(0, 1);
    text.replace("\r\n", "\n");
    text.replace('\r', '\n');
    if (csv) return tableData(csvRows(text));
    const auto lines = text.split('\n');
    const auto first = std::find_if(lines.begin(), lines.end(), [](const auto& l){ return !l.trimmed().isEmpty(); });
    if (first != lines.end()) {
        const auto heading = first->simplified().toUpper().replace('0','O');
        if (heading == "SUMMARY OF JOB INFORMATION") return progressTable(lines,false);
        if (heading == "SUMMARY OF CONVERGENCE INFORMATION") return progressTable(lines,true);
    }
    static const QRegularExpression unsupportedNative(
        "^\\s*(?:\\*(?:EL|NODE|SECTION)\\s+PRINT\\b|E\\s*I\\s*G\\s*E\\s*N\\s*V\\s*A\\s*L\\s*U\\s*E)",
        QRegularExpression::CaseInsensitiveOption);
    if (std::any_of(lines.begin(), lines.end(), [](const auto& l){ return nativeHeading.match(l).hasMatch(); }))
        return resultData(lines);
    auto modes = modeTable(lines);
    if (!modes.series.empty()) return modes;
    if (std::any_of(lines.begin(), lines.end(), [](const auto& l){ return unsupportedNative.match(l).hasMatch(); }))
        throw std::runtime_error("No supported DAT samples or mode table found.");
    return tableData(whitespaceRows(lines));
}

PairedCurve pairCurve(const CurveData& data, int x, int y)
{
    PairedCurve curve;
    const auto& source = data.series.at(y);
    curve.points.reserve(source.samples.size());
    if (!data.native) {
        const auto& abscissa = data.series.at(x).samples;
        for (std::size_t i = 0; i < source.samples.size(); ++i)
            curve.points.push_back(point(abscissa.at(i).value, source.samples[i].value));
        return curve;
    }
    if (x == -1) {
        std::size_t next = 0;
        for (const auto& sample : source.samples) {
            while (next < sample.block) {
                curve.points.push_back(std::nullopt);
                ++next;
            }
            curve.points.push_back(point(sample.time, sample.value));
            next = sample.block + 1;
        }
        while (next++ < data.blockCounts.at(source.group)) curve.points.push_back(std::nullopt);
        return curve;
    }

    std::map<double, TimeMatch> byTime;
    for (const auto& sample : data.series.at(x).samples) {
        auto& match = byTime[sample.time];
        match.x = &sample;
        ++match.xCount;
    }
    for (const auto& sample : source.samples) ++byTime[sample.time].yCount;
    std::set<double> missingY;
    for (const auto& [time, match] : byTime) {
        if (match.xCount > 1 || match.yCount > 1) ++curve.ambiguousTimes;
        if (match.xCount == 0 || match.yCount == 0) ++curve.unmatchedTimes;
        if (match.yCount == 0) missingY.insert(time);
    }
    const auto skippedBlock = [](const CurveSample& a, const CurveSample& b) {
        return std::max(a.block, b.block) - std::min(a.block, b.block) > 1;
    };
    const CurveSample* previousX = nullptr;
    const CurveSample* previousY = nullptr;
    for (const auto& sample : source.samples) {
        const auto& match = byTime.at(sample.time);
        const auto pair = match.xCount == 1 && match.yCount == 1 ? point(match.x->value, sample.value) : std::nullopt;
        if (pair && previousY) {
            const auto next = missingY.upper_bound(std::min(previousY->time, sample.time));
            const bool unmatchedBetween = next != missingY.end() && *next < std::max(previousY->time, sample.time);
            if (unmatchedBetween || skippedBlock(*previousX, *match.x) || skippedBlock(*previousY, sample))
                curve.points.push_back(std::nullopt);
        }
        curve.points.push_back(pair);
        previousX = pair ? match.x : nullptr;
        previousY = pair ? &sample : nullptr;
    }
    return curve;
}

}
