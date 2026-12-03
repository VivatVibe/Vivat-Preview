#include "projectfile.h"

#include <QBuffer>
#include <QDataStream>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSaveFile>
#include <algorithm>
#include <cstdint>
#include <zlib.h>

namespace ProjectFile {

namespace {

constexpr quint32 kLocalHeaderSig = 0x04034b50u;
constexpr quint32 kCentralHeaderSig = 0x02014b50u;
constexpr quint32 kEocdSig = 0x06054b50u;
constexpr quint16 kUtf8Flag = 0x0800u;

struct ZipEntry {
    QString name;
    QByteArray data;
    bool compress = false;
};

bool rawDeflate(const QByteArray &input, QByteArray &output) {
    output.clear();
    z_stream zs{};
    if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return false;

    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());

    QByteArray chunk(16384, Qt::Uninitialized);
    int ret = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
        zs.avail_out = static_cast<uInt>(chunk.size());
        ret = deflate(&zs, Z_FINISH);
        if (ret == Z_STREAM_ERROR) {
            deflateEnd(&zs);
            return false;
        }
        const int produced = chunk.size() - static_cast<int>(zs.avail_out);
        if (produced > 0)
            output.append(chunk.constData(), produced);
    } while (zs.avail_out == 0);

    deflateEnd(&zs);
    return ret == Z_STREAM_END;
}

bool rawInflate(const QByteArray &input, quint32 expectedSize, QByteArray &output) {
    output.clear();
    z_stream zs{};
    if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
        return false;

    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    zs.avail_in = static_cast<uInt>(input.size());

    if (expectedSize > 0 && expectedSize < 256u * 1024u * 1024u)
        output.reserve(static_cast<int>(expectedSize));

    QByteArray chunk(32768, Qt::Uninitialized);
    int ret = Z_OK;
    do {
        zs.next_out = reinterpret_cast<Bytef *>(chunk.data());
        zs.avail_out = static_cast<uInt>(chunk.size());
        ret = inflate(&zs, Z_NO_FLUSH);
        if (ret != Z_OK && ret != Z_STREAM_END) {
            inflateEnd(&zs);
            return false;
        }
        const int produced = chunk.size() - static_cast<int>(zs.avail_out);
        if (produced > 0)
            output.append(chunk.constData(), produced);
    } while (ret != Z_STREAM_END && zs.avail_out == 0);

    inflateEnd(&zs);
    return ret == Z_STREAM_END;
}

void writeU16(QByteArray &buf, quint16 v) {
    buf.append(static_cast<char>(v & 0xffu));
    buf.append(static_cast<char>((v >> 8) & 0xffu));
}

void writeU32(QByteArray &buf, quint32 v) {
    buf.append(static_cast<char>(v & 0xffu));
    buf.append(static_cast<char>((v >> 8) & 0xffu));
    buf.append(static_cast<char>((v >> 16) & 0xffu));
    buf.append(static_cast<char>((v >> 24) & 0xffu));
}

quint16 readU16(const QByteArray &buf, int offset) {
    if (offset < 0 || offset + 2 > buf.size())
        return 0;
    const auto *p = reinterpret_cast<const unsigned char *>(buf.constData() + offset);
    return static_cast<quint16>(p[0] | (static_cast<quint16>(p[1]) << 8));
}

quint32 readU32(const QByteArray &buf, int offset) {
    if (offset < 0 || offset + 4 > buf.size())
        return 0;
    const auto *p = reinterpret_cast<const unsigned char *>(buf.constData() + offset);
    return static_cast<quint32>(p[0]) |
           (static_cast<quint32>(p[1]) << 8) |
           (static_cast<quint32>(p[2]) << 16) |
           (static_cast<quint32>(p[3]) << 24);
}

