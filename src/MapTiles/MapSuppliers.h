#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QSizeF>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>

class QGeoCoordinate;
class QNetworkAccessManager;
class RuntimeScheduler;

/// Who supplied the map data of an area, from the lists that Esri publishes of its maps (MapProvider::supplierListUrl).
/// A list is fetched whole when it is first needed, so its server is not told which area is shown.
class MapSuppliers : public QObject
{
    Q_OBJECT

public:
    /// After a list could not be fetched, as without an internet connection
    static constexpr std::chrono::seconds kRetryInterval{60};

    /// \a scheduler tells the time, and is not owned
    explicit MapSuppliers(RuntimeScheduler* scheduler = nullptr, QObject* parent = nullptr);
    ~MapSuppliers() override;

    /// The suppliers for a view around \a center, those that matter most first. Empty while the list is not there: it is
    /// then fetched, unless that failed within kRetryInterval.
    QStringList suppliersAt(const QUrl& listUrl, const QGeoCoordinate& center, double zoomLevel, const QSizeF& viewportSize);

    /// Not owned
    void setNetworkManager(QNetworkAccessManager* networkManager) { _networkManager = networkManager; }

    /// Whether to download lists when no network manager is set. On unless a test run turns it off.
    static void setListDownloadsEnabled(bool enabled) { _listDownloadsEnabled = enabled; }

signals:
    /// suppliersAt can now tell more
    void listFetched();

private:
    /// An area that a supplier has data of, in degrees
    struct Area
    {
        qsizetype supplier = 0;  ///< index in SupplierList::names
        double south = 0.;
        double west = 0.;
        double north = 0.;
        double east = 0.;
        int minZoom = 0;
        int maxZoom = 0;
        double score = 0.;
    };

    struct SupplierList
    {
        QStringList names;
        QList<Area> areas;
        bool fetching = false;
        quint64 retryAtUs = 0;
    };

    void _fetch(const QUrl& listUrl);
    /// Nothing if \a json is no such list, such as the sign-in page of a captive portal
    static std::optional<SupplierList> _parse(const QByteArray& json);

    static inline bool _listDownloadsEnabled = true;

    RuntimeScheduler* const _scheduler;
    QNetworkAccessManager* _networkManager = nullptr;
    QHash<QUrl, SupplierList> _lists;
};
