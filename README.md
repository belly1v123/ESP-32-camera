# ESP32-CAM hotspot and SD photos

Connect directly to the camera over 2.4 GHz Wi-Fi. No router is required.

## Build and connect

Use an AI-Thinker ESP32-CAM with PSRAM, an MB programmer, a Micro-USB data cable and stable 5 V power. For photos, insert a FAT32 microSD card with power off.

1. Open `hotspot-setup` in VS Code with PlatformIO IDE.
2. Set `AP_NAME` in `src/main.c` to a unique SSID (1–31 ASCII characters recommended). The default is `ESP32-CAM`. The name is public.
3. Copy `src/ap_local.example.h` to `src/ap_local.h` if missing. Set `AP_PASSWORD` in the ignored local header to a unique password of 8–63 ASCII characters. Keep the header and firmware binaries private.
4. Connect USB, select the board's serial port and run **esp32cam → Build → Upload**. Rebuild and upload after changing either setting.
5. Join the chosen SSID with your hotspot password. Stay connected even if the phone reports no internet. Open [http://192.168.4.1/](http://192.168.4.1/).

## Preview and gallery

- **Balanced** uses 640 × 480. **Steady** targets 15 fps at that size. **Fast** uses 320 × 240 and may be the only option if VGA fails. **Auto** switches resolution with network conditions.
- Set **Flash brightness** back to zero before closing the page. The LED can stay on and get hot.
- While live, tap **Save photo to SD**. Wait for the JPEG filename. Under **SD Photos**, tap **Load photos** or **Refresh**, then **View** or **Download**. Use **Previous** and **Next** to change pages. Power off before removing the card.

Use one viewer at a time. Anyone on the hotspot can access the controls and matching photos over HTTP. Use a dedicated card.

Preview, mode switching and the LED worked on hardware. The gallery passed simulated browser tests. Physical SD writes and downloads still need verification.

[Router version](https://github.com/belly1v123/ESP-32-camera/tree/router-setup)
