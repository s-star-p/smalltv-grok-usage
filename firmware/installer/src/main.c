// SDC2 stage-1 installer. The stock updater can only store 768 KB.
// This image boots in whichever factory slot it lands in, offers a full
// 4 MB backup, then on an explicit button writes the real app into the
// factory storage area and rewrites the partition table the way CAW Clock
// does. See FIRMWARE.md for the power-loss window.
#include "relay.h"

#include <stdio.h>
#include <string.h>

#include "esp_flash.h"
#include "esp_http_server.h"
#include "esp_image_format.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_rom_crc.h"
#include "esp_rom_md5.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "mbedtls/sha256.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"

#define PIN_SCLK 1
#define PIN_MOSI 2
#define PIN_DC 0
#define PIN_RST 3
#define PIN_BL 5

#define FLASH_BYTES 0x400000u
#define NEW_APP_ADDR 0x190000u
#define NEW_APP_MAX 0x180000u
#define TABLE_ADDR 0x8000u

static spi_device_handle_t g_spi;
static SemaphoreHandle_t g_mu;
static char g_line[4][28];
static int g_backup_done;
static int g_image_ok;
static uint32_t g_image_len;
static char g_backup_sha[65];
static char g_image_sha[65];
static uint8_t g_buf[4096];
static volatile int g_have_ip;
static int g_ap_mode;

