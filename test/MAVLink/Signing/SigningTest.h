#pragma once

#include "UnitTest.h"

class SigningTest : public UnitTest
{
    Q_OBJECT

private slots:
    void initTestCase() override;
    void cleanup() override;
    void _testInitSigning();
    void _testCheckSigningLinkId();
    void _testCreateSetupSigning();
    void _testCreateDisableSigning();
    void _testVerifySignature();
    void _testAcceptUnsignedCallbacks();
    void _testSetAcceptUnsignedCallback();
    void _testTryDetectKey();
    void _testTryDetectKeyUnsignedMessage();
    void _testTryDetectKeyHintCache();
    void _testAddRawKey();
    void _testMaxKeyLimit();
    void _testGenerateRandomHexKey();
    void _testRemoveKeyNonexistent();
    void _testKeyAtOutOfBounds();
    void _testSetMessageSigned();
    void _testSigningStatusAndStreamCount();
    void _testTimestampPersistence();
    void _testReplayProtection();
    void _testTryDetectKeySuspended();
    void _testTryDetectKeyCooldown();
    void _testChannelKeyName();
    void _testInitSigningWithPersistedTimestamp();
    void _testStripSignatureForRetransmitProducesValidCrc_data();
    void _testStripSignatureForRetransmitProducesValidCrc();
    void _testTryDetectKeyInstallsSecureCallback();
    void _testRefreshOutgoingTimestamp();
    void _testSignOutgoingRefreshesCachedTimestamp();
    void _testKeyStorePersistRoundTrip();
    void _testKeyStoreAddRemove();
};
