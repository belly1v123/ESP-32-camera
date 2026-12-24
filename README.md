# AI-Thinker ESP32-CAM browser preview

The MB Micro-USB base provides power and serial programming. Video travels
over the board's 2.4 GHz Wi-Fi network. It does not appear as a USB webcam.

1. Open this folder in VS Code with PlatformIO IDE. Select esp32cam and
   click Build (check mark). The first build downloads ESP-IDF components.
2. Connect the MB with a data-capable Micro-USB cable. In PlatformIO Home >
   Devices, identify the COM port that appears when you connect the board.
3. Select that port in PlatformIO and click Upload (right arrow) when ready
   to replace the current firmware. Alternatively use the PlatformIO terminal
   with the confirmed port in place of COM7 in the command below.

       pio run -e esp32cam -t upload --upload-port COM7

4. If stuck at Connecting, hold IO0/BOOT, tap RST and release IO0 when
   writing begins. After upload, tap RST with IO0 released. Open Serial
   Monitor at 115200 baud and look for the preview address.
5. Join ESP32-CAM with password <see src/ap_local.h>. Stay connected if warned
   there is no internet. Open http://192.168.4.1/ in one browser tab.
   For direct MJPEG use http://192.168.4.1/stream instead. Close the
   previous viewer before switching. Refresh to reconnect.

Balanced uses 640 x 480 JPEG when VGA initialization succeeds with PSRAM.
Choose 320 x 240 Fast to reduce bandwidth. Switching modes reconnects
the video. Only Fast is offered if VGA is unavailable. Normal VGA startup
uses two buffers and favors the latest frame. The fallback uses
one with internal RAM if PSRAM is unavailable. To change the WPA2 password,
edit AP_PASSWORD in src/ap_local.h (8 to 63 ASCII characters), rebuild and
upload again. Anyone with the password in range can view the feed.

PlatformIO places build files under its core directory to keep spaces
out of the ESP-IDF build path. The sources stay in this folder.

## Flash brightness

Use the slider below the preview to adjust the white LED from 0 to 100%.
It starts off at boot. Set it back to 0% before leaving the page because
closing the browser does not turn off the LED. The LED can get hot at high
brightness. The video now runs on http://192.168.4.1:81/stream and the
original /stream address redirects there.

Insert a FAT32 microSD card with power off. During live preview, tap **Save photo to SD** for one JPEG at the current stream resolution. The page shows the filename in the card root after saving. Wait for confirmation before powering off to remove the card. The firmware never formats the card. Anyone connected to the camera AP can request a snapshot.

One-bit SD mode leaves GPIO4 available for the LED. The flash uses LEDC timer 1 and channel 1 at 5 kHz.


## Steady preview and recovery

Balanced stays at 640 x 480. Fast stays at 320 x 240. Only Auto switches
resolution. Auto starts at VGA. Two consecutive windows averaging at least
110 ms per frame send trigger Fast. Six windows averaging 25 ms or less
with at least 16 frames each trigger a VGA retry. Windows span at least
two seconds. These are initial thresholds for testing, not measured phone
latency. Switching sizes can interrupt video briefly.

The page checks for recent successful frame writes every two seconds.
If the stream fails or stops making progress, it retries with backoff of
1, 2, 4 and then 8 seconds. Stay on the camera Wi-Fi. Refresh if the
browser stops rendering despite the board still sending frames.
The LED remains independently controlled. A long Wi-Fi outage can pause
video. There is no multi-second recording or playback buffer.

At 115200 baud, check startup for PSRAM bytes and the Wi-Fi driver cap
in units of 0.25 dBm (80 means 20 dBm). This is a limit, not measured
radiated power. The PHY build ceiling was already 20 dBm. The installed
ESP-IDF has no NP profile, so the board uses world-safe 01 on channel 6.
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

This repository is local only. No remote push has been approved.
Keep src/ap_local.h and both backup ZIPs private. For a fresh checkout,
copy src/ap_local.h from your working camera project before building.
Alternatively copy src/ap_local.example.h to src/ap_local.h and replace
the placeholder with your chosen password. Never commit the local header.
Extract the original private ZIPs only into separate folders.
