#include "TerrainProfileChart.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QtGui/QPainter>
#include <QtGui/QPainterPath>

namespace {

// Marks a stretch however narrow it is
constexpr double kMinimumStretchWidth = 3;

}  // namespace

TerrainProfileChart::TerrainProfileChart(QQuickItem* parent)
    : QQuickPaintedItem(parent)
{
    setAntialiasing(true);
    connect(this, &TerrainProfileChart::viewChanged, this, &TerrainProfileChart::_updateScale);
    connect(this, &TerrainProfileChart::styleChanged, this, [this] { update(); });
}

void TerrainProfileChart::setTerrainProfile(TerrainProfile* terrainProfile)
{
    if (terrainProfile == _terrainProfile) {
        return;
    }
    if (_terrainProfile) {
        disconnect(_terrainProfile, nullptr, this, nullptr);
    }
    _terrainProfile = terrainProfile;
    if (_terrainProfile) {
        connect(_terrainProfile, &TerrainProfile::profileChanged, this, &TerrainProfileChart::_updateScale);
    }
    emit terrainProfileChanged();
    _updateScale();
}

void TerrainProfileChart::setMissionSight(MissionSight* missionSight)
{
    if (missionSight == _missionSight) {
        return;
    }
    if (_missionSight) {
        disconnect(_missionSight, nullptr, this, nullptr);
    }
    _missionSight = missionSight;
    if (_missionSight) {
        connect(_missionSight, &MissionSight::resultChanged, this, [this] {
            if (_showAltitudes) {
                _updateScale();
            }
        });
        connect(_missionSight, &QObject::destroyed, this, [this] {
            emit missionSightChanged();
            _updateScale();
        });
    }
    emit missionSightChanged();
    _updateScale();
}

// Of the whole mission, so that it doesn't change with the zoom
void TerrainProfileChart::_updateScale()
{
    update();
    if (!_terrainProfile) {
        return;
    }

    double lowest = qQNaN();
    double highest = qQNaN();
    for (const TerrainProfile::Leg& leg : _terrainProfile->legs()) {
        for (const TerrainClearance::Sample& sample : leg.samples) {
            const double value = _valueOf(sample);
            lowest = std::fmin(lowest, value);
            highest = std::fmax(highest, value);
            if (_showAltitudes) {
                lowest = std::fmin(lowest, sample.terrainAlt);
                highest = std::fmax(highest, sample.terrainAlt);
            }
        }
    }

    double minimumValue = 0;
    double maximumValue = 1;
    if (_showAltitudes) {
        if (!std::isnan(lowest)) {
            const double room = std::max((highest - lowest) * 0.1, 1.0);
            minimumValue = lowest - room;
            maximumValue = highest + room;
            if (_missionSight && (_missionSight->maxSightAltitude() > highest)) {
                // A nearby obstruction can put the sight line far above the route. Keep at least half the chart for the flight.
                maximumValue = std::min(_missionSight->maxSightAltitude() + room, maximumValue + (maximumValue - minimumValue));
            }
        }
    } else {
        maximumValue = TerrainClearance::scaleTop(_terrainProfile->minimumClearance(), _terrainProfile->result().lowest, highest);
        // Always shows some ground. A deep hit is cut off as high stretches are.
        minimumValue = std::clamp(std::isnan(lowest) ? 0.0 : lowest * 1.2, -maximumValue / 2, -maximumValue / 8);
    }

    if ((minimumValue != _minimumValue) || (maximumValue != _maximumValue)) {
        _minimumValue = minimumValue;
        _maximumValue = maximumValue;
        emit valueRangeChanged();
    }
}

double TerrainProfileChart::_xOf(double distance) const
{
    const double length = _viewEnd - _viewBegin;
    return length > 0 ? ((distance - _viewBegin) / length) * width() : 0;
}

double TerrainProfileChart::_yOf(double value) const
{
    return height() * (1 - ((value - _minimumValue) / (_maximumValue - _minimumValue)));
}

QRectF TerrainProfileChart::_rectOf(const TerrainClearance::Range& range, double minimumWidth) const
{
    const double begin = _xOf(range.begin);
    const double end = _xOf(range.end);
    const double widen = std::max(minimumWidth - (end - begin), 0.0) / 2;
    return QRectF(QPointF(begin - widen, 0), QPointF(end + widen, height()));
}

