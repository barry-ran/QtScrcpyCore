#ifndef KEYMAPJOYSTICKGEOMETRY_H
#define KEYMAPJOYSTICKGEOMETRY_H

#include <QPointF>
#include <QSize>

#include <cmath>

namespace qsc
{
namespace JoystickGeometry
{
inline double markerScale(double scale)
{
    return qBound(0.5, scale, 2.0);
}

inline double radius(const QSize &videoSize, double scale)
{
    // The shorter video side keeps the ring and the touch limit proportional at any window size.
    return qMax(0, qMin(videoSize.width(), videoSize.height())) * 0.12 * markerScale(scale);
}

inline double handleRadius(const QSize &videoSize)
{
    return qMax(0, qMin(videoSize.width(), videoSize.height())) * 0.02835;
}

inline double availableSprintCenterDistance(const QSize &videoSize, double centerY)
{
    return qMax(0.0, qMax(0, videoSize.height()) * qBound(0.0, centerY, 1.0) - handleRadius(videoSize));
}

inline double maxSprintGap(const QSize &videoSize, double scale, double centerY)
{
    const double ring = radius(videoSize, scale);
    return ring > 0.0
        ? qMax(0.0, (availableSprintCenterDistance(videoSize, centerY) - ring - handleRadius(videoSize)) / ring)
        : 0.0;
}

inline double sprintGap(const QSize &videoSize, double scale, double centerY, double upOffset, double gap,
                        double legacyRadiusFraction, double legacyMultiplier)
{
    const double ring = radius(videoSize, scale);
    if (ring <= 0.0) {
        return 0.0;
    }
    // Older profiles saved the old drag range rather than the actual gap between the outlines.
    if (gap < 0.0) {
        const double oldLimit = qMin(ring, qMax(0, videoSize.height()) * qBound(0.0, centerY, 1.0));
        const double oldMinimum = qMin(oldLimit, ring * 0.1);
        const double oldRequested = legacyRadiusFraction >= 0.0 ? ring * legacyRadiusFraction
            : qMax(0.0, upOffset) * qMax(0, videoSize.height()) * legacyMultiplier;
        gap = (qBound(oldMinimum, oldRequested, oldLimit) - oldMinimum) / ring;
    }
    return qBound(0.0, gap, maxSprintGap(videoSize, scale, centerY));
}

inline double sprintCenterDistance(const QSize &videoSize, double scale, double centerY, double gap)
{
    const double ring = radius(videoSize, scale);
    return qMin(availableSprintCenterDistance(videoSize, centerY),
                ring + handleRadius(videoSize) + ring * qBound(0.0, gap, maxSprintGap(videoSize, scale, centerY)));
}

inline QPointF fitOffset(const QPointF &offset, const QSize &videoSize, double distance, bool reachDistance)
{
    const double length = std::hypot(offset.x() * videoSize.width(), offset.y() * videoSize.height());
    if (length > 0.0 && (reachDistance || length > distance)) {
        return offset * (distance / length);
    }
    return offset;
}
}
}

#endif // KEYMAPJOYSTICKGEOMETRY_H
