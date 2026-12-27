// SPDX-License-Identifier: GPL-2.0-only
#include "BatchJob.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

template<class Callable>
void reject(Callable action, const QString& expected)
{
    try {
        action();
    } catch (const std::exception& error) {
        const auto detail = QString::fromUtf8(error.what());
        require(detail.contains(expected), "Unexpected error: " + detail);
        return;
    }
    require(false, "Expected error containing " + expected);
}

void write(const QString& path, const QByteArray& content)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size(),
            "Could not write " + path);
}

void writeFrd(const QString& path)
{
    std::ofstream file(QFile::encodeName(path).constData());
    const auto row = [&](int node, std::initializer_list<int> data) {
        file << " -1" << std::setw(5) << node;
        for (const auto value : data) file << std::setw(12) << value;
        file << '\n';
    };
    const auto block = [&](int frame, const char* field, std::initializer_list<const char*> components,
                           const char* analysis = "") {
        file << "  100C" << std::setw(6) << 100 + frame << std::setw(12) << frame
             << std::string(39, ' ') << analysis << '\n';
        file << " -4  " << std::left << std::setw(8) << field << std::right
             << std::setw(5) << components.size() << std::setw(5) << 1 << '\n';
        for (const auto component : components)
            file << " -5  " << std::left << std::setw(8) << component << std::right << '\n';
    };
    file << "    1C\n    2C\n";
    row(1, {0, 0, 0});
    row(2, {4, 0, 0});
    row(3, {4, 3, 0});
    row(4, {0, 3, 0});
    file << " -3\n    3C\n -1    1    9\n -2    1    2    3    4\n -3\n";
    for (int frame = 1; frame <= 4; ++frame) {
        const auto analysis = frame == 4 ? "MODAL" : "";
        if (frame < 3) {
            const bool reordered = frame == 2;
            block(frame, "STRESS", {"SXX", "SYY", "SZZ", "SXY", "SYZ", "SZX"});
            for (int node = 1; node <= 4; ++node) row(node, {node * frame, 0, 0, 0, 0, 0});
            file << " -3\n";
            if (reordered)
                block(frame, "DISP", {"D3", "D2", "D1"});
            else
                block(frame, "DISP", {"D1", "D3", "D2"});
            for (int node = 1; node <= 4; ++node) {
                if (reordered) row(node, {0, 0, node});
                else row(node, {node, 0, 0});
            }
            file << " -3\n";
        }
        block(frame, "NDTEMP", {"T"}, analysis);
        for (int node = 1; node <= 4; ++node) row(node, {10 * frame + node});
        file << " -3\n";
        block(frame, "BLANK", {"B"}, analysis);
        file << " -3\n";
    }
    file << " 9999\n";
    require(static_cast<bool>(file), "Could not write synthetic FRD");
}

