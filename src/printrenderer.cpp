#include "printrenderer.h"
#include "backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPen>
#include <QRegularExpression>
#include <QTransform>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace PrintRenderer {

QList<PaperSpec> allPapers() {
    return {
        {"a4", "A4", QPageSize::A4, 210.0, 297.0},
        {"letter", "Letter", QPageSize::Letter, 215.9, 279.4},
        {"4x6", "4x6in", QPageSize::Custom, 101.6, 152.4},
        {"5x7", "5x7in", QPageSize::Custom, 127.0, 177.8},
        {"a5", "A5", QPageSize::A5, 148.0, 210.0},
        {"a3", "A3", QPageSize::A3, 297.0, 420.0},
        {"legal", "Legal", QPageSize::Legal, 215.9, 355.6},
    };
}

PaperSpec paperSpec(const QString &paperId) {
    const QString key = paperId.trimmed().toLower();
    for (const auto &spec : allPapers()) {
        if (spec.id == key)
            return spec;
    }
    return allPapers().first();
}

PaperSpec resolvePaperSpec(const PrintSettings &settings) {
    if (settings.paperSize.startsWith("custom") &&
        settings.customPaperWidthMm >= 10.0 &&
        settings.customPaperHeightMm >= 10.0) {
        const double w = std::clamp(settings.customPaperWidthMm, 10.0, 2000.0);
        const double h = std::clamp(settings.customPaperHeightMm, 10.0, 2000.0);
        PaperSpec custom;
        custom.id = settings.paperSize;
        custom.cupsMedia = QString("Custom.%1x%2mm").arg(w, 0, 'f', 1).arg(h, 0, 'f', 1);
        custom.qtPageSize = QPageSize::Custom;
        custom.widthMm = w;
        custom.heightMm = h;
        return custom;
    }
    return paperSpec(settings.paperSize);
}

bool parseCustomPaperDimensions(const QString &specText, double &widthMm, double &heightMm) {
    static const QRegularExpression re(
        R"re(^\s*([0-9]+(?:\.[0-9]+)?)\s*[xX×]\s*([0-9]+(?:\.[0-9]+)?)\s*(mm|cm|in)?\s*$)re");
    const auto match = re.match(specText);
    if (!match.hasMatch())
        return false;

    const double rawW = match.captured(1).toDouble();
    const double rawH = match.captured(2).toDouble();
    const QString unit = match.captured(3).toLower();
    double scale = 1.0;
    if (unit == "cm") scale = 10.0;
    else if (unit == "in") scale = 25.4;

    const double wMm = rawW * scale;
    const double hMm = rawH * scale;
    if (wMm < 10.0 || hMm < 10.0 || wMm > 2000.0 || hMm > 2000.0)
        return false;

    widthMm = wMm;
    heightMm = hMm;
    return true;
}

int normalizePerPage(int perPage) {
    switch (perPage) {
    case 2:
    case 4:
    case 6:
    case 9:
    case 12:
    case 16:
        return perPage;
    default:
        return 1;
    }
}

int effectivePerPage(const PrintSettings &settings) {
    if (settings.customGrid)
        return std::clamp(settings.gridCols, 1, 8) * std::clamp(settings.gridRows, 1, 8);
    return normalizePerPage(settings.perPage);
}

double marginMm(const QString &marginMode) {
    if (marginMode == "borderless")
        return 0.0;
    if (marginMode == "narrow")
        return 4.0;
    return 10.0;
}

double cellGapMm(const PrintSettings &settings) {
    const int n = effectivePerPage(settings);
    if (n <= 1)
        return 0.0;
    if (settings.cellGapMmOverride >= 0.0)
        return std::clamp(settings.cellGapMmOverride, 0.0, 20.0);
    if (settings.marginMode == "borderless")
        return 0.0;
    if (n >= 12)
        return settings.marginMode == "narrow" ? 1.5 : 2.5;
    if (settings.marginMode == "narrow")
        return 2.5;
    return 4.0;
}

