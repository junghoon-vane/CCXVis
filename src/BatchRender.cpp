// SPDX-License-Identifier: GPL-2.0-only
#include "BatchRender.h"
#include "ContourPresentation.h"
#include "MovieExport.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QRawFont>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>

#include <filesystem>
#include <stdexcept>

namespace ccxvis {
namespace {

[[noreturn]] void failed(const QString& message)
{
    throw std::runtime_error(message.toStdString());
}

void capture(Viewport& viewport, FrdDocument& document, const BatchJob& job,
             const BatchSequence& sequence, int index, const QString& path, const QString& label = {})
{
    const auto frame = sequence.frames.at(index);
    auto values = readBatchFrame(document, frame, job.view.deformationScale.has_value());
    if (job.view.deformationScale) {
        std::vector<Point> positions;
        if (!deformPositions(document.mesh(), values.displacements, *job.view.deformationScale, &positions))
            failed(QString("Frame %1 has no usable displacements at the requested scale").arg(frame.frame + 1));
        viewport.setPositions(positions);
    }
    if (index == 0) viewport.view(job.view.camera);
    const auto& dataset = document.datasets()[frame.dataset];
    viewport.setResult(values.scalars, fieldName(dataset.field) + " · " + componentName(dataset, frame.component),
                       sequence.range);
    if (!label.isEmpty()) viewport.setAnimationLabel(label);

    if (!viewport.isValid()) failed("The OpenGL viewport is unavailable");
    if (viewport.saveImage(path, job.view.size) != job.view.size)
        failed(QString("Could not capture frame %1 at the requested size").arg(frame.frame + 1));
}

void render(const BatchJob& job, FrdDocument& document, const BatchSequence& sequence,
            const QString& staged, const QString& encoder)
{
    Viewport viewport;
    viewport.setWindowTitle("CCXVis batch export");
    viewport.setAttribute(Qt::WA_ShowWithoutActivating);
    viewport.setAttribute(Qt::WA_QuitOnClose, false);
    viewport.setWindowFlag(Qt::WindowTransparentForInput);
    viewport.setFixedSize(job.view.size);
    viewport.setMesh(document.mesh());
    viewport.setOrthogonal(job.view.orthographic);
    viewport.setVisualization(job.view.visualization);
    viewport.setColorMap(job.view.colormap);
    viewport.setColorSteps(job.view.colorSteps);
    viewport.setBackgroundShade(job.view.background);
    viewport.setLegendFontFile(job.view.legendFont);
    viewport.setLegendFontSize(job.view.legendSize);
    viewport.setSection(job.view.section);
    viewport.show();
    QApplication::processEvents();
    if (!viewport.isValid())
        failed("Could not initialize the OpenGL viewport. Use an OpenGL-capable desktop or virtual X display.");

    if (!job.movie) {
        capture(viewport, document, job, sequence, 0, staged);
        return;
    }

    const auto count = static_cast<int>(sequence.frames.size());
    const auto labels = frameLabels(document.frames());
    MovieExport movie;
    movie.prepare(staged, count, job.fps);
    for (int index = 0; index < count; ++index)
        capture(viewport, document, job, sequence, index, movie.framePath(index), labels.at(sequence.frames[index].frame));
    viewport.hide();

    QEventLoop wait;
    std::optional<MovieExport::Outcome> outcome;
    QString detail;
    movie.onFinished = [&](MovieExport::Outcome result, const QString& message) {
        outcome = result;
        detail = message;
        wait.quit();
    };
    movie.encode(encoder);
    if (!outcome) wait.exec();
    if (outcome != MovieExport::Outcome::Saved)
        failed(detail.isEmpty() ? "MP4 encoding did not complete" : detail);
}

void runJob(const BatchJob& job)
{
    const QFileInfo destination(job.output);
    if (destination.exists() || destination.isSymLink())
        failed("Output already exists");
    if (!job.view.legendFont.isEmpty()) {
        const QFileInfo font(job.view.legendFont);
        if (!font.isFile() || !font.isReadable() ||
            !QRawFont(job.view.legendFont, job.view.legendSize).isValid())
            failed("Could not load legend font " + job.view.legendFont);
    }
    auto document = FrdDocument::open(QFile::encodeName(job.input).constData());
    const auto sequence = prepareBatchSequence(document, job);
    const auto encoder = job.movie ? QStandardPaths::findExecutable("ffmpeg") : QString{};
    if (job.movie && encoder.isEmpty()) failed("MP4 export requires ffmpeg on PATH");

    const auto parent = destination.absolutePath();
    if (!QDir().mkpath(parent)) failed("Could not create output directory " + parent);
    QTemporaryDir staging(QDir(parent).filePath(".ccxvis-batch-XXXXXX"));
    if (!staging.isValid()) failed("Could not create temporary space beside the output");
    const auto staged = staging.filePath(job.movie ? "contour.mp4" : "contour.png");
    render(job, document, sequence, staged, encoder);

    // Atomically add the final path only if it is still free. Staging owns the original name.
    std::error_code error;
    std::filesystem::create_hard_link(QFile::encodeName(staged).constData(),
                                      QFile::encodeName(job.output).constData(), error);
    if (error) failed("Could not publish output (" + QString::fromLocal8Bit(error.message().c_str()) + ")");
}
}

int runBatch(const std::vector<BatchJob>& jobs)
{
    QTextStream output(stdout);
    QTextStream errors(stderr);
    std::size_t succeeded = 0;
    for (std::size_t index = 0; index < jobs.size(); ++index) {
        const auto& job = jobs[index];
        output << "Job " << index + 1 << " of " << jobs.size() << "  " << job.input << " -> " << job.output << '\n';
        output.flush();
        try {
            runJob(job);
            ++succeeded;
            output << "Saved " << job.output << '\n';
            output.flush();
        } catch (const std::exception& error) {
            errors << "Job " << index + 1 << " failed. " << QString::fromUtf8(error.what()) << '\n';
            errors.flush();
        }
    }
    output << "Batch complete. " << succeeded << " succeeded, " << jobs.size() - succeeded << " failed.\n";
    return succeeded == jobs.size() ? 0 : 1;
}

}