bool writeZipAtomic(const QString &outputPath, const QVector<ZipEntry> &entries, QString *errorMessage) {
    const QFileInfo targetInfo(outputPath);
    QDir parentDir = targetInfo.dir();
    if (!parentDir.exists() && !parentDir.mkpath(".")) {
        if (errorMessage)
            *errorMessage = QObject::tr("Could not create destination folder: %1").arg(parentDir.path());
        return false;
    }

    QSaveFile out(outputPath);
    out.setDirectWriteFallback(false);
    if (!out.open(QIODevice::WriteOnly)) {
        if (errorMessage)
            *errorMessage = QObject::tr("Could not save project to %1: %2").arg(outputPath, out.errorString());
        return false;
    }

    struct CentralRecord {
        QByteArray nameBytes;
        quint16 method = 0;
        quint32 crc = 0;
        quint32 compSize = 0;
        quint32 uncompSize = 0;
        quint32 localOffset = 0;
    };

    QVector<CentralRecord> records;
    records.reserve(entries.size());
    quint64 offset = 0;

    for (const ZipEntry &entry : entries) {
        const QByteArray nameBytes = entry.name.toUtf8();
        const quint32 crc = static_cast<quint32>(
            crc32(0L, reinterpret_cast<const Bytef *>(entry.data.constData()), static_cast<uInt>(entry.data.size())));

        quint16 method = 0;
        QByteArray payload = entry.data;
        if (entry.compress && !entry.data.isEmpty()) {
            QByteArray deflated;
            if (rawDeflate(entry.data, deflated) && deflated.size() < entry.data.size()) {
                method = 8;
                payload = std::move(deflated);
            }
        }

        QByteArray localHdr;
        localHdr.reserve(30 + nameBytes.size());
        writeU32(localHdr, kLocalHeaderSig);
        writeU16(localHdr, 20); // version needed
        writeU16(localHdr, kUtf8Flag);
        writeU16(localHdr, method);
        writeU16(localHdr, 0); // mod time
        writeU16(localHdr, 0); // mod date
        writeU32(localHdr, crc);
        writeU32(localHdr, static_cast<quint32>(payload.size()));
        writeU32(localHdr, static_cast<quint32>(entry.data.size()));
        writeU16(localHdr, static_cast<quint16>(nameBytes.size()));
        writeU16(localHdr, 0); // extra length
        localHdr.append(nameBytes);

        if (out.write(localHdr) != localHdr.size() || out.write(payload) != payload.size()) {
            out.cancelWriting();
            if (errorMessage)
                *errorMessage = QObject::tr("Could not write project data to %1").arg(outputPath);
            return false;
        }

        CentralRecord rec;
        rec.nameBytes = nameBytes;
        rec.method = method;
        rec.crc = crc;
        rec.compSize = static_cast<quint32>(payload.size());
        rec.uncompSize = static_cast<quint32>(entry.data.size());
        rec.localOffset = static_cast<quint32>(offset);
        records.append(rec);

        offset += static_cast<quint64>(localHdr.size()) + static_cast<quint64>(payload.size());
    }

    const quint32 cdOffset = static_cast<quint32>(offset);
    QByteArray centralDir;
    for (const CentralRecord &rec : records) {
        writeU32(centralDir, kCentralHeaderSig);
        writeU16(centralDir, 20); // version made by
        writeU16(centralDir, 20); // version needed
        writeU16(centralDir, kUtf8Flag);
        writeU16(centralDir, rec.method);
        writeU16(centralDir, 0); // mod time
        writeU16(centralDir, 0); // mod date
        writeU32(centralDir, rec.crc);
        writeU32(centralDir, rec.compSize);
        writeU32(centralDir, rec.uncompSize);
        writeU16(centralDir, static_cast<quint16>(rec.nameBytes.size()));
        writeU16(centralDir, 0); // extra length
        writeU16(centralDir, 0); // comment length
        writeU16(centralDir, 0); // disk number start
        writeU16(centralDir, 0); // internal attrs
        writeU32(centralDir, 0); // external attrs
        writeU32(centralDir, rec.localOffset);
        centralDir.append(rec.nameBytes);
    }

    QByteArray eocd;
    writeU32(eocd, kEocdSig);
    writeU16(eocd, 0);
    writeU16(eocd, 0);
    writeU16(eocd, static_cast<quint16>(records.size()));
    writeU16(eocd, static_cast<quint16>(records.size()));
    writeU32(eocd, static_cast<quint32>(centralDir.size()));
    writeU32(eocd, cdOffset);
    writeU16(eocd, 0);

    if (out.write(centralDir) != centralDir.size() || out.write(eocd) != eocd.size() || !out.commit()) {
        out.cancelWriting();
        if (errorMessage)
            *errorMessage = QObject::tr("Could not save project to %1").arg(outputPath);
        return false;
    }
    return true;
}

