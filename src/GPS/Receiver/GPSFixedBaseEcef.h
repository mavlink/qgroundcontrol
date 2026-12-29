#pragma once

#include <optional>

#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtQmlIntegration/qqmlintegration.h>

#include "Fact.h"
#include "RTKSettings.h"

/// Edits all three coordinates together. A partially entered point must never configure a base.
class GPSFixedBaseEcef : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    // clang-format off
    Q_PROPERTY(Fact* x READ x CONSTANT FINAL)
    Q_PROPERTY(Fact* y READ y CONSTANT FINAL)
    Q_PROPERTY(Fact* z READ z CONSTANT FINAL)

    Q_PROPERTY(RTKSettings* settings   READ settings WRITE setSettings NOTIFY settingsChanged FINAL)
    Q_PROPERTY(bool         dirty      READ dirty                      NOTIFY dirtyChanged    FINAL)
    Q_PROPERTY(bool         hasPreview READ hasPreview                 NOTIFY previewChanged  FINAL)
    Q_PROPERTY(RTKBaseSite  preview    READ preview                    NOTIFY previewChanged  FINAL)
    // clang-format on

public:
    explicit GPSFixedBaseEcef(QObject* parent = nullptr);

    RTKSettings* settings() const { return _settings; }
    void setSettings(RTKSettings* settings);

    Fact* x() { return &_xFact; }
    Fact* y() { return &_yFact; }
    Fact* z() { return &_zFact; }
    bool dirty() const { return _dirty; }
    bool hasPreview() const { return _preview.has_value(); }
    RTKBaseSite preview() const { return _preview.value_or(RTKBaseSite{}); }

    Q_INVOKABLE bool apply();
    Q_INVOKABLE void reset();
    Q_INVOKABLE bool pasteCoordinates();
    /// Stage a complete, valid triple. A malformed paste leaves any draft untouched.
    [[nodiscard]] bool stageCoordinates(const QString& text);

signals:
    void settingsChanged();
    void dirtyChanged();
    void previewChanged();
    void axesReset();

private:
    void _updatePreview(bool dirty);

    QPointer<RTKSettings> _settings;
    std::optional<RTKBaseSite> _preview;
    Fact _xFact = Fact(0, QStringLiteral("fixedBasePositionEcefX"), FactMetaData::valueTypeDouble);
    Fact _yFact = Fact(0, QStringLiteral("fixedBasePositionEcefY"), FactMetaData::valueTypeDouble);
    Fact _zFact = Fact(0, QStringLiteral("fixedBasePositionEcefZ"), FactMetaData::valueTypeDouble);
    bool _updating = false;
    bool _dirty = false;
};