template <typename Value>
QList<QPolygonF> TerrainProfileChart::_linesOf(Value value) const
{
    QList<QPolygonF> lines;
    bool broken = true;
    for (const TerrainProfile::Leg& leg : _terrainProfile->legs()) {
        if (leg.samples.isEmpty()) {
            broken = true;
            continue;
        }
        // A leg out of view needs no points, but the lines on either side of it must not be joined
        if ((leg.end() < _viewBegin) || (leg.begin > _viewEnd)) {
            broken = true;
            continue;
        }
        for (const TerrainClearance::Sample& sample : leg.samples) {
            const double y = value(sample);
            if (std::isnan(y)) {
                broken = true;
                continue;
            }
            if (broken) {
                lines.append(QPolygonF());
                broken = false;
            }
            lines.last().append(QPointF(_xOf(leg.begin + sample.distance), _yOf(y)));
        }
    }
    return lines;
}

void TerrainProfileChart::paint(QPainter* painter)
{
    if (!_terrainProfile || (_viewEnd <= _viewBegin) || (width() <= 0) || (height() <= 0)) {
        return;
    }
    painter->setClipRect(boundingRect());

    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setPen(QPen(_gridColor, 1));
    for (const double value : std::as_const(_gridValues)) {
        const double y = _yOf(value);
        painter->drawLine(QPointF(0, y), QPointF(width(), y));
    }
    painter->setRenderHint(QPainter::Antialiasing, true);

    for (const TerrainClearance::Stretch& stretch : _terrainProfile->result().stretches) {
        QColor color = stretch.level == TerrainClearance::Level::Hit ? _hitColor : _lowColor;
        color.setAlphaF(stretch.level == TerrainClearance::Level::Hit ? 0.38f : 0.2f);
        painter->fillRect(_rectOf(stretch, kMinimumStretchWidth), color);
    }

    _paintGround(painter);
    if (_showAltitudes && _missionSight && (_missionSight->status() == MissionSight::Status::Ready)) {
        _paintSight(painter);
    }
    _paintMissing(painter);

    if (_showMinimumLine && _terrainProfile->clearanceSupported()) {
        painter->setPen(QPen(_minimumLineColor, 1.5, Qt::DashLine));
        const double minimum = _terrainProfile->minimumClearance();
        if (_showAltitudes) {
            for (const QPolygonF& line : _linesOf([minimum](const TerrainClearance::Sample& sample) { return sample.terrainAlt + minimum; })) {
                painter->drawPolyline(line);
            }
        } else {
            painter->drawLine(QPointF(0, _yOf(minimum)), QPointF(width(), _yOf(minimum)));
        }
    }

    _paintPath(painter);
}