// 5-wide, 7-tall, bit 0 is the top row. Original bitmaps for this installer.
static const uint8_t *glyph(char c) {
  static const uint8_t space[5] = {0, 0, 0, 0, 0};
  static const struct {
    char c;
    uint8_t col[5];
  } font[] = {
      {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}}, {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
      {'2', {0x42, 0x61, 0x51, 0x49, 0x46}}, {'3', {0x41, 0x49, 0x49, 0x49, 0x36}},
      {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}}, {'5', {0x4F, 0x49, 0x49, 0x49, 0x31}},
      {'6', {0x3E, 0x49, 0x49, 0x49, 0x30}}, {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
      {'8', {0x36, 0x49, 0x49, 0x49, 0x36}}, {'9', {0x06, 0x49, 0x49, 0x49, 0x3E}},
      {'A', {0x7E, 0x09, 0x09, 0x09, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
      {'C', {0x3E, 0x41, 0x41, 0x41, 0x41}}, {'D', {0x7F, 0x41, 0x41, 0x41, 0x3E}},
      {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
      {'G', {0x3E, 0x41, 0x41, 0x49, 0x79}}, {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
      {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}}, {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
      {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
      {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}}, {'N', {0x7F, 0x02, 0x04, 0x08, 0x7F}},
      {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}}, {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
      {'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}}, {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
      {'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
      {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}}, {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
      {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
      {'Y', {0x03, 0x04, 0x78, 0x04, 0x03}}, {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
      {'.', {0x00, 0x60, 0x60, 0x00, 0x00}}, {':', {0x00, 0x36, 0x36, 0x00, 0x00}},
      {'-', {0x08, 0x08, 0x08, 0x08, 0x08}}, {'/', {0x40, 0x30, 0x08, 0x06, 0x01}},
      {'%', {0x43, 0x33, 0x08, 0x66, 0x61}},
  };
  if (c >= 'a' && c <= 'z') c = (char)(c - 32);
  for (size_t i = 0; i < sizeof font / sizeof font[0]; ++i)
    if (font[i].c == c) return font[i].col;
  return space;
}

static void spi_bytes(int dc, const uint8_t *data, size_t n) {
  gpio_set_level(PIN_DC, dc);
  while (n) {
    size_t chunk = n > 256 ? 256 : n;
    spi_transaction_t t = {.length = chunk * 8, .tx_buffer = data};
    spi_device_transmit(g_spi, &t);
    data += chunk;
    n -= chunk;
  }
}

static void cmd(uint8_t c, const uint8_t *data, size_t n) {
  spi_bytes(0, &c, 1);
  if (n) spi_bytes(1, data, n);
}

static void set_window(int x, int y, int w, int h) {
  uint8_t col[4] = {0, (uint8_t)x, 0, (uint8_t)(x + w - 1)};
  uint8_t row[4] = {0, (uint8_t)y, 0, (uint8_t)(y + h - 1)};
  cmd(0x2A, col, 4);
  cmd(0x2B, row, 4);
  cmd(0x2C, NULL, 0);
}

static void fill_rect(int x, int y, int w, int h, uint16_t color) {
  if (w <= 0 || h <= 0) return;
  set_window(x, y, w, h);
  gpio_set_level(PIN_DC, 1);
  uint8_t line[240 * 2];
  uint8_t hi = (uint8_t)(color >> 8), lo = (uint8_t)color;
  for (int i = 0; i < w; ++i) {
    line[2 * i] = hi;
    line[2 * i + 1] = lo;
  }
  for (int row = 0; row < h; ++row) spi_bytes(1, line, (size_t)w * 2);
}

static void draw_text(int y, const char *s, uint16_t color) {
  fill_rect(0, y, 240, 18, 0);
  int width = (int)strlen(s) * 12 - 2;
  if (width < 0) width = 0;
  int x = (240 - width) / 2;
  if (x < 0) x = 0;
  for (const char *p = s; *p; ++p, x += 12) {
    const uint8_t *col = glyph(*p);
    for (int cx = 0; cx < 5; ++cx)
      for (int cy = 0; cy < 7; ++cy)
        if ((col[cx] >> cy) & 1) fill_rect(x + cx * 2, y + cy * 2, 2, 2, color);
  }
}

static void screen_set(const char *a, const char *b, const char *c, const char *d) {
  xSemaphoreTake(g_mu, portMAX_DELAY);
  snprintf(g_line[0], sizeof g_line[0], "%s", a ? a : "");
  snprintf(g_line[1], sizeof g_line[1], "%s", b ? b : "");
  snprintf(g_line[2], sizeof g_line[2], "%s", c ? c : "");
  snprintf(g_line[3], sizeof g_line[3], "%s", d ? d : "");
  xSemaphoreGive(g_mu);
}

static void screen_paint(void) {
  char line[4][28];
  xSemaphoreTake(g_mu, portMAX_DELAY);
  memcpy(line, g_line, sizeof line);
  xSemaphoreGive(g_mu);
  draw_text(36, line[0], 0xFFFF);
  draw_text(70, line[1], 0xFFFF);
  draw_text(104, line[2], 0xC618);
  draw_text(138, line[3], 0xC618);
}

static void display_init(void) {
  gpio_config_t out = {
      .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RST) | (1ULL << PIN_BL),
      .mode = GPIO_MODE_OUTPUT,
      .pull_up_en = GPIO_PULLUP_DISABLE,
      .pull_down_en = GPIO_PULLDOWN_DISABLE,
      .intr_type = GPIO_INTR_DISABLE,
  };
  gpio_config(&out);
  // Active-low backlight stays off until the panel is out of sleep. Driving it
  // on before SLPOUT leaves a cold panel looking black. A soft reboot does not
  // drop the panel's supply, so the stock firmware's earlier init hid this.
  gpio_set_level(PIN_BL, 1);
  gpio_set_level(PIN_RST, 1);
  vTaskDelay(pdMS_TO_TICKS(200));
  gpio_set_level(PIN_RST, 0);
  vTaskDelay(pdMS_TO_TICKS(20));
  gpio_set_level(PIN_RST, 1);
  vTaskDelay(pdMS_TO_TICKS(200));

  spi_bus_config_t bus = {
      .mosi_io_num = PIN_MOSI,
      .miso_io_num = -1,
      .sclk_io_num = PIN_SCLK,
      .quadwp_io_num = -1,
      .quadhd_io_num = -1,
      .max_transfer_sz = 4096,
  };
  spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
  spi_device_interface_config_t dev = {
      .clock_speed_hz = 10 * 1000 * 1000,
      .mode = 3,
      .spics_io_num = -1,
      .queue_size = 1,
  };
  spi_bus_add_device(SPI2_HOST, &dev, &g_spi);

  cmd(0x01, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(150));
  cmd(0x11, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(150));
  const uint8_t colmod[] = {0x55};
  cmd(0x3A, colmod, 1);
  const uint8_t madctl[] = {0x00};
  cmd(0x36, madctl, 1);
  const uint8_t porch[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
  cmd(0xB2, porch, 5);
  const uint8_t gctrl[] = {0x35};
  cmd(0xB7, gctrl, 1);
  const uint8_t vcom[] = {0x19};
  cmd(0xBB, vcom, 1);
  const uint8_t lcm[] = {0x2C};
  cmd(0xC0, lcm, 1);
  const uint8_t vdv[] = {0x01};
  cmd(0xC2, vdv, 1);
  const uint8_t vrh[] = {0x12};
  cmd(0xC3, vrh, 1);
  const uint8_t vds[] = {0x20};
  cmd(0xC4, vds, 1);
  const uint8_t frame[] = {0x0F};
  cmd(0xC6, frame, 1);
  const uint8_t power[] = {0xA4, 0xA1};
  cmd(0xD0, power, 2);
  cmd(0x21, NULL, 0);
  cmd(0x13, NULL, 0);
  cmd(0x29, NULL, 0);
  const uint8_t scroll[] = {0x00, 0x03};
  cmd(0x37, scroll, 2);
  vTaskDelay(pdMS_TO_TICKS(120));
  gpio_set_level(PIN_BL, 0);
  fill_rect(0, 0, 240, 240, 0);
}

static void sha256_flash(uint32_t addr, uint32_t length, char hex[65]) {
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  for (uint32_t done = 0; done < length;) {
    uint32_t n = length - done;
    if (n > sizeof g_buf) n = sizeof g_buf;
    esp_flash_read(NULL, g_buf, addr + done, n);
    mbedtls_sha256_update(&sha, g_buf, n);
    done += n;
  }
  uint8_t dig[32];
  mbedtls_sha256_finish(&sha, dig);
  mbedtls_sha256_free(&sha);
  for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", dig[i]);
}

static int factory_layout(const esp_partition_t **spiffs) {
  const esp_partition_t *app0 =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
  const esp_partition_t *app1 =
      esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
  const esp_partition_t *data =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, NULL);
  if (!app0 || !app1 || !data) return 0;
  if (app0->address != 0x10000 || app0->size != 0xC0000) return 0;
  if (app1->address != 0xD0000 || app1->size != 0xC0000) return 0;
  if (data->address != NEW_APP_ADDR || data->size < NEW_APP_MAX) return 0;
  *spiffs = data;
  return 1;
}

static void rom_md5(const uint8_t *data, size_t length, uint8_t digest[16]) {
  md5_context_t ctx;
  esp_rom_md5_init(&ctx);
  esp_rom_md5_update(&ctx, data, length);
  esp_rom_md5_final(digest, &ctx);
}

// Boot choice for OTA slot `slot` (0 or 1), marked already valid so the
// bootloader does not roll it back. Written before the table changes:
// under the factory table slot 1 is still the other factory app.
static int select_slot(uint32_t slot) {
  const esp_partition_t *otadata =
      esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_OTA, NULL);
  if (!otadata || otadata->size < 0x2000) return 0;
  esp_ota_select_entry_t entries[2];
  uint32_t newest = 0;
  int older = 0;
  for (int i = 0; i < 2; ++i) {
    esp_partition_read(otadata, i * 0x1000, &entries[i], sizeof entries[i]);
    int valid = entries[i].ota_seq != 0xFFFFFFFFu &&
                entries[i].crc == esp_rom_crc32_le(UINT32_MAX, (const uint8_t *)&entries[i].ota_seq, 4);
    if (valid && entries[i].ota_seq >= newest) {
      newest = entries[i].ota_seq;
      older = 1 - i;
    }
  }
  uint32_t seq = ota_seq_for_slot(newest, slot);
  esp_ota_select_entry_t entry;
  memset(&entry, 0xFF, sizeof entry);
  entry.ota_seq = seq;
  entry.ota_state = ESP_OTA_IMG_VALID;
  entry.crc = esp_rom_crc32_le(UINT32_MAX, (const uint8_t *)&entry.ota_seq, 4);
  if (esp_partition_erase_range(otadata, older * 0x1000, 0x1000) != ESP_OK) return 0;
  if (esp_partition_write(otadata, older * 0x1000, &entry, sizeof entry) != ESP_OK) return 0;
  return 1;
}

static const char *INDEX =
    "<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>SDC2 installer</title><style>body{margin:0;background:#10141a;color:#e8eaed;"
    "font:16px sans-serif}main{max-width:34rem;margin:auto;padding:16px}button,input{font:16px "
    "sans-serif}button{padding:10px 14px;margin:8px 8px 8px 0}code{word-break:break-all}"
    "p.warn{color:#f0c674}</style><main><h2>SDC2 installer</h2>"
    "<p>Download the backup before anything is erased. The install button stays off until that "
    "download finishes.</p><p>Backup SHA-256<br><code id=sha>...</code></p>"
    "<p><a id=dl href=/backup download=stock-sdc2-backup.bin><button type=button>Download backup</button></a></p>"
    "<p class=warn id=msg>Backup not downloaded yet.</p>"
    "<p>Then choose the app image <code>SDC2_smalltv-usage_V1.0.bin</code> (not the factory image).</p>"
    "<input id=file type=file accept=.bin><button id=up disabled>Upload app</button>"
    "<button id=go disabled>Install and reboot</button>"
    "<p class=warn>Do not unplug while the screen says INSTALLING. A power cut during the partition "
    "table write can leave the clock unable to boot.</p></main><script>"
    "async function status(){const s=await (await fetch('/status')).json();"
    "document.getElementById('sha').textContent=s.sha||'';"
    "document.getElementById('up').disabled=!s.backup;"
    "document.getElementById('go').disabled=!(s.backup&&s.image);"
    "document.getElementById('msg').textContent=s.image?'App checked. Install when ready.':"
    "(s.backup?'Backup saved on this browser. Upload the app.':'Backup not downloaded yet.');}"
    "document.getElementById('dl').onclick=async function(e){e.preventDefault();"
    "const r=await fetch('/backup');if(!r.ok){alert('backup failed');return;}"
    "const b=await r.blob();const a=document.createElement('a');a.href=URL.createObjectURL(b);"
    "a.download='stock-sdc2-backup.bin';a.click();status();};"
    "document.getElementById('up').onclick=async function(){const f=document.getElementById('file').files[0];"
    "if(!f)return;const r=await fetch('/upload',{method:'POST',headers:{'Content-Type':'application/octet-stream'},body:f});"
    "alert(await r.text());status();};"
    "document.getElementById('go').onclick=async function(){if(!confirm('Rewrite the partition table and reboot? Do not unplug.'))return;"
    "const r=await fetch('/install',{method:'POST'});alert(await r.text());};"
    "status();setInterval(status,2000);</script>";

static esp_err_t handle_index(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  return httpd_resp_send(req, INDEX, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_status(httpd_req_t *req) {
  char body[180];
  snprintf(body, sizeof body, "{\"backup\":%s,\"image\":%s,\"sha\":\"%s\",\"image_bytes\":%u}",
           g_backup_done ? "true" : "false", g_image_ok ? "true" : "false", g_backup_sha,
           (unsigned)g_image_len);
  httpd_resp_set_type(req, "application/json");
  return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_backup(httpd_req_t *req) {
  if (g_image_ok) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "backup window closed");
  screen_set("SENDING BACKUP", "4 MB", "DO NOT RESET", "");
  httpd_resp_set_type(req, "application/octet-stream");
  httpd_resp_set_hdr(req, "Content-Disposition", "attachment; filename=stock-sdc2-backup.bin");
  httpd_resp_set_hdr(req, "X-Backup-SHA256", g_backup_sha);
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  int ok = 1;
  for (uint32_t off = 0; ok && off < FLASH_BYTES; off += sizeof g_buf) {
    if (esp_flash_read(NULL, g_buf, off, sizeof g_buf) != ESP_OK) ok = 0;
    else {
      mbedtls_sha256_update(&sha, g_buf, sizeof g_buf);
      if (httpd_resp_send_chunk(req, (const char *)g_buf, sizeof g_buf) != ESP_OK) ok = 0;
    }
    if ((off & 0x3FFFF) == 0) {
      char pct[16];
      snprintf(pct, sizeof pct, "%u%%", (unsigned)((off * 100u) / FLASH_BYTES));
      screen_set("SENDING BACKUP", pct, "DO NOT RESET", "");
    }
  }
  uint8_t dig[32];
  mbedtls_sha256_finish(&sha, dig);
  mbedtls_sha256_free(&sha);
  char hex[65];
  for (int i = 0; i < 32; ++i) snprintf(hex + 2 * i, 3, "%02x", dig[i]);
  if (ok) httpd_resp_send_chunk(req, NULL, 0);
  if (ok && strcmp(hex, g_backup_sha) == 0) {
    g_backup_done = 1;
    screen_set("BACKUP SENT", "UPLOAD THE APP", "THEN INSTALL", "");
  } else {
    screen_set("BACKUP FAILED", "TRY AGAIN", "", "");
    return ESP_FAIL;
  }
  return ESP_OK;
}

static int image_is_c2_app(uint32_t addr, uint32_t length) {
  esp_image_header_t header;
  if (esp_flash_read(NULL, &header, addr, sizeof header) != ESP_OK) return 0;
  if (header.magic != ESP_IMAGE_HEADER_MAGIC || header.chip_id != ESP_CHIP_ID_ESP32C2) return 0;
  esp_partition_pos_t pos = {.offset = addr, .size = length};
  esp_image_metadata_t meta;
  if (esp_image_verify(ESP_IMAGE_VERIFY, &pos, &meta) != ESP_OK) return 0;
  // The full app is about 1.3 MB. Reject the installer itself and a
  // merged factory image, whose first image is only the bootloader.
  if (meta.image_len < 800 * 1024 || meta.image_len > length) return 0;
  return 1;
}

static esp_err_t handle_upload(httpd_req_t *req) {
  if (!g_backup_done) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "download the backup first");
  if (req->content_len <= 0 || (uint32_t)req->content_len > NEW_APP_MAX)
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "app does not fit the 1.5 MB slot");
  const esp_partition_t *spiffs = NULL;
  if (!factory_layout(&spiffs))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not the factory partition table");
  screen_set("RECEIVING APP", "ERASING", "DO NOT UNPLUG", "");
  uint32_t length = (uint32_t)req->content_len;
  uint32_t erase = (length + 0xFFFF) & ~0xFFFFu;
  if (erase > spiffs->size) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "too large");
  g_image_ok = 0;
  for (uint32_t off = 0; off < erase; off += 0x10000) {
    if (esp_partition_erase_range(spiffs, off, 0x10000) != ESP_OK)
      return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "erase failed");
  }
  uint32_t got = 0;
  uint32_t filled = 0;
  while (got < length) {
    size_t want = sizeof g_buf - filled;
    if (want > length - got) want = length - got;
    int n = httpd_req_recv(req, (char *)g_buf + filled, want);
    if (n == HTTPD_SOCK_ERR_TIMEOUT) continue;
    if (n <= 0) return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "upload stopped");
    filled += (uint32_t)n;
    got += (uint32_t)n;
    if (filled < sizeof g_buf && got < length) continue;
    uint32_t padded = (filled + 15u) & ~15u;
    if (padded > filled) memset(g_buf + filled, 0xFF, padded - filled);
    if (esp_partition_write(spiffs, got - filled, g_buf, padded) != ESP_OK)
      return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "write failed");
    filled = 0;
    if ((got & 0x1FFFF) < 4096) {
      char pct[16];
      snprintf(pct, sizeof pct, "%u%%", (unsigned)((got * 100u) / length));
      screen_set("RECEIVING APP", pct, "DO NOT UNPLUG", "");
    }
  }
  screen_set("CHECKING APP", "SHA-256", "", "");
  sha256_flash(NEW_APP_ADDR, length, g_image_sha);
  if (!image_is_c2_app(NEW_APP_ADDR, length)) {
    screen_set("APP REJECTED", "NOT AN SDC2 APP", "UPLOAD AGAIN", "");
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not an ESP32-C2 app image");
  }
  g_image_len = length;
  g_image_ok = 1;
  screen_set("APP READY", "PRESS INSTALL", "DO NOT UNPLUG", "AFTER THAT");
  httpd_resp_set_type(req, "text/plain");
  char body[120];
  snprintf(body, sizeof body, "app stored, sha256 %s\n", g_image_sha);
  return httpd_resp_send(req, body, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t handle_install(httpd_req_t *req) {
  if (!g_backup_done || !g_image_ok)
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "backup and app are both required");
  const esp_partition_t *spiffs = NULL;
  if (!factory_layout(&spiffs))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "not the factory partition table");
  if (!image_is_c2_app(NEW_APP_ADDR, g_image_len))
    return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "stored app failed recheck");
  screen_set("INSTALLING", "DO NOT UNPLUG", "BOOT CHOICE", "");
  httpd_resp_set_type(req, "text/plain");
  httpd_resp_send(req, "installing, watch the screen\n", HTTPD_RESP_USE_STRLEN);
  vTaskDelay(pdMS_TO_TICKS(400));
  if (!select_slot(1)) {
    screen_set("NOT INSTALLED", "BOOT CHOICE", "FAILED", "FACTORY STILL THERE");
    return ESP_OK;
  }
  screen_set("INSTALLING", "DO NOT UNPLUG", "PARTITION TABLE", "");
  static uint8_t old_table[RELAY_TABLE_BYTES];
  static uint8_t new_table[RELAY_TABLE_BYTES];
  if (esp_flash_read(NULL, old_table, TABLE_ADDR, RELAY_TABLE_BYTES) != ESP_OK) {
    screen_set("NOT INSTALLED", "TABLE READ", "FAILED", "");
    return ESP_OK;
  }
  const char *why = relay_build_table(old_table, new_table, rom_md5);
  if (why) {
    screen_set("NOT INSTALLED", why, "FACTORY STILL THERE", "");
    return ESP_OK;
  }
  // The only step that bricks on power loss: erasing the 4 KB sector at 0x8000.
  if (esp_flash_erase_region(NULL, TABLE_ADDR, 0x1000) != ESP_OK ||
      esp_flash_write(NULL, new_table, TABLE_ADDR, RELAY_TABLE_BYTES) != ESP_OK) {
    screen_set("TABLE WRITE", "FAILED", "DO NOT RESET", "SEE FIRMWARE.MD");
    return ESP_OK;
  }
  if (esp_flash_read(NULL, old_table, TABLE_ADDR, RELAY_TABLE_BYTES) != ESP_OK ||
      memcmp(old_table, new_table, RELAY_TABLE_BYTES) != 0) {
    screen_set("TABLE CHECK", "FAILED", "DO NOT RESET", "");
    return ESP_OK;
  }
  screen_set("DONE", "REBOOTING", "", "");
  vTaskDelay(pdMS_TO_TICKS(800));
  esp_restart();
  return ESP_OK;
}

static esp_err_t handle_redirect(httpd_req_t *req) {
  httpd_resp_set_status(req, "302 Found");
  httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
  return httpd_resp_send(req, "", 0);
}

static void start_httpd(void) {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 10;
  config.stack_size = 8192;
  config.recv_wait_timeout = 120;
  config.send_wait_timeout = 120;
  config.lru_purge_enable = true;
  httpd_handle_t server = NULL;
  if (httpd_start(&server, &config) != ESP_OK) return;
  const httpd_uri_t routes[] = {
      {"/", HTTP_GET, handle_index, NULL},
      {"/status", HTTP_GET, handle_status, NULL},
      {"/backup", HTTP_GET, handle_backup, NULL},
      {"/upload", HTTP_POST, handle_upload, NULL},
      {"/install", HTTP_POST, handle_install, NULL},
      {"/generate_204", HTTP_GET, handle_redirect, NULL},
      {"/hotspot-detect.html", HTTP_GET, handle_redirect, NULL},
      {"/connecttest.txt", HTTP_GET, handle_redirect, NULL},
      {"/ncsi.txt", HTTP_GET, handle_redirect, NULL},
  };
  for (size_t i = 0; i < sizeof routes / sizeof routes[0]; ++i) httpd_register_uri_handler(server, &routes[i]);
}

static void dns_task(void *arg) {
  (void)arg;
  int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
  struct sockaddr_in addr = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
  if (sock < 0 || bind(sock, (struct sockaddr *)&addr, sizeof addr) != 0) {
    vTaskDelete(NULL);
    return;
  }
  uint8_t buf[512];
  while (1) {
    struct sockaddr_in from;
    socklen_t flen = sizeof from;
    int n = recvfrom(sock, buf, sizeof buf, 0, (struct sockaddr *)&from, &flen);
    if (n < 12 || n > 400) continue;
    int end = 12;
    while (end < n && buf[end] != 0) end += buf[end] + 1;
    end += 5;
    if (end > n || end + 16 > (int)sizeof buf) continue;
    buf[2] = 0x84;
    buf[3] = 0x00;
    buf[6] = 0;
    buf[7] = 1;
    buf[end++] = 0xC0;
    buf[end++] = 0x0C;
    buf[end++] = 0x00;
    buf[end++] = 0x01;
    buf[end++] = 0x00;
    buf[end++] = 0x01;
    buf[end++] = 0x00;
    buf[end++] = 0x00;
    buf[end++] = 0x00;
    buf[end++] = 60;
    buf[end++] = 0x00;
    buf[end++] = 4;
    buf[end++] = 192;
    buf[end++] = 168;
    buf[end++] = 4;
    buf[end++] = 1;
    sendto(sock, buf, end, 0, (struct sockaddr *)&from, flen);
  }
}

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data) {
  (void)arg;
  (void)data;
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    g_have_ip = 0;
    if (!g_ap_mode) esp_wifi_connect();
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    g_have_ip = 1;
  }
}

