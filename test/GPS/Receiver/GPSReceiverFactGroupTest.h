#pragma once

#include "UnitTest.h"

/// The receiver's status Facts, written as the receiver reports.
class GPSReceiverFactGroupTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _defaultsWithoutReceiver();
    void _surveyTargetsFollowSession();
    void _surveyUpdatesTogether();
    void _nestedSurveyReport_data();
    void _nestedSurveyReport();
    void _replaceDuringSurveyPublication();
    void _satelliteCounts_data();
    void _satelliteCounts();
    void _currentBaseSaveValidity_data();
    void _currentBaseSaveValidity();
    void _integrityFacts();
    void _silentReceiverClearsSolution();
    void _summaryLabel();
};
