# SmallTV Grok Bot usage display

Custom firmware for the GeekMagic SmallTV range and the "smart weather clock" desk cubes sold on AliExpress. It turns the cube's 240x240 screen into a small meter showing how much of your weekly Grok Bot (or shared plan) usage has been used, so you can see at a glance what is left before you run out and waste tokens on overage or extra credits.

The cube polls a small `usage.json` file from a GitHub repository over HTTPS about every 20 minutes and draws it. The repository can be public or private. The cube also reads display settings from the same repository, and can install newer firmware from that repository's `firmware` release. Apart from NTP time servers, nothing else is contacted. There is no telemetry.

Based on firmware 1.0.8.

## What the screen shows

- `GROK BOT` top left, and the plan name (tier) from `usage.json` top right, for example `SUPER`.
- A circular progress gauge (ring) and a large whole-number percentage of usage **used**. Light grey up to 60, muted orange from 61 to 80, muted red from 81 to 100. The thresholds and colours can be changed in `firmware/device-settings.json`.
- Under the ring, the reset countdown: the time until the weekly limit resets, such as `3D 9H`, `3H 30M` or `22M`.
- `UPDATED 14:40` at the bottom: the last-updated time of the reading, in UK (Europe/London) time.
- A blue frame and the word `STALE` when the reading is old. `NO DATA` with a reason when there is no reading: `OFFLINE`, `ADD REPO` (owner or repo not set yet), `BAD TOKEN` (GitHub rejected the token) or `BAD DATA`.
- Night mode: by default the screen switches fully off from 23:00 to 07:00 UK time, while fetching carries on.

![Preview of the usage screen](firmware/previews/screen_used_65.png)

## Supported devices and chipsets

Every supported board uses the same 240x240 ST7789 SPI panel. The boards differ in chip, flash size and screen wiring, so each one has its own build. The table lists only the boards the firmware has a build for (`firmware/platformio.ini` and `firmware/include/pins.h`).

| Board | Chipset | Flash | PlatformIO env | USB-C port | First flash | Built by CI |
| --- | --- | --- | --- | --- | --- | --- |
| SmallTV / SmallTV Ultra / SD Pro clone | ESP8266 (ESP-12F module) | 4 MB | `esp8266` | Power only | Serial (UART) | Yes |
| SmallTV Pro | ESP32 (classic) | 8 MB | `esp32` | Power only | Serial (UART) | Yes |
| Smart weather clock cube running SDC2 stock firmware | ESP32-C2 / ESP8684 (26 MHz crystal, chip id 12) | 4 MB | `esp32c2` | Power only | Serial (UART), or two-step web installer | Yes |
| Smart weather clock cube with CH340C (the board from the Home Assistant thread) | ESP32-C2 / ESP8684 (26 MHz crystal) | 4 MB | `esp32c2_ha` | Serial | Serial over USB-C | No, build it yourself |

All four boards: 240x240 ST7789 screen over SPI mode 3, active-low backlight, and Wi-Fi on 2.4 GHz. Screen pins for each board are listed in `firmware/FIRMWARE.md` (Hardware).

### Updates after the first flash

- **Web OTA:** every board has a browser upload page at `http://<cube-ip>/update`.
- **GitHub self-update:** once a day each board checks the `firmware` release in your repository and installs a newer version after checking its SHA-256. This only works once this firmware's own two-slot partition layout is on the chip; the stock layouts do not have room or a second slot.
- The release contains `firmware-esp8266.bin`, `firmware-esp32.bin` and `firmware-esp32c2.bin`. Both C2 builds report as `esp32c2`, so a CH340C cube would pick up the SDC2 image, which boots but leaves its screen dark. Update `esp32c2_ha` cubes through `/update` with a build you make yourself.

### How to tell which board you have

- **Listing or label:** "SmallTV Pro" is the ESP32 board. "SmallTV", "SmallTV Ultra" and "SD Pro" use the ESP8266 build.
- **Stock update page:** if the stock firmware's update page only accepts files whose names start with `SDC2`, it is the SDC2 ESP32-C2 cube. SD Pro stock firmware only accepts names starting with `SDP`.
- **Stock backup filename:** the SDC2 two-step installer saves the backup as `stock-sdc2-backup.bin`.
- **USB-C:** if plugging the cube into a computer shows a CH340 serial port, it is the CH340C ESP32-C2 board (`esp32c2_ha`). On the ESP8266, Pro and SDC2 boards, USB-C is power only.
- **Surest check:** open the case and read the chip or module marking (ESP-12F, ESP32 or ESP8684), or back up the flash over serial and check the chip with `esptool flash_id`.
- If an SDC2 image boots but the screen stays dark, try `esp32c2_ha`. If the colours are wrong, see the colour notes in `firmware/FIRMWARE.md`.

## Quick start

### 1. Back up the stock firmware

**Take a full backup of the stock firmware over serial first.** Stock images are not published, so the backup is the only way back. A serial connection means opening the case and wiring a 3.3 V USB-to-serial adapter to the board (except on the CH340C board, where USB-C provides serial). Never use 5 V on the serial pins.

### 2. Build or download the firmware