static int join_saved(char *ssid, size_t ssid_size) {
  wifi_config_t config = {0};
  if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK || config.sta.ssid[0] == 0) return 0;
  snprintf(ssid, ssid_size, "%s", (const char *)config.sta.ssid);
  screen_set("JOINING WI-FI", ssid, "", "");
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_start();
  esp_wifi_connect();
  for (int i = 0; i < 200 && !g_have_ip; ++i) vTaskDelay(pdMS_TO_TICKS(100));
  return g_have_ip;
}

static void start_ap(void) {
  g_ap_mode = 1;
  esp_wifi_stop();
  esp_wifi_set_mode(WIFI_MODE_AP);
  wifi_config_t ap = {0};
  memcpy(ap.ap.ssid, "SmallTV-Setup", 13);
  ap.ap.ssid_len = 13;
  ap.ap.authmode = WIFI_AUTH_OPEN;
  ap.ap.channel = 1;
  ap.ap.max_connection = 4;
  esp_wifi_set_config(WIFI_IF_AP, &ap);
  esp_wifi_start();
  xTaskCreate(dns_task, "dns", 3072, NULL, 4, NULL);
  screen_set("SMALLTV-SETUP", "192.168.4.1", "OPEN THAT PAGE", "DOWNLOAD BACKUP");
}

