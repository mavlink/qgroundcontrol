#include <QtCore/QApplicationStatic>
#include <QtCore/QCoreApplication>
#include <QtQml/QQmlApplicationEngine>
#include <QtQml/QQmlContext>

#include "QGCCorePlugin.h"

namespace {

class CustomPlugin final : public QGCCorePlugin
{
public:
    void paletteOverride(const QString& name, QGCPalette::PaletteColorInfo_t& colors) override
    {
        if (name == QStringLiteral("window")) {
            colors[QGCPalette::globalTheme()][QGCPalette::ColorGroupEnabled] = Qt::magenta;
        }
    }
};

Q_APPLICATION_STATIC(CustomPlugin, customPlugin)

}  // namespace

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    auto* const standard = QGCCorePlugin::instance();
    QGCCorePlugin::setApplicationServices({
        .customInstance = []() -> QGCCorePlugin* { return customPlugin(); },
        .showVehiclePreferences = [] { return false; },
        .joystickManager = []() -> QObject* { return QCoreApplication::instance(); },
    });
    auto* const plugin = QGCCorePlugin::instance();
    if (plugin != customPlugin() || plugin->showInitialSetupVehiclePreferences()) {
        return 1;
    }
    QGCPalette palette;
    if (palette.window() != QColor(Qt::magenta)) {
        return 2;
    }
    auto* const engine = plugin->createQmlApplicationEngine(&app);
    const auto joystick = engine->rootContext()->contextProperty(QStringLiteral("joystickManager"));
    plugin->destroyQmlApplicationEngine(engine);
    if (joystick.value<QObject*>() != &app) {
        return 3;
    }
    QGCCorePlugin::setApplicationServices({});
    return QGCCorePlugin::instance() == standard ? 0 : 4;
}
