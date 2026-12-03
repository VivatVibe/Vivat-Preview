#include "cli.h"
#include "backend.h"
#include "imageops.h"
#include "inspector.h"
#include "pdfdocument.h"
#include "presetstore.h"
#include "printrenderer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTextStream>
#include <QUuid>

namespace {

void printJson(const QJsonObject &obj, bool toStderr = false) {
    QTextStream out(toStderr ? stderr : stdout);
    out << QJsonDocument(obj).toJson(QJsonDocument::Compact) << '\n';
}

void printError(const QString &message, bool json) {
    if (json) {
        printJson({{"ok", false}, {"error", message}}, true);
    } else {
        QTextStream err(stderr);
        err << "omarchy-preview: " << message << '\n';
    }
}

void printUsage() {
    QTextStream out(stdout);
    out << "Usage:\n"
        << "  omarchy-preview [open] [file ...]               Open images or PDFs in the viewer\n"
        << "  omarchy-preview printers [--json]               List CUPS printers\n"
        << "  omarchy-preview presets [--json]                List print presets\n"
        << "  omarchy-preview inspect <file> [--json]         Show image/PDF dimensions, pages, and EXIF\n"
        << "  omarchy-preview search <pdf> <query> [--case-sensitive] [--pages <range>] [--json]\n"
        << "                                                  Search text inside a PDF document\n"
        << "  omarchy-preview text <pdf> [--pages <range>] [--json]\n"
        << "                                                  Extract text from PDF pages\n"
        << "  omarchy-preview outline <pdf> [--json]          List PDF table of contents (bookmarks)\n"
        << "  omarchy-preview export <file ...> -o <out> [options] [--json]\n"
        << "                                                  Export images/PDFs (PNG/JPG/WebP/TIFF/BMP/PDF)\n"
        << "  omarchy-preview print <file ...> [--printer NAME] [--preset NAME] [--copies N] [options] [--json]\n"
        << "                                                  Print image(s) or PDF pages via CUPS\n"
        << "  omarchy-preview skill install                   Install the Omarchy Preview agent skill\n"
        << "\n"
        << "Edit & export options:\n"
        << "  --format png|jpg|webp|tiff|bmp|pdf   Output format (defaults from -o extension)\n"
        << "  --quality <10-100>                   JPEG/WebP quality (default: 90)\n"
        << "  --pages <range>                      1-based page range (e.g. 1-3,5)\n"
        << "  --crop <x,y,w,h>                     Crop rectangle in pixels\n"
        << "  --resize <WxH>                       Resize target in pixels\n"
        << "  --rotate <0|90|180|270>              Rotate clockwise\n"
        << "  --exposure <-1.0..1.0>               Exposure adjustment\n"
        << "  --contrast <-1.0..1.0>               Contrast adjustment\n"
        << "  --saturation <-1.0..1.0>             Saturation adjustment\n"
        << "  --brightness <-1.0..1.0>             Brightness adjustment\n"
        << "  --auto-levels                        Auto-balance brightness and contrast\n"
        << "\n"
        << "Print layout options:\n"
        << "  --preset <name-or-id>                Load a saved or built-in print preset\n"
        << "  --paper a4|letter|4x6|5x7|a5|a3|legal|<W>x<H>mm|<custom-name>\n"
        << "  --orientation auto|portrait|landscape\n"
        << "  --fit fit|fill|scale\n"
        << "  --scale <10-200>\n"
        << "  --margins standard|narrow|borderless\n"
        << "  --per-page 1|2|4|6|9|12|16           Images per sheet\n"
        << "  --cut-guides                         Draw dashed trim guides\n"
        << "  --grayscale\n";
}

bool queryPrintersSync(QStringList &printers, QString &defaultPrinter, QString &error) {
    const QString lpstat = QStandardPaths::findExecutable("lpstat");
    if (lpstat.isEmpty()) {
        error = "CUPS (lpstat) is not installed.";
        return false;
    }

    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");
    proc.setProcessEnvironment(env);
    proc.start(lpstat, {"-p", "-d"});
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        error = "Timed out querying CUPS printers.";
        return false;
    }