You need [PlatformIO](https://platformio.org/) (Core 6.2.0 was used).

```sh
cd firmware
pio run -e esp8266 -e esp32 -e esp32c2
python3 tools/package_c2.py dist
# CH340C board only:
pio run -e esp32c2_ha
```

The `.bin` files land in `firmware/.pio/build/<env>/`. On the C2, `dist/SDC2_smalltv-usage_V1.0.bin` is the app image for OTA and `dist/SDC2_smalltv-usage_V1.0.factory.bin` is the full image for serial flashing. If the repository publishes a `firmware` release, you can download the built images from there instead.

Host tests and screen previews, from the repository root:

```sh
firmware/tools/host.sh
```

### 3. First flash

- **ESP8266 and ESP32 boards:** flash the app over serial with esptool or `pio run -e <env> -t upload`. The stock web updater cannot take this image: the Ultra updater answers "Not Enough Space" and the SD Pro updater only accepts `SDP` file names.
- **ESP32-C2 (SDC2):** the full app (about 1.3 MB) does not fit the stock updater's 768 KB slots. Either write `SDC2_smalltv-usage_V1.0.factory.bin` over serial at address 0, or use the two-step web route: upload the small stage-1 installer `SDC2_smalltv-usage_installer.bin` from the stock update page, then upload the app from the installer's own page. The installer makes you download a backup before it lets you install.
- **ESP32-C2 CH340C (`esp32c2_ha`):** flash your own build over the USB-C serial port.

Serial wiring, commands and the SDC2 installer steps are in `firmware/FIRMWARE.md` (Flashing).

### 4. Wi-Fi and repo setup

1. Power the cube. It opens a Wi-Fi access point called `GrokUsage-Setup` (no password) at `http://192.168.71.1`.
2. Join it from a phone or laptop. If the setup page does not open by itself, browse to `http://192.168.71.1`.
3. Pick your 2.4 GHz Wi-Fi network and enter its password.
4. Fill in **GitHub owner** and **GitHub repo**: the repository that holds your `usage.json`.
5. **GitHub token:** leave it blank if that repository is public. If it is private, enter a fine-grained personal access token limited to that one repository with **Contents: Read-only** and nothing else.
6. Leave **JSON path** as `usage.json` unless you store the file elsewhere. Save.

After that, the cube's own page is at `http://<cube-ip>/`, where you can change the repo, token and night mode, read the log (`/log`), force a fetch (`/fetch`) and upload firmware (`/update`). These pages have no password and are open to anyone on your local network. The token is never shown on them.

On the serial console (115200), `p` reopens the setup portal, `f` queues a fetch and `n` toggles night mode.

### 5. Updating over Wi-Fi (OTA)

- **Browser:** open `http://<cube-ip>/update`, choose the **app** `.bin` (not a merged factory image) and press Update. On the C2 the app file is `SDC2_smalltv-usage_V1.0.bin`.
- **From GitHub:** once a day the cube checks the release tagged `firmware` in your repository. If its `manifest.json` names a newer version, it downloads the image for its board, checks the SHA-256, and installs it.

Keep `/update` working: it is the recovery route if a bad build stops GitHub updates.

## usage.json

Put `usage.json` at the root of the `main` branch of your repository. Start from [`usage.example.json`](usage.example.json):

```json
{
  "remaining_percent": 62.5,
  "used_percent": 37.5,
  "resets_at": "2030-01-07T23:00:00Z",
  "updated_at": "2030-01-04T14:40:00Z",
  "plan": "Example",
  "shared_with_other_apps": true,
  "extra_credits_usd": 5.00
}
```

| Field | Meaning |
| --- | --- |
| `used_percent` | Percentage of the weekly limit used. This is the big number. |
| `remaining_percent` | Percentage left. Used only if `used_percent` is missing (shown as 100 minus this). |
| `resets_at` | When the weekly limit resets, ISO 8601 with a time zone. Drives the countdown. |
| `updated_at` | When this reading was published, ISO 8601. Drives the `UPDATED` time and the stale check. |
| `plan` | Plan name shown top right, for example `Super`. Optional. |
| `shared_with_other_apps` | `true` if the limit is shared with other apps on the plan. Informational. |
| `extra_credits_usd` | Extra usage credit balance in US dollars. Informational, not drawn. |

The cube reads `usage.json` about every 20 minutes (`poll_minutes` in `firmware/device-settings.json`).

## Display settings

`firmware/device-settings.json` in your repository sets the colour bands and colours, the poll interval, the stale-reading rules and the default night mode. The cube fetches it on every poll, so edits apply without reflashing. A night mode choice saved on the cube's own page overrides this file.

## Night mode

By default the screen turns fully off from 23:00 to 07:00 UK time and fetching carries on, so the morning picture is current. Change it on the cube's page at `http://<cube-ip>/`: turn it on or off, set the start and end times, choose **Off** or **Dim** (with a dim level), and set the day brightness. **Use defaults from GitHub** goes back to `device-settings.json`.

## Publishing usage from Grok Bot

The cube only displays what is in `usage.json`; something has to write that file. With Grok Bot you can:

1. Create a GitHub repository for the file (public if you do not mind your usage figures being visible, otherwise private plus a read-only token on the cube). Add `usage.json` (copy `usage.example.json`) and, if you want to change the look, `firmware/device-settings.json`.
2. Ask Grok Bot to check your subscription usage and update `usage.json` on a schedule, for example hourly during the day. Grok Bot needs write access to that repository, for example through its GitHub connector or a fine-grained token with **Contents: Read and write** kept as a secret, never committed.
3. Each update should write the fields above, with `updated_at` set to the current time.

Any other script or automation that writes the same JSON works just as well.

## Publishing firmware releases

On a push to `main` that touches `firmware/`, the GitHub Actions workflow builds the three CI boards (`esp8266`, `esp32`, `esp32c2`) and the SDC2 installer, and replaces the `firmware` release with `manifest.json` and the three images. `esp32c2_ha` is not built by CI. Give the workflow write permission (Settings, Actions, General, Workflow permissions: read and write) if it cannot create the release. Bump `FW_VERSION` in `firmware/src/version.h` when you want cubes to install a new build.

## Licence

The Roboto fonts are under the Apache License 2.0 (`firmware/fonts/LICENSE.txt`).