void schema(const QTemporaryDir& temp, const QString& manifest)
{
    write(manifest, R"({
        "version":1,
        "view":{"projection":"perspective","camera":"top","colormap":"viridis","color_steps":8,
                "background":220,"legend_font":"fonts/regular.ttf","legend_size_pt":17,
                "deformation_scale":2,"section":{"axis":"y","coordinate":1.5,"keep":"negative"},
                "range":[0,50],"size":[481,321]},
        "jobs":[
            {"input":"results.frd","field":"STRESS","component":"mises","frame":1,"output":"out/one.PNG"},
            {"input":"results.frd","field":"NDTEMP","component":"T","frames":{"first":1,"last":"last"},
             "output":"out/two.mp4","view":{"size":[640,400],"deformation_scale":null,"section":null,
             "range":null,"color_steps":null,"legend_font":null,"visualization":"featured-edge-with-mesh"}}
        ]
    })");
    const auto jobs = ccxvis::loadBatchJobs(manifest);
    const auto& view = jobs[0].view;
    require(jobs.size() == 2 && jobs[0].output == temp.filePath("out/one.PNG") &&
            jobs[0].input == temp.filePath("results.frd") && view.legendFont == temp.filePath("fonts/regular.ttf"),
            "File paths resolve beside the manifest");
    require(view.camera == Viewport::CameraPreset::Top && !view.orthographic &&
            view.colormap == Viewport::ColorMap::Viridis && view.colorSteps == 8 && view.background == 220 &&
            view.legendSize == 17 && view.deformationScale == 2 && view.size == QSize(481, 321) &&
            view.range == std::optional<std::array<double, 2>>{{0, 50}} &&
            view.section && view.section->axis == Viewport::SectionAxis::Y &&
            view.section->coordinate == 1.5 && !view.section->keepPositive, "Parse all shared viewport settings");
    const auto& movie = jobs[1];
    require(movie.movie && movie.last == 0 && movie.fps == 12 && movie.view.size == QSize(640, 400) &&
            !movie.view.deformationScale && !movie.view.colorSteps && !movie.view.range && !movie.view.section &&
            movie.view.legendFont.isEmpty() && movie.view.background == 220 &&
            movie.view.visualization == Viewport::Visualization::FeaturedEdgeWithMesh,
            "Job view overrides individual defaults and null resets inherited optional settings");

    const QByteArray first = R"({"input":"results.frd","field":"NDTEMP","component":"T","frame":"last","output":"nested/x.png"})";
    auto alias = first;
    alias.replace("nested/x.png", "other/../nested/x.png");
    const auto bad = [&](const QByteArray& json, const QString& problem) {
        write(manifest, json);
        reject([&] { ccxvis::loadBatchJobs(manifest); }, problem);
    };
    bad("{", "Invalid JSON");
    bad(R"({"version":2,"jobs":[]})", "version");
    bad(R"({"version":1,"jobs":[]})", "nonempty");
    bad(R"({"version":1,"jobs":[)" + first + "," + alias + "]}", "Duplicate output path");
    require(QDir().mkpath(temp.filePath("real")) && QFile::link(temp.filePath("real"), temp.filePath("link")),
            "Create a directory symlink for duplicate detection");
    auto real = first;
    auto link = first;
    real.replace("nested/x.png", "real/sub/x.png");
    link.replace("nested/x.png", "link/sub/x.png");
    bad(R"({"version":1,"jobs":[)" + real + "," + link + "]}", "Duplicate output path");
    real.replace("real/sub/x.png", "real/x.png");
    link.replace("link/sub/x.png", "nested-link/../x.png");
    require(QDir().mkpath(temp.filePath("real/sub")) &&
            QFile::link(temp.filePath("real/sub"), temp.filePath("nested-link")),
            "Create a symlink to a nested directory");
    bad(R"({"version":1,"jobs":[)" + real + "," + link + "]}", "Duplicate output path");
    bad(R"({"version":1,"view":{"size":[1,0]},"jobs":[)" + first + "]}", "size height");
    bad(R"({"version":1,"view":{"projection":"iso"},"jobs":[)" + first + "]}", "projection");
    bad(R"({"version":1,"view":{"color_steps":8.5},"jobs":[)" + first + "]}", "color_steps");
    bad(R"({"version":1,"view":{"range":[5,4]},"jobs":[)" + first + "]}", "range minimum");
    bad(R"({"version":1,"view":{"colormap":"viridis","typo":0},"jobs":[)" + first + "]}", "typo");
    auto both = first;
    both.chop(1);
    both += R"(,"frames":{"first":1,"last":2}})";
    bad(R"({"version":1,"jobs":[)" + both + "]}", "single frame");
}