void app_main(void) {
  g_mu = xSemaphoreCreateMutex();
  esp_err_t err = nvs_flash_init();
  if (err != ESP_OK) {
    // Do not erase. The saved Wi-Fi lives here. The setup network still works.
  }
  display_init();
  screen_set("SDC2 INSTALLER", "READING FLASH", "", "");
  sha256_flash(0, FLASH_BYTES, g_backup_sha);

  esp_netif_init();
  esp_event_loop_create_default();
  esp_netif_create_default_wifi_sta();
  esp_netif_create_default_wifi_ap();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  esp_wifi_set_storage(WIFI_STORAGE_FLASH);
  esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_wifi, NULL);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);

  char ssid[33] = {0};
  int joined = join_saved(ssid, sizeof ssid);
  if (joined) {
    esp_netif_ip_info_t ip;
    esp_netif_get_ip_info(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"), &ip);
    char text[20];
    snprintf(text, sizeof text, "%u.%u.%u.%u", (unsigned)esp_ip4_addr1_16(&ip.ip),
             (unsigned)esp_ip4_addr2_16(&ip.ip), (unsigned)esp_ip4_addr3_16(&ip.ip),
             (unsigned)esp_ip4_addr4_16(&ip.ip));
    screen_set("OPEN THIS PAGE", text, "DOWNLOAD BACKUP", "");
  } else {
    start_ap();
  }
  start_httpd();
  while (1) {
    screen_paint();
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
