#pragma once

#include "imageops.h"

#include <QImage>
#include <QString>
#include <QVector>

struct ProjectPage {
    bool isPdfPage = false;
    QString sourcePath;
    QString originalFileName;
    int sourcePageIndex = 0;
    EditState edit;
};

struct ProjectDocument {
    int currentIndex = 0;
    bool isPdfMode = false;
    QVector<ProjectPage> pages;
};

// Portable, self-contained Vivat-Preview project bundle (.vprev).
// Uses a standard ZIP container storing manifest.json (UTF-8 edits, Thai text
// annotations, fonts, styling, color adjustments, crops, and page order),
// preview.png, and embedded original source assets so projects can be moved
// across machines and re-edited nondestructively.
namespace ProjectFile {

bool isProjectFile(const QString &path);

bool save(const QString &outputPath,
          const ProjectDocument &doc,
          const QImage &previewImage = QImage(),
          QString *errorMessage = nullptr);

bool load(const QString &projectPath,
          const QString &extractDir,
          ProjectDocument &outDoc,
          QString *errorMessage = nullptr);

} // namespace ProjectFile
