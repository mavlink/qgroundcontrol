#pragma once

#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QPainter>
#include <QtQuick/QQuickImageProvider>

#include "Common.h"

namespace GeometryImage {

/**
 * Renders an image of an airframe geometry (currently only multirotor)
 */
class VehicleGeometryImageProvider : public QQuickImageProvider
{
public:
    static constexpr const char* ProviderId = "actuators";

    struct ImagePosition
    {
        ActuatorGeometry::Type type;
        int index;
        QPointF position;
        float radius;
    };

    void drawAxisIndicator(QPainter& p, const QPointF& origin, float fontSize, const QColor& color);

    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requestedSize) override;

    /// Belongs to the QML engine it is added to, and is created again after that engine is gone
    static VehicleGeometryImageProvider* instance();

    void setPalette(const QColor& textColor, bool lightTheme)
    {
        _textColor = textColor;
        _lightTheme = lightTheme;
    }

    int getHighlightedMotorIndexAtPos(const QSizeF& displaySize, const QPointF& position);

    QList<ActuatorGeometry>& actuators() { return _actuators; }

    int numMotors() const;

private:
    VehicleGeometryImageProvider();
    ~VehicleGeometryImageProvider() = default;

    QList<ActuatorGeometry> _actuators{};

    QSize _imageSize;                                ///< size of the image requested, used to scale click positions
    QList<ImagePosition> _actuatorImagePositions{};  ///< highlighted actuators image positions
    QColor _textColor = Qt::white;
    bool _lightTheme = false;
};

}  // namespace GeometryImage
