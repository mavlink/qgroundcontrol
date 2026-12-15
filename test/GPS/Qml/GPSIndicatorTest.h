#pragma once

#include "UnitTest.h"

/// The toolbar GPS indicator and its drawer page, loaded outside the main window: vehicle GPS and resilience, the GNSS
/// receiver without vehicle GPS, and the receiver settings and NTRIP connection the drawer offers.
class GPSIndicatorTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _pagePanelUsesApplicationReceiver();
    void _pageFitsWidth_data();
    void _pageFitsWidth();
    void _pageCorrectionsFitWidth_data();
    void _pageCorrectionsFitWidth();
    void _pageOffersNtripConnect();
    void _pageVehicleMeasurements();
    void _pageFixLabelsFit_data();
    void _pageFixLabelsFit();
    void _pageSurveyPreview();
    void _pageResilienceGroups();
    void _pageResilienceErrors();
    void _resilienceIcon_data();
    void _resilienceIcon();
    void _authenticationExpiry();
    void _showsReceiverWithoutVehicleGPS_data();
    void _showsReceiverWithoutVehicleGPS();
    void _showsPositionReceiverWithoutGnssReceiver();
    void _overdueSurvey();
    void _fixedBaseMismatch();
    void _labelFollowsVehicleFix_data();
    void _labelFollowsVehicleFix();
    void _receiverAntennaWarning();
};
