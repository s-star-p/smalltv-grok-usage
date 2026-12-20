# Grok usage meter for a SmallTV clone

Firmware for a 240×240 ST7789 desk cube (GeekMagic SmallTV and the AliExpress "smart weather clock" clones). It shows how much of the weekly Grok Bot allowance is used, read from `usage.json` on the `main` branch of a GitHub repository you choose. The repository can be public (no token needed) or private (a read-only token).

Nothing in CI is flashed to a device. The first real flash is a manual step, and it starts with a UART backup.

## Why Arduino, not ESPHome

ESPHome would bring up Wi-Fi, OTA and the panel quickly, but this device is a single drawing with a London-time stale rule, and it may open only two internet services. ESPHome expects its own API, logging and dashboard traffic. The screen also has to be the same code that draws the PNG previews on a computer. A PlatformIO Arduino sketch keeps that drawing in portable C++, with one pin header and one image per board. ESPHome is the better fit for a Home Assistant sensor panel. It is a worse fit here.

## What the screen shows

The ring and the large figure are the **used** percent (`used_percent`, or `100 - remaining_percent` when that field is absent), rounded to the nearest whole number. 0–60 is a soft light grey, 61–80 is a muted orange, and 81–100 is a muted red. There is no green and no "LEFT" label. The main figure has no caption. Zero used is a real reading. A missing reading is never drawn as 0%. A stale reading keeps that colour and adds a cool blue frame and the word STALE, so it is not the same colour as the orange band. No reading uses a darker slate frame. The glass shows this usage screen only. There is no clock screen.

`GROK BOT` stays top left. The plan name from `usage.json` is uppercased and drawn top right in the muted gold accent, on the usage screen and the no-data screen. A missing plan is left blank. The panel is filled only on first boot and when night mode wakes the panel. A fetch repaints the meter and the footer. Fetch status (`NTP`, `FETCH`, `OFFLINE`) replaces the small bottom line instead of blanking the glass.

Text is Roboto (Apache 2.0, see `fonts/LICENSE.txt`), anti-aliased. The big number and percent sign use the bold face with tabular figures, so every digit shares one height and baseline. The header is `GROK BOT` and the plan name. Under the ring is the reset countdown in 20 px Roboto Bold, with no prefix: `3D 9H`, `3H 30M`, `22M`, `<1M` or `NOW`. A small `UPDATED 14:40` sits at the bottom. Times are Europe/London, including daylight saving (last Sunday of March 01:00 UTC through last Sunday of October 01:00 UTC). NTP still sets that clock. The station address is printed on the serial log (`ip …`) and is not drawn on the glass.

| State | What you see |
| --- | --- |
| Fresh | Whole percent, grey, orange, or red ring |
| Stale | Same number, blue frame, the word STALE |
| No reading | `--`, `NO DATA`, and a reason (`OFFLINE`, `ADD REPO`, `BAD TOKEN`, `BAD DATA`) |
| Time not set | The number if we have one, with `NO CLOCK` |

Over the serial console, `p` reopens setup, `n` toggles the night override, and `f` queues a fetch. There is no clock command and no touch input.

Previews (committed PNGs):

| File | Reading |
| --- | --- |
| `previews/screen_used_13.png` | 13% used, plan SUPER, fresh, grey |
| `previews/screen_used_65.png` | 65% used, plan SUPER, fresh, orange |
| `previews/screen_used_90.png` | 90% used, plan SUPER, fresh, red |
| `previews/screen_82.png` | 82% used at Mon 14 Dec 2026 15:00 UK, fresh, red |
| `previews/screen_100.png` | 100% used, fresh, red |
| `previews/screen_30.png` | 30% used, fresh, grey |
| `previews/screen_07.png` | 7% used, fresh, grey |
| `previews/screen_stale.png` | 48.5% used shown as 49, updated at 12:00, seen at 15:00, stale |
| `previews/screen_no_data.png` | no reading, offline, plan SUPER |
| `previews/screen_overnight.png` | 40% used from Mon 21:00, seen Tue 08:00, still fresh |

## When a reading is stale

`usage.json` is rewritten hourly from 09:00 through 21:00 UK time, and not overnight.

- From 09:30 inclusive to 22:00 exclusive, a reading older than 90 minutes is stale. That is long enough to have missed an hourly publish. The window starts at 09:30 so the 09:00 publish has half an hour to land before yesterday's 21:00 reading is called stale.
- Outside that window the last expected publish is 21:00 UK. The reading is stale only when its timestamp is more than 30 minutes before that 21:00. A normal 21:00 file stays fresh all night and until 09:30. A 20:00 file (the 21:00 publish never arrived) stays stale. The 30-minute margin is there so a publish timestamped a little before 21:00 still counts. It is shorter than the one-hour gap, so the stale flag does not clear itself at 22:00.