bool readZip(const QString &projectPath, QHash<QString, QByteArray> &filesOut, QString *errorMessage) {
    filesOut.clear();
    QFile file(projectPath);
    if (!file.open(QIODevice::ReadOnly)) {
        if (errorMessage)
            *errorMessage = QObject::tr("Could not open project %1: %2").arg(QFileInfo(projectPath).fileName(), file.errorString());
        return false;
    }
    const QByteArray raw = file.readAll();
    if (raw.size() < 22) {
        if (errorMessage)
            *errorMessage = QObject::tr("Invalid project file: %1").arg(QFileInfo(projectPath).fileName());
        return false;
    }

    int eocdPos = -1;
    const int minPos = std::max(0, static_cast<int>(raw.size()) - 65557);
    for (int i = static_cast<int>(raw.size()) - 22; i >= minPos; --i) {
        if (readU32(raw, i) == kEocdSig) {
            eocdPos = i;
            break;
        }
    }
    if (eocdPos < 0) {
        if (errorMessage)
            *errorMessage = QObject::tr("Invalid project file: %1").arg(QFileInfo(projectPath).fileName());
        return false;
    }

    const quint16 entryCount = readU16(raw, eocdPos + 10);
    const quint32 cdSize = readU32(raw, eocdPos + 12);
    const quint32 cdOffset = readU32(raw, eocdPos + 16);
    if (cdOffset + cdSize > static_cast<quint64>(raw.size())) {
        if (errorMessage)
            *errorMessage = QObject::tr("Corrupted project archive: %1").arg(QFileInfo(projectPath).fileName());
        return false;
    }

    int pos = static_cast<int>(cdOffset);
    for (quint16 i = 0; i < entryCount; ++i) {
        if (pos + 46 > raw.size() || readU32(raw, pos) != kCentralHeaderSig) {
            if (errorMessage)
                *errorMessage = QObject::tr("Corrupted project archive: %1").arg(QFileInfo(projectPath).fileName());
            return false;
        }

        const quint16 method = readU16(raw, pos + 10);
        const quint32 expectedCrc = readU32(raw, pos + 16);
        const quint32 compSize = readU32(raw, pos + 20);
        const quint32 uncompSize = readU32(raw, pos + 24);
        const quint16 nameLen = readU16(raw, pos + 28);
        const quint16 extraLen = readU16(raw, pos + 30);
        const quint16 commentLen = readU16(raw, pos + 32);
        const quint32 localOffset = readU32(raw, pos + 42);

        if (pos + 46 + nameLen > raw.size())
            return false;

        const QString entryName = QString::fromUtf8(raw.constData() + pos + 46, nameLen);
        pos += 46 + nameLen + extraLen + commentLen;

        // Guard against Zip Slip path traversal.
        if (entryName.isEmpty() || entryName.startsWith('/') || entryName.contains(".."))
            continue;

        if (localOffset + 30 > static_cast<quint64>(raw.size()) || readU32(raw, static_cast<int>(localOffset)) != kLocalHeaderSig) {
            if (errorMessage)
                *errorMessage = QObject::tr("Corrupted project archive: %1").arg(QFileInfo(projectPath).fileName());
            return false;
        }

        const quint16 localNameLen = readU16(raw, static_cast<int>(localOffset) + 26);
        const quint16 localExtraLen = readU16(raw, static_cast<int>(localOffset) + 28);
        const quint64 dataPos = localOffset + 30 + localNameLen + localExtraLen;
        if (dataPos + compSize > static_cast<quint64>(raw.size())) {
            if (errorMessage)
                *errorMessage = QObject::tr("Corrupted project archive: %1").arg(QFileInfo(projectPath).fileName());
            return false;
        }

        const QByteArray compData = raw.mid(static_cast<int>(dataPos), static_cast<int>(compSize));
        QByteArray content;
        if (method == 0) {
            content = compData;
        } else if (method == 8) {
            if (!rawInflate(compData, uncompSize, content)) {
                if (errorMessage)
                    *errorMessage = QObject::tr("Could not decompress project entry: %1").arg(entryName);
                return false;
            }
        } else {
            if (errorMessage)
                *errorMessage = QObject::tr("Unsupported compression method in project file.");
            return false;
        }

        const quint32 actualCrc = static_cast<quint32>(
            crc32(0L, reinterpret_cast<const Bytef *>(content.constData()), static_cast<uInt>(content.size())));
        if (actualCrc != expectedCrc) {
            if (errorMessage)
                *errorMessage = QObject::tr("Corrupted project entry: %1").arg(entryName);
            return false;
        }

        filesOut.insert(entryName, content);
    }

    return true;
}

