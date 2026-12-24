# ESP32-CAM hotspot and microSD photo gallery

Join **ESP32-CAM** on your phone and open [http://192.168.4.1/](http://192.168.4.1/). The camera creates its own 2.4 GHz Wi-Fi network, so you can use it away from a router or internet connection.

- Watch live MJPEG video in one browser tab.
- Adjust the white LED and choose a preview resolution.
- Capture the next frame as a JPEG, then browse and download photos without removing the card.

## First upload

Use an AI-Thinker ESP32-CAM with its camera module and PSRAM, an MB programmer, a Micro-USB data cable and stable 5 V power. USB supplies power and serial programming. Video travels over Wi-Fi.

1. Open the folder containing `platformio.ini` in VS Code with PlatformIO IDE installed.
2. Choose a unique hotspot name (SSID) by editing `AP_NAME` in `src/main.c`. Use 1–31 plain ASCII characters for a name that fits with a trailing zero. The default is **ESP32-CAM**. This name is visible to nearby devices and appears in tracked source. For the password, copy `src/ap_local.example.h` to `src/ap_local.h` if that file is missing. Set `AP_PASSWORD` in the ignored local header to a unique password of 8–63 ASCII characters. Never put the password in the example or commit the local header. Keep compiled firmware private.
3. Select **esp32cam → Build**. The first build downloads ESP-IDF dependencies, so do this while online.
4. Connect the MB base. Identify its port under **PlatformIO Home → Devices**, select it, close Serial Monitor and click **Upload**. Reset the board with IO0 released.
5. Select the SSID you configured on your phone and enter the hotspot password from `src/ap_local.h`. Accept the phone's **Stay connected** prompt if it warns about missing internet. Open the address above using HTTP.

Anyone who joins the hotspot can watch, control the LED and access available photos. The page uses unencrypted HTTP. Changing either setting requires another build and upload.

## Preview controls

| Mode | When to use it |
|---|---|
| Balanced | Start here for fixed 640 × 480 video. |
| Steady | Keep 640 × 480 and pace frames toward 15 fps. Actual speed depends on capture and Wi-Fi. |
| Fast | Reduce bandwidth with fixed 320 × 240 video. |
| Auto | Let the camera switch between sizes as transmission speed changes. |

Changing modes briefly reconnects the stream. For a separate MJPEG viewer, close the browser preview first and open [the raw stream](http://192.168.4.1/stream).

**Flash brightness** starts at zero. Return it to zero before leaving the page. The LED can stay on after the tab closes and get hot at high brightness.

## Capture, view and download

1. Disconnect power before inserting a **FAT32 microSD** card. Restore power and reconnect to the camera. The card is optional for live preview.
2. Wait for **Live** and tap **Save photo to SD**. Keep power connected until the filename appears. The photo uses the current stream resolution.
3. Under **SD Photos**, select **Load photos** or **Refresh** after a new capture. Use **Previous** and **Next** to browse up to ten names per page. The order follows the card directory.
4. **View** opens a photo in a new tab. **Download** saves a copy on your device.

Use a dedicated card. The gallery looks in the card root for names like `P123ABCD.JPG` with seven uppercase hexadecimal digits after P. It checks JPEG boundary markers and accepts files up to 1 MiB. A matching JPEG copied onto the card can also appear. The camera never formats the card. Power off before removal.

## Troubleshooting

- **Upload waits at Connecting** — Hold IO0/BOOT, tap RST and release IO0 when writing starts. If needed, disconnect power and remove the card before retrying.
- **Page stops updating** — Check that the phone stayed on your chosen hotspot. Close other viewers, wait for automatic reconnection and refresh if needed.
- **Only Fast appears** — VGA startup was unavailable. Check camera and PSRAM startup messages at 115200 baud.
- **Card error or missing photo** — Check FAT32 readability and free space on a computer. Restart with the card inserted, then refresh the list.

Live video, mode switching and LED control worked on hardware. The gallery build passed PlatformIO and browser tests with simulated responses. Saving to a physical card and checking downloaded files against the originals still need hardware verification.

[Use an existing Wi-Fi network instead](https://github.com/belly1v123/ESP-32-camera/tree/router-setup)