void preflight(const QTemporaryDir& temp, const QString& manifest)
{
    write(manifest, R"({"version":1,"jobs":[
        {"input":"results.frd","field":"STRESS","component":"mises","frame":2,"output":"out/one.png"},
        {"input":"results.frd","field":"DISP","component":"D1","frames":{"first":1,"last":2},
         "output":"out/two.mp4","view":{"deformation_scale":0.5}},
        {"input":"results.frd","field":"NDTEMP","component":"T","frame":"last","output":"out/three.png"}
    ]})");
    const auto jobs = ccxvis::loadBatchJobs(manifest);
    auto document = ccxvis::FrdDocument::open(QFile::encodeName(temp.filePath("results.frd")).constData());
    require(jobs[0].view.background == 245 && jobs[1].view.background == 245,
            "PNG and movie exports default to White Smoke");
    require(jobs[0].view.legendSize == 18 && jobs[1].view.legendSize == 18,
            "PNG and movie exports default to 18 pt legend text");
    require(document.frames().size() == 4, "Fixture preserves four original frame ordinals");
    const auto mises = ccxvis::prepareBatchSequence(document, jobs[0]);
    require(mises.frames.front().component == ccxvis::misesComponent &&
            std::abs(mises.range[0] - 2) < 1e-10 && std::abs(mises.range[1] - 8) < 1e-10, "Derived von Mises range");
    write(manifest, R"({"version":1,"jobs":[
        {"input":"results.frd","field":"STRESS","component":"safety_factor","yield_strength":16,
         "frames":{"first":1,"last":2},"output":"out/safety.mp4"}
    ]})");
    const auto safety = ccxvis::prepareBatchSequence(document,ccxvis::loadBatchJobs(manifest).front());
    require(safety.frames.size()==2 && std::abs(safety.range[0]-2)<1e-10 &&
            std::abs(safety.range[1]-16)<1e-10, "Yield strength propagates to each frame");
    const auto motion = ccxvis::prepareBatchSequence(document, jobs[1]);
    require(motion.frames.size() == 2 && motion.frames[0].component == 0 && motion.frames[1].component == 2 &&
            motion.range == std::array<double, 2>{1, 4}, "Remap a raw component across saved frames");
    require(ccxvis::prepareBatchSequence(document, jobs[2]).frames.front().frame == 3,
            "Resolve last to the final saved frame");
    auto job = jobs[1];
    job.component = "magnitude";
    job.view.range = std::array{0., 10.};
    require(ccxvis::prepareBatchSequence(document, job).range == *job.view.range, "Use a fixed user range");
    job.last = 3;
    reject([&] { ccxvis::prepareBatchSequence(document, job); }, "Frame 3 is missing");
    job.field = "NDTEMP";
    job.component = "T";
    reject([&] { ccxvis::prepareBatchSequence(document, job); }, "Frame 3 has no usable displacements");
    job.view.deformationScale.reset();
    job.last = 4;
    reject([&] { ccxvis::prepareBatchSequence(document, job); }, "starting analysis series");
    job.last = 5;
    reject([&] { ccxvis::prepareBatchSequence(document, job); }, "outside the 4 saved frames");
    job.last = 2;
    job.field = "BLANK";
    job.component = "B";
    reject([&] { ccxvis::prepareBatchSequence(document, job); }, "No finite scalar values");
    job.field = "NDTEMP";
    job.component = "T";
    job.view.range.reset();
    require(ccxvis::prepareBatchSequence(document, job).range == std::array<double, 2>{11, 24},
            "Compute one range from all requested movie frames");
}

struct ProcessResult {
    int code;
    QByteArray output;
    QByteArray errors;
};

ProcessResult run(const QString& program, const QStringList& arguments,
                  const QProcessEnvironment& environment = QProcessEnvironment::systemEnvironment(),
                  const QByteArray& input = {})
{
    QProcess child;
    child.setWorkingDirectory(QDir::tempPath());
    child.setProcessEnvironment(environment);
    child.start(program, arguments);
    require(child.waitForStarted(), "Could not start " + program);
    if (!input.isEmpty()) require(child.write(input) == input.size(), "Could not send menu input");
    child.closeWriteChannel();
    require(child.waitForFinished(30000), "Could not finish " + program);
    const auto errors = child.readAllStandardError();
    require(child.exitStatus() == QProcess::NormalExit, "Process crashed: " + QString::fromUtf8(errors));
    return {child.exitCode(), child.readAllStandardOutput(), errors};
}

