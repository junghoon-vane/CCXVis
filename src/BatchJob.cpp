// SPDX-License-Identifier: GPL-2.0-only
#include "BatchJob.h"
#include "ContourPresentation.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>

namespace ccxvis {
namespace {

[[noreturn]] void invalid(const QString& message)
{
    throw std::runtime_error(message.toStdString());
}

void checkKeys(const QJsonObject& object, std::initializer_list<QString> keys)
{
    for (auto item = object.begin(); item != object.end(); ++item)
        if (std::find(keys.begin(), keys.end(), item.key()) == keys.end())
            invalid("Unknown key '" + item.key() + "'");
}

QJsonObject object(const QJsonValue& value, const QString& key)
{
    if (!value.isObject()) invalid(key + " must be an object");
    return value.toObject();
}

QString string(const QJsonValue& value, const QString& key)
{
    const auto result = value.toString();
    if (result.trimmed().isEmpty() || result.contains(QChar::Null))
        invalid(key + " must be a nonempty string");
    return result;
}

double number(const QJsonValue& value, const QString& key)
{
    if (!value.isDouble() || !std::isfinite(value.toDouble())) invalid(key + " must be a finite number");
    return value.toDouble();
}

int integer(const QJsonValue& value, const QString& key, int minimum, int maximum)
{
    const auto result = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    if (!(result >= minimum && result <= maximum) || std::trunc(result) != result)
        invalid(QString("%1 must be an integer from %2 to %3").arg(key).arg(minimum).arg(maximum));
    return static_cast<int>(result);
}

QJsonArray pair(const QJsonValue& value, const QString& key)
{
    const auto result = value.toArray();
    if (result.size() != 2) invalid(key + " must contain two values");
    return result;
}

template<class Choice>
Choice choice(const QJsonValue& value, const QString& key,
              std::initializer_list<std::pair<QString, Choice>> choices)
{
    const auto token = string(value, key);
    for (const auto& [name, result] : choices)
        if (token == name) return result;
    invalid(key + " has unknown value '" + token + "'");
}

QString absolutePath(const std::filesystem::path& directory, const QJsonValue& value, const QString& key)
{
    return QFile::decodeName((directory / QFile::encodeName(string(value, key)).constData()).c_str());
}

// Resolve existing parent components, including symlinks, while preserving the output basename.
QString destinationPath(const QString& path)
{
    const std::filesystem::path native(QFile::encodeName(path).constData());
    std::error_code error;
    const auto parent = std::filesystem::weakly_canonical(native.parent_path(), error);
    return error ? path : QFile::decodeName((parent / native.filename()).c_str());
}

void parseView(const QJsonObject& settings, const std::filesystem::path& directory, BatchView& view)
{
    using Camera = Viewport::CameraPreset;
    using Map = Viewport::ColorMap;
    using Style = Viewport::Visualization;
    using Axis = Viewport::SectionAxis;
    for (auto item = settings.begin(); item != settings.end(); ++item) {
        const auto key = item.key();
        const auto value = item.value();
        if (key == "camera")
            view.camera = choice<Camera>(value, key, {{"isometric", Camera::Isometric},
                {"front", Camera::Front}, {"back", Camera::Back}, {"right", Camera::Right},
                {"left", Camera::Left}, {"top", Camera::Top}, {"bottom", Camera::Bottom}});
        else if (key == "projection")
            view.orthographic = choice<bool>(value, key, {{"orthographic", true}, {"perspective", false}});
        else if (key == "visualization")
            view.visualization = choice<Style>(value, key, {{"surface", Style::Surface},
                {"edge", Style::Edge}, {"mesh", Style::Mesh}, {"featured-edge", Style::FeaturedEdge},
                {"featured-edge-with-mesh", Style::FeaturedEdgeWithMesh}});
        else if (key == "colormap")
            view.colormap = choice<Map>(value, key, {{"rainbow", Map::Rainbow}, {"viridis", Map::Viridis},
                {"inferno", Map::Inferno}, {"plasma", Map::Plasma}, {"cool-to-warm", Map::CoolToWarm},
                {"jet", Map::Jet}});
        else if (key == "color_steps") {
            view.colorSteps.reset();
            if (!value.isNull())
                view.colorSteps = integer(value, key, Viewport::minimumColorSteps, Viewport::maximumColorSteps);
        } else if (key == "background")
            view.background = integer(value, key, 0, 255);
        else if (key == "legend_font")
            view.legendFont = value.isNull() ? QString{} : absolutePath(directory, value, key);
        else if (key == "legend_size_pt")
            view.legendSize = integer(value, key, Viewport::minimumLegendFontSize, Viewport::maximumLegendFontSize);
        else if (key == "deformation_scale") {
            view.deformationScale.reset();
            if (!value.isNull()) {
                const auto scale = number(value, key);
                if (scale < 0.000001 || scale > 1000000.) invalid(key + " must be from 0.000001 to 1000000");
                view.deformationScale = scale;
            }
        } else if (key == "section") {
            view.section.reset();
            if (!value.isNull()) {
                const auto plane = object(value, key);
                checkKeys(plane, {"axis", "coordinate", "keep"});
                view.section = Viewport::SectionPlane{
                    choice<Axis>(plane.value("axis"), "section.axis", {{"x", Axis::X}, {"y", Axis::Y}, {"z", Axis::Z}}),
                    number(plane.value("coordinate"), "section.coordinate"),
                    choice<bool>(plane.value("keep"), "section.keep", {{"positive", true}, {"negative", false}})};
            }
        } else if (key == "size") {
            const auto dimensions = pair(value, key);
            view.size = QSize(integer(dimensions[0], "size width", 1, 8192),
                              integer(dimensions[1], "size height", 1, 8192));
        } else if (key == "range") {
            view.range.reset();
            if (!value.isNull()) {
                const auto limits = pair(value, key);
                const auto low = number(limits[0], "range minimum");
                const auto high = number(limits[1], "range maximum");
                if (low > high) invalid("range minimum must be at most its maximum");
                view.range = std::array{low, high};
            }
        } else
            invalid("Unknown view key '" + key + "'");
    }
}

int frameNumber(const QJsonValue& value, const QString& key)
{
    if (value == QJsonValue("last")) return 0;
    return integer(value, key + " (or \"last\")", 1, std::numeric_limits<int>::max());
}

BatchJob parseJob(const QJsonObject& entry, const std::filesystem::path& directory, const BatchView& defaults)
{
    checkKeys(entry, {"input", "field", "component", "frame", "frames", "fps", "output", "view", "yield_strength"});
    BatchJob job;
    job.input = absolutePath(directory, entry.value("input"), "input");
    job.output = destinationPath(absolutePath(directory, entry.value("output"), "output"));
    job.field = string(entry.value("field"), "field").toStdString();
    job.component = string(entry.value("component"), "component").toStdString();
    if (job.component == "safety_factor") {
        job.yieldStrength = number(entry.value("yield_strength"), "yield_strength");
        if (job.yieldStrength <= 0) invalid("yield_strength must be positive");
    } else if (entry.contains("yield_strength")) invalid("yield_strength requires safety_factor");
    job.view = defaults;
    if (entry.contains("view")) parseView(object(entry.value("view"), "view"), directory, job.view);

    const auto suffix = QFileInfo(job.output).suffix().toLower();
    if (suffix != "png" && suffix != "mp4") invalid("output must end in .png or .mp4");
    job.movie = suffix == "mp4";
    if (job.movie) {
        if (entry.contains("frame")) invalid("MP4 uses frames.first and frames.last");
        const auto frames = object(entry.value("frames"), "frames");
        checkKeys(frames, {"first", "last"});
        job.first = frameNumber(frames.value("first"), "frames.first");
        job.last = frameNumber(frames.value("last"), "frames.last");
        if (!job.first || (job.last && job.last <= job.first)) invalid("MP4 requires at least two frames in FRD order");
        if (entry.contains("fps")) job.fps = integer(entry.value("fps"), "fps", 1, 120);
    } else {
        if (entry.contains("frames") || entry.contains("fps")) invalid("PNG uses a single frame");
        job.first = job.last = frameNumber(entry.value("frame"), "frame");
    }
    return job;
}

int frameIndex(int ordinal, const std::vector<Frame>& frames)
{
    if (frames.empty()) invalid("FRD has no saved frames with supported nodal results");
    if (!ordinal) return static_cast<int>(frames.size()) - 1;
    if (static_cast<std::size_t>(ordinal) > frames.size())
        invalid(QString("Frame %1 is outside the %2 saved frames").arg(ordinal).arg(frames.size()));
    return ordinal - 1;
}

ContourSelection selectFirst(const FrdDocument& document, int frame, const BatchJob& job)
{
    for (const auto id : document.frames()[frame].datasets) {
        const auto& dataset = document.datasets()[id];
        if (dataset.field != job.field) continue;
        for (const auto& choice : derivedChoices(dataset))
            if (job.component == choice.key)
                return {frame, id, static_cast<int>(choice.kind), job.yieldStrength};
        const auto found = std::find(dataset.components.begin(), dataset.components.end(), job.component);
        if (found != dataset.components.end())
            return {frame, id, static_cast<int>(found - dataset.components.begin())};
    }
    invalid(QString("Frame %1 has no %2 component %3")
        .arg(frame + 1).arg(QString::fromStdString(job.field), QString::fromStdString(job.component)));
}
}

std::vector<BatchJob> loadBatchJobs(const QString& manifest)
{
    QFile file(manifest);
    if (!file.open(QIODevice::ReadOnly)) invalid("Could not open manifest " + manifest + " (" + file.errorString() + ")");
    QJsonParseError error;
    const auto json = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError)
        invalid(QString("Invalid JSON at byte %1 (%2)").arg(error.offset).arg(error.errorString()));
    if (!json.isObject()) invalid("Manifest must be an object");
    const auto root = json.object();
    checkKeys(root, {"version", "view", "jobs"});
    if (root.value("version") != QJsonValue(1)) invalid("Manifest version must be 1");
    const auto entries = root.value("jobs").toArray();
    if (entries.isEmpty()) invalid("jobs must be a nonempty array");

