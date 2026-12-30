#pragma once

#include <functional>

#include <QtCore/QString>

namespace AndroidInterface {

bool checkStoragePermissions();
/// Has @p handler told, on the main thread, what the user answers a storage permission request. Main thread.
void setStoragePermissionHandler(std::function<void(bool granted)> handler);
void storagePermissionsResult(bool granted);
QString getSDCardPath();
/// The shared Documents folder, empty when it is known to be unavailable. Asks for the storage access that goes
/// with it, all files access only once ever; the save path follows the answer.
QString getDocumentsPath();
/// Shows the finished photo or recording @p file to the apps that list media, as the gallery does. Any thread.
void scanMediaFile(const QString& file);

}  // namespace AndroidInterface