QJsonObject annotationToJson(const Annotation &ann) {
    QJsonObject obj;
    obj.insert("tool", ann.tool);
    obj.insert("p1x", ann.p1.x());
    obj.insert("p1y", ann.p1.y());
    obj.insert("p2x", ann.p2.x());
    obj.insert("p2y", ann.p2.y());
    obj.insert("color", ann.color.name(QColor::HexArgb));
    obj.insert("strokeFactor", ann.strokeFactor);

    if (!ann.points.isEmpty()) {
        QJsonArray pts;
        for (const QPointF &pt : ann.points) {
            QJsonArray pair;
            pair.append(pt.x());
            pair.append(pt.y());
            pts.append(pair);
        }
        obj.insert("points", pts);
    }

    if (ann.tool == "text") {
        obj.insert("text", ann.text);
        obj.insert("fontFamily", ann.fontFamily);
        obj.insert("fontSizePt", ann.fontSizePt);
        obj.insert("bold", ann.bold);
        obj.insert("italic", ann.italic);
        obj.insert("underline", ann.underline);
        obj.insert("strikeout", ann.strikeout);
        obj.insert("align", ann.align);
        obj.insert("backgroundStyle", ann.backgroundStyle);
        obj.insert("backgroundColor", ann.backgroundColor.name(QColor::HexArgb));
        obj.insert("autoBackground", ann.autoBackground);
        obj.insert("opacity", ann.opacity);
        obj.insert("lineHeight", ann.lineHeight);
        obj.insert("letterSpacing", ann.letterSpacing);
        obj.insert("rotation", ann.rotation);
        obj.insert("maxWidthFactor", ann.maxWidthFactor);
    }
    return obj;
}

Annotation annotationFromJson(const QJsonObject &obj) {
    Annotation ann;
    ann.tool = obj.value("tool").toString();
    ann.p1 = QPointF(obj.value("p1x").toDouble(), obj.value("p1y").toDouble());
    ann.p2 = QPointF(obj.value("p2x").toDouble(), obj.value("p2y").toDouble());
    const QColor c(obj.value("color").toString("#ff453a"));
    ann.color = c.isValid() ? c : QColor("#ff453a");
    ann.strokeFactor = obj.value("strokeFactor").toDouble(0.0048);

    const QJsonArray pts = obj.value("points").toArray();
    for (const QJsonValue &v : pts) {
        const QJsonArray pair = v.toArray();
        if (pair.size() == 2)
            ann.points.append(QPointF(pair.at(0).toDouble(), pair.at(1).toDouble()));
    }

    if (ann.tool == "text") {
        ann.text = obj.value("text").toString();
        ann.fontFamily = obj.value("fontFamily").toString();
        ann.fontSizePt = obj.value("fontSizePt").toInt(42);
        ann.bold = obj.value("bold").toBool(false);
        ann.italic = obj.value("italic").toBool(false);
        ann.underline = obj.value("underline").toBool(false);
        ann.strikeout = obj.value("strikeout").toBool(false);
        ann.align = obj.value("align").toString("left");
        ann.backgroundStyle = obj.value("backgroundStyle").toString("pill");
        const QColor bg(obj.value("backgroundColor").toString("#cc0e0e12"));
        ann.backgroundColor = bg.isValid() ? bg : QColor(14, 14, 18, 200);
        ann.autoBackground = obj.value("autoBackground").toBool(true);
        ann.opacity = std::clamp(obj.value("opacity").toDouble(1.0), 0.1, 1.0);
        ann.lineHeight = std::clamp(obj.value("lineHeight").toDouble(1.32), 0.9, 2.4);
        ann.letterSpacing = std::clamp(obj.value("letterSpacing").toDouble(0.0), -2.0, 20.0);
        ann.rotation = std::clamp(obj.value("rotation").toDouble(0.0), -180.0, 180.0);
        ann.maxWidthFactor = std::clamp(obj.value("maxWidthFactor").toDouble(0.85), 0.2, 0.95);
    }
    return ann;
}

