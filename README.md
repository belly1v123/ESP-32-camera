# AI-Thinker ESP32-CAM browser preview

The MB Micro-USB base provides power and serial programming. Video travels
over your router's 2.4 GHz Wi-Fi network. It does not appear as a USB webcam.

1. Open this folder in VS Code with PlatformIO IDE. Select esp32cam and
   click Build (check mark). The first build downloads ESP-IDF components.
2. Connect the MB with a data-capable Micro-USB cable. In PlatformIO Home >
   Devices, identify the COM port that appears when you connect the board.
3. Select that port in PlatformIO and click Upload (right arrow) when ready
   to replace the current firmware. Alternatively use the PlatformIO terminal
   with the confirmed port in place of COM7 in the command below.

       pio run -e esp32cam -t upload --upload-port COM7

4. If upload stalls at Connecting, hold IO0/BOOT and tap RST, then release
   IO0 once writing begins. Release IO0 and reset after upload. If an
   inserted card prevents bootloader entry, disconnect power, take out
   the card, upload, then power off again before reinserting it.
5. Close Serial Monitor. Double-click WiFi Setup.cmd on the USB-connected
   Windows PC. The launcher uses PlatformIO Python to serve only the setup
   page on a temporary 127.0.0.1 port. If necessary, copy the printed URL
   into desktop Edge or Chrome. You can also open wifi-setup.html directly.
   Click Connect USB & find camera and choose the same COM port. The browser
   sends credentials straight to the USB device. Close the tab and stop
   the launcher with Ctrl+C when finished.
6. Enter your router's 2.4 GHz Personal network name and password.
   Choose a different camera password. Use 1-32 UTF-8 bytes for the name
   and 8-63 bytes per password. Click Save and connect. Allow 30 seconds.
   The browser sends the details only through USB. Do not enter router
   credentials on the preview page. There is no camera hotspot.
7. Open the displayed http://<camera-ip>/ on a phone or computer on the
   same LAN and enter the camera password. One live viewer is supported.
   Close the setup tab to free the USB port. The board keeps connecting
   after reboot. Use the USB page again to check a changed IP, configure
   a new network, or reset the viewer password by resubmitting all fields.
   The router may also show esp32cam in its connected devices list.
   Guest Wi-Fi client isolation can prevent viewing.

Settings are written to ordinary device NVS after an IP is obtained.
Protect physical access to USB and flash. Settings are not encrypted
at rest. The preview uses local HTTP and a browser session cookie. Use
only on a trusted LAN, choose a unique camera password, and never forward
ports 80/81 to the internet. A restart requires signing in again.

## Save a JPEG

Insert a FAT32 microSD while powered off. Wait for Live, then press Save
photo to SD. The next preview frame is saved at its current resolution
in the root directory as Pxxxxxxx.JPG. The page confirms the filename
after synchronization and close. No automatic formatting, deletion of
existing files or video recording. Keep power connected until confirmation.
If mounting fails, verify the card on a computer and restart with the card
inserted. Power off before removing the card.

Balanced uses 640 x 480 JPEG when VGA initialization succeeds with PSRAM.
Choose 320 x 240 Fast to reduce bandwidth. Switching modes reconnects
the video. Only Fast is offered if VGA is unavailable. Normal VGA startup
uses two buffers and favors the latest frame. The fallback uses
one with internal RAM if PSRAM is unavailable.

PlatformIO places build files under its core directory to keep spaces
out of the ESP-IDF build path. The sources stay in this folder.

## Flash brightness

Use the slider below the preview to adjust the white LED from 0 to 100%.
It starts off at boot. Set it back to 0% before leaving the page because
closing the browser does not turn off the LED. The LED can get hot at high
brightness. The authenticated video uses port 81 on the camera's current IP.
The SD card uses one-bit SDMMC on GPIO14, GPIO15 and GPIO2, leaving
GPIO4 for the flash LED. LEDC timer 1 and channel 1 run at 5 kHz.

## Steady preview and recovery

Balanced stays at 640 x 480. Fast stays at 320 x 240. Only Auto switches
resolution. Auto starts at VGA. Two consecutive windows averaging at least
110 ms per frame send trigger Fast. Six windows averaging 25 ms or less
with at least 16 frames each trigger a VGA retry. Windows span at least
two seconds. These are initial thresholds for testing, not measured phone
latency. Switching sizes can interrupt video briefly.

The page checks for recent successful frame writes every two seconds.
If the stream fails or stops making progress, it retries with backoff of
1, 2, 4 and then 8 seconds. Stay on the home LAN. Refresh if the
browser stops rendering despite the board still sending frames.
The LED remains independently controlled. A long Wi-Fi outage can pause
video. There is no multi-second recording or playback buffer.

At 115200 baud, check startup for PSRAM bytes and the Wi-Fi driver cap
in units of 0.25 dBm (80 means 20 dBm). This is a limit, not measured
radiated power. The PHY build ceiling was already 20 dBm. The installed
ESP-IDF has no NP profile, so the board uses world-safe 01 on the router-selected channel.
The serial log prints capture age, send time and send FPS. None measures
the delay to the phone display.

For a repeatable test, point the camera at a running stopwatch. Photograph
the original stopwatch and phone preview together with another device.
Subtract the preview time from the original. Repeat at least ten times
using the same phone, distance, lighting, LED setting and camera angle.
Compare median and worst delay, then count pauses longer than one second
over five minutes and record the longest pause. Try Balanced first.

## Steady VGA comparison

Steady stays at 640 x 480 with a single 15 fps target (66.67 ms minimum
between send starts). Both /stream?mode=steady15 and /stream?mode=steady
on port 81 use this same target. Balanced remains the default and uses
the same JPEG quality. A late frame resets the schedule without a burst.
Actual frame rate depends on capture, Wi-Fi and phone performance.
Capture continues while waiting, so any heat reduction is uncertain.

Compare Balanced and Steady for five minutes each with the LED off, same
scene and phone position. Count visible pauses and reconnects. At 115200
baud compare longest send gap in each two-second window. This is measured
between completed frame writes on the board. The phone may display later.
If Balanced already runs below 15 fps, the cap may offer little benefit.

To restore the previous build, extract pre-steady.zip into a separate
folder and open that folder with PlatformIO. The archive includes the
local AP password in the source. Keep it private.



## Local recovery

The earlier stable-preview and steady-15-test tags use camera AP mode
and require the ignored src/ap_local.h. This router build does not use
that header. Keep the original ZIPs and header private. No remote push
is approved. The app partition is 1500 KiB with NVS offsets preserved.

## WPA/WPA2 Personal compatibility

For an older mixed router, refresh the USB setup page, select WPA/WPA2
Personal compatibility and submit the three fields. CAM PROFILE MIXED
confirms the compatibility profile. CAM LINK means Wi-Fi authenticated.
CAM AP MODE describes the AP mode reported by the driver. CAM IP is the
address to open. The mode is saved only after an IP is obtained.

Compatibility permits legacy WPA-Personal as well as WPA2, uses a 20 MHz
channel and prioritizes security when choosing between matching APs.
It does not force WPA on a mixed AP or allow open networks or WEP.
Leave the box unchecked and resubmit to restore the WPA2 minimum.
Older saved records retain the standard WPA2 minimum.
