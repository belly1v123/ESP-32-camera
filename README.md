# ESP32-CAM on a Wi-Fi router

**Experimental.** One board obtained a LAN address but the stream stalled and reconnected. A second board failed authentication.

## Upload and configure over USB

Use an AI-Thinker ESP32-CAM with PSRAM, an MB programmer, stable 5 V power, a Micro-USB data cable and a Windows PC with desktop Chrome or Edge.

1. Open `router-setup` in VS Code with PlatformIO IDE. Connect USB, select the board's COM port and run **esp32cam → Build → Upload**.
2. Keep USB connected. Close Serial Monitor and run **WiFi Setup.cmd**. Open the printed local URL if needed. Click **Connect USB & find camera** and select the same port.
3. Enter the 2.4 GHz network name (1–32 UTF-8 bytes), Wi-Fi password and a separate camera password (8–63 bytes each).
4. For WPA2, leave **WPA/WPA2 Personal compatibility** off. Enable it for older mixed networks only. It allows less secure WPA.
5. Click **Save and connect**. Allow 30 seconds. Check **Live USB log** for `CAM IP`. The board saves settings after it gets an address. Reopen USB setup if the address changes.

## Open the viewer

On the same LAN, open the camera link shown in setup and sign in with the camera password. Use one viewer. If video stalls, try **Fast** at 320 × 240. The tested board still stalled after falling back from 640 × 480. An IP address alone does not confirm video is working.

For a JPEG, insert a FAT32 microSD card with power off. During live video, tap **Save photo to SD** and wait for the filename. Power off and use a card reader to retrieve the file. Physical SD writes still need verification. Return **Flash brightness** to zero before closing the viewer.

If setup fails, check `CAM DISCONNECT` for the reason code or `CAM DHCP TIMEOUT` for an address assignment failure. Guest isolation can block access.

Use a trusted LAN. HTTP and stored settings are unencrypted. Protect USB access and never forward ports 80 or 81 to the internet.

[Direct hotspot version](https://github.com/belly1v123/ESP-32-camera/tree/hotspot-setup)