    Backend::parseLpstatOutput(QString::fromUtf8(proc.readAllStandardOutput()), printers, defaultPrinter);
    if (printers.isEmpty() && proc.exitCode() != 0) {
        const QString errText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
        error = errText.isEmpty() ? "CUPS is not responding." : errText;
        return false;
    }
    return true;
}

struct CliJobOptions {
    PrintSettings print;
    EditState edit;
    bool autoLevels = false;
    QString format;
    int quality = 90;
    QString pageRange;
    QString outputPath;
    QString printerName;
    bool json = false;
    QStringList positionals;
};

bool parseDoubleRange(const QString &text, double lo, double hi, double &out, const QString &flag, QString &error) {
    bool ok = false;
    const double val = text.toDouble(&ok);
    if (!ok || val < lo || val > hi) {
        error = QString("%1 must be between %2 and %3.").arg(flag).arg(lo).arg(hi);
        return false;
    }
    out = val;
    return true;
}

bool parseJobOptions(const QStringList &args, CliJobOptions &opts, QString &error) {
    // Pre-scan for --preset so explicit CLI flags always override preset values.
    for (int i = 0; i + 1 < args.size(); ++i) {
        if (args.at(i) == "--preset") {
            PresetStore store;
            PrintPreset found;
            if (!store.findByNameOrId(args.at(i + 1), found)) {
                error = "Unknown preset: " + args.at(i + 1);
                return false;
            }
            opts.print = found.settings;
            if (!found.printer.isEmpty())
                opts.printerName = found.printer;
            break;
        }
    }

    for (int i = 0; i < args.size(); ++i) {
        const QString &arg = args.at(i);
        auto requireValue = [&](QString &dest) -> bool {
            if (i + 1 >= args.size()) {
                error = "Missing value for " + arg;
                return false;
            }
            dest = args.at(++i);
            return true;
        };

        if (arg == "--json") {
            opts.json = true;
        } else if (arg == "--preset") {
            QString ignored;
            if (!requireValue(ignored)) return false;
        } else if (arg == "--grayscale") {
            opts.print.grayscale = true;
        } else if (arg == "--cut-guides") {
            opts.print.cutGuides = true;
        } else if (arg == "--auto-levels") {
            opts.autoLevels = true;
        } else if (arg == "-o" || arg == "--output") {
            if (!requireValue(opts.outputPath)) return false;
        } else if (arg == "--printer" || arg == "-d") {
            if (!requireValue(opts.printerName)) return false;
        } else if (arg == "--pages") {
            if (!requireValue(opts.pageRange)) return false;
        } else if (arg == "--format") {
            QString v;
            if (!requireValue(v)) return false;
            opts.format = ImageOps::normalizedFormat(v);
        } else if (arg == "--quality") {
            QString v;
            if (!requireValue(v)) return false;
            bool ok = false;
            const int q = v.toInt(&ok);
            if (!ok || q < 10 || q > 100) {
                error = "Quality must be between 10 and 100.";
                return false;
            }
            opts.quality = q;
        } else if (arg == "--crop") {
            QString v;
            if (!requireValue(v)) return false;
            const QStringList parts = v.split(',');
            if (parts.size() != 4) {
                error = "Crop must be x,y,w,h.";
                return false;
            }
            bool ok1 = false, ok2 = false, ok3 = false, ok4 = false;
            const QRect rect(parts[0].toInt(&ok1), parts[1].toInt(&ok2), parts[2].toInt(&ok3), parts[3].toInt(&ok4));
            if (!ok1 || !ok2 || !ok3 || !ok4 || rect.width() <= 0 || rect.height() <= 0) {
                error = "Invalid crop rectangle.";
                return false;
            }
            opts.edit.cropRect = rect;
        } else if (arg == "--resize") {
            QString v;
            if (!requireValue(v)) return false;
            const QStringList parts = v.toLower().split('x');
            if (parts.size() != 2) {
                error = "Resize must be WxH (for example 1280x720).";
                return false;
            }
            bool ok1 = false, ok2 = false;
            const QSize sz(parts[0].toInt(&ok1), parts[1].toInt(&ok2));
            if (!ok1 || !ok2 || sz.width() <= 0 || sz.height() <= 0) {
                error = "Invalid resize dimensions.";
                return false;
            }
            opts.edit.resizeTarget = sz;
        } else if (arg == "--exposure") {
            QString v;
            if (!requireValue(v) || !parseDoubleRange(v, -1.0, 1.0, opts.edit.color.exposure, arg, error)) return false;
        } else if (arg == "--contrast") {
            QString v;
            if (!requireValue(v) || !parseDoubleRange(v, -1.0, 1.0, opts.edit.color.contrast, arg, error)) return false;
        } else if (arg == "--saturation") {
            QString v;
            if (!requireValue(v) || !parseDoubleRange(v, -1.0, 1.0, opts.edit.color.saturation, arg, error)) return false;
        } else if (arg == "--brightness") {
            QString v;
            if (!requireValue(v) || !parseDoubleRange(v, -1.0, 1.0, opts.edit.color.brightness, arg, error)) return false;
        } else if (arg == "--paper") {
            QString v;
            if (!requireValue(v)) return false;
            double wMm = 0.0, hMm = 0.0;
            CustomPaperSize savedCustom;
            PresetStore store;
            if (PrintRenderer::parseCustomPaperDimensions(v, wMm, hMm)) {
                opts.print.paperSize = "custom:cli";
                opts.print.customPaperWidthMm = wMm;
                opts.print.customPaperHeightMm = hMm;
            } else if (store.findCustomPaperByNameOrId(v, savedCustom)) {
                opts.print.paperSize = savedCustom.id;
                opts.print.customPaperWidthMm = savedCustom.widthMm;
                opts.print.customPaperHeightMm = savedCustom.heightMm;
            } else {
                opts.print.paperSize = PrintRenderer::paperSpec(v).id;
                opts.print.customPaperWidthMm = 0.0;
                opts.print.customPaperHeightMm = 0.0;
            }
        } else if (arg == "--orientation") {
            QString v;
            if (!requireValue(v)) return false;
            opts.print.orientation = (v == "portrait" || v == "landscape") ? v : "auto";
        } else if (arg == "--fit") {
            QString v;
            if (!requireValue(v)) return false;
            opts.print.scaleMode = (v == "fill" || v == "scale") ? v : "fit";
        } else if (arg == "--scale") {
            QString v;
            if (!requireValue(v)) return false;
            bool ok = false;
            const int pct = v.toInt(&ok);
            if (!ok || pct < 10 || pct > 200) {
                error = "Scale must be between 10 and 200.";
                return false;
            }
            opts.print.scaleMode = "scale";
            opts.print.scalePercent = pct;
        } else if (arg == "--margins") {
            QString v;
            if (!requireValue(v)) return false;
            opts.print.marginMode = (v == "narrow" || v == "borderless") ? v : "standard";
        } else if (arg == "--per-page") {
            QString v;
            if (!requireValue(v)) return false;
            bool ok = false;
            const int n = v.toInt(&ok);
            if (!ok || (n != 1 && n != 2 && n != 4 && n != 6 && n != 9 && n != 12 && n != 16)) {
                error = "Per-page must be 1, 2, 4, 6, 9, 12, or 16.";
                return false;
            }
            opts.print.perPage = n;
        } else if (arg == "--copies" || arg == "-n") {
            QString v;
            if (!requireValue(v)) return false;
            bool ok = false;
            const int n = v.toInt(&ok);
            if (!ok || n < 1 || n > 99) {
                error = "Copies must be between 1 and 99.";
                return false;
            }
            opts.print.copies = n;
        } else if (arg == "--rotate") {
            QString v;
            if (!requireValue(v)) return false;
            bool ok = false;
            const int deg = v.toInt(&ok);
            if (!ok || (deg % 90) != 0) {
                error = "Rotation must be a multiple of 90 degrees.";
                return false;
            }
            opts.edit.rotation = ((deg % 360) + 360) % 360;
        } else if (arg.startsWith('-')) {
            error = "Unknown option: " + arg;
            return false;
        } else {
            opts.positionals.append(arg);
        }
    }
    return true;
}

