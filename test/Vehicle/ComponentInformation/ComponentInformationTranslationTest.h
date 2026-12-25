#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QJsonDocument>

#include "UnitTest.h"

class ComponentInformationTranslationTest : public UnitTest
{
    Q_OBJECT

public:
    ComponentInformationTranslationTest() = default;
    virtual ~ComponentInformationTranslationTest() = default;

private slots:
    void _basic_test();
    void _downloadAndTranslateFromSummary_test();
    void _downloadAndTranslateMissingLocale_test();
    void _downloadAndTranslateMissingUrl_test();
    void _downloadAndTranslateInvalidSummaryJson_test();
    UT_PARAMETERIZED_TEST(_summaryUrlMustBeHttp);
    void _onDownloadCompletedFailurePropagatesError_test();
    UT_PARAMETERIZED_TEST(_downloadedTranslationIsReadAndRemoved);

private:
    void readJson(const QByteArray& bytes, QJsonDocument& jsonDoc);
};