The device polls about every 20 minutes after a good fetch, and again after 3 minutes if the network failed. An authentication failure waits 20 minutes.

## What it connects to

Only these, plus the DNS lookups they need:

- `https://api.github.com` (TCP 443). The cube reads `usage.json` and `firmware/device-settings.json` with `Accept: application/vnd.github.raw`, and the release tagged `firmware` with `Accept: application/vnd.github+json`.
- Release asset downloads start on `api.github.com` (`GET /repos/{owner}/{repo}/releases/assets/{id}`, `Accept: application/octet-stream`). GitHub answers with a redirect. The cube follows it only when the host is one of:
  - `api.github.com`
  - `github.com`
  - `release-assets.githubusercontent.com`
  - `objects.githubusercontent.com`
  - `github-releases.githubusercontent.com`
- NTP: `0.pool.ntp.org` and `1.pool.ntp.org` (UDP 123)

The token is sent only to `api.github.com`. Redirect hosts get the signed URL and no `Authorization` header. `User-Agent` is `grok-usage-smalltv`.

There is no telemetry and no captive-portal connectivity check to the public internet. The setup page and the LAN pages stay on the local network. `/`, the night form, `/log`, `/fetch` and `/update` are open on that network, with no password. ArduinoOTA is not started.

TLS is checked. The trust anchors are the USERTrust ECC root (expires 18 Jan 2038) and the Sectigo public server root E46, captured from `api.github.com` on 14 Dec 2026. They live in `src/github_roots.h`. The leaf certificate rotates about every 90 days, so it is not pinned. The RSA anchors (USERTrust RSA and Sectigo R46) are in that header and are not parsed. The captured chain is ECDSA. If GitHub presents the RSA chain instead, verification fails and the log shows a status of 0; the RSA anchors can be selected again without recapturing them.

On the ESP8266 the client offers only ECDSA cipher suites. An RSA-4096 handshake does not fit comfortably next to Wi-Fi in the remaining RAM, and GitHub serves an ECDSA chain when the client asks for one. The ESP32-C2 uses the same ECDSA anchors. One `WiFiClientSecure` (one BearSSL client on the ESP8266) is reused and stopped before and after every call, so the 16 KB record buffers are freed before the next connect. If GitHub leaves Sectigo entirely, those anchors have to be replaced and the cube reflashed. That is the tradeoff against shipping a full CA bundle, which does not fit this ESP8266, or against turning verification off, which this firmware does not do.

The serial log prints free heap and the largest free block just before the handshake and never prints the token. The request is allocated after the handshake and wiped before it is freed. A response body is allocated only for HTTP 200, sized to `Content-Length` and capped (768 bytes for a repo file, 6 KB for a release document), and freed before the next connect. A non-200, including the current release 404, does not read a body. If the handshake fails, the last good reading stays on screen and ages under the stale rule.

## Token

Create a **fine-grained** personal access token. Do not use a classic token: a classic `repo` scope can read every private repository on the account.

- Resource owner: the account or organisation that owns your usage repository
- Repository access: **only** that repository
- Permissions: **Contents: Read-only**
- Nothing else (no administration, no pull requests, no workflows)

That is enough for the contents API and for downloading release assets. The token is typed into the setup page and stored in the cube's filesystem (`/cfg.txt`) in the clear. The narrow scope is what limits the damage if the cube is lost. Do not commit a token, and do not reuse a token that can write or that can see other repositories.

## Remote settings

`firmware/device-settings.json` is fetched with the same token, on the same poll as `usage.json`. It can change the colour-band thresholds (grey through 60, orange through 80), the three band colours and the plan-name accent (`#RRGGBB`), the poll interval, the stale-window numbers, and the night window. Night defaults are enabled, `23:00` to `07:00` Europe/London, `night_brightness` 0 and `day_brightness` 255. The end time is exclusive and may be earlier than the start, which is a window that crosses midnight. Out-of-range or malformed fields are ignored, including a night brightness outside 0–255 or a day brightness outside 1–255. If the file is missing or not an object, the compiled defaults stay in force. The stale frame and the offline frame are not in that file, so a bad edit cannot make a stale screen look like the orange band. A choice saved on the cube overrides this file. See the night section below.

## Self-update