bool resolveLandscape(const PrintSettings &settings, const QSize &imageSize) {
    if (settings.orientation == "landscape")
        return true;
    if (settings.orientation == "portrait")
        return false;
    return imageSize.isValid() && imageSize.width() > imageSize.height();
}

QSizeF effectivePageSizeMm(const PrintSettings &settings, const QSize &imageSize) {
    const PaperSpec spec = resolvePaperSpec(settings);
    if (resolveLandscape(settings, imageSize))
        return QSizeF(spec.heightMm, spec.widthMm);
    return QSizeF(spec.widthMm, spec.heightMm);
}

QPair<int, int> gridForPerPage(int perPage, bool landscape) {
    switch (normalizePerPage(perPage)) {
    case 2:
        return landscape ? qMakePair(2, 1) : qMakePair(1, 2);
    case 4:
        return qMakePair(2, 2);
    case 6:
        return landscape ? qMakePair(3, 2) : qMakePair(2, 3);
    case 9:
        return qMakePair(3, 3);
    case 12:
        return landscape ? qMakePair(4, 3) : qMakePair(3, 4);
    case 16:
        return qMakePair(4, 4);
    default:
        return qMakePair(1, 1);
    }
}

QPair<int, int> resolveGrid(const PrintSettings &settings, bool landscape) {
    if (settings.customGrid)
        return qMakePair(std::clamp(settings.gridCols, 1, 8), std::clamp(settings.gridRows, 1, 8));
    return gridForPerPage(settings.perPage, landscape);
}

QVector<QRectF> computeGridCellRects(const QRectF &printableRect,
                                     int cols,
                                     int rows,
                                     double gapX,
                                     double gapY,
                                     const QString &order) {
    QVector<QRectF> cells;
    if (printableRect.isEmpty() || cols <= 0 || rows <= 0)
        return cells;

    const double totalGapX = gapX * (cols - 1);
    const double totalGapY = gapY * (rows - 1);
    const double cellW = std::max(1.0, (printableRect.width() - totalGapX) / cols);
    const double cellH = std::max(1.0, (printableRect.height() - totalGapY) / rows);

    auto cellAt = [&](int c, int r) {
        const double x = printableRect.x() + c * (cellW + gapX);
        const double y = printableRect.y() + r * (cellH + gapY);
        return QRectF(x, y, cellW, cellH);
    };

    cells.reserve(cols * rows);
    if (order == "tb-lr") {
        for (int c = 0; c < cols; ++c) {
            for (int r = 0; r < rows; ++r)
                cells.append(cellAt(c, r));
        }
    } else if (order == "rl-tb") {
        for (int r = 0; r < rows; ++r) {
            for (int c = cols - 1; c >= 0; --c)
                cells.append(cellAt(c, r));
        }
    } else {
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c)
                cells.append(cellAt(c, r));
        }
    }
    return cells;
}

QVector<QVector<QImage>> paginateImages(const QVector<QImage> &images, int perPage, bool repeatSingle) {
    QVector<QVector<QImage>> pages;
    const int n = std::clamp(perPage, 1, 64);
    if (images.isEmpty())
        return pages;

    if (repeatSingle) {
        QVector<QImage> page;
        page.reserve(n);
        for (int i = 0; i < n; ++i)
            page.append(images.first());
        pages.append(page);
        return pages;
    }

    for (int i = 0; i < images.size(); i += n) {
        QVector<QImage> page;
        const int end = std::min(i + n, static_cast<int>(images.size()));
        page.reserve(end - i);
        for (int j = i; j < end; ++j)
            page.append(images.at(j));
        pages.append(page);
    }
    return pages;
}

QImage applyTransforms(const QImage &source, int rotationDegrees, bool flipH, bool flipV, bool grayscale) {
    if (source.isNull())
        return {};

    QImage img = source;
    const int normalizedRot = ((rotationDegrees % 360) + 360) % 360;
    if (normalizedRot != 0) {
        QTransform transform;
        transform.rotate(normalizedRot);
        img = img.transformed(transform, Qt::SmoothTransformation);
    }
    if (flipH || flipV)
        img = img.flipped((flipH ? Qt::Horizontal : Qt::Orientations{}) |
                          (flipV ? Qt::Vertical : Qt::Orientations{}));
    if (grayscale)
        img = img.convertToFormat(QImage::Format_Grayscale8).convertToFormat(QImage::Format_ARGB32);
    return img;
}

