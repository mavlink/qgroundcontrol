# Loading Firmware

QGroundControl \*'ün \*\* masaüstü \*\* sürümleri [ PX4 Pro ](http://px4.io/) veya [ ArduPilot ](http://ardupilot.com) yazılımını Pixhawk ailesinin uçuş kontrolörü kartlarına yükleyebilir. By default QGC will install the current stable version of the selected autopilot, but you can also choose to install beta builds, development builds, or custom firmware files.

_QGroundControl_ can also install the firmware for SiK Radios.

> **Caution** Yazılım Yükleme özelliği şu anda _ QGroundControl _ tablet veya telefon sürümlerinde kullanılamamaktadır.

To open the page, select the **Gear** icon (_Vehicle Setup_) in the top toolbar and then **Firmware** in the sidebar.

The page has four steps: **Connect**, **Choose**, **Review** and **Install**.
The bar at the top shows which step you are at, and the buttons at the bottom take you to the next step, back, or out of the update.
Nothing on the device is changed until you press **Install**.
Once a device is connected, complete or cancel the update before you leave the page.

## Connect

<img src="../../../assets/setup/firmware/firmware_connect.jpg" alt="Connect step with a flight controller selected" width="600" />

> **Caution** The vehicle must _not be_ powered by a battery while you install firmware. Use USB power only.

1. Connect your flight controller or SiK Radio directly to your computer via USB.

   ::: info
   Doğrudan makinenizdeki elektrik akışı olan bir USB bağlantı noktasına bağlayın (bir USB hub aracılığıyla bağlamayın).
   :::

2. The device is selected for you if it is the only one. Otherwise choose it from the list.
   If it is not recognized, look for its serial port under **Show other ports**.

3. Press **Continue**, and unplug the device and plug it back in if you are asked to.

## Choose

<img src="../../../assets/setup/firmware/firmware_choose.jpg" alt="Choose step with the stable PX4 release selected and its release notes" width="600" />

The page only offers firmware for the board which you connected.
SiK Radios skip this step, as they have only one firmware.

1. Under **Flight stack** choose **PX4** or **ArduPilot**. For ArduPilot also choose the type of **Vehicle**.
2. Choose the version:

   - **Stable**: The current stable release. Use this unless you have a reason not to.
   - **Beta**: For beta testers. The page tells you if it is older than the stable release.
   - **Development**: The latest code, which has not been flight tested. It is only intended for developers.

   The release notes of the selected version are shown next to the versions, or below them in a narrow window.
   Press **Open in browser** for the web page they come from.
   You can install a version without them, for example if they could not be downloaded.
3. If several boards share the same board ID, choose yours under **Board**.
4. Press **Continue** to download the firmware.

To install firmware from your computer, choose **Local file** instead and press **Choose file**.

## Review

<img src="../../../assets/setup/firmware/firmware_review.jpg" alt="Review step with the device and firmware to be installed" width="600" />

The firmware is downloaded and checked against your board, then the page shows what will be installed on which device.

1. Check the device and the firmware. Press **Change** next to one of them to choose another.
2. For a development build, confirm that you understand that it was not flight tested.
3. Press **Install**.

If the download fails, or if a file is for another board, you can try again or choose other firmware without reconnecting the device.

## Install

<img src="../../../assets/setup/firmware/firmware_install.jpg" alt="Install step while the new firmware is written" width="600" />

The page shows the progress of each stage: the old firmware is erased, and the new firmware is written and verified.

> **Caution** Do not unplug the device during this step. It cannot be cancelled.

Once the firmware has been installed the device restarts and reconnects.
Daha sonra [ gövdeyi](../setup_view/airframe.md) (ve sonra sensörler, radyo vb.)

If the installation fails, the page shows the reason and whether the old firmware was erased.
A device whose firmware was erased does not work until firmware is installed, but it can still be updated: unplug it, plug it back in, and press **Try again**.
Press **Show log** for the details, and **Copy** to add them to a problem report.

## Connected Vehicle Actions

When a vehicle is connected, an **Advanced** checkbox is shown at the top of the _Firmware_ page during the **Connect** step.
Checking it shows actions that are sent to the connected vehicle over MAVLink (they do not use the device selected for the update).
The page shows which vehicle and link they will act on.

- **Reboot to ROM Bootloader**: Reboots the flight controller into its processor's ROM bootloader (for example, STM32 USB DFU), so that vendor tools can rewrite all of its flash, including the flight stack's own bootloader.
  The vehicle must be disarmed.
  The flight controller stays in the ROM bootloader, with no MAVLink connection, until it is power cycled.
  Firmware may refuse the request, for example if it is running secure (signed) firmware or does not support the action.
- **Flash ChibiOS Bootloader** (ArduPilot only): Asks the vehicle to rewrite its bootloader with the one included in the running firmware.