On a push to `main`, CI publishes a GitHub release tagged `firmware` with `manifest.json`, `firmware-esp8266.bin`, `firmware-esp32.bin` and `firmware-esp32c2.bin`. Once the clock is set, and then once a day, the cube reads that release. The check runs after the usage fetch has returned, so the two TLS calls do not share a stack frame. There is no published release today, so a finished handshake with no release logs an HTTP status rather than installing anything. The check is not skipped: a future release still has to be noticed. The release document is allocated only after a 200, capped at 6 KB, and freed before the manifest is fetched. A 404 allocates nothing for the body. It installs an image only when `manifest.json` names a higher `major.minor.patch` than `FW_VERSION` in `src/version.h`, and only after the downloaded bytes match the sha256 in the manifest. A mismatch is discarded and the current image keeps running. The C2 build looks for `firmware-esp32c2.bin`. That check runs only after this firmware's own partition table is on the chip. The stock table has a single factory app and no second slot, so GitHub self-update cannot run on the stock layout.

The ESP8266 build uses the 4 MB `eagle.flash.4m2m.ld` layout: two app slots, each about 1,044,464 bytes. The current image is 564,336 bytes, so the other slot has room for an update of this size. If a future image is larger than the free slot, `Update.begin` fails, the cube logs that it does not fit, and it stays on the installed version. The fallback is the open page on the LAN, or a UART write of `firmware.bin` at address 0. The first install still cannot use the stock updater: that slot is about 550 KB or smaller. Self-update works only after this firmware's layout is already on the chip.

The ESP32 Pro image is 1,150,368 bytes and the app slot is 1,966,080 bytes, so the same check has room there too. The ESP32-C2 app file is 1,263,552 bytes and each OTA slot is 1,572,864 bytes (`partitions_4mb.csv`), so the same check has room there as well. LAN upload at `/update` has no password and does not use the internet. The cube that is still on 1.0.2 asks for user `admin` and the OTA password that was saved then; 1.0.3 clears that password on boot.

## Wi-Fi and token setup

1. Power the cube. It opens an open access point named `GrokUsage-Setup` at `192.168.71.1`. That subnet is deliberate: `192.168.4.1` is a common home gateway, and an AP left on that address steals DNS from the station.
2. Join it from a phone or laptop and open `http://192.168.71.1` if the captive page does not appear. Do this at home. The access point has no password, and the token is entered on that page.
3. Pick the 2.4 GHz network. Fill in the GitHub owner and repo that hold `usage.json`. Fill in a GitHub token only if that repository is private; leave it blank for a public repository. The path defaults to `usage.json`. There is no OTA password field.
4. Save. Once the station is connected the setup AP is turned off (`WiFi.softAPdisconnect(true)` and `WiFi.mode(WIFI_STA)`), so it cannot sit on the home LAN. The cube sets the clock from NTP, then fetches the file.

If the home network is already saved and the owner or repo is empty, the corner of the screen says `ADD REPO`. A blank token is fine for a public repository. A token that GitHub rejects (wrong, expired, or missing for a private repository) says `BAD TOKEN`.

Later changes: open `http://<cube-ip>/` (the address is the `ip` line on the serial log). The page, `/log`, `/fetch` and `/update` are open on the LAN. Nothing asks for a password. A password saved by 1.0.2 is wiped on boot and is not shown. The token box is blank on purpose; the page says `set` or `not set`, and leaving the box empty keeps the stored token. Saving the token still reboots. Saving night mode does not.

`GET /log` is the same console text as the 115200 serial port, newest line at the bottom, kept in a 6 KB RAM ring. The first lines are uptime, `FW_VERSION`, free heap, minimum free heap, `maxblk` (the largest free block), `stack min` (the least free bytes left on `loopTask` since boot), Wi-Fi RSSI and the reset reason. Each TLS connect also logs `heap <free> maxblk <largest>`. After a usage fetch and the release check, the ring also has `cycle heap`, `min`, `maxblk` and, on the ESP32, `loop stack min`. ESP8266 has no `loopTask`, so the stack line is omitted there. `GET /log?clear=1` returns the buffer and then empties it. Serving the page does not redraw the glass. The settings page and the log page are allocated for that request and freed after the response. The GitHub token and the Wi-Fi password are not written into the ring; a copy that still reaches the logger is replaced with `***`. The setup portal's own debug print is off, because that print includes the station password. There is no weather key in this firmware.

`GET /fetch`, and the serial byte `f`, queue one usage fetch and one release check. The handler answers `fetch queued` and returns. The cycle runs on the next `loop()` after the web server has returned, so those frames are not part of the measured stack. The serial log then prints `cycle heap`, the lifetime heap minimum, `maxblk`, and `loop stack min`. That is the way to run about ten cycles without waiting a day. `getMinFreeHeap` only decreases, so the minimum is the worst handshake since boot.