QRectF computeImageTargetRect(const QRectF &printableRect, const QSize &imageSize, const PrintSettings &settings) {
    if (printableRect.isEmpty() || !imageSize.isValid() || imageSize.isEmpty())
        return {};

    const double imgW = imageSize.width();
    const double imgH = imageSize.height();
    const double areaW = printableRect.width();
    const double areaH = printableRect.height();

    const double fitScale = std::min(areaW / imgW, areaH / imgH);
    double chosenScale = fitScale;

    if (settings.scaleMode == "fill") {
        chosenScale = std::max(areaW / imgW, areaH / imgH);
    } else if (settings.scaleMode == "scale") {
        const double factor = std::clamp(settings.scalePercent, 10, 200) / 100.0;
        chosenScale = fitScale * factor;
    }

    const double targetW = imgW * chosenScale;
    const double targetH = imgH * chosenScale;
    const double x = printableRect.x() + (areaW - targetW) / 2.0;
    const double y = printableRect.y() + (areaH - targetH) / 2.0;
    return QRectF(x, y, targetW, targetH);
}

void paintPage(QPainter &painter,
               const QRectF &pageRect,
               const QVector<QImage> &slotImages,
               const PrintSettings &settings,
               bool drawMarginGuide) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // Paper sheet background.
    painter.fillRect(pageRect, Qt::white);

    if (slotImages.isEmpty() || pageRect.isEmpty()) {
        painter.restore();
        return;
    }

    const QSize refSize = slotImages.first().size();
    const bool landscape = resolveLandscape(settings, refSize);
    const QSizeF pageMm = effectivePageSizeMm(settings, refSize);
    const double mMm = marginMm(settings.marginMode);
    const double gMm = cellGapMm(settings);
    const double pxPerMmX = pageMm.width() > 0.0 ? pageRect.width() / pageMm.width() : 1.0;
    const double pxPerMmY = pageMm.height() > 0.0 ? pageRect.height() / pageMm.height() : 1.0;
    const double marginX = mMm * pxPerMmX;
    const double marginY = mMm * pxPerMmY;
    const double gapX = gMm * pxPerMmX;
    const double gapY = gMm * pxPerMmY;

    const QRectF printableRect = pageRect.adjusted(marginX, marginY, -marginX, -marginY);
    const auto [cols, rows] = resolveGrid(settings, landscape);
    const QVector<QRectF> cells = computeGridCellRects(printableRect, cols, rows, gapX, gapY, settings.gridOrder);

    const int count = std::min(static_cast<int>(slotImages.size()), static_cast<int>(cells.size()));
    for (int i = 0; i < count; ++i) {
        const QImage &img = slotImages.at(i);
        if (img.isNull())
            continue;
        const QRectF &cell = cells.at(i);
        painter.save();
        painter.setClipRect(cell);
        const QRectF target = computeImageTargetRect(cell, img.size(), settings);
        if (!target.isEmpty())
            painter.drawImage(target, img);
        painter.restore();

        if (settings.cellBorder) {
            painter.save();
            QPen borderPen(QColor(80, 80, 92, 165));
            borderPen.setWidthF(std::max(0.8, pxPerMmX * 0.22));
            painter.setPen(borderPen);
            painter.setBrush(Qt::NoBrush);
            painter.drawRect(cell);
            painter.restore();
        }
    }

    // Optional cut guides run along cell boundaries so multi-up prints are easy to trim.
    if (settings.cutGuides && (cols > 1 || rows > 1)) {
        QPen cutPen(QColor(110, 110, 120, 150));
        cutPen.setStyle(Qt::DashLine);
        cutPen.setWidthF(std::max(0.8, pxPerMmX * 0.2));
        painter.setPen(cutPen);
        const double cellW = cells.first().width();
        const double cellH = cells.first().height();
        for (int c = 1; c < cols; ++c) {
            const double x = printableRect.x() + c * cellW + (c - 0.5) * gapX;
            painter.drawLine(QPointF(x, printableRect.top()), QPointF(x, printableRect.bottom()));
        }
        for (int r = 1; r < rows; ++r) {
            const double y = printableRect.y() + r * cellH + (r - 0.5) * gapY;
            painter.drawLine(QPointF(printableRect.left(), y), QPointF(printableRect.right(), y));
        }
    }

    if (drawMarginGuide && mMm > 0.0) {
        QPen pen(QColor(0, 0, 0, 38));
        pen.setStyle(Qt::DashLine);
        pen.setWidthF(1.0);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(printableRect);
    }

    painter.restore();
}

