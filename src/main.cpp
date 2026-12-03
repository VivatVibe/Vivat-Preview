// omarchy-preview — Image & PDF preview and effortless printing for Omarchy.

#include <QGuiApplication>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "markup.h"
#include "portalfilepicker.h"
#include "printrenderer.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // Headless CLI commands run without a display server.
    if (Cli::isHeadlessCommand(argc, argv) && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName("omarchy-preview");
    app.setApplicationVersion("0.8.0");

    QStringList guiFiles;
    if (const auto exitCode = Cli::run(app.arguments(), guiFiles))
        return *exitCode;

    // Matches the window to omarchy-preview.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon.
    app.setDesktopFileName("omarchy-preview");
    app.setWindowIcon(QIcon::fromTheme("omarchy-preview"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    PortalFilePicker filePicker;
    Backend backend(&filePicker);
    if (!guiFiles.isEmpty())
        backend.openFiles(guiFiles);

    qmlRegisterType<PrintPreviewItem>("OmarchyPreview", 1, 0, "PrintPreview");
    qmlRegisterType<MarkupDraftItem>("OmarchyPreview", 1, 0, "MarkupDraft");

    QQmlApplicationEngine engine;
    engine.addImageProvider("preview", new PreviewImageProvider(&backend));
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    // `omarchy agent look app` runs the app offscreen with OMARCHY_LOOK_SCREENSHOT
    // set so agents can verify layout and Thai rendering without a display.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()) {
                        const QVariant seqProp = shortcut->property("sequence");
                        const QVariant seqsProp = shortcut->property("sequences");
                        bool match = !seqProp.toString().isEmpty() && QKeySequence(seqProp.toString()) == key;
                        if (!match && seqsProp.isValid()) {
                            for (const QVariant &v : seqsProp.toList()) {
                                if (QKeySequence(v.toString()) == key) {
                                    match = true;
                                    break;
                                }
                            }
                        }
                        if (match) {
                            QMetaObject::invokeMethod(shortcut, "activated");
                            break;
                        }
                    }
                }
            });
        }
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
