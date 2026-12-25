#include "APMConfigRowsTest.h"

#include <memory>

#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtTest/QTest>

UT_REGISTER_TEST(APMConfigRowsTest)

namespace {

struct SupportedVehicle
{
    QString metaDataName;
    /// The APMConfigRowsPage.qml vehicle flags this vehicle sets
    QStringList flags;
};

const QList<SupportedVehicle> kSupportedVehicles{
    {QStringLiteral("Copter"), {QStringLiteral("multiRotor")}},
    {QStringLiteral("Plane"), {QStringLiteral("fixedWing"), QStringLiteral("vtol")}},
    {QStringLiteral("Rover"), {QStringLiteral("rover")}},
    {QStringLiteral("Sub"), {QStringLiteral("sub")}},
};

/// Every parameter name in the bundled metadata of any ArduPilot 4.x release of the vehicle
QSet<QString> bundledParamNames(const QString& vehicle)
{
    QSet<QString> names;
    for (int minor = 0; minor < 20; minor++) {
        QFile file(QStringLiteral(":/FirmwarePlugin/APM/APMParameterFactMetaData.%1.4.%2.json").arg(vehicle).arg(minor));
        if (!file.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonObject groups = QJsonDocument::fromJson(file.readAll()).object();
        for (const QJsonValue& group : groups) {
            const QStringList groupNames = group.toObject().keys();
            names.unite(QSet<QString>(groupNames.cbegin(), groupNames.cend()));
        }
    }
    return names;
}

bool shownOn(const QVariantMap& item, const SupportedVehicle& vehicle)
{
    const QVariant vehicles = item.value(QStringLiteral("vehicles"));
    if (!vehicles.isValid()) {
        return true;
    }
    for (const QVariant& flag : vehicles.toList()) {
        if (vehicle.flags.contains(flag.toString())) {
            return true;
        }
    }
    return false;
}

void addConditionParams(const QVariant& conditions, QStringList& params)
{
    for (const QVariant& condition : conditions.toList()) {
        const QVariantMap map = condition.toMap();
        params.append(map.value(QStringLiteral("param")).toString());
        if (map.contains(QStringLiteral("onlyIfMissing"))) {
            params.append(map.value(QStringLiteral("onlyIfMissing")).toString());
        }
    }
}

void addAlternativeParams(const QVariant& alternatives, QStringList& params)
{
    for (const QVariant& conditions : alternatives.toList()) {
        addConditionParams(conditions, params);
    }
}

QStringList cellParams(const QVariantMap& cell)
{
    QStringList params;
    if (cell.contains(QStringLiteral("param"))) {
        params.append(cell.value(QStringLiteral("param")).toString());
    }
    if (cell.contains(QStringLiteral("onlyIfMissing"))) {
        params.append(cell.value(QStringLiteral("onlyIfMissing")).toString());
    }
    for (const QVariant& param : cell.value(QStringLiteral("thresholdBar")).toList()) {
        params.append(param.toString());
    }
    for (const QVariant& linked : cell.value(QStringLiteral("linked")).toList()) {
        params.append(linked.toMap().value(QStringLiteral("param")).toString());
    }
    addConditionParams(cell.value(QStringLiteral("showWhen")), params);
    addAlternativeParams(cell.value(QStringLiteral("showWhenAny")), params);
    return params;
}

QStringList rowConditionParams(const QVariantMap& row)
{
    QStringList params;
    addConditionParams(row.value(QStringLiteral("activeWhen")), params);
    addAlternativeParams(row.value(QStringLiteral("activeWhenAny")), params);
    return params;
}

QVariantList loadRows(const QString& rowsFile, const QString& rowsFunction, QString& error)
{
    QQmlEngine engine;
    QQmlComponent component(&engine);
    const QString source = QStringLiteral("import QtQml\nimport \"%1\" as Rows\nQtObject { property var rows: Rows.%2() }\n").arg(rowsFile, rowsFunction);
    component.setData(source.toUtf8(), QUrl(QStringLiteral("qrc:/qml/QGroundControl/AutoPilotPlugins/APM/APMConfigRowsTest.qml")));
    const std::unique_ptr<QObject> object(component.create());
    if (!object) {
        error = component.errorString();
        return {};
    }

    QVariant rowsValue = object->property("rows");
    if (rowsValue.canConvert<QJSValue>()) {
        rowsValue = rowsValue.value<QJSValue>().toVariant();
    }
    return rowsValue.toList();
}

void addRowsFiles()
{
    QTest::addColumn<QString>("rowsFile");
    QTest::addColumn<QString>("rowsFunction");

    QTest::newRow("battery") << QStringLiteral("APMBatteryRows.js") << QStringLiteral("batteryRows");
    QTest::newRow("collision") << QStringLiteral("APMCollisionRows.js") << QStringLiteral("collisionRows");
    QTest::newRow("esc") << QStringLiteral("APMEscRows.js") << QStringLiteral("escRows");
    QTest::newRow("failsafes") << QStringLiteral("APMFailsafeRows.js") << QStringLiteral("failsafeRows");
    QTest::newRow("flightBehavior") << QStringLiteral("APMFlightBehaviorRows.js") << QStringLiteral("flightBehaviorRows");
    QTest::newRow("logging") << QStringLiteral("APMLoggingRows.js") << QStringLiteral("loggingRows");
    QTest::newRow("ports") << QStringLiteral("APMPortsRows.js") << QStringLiteral("portsRows");
    QTest::newRow("returnLand") << QStringLiteral("APMReturnLandRows.js") << QStringLiteral("returnLandRows");
    QTest::newRow("tuning") << QStringLiteral("APMTuningRows.js") << QStringLiteral("tuningRows");
}

}  // namespace

void APMConfigRowsTest::_rowParamsExistInSupportedFirmware_data()
{
    addRowsFiles();
}

// A misspelled or vehicle-mismatched name never exists on a vehicle, so its cell silently never shows. Each name a
// row uses must exist in some supported release of a vehicle the row or cell is shown on.
void APMConfigRowsTest::_rowParamsExistInSupportedFirmware()
{
    QFETCH(QString, rowsFile);
    QFETCH(QString, rowsFunction);

    QHash<QString, QSet<QString>> paramsByVehicle;
    for (const SupportedVehicle& vehicle : kSupportedVehicles) {
        paramsByVehicle.insert(vehicle.metaDataName, bundledParamNames(vehicle.metaDataName));
        QVERIFY2(!paramsByVehicle.value(vehicle.metaDataName).isEmpty(), qPrintable(QStringLiteral("no metadata for %1").arg(vehicle.metaDataName)));
    }

    QString error;
    const QVariantList rows = loadRows(rowsFile, rowsFunction, error);
    QVERIFY2(!rows.isEmpty(), qPrintable(error));

    const auto existsOnShownVehicle = [&](const QString& param, const QVariantMap& row, const QVariantMap& cell) {
        for (const SupportedVehicle& vehicle : kSupportedVehicles) {
            if (shownOn(row, vehicle) && shownOn(cell, vehicle) && paramsByVehicle.value(vehicle.metaDataName).contains(param)) {
                return true;
            }
        }
        return false;
    };

    QStringList missing;
    for (const QVariant& rowVariant : rows) {
        const QVariantMap row = rowVariant.toMap();
        const QString rowId = row.value(QStringLiteral("id")).toString();
        for (const QString& param : rowConditionParams(row)) {
            if (!existsOnShownVehicle(param, row, {})) {
                missing.append(QStringLiteral("%1 condition %2").arg(rowId, param));
            }
        }
        for (const QVariant& cellVariant : row.value(QStringLiteral("cells")).toList()) {
            const QVariantMap cell = cellVariant.toMap();
            for (const QString& param : cellParams(cell)) {
                if (!existsOnShownVehicle(param, row, cell)) {
                    missing.append(QStringLiteral("%1 cell %2").arg(rowId, param));
                }
            }
        }
    }

    QVERIFY2(missing.isEmpty(), qPrintable(missing.join(QStringLiteral(", "))));
}

void APMConfigRowsTest::_rowVehicleFlagsAreKnown_data()
{
    addRowsFiles();
}

// A misspelled flag matches no vehicle, so a cell listing it alongside a valid flag silently hides on that vehicle
void APMConfigRowsTest::_rowVehicleFlagsAreKnown()
{
    QFETCH(QString, rowsFile);
    QFETCH(QString, rowsFunction);

    QSet<QString> knownFlags;
    for (const SupportedVehicle& vehicle : kSupportedVehicles) {
        for (const QString& flag : vehicle.flags) {
            knownFlags.insert(flag);
        }
    }

    QString error;
    const QVariantList rows = loadRows(rowsFile, rowsFunction, error);
    QVERIFY2(!rows.isEmpty(), qPrintable(error));

    QStringList unknown;
    const auto checkFlags = [&](const QVariantMap& item, const QString& where) {
        for (const QVariant& flag : item.value(QStringLiteral("vehicles")).toList()) {
            if (!knownFlags.contains(flag.toString())) {
                unknown.append(QStringLiteral("%1 %2").arg(where, flag.toString()));
            }
        }
    };
    for (const QVariant& rowVariant : rows) {
        const QVariantMap row = rowVariant.toMap();
        const QString rowId = row.value(QStringLiteral("id")).toString();
        checkFlags(row, rowId);
        for (const QVariant& cellVariant : row.value(QStringLiteral("cells")).toList()) {
            const QVariantMap cell = cellVariant.toMap();
            checkFlags(cell, QStringLiteral("%1 cell %2").arg(rowId, cell.value(QStringLiteral("label")).toString()));
        }
    }

    QVERIFY2(unknown.isEmpty(), qPrintable(unknown.join(QStringLiteral(", "))));
}