`loopTask` stays 8 KB on the ESP32 and the ESP32-C2. 1.0.5 measured 1,060 bytes free of that 8,192 during a successful handshake, about 7.1 KB used. The frames sitting under `mbedtls_ssl_handshake` were `fetch_now`'s 768-byte body, a 192-byte path, and `api_get`'s host, 512-byte URL, 900-byte request and 512-byte redirect buffer, about 3 KB together. The rest, about 4.2 KB, is the handshake itself, including a 512-byte buffer inside the prebuilt `ssl_starttls_handshake`. There is no ArduinoJson in this firmware, and the fetch path does not build Arduino `String`s. Those fetch buffers are now allocated after `connect` returns and freed before the next handshake. The log hook still keeps its line in a static buffer and only calls `vprintf` from an interrupt. Raising the loop stack to 10 KB was left undone: that 2 KB would come out of the heap minimum this release is trying to raise.

1.0.4 used 16 KB. That image's high-water mark was 12,724 bytes free, so the peak was about 3.7 KB, and that was a handshake that failed at the allocator. The extra stack plus the static fetch buffers left about 51 KB of heap. mbedTLS then failed with `SSL - Memory allocation failed` (`-32512`). The prebuilt library allocates two 16 KB record buffers (`CONFIG_MBEDTLS_SSL_MAX_CONTENT_LEN`) and was not built with `CONFIG_MBEDTLS_SSL_VARIABLE_BUFFER_LENGTH`, so a max-fragment-length call does not shrink them. The handshake gives up after 15 seconds. The ISR stack stays 2,096 bytes inside the prebuilt libraries.

1.0.5's lifetime heap minimum was 6,832 bytes. The release check malloc'd its 6 KB body before the handshake, and the log line inside that call showed 66,528 free. The handshake costs about 60 KB, so that call is what set the floor. A 404 now allocates no body, which is the current release result. The first handshake still splits the heap: `stop()` frees the two 16 KB buffers, and Wi-Fi allocations during the handshake can pin the hole, so `maxblk` can drop once. Repeating the cycle should not keep carving it down, because the client object is not allocated again and the 6 KB body is not allocated on a 404. The device log after about ten `/fetch` cycles is the measurement. This tree cannot run the handshake.

## Night

From 23:00 to 07:00 Europe/London the backlight goes fully off and the panel sleeps. Fetching continues, so the morning picture is current. There is no redraw during that sleep. At 07:00 the panel wakes and one full draw runs, then partial updates resume. If the clock is not set yet, the screen stays on. `night_mode` false also leaves it on.

The form on the cube sets enabled, start, end, Off or Dim, the dim level (1–255) and the day brightness (1–255). Those values are stored in `/night.txt`. A saved choice wins over `device-settings.json`, which wins over the compiled defaults. Save applies on the next loop, without a reboot and without asking for the token or the Wi-Fi password again. "Use defaults from GitHub" deletes `/night.txt`.

Brightness 0 is fully off, not a black frame with the backlight still lit. Every board in `include/pins.h` has an active-low backlight GPIO, so that is what the hardware does. The SDC2 pin is GPIO5. 1–254 is 5 kHz PWM on the same pin, so a later settings change can dim instead of switching off. 255 is full DC on. Serial `n` forces the opposite of the current night state and logs `night on` or `night off`; a second `n` follows the schedule again. The setup portal turns the backlight on so the setup screen is readable, then the schedule resumes.

To reopen the access point, send `p` on the serial console at 115200. That brings `GrokUsage-Setup` back at `192.168.71.1` for three minutes. When the page closes, a connected station returns to `WIFI_STA` and the AP is off again. If the cube cannot join Wi-Fi, `run_setup_portal` leaves the access point up (`raise_setup_ap`) and keeps trying. There is no touch or button path.

## Hardware

Pins are all in `include/pins.h`. SPI mode is 3. The backlight is active-low (LOW is lit). `PIN_CS` of -1 means chip-select is tied to ground and is not driven.

| Board | Build | MCU | CLK | MOSI | DC | RST | CS | Backlight |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| SmallTV / Ultra / SD Pro clone | `esp8266` | ESP-12F, 4 MB | 14 | 13 | 0 | 2 | 15 | 5 |
| SmallTV Pro | `esp32` | ESP32, 8 MB | 18 | 23 | 2 | 4 | tied low | 25 |
| SDC2 (ESP32-C2 cube) | `esp32c2` | ESP8684, 4 MB, 26 MHz crystal, USB-C is power only | 1 | 2 | 0 | 3 | tied low | 5, active-low |
| CH340C C2 (other pin map) | `esp32c2_ha` | ESP8684, 4 MB, 26 MHz, CH340C on USB-C | 4 | 6 | 5 | 1 | tied low | 18, active-low |

