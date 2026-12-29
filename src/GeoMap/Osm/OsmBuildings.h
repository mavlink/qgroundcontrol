#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtQmlIntegration/qqmlintegration.h>

class OsmParserThread;

/// The buildings of the OpenStreetMap file chosen in the settings, for the map to draw
class OsmBuildings : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // clang-format off
    Q_PROPERTY(QVariantList tiles READ tiles NOTIFY tilesChanged)
    // clang-format on

public:
    explicit OsmBuildings(QObject* parent = nullptr);
    ~OsmBuildings() override;

    /// BuildingTile list, empty while there is no file or it is loading
    QVariantList tiles() const { return _tiles; }

signals:
    void tilesChanged();

private:
    void _load();
    void _fileParsed(bool isValid);
    void _updateTiles();
    void _setTiles(const QVariantList& tiles);

    OsmParserThread* _parser = nullptr;  ///< Created for the first file. Its results are only safe to read while it is idle
    bool _parsing = false;
    bool _loaded = false;
    QString _filePath;
    QVariantList _tiles;
};
