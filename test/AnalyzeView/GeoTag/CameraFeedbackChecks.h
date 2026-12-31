#pragma once

#include <QtTest/QTest>

#include "GeoTagData.h"

namespace TestFixtures {

inline void verifyCameraFeedback(const QList<GeoTagData>& feedback)
{
    QVERIFY(!feedback.isEmpty());
    QCOMPARE(feedback.constFirst().imageSequence, 0u);
    for (const GeoTagData& data : feedback) {
        QVERIFY(data.timestamp >= 0);
        if (data.captureResult == GeoTagData::CaptureResult::Success) {
            QVERIFY(data.coordinate.isValid());
            QVERIFY(data.coordinate.latitude() >= -90 && data.coordinate.latitude() <= 90);
            QVERIFY(data.coordinate.longitude() >= -180 && data.coordinate.longitude() <= 180);
        }
        const float length = data.attitude.length();
        QVERIFY(length == 0 || qAbs(length - 1.0f) < 0.01f);
    }
}

}  // namespace TestFixtures