void paintPage(QPainter &painter,
               const QRectF &pageRect,
               const QImage &transformedImage,
               const PrintSettings &settings,
               bool drawMarginGuide) {
    if (transformedImage.isNull()) {
        paintPage(painter, pageRect, QVector<QImage>{}, settings, drawMarginGuide);
        return;
    }
    paintPage(painter, pageRect, QVector<QImage>{transformedImage}, settings, drawMarginGuide);
}

bool exportPdf(const QString &outputPath,
               const QVector<QVector<QImage>> &pages,
               const PrintSettings &settings,
               QString *errorMessage,
               bool normalizeForPrint) {
    if (pages.isEmpty() || pages.first().isEmpty() || pages.first().first().isNull()) {
        if (errorMessage)
            *errorMessage = QObject::tr("No image is loaded to export.");
        return false;
    }

    const QFileInfo targetInfo(outputPath);
    QDir parentDir = targetInfo.dir();
    if (!parentDir.exists() && !parentDir.mkpath(".")) {
        if (errorMessage)
            *errorMessage = QObject::tr("Could not create destination folder: %1").arg(parentDir.path());
        return false;
    }

    // Write beside the target and rename atomically so an interrupted export
    // never leaves a half-written PDF behind.
    const QString tempPath = parentDir.filePath(
        "." + targetInfo.fileName() + ".omarchy-preview-" + QUuid::createUuid().toString(QUuid::Id128) + ".tmp");

    {
        QPdfWriter writer(tempPath);
        writer.setCreator("Omarchy Preview");
        writer.setTitle(targetInfo.completeBaseName());
        writer.setResolution(300);

        const PaperSpec spec = resolvePaperSpec(settings);
        const QPageSize pageSize = spec.qtPageSize == QPageSize::Custom
                                       ? QPageSize(QSizeF(spec.widthMm, spec.heightMm), QPageSize::Millimeter, spec.id)
                                       : QPageSize(spec.qtPageSize);

        // CUPS drivers (e.g. Epson ESC/P-R) expect raster dimensions matching the
        // physical portrait media feed, and cups-filters 2.x disables pdftopdf
        // auto-rotation when print-scaling=none is requested. Pre-rotating
        // landscape sheets onto the physical media orientation keeps scale and
        // margins 1:1 while preserving mixed-orientation auto print jobs.
        auto shouldRotatePage = [&](const QVector<QImage> &slotImages) {
            if (!normalizeForPrint || std::abs(spec.widthMm - spec.heightMm) <= 0.5)
                return false;
            const QSize refSize = slotImages.isEmpty() ? QSize() : slotImages.first().size();
            return resolveLandscape(settings, refSize);
        };

        auto layoutForPage = [&](const QVector<QImage> &slotImages) {
            const QSize refSize = slotImages.isEmpty() ? QSize() : slotImages.first().size();
            const bool landscape = resolveLandscape(settings, refSize);
            const bool useLandscapeMedia = landscape && !shouldRotatePage(slotImages);
            return QPageLayout(pageSize,
                               useLandscapeMedia ? QPageLayout::Landscape : QPageLayout::Portrait,
                               QMarginsF(0, 0, 0, 0),
                               QPageLayout::Millimeter);
        };

        writer.setPageLayout(layoutForPage(pages.first()));

        QPainter painter;
        if (!painter.begin(&writer)) {
            QFile::remove(tempPath);
            if (errorMessage)
                *errorMessage = QObject::tr("Could not write PDF to %1").arg(outputPath);
            return false;
        }

        for (int i = 0; i < pages.size(); ++i) {
            if (i > 0) {
                writer.setPageLayout(layoutForPage(pages.at(i)));
                writer.newPage();
            }
            if (shouldRotatePage(pages.at(i))) {
                painter.save();
                painter.translate(writer.width(), 0.0);
                painter.rotate(90.0);
                paintPage(painter, QRectF(0.0, 0.0, writer.height(), writer.width()), pages.at(i), settings, false);
                painter.restore();
            } else {
                const QRectF pageRect(0.0, 0.0, writer.width(), writer.height());
                paintPage(painter, pageRect, pages.at(i), settings, false);
            }
        }
        painter.end();
    }

    QFile::remove(outputPath);
    if (!QFile::rename(tempPath, outputPath)) {
        QFile::remove(tempPath);
        if (errorMessage)
            *errorMessage = QObject::tr("Could not save PDF to %1").arg(outputPath);
        return false;
    }

    return true;
}

