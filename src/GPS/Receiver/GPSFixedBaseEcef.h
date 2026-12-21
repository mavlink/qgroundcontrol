#pragma once

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtQmlIntegration/QtQmlIntegration>

#include "Fact.h"

class RTKSettings;

/// Edits all three coordinates together. A partially entered point must never configure a base.
class GPSFixedBaseEcef : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_MOC_INCLUDE("RTKSettings.h")
    // clang-format off
    Q_PROPERTY(Fact* x READ x CONSTANT FINAL)
    Q_PROPERTY(Fact* y READ y CONSTANT FINAL)
    Q_PROPERTY(Fact* z READ z CONSTANT FINAL)

    Q_PROPERTY(RTKSettings* settings READ settings WRITE setSettings NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool         dirty    READ dirty                     NOTIFY dirtyChanged FINAL)
    // clang-format on

public:
    explicit GPSFixedBaseEcef(QObject* parent = nullptr);

    RTKSettings* settings() const { return _settings; }
    void setSettings(RTKSettings* settings);

    Fact* x() { return &_xFact; }
    Fact* y() { return &_yFact; }
    Fact* z() { return &_zFact; }
    bool dirty() const { return _dirty; }

    Q_INVOKABLE bool apply();
    Q_INVOKABLE void reset();

signals:
    void settingsChanged();
    void dirtyChanged();

private:
    void _setDirty(bool dirty);

    QPointer<RTKSettings> _settings;
    Fact _xFact = Fact(0, QStringLiteral("fixedBasePositionEcefX"), FactMetaData::valueTypeDouble);
    Fact _yFact = Fact(0, QStringLiteral("fixedBasePositionEcefY"), FactMetaData::valueTypeDouble);
    Fact _zFact = Fact(0, QStringLiteral("fixedBasePositionEcefZ"), FactMetaData::valueTypeDouble);
    bool _updating = false;
    bool _dirty = false;
};
