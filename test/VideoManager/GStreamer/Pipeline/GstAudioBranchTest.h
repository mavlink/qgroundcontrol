#pragma once

#include "GStreamerTestBase.h"

/// AudioBranch in a running pipeline, fed by hand through a pad that stands for the source bin's audio pad.
class GstAudioBranchTest : public GStreamerTestBase
{
    Q_OBJECT

private slots:
    void _testPlaysDecodedAudio();
    void _testUndecodableAudioNeverFailsTheSource();
    void _testMissingAudioSinkDiscardsAudio();
    void _testLinkedPadIsLeftAlone();
    void _testOnlyTheFirstErrorWarns();
    void _testPinnedErrorOfAFailedSinkStaysAudio();
};