void cli(const QString& ccxvis, const QTemporaryDir& temp, const QString& manifest)
{
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.remove("DISPLAY");
    environment.remove("WAYLAND_DISPLAY");
    environment.remove("QT_QPA_PLATFORM");
    const auto help = run(ccxvis, {"--help"}, environment);
    require(help.code == 0 && help.output.contains("--batch-menu") && help.output.contains("--batch-help"),
            "General help lists the Batch commands without a display");
    const auto batchHelp = run(ccxvis, {"--batch", "--help"}, environment);
    require(batchHelp.code == 0 && batchHelp.output.contains("frames.first") && batchHelp.output.contains("docs/batch.md") &&
            run(ccxvis, {"--batch-help"}, environment).output == batchHelp.output,
            "Batch help explains usage without opening the display or a manifest");
    const auto menu = run(ccxvis, {"--batch-menu"}, environment, "9\n2\n0\n");
    require(menu.code == 0 && menu.output.contains("Run a JSON manifest") &&
            menu.output.contains("Choose 1, 2, or 0") && menu.output.contains(batchHelp.output),
            "The terminal menu handles invalid choices, shows help, and quits");
    require(run(ccxvis, {"--batch-menu"}, environment).code == 0, "End of input closes the Batch menu");
    require(run(ccxvis, {"--batch-menu", "--batch", manifest}, environment).code == 2,
            "The Batch menu and direct execution are mutually exclusive");
    require(run(ccxvis, {"--batch"}, environment).code == 2, "Missing manifest argument returns 2 without a display");
    require(run(ccxvis, {"--batch", manifest, "results.frd"}, environment).code == 2,
            "Reject positional results alongside a manifest");
    write(manifest, R"({"version":2,"jobs":[]})");
    require(run(ccxvis, {"--batch", manifest}, environment).code == 2, "Invalid manifest returns 2 without a display");

    const auto old = temp.filePath("existing.png");
    write(old, "existing content");
    write(manifest, R"({"version":1,"jobs":[
        {"input":"results.frd","field":"NDTEMP","component":"T","frame":1,"output":"existing.png"},
        {"input":"results.frd","field":"OTHER","component":"A","frame":1,"output":"missing.png"},
        {"input":"results.frd","field":"NDTEMP","component":"T","frame":2,"output":"font.png",
         "view":{"legend_font":"unavailable.ttf"}}
    ]})");
    const auto result = run(ccxvis, {"--batch", manifest}, environment);
    require(result.code == 1 && result.output.contains("0 succeeded, 3 failed") &&
            result.errors.contains("Output already exists") && result.errors.contains("no OTHER component") &&
            result.errors.contains("Could not load legend font"), "Report and continue individual failures");
    QFile existing(old);
    require(existing.open(QIODevice::ReadOnly) && existing.readAll() == "existing content" &&
            !QFileInfo::exists(temp.filePath("missing.png")) && !QFileInfo::exists(temp.filePath("font.png")),
            "Failed jobs leave destinations intact");

    const auto spaced = temp.filePath("menu jobs.json");
    require(QFile::copy(manifest, spaced), "Create a manifest with a space in its name");
    const auto launched = run(ccxvis, {"--batch-menu"}, environment, "1\n" + QFile::encodeName(spaced) + "\n");
    require(launched.code == result.code && launched.output.contains("Manifest path") &&
            launched.output.contains("0 succeeded, 3 failed") && launched.errors.contains("no OTHER component"),
            "The Batch menu runs the selected manifest and returns the batch status");

    write(manifest, R"({"version":1,"jobs":[
        {"input":"results.frd","field":"OTHER","component":"T","frame":1,"output":"no-display.png"}
    ]})");
    environment.insert("DISPLAY", "invalid-display");
    const auto unavailable = run(ccxvis, {"--batch", manifest}, environment);
    require(unavailable.code == 1 && unavailable.errors.contains("no OTHER component") &&
            unavailable.output.contains("0 succeeded, 1 failed") && !QFileInfo::exists(temp.filePath("no-display.png")),
            "An unavailable display returns an ordinary job failure");
}

