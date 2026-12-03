#pragma once

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPointF>
#include <QQuickPaintedItem>
#include <QRectF>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <QVector>
#include <cmath>

struct Annotation {
    QString tool;              // rect | oval | arrow | line | pen | text | mosaic | redact
    QPointF p1;                // normalized 0..1
    QPointF p2;                // normalized 0..1
    QVector<QPointF> points;   // normalized 0..1 (pen)
    QString text;
    QColor color = QColor("#ff453a");
    double strokeFactor = 0.0048; // fraction of min(width, height)

    // Rich text annotation properties (used when tool == "text").
    QString fontFamily;               // empty = automatic Thai-capable system font
    int fontSizePt = 0;               // 0 = derive from strokeFactor; 12..200 = scaled relative to image
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikeout = false;
    QString align = "left";           // left | center | right
    QString backgroundStyle = "pill"; // none | shadow | outline | pill | box
    QColor backgroundColor = QColor(14, 14, 18, 200);
    bool autoBackground = true;
    double opacity = 1.0;             // 0.1 .. 1.0
    double lineHeight = 1.32;         // 0.9 .. 2.4 (generous default for Thai vowels/tones)
    double letterSpacing = 0.0;       // -2.0 .. 20.0 px (0 preserves Thai combining clusters)
    double rotation = 0.0;            // -180.0 .. +180.0 degrees
    double maxWidthFactor = 0.85;     // 0.2 .. 0.95 of image width

    bool operator==(const Annotation &other) const {
        return tool == other.tool &&
               p1 == other.p1 &&
               p2 == other.p2 &&
               points == other.points &&
               text == other.text &&
               color == other.color &&
               std::abs(strokeFactor - other.strokeFactor) < 1e-6 &&
               fontFamily == other.fontFamily &&
               fontSizePt == other.fontSizePt &&
               bold == other.bold &&
               italic == other.italic &&
               underline == other.underline &&
               strikeout == other.strikeout &&
               align == other.align &&
               backgroundStyle == other.backgroundStyle &&
               backgroundColor == other.backgroundColor &&
               autoBackground == other.autoBackground &&
               std::abs(opacity - other.opacity) < 1e-4 &&
               std::abs(lineHeight - other.lineHeight) < 1e-4 &&
               std::abs(letterSpacing - other.letterSpacing) < 1e-4 &&
               std::abs(rotation - other.rotation) < 1e-4 &&
               std::abs(maxWidthFactor - other.maxWidthFactor) < 1e-4;
    }
};

// Single C++ renderer for all vector annotations, rich Thai-capable text callouts,
// redactions, and pixelation mosaics so on-screen display, exported images, and
// printed PDFs match identically.
namespace Markup {

double strokeFactorForPreset(const QString &sizePreset); // "s" | "m" | "l"
QString defaultThaiFont();
QVariantList availableFonts();
QFont resolveTextFont(const Annotation &ann, double fontPx);
Annotation textAnnotationFromMap(const QVariantMap &props);
QVariantMap textAnnotationToMap(const Annotation &ann);
QRectF textAnnotationBox(const QRectF &bounds, const Annotation &ann);
bool hitTestTextAnnotation(const QRectF &bounds, const Annotation &ann, const QPointF &normPt);

void paintAnnotation(QPainter &painter,
                     const QRectF &bounds,
                     const Annotation &ann,
                     const QImage *underlyingImage = nullptr);
QImage compositeAnnotations(const QImage &baseImage,
                            const QVector<Annotation> &annotations,
                            int skipIndex = -1);

} // namespace Markup

// Live interactive draft overlay painted with the exact same Markup::paintAnnotation
// renderer while the user drags a shape, arrow, line, pen stroke, redaction, or
// composes/moves a rich text annotation.
class MarkupDraftItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY draftChanged)
    Q_PROPERTY(QString tool READ tool WRITE setTool NOTIFY draftChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY draftChanged)
    Q_PROPERTY(QString strokeSize READ strokeSize WRITE setStrokeSize NOTIFY draftChanged)
    Q_PROPERTY(QColor guideColor READ guideColor WRITE setGuideColor NOTIFY draftChanged)

public:
    explicit MarkupDraftItem(QQuickItem *parent = nullptr);

    bool active() const { return m_active; }
    void setActive(bool active);
    QString tool() const { return m_annotation.tool; }
    void setTool(const QString &tool);
    QColor color() const { return m_annotation.color; }
    void setColor(const QColor &color);
    QString strokeSize() const { return m_strokeSize; }
    void setStrokeSize(const QString &size);
    QColor guideColor() const { return m_guideColor; }
    void setGuideColor(const QColor &color);

    Q_INVOKABLE void beginStroke(double nx, double ny);
    Q_INVOKABLE void updateStroke(double nx, double ny);
    Q_INVOKABLE void setTextDraft(double nx, double ny, const QVariantMap &props);
    Q_INVOKABLE void moveTextDraft(double nx, double ny);
    Q_INVOKABLE void clear();

    Annotation currentAnnotation() const { return m_annotation; }
    void paint(QPainter *painter) override;

signals:
    void draftChanged();

private:
    bool m_active = false;
    QString m_strokeSize = "m";
    QColor m_guideColor = QColor("#ffd60a");
    Annotation m_annotation;
};