    const auto directory = std::filesystem::absolute(QFile::encodeName(manifest).constData()).parent_path();
    BatchView defaults;
    if (root.contains("view")) parseView(object(root.value("view"), "view"), directory, defaults);
    std::vector<BatchJob> jobs;
    QSet<QString> destinations;
    for (const auto& value : entries) {
        try {
            auto job = parseJob(object(value, "Job"), directory, defaults);
            if (destinations.contains(job.output)) invalid("Duplicate output path " + job.output);
            destinations.insert(job.output);
            jobs.push_back(std::move(job));
        } catch (const std::runtime_error& error) {
            invalid(QString("Job %1. %2").arg(jobs.size() + 1).arg(QString::fromUtf8(error.what())));
        }
    }
    return jobs;
}

ContourValues readBatchFrame(FrdDocument& document, ContourSelection frame, bool deformed)
{
    try {
        return readContourValues(document, frame, deformed);
    } catch (const std::runtime_error& error) {
        invalid(QString("Frame %1 (%2). %3").arg(frame.frame + 1)
            .arg(frameLabel(document.frames()[frame.frame], frame.frame), QString::fromUtf8(error.what())));
    }
}

BatchSequence prepareBatchSequence(FrdDocument& document, const BatchJob& job)
{
    const auto& frames = document.frames();
    const auto first = frameIndex(job.first, frames);
    const auto last = frameIndex(job.last, frames);
    if (job.movie && last <= first) invalid("MP4 requires at least two frames in FRD order");

    const auto initial = selectFirst(document, first, job);
    BatchSequence sequence;
    if (job.movie) {
        const auto matching = compatibleFrames(frames, document.datasets(), initial);
        auto candidate = std::lower_bound(matching.frames.begin(), matching.frames.end(), first,
            [](ContourSelection selection, int frame) { return selection.frame < frame; });
        for (int index = first; index <= last; ++index, ++candidate) {
            if (candidate == matching.frames.end() || candidate->frame != index)
                invalid(QString("Frame %1 is missing the selected field and component in the starting analysis series")
                    .arg(index + 1));
            sequence.frames.push_back(*candidate);
        }
    } else {
        sequence.frames.push_back(initial);
    }

    ScalarExtent extent;
    for (const auto frame : sequence.frames) {
        const auto values = readBatchFrame(document, frame, job.view.deformationScale.has_value());
        extent.include(values.scalars);
        if (job.view.deformationScale &&
            !deformPositions(document.mesh(), values.displacements, *job.view.deformationScale))
            invalid(QString("Frame %1 has no usable displacements at the requested scale").arg(frame.frame + 1));
    }
    if (!extent.range()) invalid("No finite scalar values in the requested frames");
    sequence.range = job.view.range ? *job.view.range : *extent.range();
    return sequence;
}

}
