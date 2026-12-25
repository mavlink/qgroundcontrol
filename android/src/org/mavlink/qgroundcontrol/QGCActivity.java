package org.mavlink.qgroundcontrol;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import android.app.Activity;
import android.content.Intent;
import android.content.Context;
import android.database.Cursor;
import android.media.MediaScannerConnection;
import android.net.Uri;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.util.Log;
import android.view.KeyEvent;
import android.view.MotionEvent;


import org.mavlink.qgroundcontrol.serial.QGCUsbSerialManager;
import org.qtproject.qt.android.bindings.QtActivity;

public class QGCActivity extends QtActivity {
    private static final String TAG = QGCActivity.class.getSimpleName();
    private static final String MULTICAST_LOCK_TAG = "QGroundControl";
    private static volatile QGCActivity m_instance = null;

    private static final int IMPORT_FILE_REQUEST_CODE = 42;
    private static String s_importDestPath = "";

    private WifiManager.MulticastLock m_wifiMulticastLock;
    private volatile QGCStoragePermissionController m_storagePermissionController;

    @Override
    public void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        m_instance = this;

        QGCLogger.initialize(getApplicationContext());
        // The native library, loaded by super.onCreate(), has registered the two native methods by now.
        QGCLogger.setSink(new QGCLogger.Sink() {
            @Override
            public void debug(final String message) {
                qgcLogDebug(message);
            }

            @Override
            public void warning(final String message) {
                qgcLogWarning(message);
            }
        });
        setupMulticastLock();