bool exportPdf(const QString &outputPath,
               const QImage &transformedImage,
               const PrintSettings &settings,
               QString *errorMessage,
               bool normalizeForPrint) {
    if (transformedImage.isNull())
        return exportPdf(outputPath, QVector<QVector<QImage>>{}, settings, errorMessage, normalizeForPrint);
    const QVector<QVector<QImage>> pages = paginateImages({transformedImage}, effectivePerPage(settings), true);
    return exportPdf(outputPath, pages, settings, errorMessage, normalizeForPrint);
}

} // namespace PrintRenderer

PrintPreviewItem::PrintPreviewItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
}

QObject *PrintPreviewItem::controller() const {
    return m_backend;
}

void PrintPreviewItem::setController(QObject *obj) {
    auto *b = qobject_cast<Backend *>(obj);
    if (m_backend == b)
        return;

    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);

    m_backend = b;
    if (m_backend) {
        auto refreshIfVisible = [this] {
            if (isVisible())
                update();
        };
        connect(m_backend, &Backend::imageChanged, this, refreshIfVisible);
        connect(m_backend, &Backend::printSettingsChanged, this, refreshIfVisible);
        connect(m_backend, &Backend::selectionChanged, this, refreshIfVisible);
        connect(m_backend, &Backend::filesChanged, this, refreshIfVisible);
        connect(this, &QQuickItem::visibleChanged, this, refreshIfVisible);
    }
    emit controllerChanged();
    if (isVisible())
        update();
}

void PrintPreviewItem::paint(QPainter *painter) {
    if (!m_backend || !m_backend->hasImage())
        return;

    const QVector<QImage> slotImages = m_backend->previewPageImages();
    if (slotImages.isEmpty())
        return;

    const PrintSettings settings = m_backend->printSettings();
    const QSizeF pageMm = PrintRenderer::effectivePageSizeMm(settings, slotImages.first().size());

    const double pad = 18.0;
    const double availW = std::max(1.0, width() - pad * 2.0);
    const double availH = std::max(1.0, height() - pad * 2.0);
    const double ratio = pageMm.width() / std::max(1.0, pageMm.height());

    double sheetW = availW;
    double sheetH = sheetW / ratio;
    if (sheetH > availH) {
        sheetH = availH;
        sheetW = sheetH * ratio;
    }

    const QRectF pageRect((width() - sheetW) / 2.0, (height() - sheetH) / 2.0, sheetW, sheetH);

    // Soft shadow behind the paper so white edges stand out on the dark sheet.
    painter->save();
    painter->setPen(Qt::NoPen);
    for (int i = 4; i >= 1; --i) {
        painter->setBrush(QColor(0, 0, 0, 18 * (5 - i)));
        painter->drawRoundedRect(pageRect.adjusted(-i, i, i, i * 2.5), 2, 2);
    }
    painter->restore();

    PrintRenderer::paintPage(*painter, pageRect, slotImages, settings, true);

    // Hairline border around the sheet.
    painter->save();
    painter->setPen(QPen(QColor(255, 255, 255, 45), 1.0));
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(pageRect);
    painter->restore();
}