void TerrainProfileChart::_paintSight(QPainter* painter) const
{
    const auto toChart = [this](const QPointF& point) { return QPointF(_xOf(point.x()), _yOf(point.y())); };
    const QList<QPointF>& floor = _missionSight->floorProfile();
    const QList<QPointF>& ground = _missionSight->groundProfile();
    QPolygonF shadow;
    shadow.reserve(floor.size() + ground.size());
    for (const QPointF& point : floor) {
        shadow.append(toChart(point));
    }
    for (auto it = ground.crbegin(); it != ground.crend(); ++it) {
        shadow.append(toChart(*it));
    }

    painter->save();
    QColor shade = _sightColor;
    shade.setAlphaF(0.3f);
    painter->setPen(Qt::NoPen);
    painter->setBrush(shade);
    painter->drawPolygon(shadow);

    // Wider than the flight line. Its clearance and collision colors are drawn down the middle afterwards.
    painter->setPen(QPen(_sightColor, 3 * _lineWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    QPolygonF stretch;
    for (const QPointF& point : _missionSight->hiddenProfile()) {
        if (std::isnan(point.y())) {
            painter->drawPolyline(stretch);
            stretch.clear();
        } else {
            stretch.append(toChart(point));
        }
    }
    painter->drawPolyline(stretch);
    painter->restore();
}

void TerrainProfileChart::_paintGround(QPainter* painter) const
{
    if (!_showAltitudes) {
        painter->fillRect(QRectF(QPointF(0, _yOf(0)), QPointF(width(), height())), _groundColor);
        return;
    }
    painter->setPen(Qt::NoPen);
    painter->setBrush(_groundColor);
    for (QPolygonF ground : _linesOf([](const TerrainClearance::Sample& sample) { return sample.terrainAlt; })) {
        ground.append(QPointF(ground.last().x(), height()));
        ground.append(QPointF(ground.first().x(), height()));
        painter->drawPolygon(ground);
    }
    painter->setBrush(Qt::NoBrush);
}

void TerrainProfileChart::_paintMissing(QPainter* painter) const
{
    QList<TerrainClearance::Range> missing = _terrainProfile->result().missing;
    for (const TerrainProfile::Leg& leg : _terrainProfile->legs()) {
        const bool known = std::any_of(leg.samples.cbegin(), leg.samples.cend(), [](const TerrainClearance::Sample& sample) { return !std::isnan(sample.terrainAlt); });
        if (!leg.checked() && !known) {
            missing.append({leg.begin, leg.end()});
        }
    }
    for (const TerrainClearance::Range& range : std::as_const(missing)) {
        const QRectF rect = _rectOf(range, 0);
        if (!_showAltitudes) {
            painter->setCompositionMode(QPainter::CompositionMode_Clear);
            painter->fillRect(rect, Qt::transparent);
            painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
        }
        painter->fillRect(rect, QBrush(_uncheckedColor, Qt::BDiagPattern));
    }
}

void TerrainProfileChart::_paintPath(QPainter* painter) const
{
    const QList<QPolygonF> lines = _linesOf([this](const TerrainClearance::Sample& sample) { return _valueOf(sample); });

    // The same line in every color, each clipped to where it applies
    const auto paintLines = [&](const QColor& color, double lineWidth, const QPainterPath& where) {
        if (where.isEmpty()) {
            return;
        }
        painter->save();
        painter->setClipPath(where, Qt::IntersectClip);
        painter->setPen(QPen(color, lineWidth, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        for (const QPolygonF& line : lines) {
            painter->drawPolyline(line);
        }
        painter->restore();
    };

    // Neighboring stretches overlap where they are widened
    const auto emptyPath = [] {
        QPainterPath path;
        path.setFillRule(Qt::WindingFill);
        return path;
    };
    QPainterPath everywhere = emptyPath();
    everywhere.addRect(boundingRect());
    QPainterPath unchecked = emptyPath();
    for (const TerrainProfile::Leg& leg : _terrainProfile->legs()) {
        // Takeoff and landing are only checked for hits, which show in their own color
        if (_terrainProfile->clearanceSupported() && !leg.checkMinimum) {
            unchecked.addRect(_rectOf({leg.begin, leg.end()}, 0));
        }
    }
    QPainterPath low = emptyPath();
    QPainterPath hit = emptyPath();
    for (const TerrainClearance::Stretch& stretch : _terrainProfile->result().stretches) {
        (stretch.level == TerrainClearance::Level::Hit ? hit : low).addRect(_rectOf(stretch, kMinimumStretchWidth));
    }

    paintLines(_pathColor, _lineWidth, everywhere);
    paintLines(_uncheckedColor, _lineWidth, unchecked);
    paintLines(_lowColor, _lineWidth * 1.5, low);
    paintLines(_hitColor, _lineWidth * 1.5, hit);

    if (!_showAltitudes) {
        _paintOffScale(painter, lines);
    }
}

// Where the line leaves the scale it runs dotted along the edge
void TerrainProfileChart::_paintOffScale(QPainter* painter, const QList<QPolygonF>& lines) const
{
    painter->setPen(QPen(_pathColor, _lineWidth, Qt::DotLine));
    const double topY = _lineWidth / 2;
    for (const QPolygonF& line : lines) {
        double runBegin = qQNaN();
        for (qsizetype i = 0; i < line.count(); i++) {
            const bool above = line[i].y() < 0;
            if (above == !std::isnan(runBegin)) {
                continue;
            }
            double crossing = line[i].x();
            if (i > 0) {
                const QPointF& from = line[i - 1];
                crossing = from.x() + ((line[i].x() - from.x()) * from.y() / (from.y() - line[i].y()));
            }
            if (above) {
                runBegin = crossing;
            } else {
                painter->drawLine(QPointF(runBegin, topY), QPointF(crossing, topY));
                runBegin = qQNaN();
            }
        }
        if (!std::isnan(runBegin)) {
            painter->drawLine(QPointF(runBegin, topY), QPointF(line.last().x(), topY));
        }
    }
}