QJsonObject editStateToJson(const EditState &edit) {
    QJsonObject obj;
    obj.insert("rotation", edit.rotation);
    obj.insert("flipH", edit.flipH);
    obj.insert("flipV", edit.flipV);
    if (!edit.cropRect.isEmpty()) {
        QJsonObject crop;
        crop.insert("x", edit.cropRect.x());
        crop.insert("y", edit.cropRect.y());
        crop.insert("w", edit.cropRect.width());
        crop.insert("h", edit.cropRect.height());
        obj.insert("cropRect", crop);
    }
    if (!edit.resizeTarget.isEmpty()) {
        QJsonObject rs;
        rs.insert("w", edit.resizeTarget.width());
        rs.insert("h", edit.resizeTarget.height());
        obj.insert("resizeTarget", rs);
    }
    if (!edit.color.isIdentity()) {
        QJsonObject col;
        col.insert("exposure", edit.color.exposure);
        col.insert("contrast", edit.color.contrast);
        col.insert("saturation", edit.color.saturation);
        col.insert("brightness", edit.color.brightness);
        obj.insert("color", col);
    }
    if (!edit.annotations.isEmpty()) {
        QJsonArray anns;
        for (const Annotation &ann : edit.annotations)
            anns.append(annotationToJson(ann));
        obj.insert("annotations", anns);
    }
    return obj;
}

EditState editStateFromJson(const QJsonObject &obj) {
    EditState edit;
    edit.rotation = ((obj.value("rotation").toInt(0) % 360) + 360) % 360;
    edit.flipH = obj.value("flipH").toBool(false);
    edit.flipV = obj.value("flipV").toBool(false);

    const QJsonObject crop = obj.value("cropRect").toObject();
    if (crop.value("w").toInt() > 0 && crop.value("h").toInt() > 0)
        edit.cropRect = QRect(crop.value("x").toInt(), crop.value("y").toInt(),
                              crop.value("w").toInt(), crop.value("h").toInt());

    const QJsonObject rs = obj.value("resizeTarget").toObject();
    if (rs.value("w").toInt() > 0 && rs.value("h").toInt() > 0)
        edit.resizeTarget = QSize(rs.value("w").toInt(), rs.value("h").toInt());

    const QJsonObject col = obj.value("color").toObject();
    edit.color.exposure = std::clamp(col.value("exposure").toDouble(0.0), -1.0, 1.0);
    edit.color.contrast = std::clamp(col.value("contrast").toDouble(0.0), -1.0, 1.0);
    edit.color.saturation = std::clamp(col.value("saturation").toDouble(0.0), -1.0, 1.0);
    edit.color.brightness = std::clamp(col.value("brightness").toDouble(0.0), -1.0, 1.0);

    const QJsonArray anns = obj.value("annotations").toArray();
    for (const QJsonValue &v : anns) {
        if (v.isObject()) {
            const Annotation a = annotationFromJson(v.toObject());
            if (!a.tool.isEmpty())
                edit.annotations.append(a);
        }
    }
    return edit;
}

} // namespace

bool isProjectFile(const QString &path) {
    return QFileInfo(path).suffix().compare(QStringLiteral("vprev"), Qt::CaseInsensitive) == 0;
}

