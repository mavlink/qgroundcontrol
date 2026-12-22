#include "UdpReceiveBuffer.h"

#include <QtCore/QFile>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(UdpReceiveBufferLog, "Video.UdpReceiveBuffer")

namespace {

constexpr int kUdpBufferSizeBytes = 8 * 1024 * 1024;

}  // namespace

int udpReceiveBufferSize()
{
    // SO_RCVBUF above net.core.rmem_max needs CAP_NET_ADMIN; without it gstudpsrc fails with EPERM
    // (scary warning) then clamps. Request the kernel-permitted max instead (Linux/Android only).
    int udpBufferSize = kUdpBufferSizeBytes;
#ifdef Q_OS_LINUX
    // Read once and cached: rmem_max is normally set at boot (0 = unreadable, leave the request unclamped).
    static const int s_rmemMax = [] {
        QFile rmemMaxFile(QStringLiteral("/proc/sys/net/core/rmem_max"));
        if (rmemMaxFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
            bool ok = false;
            const int sysMax = rmemMaxFile.readAll().trimmed().toInt(&ok);
            if (ok && (sysMax > 0)) {
                return sysMax;
            }
        }
        return 0;
    }();
    if ((s_rmemMax > 0) && (s_rmemMax < udpBufferSize)) {
        qCDebug(UdpReceiveBufferLog) << "Clamping UDP buffer-size from" << udpBufferSize << "to net.core.rmem_max" << s_rmemMax;
        udpBufferSize = s_rmemMax;
    }
#endif
    return udpBufferSize;
}
