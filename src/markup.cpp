#include "markup.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPolygonF>
#include <QSet>
#include <QTextLayout>
#include <QTextLine>
#include <QTextOption>
#include <algorithm>
#include <cmath>
#include <memory>

namespace Markup {

namespace {

constexpr double kPi = 3.14159265358979323846;

QPointF mapPoint(const QRectF &bounds, const QPointF &norm) {
    return QPointF(bounds.x() + norm.x() * bounds.width(),
                   bounds.y() + norm.y() * bounds.height());
}

Qt::Alignment alignmentForString(const QString &align) {
    if (align == "center")
        return Qt::AlignHCenter;
    if (align == "right")
        return Qt::AlignRight;
    return Qt::AlignLeft;
}

double resolveTextFontPx(const QRectF &bounds, const Annotation &ann) {
    const double baseDim = std::max(64.0, std::min(bounds.width(), bounds.height()));
    if (ann.fontSizePt > 0) {
        const double clampedPt = std::clamp(ann.fontSizePt, 10, 240);
        return std::max(10.0, baseDim * (clampedPt / 1000.0));
    }
    return std::max(14.0, baseDim * (ann.strokeFactor * 7.8));
}

struct PreparedTextBlock {
    QFont font;
    double fontPx = 18.0;
    double padX = 0.0;
    double padY = 0.0;
    double topHeadroom = 0.0;
    double bottomHeadroom = 0.0;
    double contentWidth = 0.0;
    double contentHeight = 0.0;
    QRectF boxRect;
    std::vector<std::unique_ptr<QTextLayout>> layouts;
};

PreparedTextBlock prepareTextBlock(const QRectF &bounds, const Annotation &ann, const QString &displayText) {
    PreparedTextBlock block;
    block.fontPx = resolveTextFontPx(bounds, ann);
    block.font = resolveTextFont(ann, block.fontPx);

    const QFontMetricsF fm(block.font);
    const double maxWidthFrac = std::clamp(ann.maxWidthFactor, 0.2, 0.95);
    const double maxTextWidth = std::max(40.0, bounds.width() * maxWidthFrac);

    const QString text = displayText;
    const QStringList paragraphs = text.split('\n');

    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(alignmentForString(ann.align));

    // Pass 1: measure natural wrapped width across all paragraphs so centered and
    // right-aligned multi-line text wraps tightly around its actual width.
    double maxLineWidth = 0.0;
    for (const QString &para : paragraphs) {
        QTextLayout measureLayout(para.isEmpty() ? QStringLiteral(" ") : para, block.font);
        measureLayout.setTextOption(option);
        measureLayout.beginLayout();
        while (true) {
            QTextLine line = measureLayout.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(maxTextWidth);
            maxLineWidth = std::max(maxLineWidth, line.naturalTextWidth());
        }
        measureLayout.endLayout();
    }

    // Small horizontal safety margin avoids clipping italic overhangs and wide Thai glyphs.
    const double overhang = ann.italic ? block.fontPx * 0.14 : block.fontPx * 0.04;
    block.contentWidth = std::max(block.fontPx * 0.8, std::ceil(maxLineWidth + overhang));
    block.contentWidth = std::min(block.contentWidth, maxTextWidth + overhang);

    // Extra vertical headroom guarantees Thai stacked upper vowels/tone marks
    // (e.g. ที่, น้ำ, ผู้, ปิ๊ง, กึ๊ก) and lower vowels (กุ, ปู, ฎ, ฏ) never clip.
    const double baseLineH = std::max(fm.height(), block.fontPx * 1.15);
    const double lineStep = baseLineH * std::clamp(ann.lineHeight, 0.9, 2.4);
    block.topHeadroom = block.fontPx * 0.24;
    block.bottomHeadroom = block.fontPx * 0.16;

    // Pass 2: final layout at the snug content width.
    double yCursor = block.topHeadroom;
    int totalLines = 0;
    for (const QString &para : paragraphs) {
        auto layout = std::make_unique<QTextLayout>(para, block.font);
        layout->setTextOption(option);
        layout->beginLayout();
        int paraLines = 0;
        while (true) {
            QTextLine line = layout->createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(block.contentWidth);
            line.setPosition(QPointF(0.0, yCursor));
            yCursor += lineStep;
            ++paraLines;
            ++totalLines;
        }
        layout->endLayout();
        if (paraLines == 0) {
            yCursor += lineStep;
            ++totalLines;
        }
        block.layouts.push_back(std::move(layout));
    }

    const double linesHeight = totalLines > 0
                                   ? (totalLines - 1) * lineStep + baseLineH
                                   : baseLineH;
    block.contentHeight = block.topHeadroom + linesHeight + block.bottomHeadroom;

    const bool hasBackdrop = (ann.backgroundStyle == "pill" || ann.backgroundStyle == "box");
    block.padX = hasBackdrop ? (block.fontPx * 0.44) : (block.fontPx * 0.16);
    block.padY = hasBackdrop ? (block.fontPx * 0.20) : (block.fontPx * 0.10);

    const QPointF anchor = mapPoint(bounds, ann.p1);
    const double totalW = block.contentWidth + block.padX * 2.0;
    const double totalH = block.contentHeight + block.padY * 2.0;
    QRectF box(anchor.x() - totalW * 0.5,
               anchor.y() - totalH * 0.5,
               totalW,
               totalH);

    // Keep unrotated callouts comfortably inside the image bounds.
    if (std::abs(ann.rotation) < 0.5) {
        if (box.width() <= bounds.width() - 8.0) {
            if (box.left() < bounds.left() + 4.0)
                box.moveLeft(bounds.left() + 4.0);
            if (box.right() > bounds.right() - 4.0)
                box.moveRight(bounds.right() - 4.0);
        }
        if (box.height() <= bounds.height() - 8.0) {
            if (box.top() < bounds.top() + 4.0)
                box.moveTop(bounds.top() + 4.0);
            if (box.bottom() > bounds.bottom() - 4.0)
                box.moveBottom(bounds.bottom() - 4.0);
        }
    }

    block.boxRect = box;
    return block;
}

void drawPreparedLayouts(QPainter &painter, const PreparedTextBlock &block, const QPointF &origin) {
    for (const auto &layout : block.layouts)
        layout->draw(&painter, origin);
}

QColor resolvedBackdropColor(const Annotation &ann, int defaultDarkAlpha, int defaultLightAlpha) {
    if (!ann.autoBackground && ann.backgroundColor.isValid())
        return ann.backgroundColor;
    const double luma = 0.2126 * ann.color.redF() + 0.7152 * ann.color.greenF() + 0.0722 * ann.color.blueF();
    return luma > 0.38 ? QColor(14, 14, 18, defaultDarkAlpha)
                       : QColor(248, 248, 252, defaultLightAlpha);
}

} // namespace

double strokeFactorForPreset(const QString &sizePreset) {
    if (sizePreset == "s") return 0.0026;
    if (sizePreset == "l") return 0.0085;
    return 0.0048;
}

QString defaultThaiFont() {
    static const QString cached = []() -> QString {
        const QStringList installed = QFontDatabase::families();
        const QSet<QString> installedSet(installed.begin(), installed.end());
        static const QStringList preferred = {
            QStringLiteral("Noto Sans Thai"),
            QStringLiteral("Anuphan"),
            QStringLiteral("IBM Plex Sans Thai"),
            QStringLiteral("Sarabun"),
            QStringLiteral("Prompt"),
            QStringLiteral("Kanit"),
            QStringLiteral("K2D"),
            QStringLiteral("Krub"),
            QStringLiteral("Noto Sans Thai Looped"),
            QStringLiteral("Noto Serif Thai"),
            QStringLiteral("KoHo"),
            QStringLiteral("Garuda"),
            QStringLiteral("Loma"),
            QStringLiteral("Waree"),
            QStringLiteral("Norasi"),
            QStringLiteral("Tahoma")
        };
        for (const QString &name : preferred) {
            if (installedSet.contains(name))
                return name;
        }
        for (const QString &family : installed) {
            if (QFontDatabase::writingSystems(family).contains(QFontDatabase::Thai))
                return family;
        }
        return QFont().defaultFamily();
    }();
    return cached;
}

QVariantList availableFonts() {
    static const QVariantList cached = []() -> QVariantList {
        const QStringList families = QFontDatabase::families();
        const QString defaultThai = defaultThaiFont();

        struct FontEntry {
            QString family;
            bool supportsThai = false;
            int priority = 1000;
        };

        static const QStringList curatedThaiOrder = {
            QStringLiteral("Noto Sans Thai"),
            QStringLiteral("Anuphan"),
            QStringLiteral("Noto Sans Thai Looped"),
            QStringLiteral("Noto Serif Thai"),
            QStringLiteral("Sarabun"),
            QStringLiteral("Prompt"),
            QStringLiteral("Kanit"),
            QStringLiteral("IBM Plex Sans Thai"),
            QStringLiteral("K2D"),
            QStringLiteral("Krub"),
            QStringLiteral("KoHo"),
            QStringLiteral("Garuda"),
            QStringLiteral("Loma"),
            QStringLiteral("Waree"),
            QStringLiteral("Norasi"),
            QStringLiteral("Browallia New"),
            QStringLiteral("Cordia New"),
            QStringLiteral("Angsana New")
        };

        QVector<FontEntry> entries;
        entries.reserve(families.size());
        QSet<QString> seen;
        for (const QString &family : families) {
            const QString clean = family.trimmed();
            if (clean.isEmpty() || seen.contains(clean))
                continue;
            // Skip icon/symbol-only fonts that can't render readable prose.
            if (clean.contains(QStringLiteral("Emoji"), Qt::CaseInsensitive) &&
                !clean.contains(QStringLiteral("Thai"), Qt::CaseInsensitive))
                continue;
            seen.insert(clean);

            const auto systems = QFontDatabase::writingSystems(clean);
            const bool hasThai = systems.contains(QFontDatabase::Thai) ||
                                 clean.contains(QStringLiteral("Thai"), Qt::CaseInsensitive);
            int prio = 1000;
            const int curatedIdx = curatedThaiOrder.indexOf(clean);
            if (curatedIdx >= 0)
                prio = curatedIdx;
            else if (hasThai)
                prio = 200;

            entries.append({clean, hasThai, prio});
        }

        std::sort(entries.begin(), entries.end(), [](const FontEntry &a, const FontEntry &b) {
            if (a.priority != b.priority)
                return a.priority < b.priority;
            return a.family.localeAwareCompare(b.family) < 0;
        });

        QVariantList out;
        out.reserve(entries.size());
        for (const FontEntry &e : entries) {
            QVariantMap item;
            item.insert(QStringLiteral("family"), e.family);
            item.insert(QStringLiteral("supportsThai"), e.supportsThai);
            item.insert(QStringLiteral("isDefault"), e.family == defaultThai);
            out.append(item);
        }
        return out;
    }();
    return cached;
}

QFont resolveTextFont(const Annotation &ann, double fontPx) {
    QFont font;
    QStringList families;
    const QString primary = ann.fontFamily.trimmed();
    const QString fallbackThai = defaultThaiFont();
    if (!primary.isEmpty())
        families.append(primary);
    if (!fallbackThai.isEmpty() && !families.contains(fallbackThai))
        families.append(fallbackThai);
    if (!families.isEmpty())
        font.setFamilies(families);

    font.setPixelSize(std::max(10, static_cast<int>(std::round(fontPx))));
    if (ann.bold)
        font.setWeight(QFont::Bold);
    else if (ann.fontSizePt <= 0)
        font.setWeight(QFont::DemiBold); // Preserve legacy callout weight when created via old API.
    else
        font.setWeight(QFont::Normal);

    font.setItalic(ann.italic);
    font.setUnderline(ann.underline);
    font.setStrikeOut(ann.strikeout);
    font.setStyleStrategy(QFont::PreferAntialias);

    // Only apply explicit letter spacing when requested; 0 keeps Thai combining
    // marks and tone clusters shaped identically to HarfBuzz defaults.
    if (std::abs(ann.letterSpacing) > 0.01)
        font.setLetterSpacing(QFont::AbsoluteSpacing, ann.letterSpacing);

    return font;
}

Annotation textAnnotationFromMap(const QVariantMap &props) {
    Annotation ann;
    ann.tool = QStringLiteral("text");
    const double nx = std::clamp(props.value(QStringLiteral("x"), 0.5).toDouble(), 0.0, 1.0);
    const double ny = std::clamp(props.value(QStringLiteral("y"), 0.5).toDouble(), 0.0, 1.0);
    ann.p1 = QPointF(nx, ny);
    ann.p2 = ann.p1;
    ann.text = props.value(QStringLiteral("text")).toString();

    const QColor c(props.value(QStringLiteral("color"), QStringLiteral("#ffffff")).toString());
    ann.color = c.isValid() ? c : QColor("#ffffff");

    ann.fontFamily = props.value(QStringLiteral("fontFamily"), defaultThaiFont()).toString().trimmed();
    ann.fontSizePt = std::clamp(props.value(QStringLiteral("fontSize"), 42).toInt(), 10, 240);
    ann.strokeFactor = std::clamp(ann.fontSizePt / 7800.0, 0.0018, 0.025);
    ann.bold = props.value(QStringLiteral("bold"), false).toBool();
    ann.italic = props.value(QStringLiteral("italic"), false).toBool();
    ann.underline = props.value(QStringLiteral("underline"), false).toBool();
    ann.strikeout = props.value(QStringLiteral("strikeout"), false).toBool();

    const QString align = props.value(QStringLiteral("align"), QStringLiteral("left")).toString().toLower();
    ann.align = (align == "center" || align == "right") ? align : QStringLiteral("left");

    const QString bgStyle = props.value(QStringLiteral("backgroundStyle"), QStringLiteral("pill")).toString().toLower();
    if (bgStyle == "none" || bgStyle == "shadow" || bgStyle == "outline" || bgStyle == "pill" || bgStyle == "box")
        ann.backgroundStyle = bgStyle;
    else
        ann.backgroundStyle = QStringLiteral("pill");

    ann.autoBackground = props.value(QStringLiteral("autoBackground"), true).toBool();
    const QColor bg(props.value(QStringLiteral("backgroundColor"), QStringLiteral("#cc0e0e12")).toString());
    ann.backgroundColor = bg.isValid() ? bg : QColor(14, 14, 18, 200);

    ann.opacity = std::clamp(props.value(QStringLiteral("opacity"), 1.0).toDouble(), 0.1, 1.0);
    ann.lineHeight = std::clamp(props.value(QStringLiteral("lineHeight"), 1.32).toDouble(), 0.9, 2.4);
    ann.letterSpacing = std::clamp(props.value(QStringLiteral("letterSpacing"), 0.0).toDouble(), -2.0, 20.0);
    ann.rotation = std::clamp(props.value(QStringLiteral("rotation"), 0.0).toDouble(), -180.0, 180.0);
    ann.maxWidthFactor = std::clamp(props.value(QStringLiteral("maxWidthFactor"), 0.85).toDouble(), 0.2, 0.95);
    return ann;
}

QVariantMap textAnnotationToMap(const Annotation &ann) {
    QVariantMap m;
    m.insert(QStringLiteral("x"), ann.p1.x());
    m.insert(QStringLiteral("y"), ann.p1.y());
    m.insert(QStringLiteral("text"), ann.text);
    m.insert(QStringLiteral("color"), ann.color.name(QColor::HexRgb));
    m.insert(QStringLiteral("fontFamily"), ann.fontFamily.isEmpty() ? defaultThaiFont() : ann.fontFamily);
    m.insert(QStringLiteral("fontSize"), ann.fontSizePt > 0 ? ann.fontSizePt : static_cast<int>(std::round(ann.strokeFactor * 7800.0)));
    m.insert(QStringLiteral("bold"), ann.bold);
    m.insert(QStringLiteral("italic"), ann.italic);
    m.insert(QStringLiteral("underline"), ann.underline);
    m.insert(QStringLiteral("strikeout"), ann.strikeout);
    m.insert(QStringLiteral("align"), ann.align);
    m.insert(QStringLiteral("backgroundStyle"), ann.backgroundStyle);
    m.insert(QStringLiteral("autoBackground"), ann.autoBackground);
    m.insert(QStringLiteral("backgroundColor"), ann.backgroundColor.name(QColor::HexArgb));
    m.insert(QStringLiteral("opacity"), ann.opacity);
    m.insert(QStringLiteral("lineHeight"), ann.lineHeight);
    m.insert(QStringLiteral("letterSpacing"), ann.letterSpacing);
    m.insert(QStringLiteral("rotation"), ann.rotation);
    m.insert(QStringLiteral("maxWidthFactor"), ann.maxWidthFactor);
    return m;
}

QRectF textAnnotationBox(const QRectF &bounds, const Annotation &ann) {
    if (bounds.isEmpty() || ann.tool != "text")
        return {};
    const QString text = ann.text.trimmed().isEmpty() ? QStringLiteral("กขค Aa") : ann.text;
    const PreparedTextBlock block = prepareTextBlock(bounds, ann, text);
    return block.boxRect;
}

bool hitTestTextAnnotation(const QRectF &bounds, const Annotation &ann, const QPointF &normPt) {
    if (bounds.isEmpty() || ann.tool != "text" || ann.text.trimmed().isEmpty())
        return false;
    const QRectF box = textAnnotationBox(bounds, ann);
    if (box.isEmpty())
        return false;

    QPointF pt = mapPoint(bounds, normPt);
    if (std::abs(ann.rotation) > 0.01) {
        const QPointF center = box.center();
        const double rad = -ann.rotation * kPi / 180.0;
        const double dx = pt.x() - center.x();
        const double dy = pt.y() - center.y();
        pt = QPointF(center.x() + dx * std::cos(rad) - dy * std::sin(rad),
                     center.y() + dx * std::sin(rad) + dy * std::cos(rad));
    }
    return box.adjusted(-8.0, -8.0, 8.0, 8.0).contains(pt);
}

void paintAnnotation(QPainter &painter,
                     const QRectF &bounds,
                     const Annotation &ann,
                     const QImage *underlyingImage) {
    if (bounds.isEmpty() || ann.tool.isEmpty())
        return;

    const double baseDim = std::max(64.0, std::min(bounds.width(), bounds.height()));
    const double strokeW = std::max(2.0, baseDim * ann.strokeFactor);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QPointF a = mapPoint(bounds, ann.p1);
    const QPointF b = mapPoint(bounds, ann.p2);
    const QRectF rect = QRectF(a, b).normalized();

    if (ann.tool == "rect") {
        QPen pen(ann.color, strokeW, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(rect);
    } else if (ann.tool == "oval") {
        QPen pen(ann.color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(rect);
    } else if (ann.tool == "line") {
        QPen pen(ann.color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        painter.drawLine(a, b);
    } else if (ann.tool == "arrow") {
        const double dx = b.x() - a.x();
        const double dy = b.y() - a.y();
        const double len = std::hypot(dx, dy);
        if (len >= 2.0) {
            const double angle = std::atan2(dy, dx);
            const double headLen = std::min(len * 0.45, std::max(strokeW * 4.2, 14.0));
            const double wingAngle = 0.46; // ~26 degrees

            const QPointF tip = b;
            const QPointF left(tip.x() - headLen * std::cos(angle - wingAngle),
                               tip.y() - headLen * std::sin(angle - wingAngle));
            const QPointF right(tip.x() - headLen * std::cos(angle + wingAngle),
                                tip.y() - headLen * std::sin(angle + wingAngle));
            const QPointF shaftEnd(tip.x() - headLen * 0.72 * std::cos(angle),
                                   tip.y() - headLen * 0.72 * std::sin(angle));

            QPen pen(ann.color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            painter.drawLine(a, shaftEnd);

            painter.setPen(Qt::NoPen);
            painter.setBrush(ann.color);
            QPolygonF head;
            head << tip << left << right;
            painter.drawPolygon(head);
        }
    } else if (ann.tool == "pen") {
        if (ann.points.size() >= 2) {
            QPainterPath path;
            path.moveTo(mapPoint(bounds, ann.points.first()));
            for (int i = 1; i < ann.points.size(); ++i)
                path.lineTo(mapPoint(bounds, ann.points.at(i)));
            QPen pen(ann.color, strokeW, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(path);
        } else if (ann.points.size() == 1) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(ann.color);
            painter.drawEllipse(mapPoint(bounds, ann.points.first()), strokeW * 0.5, strokeW * 0.5);
        }
    } else if (ann.tool == "text") {
        if (!ann.text.trimmed().isEmpty()) {
            const PreparedTextBlock block = prepareTextBlock(bounds, ann, ann.text);
            const QPointF center = block.boxRect.center();

            painter.setOpacity(std::clamp(ann.opacity, 0.1, 1.0));
            if (std::abs(ann.rotation) > 0.01) {
                painter.translate(center);
                painter.rotate(ann.rotation);
                painter.translate(-center);
            }

            const QPointF textOrigin(block.boxRect.left() + block.padX,
                                     block.boxRect.top() + block.padY);

            if (ann.backgroundStyle == "pill") {
                const QColor pillBg = resolvedBackdropColor(ann, 200, 220);
                painter.setPen(Qt::NoPen);
                painter.setBrush(pillBg);
                const double r = std::min(10.0, block.fontPx * 0.28);
                painter.drawRoundedRect(block.boxRect, r, r);
            } else if (ann.backgroundStyle == "box") {
                const QColor boxBg = resolvedBackdropColor(ann, 232, 240);
                QColor borderCol = ann.color;
                borderCol.setAlpha(155);
                painter.setPen(QPen(borderCol, std::max(1.0, block.fontPx * 0.04)));
                painter.setBrush(boxBg);
                const double r = std::min(4.0, block.fontPx * 0.1);
                painter.drawRoundedRect(block.boxRect, r, r);
            } else if (ann.backgroundStyle == "shadow") {
                QColor shadowCol = resolvedBackdropColor(ann, 185, 195);
                shadowCol.setAlpha(std::min(210, shadowCol.alpha()));
                const double off = std::max(1.5, block.fontPx * 0.075);
                painter.setPen(shadowCol);
                drawPreparedLayouts(painter, block, textOrigin + QPointF(off, off));
                QColor softCol = shadowCol;
                softCol.setAlpha(shadowCol.alpha() / 2);
                painter.setPen(softCol);
                drawPreparedLayouts(painter, block, textOrigin + QPointF(off * 1.45, off * 1.45));
            } else if (ann.backgroundStyle == "outline") {
                // Radial multi-pass HarfBuzz draw preserves exact Thai vowel/tone shaping.
                const QColor outlineCol = resolvedBackdropColor(ann, 240, 245);
                const double radius = std::max(1.5, block.fontPx * 0.068);
                painter.setPen(outlineCol);
                constexpr int kSteps = 12;
                for (int i = 0; i < kSteps; ++i) {
                    const double theta = (2.0 * kPi * i) / kSteps;
                    drawPreparedLayouts(painter, block,
                                        textOrigin + QPointF(std::cos(theta) * radius,
                                                             std::sin(theta) * radius));
                }
                if (radius >= 3.0) {
                    const double innerR = radius * 0.52;
                    for (int i = 0; i < 8; ++i) {
                        const double theta = (2.0 * kPi * i) / 8.0;
                        drawPreparedLayouts(painter, block,
                                            textOrigin + QPointF(std::cos(theta) * innerR,
                                                                 std::sin(theta) * innerR));
                    }
                }
            }

            painter.setPen(ann.color);
            drawPreparedLayouts(painter, block, textOrigin);
        }
    } else if (ann.tool == "redact") {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#0a0a0c"));
        painter.drawRect(rect);
    } else if (ann.tool == "mosaic") {
        if (rect.width() >= 2.0 && rect.height() >= 2.0) {
            if (underlyingImage && !underlyingImage->isNull()) {
                const QRect pxRect(
                    static_cast<int>(std::floor(ann.p1.x() < ann.p2.x() ? ann.p1.x() * underlyingImage->width() : ann.p2.x() * underlyingImage->width())),
                    static_cast<int>(std::floor(ann.p1.y() < ann.p2.y() ? ann.p1.y() * underlyingImage->height() : ann.p2.y() * underlyingImage->height())),
                    std::max(1, static_cast<int>(std::round(std::abs(ann.p2.x() - ann.p1.x()) * underlyingImage->width()))),
                    std::max(1, static_cast<int>(std::round(std::abs(ann.p2.y() - ann.p1.y()) * underlyingImage->height()))));
                const QRect clamped = pxRect.intersected(underlyingImage->rect());
                if (clamped.isValid() && clamped.width() >= 2 && clamped.height() >= 2) {
                    const int blockSize = std::max(8, static_cast<int>(std::round(std::min(underlyingImage->width(), underlyingImage->height()) * 0.018)));
                    const QSize smallSize(std::max(2, clamped.width() / blockSize),
                                          std::max(2, clamped.height() / blockSize));
                    const QImage region = underlyingImage->copy(clamped);
                    const QImage down = region.scaled(smallSize, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                    const QImage pixelated = down.scaled(clamped.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation);
                    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
                    painter.drawImage(rect, pixelated);
                }
            } else {
                // Live draft preview while dragging over the canvas.
                painter.setPen(QPen(QColor("#ffffff"), 1.5, Qt::DashLine));
                painter.setBrush(QColor(20, 20, 26, 175));
                painter.drawRect(rect);
            }
        }
    }

    painter.restore();
}

QImage compositeAnnotations(const QImage &baseImage,
                            const QVector<Annotation> &annotations,
                            int skipIndex) {
    if (baseImage.isNull() || annotations.isEmpty())
        return baseImage;

    QImage canvas = baseImage.convertToFormat(QImage::Format_ARGB32);
    QPainter painter(&canvas);
    const QRectF bounds(0.0, 0.0, canvas.width(), canvas.height());
    for (int i = 0; i < annotations.size(); ++i) {
        if (i == skipIndex)
            continue;
        paintAnnotation(painter, bounds, annotations.at(i), &canvas);
    }
    painter.end();
    return canvas;
}

} // namespace Markup

MarkupDraftItem::MarkupDraftItem(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
    setRenderTarget(QQuickPaintedItem::Image);
    m_annotation.tool = "arrow";
    m_annotation.strokeFactor = Markup::strokeFactorForPreset(m_strokeSize);
}

void MarkupDraftItem::setActive(bool active) {
    if (m_active == active)
        return;
    m_active = active;
    emit draftChanged();
    update();
}

void MarkupDraftItem::setTool(const QString &tool) {
    if (m_annotation.tool == tool)
        return;
    m_annotation.tool = tool;
    emit draftChanged();
    update();
}

void MarkupDraftItem::setColor(const QColor &color) {
    if (m_annotation.color == color)
        return;
    m_annotation.color = color;
    emit draftChanged();
    update();
}

void MarkupDraftItem::setStrokeSize(const QString &size) {
    if (m_strokeSize == size)
        return;
    m_strokeSize = size;
    m_annotation.strokeFactor = Markup::strokeFactorForPreset(size);
    emit draftChanged();
    update();
}

void MarkupDraftItem::setGuideColor(const QColor &color) {
    if (m_guideColor == color)
        return;
    m_guideColor = color;
    emit draftChanged();
    update();
}

void MarkupDraftItem::beginStroke(double nx, double ny) {
    const QPointF pt(std::clamp(nx, 0.0, 1.0), std::clamp(ny, 0.0, 1.0));
    m_annotation.p1 = pt;
    m_annotation.p2 = pt;
    m_annotation.points.clear();
    if (m_annotation.tool == "pen")
        m_annotation.points.append(pt);
    m_active = true;
    emit draftChanged();
    update();
}

void MarkupDraftItem::updateStroke(double nx, double ny) {
    if (!m_active)
        return;
    const QPointF pt(std::clamp(nx, 0.0, 1.0), std::clamp(ny, 0.0, 1.0));
    m_annotation.p2 = pt;
    if (m_annotation.tool == "pen") {
        if (m_annotation.points.isEmpty() ||
            std::hypot(pt.x() - m_annotation.points.last().x(), pt.y() - m_annotation.points.last().y()) > 0.0025) {
            m_annotation.points.append(pt);
        }
    }
    update();
}

void MarkupDraftItem::setTextDraft(double nx, double ny, const QVariantMap &props) {
    QVariantMap merged = props;
    merged.insert(QStringLiteral("x"), std::clamp(nx, 0.0, 1.0));
    merged.insert(QStringLiteral("y"), std::clamp(ny, 0.0, 1.0));
    m_annotation = Markup::textAnnotationFromMap(merged);
    m_active = true;
    emit draftChanged();
    update();
}

void MarkupDraftItem::moveTextDraft(double nx, double ny) {
    if (!m_active || m_annotation.tool != "text")
        return;
    const QPointF pt(std::clamp(nx, 0.0, 1.0), std::clamp(ny, 0.0, 1.0));
    m_annotation.p1 = pt;
    m_annotation.p2 = pt;
    update();
}

void MarkupDraftItem::clear() {
    m_active = false;
    m_annotation.points.clear();
    m_annotation.text.clear();
    emit draftChanged();
    update();
}

void MarkupDraftItem::paint(QPainter *painter) {
    if (!m_active)
        return;
    const QRectF bounds(0.0, 0.0, width(), height());
    if (m_annotation.tool == "text") {
        Annotation previewAnn = m_annotation;
        const bool isEmpty = previewAnn.text.trimmed().isEmpty();
        if (isEmpty) {
            previewAnn.text = QStringLiteral("กขค Aa");
            previewAnn.opacity = std::min(previewAnn.opacity, 0.45);
        }
        Markup::paintAnnotation(*painter, bounds, previewAnn, nullptr);

        // Draw subtle interactive selection guide around live text draft.
        const QRectF box = Markup::textAnnotationBox(bounds, previewAnn);
        if (!box.isEmpty()) {
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            if (std::abs(previewAnn.rotation) > 0.01) {
                painter->translate(box.center());
                painter->rotate(previewAnn.rotation);
                painter->translate(-box.center());
            }
            const QRectF guide = box.adjusted(-4.0, -4.0, 4.0, 4.0);
            painter->setPen(QPen(QColor(0, 0, 0, 150), 2.5, Qt::SolidLine));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(guide);
            painter->setPen(QPen(m_guideColor.isValid() ? m_guideColor : QColor("#ffd60a"), 1.5, Qt::DashLine));
            painter->drawRect(guide);
            painter->restore();
        }
        return;
    }

    Markup::paintAnnotation(*painter, bounds, m_annotation, nullptr);
}
