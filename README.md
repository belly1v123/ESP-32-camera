# ESP32-CAM on your home network

**Experimental firmware.** Configure the camera over USB, then open the address assigned by your router. Your phone stays on your existing Wi-Fi network.

One test board obtained an IP address but the video stalled and repeatedly reconnected. The other board failed Wi-Fi authentication. The firmware builds successfully, but reliable streaming remains unresolved.

## What this branch supports

- USB setup with a live connection log and optional WPA/WPA2 Personal compatibility.
- A password-protected camera page for one viewer on the local network.
- Preview modes, LED brightness control and single-frame JPEG capture to microSD.

## Prepare the board and PC

You need an AI-Thinker ESP32-CAM with camera module and PSRAM, an MB serial programmer, stable 5 V power and a Micro-USB data cable. Use a Windows PC with VS Code, PlatformIO IDE and desktop Chrome or Edge for Web Serial. The router must offer a 2.4 GHz Personal network.

1. Open the `router-setup` project folder containing `WiFi Setup.cmd` and `platformio.ini`.
2. Run **esp32cam → Build** in PlatformIO. The first build needs internet access to download ESP-IDF dependencies.
3. Connect the board. Check **PlatformIO Home → Devices** for its COM port. Select that port, close any serial applications and click **Upload**.
4. Reset with IO0 released. Keep the USB cable connected and leave Serial Monitor closed.

## Send Wi-Fi settings over USB

1. Double-click **WiFi Setup.cmd**. The launcher uses PlatformIO's Python installation to serve the setup page on this PC. If the browser does not open, paste the printed local URL into Chrome or Edge.
2. Select **Connect USB & find camera** and choose the board's COM port. Check **Live USB log** for startup messages.
3. Enter the exact Wi-Fi name (1–32 UTF-8 bytes), Wi-Fi password and a separate camera password (8–63 bytes each). Each password has its own **Show** button.
4. Leave **WPA/WPA2 Personal compatibility** off for WPA2. For an older mixed network, enabling it also permits less secure WPA. It cannot guarantee association.
5. Click **Save and connect** and allow about 30 seconds. Settings go to the board over USB. The board saves the new profile after it gets an IP address.
6. Look for **CAM IP** and open the displayed camera link on a device on the same LAN. Use the **camera password** to sign in. The launcher's local URL works only on the setup PC.

Close the setup tab to release the COM port and press Ctrl+C in the launcher. The board retries its saved network on startup. Reopen setup over USB to find a changed address or submit new settings.

## Read the live log

| Message or symptom | What to check |
|---|---|
| USB port unavailable | Close Serial Monitor and other setup tabs. Check the data cable and selected COM port. |
| `CAM DISCONNECT` or `CAM RSSI` | Note the disconnect code and signal strength. Check the network name, password, band and security mode. Signal strength alone cannot confirm authentication. |
| `CAM LINK` followed by `CAM DHCP TIMEOUT` | Wi-Fi associated, but the router did not assign an address in time. Check the router's DHCP service. |
| `CAM IP` but the page will not open | Use the latest address. Check that both devices can reach each other. Guest network isolation can block access. |
| Login works but video reconnects | Close other viewers and try Fast. One board logged VGA sensor write failures, fell back to QVGA and still stalled while sending video. An assigned IP does not confirm camera health. |

Use **Clear** before a new attempt. **Copy log** copies the displayed log. Review it for identifying details before sharing.

## Once video is live

Balanced uses 640 × 480 when available. Steady targets 15 fps at that size. Fast uses 320 × 240, while Auto can switch resolution. Set **Flash brightness** back to zero before closing the page, as the LED can stay on and get hot.

For a snapshot, insert a FAT32 microSD card with power disconnected. Start the camera and wait for **Live**. Select **Save photo to SD** and wait for the filename before disconnecting power. Remove the card with power off and read the JPEG from its root directory on a computer. Physical card writes still need verification.

## Protect access

The setup form keeps passwords out of source code. Saved settings are unencrypted in device storage, and flashing a new build may leave them intact. Protect physical access to the board. The viewer uses HTTP and a session cookie. Use a trusted LAN, sign in again after restart and never forward ports 80 or 81 to the internet.

[Connect directly to the camera instead](https://github.com/belly1v123/ESP-32-camera/tree/hotspot-setup)
