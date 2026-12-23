#pragma once

#include <QtCore/QByteArrayView>

/// Whether every sequence parameter set in the H.265 decoder configuration record @p record (hvcC, ISO/IEC 14496-15)
/// tells that no frame is reordered. False without one, or where one can't be read.
bool h265FramesKeepOrder(QByteArrayView record);