int installSkill(bool json) {
    QFile bundled(":/skill/SKILL.md");
    if (!bundled.open(QIODevice::ReadOnly)) {
        printError("Bundled skill file is missing.", json);
        return 1;
    }
    const QByteArray data = bundled.readAll();

    const QString destDir = QDir::homePath() + "/.agents/skills/omarchy-preview";
    if (!QDir().mkpath(destDir)) {
        printError("Could not create " + destDir, json);
        return 1;
    }

    const QString destPath = destDir + "/SKILL.md";
    const QString tmpPath = destDir + "/.SKILL.md.tmp";
    QFile out(tmpPath);
    if (!out.open(QIODevice::WriteOnly) || out.write(data) != data.size()) {
        QFile::remove(tmpPath);
        printError("Could not write " + destPath, json);
        return 1;
    }
    out.close();
    QFile::remove(destPath);
    if (!QFile::rename(tmpPath, destPath)) {
        QFile::remove(tmpPath);
        printError("Could not install " + destPath, json);
        return 1;
    }

    if (json) {
        printJson({{"ok", true}, {"path", destPath}});
    } else {
        QTextStream stream(stdout);
        stream << "Installed Omarchy Preview skill to " << destPath << '\n';
    }
    return 0;
}

} // namespace

namespace Cli {

bool isHeadlessCommand(int argc, char *argv[]) {
    if (argc < 2)
        return false;
    const QString cmd = QString::fromLocal8Bit(argv[1]);
    return cmd == "printers" || cmd == "presets" || cmd == "inspect" || cmd == "search" || cmd == "text" ||
           cmd == "outline" || cmd == "export" || cmd == "print" || cmd == "skill" ||
           cmd == "--help" || cmd == "-h" || cmd == "--version" || cmd == "-v";
}

std::optional<int> run(const QStringList &arguments, QStringList &guiFiles) {
    guiFiles.clear();
    if (arguments.size() <= 1)
        return std::nullopt;

    const QString cmd = arguments.at(1);
    const QStringList rest = arguments.mid(2);

    if (cmd == "--help" || cmd == "-h") {
        printUsage();
        return 0;
    }
    if (cmd == "--version" || cmd == "-v") {
        QTextStream out(stdout);
        out << "omarchy-preview 0.8.0\n";
        return 0;
    }
    if (cmd == "search") {
        bool json = false;
        bool caseSensitive = false;
        QString pageRange;
        QStringList pos;
        for (int i = 0; i < rest.size(); ++i) {
            const QString &arg = rest.at(i);
            if (arg == "--json") {
                json = true;
            } else if (arg == "--case-sensitive" || arg == "-s") {
                caseSensitive = true;
            } else if (arg == "--pages") {
                if (i + 1 >= rest.size()) {
                    printError("Missing value for --pages", json);
                    return 1;
                }
                pageRange = rest.at(++i);
            } else if (arg.startsWith('-')) {
                printError("Unknown option: " + arg, json);
                return 1;
            } else {
                pos.append(arg);
            }
        }
        if (pos.size() < 2) {
            printError("Usage: omarchy-preview search <pdf> <query> [--case-sensitive] [--pages <range>] [--json]", json);
            return 1;
        }
        const QString absPath = QFileInfo(pos.at(0)).absoluteFilePath();
        const QString query = pos.at(1);
        if (!PdfDocument::isPdfFile(absPath)) {
            printError("File is not a PDF: " + pos.at(0), json);
            return 1;
        }
        QString pdfErr;
        const int totalPages = PdfDocument::pageCount(absPath, &pdfErr);
        if (totalPages <= 0) {
            printError(pdfErr.isEmpty() ? ("Could not open PDF: " + pos.at(0)) : pdfErr, json);
            return 1;
        }
        bool rangeOk = false;
        const QVector<int> pageIndices = PdfDocument::parsePageRange(pageRange, totalPages, &rangeOk);
        if (!rangeOk) {
            printError("Invalid --pages range: " + pageRange, json);
            return 1;
        }

        QJsonArray matches;
        for (int p : pageIndices) {
            const QVector<QRectF> hits = PdfDocument::searchPageNormalized(absPath, p, query, caseSensitive);
            for (const QRectF &r : hits) {
                matches.append(QJsonObject{
                    {"page", p + 1},
                    {"x", r.x()},
                    {"y", r.y()},
                    {"width", r.width()},
                    {"height", r.height()}
                });
            }
        }

        if (json) {
            printJson({{"ok", true},
                       {"file", absPath},
                       {"query", query},
                       {"caseSensitive", caseSensitive},
                       {"totalMatches", static_cast<int>(matches.size())},
                       {"matches", matches}});
        } else {
            QTextStream out(stdout);
            out << matches.size() << " match(es) for \"" << query << "\" in " << QFileInfo(absPath).fileName() << '\n';
            for (const QJsonValue &v : matches) {
                const QJsonObject o = v.toObject();
                out << "  Page " << o.value("page").toInt() << '\n';
            }
        }
        return 0;
    }
    if (cmd == "text") {
        bool json = false;
        QString pageRange;
        QString target;
        for (int i = 0; i < rest.size(); ++i) {
            const QString &arg = rest.at(i);
            if (arg == "--json") {
                json = true;
            } else if (arg == "--pages") {
                if (i + 1 >= rest.size()) {
                    printError("Missing value for --pages", json);
                    return 1;
                }
                pageRange = rest.at(++i);
            } else if (arg.startsWith('-')) {
                printError("Unknown option: " + arg, json);
                return 1;
            } else if (target.isEmpty()) {
                target = arg;
            }
        }
        if (target.isEmpty()) {
            printError("Usage: omarchy-preview text <pdf> [--pages <range>] [--json]", json);
            return 1;
        }
        const QString absPath = QFileInfo(target).absoluteFilePath();
        if (!PdfDocument::isPdfFile(absPath)) {
            printError("File is not a PDF: " + target, json);
            return 1;
        }
        QString pdfErr;
        const int totalPages = PdfDocument::pageCount(absPath, &pdfErr);
        if (totalPages <= 0) {
            printError(pdfErr.isEmpty() ? ("Could not open PDF: " + target) : pdfErr, json);
            return 1;
        }
        bool rangeOk = false;
        const QVector<int> pageIndices = PdfDocument::parsePageRange(pageRange, totalPages, &rangeOk);
        if (!rangeOk) {
            printError("Invalid --pages range: " + pageRange, json);
            return 1;
        }

        QJsonArray pagesArr;
        QTextStream out(stdout);
        for (int idx = 0; idx < pageIndices.size(); ++idx) {
            const int p = pageIndices.at(idx);
            const QString txt = PdfDocument::extractPageText(absPath, p);
            if (json) {
                pagesArr.append(QJsonObject{{"page", p + 1}, {"text", txt}});
            } else {
                if (pageIndices.size() > 1)
                    out << "--- Page " << (p + 1) << " ---\n";
                out << txt << '\n';
            }
        }
        if (json)
            printJson({{"ok", true}, {"file", absPath}, {"pages", pagesArr}});
        return 0;
    }
    if (cmd == "outline") {
        bool json = false;
        QString target;
        for (const QString &arg : rest) {
            if (arg == "--json")
                json = true;
            else if (arg.startsWith('-')) {
                printError("Unknown option: " + arg, json);
                return 1;
            } else if (target.isEmpty()) {
                target = arg;
            }
        }
        if (target.isEmpty()) {
            printError("Usage: omarchy-preview outline <pdf> [--json]", json);
            return 1;
        }
        const QString absPath = QFileInfo(target).absoluteFilePath();
        if (!PdfDocument::isPdfFile(absPath)) {
            printError("File is not a PDF: " + target, json);
            return 1;
        }
        QString pdfErr;
        if (PdfDocument::pageCount(absPath, &pdfErr) <= 0) {
            printError(pdfErr.isEmpty() ? ("Could not open PDF: " + target) : pdfErr, json);
            return 1;
        }

        const QVector<PdfOutlineEntry> items = PdfDocument::readOutline(absPath);
        if (json) {
            QJsonArray arr;
            for (const PdfOutlineEntry &item : items) {
                arr.append(QJsonObject{
                    {"title", item.title},
                    {"depth", item.depth},
                    {"page", item.pageIndex >= 0 ? (item.pageIndex + 1) : 0},
                    {"hasChildren", item.hasChildren}
                });
            }
            printJson({{"ok", true}, {"file", absPath}, {"count", static_cast<int>(items.size())}, {"outline", arr}});
        } else {
            QTextStream out(stdout);
            if (items.isEmpty()) {
                out << "No table of contents.\n";
            } else {
                for (const PdfOutlineEntry &item : items) {
                    out << QString(item.depth * 2, ' ') << item.title;
                    if (item.pageIndex >= 0)
                        out << " (p. " << (item.pageIndex + 1) << ")";
                    out << '\n';
                }
            }
        }
        return 0;
    }
    if (cmd == "inspect") {
        const bool json = rest.contains("--json");
        QString target;
        for (const QString &arg : rest) {
            if (!arg.startsWith('-')) {
                target = arg;
                break;
            }
        }
        if (target.isEmpty()) {
            printError("Specify an image or PDF file to inspect.", json);
            return 1;
        }
        const QString absTarget = QFileInfo(target).absoluteFilePath();
        QImage loaded;
        int pdfPageIndex = -1;
        if (PdfDocument::isPdfFile(absTarget)) {
            QString pdfErr;
            loaded = PdfDocument::renderPage(absTarget, 0, 150.0, &pdfErr);
            if (loaded.isNull()) {
                printError(pdfErr.isEmpty() ? ("Could not read PDF: " + target) : pdfErr, json);
                return 1;
            }
            pdfPageIndex = 0;
        } else {
            QImageReader reader(absTarget);
            reader.setAutoTransform(true);
            loaded = reader.read();
            if (loaded.isNull()) {
                printError("Could not read image: " + reader.errorString(), json);
                return 1;
            }
        }
        const QVariantMap meta = Inspector::readMetadata(absTarget, loaded, pdfPageIndex);
        if (json) {
            QJsonObject obj = QJsonObject::fromVariantMap(meta);
            obj.insert("ok", true);
            printJson(obj);
        } else {
            QTextStream out(stdout);
            out << meta.value("fileName").toString() << " (" << meta.value("format").toString() << ")\n";
            if (meta.value("isPdf").toBool()) {
                out << "Pages: " << meta.value("pdfPageCount").toInt() << '\n';
                out << "Page Size: " << QString::number(meta.value("printWidthMm").toDouble(), 'f', 1)
                    << " x " << QString::number(meta.value("printHeightMm").toDouble(), 'f', 1) << " mm\n";
                if (meta.contains("pdfTitle")) out << "Title: " << meta.value("pdfTitle").toString() << '\n';
                if (meta.contains("pdfAuthor")) out << "Author: " << meta.value("pdfAuthor").toString() << '\n';
                if (meta.contains("pdfProducer")) out << "Producer: " << meta.value("pdfProducer").toString() << '\n';
            } else {
                out << "Dimensions: " << meta.value("width").toInt() << " x " << meta.value("height").toInt() << " px\n";
                out << "Print @ 300 DPI: " << QString::number(meta.value("printWidthMm").toDouble(), 'f', 1)
                    << " x " << QString::number(meta.value("printHeightMm").toDouble(), 'f', 1) << " mm\n";
                if (meta.value("hasExif").toBool()) {
                    if (meta.contains("camera")) out << "Camera: " << meta.value("camera").toString() << '\n';
                    if (meta.contains("dateTaken")) out << "Date Taken: " << meta.value("dateTaken").toString() << '\n';
                    if (meta.contains("exposureTime")) out << "Exposure: " << meta.value("exposureTime").toString() << '\n';
                    if (meta.contains("aperture")) out << "Aperture: " << meta.value("aperture").toString() << '\n';
                    if (meta.contains("iso")) out << "ISO: " << meta.value("iso").toString() << '\n';
                    if (meta.contains("focalLength")) out << "Focal Length: " << meta.value("focalLength").toString() << '\n';
                }
            }
        }
        return 0;
    }
    if (cmd == "open") {
        guiFiles = rest;
        return std::nullopt;
    }
    if (cmd == "skill") {
        const bool json = rest.contains("--json");
        if (!rest.isEmpty() && rest.first() == "install")
            return installSkill(json);
        printError("Usage: omarchy-preview skill install", json);
        return 1;
    }
    if (cmd == "presets") {
        const bool json = rest.contains("--json");
        PresetStore store;
        const auto all = store.allPresets();
        if (json) {
            QJsonArray arr;
            for (const auto &p : all) {
                arr.append(QJsonObject{
                    {"id", p.id},
                    {"name", p.name},
                    {"builtIn", p.builtIn},
                    {"settings", PresetStore::settingsToJson(p.settings, p.printer)}
                });
            }
            printJson({{"ok", true}, {"active", store.activePresetId()}, {"presets", arr}});
        } else {
            QTextStream out(stdout);
            for (const auto &p : all)
                out << p.name << (p.id == store.activePresetId() ? " (active)" : "") << '\n';
        }
        return 0;
    }
    if (cmd == "printers") {
        const bool json = rest.contains("--json");
        QStringList printers;
        QString defPrinter;
        QString error;
        if (!queryPrintersSync(printers, defPrinter, error)) {
            printError(error, json);
            return 1;
        }
        if (json) {
            QJsonArray arr;
            for (const QString &p : printers)
                arr.append(p);
            printJson({{"ok", true}, {"default", defPrinter}, {"printers", arr}});
        } else {
            QTextStream out(stdout);
            for (const QString &p : printers)
                out << p << (p == defPrinter ? " (default)" : "") << '\n';
        }
        return 0;
    }
    if (cmd == "export" || cmd == "print") {
        CliJobOptions opts;
        QString parseError;
        if (!parseJobOptions(rest, opts, parseError)) {
            printError(parseError, opts.json);
            return 1;
        }
        if (opts.positionals.isEmpty()) {
            printError("Specify at least one image or PDF file.", opts.json);
            return 1;
        }

        struct InputSource {
            bool isPdf = false;
            QString path;
            int pageIndex = 0;
        };
        QVector<InputSource> sources;
        for (const QString &inputPath : opts.positionals) {
            if (PdfDocument::isPdfFile(inputPath)) {
                QString pdfErr;
                const int pages = PdfDocument::pageCount(inputPath, &pdfErr);
                if (pages <= 0) {
                    printError(pdfErr.isEmpty() ? ("Could not read PDF " + inputPath) : pdfErr, opts.json);
                    return 1;
                }
                for (int p = 0; p < pages; ++p)
                    sources.append({true, inputPath, p});
            } else {
                sources.append({false, inputPath, 0});
            }
        }

        bool rangeOk = false;
        const QVector<int> selectedIndices = PdfDocument::parsePageRange(opts.pageRange, sources.size(), &rangeOk);
        if (!rangeOk || selectedIndices.isEmpty()) {
            printError("Invalid --pages range: " + opts.pageRange, opts.json);
            return 1;
        }

        QVector<QImage> images;
        images.reserve(selectedIndices.size());
        for (int idx : selectedIndices) {
            const InputSource &src = sources.at(idx);
            QImage loaded;
            if (src.isPdf) {
                QString pdfErr;
                loaded = PdfDocument::renderPage(src.path, src.pageIndex, 300.0, &pdfErr);
                if (loaded.isNull()) {
                    printError(pdfErr.isEmpty() ? ("Could not render PDF " + src.path) : pdfErr, opts.json);
                    return 1;
                }
            } else {
                QImageReader reader(src.path);
                reader.setAutoTransform(true);
                loaded = reader.read();
                if (loaded.isNull()) {
                    printError("Could not read image " + src.path + ": " + reader.errorString(), opts.json);
                    return 1;
                }
            }
            EditState state = opts.edit;
            if (opts.autoLevels) {
                EditState geomOnly = state;
                geomOnly.color = {};
                state.color = ImageOps::computeAutoLevels(ImageOps::applyEdits(loaded, geomOnly, false));
            }
            images.append(ImageOps::applyEdits(loaded, state, opts.print.grayscale));
        }

        if (cmd == "export") {
            if (opts.outputPath.isEmpty()) {
                printError("Specify an output path with -o <file>.", opts.json);
                return 1;
            }
            const QString inferredExt = QFileInfo(opts.outputPath).suffix().toLower();
            const QString format = !opts.format.isEmpty()
                                       ? opts.format
                                       : (inferredExt.isEmpty() ? "pdf" : ImageOps::normalizedFormat(inferredExt));

            if (format != "pdf") {
                QString exportError;
                if (!ImageOps::exportImageAtomic(images.first(), opts.outputPath, format, opts.quality, &exportError)) {
                    printError(exportError, opts.json);
                    return 1;
                }
                if (opts.json) {
                    printJson({{"ok", true},
                               {"output", QFileInfo(opts.outputPath).absoluteFilePath()},
                               {"format", format},
                               {"width", images.first().width()},
                               {"height", images.first().height()}});
                } else {
                    QTextStream out(stdout);
                    out << "Exported " << QFileInfo(opts.outputPath).absoluteFilePath() << '\n';
                }
                return 0;
            }

            const bool repeatSingle = images.size() == 1;
            const QVector<QVector<QImage>> pages = PrintRenderer::paginateImages(images, PrintRenderer::effectivePerPage(opts.print), repeatSingle);
            QString exportError;
            if (!PrintRenderer::exportPdf(opts.outputPath, pages, opts.print, &exportError)) {
                printError(exportError, opts.json);
                return 1;
            }
            if (opts.json) {
                printJson({{"ok", true},
                           {"output", QFileInfo(opts.outputPath).absoluteFilePath()},
                           {"format", "pdf"},
                           {"pages", static_cast<int>(pages.size())}});
            } else {
                QTextStream out(stdout);
                out << "Exported " << QFileInfo(opts.outputPath).absoluteFilePath() << '\n';
            }
            return 0;
        }

        // Print subcommand.
        const QString lp = QStandardPaths::findExecutable("lp");
        if (lp.isEmpty()) {
            printError("CUPS (lp) is not installed.", opts.json);
            return 1;
        }
        if (opts.printerName.isEmpty()) {
            QStringList printers;
            QString defPrinter;
            QString error;
            if (!queryPrintersSync(printers, defPrinter, error) || printers.isEmpty()) {
                printError(error.isEmpty() ? "No printers configured." : error, opts.json);
                return 1;
            }
            opts.printerName = !defPrinter.isEmpty() ? defPrinter : printers.first();
        }

        const bool repeatSingle = images.size() == 1;
        const QVector<QVector<QImage>> pages = PrintRenderer::paginateImages(images, PrintRenderer::effectivePerPage(opts.print), repeatSingle);
        const QString tempPdf = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation))
                                    .filePath("omarchy-preview-cli-" + QUuid::createUuid().toString(QUuid::Id128) + ".pdf");
        QString exportError;
        if (!PrintRenderer::exportPdf(tempPdf, pages, opts.print, &exportError, true)) {
            printError(exportError, opts.json);
            return 1;
        }

