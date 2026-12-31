#include <QtCore/QCoreApplication>

#include "FTPManager.h"
#include "OfflineTransport.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    OfflineTransport transport;
    FTPManager ftp(transport, [] { return false; });

    int cancelled = 0;
    QObject::connect(&ftp, &FTPManager::listDirectoryComplete, &app, [&cancelled](const QStringList& entries, const QString& error) {
        if (entries.isEmpty() && !error.isEmpty()) {
            ++cancelled;
        }
    });

    const auto path = QStringLiteral("mftp:///logs");
    for (int request = 1; request <= 2; ++request) {
        if (!ftp.listDirectory(MAV_COMP_ID_AUTOPILOT1, path)) {
            return 1;
        }
        if (ftp.listDirectory(MAV_COMP_ID_AUTOPILOT1, path)) {
            return 2;
        }
        ftp.cancelListDirectory();
        if (cancelled != request) {
            return 3;
        }
    }
    return 0;
}
