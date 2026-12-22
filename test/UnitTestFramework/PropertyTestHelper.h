#pragma once

#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#define QVERIFY_PROPERTY_SET(obj, Signal, setter, getter, value) \
    do {                                                         \
        QSignalSpy _pth_spy((obj), (Signal));                    \
        (obj->*(setter))(value);                                 \
        QCOMPARE(_pth_spy.count(), 1);                           \
        QCOMPARE((obj->*(getter))(), (value));                   \
    } while (false)