        QProcess proc;
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("LC_ALL", "C");
        proc.setProcessEnvironment(env);
        proc.start(lp, Backend::buildLpArguments(opts.printerName, opts.print, tempPdf, QFileInfo(opts.positionals.first()).fileName()));
        const bool finished = proc.waitForFinished(15000);
        QFile::remove(tempPdf);

        if (!finished || proc.exitCode() != 0) {
            const QString errText = QString::fromUtf8(proc.readAllStandardError()).trimmed();
            printError(errText.isEmpty() ? "Failed to submit print job." : errText, opts.json);
            return 1;
        }

        const QString stdoutText = QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        static const QRegularExpression jobRe("request id is (\\S+)");
        const auto match = jobRe.match(stdoutText);
        const QString jobId = match.hasMatch() ? match.captured(1) : QString();

        if (opts.json) {
            printJson({{"ok", true},
                       {"printer", opts.printerName},
                       {"job", jobId},
                       {"pages", static_cast<int>(pages.size())},
                       {"copies", opts.print.copies}});
        } else {
            QTextStream out(stdout);
            out << "Sent to " << opts.printerName << (jobId.isEmpty() ? "" : " (" + jobId + ")") << '\n';
        }
        return 0;
    }

    guiFiles = arguments.mid(1);
    return std::nullopt;
}

} // namespace Cli