        try {
            QGCUsbSerialManager.initialize(this);
        } catch (final RuntimeException e) {
            // The sync with the attached devices that this begins with can fail in the serial library, which must
            // not end the app as it starts. The next USB event syncs again.
            QGCLogger.e(TAG, "Failed to start USB serial support", e);
        }
        QGCSDLManager.initialize(this);
        m_storagePermissionController = new QGCStoragePermissionController(this);
    }

    /** Whether QGC's activity exists, and with it the C++ side that the Java code calls into. */
    static boolean isRunning() {
        return m_instance != null;
    }

    @Override
    public void onWindowFocusChanged(final boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        QGCUsbSerialManager.onWindowFocusChanged(hasFocus);
    }

    @Override
    protected void onPause() {
        if (m_storagePermissionController != null) {
            m_storagePermissionController.onPause();
        }
        QGCSDLManager.onPause();
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        QGCSDLManager.onResume();
        // Android starts no service for an app in the background, and shows a notification only once the user
        // has allowed them: both are asked for from the foreground.
        QGCForegroundService.sync(this);

        if (m_storagePermissionController != null) {
            final Boolean granted = m_storagePermissionController.onResume();
            if (granted != null) {
                nativeStoragePermissionsResult(granted);
            }
        }
    }

    @Override
    protected void onDestroy() {
        try {
            QGCSDLManager.cleanup();
            stopService(new Intent(this, QGCForegroundService.class));
            releaseMulticastLock();
            QGCUsbSerialManager.cleanup();
        } catch (final Exception e) {
            QGCLogger.e(TAG, "Exception onDestroy()", e);
        }

        if (m_instance == this) {
            m_instance = null;
            // super.onDestroy() ends the C++ side, which must be asked to log nothing from then on.
            QGCLogger.setSink(null);
        }
        super.onDestroy();
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode == IMPORT_FILE_REQUEST_CODE) {
            if (resultCode == Activity.RESULT_OK && data != null) {
                final Uri uri = data.getData();
                if (uri != null) {
                    final String importedPath = copyFileToDestination(uri, s_importDestPath);
                    onImportResult(importedPath != null ? importedPath : "");
                } else {
                    QGCLogger.w(TAG, "onActivityResult: null URI for file import");
                    onImportResult("");
                }
            } else {
                QGCLogger.i(TAG, "onActivityResult: file import cancelled or no data returned");
                onImportResult("");
            }
            return;
        }
        super.onActivityResult(requestCode, resultCode, data);
    }

    /**
     * Sets up a multicast lock to allow multicast packets.
     */
    private void setupMulticastLock() {
        if (m_wifiMulticastLock == null) {
            final WifiManager wifi = (WifiManager) getSystemService(Context.WIFI_SERVICE);
            if (wifi == null) {
                QGCLogger.w(TAG, "WifiManager is unavailable; multicast lock not acquired");
                return;
            }
            m_wifiMulticastLock = wifi.createMulticastLock(MULTICAST_LOCK_TAG);
            m_wifiMulticastLock.setReferenceCounted(false);
        }

        if (m_wifiMulticastLock == null) {
            return;
        }
        m_wifiMulticastLock.acquire();
        QGCLogger.d(TAG, "Multicast lock: " + m_wifiMulticastLock.toString());
    }

    /**
     * Releases the multicast lock if held.
     */
    private void releaseMulticastLock() {
        if (m_wifiMulticastLock != null && m_wifiMulticastLock.isHeld()) {
            m_wifiMulticastLock.release();
            QGCLogger.d(TAG, "Multicast lock released.");
        }
    }

    /**
     * Copies a file identified by a content URI to the specified destination directory.
     *
     * @param uri     Content URI of the source file returned by ACTION_OPEN_DOCUMENT.
     * @param destDir Fully-qualified path of the destination directory.
     * @return Fully-qualified path of the copied file, or null on failure.
     */
    private String copyFileToDestination(final Uri uri, final String destDir) {
        String displayName = "";
        try (Cursor cursor = getContentResolver().query(uri, null, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                final int nameIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
                if (nameIndex >= 0) {
                    displayName = cursor.getString(nameIndex);
                    displayName = sanitizeFilename(displayName);
                }
            }
        } catch (Exception e) {
            QGCLogger.e(TAG, "Failed to query display name for URI: " + uri, e);
        }

        if (displayName.isEmpty()) {
            QGCLogger.e(TAG, "copyFileToDestination: can't get exact file name");
            return null;
        }

        if (destDir == null || destDir.isEmpty()) {
            QGCLogger.e(TAG, "copyFileToDestination: destination directory is empty");
            return null;
        }

        if (!isValidImportFileName(displayName)) {
            QGCLogger.w(TAG, "Rejected non-.plan file: " + displayName);
            return null;
        }

        final File destDirectory = new File(destDir);
        if (!destDirectory.exists()) {
            QGCLogger.e(TAG, "Destination directory does not exist: " + destDir);
            return null;
        }
        File destFile;
        try {
            destFile = resolveDestFile(destDirectory, displayName);
        }  catch (Exception e) {
            QGCLogger.e(TAG, "failed to get filename for: " + displayName, e);
            return null;
        }
        try (InputStream is = getContentResolver().openInputStream(uri);
            FileOutputStream fos = new FileOutputStream(destFile)) {
            final byte[] buffer = new byte[8192];
            int bytesRead;
            while ((bytesRead = is.read(buffer)) != -1) {
                fos.write(buffer, 0, bytesRead);
            }
            QGCLogger.i(TAG, "File imported successfully to: " + destFile.getAbsolutePath());
            return destFile.getAbsolutePath();
        } catch (Exception e) {
            QGCLogger.e(TAG, "Failed to copy file to destination", e);
            return null;
        }
    }

    /**
     * sanitize file name.
     */
    static String sanitizeFilename(String displayName) {
        String[] badCharacters = new String[] { "..", "/" };
        String[] segments = displayName.split("/");
        String fileName = segments[segments.length - 1];
        for (String suspString : badCharacters) {
            fileName = fileName.replace(suspString, "_");
        }
        return fileName;
    }

    /**
     * Returns a File inside destDir whose path does not yet exist.
     */
    static File resolveDestFile(final File destDir, final String displayName) {
        File candidate = new File(destDir, displayName);
        if (!candidate.exists()) {
            return candidate;
        }

        final int dotIndex = displayName.lastIndexOf('.');
        final String base = (dotIndex >= 0) ? displayName.substring(0, dotIndex) : displayName;
        final String ext  = (dotIndex >= 0) ? displayName.substring(dotIndex)    : "";

        for (int i = 1; i <= Integer.MAX_VALUE; i++) {
            candidate = new File(destDir, base + "_" + i + ext);
            if (!candidate.exists()) {
                return candidate;
            }
        }
        throw new IllegalStateException("resolveDestFile: no free filename found under " + destDir);
    }

    /**
     * Returns true when is a valid mission-file name that may be imported.
     * A valid name is non-null, non-empty, and ends with the .plan extension
     */
    public static boolean isValidImportFileName(final String displayName) {
        if (displayName == null || displayName.isEmpty()) {
            return false;
        }
        return displayName.toLowerCase(java.util.Locale.ROOT).endsWith(".plan");
    }

    private static QGCStoragePermissionController storagePermissionController() {
        final QGCActivity activity = m_instance;
        if (activity == null) {
            QGCLogger.e(TAG, "Activity instance is null");
            return null;
        }
        if (activity.m_storagePermissionController == null) {
            activity.m_storagePermissionController = new QGCStoragePermissionController(activity);
        }
        return activity.m_storagePermissionController;
    }

    public static String getSDCardPath() {
        final QGCStoragePermissionController controller = storagePermissionController();
        return (controller == null) ? "" : controller.getSDCardPath();
    }

    public static String getDocumentsPath() {
        final QGCStoragePermissionController controller = storagePermissionController();
        return (controller == null) ? "" : controller.getDocumentsPath();
    }

    /** Has Android index a photo or a recording, which it doesn't do on its own for a file an app writes by its path. */
    public static void scanMediaFile(final String path) {
        final QGCActivity activity = m_instance;
        if (activity == null) {
            QGCLogger.e(TAG, "Activity instance is null");
            return;
        }
        MediaScannerConnection.scanFile(activity.getApplicationContext(), new String[] {path}, null, null);
    }

    /**
     * Checks and requests storage permissions for SD card access.
     * Android 11+ uses app-scoped storage and does not require runtime storage
     * permissions for app-owned directories.
     *
     * @return true if permissions are granted, false otherwise
     */
    public static boolean checkStoragePermissions() {
        final QGCStoragePermissionController controller = storagePermissionController();
        return (controller == null) ? false : controller.checkStoragePermissions();
    }

    /**
     * Opens Android's native file picker using ACTION_OPEN_DOCUMENT.
     * The selected file will be copied to the provided destination directory.
     *
     * @param destPath Fully-qualified path of the destination Missions directory.
     */
    public static void openFileImportDialog(final String destPath) {
        if (m_instance == null) {
            QGCLogger.e(TAG, "Activity instance is null");
            return;
        }
        s_importDestPath = (destPath != null) ? destPath : "";
        m_instance.runOnUiThread(() -> {
            final Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            intent.setType("*/*");
            m_instance.startActivityForResult(intent, IMPORT_FILE_REQUEST_CODE);
        });
    }

    /**
     * Called from native code: keeps the app's process and network alive in the background, under a notification
     * with these texts, until stopBackgroundWork().
     *
     * @param channelName Name of the notification's category in Android's settings.
     * @param title       Title of the notification.
     * @param text        Text of the notification.
     */
    public static void startBackgroundWork(final String channelName, final String title, final String text) {
        QGCForegroundService.setWanted(new QGCForegroundService.Texts(channelName, title, text));
        syncForegroundService();
    }

    /** Called from native code: ends what startBackgroundWork() began. */
    public static void stopBackgroundWork() {
        QGCForegroundService.setWanted(null);
        syncForegroundService();
    }

    private static void syncForegroundService() {
        final QGCActivity activity = m_instance;
        if (activity == null) {
            QGCLogger.e(TAG, "Activity instance is null");
            return;
        }
        activity.runOnUiThread(() -> QGCForegroundService.sync(activity));
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);

        if (m_storagePermissionController == null) {
            m_storagePermissionController = new QGCStoragePermissionController(this);
        }

        final Boolean granted = m_storagePermissionController.onRequestPermissionsResult(requestCode, grantResults);
        if (granted == null) {
            return;
        }

        nativeStoragePermissionsResult(granted);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (QGCSDLManager.handleMotionEvent(event)) return true;
        return super.dispatchGenericMotionEvent(event);
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (QGCSDLManager.handleKeyEvent(event)) return true;
        return super.dispatchKeyEvent(event);
    }

    // Native C++ functions
    public native void qgcLogDebug(final String message);
    public native void qgcLogWarning(final String message);
    public native void nativeStoragePermissionsResult(boolean granted);
    public native void onImportResult(final String filePath);
}