void render(const QString& ccxvis, const QTemporaryDir& temp, const QString& manifest)
{
    write(manifest, R"({"version":1,"view":{"size":[480,320],"camera":"top","colormap":"viridis",
        "color_steps":8,"background":255},"jobs":[
        {"input":"results.frd","field":"NDTEMP","component":"T","frame":1,"output":"output/first.png"},
        {"input":"results.frd","field":"NDTEMP","component":"T","frames":{"first":1,"last":2},
         "output":"output/failed.mp4"},
        {"input":"results.frd","field":"NDTEMP","component":"T","frame":2,"output":"output/second.png",
         "view":{"size":[500,340],"background":32,"deformation_scale":0.5}}
    ]})");
    const auto stub = temp.filePath("ffmpeg");
    write(stub, "#!/bin/sh\necho 'encoder failed deliberately' >&2\nprintf partial > encoded.mp4\nexit 1\n");
    require(QFile::setPermissions(stub, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner),
            "Make the encoder stub executable");
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert("PATH", temp.path());
    environment.insert("QT_SCALE_FACTOR", "1");
    const auto result = run(ccxvis, {"--batch", manifest}, environment);
    require(result.code == 1 && result.output.contains("2 succeeded, 1 failed") &&
            result.errors.contains("encoder failed deliberately"), "Batch rendering failed: " + QString::fromUtf8(result.errors));
    const QImage first(temp.filePath("output/first.png")), second(temp.filePath("output/second.png"));
    require(first.size() == QSize(480, 320) && second.size() == QSize(500, 340), "PNG dimensions match each job");
    require(first.pixelColor(0, 0) == QColor(255, 255, 255) &&
            second.pixelColor(0, 0) == QColor(32, 32, 32), "Apply both background settings");
    bool foundBands = false;
    for (int x = first.width() * 83 / 100; x < first.width() * 99 / 100 && !foundBands; ++x) {
        QSet<QRgb> bands;
        for (int y = 44; y + 4 < 280; ++y) {
            const auto c = first.pixelColor(x, y);
            const auto separation = std::max({c.red(), c.green(), c.blue()}) - std::min({c.red(), c.green(), c.blue()});
            if (separation > 30 && first.pixelColor(x, y + 4) == c) bands.insert(c.rgb());
        }
        foundBands = bands.size() == 8;
    }
    require(foundBands, "The Viridis legend has eight discrete color bands");
    require(QDir(temp.filePath("output")).entryList(QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot) ==
            QStringList{"first.png", "second.png"}, "Only completed outputs remain after encoder failure");
}

int movie(const QString& ccxvis, const QTemporaryDir& temp, const QString& manifest)
{
    const auto encoder = QStandardPaths::findExecutable("ffmpeg");
    const auto probe = QStandardPaths::findExecutable("ffprobe");
    if (encoder.isEmpty() || probe.isEmpty() || run(encoder, {"-version"}).code != 0 ||
        run(probe, {"-version"}).code != 0) {
        std::cout << "This test requires working ffmpeg and ffprobe executables.\n";
        return 77;
    }
    write(manifest, R"({"version":1,"view":{"size":[481,321],"camera":"top","colormap":"viridis",
        "color_steps":8,"deformation_scale":0.2},"jobs":[
        {"input":"results.frd","field":"NDTEMP","component":"T","frames":{"first":1,"last":2},
         "fps":14,"output":"movie.mp4"}
    ]})");
    const auto result = run(ccxvis, {"--batch", manifest});
    require(result.code == 0 && result.output.contains("1 succeeded, 0 failed"),
            "Movie export failed: " + QString::fromUtf8(result.errors));
    const auto video = run(probe, {"-v", "error", "-select_streams", "v:0", "-count_frames",
        "-show_entries", "stream=width,height,r_frame_rate,nb_read_frames,codec_name,pix_fmt",
        "-of", "default=noprint_wrappers=1", temp.filePath("movie.mp4")});
    require(video.code == 0 && video.output.contains("width=482\n") && video.output.contains("height=322\n") &&
            video.output.contains("r_frame_rate=14/1\n") && video.output.contains("nb_read_frames=2\n") &&
            video.output.contains("codec_name=h264\n") && video.output.contains("pix_fmt=yuv420p\n"),
            "Unexpected movie stream: " + QString::fromUtf8(video.output));
    return 0;
}

}

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        const auto arguments = application.arguments();
        require(arguments.size() >= 2, "Expected the ccxvis executable path");
        const auto ccxvis = arguments[1];
        const QTemporaryDir temp;
        require(temp.isValid(), "Create a temporary directory");
        const auto manifest = temp.filePath("jobs.json");
        writeFrd(temp.filePath("results.frd"));
        if (arguments.contains("--render"))
            render(ccxvis, temp, manifest);
        else if (arguments.contains("--movie"))
            return movie(ccxvis, temp, manifest);
        else {
            schema(temp, manifest);
            preflight(temp, manifest);
            cli(ccxvis, temp, manifest);
        }
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