The common SDC2 board uses the `esp32c2` env compiles `BOARD_ESP32C2` with that map. `esp32c2_ha` (`-D BOARD_ESP32C2_HA`) is the other cube and is not built by CI.

| Signal | GPIO | Source |
| --- | --- | --- |
| SCK | 1 | [smalltv-mod hardware page](https://giovi321.github.io/smalltv-mod/getting-started/hardware/), SDC2 table, and `TFT_SCLK 1` under `SMALLTV_C2_SDC2` in `src/board_esp32c2.h`. Confirmed on a device in [issue #173](https://github.com/giovi321/smalltv-mod/issues/173). |
| MOSI | 2 | Same table and header (`TFT_MOSI 2`). |
| DC | 0 | Same table and header (`TFT_DC 0`). GPIO0 is a boot strap. The firmware does not hold it across reset. |
| RST | 3 | Same table and header (`TFT_RST 3`). |
| CS | tied to GND | Same table: "tied low on the panel, not driven". Header `TFT_CS -1`. |
| Backlight | 5, active-low | Same table and header (`TFT_BL 5`, "PWM, active-low"). |
| Button | none | The hardware page lists no button on this board. |
| Crystal | 26 MHz | Hardware page: ESP8684H, 26 MHz crystal. `sdkconfig.c2` forces `CONFIG_XTAL_FREQ_26` and a 115200 console. The chip is RV32IMC; `tools/c2_arch.py` passes `-march=rv32imc_zicsr_zifencei` so C++ does not emit `amoadd.w`. |

Panel settings, from the same header and from `src/Gfx.cpp` (the SDC2 comment there says the panel, colour order and backlight polarity match the other C2 block):

| Setting | Value | Source |
| --- | --- | --- |
| SPI mode | 3 | `Gfx.cpp` forces `SPI_MODE3`. Required because chip-select stays low. This firmware does the same. |
| Colour order | RGB (`PANEL_BGR` false) | `TFT_BGR 0` in `board_esp32c2.h`: "verified on-device as RGB". Setting the MADCTL BGR bit swaps red and blue. |
| Inversion | on (`PANEL_INVERT` true, command `0x21` INVON) | The constructor is `IPS=true`, which sends INVON. `DEFAULT_COLOR_INVERT` is false, and `invertDisplay(false)` on an IPS panel leaves INVON. That is the normal picture, not a negative. |
| Offsets | 0, 0 | Rotation 0 uses `TFT_COL_OFFSET1` 0 and `TFT_ROW_OFFSET1` 0. `TFT_ROW_OFFSET2` is 80 and applies only to rotations 2 and 3. This firmware draws rotation 0. |
| Size | 240×240 | `TFT_WIDTH` / `TFT_HEIGHT`. SPI clock in `Gfx.cpp`'s bus is the panel clock; this firmware uses 40 MHz, matching the usual ST7789 rate. |

The CH340C board (CLK 4, MOSI 6, DC 5, RST 1, backlight 18, BGR, inverted) is the microscope map in the Home Assistant thread [Installing ESPHome on new Smart Weather Clock](https://community.home-assistant.io/t/installing-esphome-on-new-smart-weather-clock-wifi-weather-station-display/1006172) and the dump in [J0k3r2k1/Smart-weather-clock](https://github.com/J0k3r2k1/Smart-weather-clock). A regular C2 image boots on SDC2 and leaves the screen dark. Build that board with `pio run -e esp32c2_ha`.

Colour defaults: Ultra is BGR with inverted colours. Pro is RGB with inverted colours. SDC2 is RGB with INVON, from the sources above. The HA-thread board is BGR with INVON. If red and blue are swapped, flip `PANEL_BGR`. If the picture looks like a negative, flip `PANEL_INVERT`. DC on the ESP8266 is GPIO0 and reset is GPIO2. On SDC2, DC is also GPIO0. Both are boot straps. The firmware does not hold them during reset.

The three images CI builds:

- `esp8266`: 564,336 bytes of the 1,044,464-byte OTA slot. Static RAM is 46,892 bytes of 81,920 (57.2%). The glyph bitmaps live in flash, not RAM. The log's minimum-heap figure on this core is the current free heap; that core has no minimum counter.
- `esp32`: 1,150,368 bytes of the 1,966,080-byte OTA slot. Static RAM is 55,320 bytes of 327,680 (16.9%). Image header flash size is 8 MB. `loopTask` is 8 KB.
- `esp32c2`: linker flash 1,210,102 bytes of the 1,572,864-byte OTA slot (76.9%). The app file is 1,263,552 bytes, leaving 309,312 bytes in the slot. Static RAM is 44,696 bytes of 278,528 (16.0%). `loopTask` is 8 KB; the prebuilt ISR stack stays 2,096 bytes. Image header: chip id 12, 4 MB, DIO, 60 MHz SPI clock, 64 KB MMU pages. The 60 MHz figure is the SPI clock, not the 26 MHz crystal. Arduino-esp32 3.3.13 ships C2 bootloaders for 30 MHz and 60 MHz SPI only, so the image uses 60 MHz DIO. The chip is RV32IMC; without `-march=rv32imc_zicsr_zifencei` the C++ libraries emit `amoadd.w` and the app dies in the LittleFS constructor before `setup()`. IDF's default console baud for a 26 MHz C2 is 74880, so `sdkconfig.c2` marks UART0 custom on GPIO20/GPIO19 and sets 115200. The stock SDC2 slots are 768 KB each, so this file does not fit them. The stage-1 installer does: `SDC2_smalltv-usage_installer.bin` is 548,528 bytes, 237,904 bytes under 786,432 and under the 700 KB aim. RAM for that image is 34,644 of 278,528. Linker flash is 547,968 of 786,432 (69.7%). `pio run -e esp32c2` still copies Arduino's prebuilt bootloader, whose console is the 74880 default. The factory image on `flash-binaries` replaces that file with a bootloader built from the same IDF at 26 MHz and 115200.

## Flashing

Stock images for these cubes are not published. A UART backup is the only way back. Take it before any erase or write. A serial flash means opening the case. The USB-C port on the ESP8266, the Pro and the SDC2 board is power only. The CH340C C2 (`esp32c2_ha`) is the one whose USB-C speaks serial. Use a 3.3 V USB-UART adapter. 5 V on TX, RX or the pads will damage the chip.

`python -m esptool` below is the standalone esptool (`pip install esptool`). Substitute the serial port (`/dev/ttyUSB0`, `/dev/cu.usbserial-*`, `COM5`).

### ESP8266 (Ultra, SmallTV, SD Pro clone)

Open the case (two screws underneath, then the inner tray). Pads, from the usual ESP-12 header:

| Pad | Adapter |
| --- | --- |
| 3V3 | 3.3 V, or leave it and power the cube from USB-C |
| GND | GND |
| TX | adapter RX |
| RX | adapter TX |
| GPIO0 | GND only while powering on, to enter the bootloader |
| RST | optional, tap to GND to reset |

Hold GPIO0 to GND, power on, then release GPIO0.

```sh
python -m esptool --chip esp8266 --port /dev/ttyUSB0 --baud 460800 \
  read_flash 0x0 0x400000 stock-backup.bin
```

Keep `stock-backup.bin` offline. Writing it back with `write_flash 0x0 stock-backup.bin` restores the chip.

Then, only after that file is stored somewhere safe:

```sh
python -m esptool --chip esp8266 --port /dev/ttyUSB0 erase_flash
python -m esptool --chip esp8266 --port /dev/ttyUSB0 --baud 460800 \
  write_flash 0x0 firmware.bin
```

`firmware.bin` from the `esp8266` build is a full image (bootloader included) and goes at address 0. Erase first so the old filesystem does not collide with LittleFS. The cube then opens `GrokUsage-Setup`.

The stock web updater is a poor first path for this image. Ultra firmware keeps a small app slot and answers "Not Enough Space". SD Pro firmware only accepts a file whose name starts with `SDP`, and the slot is about 550 KB. This image is about 592 KB of code before the boot header, so it does not fit those slots. Use the UART steps.

### SmallTV Pro (ESP32, 8 MB)

USB-C is power only. Open the case. The 6-pad header (pad 1 is the square pad):

| Pad | Function | Adapter |
| --- | --- | --- |
| 1 | GND | GND |
| 2 | TX | adapter RX |
| 3 | RX | adapter TX |
| 4 | 3V3 | 3.3 V, or leave it and power from USB-C |
| 5 | GPIO0 | GND while powering on |
| 6 | RST | optional |

```sh
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 \
  read_flash 0x0 0x800000 stock-backup.bin
```

That is the full 8 MB. Confirm `flash_id` reports 8 MB before you rely on the length. Restore later with `write_flash 0x0 stock-backup.bin`.

Install this firmware:

```sh
python -m esptool --chip esp32 --port /dev/ttyUSB0 erase_flash
python -m esptool --chip esp32 --port /dev/ttyUSB0 --baud 460800 write_flash \
  0x1000 bootloader.bin \
  0x8000 partitions.bin \
  0x10000 firmware.bin
```

Those three files are the `esp32` build. `firmware.bin` alone is the application, for OTA after this layout is in place. The partition table gives two 1.875 MB app slots and a filesystem. The image is built with an 8 MB flash-size header.

### SDC2 wireless install

The full app is 1,263,552 bytes. Each stock slot is 786,432 bytes, so the stock page cannot take it. The first install is `SDC2_smalltv-usage_installer.bin` (548,528 bytes, chip id 12). CI uploads it as `firmware-sdc2-installer`. Do not rename it: the stock page only accepts a name that starts with `SDC2`.

The factory table, probed on an SDC2 and recorded in CAW Clock's `partitions-factory.csv` and [smalltv-mod issue #173](https://github.com/giovi321/smalltv-mod/issues/173):

| Name | Offset | Size |
| --- | --- | --- |
| nvs | `0x9000` | `0x5000` |
| otadata | `0xe000` | `0x2000` |
| app0 | `0x10000` | `0xC0000` (768 KB) |
| app1 | `0xD0000` | `0xC0000` (768 KB) |
| spiffs | `0x190000` | `0x270000` |

After the installer runs, the table matches `partitions_4mb.csv`: nvs and otadata stay, both app slots become 1,572,864 bytes (`0x10000` and `0x190000`), and spiffs is `0x310000` size `0xF0000`. That is the same rewrite CAW Clock's installer does. The new app is written at `0x190000` while the installer is still running in a 768 KB slot, so the write does not overlap the running code. The boot choice is set to slot 1 before the table changes. Under the factory table, slot 1 is the other factory app. Under the new table, slot 1 is the image at `0x190000`.

What the stock page checks, from CAW Clock's disassembly of factory SDC2 V1.2.0 (`notes/pinout-juzipi-sdc2.md`): `POST /update_ota` with form field `update`, file name starting with `SDC2`, and the ESP32 `Update` library checking chip id 12, 4 MB flash and 64 KB MMU pages. The factory app descriptor is zeroed. CAW's own installer is a normal app image and the page accepts it, so a normal chip-id-12 image of this size should pass. No stock `SDC2_` file has been compared yet. Until it is, treat acceptance as likely but not confirmed on every unit.

Wi-Fi. The installer does not erase NVS. It asks the ESP-IDF Wi-Fi driver for the saved station (`esp_wifi_get_config(WIFI_IF_STA)`), which is how CAW's installer joins the network the factory firmware stored. The key names in the CH340C dump from J0k3r2k1 (a different board) are the standard ones: namespace `nvs.net80211`, with `sta.ssid`, `sta.pswd`, `sta.authmode` and `sta.pmk` as strings inside the app, and `ap.ssid` / `ap.passwd` stored in that dump (the AP name there is `Small_TV`). That dump has no saved home network. If the driver has no station, or it does not connect in 20 seconds, the installer opens an open network named `SmallTV-Setup` at `192.168.4.1` and answers DNS with that address so a phone opens the page.

On the screen: SPI mode 3, CLK 1, MOSI 2, DC 0, RST 3, CS not driven, backlight 5 held low (on), RGB, INVON. The installer also sends vertical scroll 3, which CAW found in the factory firmware so the last rows are not hidden by the glass. The main app still uses offset 0.

The page:

1. **Download backup** streams `esp_flash_read` of the whole 4 MB as `stock-sdc2-backup.bin` and shows the SHA-256. The install controls stay off until that download finishes and the bytes hash to the same digest computed at boot.
2. **Upload app** takes `SDC2_smalltv-usage_V1.0.bin` only (the app, not the merged factory image). It is erased into the factory storage at `0x190000` and checked: magic `0xE9`, chip id 12, image checksum, length at least 800 KB.
3. **Install and reboot** is a separate button with a confirm dialog. It sets the boot choice, rewrites the partition table, checks the read-back, then restarts.

Do not unplug while the screen says `INSTALLING`.

A cold power-on leaves the ST7789 in sleep. The backlight is active-low and must stay off until after `SLPOUT` and `DISPON` (120 ms each). The first installer turned the backlight on first and waited only 20 ms after `DISPON`, so a soft reboot still showed the picture the stock firmware had already woken, and a cold boot stayed black. Both images now wait for power and the sleep-out delay before lighting the backlight.

Install writes the boot choice as a valid slot 1 and then swaps the table, so slot 1 is the new app. The stock bootloader keeps booting that slot. It does not return to the installer or the factory app. A later power cycle runs the same app again. Getting the factory image back needs the 4 MB backup written over UART.

Power loss:

| When | What happens |
| --- | --- |
| During backup, or before Install is pressed | Nothing permanent. The stock firmware is still the boot choice. Safe to retry. |
| While the app is being written at `0x190000` | That is factory storage (photos and themes). The stock app slots are not erased. Safe to retry. The photos in that region are already in the backup if the download finished. |
| After the boot choice is set, before the table write | Slot 1 is still the factory slot. If the installer was in slot 0, the next boot is the other factory app. If it was in slot 1, the installer starts again. Not bricked. Upload the installer again if the clock returns to the stock page. |
| During the erase and program of the 4 KB sector at `0x8000` | This is the brick window. It is one flash sector, a few milliseconds. A torn sector has no valid partition table, and the bootloader will not start an app. The only recovery then is UART. |
| After that sector matches the new table | Slot 1 is the new app at `0x190000`. The clock boots it. |

UART remains the recovery path, not the first install. Pads: adapter TX to `RXD0`, adapter RX to `TXD0`, GND to `G`. USB-C is power only. There is no BOOT button. Hold `IO9` to `G` while plugging in USB-C, then release it. 5 V on the pads will damage the chip.

```sh
esptool --chip esp32c2 --port /dev/ttyUSB0 read_flash 0 0x400000 stock-c2-backup.bin
esptool --chip esp32c2 --port /dev/ttyUSB0 write_flash 0x0 stock-c2-backup.bin
```

A full UART install, if the wireless path is not usable:

```sh
esptool --chip esp32c2 --port /dev/ttyUSB0 erase_flash
esptool --chip esp32c2 --port /dev/ttyUSB0 write_flash 0x0 SDC2_smalltv-usage_V1.0.factory.bin
```

`SDC2_smalltv-usage_V1.0.bin` is the app the installer stores and, later, the file for LAN OTA and GitHub self-update. `SDC2_smalltv-usage_V1.0.factory.bin` is UART only. The GitHub release asset `firmware-esp32c2.bin` is the app, not the installer and not the factory image.

The April 2026 dump in J0k3r2k1/Smart-weather-clock is the CH340C board: one 1,536,000-byte factory app, no `SDC2` string, no `/update_ota`. It is not this clock's table.

## OTA after the first flash

Once the cube is on Wi-Fi:

- Browser: `http://<cube-ip>/update`, no password, form field `firmware`, the **app** `firmware.bin` (not a merged factory image). On the ESP8266 that same file is also the full image used for UART. On the C2, the app file is also named `SDC2_smalltv-usage_V1.0.bin`.
- A cube still running 1.0.2 asks for user `admin` and the OTA password saved on that version. 1.0.3 clears the stored password and does not ask again.

That upload does not call out to the internet. It listens on the LAN, and it stays available if the GitHub release check cannot run. `pio run -t upload` is not the path: ArduinoOTA is not running.

## Build

```sh
cd firmware
pio run -e esp8266 -e esp32 -e esp32c2
python3 tools/package_c2.py dist
gcc -Wall -Werror -o /tmp/test_relay installer/test_relay.c installer/src/relay.c -I installer/src
(cd installer && pio run)
```

`dist/SDC2_smalltv-usage_V1.0.bin` is the app. `dist/SDC2_smalltv-usage_V1.0.factory.bin` is the UART image. The C2 env uses pioarduino `espressif32` 55.03.313 (Arduino-esp32 3.3.13) because PlatformIO `espressif32` 6.10.0 has no ESP32-C2 board. The other two envs stay on `espressif8266` 4.2.1 and `espressif32` 6.10.0.

Host checks and the PNG previews, from the repository root:

```sh
firmware/tools/host.sh
```

That compiles the London-time and stale-rule tests against `usage.example.json` (it only reads the file), redraws `firmware/previews`, and checks the ring and frame colours. GitHub Actions runs the same script, then builds `esp8266`, `esp32` and `esp32c2`, and uploads the `.bin` files. The C2 artifact also contains the `SDC2_smalltv-usage_V1.0` app and factory images. A separate job builds `SDC2_smalltv-usage_installer.bin` and fails if it is not under 700 KB. Commit the PNGs again if you change the drawing.

Pinned cores: `espressif8266` 4.2.1, `espressif32` 6.10.0, and pioarduino `espressif32` 55.03.313 for the C2. PlatformIO Core 6.2.0.
