# AI-Thinker ESP32-CAM | Live preview and microSD photos

**Checked-out version — router-setup (experimental)**

The camera sends live MJPEG video over 2.4 GHz Wi-Fi to one browser viewer. The MB Micro-USB base supplies power and a serial connection for uploading firmware and setup. Video does not appear as a USB webcam.

## Choose a connection

| | `main` — direct hotspot | `router-setup` — experimental |
|---|---|---|
| Connect | Join the camera's **ESP32-CAM** network | Keep your phone on the same LAN as the camera |
| Open | [Camera preview](http://192.168.4.1/) | Open the address shown by **WiFi Setup** |
| Access | Everyone on the camera hotspot can use the controls | Sign in with a separate camera password |
| Photos | Save to SD. The local gallery preview adds viewing and downloads | Save to SD and read the card on a computer |
| Hardware results | Live preview, mode switching and LED control worked on the tested setup | One board obtained an IP but video stalled and reconnected. The other failed Wi-Fi authentication |

Start with **main** for direct viewing. The versions are separate firmware builds. Changing Git branches leaves the board running its last upload.

## What you need

- AI-Thinker ESP32-CAM with camera module and PSRAM, ESP32-CAM MB serial base, a Micro-USB **data** cable and stable 5 V USB power.
- VS Code with PlatformIO IDE. The project selects environment `esp32cam`, Espressif32 7.0.1 and ESP-IDF. Allow internet access for the first dependency download. Build before joining the camera hotspot.
- A browser for viewing. Router provisioning uses a Windows PC with desktop Chrome or Edge and Web Serial.
- Optional FAT32 microSD card for photos. Insert or remove it **only with power disconnected**. Preview works without a card.

## Build and upload

1. Open the folder containing `platformio.ini` in VS Code. Check the branch with `git status -sb`. For a different version, see [Local recovery](#local-recovery).
2. **Main only** — if `src/ap_local.h` is missing, copy `src/ap_local.example.h` to that name. Set `AP_PASSWORD` in the private copy to a unique 8–63 character ASCII password. Keep an existing local header if you want the same hotspot password.
3. In PlatformIO select **esp32cam → Build**. Both branches share a build directory under the PlatformIO core folder. Build one version at a time. Run **Clean** before rebuilding after a branch change.
4. Connect the MB base. In **PlatformIO Home → Devices**, identify the COM port that appears. Close Serial Monitor and any USB setup tab using that port. Select the confirmed port and click **Upload** to replace the board firmware.
5. If upload waits at **Connecting**, hold IO0/BOOT, tap RST and release IO0 when writing begins. After upload, reset with IO0 released. If the card interferes with bootloader entry, power off, remove it and retry. Power off again before reinserting it.

Equivalent PlatformIO terminal commands (replace `COM7` with your actual port)

```powershell
pio run -e esp32cam
pio run -e esp32cam -t upload --upload-port COM7
```

## Connect on main

Join **ESP32-CAM** using the password from your private header. Stay connected if the phone warns about no internet. Open **http://192.168.4.1/** in one tab. For a raw MJPEG viewer, close the preview first and use `http://192.168.4.1/stream` (redirects to port 81). No router setup is needed.

## Connect on router-setup

1. Leave USB connected and close Serial Monitor. Double-click **WiFi Setup.cmd**. The launcher uses PlatformIO Python to serve the setup page on a temporary loopback port. Open the printed local URL in Chrome or Edge if needed.
2. Click **Connect USB & find camera** and select the board's COM port. **Live USB log** shows startup and connection events at 115200 baud. Use **Clear** for a fresh attempt or **Copy log** to review it privately.
3. Enter the 2.4 GHz Personal network name (1–32 UTF-8 bytes), Wi-Fi password and a different camera password (8–63 bytes each). **Show** reveals each password independently. Click **Save and connect** and allow about 30 seconds. Details travel over USB.
4. Look for `CAM IP`. Open the displayed `http://<camera-ip>/` on the same LAN and sign in with the **camera password**. The board saves settings after obtaining an IP. Reopen USB setup if the IP changes or to replace the settings. Close the tab and press Ctrl+C in the launcher when done.
5. If no IP appears, check `CAM DISCONNECT` for the reason code and `CAM RSSI` for signal strength when available. An IP confirms network access only. Guest isolation may block viewing. On one tested board, VGA sensor writes failed, the camera fell back to QVGA and video sends stalled even with an IP. The cause remains unresolved.

## Use the preview

| Mode | Behavior |
|---|---|
| Balanced | Default 640 × 480 when VGA is available |
| Steady | Fixed 640 × 480 with a 15 fps target. Actual speed depends on capture and Wi-Fi |
| Fast | Fixed 320 × 240 for lower bandwidth. May be the only option if VGA initialization fails |
| Auto | Starts at VGA and changes resolution according to frame send times |

Changing modes reconnects video briefly. The page retries a stalled stream with increasing delays up to eight seconds. Refresh if the picture stays frozen. Use one viewer at a time.

**Flash brightness** controls the white LED from 0 to 100%. It starts off. Return it to zero before leaving the page. Closing the tab can leave the LED on, and high brightness produces heat.

## Save and retrieve photos

Wait for **Live**, then press **Save photo to SD** once. The camera saves the next JPEG at the current stream resolution in the card root, for example `P123ABCD.JPG`. Keep power connected until the filename appears. If saving fails, check free space and FAT32 readability on a computer. Restart with the card inserted. One-bit SD mode keeps GPIO4 available for the LED. The firmware does not format the card, delete saved photos or record video.

**SD Photos — pending local changes on main.** The gallery is absent from the committed snapshot firmware at `aee392e` and from `router-setup`. With the gallery build uploaded, click **Load photos** below the preview. Use **Previous** and **Next** for pages of up to ten filenames. **View** opens a new tab. **Download** saves a copy on your device. Click **Refresh** after saving. Directory order may differ from capture order.

The gallery recognizes root filenames consisting of P, seven uppercase hexadecimal digits and .JPG. It checks JPEG boundary markers and limits reads to 1 MiB per photo. A matching file copied onto the card can also qualify. Use a dedicated card.

**Verification at project pause.** Both firmware versions built locally. Snapshot controls and the gallery were tested with simulated responses, including Chrome checks for pagination, links, empty results and errors. Physical card writes, viewing and download integrity still need confirmation. To check, save a frame, find its filename, view it, download it and compare the copy with the original on the powered-off board's removed card.

## Security

Use trusted local networks only. HTTP traffic is unencrypted. Never forward ports 80 or 81 to the internet. Router credentials and camera settings reside in unencrypted device storage. Protect physical USB access. Reflashing may leave stored settings intact. Review logs for private details before sharing.

Keep `src/ap_local.h`, backup ZIPs, binaries, logs, photos and credentials private. Old archives and compiled firmware may contain passwords. The tracked example is a template. Git ignores the local header and common build artifacts, but ignore rules do not remove existing history.

## Local recovery

| Reference | What it restores |
|---|---|
| `stable-preview` · `f40a1a7` | Direct preview before Steady mode, reported smooth |
| `steady-15-test` · `09dac01` | Direct preview with Steady, before SD capture |
| `aee392e` | Direct hotspot plus SD capture, before the gallery |
| `c5586cb` | Router setup, authenticated preview and SD capture |

Run `git status -sb` first. With a clean checkout, use `git switch main` or `git switch router-setup`. If edits are pending, leave them in place and open a separate folder. From main, choose an unused path for each command.

```powershell
git worktree add ../camera-router router-setup
git worktree add --detach ../camera-recovery aee392e
```

Substitute another tag or commit for `aee392e` to inspect it. Open the new folder in VS Code and supply the private header for direct builds. Ignored files and uncommitted edits stay in the original folder. Do not force a switch or hard-reset pending work.

## Optional GitHub publication

The project is local. Before publication, verify the gallery on hardware, review `git diff -- src/main.c src/photo.c`, and commit those files separately if approved. Update the gallery status above. Review both branches, tags and reachable history for secrets, including old versions. Check `git ls-files`, `git status --short` and `git remote`. Keep private material out of Git.

Only after that review and explicit approval, create an empty private repository, substitute its URL below and run the commands from the project folder. Skip adding origin if it already exists and has been verified.

```powershell
git remote add origin <repository-url>
git push -u origin main
git push -u origin router-setup
git push origin stable-preview steady-15-test
```
