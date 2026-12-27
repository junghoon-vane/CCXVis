// SPDX-License-Identifier: GPL-2.0-only
#include "BatchRender.h"
#include "DesktopTheme.h"
#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QSurfaceFormat>
#include <QTextStream>
#include <QVTKOpenGLNativeWidget.h>

namespace {

constexpr auto applicationName = "CCXVis";
constexpr auto applicationVersion = CCXVIS_VERSION;

void configureCommand(QCommandLineParser& command)
{
    command.setApplicationDescription("Results visualization for CalculiX");
    command.addHelpOption();
    command.addVersionOption();
    command.addOption({"batch", "Export contours using a JSON manifest.", "jobs.json"});
    command.addOption({"batch-help", "Show Batch usage and manifest help."});
    command.addOption({"batch-menu", "Open the interactive Batch terminal menu."});
    command.addPositionalArgument("results", "FRD file to open", "[results.frd]");
}

bool needsTerminalParser(const QStringList& arguments)
{
    for (int index = 1; index < arguments.size(); ++index) {
        const auto& argument = arguments[index];
        if (argument == "--") break;
        const auto option = argument.section('=', 0, 0);
        if (option == "--batch" || option == "--batch-help" || option == "--batch-menu") return true;
    }
    if (arguments.size() != 2) return false;
    const auto& option = arguments.at(1);
    return option == "--help" || option == "-h" || option == "--version" || option == "-v";
}

void printBatchHelp(QTextStream& output)
{
    output << R"(CCXVis Batch

  ccxvis --batch jobs.json   Export contour PNGs and MP4s from a manifest.
  ccxvis --batch-menu       Open the terminal menu.
  ccxvis --batch --help     Show this help (also --batch-help).

Use a JSON object with "version": 1, a nonempty "jobs" array, and an
optional "view" object. Each job needs input, output, field, and component.
Use the exact FRD names, such as NDTEMP and T, or a derived component
such as mises for STRESS. Relative file paths start at the manifest folder.

Derived components depend on the available channels.
  Vector       magnitude
  Tensor       principal_max, principal_mid, principal_min
  Stress       mises, max_shear, tresca, mean, triaxiality, safety_factor
  Contact      positive_pressure, slip, contact_shear
For safety_factor, set a positive job "yield_strength" in stress units.

PNG   Specify frame as a one-based ordinal or "last".
MP4   Specify frames.first and frames.last for an inclusive span of at least
      two frames in one analysis series. The last endpoint can be "last".
      Optional fps is 1 to 120 and defaults to 12.

A job's view overrides the shared settings. For example, set "color_steps"
to 8 for discrete contours or "range" to [300, 600] for fixed limits.
Existing outputs are preserved. Jobs continue after individual failures.

Rendering requires a working OpenGL display. MP4 also needs ffmpeg on PATH.
Exit status is 0 for success, 1 for a job failure, or 2 for invalid arguments
or an invalid manifest.

See docs/batch.md or the installed CCXVis documentation for a complete
example, view settings, and troubleshooting.
)";
}

QString selectBatchManifest(QTextStream& input, QTextStream& output)
{
    for (;;) {
        output << "\nCCXVis Batch\n"
                  "  1  Run a JSON manifest\n"
                  "  2  Show Batch help\n"
                  "  0  Quit\n"
                  "Choice: ";
        output.flush();

        const auto line = input.readLine();
        if (line.isNull()) return {};
        const auto choice = line.trimmed();
        if (choice == "0") return {};
        if (choice == "1") {
            output << "Manifest path: ";
            output.flush();
            const auto path = input.readLine();
            if (path.isNull()) return {};
            const auto manifest = path.trimmed();
            if (!manifest.isEmpty()) return manifest;
            output << "Enter a manifest path to run a batch.\n";
        } else if (choice == "2") {
            output << '\n';
            printBatchHelp(output);
        } else {
            output << "Choose 1, 2, or 0.\n";
        }
    }
}

void configureBatchPlatform()
{
    auto platforms = qgetenv("QT_QPA_PLATFORM");
    if (!platforms.isEmpty()) {
        platforms += ';';
    } else {
        if (!qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) platforms += "wayland;";
        if (!qEnvironmentVariableIsEmpty("DISPLAY")) platforms += "xcb;";
    }
    // If the display connection fails, let jobs report that the OpenGL viewport is unavailable.
    qputenv("QT_QPA_PLATFORM", platforms + "offscreen");
}

}

int main(int argc, char** argv)
{
    QCommandLineParser command;
    configureCommand(command);
    QStringList arguments;
    for (int index = 0; index < argc; ++index) arguments << QString::fromLocal8Bit(argv[index]);
    if (arguments.size() == 3 && arguments.at(1) == "--batch" &&
        (arguments.at(2) == "--help" || arguments.at(2) == "-h")) {
        arguments[1] = "--batch-help";
        arguments.removeLast();
    }

    std::vector<ccxvis::BatchJob> jobs;
    if (needsTerminalParser(arguments)) {
        // Handle terminal commands before opening Qt's display connection.
        QTextStream output(stdout);
        QTextStream errors(stderr);
        if (!command.parse(arguments)) {
            errors << "CCXVis. " << command.errorText() << "\nRun ccxvis --batch --help for Batch usage.\n";
            return 2;
        }
        const bool batch = command.isSet("batch");
        const bool menu = command.isSet("batch-menu");
        const bool help = command.isSet("batch-help");
        if (command.isSet("version") || (command.isSet("help") && !(batch || menu || help))) {
            QCoreApplication application(argc, argv);
            application.setApplicationName(applicationName);
            application.setApplicationVersion(applicationVersion);
            command.process(application);
            return 0;
        }
        if (!command.positionalArguments().isEmpty() ||
            static_cast<int>(batch) + static_cast<int>(menu) + static_cast<int>(help) != 1) {
            errors << "Choose one Batch command. Run ccxvis --batch --help for Batch usage.\n";
            return 2;
        }
        if (help || command.isSet("help")) {
            printBatchHelp(output);
            return 0;
        }

        QString manifest;
        if (menu) {
            QTextStream input(stdin);
            manifest = selectBatchManifest(input, output);
            if (manifest.isEmpty()) return 0;
        } else {
            const auto manifests = command.values("batch");
            if (manifests.size() != 1 || manifests.first().isEmpty()) {
                errors << "Usage: ccxvis --batch jobs.json\n";
                return 2;
            }
            manifest = manifests.first();
        }
        try {
            jobs = ccxvis::loadBatchJobs(manifest);
        } catch (const std::exception& error) {
            errors << "Invalid batch manifest. " << QString::fromUtf8(error.what()) << '\n';
            return 2;
        }
        configureBatchPlatform();
    }

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication application(argc, argv);
    application.setApplicationName(applicationName);
    application.setApplicationVersion(applicationVersion);
    if (!jobs.empty()) return ccxvis::runBatch(jobs);

    ccxvis::applyDesktopTheme(application);
    command.process(application);
    if (command.positionalArguments().size() > 1) command.showHelp(1);

    MainWindow window;
    window.show();
    if (!command.positionalArguments().isEmpty())
        window.openFile(command.positionalArguments().first());
    return application.exec();
}