bool save(const QString &outputPath,
          const ProjectDocument &doc,
          const QImage &previewImage,
          QString *errorMessage) {
    if (doc.pages.isEmpty()) {
        if (errorMessage)
            *errorMessage = QObject::tr("Nothing to save in project.");
        return false;
    }

    QVector<ZipEntry> entries;
    QHash<QString, QString> sourceToAsset;
    int nextAssetIndex = 1;

    QJsonArray pagesJson;
    for (const ProjectPage &page : doc.pages) {
        QString assetName = sourceToAsset.value(page.sourcePath);
        if (assetName.isEmpty()) {
            QFile src(page.sourcePath);
            if (!src.open(QIODevice::ReadOnly)) {
                if (errorMessage)
                    *errorMessage = QObject::tr("Could not read source file %1: %2")
                                        .arg(QFileInfo(page.sourcePath).fileName(), src.errorString());
                return false;
            }
            const QByteArray bytes = src.readAll();
            QString ext = QFileInfo(page.sourcePath).suffix().toLower();
            if (ext.isEmpty())
                ext = page.isPdfPage ? QStringLiteral("pdf") : QStringLiteral("png");
            assetName = QStringLiteral("assets/asset-%1.%2").arg(nextAssetIndex++, 3, 10, QLatin1Char('0')).arg(ext);
            sourceToAsset.insert(page.sourcePath, assetName);

            const bool shouldCompress = (ext == "bmp" || ext == "svg" || ext == "tif" || ext == "tiff");
            entries.append({assetName, bytes, shouldCompress});
        }

        QJsonObject pageObj;
        pageObj.insert("isPdfPage", page.isPdfPage);
        pageObj.insert("asset", assetName);
        pageObj.insert("originalFileName",
                       page.originalFileName.isEmpty() ? QFileInfo(page.sourcePath).fileName() : page.originalFileName);
        pageObj.insert("sourcePageIndex", page.sourcePageIndex);
        pageObj.insert("edit", editStateToJson(page.edit));
        pagesJson.append(pageObj);
    }

    QJsonObject manifest;
    manifest.insert("formatVersion", 1);
    manifest.insert("application", QStringLiteral("Vivat-Preview"));
    manifest.insert("isPdfMode", doc.isPdfMode);
    manifest.insert("currentIndex", std::clamp(doc.currentIndex, 0, static_cast<int>(doc.pages.size()) - 1));
    manifest.insert("pages", pagesJson);

    entries.prepend({QStringLiteral("manifest.json"), QJsonDocument(manifest).toJson(QJsonDocument::Indented), true});

    if (!previewImage.isNull()) {
        QImage thumb = previewImage;
        if (thumb.width() > 1024 || thumb.height() > 1024)
            thumb = thumb.scaled(1024, 1024, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        if (thumb.save(&buf, "PNG"))
            entries.append({QStringLiteral("preview.png"), pngBytes, false});
    }

    return writeZipAtomic(outputPath, entries, errorMessage);
}

bool load(const QString &projectPath,
          const QString &extractDir,
          ProjectDocument &outDoc,
          QString *errorMessage) {
    outDoc = {};
    QHash<QString, QByteArray> archive;
    if (!readZip(projectPath, archive, errorMessage))
        return false;

    if (!archive.contains(QStringLiteral("manifest.json"))) {
        if (errorMessage)
            *errorMessage = QObject::tr("Project file is missing manifest.json.");
        return false;
    }

    const QJsonDocument jdoc = QJsonDocument::fromJson(archive.value(QStringLiteral("manifest.json")));
    if (!jdoc.isObject()) {
        if (errorMessage)
            *errorMessage = QObject::tr("Invalid project manifest.");
        return false;
    }

    const QJsonObject root = jdoc.object();
    const QJsonArray pagesArr = root.value("pages").toArray();
    if (pagesArr.isEmpty()) {
        if (errorMessage)
            *errorMessage = QObject::tr("Project contains no pages or images.");
        return false;
    }

    QDir dir(extractDir);
    if (!dir.exists() && !dir.mkpath(".")) {
        if (errorMessage)
            *errorMessage = QObject::tr("Could not prepare temporary workspace for project.");
        return false;
    }

    QHash<QString, QString> extractedPaths;
    outDoc.isPdfMode = root.value("isPdfMode").toBool(false);
    outDoc.currentIndex = root.value("currentIndex").toInt(0);

    for (const QJsonValue &val : pagesArr) {
        if (!val.isObject())
            continue;
        const QJsonObject pageObj = val.toObject();
        const QString assetName = pageObj.value("asset").toString();
        if (assetName.isEmpty() || !archive.contains(assetName)) {
            if (errorMessage)
                *errorMessage = QObject::tr("Project asset is missing: %1").arg(assetName);
            return false;
        }

        QString localPath = extractedPaths.value(assetName);
        if (localPath.isEmpty()) {
            const QString fileName = QFileInfo(assetName).fileName();
            localPath = dir.filePath(fileName);
            QFile out(localPath);
            if (!out.open(QIODevice::WriteOnly)) {
                if (errorMessage)
                    *errorMessage = QObject::tr("Could not unpack project asset: %1").arg(fileName);
                return false;
            }
            const QByteArray &bytes = archive.value(assetName);
            if (out.write(bytes) != bytes.size()) {
                if (errorMessage)
                    *errorMessage = QObject::tr("Could not unpack project asset: %1").arg(fileName);
                return false;
            }
            extractedPaths.insert(assetName, localPath);
        }

        ProjectPage page;
        page.isPdfPage = pageObj.value("isPdfPage").toBool(false);
        page.sourcePath = localPath;
        page.originalFileName = pageObj.value("originalFileName").toString();
        page.sourcePageIndex = std::max(0, pageObj.value("sourcePageIndex").toInt(0));
        page.edit = editStateFromJson(pageObj.value("edit").toObject());
        outDoc.pages.append(page);
    }

    if (outDoc.pages.isEmpty()) {
        if (errorMessage)
            *errorMessage = QObject::tr("Project contains no valid pages.");
        return false;
    }

    outDoc.currentIndex = std::clamp(outDoc.currentIndex, 0, static_cast<int>(outDoc.pages.size()) - 1);
    return true;
}

} // namespace ProjectFile
