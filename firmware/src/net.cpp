#include "net.h"

#include "console.h"
#include "display.h"
#include "github_roots.h"
#include "logic/github.h"
#include "logic/night.h"
#include "logic/remote.h"
#include "logic/render.h"
#include "logic/sha256.h"
#include "night.h"
#include "version.h"

#include <Arduino.h>
#if !defined(ESP8266)
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif
#include <LittleFS.h>
#include <WiFiClientSecure.h>
#include <WiFiManager.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>

#if defined(ESP8266)
#include <ESP8266WebServer.h>
#include <Updater.h>
ESP8266WebServer g_server(80);
#else
#include <Update.h>
#include <WebServer.h>
WebServer g_server(80);
#endif

unsigned min_free_heap() {
#if defined(ESP8266)
  return ESP.getFreeHeap();
#else
  return ESP.getMinFreeHeap();
#endif
}

unsigned heap_free() { return static_cast<unsigned>(ESP.getFreeHeap()); }

unsigned heap_max_block() {
#if defined(ESP8266)
  return static_cast<unsigned>(ESP.getMaxFreeBlockSize());
#else
  return static_cast<unsigned>(ESP.getMaxAllocHeap());
#endif
}

bool g_fetch_cycle = false;

void queue_fetch_cycle() { g_fetch_cycle = true; }

bool take_fetch_cycle() {
  const bool pending = g_fetch_cycle;
  g_fetch_cycle = false;
  return pending;
}

namespace {

Settings* g_settings = nullptr;
bool g_services = false;

void note_device_secrets();

void copy_fit(char* dst, size_t cap, const char* src) {
  if (!dst || !cap) return;
  std::snprintf(dst, cap, "%s", src ? src : "");
}

void append_fmt(char* buf, size_t cap, size_t* used, const char* fmt, ...) {
  if (!buf || !used || *used >= cap) return;
  va_list ap;
  va_start(ap, fmt);
  const int n = std::vsnprintf(buf + *used, cap - *used, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if (static_cast<size_t>(n) >= cap - *used) *used = cap - 1;
  else *used += static_cast<size_t>(n);
}

void html_text(char* dst, size_t cap, const char* src) {
  size_t used = 0;
  if (!dst || cap == 0) return;
  if (!src) src = "";
  for (const char* p = src; *p && used + 1 < cap; ++p) {
    const char* rep = nullptr;
    if (*p == '&') rep = "&amp;";
    else if (*p == '"') rep = "&quot;";
    else if (*p == '<') rep = "&lt;";
    else if (*p == '>') rep = "&gt;";
    if (rep) {
      const size_t n = std::strlen(rep);
      if (used + n >= cap) break;
      std::memcpy(dst + used, rep, n);
      used += n;
    } else {
      dst[used++] = *p;
    }
  }
  dst[used] = 0;
}

void log_heap() { console_printf("heap %u maxblk %u\n", heap_free(), heap_max_block()); }

void handle_root() {
  // Heap, not BSS. These pages are idle during the TLS fetches.
  constexpr size_t kPage = 4096;
  char* page = static_cast<char*>(std::malloc(kPage));
  if (!page) {
    g_server.send(503, "text/plain", "busy\n");
    return;
  }
  char owner[80];
  char repo[80];
  char path[120];
  char start[8];
  char end[8];
  html_text(owner, sizeof owner, g_settings ? g_settings->owner : "");
  html_text(repo, sizeof repo, g_settings ? g_settings->repo : "");
  html_text(path, sizeof path, g_settings ? g_settings->path : "");
  const NightChoice shown = night_shown();
  const NightView view = night_view();
  night_format_hhmm(shown.start_sec, start, sizeof start);
  night_format_hhmm(shown.end_sec, end, sizeof end);
  const int dim_value = shown.night_brightness > 0 ? shown.night_brightness : 16;
  const bool online = WiFi.status() == WL_CONNECTED;
  size_t used = 0;
  append_fmt(page, kPage, &used,
             "<!doctype html><meta name=viewport content=\"width=device-width\">"
             "<title>Grok usage</title><body style=\"font-family:sans-serif;max-width:36em\">"
             "<h1>Grok usage</h1>"
             "<p>Wi-Fi %s, heap %u. Token %s. These pages are open on the LAN. The token is not shown.</p>"
             "<p>Repo %s/%s path %s.</p>"
             "<form method=post action=/config>"
             "<p>GitHub token (only for a private repo; leave blank for a public repo)<br><input name=token type=password autocomplete=off "
             "placeholder=\"leave blank to keep\" style=\"width:100%%\">"
             "<p>Owner<br><input name=owner value=\"%s\">"
             "<p>Repo<br><input name=repo value=\"%s\">"
             "<p>Path<br><input name=path value=\"%s\">"
             "<p><button>Save</button></form>"
             "<p><a href=/log>Log</a></p>"
             "<form method=post action=/update enctype=multipart/form-data>"
             "<p>Firmware .bin<br><input name=firmware type=file>"
             "<p><button>Update</button></form>"
             "<h2>Night</h2>",
             online ? "up" : "down", static_cast<unsigned>(ESP.getFreeHeap()),
             (g_settings && g_settings->token[0]) ? "set" : "not set", owner, repo, path, owner, repo,
             path);
  if (!view.clock_ok) {
    append_fmt(page, kPage, &used, "<p>Now: clock not set. ");
  } else {
    append_fmt(page, kPage, &used, "<p>Now %02d:%02d London. ", view.hour, view.min);
  }
  if (view.active && view.applied <= 0) append_fmt(page, kPage, &used, "Night on, brightness off. ");
  else if (view.active) append_fmt(page, kPage, &used, "Night on, dim %d. ", view.applied);
  else append_fmt(page, kPage, &used, "Night off, day brightness %d. ", view.applied);
  if (view.serial_override) append_fmt(page, kPage, &used, "Serial override. ");
  append_fmt(page, kPage, &used,
             "Source: %s. A choice saved here overrides GitHub device-settings.json, "
             "which overrides the built-in 23:00–07:00, screen off.</p>"
             "<form method=post action=/night>"
             "<p><label><input type=checkbox name=enabled%s> Enabled</label>"
             "<p>Start <input type=time name=start value=\"%s\" required> "
             "End <input type=time name=end value=\"%s\" required>"
             "<p><label><input type=radio name=screen value=off%s> Off</label> "
             "<label><input type=radio name=screen value=dim%s> Dim</label> "
             "<input name=night_brightness type=number min=1 max=255 value=%d>"
             "<p>Day brightness <input name=day_brightness type=range min=1 max=255 value=%d>"
             "<p><button>Save night</button></form>"
             "<form method=post action=/night><input type=hidden name=reset value=1>"
             "<button>Use defaults from GitHub</button></form>",
             view.local_override ? "saved on this device" : "GitHub or built-in default",
             shown.enabled ? " checked" : "", start, end, shown.night_brightness <= 0 ? " checked" : "",
             shown.night_brightness > 0 ? " checked" : "", dim_value, shown.day_brightness);
  g_server.send(200, "text/html", page);
  std::free(page);
}

void handle_config() {
  if (!g_settings) {
    g_server.send(500, "text/plain", "no settings\n");
    return;
  }
  auto take = [](const char* name, char* dst, size_t cap) {
    if (!g_server.hasArg(name)) return;
    const String value = g_server.arg(name);
    if (!value.length()) return;
    value.toCharArray(dst, cap);
  };
  take("token", g_settings->token, sizeof g_settings->token);
  take("owner", g_settings->owner, sizeof g_settings->owner);
  take("repo", g_settings->repo, sizeof g_settings->repo);
  take("path", g_settings->path, sizeof g_settings->path);
  std::memset(g_settings->ota, 0, sizeof g_settings->ota);
  note_device_secrets();
  save_settings(*g_settings);
  g_server.send(200, "text/plain", "saved, rebooting\n");
  delay(400);
  ESP.restart();
}

void handle_night() {
  if (g_server.hasArg("reset")) {
    night_clear_local();
    g_server.sendHeader("Location", "/", true);
    g_server.send(303, "text/plain", "cleared\n");
    return;
  }
  const bool enabled = g_server.hasArg("enabled");
  const String start = g_server.arg("start");
  const String end = g_server.arg("end");
  const String screen = g_server.arg("screen");
  const String night_level = g_server.arg("night_brightness");
  const String day_level = g_server.arg("day_brightness");
  NightChoice choice;
  char err[48];
  if (!night_parse_form(enabled, start.c_str(), end.c_str(), screen.c_str(), night_level.c_str(),
                        day_level.c_str(), &choice, err, sizeof err)) {
    g_server.send(400, "text/plain", err);
    return;
  }
  if (!night_save(choice)) {
    g_server.send(500, "text/plain", "save failed\n");
    return;
  }
  g_server.sendHeader("Location", "/", true);
  g_server.send(303, "text/plain", "saved\n");
}

const char* reset_reason() {
#if defined(ESP8266)
  static char reason[24];
  ESP.getResetReason().toCharArray(reason, sizeof reason);
  return reason;
#else
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return "power on";
    case ESP_RST_SW:
      return "software";
    case ESP_RST_PANIC:
      return "panic";
    case ESP_RST_INT_WDT:
      return "int wdt";
    case ESP_RST_TASK_WDT:
      return "task wdt";
    case ESP_RST_WDT:
      return "wdt";
    case ESP_RST_DEEPSLEEP:
      return "deep sleep";
    case ESP_RST_BROWNOUT:
      return "brownout";
    case ESP_RST_SDIO:
      return "sdio";
    default:
      return "unknown";
  }
#endif
}

void note_device_secrets() {
  if (!g_settings) return;
  console_note_secret(g_settings->token);
  if (WiFi.status() == WL_CONNECTED) console_note_secret(WiFi.psk().c_str());
}

void handle_log() {
  constexpr size_t kPage = 6144 + 512;
  char* page = static_cast<char*>(std::malloc(kPage));
  if (!page) {
    g_server.send(503, "text/plain", "busy\n");
    return;
  }
  const bool up = WiFi.status() == WL_CONNECTED;
  char rssi[16];
  if (up) std::snprintf(rssi, sizeof rssi, "%d", WiFi.RSSI());
  else std::snprintf(rssi, sizeof rssi, "down");
  char stack_line[32] = "";
#if !defined(ESP8266)
  std::snprintf(stack_line, sizeof stack_line, "stack min %u\n",
                static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
#endif
  int head = std::snprintf(page, kPage,
                           "fw %s %s\nuptime %lu s\nheap %u min %u maxblk %u\n%s"
                           "rssi %s\nreset %s\n\n",
                           FW_ENV, FW_VERSION, static_cast<unsigned long>(millis() / 1000),
                           heap_free(), min_free_heap(), heap_max_block(), stack_line, rssi,
                           reset_reason());
  if (head < 0) head = 0;
  if (static_cast<size_t>(head) >= kPage) head = static_cast<int>(kPage - 1);
  console_copy(page + head, kPage - static_cast<size_t>(head));
  g_server.send(200, "text/plain", page);
  std::free(page);
  if (g_server.hasArg("clear") && g_server.arg("clear") == "1") console_clear();
}

void handle_update_done() {
  const bool ok = !Update.hasError();
  g_server.send(ok ? 200 : 500, "text/plain", ok ? "ok\n" : "fail\n");
  if (ok) {
    delay(400);
    ESP.restart();
  }
}

void handle_update_body() {
  HTTPUpload& upload = g_server.upload();
  if (upload.status == UPLOAD_FILE_START) {
    console_printf("update start %s\n", upload.filename.c_str());
#if defined(ESP8266)
    const size_t space = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
#else
    const size_t space = UPDATE_SIZE_UNKNOWN;
#endif
    if (!Update.begin(space)) Update.printError(console_print());
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) Update.printError(console_print());
  } else if (upload.status == UPLOAD_FILE_END) {
    if (Update.end(true)) console_printf("update wrote %u\n", upload.totalSize);
    else Update.printError(console_print());
  }
}

int read_byte(WiFiClient& client, uint32_t deadline) {
  while (!client.available()) {
    if (static_cast<int32_t>(millis() - deadline) >= 0) return -1;
    if (!client.connected()) return -1;
    delay(5);
  }
  return client.read();
}

bool read_headers(WiFiClient& client, int* status, bool* chunked, int* length, char* location,
                  size_t location_cap) {
  *status = 0;
  *chunked = false;
  *length = -1;
  if (location && location_cap) location[0] = 0;
  // Heap, freed before this returns. Not live across the next handshake.
  char* line = static_cast<char*>(std::malloc(384));
  if (!line) return false;
  size_t n = 0;
  bool first = true;
  const uint32_t deadline = millis() + 20000;
  while (true) {
    const int b = read_byte(client, deadline);
    if (b < 0) {
      std::free(line);
      return false;
    }
    if (b == '\n') {
      line[n] = 0;
      if (n && line[n - 1] == '\r') line[--n] = 0;
      if (n == 0) {
        const bool got = *status != 0;
        std::free(line);
        return got;
      }
      if (first) {
        std::sscanf(line, "HTTP/%*s %d", status);
        first = false;
      } else if (strncasecmp(line, "Content-Length:", 15) == 0) {
        *length = std::atoi(line + 15);
      } else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0) {
        if (std::strstr(line, "chunked")) *chunked = true;
      } else if (location && strncasecmp(line, "Location:", 9) == 0) {
        const char* value = line + 9;
        while (*value == ' ') ++value;
        std::snprintf(location, location_cap, "%s", value);
      }
      n = 0;
      continue;
    }
    if (n + 1 < 384) line[n++] = static_cast<char>(b);
  }
}

bool read_exact(WiFiClient& client, char* dst, size_t n, uint32_t deadline) {
  size_t got = 0;
  while (got < n) {
    const int b = read_byte(client, deadline);
    if (b < 0) return false;
    dst[got++] = static_cast<char>(b);
  }
  return true;
}

bool host_allowed(const char* host) {
  static const char* names[] = {"api.github.com",
                                "github.com",
                                "release-assets.githubusercontent.com",
                                "objects.githubusercontent.com",
                                "github-releases.githubusercontent.com",
                                nullptr};
  for (int i = 0; names[i]; ++i) {
    if (std::strcmp(host, names[i]) == 0) return true;
  }
  return false;
}

bool split_https(const char* url, char* host, size_t host_n, char* path, size_t path_n) {
  if (!url || std::strncmp(url, "https://", 8) != 0) return false;
  const char* start = url + 8;
  const char* slash = std::strchr(start, '/');
  if (!slash) return false;
  size_t n = static_cast<size_t>(slash - start);
  const char* colon = static_cast<const char*>(std::memchr(start, ':', n));
  if (colon) n = static_cast<size_t>(colon - start);
  if (n == 0 || n + 1 > host_n || std::strlen(slash) + 1 > path_n) return false;
  std::memcpy(host, start, n);
  host[n] = 0;
  if (!host_allowed(host)) {
    console_printf("refused host\n");
    return false;
  }
  std::snprintf(path, path_n, "%s", slash);
  return true;
}

using BodyFn = bool (*)(const uint8_t* data, size_t n, void* ctx);

bool read_stream(WiFiClient& client, bool chunked, int length, char* store, size_t cap, BodyFn fn,
                 void* ctx) {
  const uint32_t deadline = millis() + 90000;
  if (store && cap) store[0] = 0;
  size_t used = 0;
  auto take = [&](const uint8_t* data, size_t n) -> bool {
    if (fn && !fn(data, n, ctx)) return false;
    if (store) {
      if (used + n >= cap) return false;
      std::memcpy(store + used, data, n);
      used += n;
      store[used] = 0;
    }
    return true;
  };
  struct Hold {
    uint8_t* p;
    ~Hold() { std::free(p); }
  } hold{static_cast<uint8_t*>(std::malloc(256))};
  if (!hold.p) return false;
  uint8_t* buf = hold.p;
  constexpr int kChunk = 256;
  if (!chunked) {
    if (length < 0) {
      while (true) {
        const int b = read_byte(client, deadline);
        if (b < 0) break;
        buf[0] = static_cast<uint8_t>(b);
        if (!take(buf, 1)) return false;
      }
      return store ? used > 0 : true;
    }
    int left = length;
    while (left > 0) {
      const int n = left > kChunk ? kChunk : left;
      if (!read_exact(client, reinterpret_cast<char*>(buf), static_cast<size_t>(n), deadline)) return false;
      if (!take(buf, static_cast<size_t>(n))) return false;
      left -= n;
    }
    return true;
  }
  while (true) {
    char hex[16];
    size_t hn = 0;
    while (hn + 1 < sizeof hex) {
      const int b = read_byte(client, deadline);
      if (b < 0) return false;
      if (b == '\n') break;
      if (b != '\r') hex[hn++] = static_cast<char>(b);
    }
    hex[hn] = 0;
    const long chunk = std::strtol(hex, nullptr, 16);
    if (chunk < 0) return false;
    if (chunk == 0) return store ? used > 0 : true;
    long left = chunk;
    while (left > 0) {
      const int n = left > static_cast<long>(kChunk) ? kChunk : static_cast<int>(left);
      if (!read_exact(client, reinterpret_cast<char*>(buf), static_cast<size_t>(n), deadline)) return false;
      if (!take(buf, static_cast<size_t>(n))) return false;
      left -= n;
    }
    read_byte(client, deadline);
    read_byte(client, deadline);
  }
}

#if defined(ESP8266)
BearSSL::WiFiClientSecure& github_tls() {
  static BearSSL::WiFiClientSecure client;
  static bool ready = false;
  if (!ready) {
    static BearSSL::X509List anchors(kGithubRootsEccPem);
    client.setTrustAnchors(&anchors);
    client.setBufferSizes(4096, 512);
    static const uint16_t kCiphers[] = {
        BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
        BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
    };
    client.setCiphers(kCiphers, static_cast<int>(sizeof kCiphers / sizeof kCiphers[0]));
    ready = true;
  }
  client.setX509Time(time(nullptr));
  return client;
}
#else
WiFiClientSecure& github_tls() {
  static WiFiClientSecure client;
  static bool ready = false;
  if (!ready) {
    // ECDSA anchors only. api.github.com presents that chain. Parsing the two
    // RSA roots as well kept several extra kilobytes live through the handshake.
    client.setCACert(kGithubRootsEccPem);
    client.setTimeout(15000);
    client.setHandshakeTimeout(15);
    ready = true;
  }
  return client;
}
#endif

// body_out is set only for HTTP 200, and only after the handshake. Non-200
// closes the socket without reading a body. The request buffer is allocated
// after connect and freed before the body is read.
bool api_get(const Settings& settings, const char* path, const char* accept, char** body_out, size_t body_cap,
             int* status, BodyFn fn, void* ctx) {
  if (body_out) *body_out = nullptr;
  if (status) *status = 0;
  char* hop_host = nullptr;
  char* hop_path = nullptr;
  const char* host = "api.github.com";
  const char* url_path = path;
  bool result = false;
  for (int hop = 0; hop < 4; ++hop) {
    auto& client = github_tls();
    client.stop();
    log_heap();
    if (!client.connect(host, 443)) {
      client.stop();
      break;
    }
    constexpr size_t kRequest = 1280;
    char* request = static_cast<char*>(std::malloc(kRequest));
    if (!request) {
      client.stop();
      break;
    }
    if (std::strcmp(host, "api.github.com") == 0) {
      // No token: a public repo is read without an Authorization header.
      char auth[200];
      if (!github_auth_header(settings.token, auth, sizeof auth)) {
        std::free(request);
        client.stop();
        break;
      }
      std::snprintf(request, kRequest,
                    "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: grok-usage-smalltv\r\n"
                    "Accept: %s\r\n%sConnection: close\r\n\r\n",
                    url_path, host, accept, auth);
      std::memset(auth, 0, sizeof auth);
    } else {
      std::snprintf(request, 1024,
                    "GET %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: grok-usage-smalltv\r\n"
                    "Accept: %s\r\nConnection: close\r\n\r\n",
                    url_path, host, accept);
    }
    client.print(request);
    std::memset(request, 0, kRequest);
    std::free(request);
    char* location = static_cast<char*>(std::malloc(512));
    if (!location) {
      client.stop();
      break;
    }
    bool chunked = false;
    int length = -1;
    const bool headers = read_headers(client, status, &chunked, &length, location, 512);
    if (!headers) {
      std::free(location);
      client.stop();
      break;
    }
    const int code = status ? *status : 0;
    const bool redirect = code == 301 || code == 302 || code == 303 || code == 307;
    if (redirect) {
      char* next_host = static_cast<char*>(std::malloc(80));
      char* next_path = static_cast<char*>(std::malloc(512));
      const bool split = next_host && next_path && split_https(location, next_host, 80, next_path, 512);
      std::free(location);
      client.stop();
      std::free(hop_host);
      std::free(hop_path);
      hop_host = next_host;
      hop_path = next_path;
      if (!split) break;
      host = hop_host;
      url_path = hop_path;
      continue;
    }
    std::free(location);
    if (code != 200) {
      client.stop();
      result = code != 0;
      break;
    }
    if (fn) {
      result = read_stream(client, chunked, length, nullptr, 0, fn, ctx);
      client.stop();
      break;
    }
    size_t cap = body_cap > 0 ? body_cap : 1;
    if (length >= 0 && static_cast<size_t>(length) + 1 < cap) cap = static_cast<size_t>(length) + 1;
    char* body = static_cast<char*>(std::malloc(cap));
    if (!body) {
      client.stop();
      break;
    }
    body[0] = 0;
    const bool got = read_stream(client, chunked, length, body, cap, nullptr, nullptr);
    client.stop();
    if (!got || !body[0]) {
      std::free(body);
      break;
    }
    if (body_out) *body_out = body;
    else std::free(body);
    result = true;
    break;
  }
  github_tls().stop();
  std::free(hop_host);
  std::free(hop_path);
  return result;
}

void apply_portal_fields(Settings* settings, WiFiManagerParameter& token, WiFiManagerParameter& owner,
                         WiFiManagerParameter& repo, WiFiManagerParameter& path) {
  if (token.getValue() && token.getValue()[0]) copy_fit(settings->token, sizeof settings->token, token.getValue());
  std::memset(settings->ota, 0, sizeof settings->ota);
  if (owner.getValue() && owner.getValue()[0]) copy_fit(settings->owner, sizeof settings->owner, owner.getValue());
  if (repo.getValue() && repo.getValue()[0]) copy_fit(settings->repo, sizeof settings->repo, repo.getValue());
  if (path.getValue() && path.getValue()[0]) copy_fit(settings->path, sizeof settings->path, path.getValue());
  save_settings(*settings);
  console_note_secret(settings->token);
  console_printf("settings saved, token %s\n", settings->token[0] ? "set" : "none (public repo)");
}

}  // namespace

void wifi_prepare() {
#if defined(ESP8266)
  WiFi.hostname("grok-usage");
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
#else
  WiFi.setHostname("grok-usage");
  WiFi.setSleep(false);
#endif
  WiFi.mode(WIFI_STA);
  WiFi.persistent(true);
}

bool wifi_connected() { return WiFi.status() == WL_CONNECTED; }

// Not 192.168.4.1. That address is a common home gateway, and an AP left on
// the same subnet steals DNS for the station.
const IPAddress kSetupApIp(192, 168, 71, 1);
const IPAddress kSetupApMask(255, 255, 255, 0);

void raise_setup_ap() {
  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAPConfig(kSetupApIp, kSetupApIp, kSetupApMask)) {
    console_println("setup ap config failed");
  }
  WiFi.softAP("GrokUsage-Setup");
  console_printf("setup ap %s\n", WiFi.softAPIP().toString().c_str());
}

// softAPdisconnect(true) drops the AP interface. mode(WIFI_STA) is what
// remains in normal operation. WiFiManager's successful autoConnect returns
// without this, and its portal shutdown only calls softAPdisconnect(false).
void station_only() {
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    const uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && static_cast<int32_t>(millis() - start) < 8000) delay(50);
  }
  console_printf("wifi mode %s\n", WiFi.getMode() == WIFI_STA ? "STA" : "OTHER");
  if (WiFi.status() == WL_CONNECTED) console_note_secret(WiFi.psk().c_str());
}

void wifi_hold_setup_ap() {
  wifi_prepare();
  raise_setup_ap();
}

void run_setup_portal(Settings* settings, bool reopen) {
  if (!settings) return;
  render_notice(display(), "SETUP", "JOIN WIFI", "GrokUsage-Setup", "OPEN 192.168.71.1");
  bool joined = false;
  {
    WiFiManager wm;
    // Debug output prints the station password. The log page must not see it.
    wm.setDebugOutput(false);
    // Blocking. A non-blocking portal keeps running after return and would
    // bring the AP back on the next process() call. Nothing calls process().
    wm.setConfigPortalBlocking(true);
    wm.setConnectTimeout(30);
    wm.setBreakAfterConfig(true);
    wm.setCaptivePortalEnable(true);
    wm.setAPStaticIPConfig(kSetupApIp, kSetupApIp, kSetupApMask);
    // No connectivity check against the public internet. Wi-Fi only.
    char owner[49];
    char repo[49];
    char path[65];
    copy_fit(owner, sizeof owner, settings->owner);
    copy_fit(repo, sizeof repo, settings->repo);
    copy_fit(path, sizeof path, settings->path);
    WiFiManagerParameter p_token("token", "GitHub token (private repo only, blank if public)", "", 180,
                                 " type='password' autocomplete='off'");
    WiFiManagerParameter p_owner("owner", "GitHub owner (account or organisation)", owner, 48);
    WiFiManagerParameter p_repo("repo", "GitHub repo (holds usage.json)", repo, 48);
    WiFiManagerParameter p_path("path", "JSON path", path, 64);
    wm.addParameter(&p_token);
    wm.addParameter(&p_owner);
    wm.addParameter(&p_repo);
    wm.addParameter(&p_path);
    if (reopen) {
      // autoConnect returns immediately when the station is already up, so
      // serial p would never open the page. startConfigPortal brings the AP
      // back, and the timeout closes it.
      wm.setConfigPortalTimeout(180);
      joined = wm.startConfigPortal("GrokUsage-Setup");
    } else {
      const bool known = WiFi.SSID().length() > 0;
      wm.setConfigPortalTimeout(known ? 180 : 0);
      joined = wm.autoConnect("GrokUsage-Setup");
    }
    apply_portal_fields(settings, p_token, p_owner, p_repo, p_path);
    console_printf("portal done, wifi %s\n", joined ? "up" : "down");
  }
  // The portal object is gone. Drop the scan list it allocated.
  WiFi.scanDelete();
  if (wifi_connected()) station_only();
  else raise_setup_ap();
}

bool sync_clock() {
  configTime(0, 0, "0.pool.ntp.org", "1.pool.ntp.org");
  for (int i = 0; i < 40; ++i) {
    if (time(nullptr) > 1700000000) return true;
    delay(500);
  }
  return time(nullptr) > 1700000000;
}

void services_start(Settings* settings) {
  g_settings = settings;
  if (g_services) return;
  g_server.on("/", HTTP_GET, handle_root);
  g_server.on("/config", HTTP_POST, handle_config);
  g_server.on("/night", HTTP_POST, handle_night);
  g_server.on("/update", HTTP_POST, handle_update_done, handle_update_body);
  g_server.on("/log", HTTP_GET, handle_log);
  g_server.on("/fetch", HTTP_GET, []() {
    queue_fetch_cycle();
    g_server.send(200, "text/plain", "fetch queued\n");
  });
  note_device_secrets();
  g_server.begin();
  g_services = true;
}

void services_stop() {
  if (!g_services) return;
  g_server.stop();
  g_services = false;
}

void services_handle() {
  if (!g_services) return;
  g_server.handleClient();
}

FetchResult fetch_repo_file(const Settings& settings, const char* repo_path, char** body) {
  FetchResult result;
  if (body) *body = nullptr;
  if (!body || !repo_path || !repo_path[0]) {
    copy_fit(result.error, sizeof result.error, "parse");
    return result;
  }
  if (!github_repo_configured(settings.owner, settings.repo)) {
    copy_fit(result.error, sizeof result.error, "config");
    return result;
  }
  char path[192];
  std::snprintf(path, sizeof path, "/repos/%s/%s/contents/%s?ref=main", settings.owner, settings.repo,
                repo_path);
  int status = 0;
  console_printf("github fetch %s, heap %u maxblk %u\n", repo_path, heap_free(), heap_max_block());
  // 768 is enough for usage.json (~220) and device-settings.json (~430).
  if (!api_get(settings, path, "application/vnd.github.raw", body, 768, &status, nullptr, nullptr)) {
    std::free(*body);
    *body = nullptr;
    copy_fit(result.error, sizeof result.error, status == 0 ? "offline" : "http");
    result.http_status = status;
    return result;
  }
  result.http_status = status;
  if (status == 401 || status == 403) {
    std::free(*body);
    *body = nullptr;
    copy_fit(result.error, sizeof result.error, "auth");
    return result;
  }
  if (status != 200 || !*body || !(*body)[0]) {
    std::free(*body);
    *body = nullptr;
    copy_fit(result.error, sizeof result.error, "http");
    return result;
  }
  result.ok = true;
  return result;
}

FetchResult fetch_usage(const Settings& settings, Usage* usage, char** body) {
  FetchResult result = fetch_repo_file(settings, settings.path, body);
  if (!result.ok || !usage || !body || !*body) return result;
  Usage parsed;
  double used = 0;
  if (!parse_usage(*body, &parsed) || !shown_used_percent(parsed, &used)) {
    result.ok = false;
    copy_fit(result.error, sizeof result.error, "parse");
    return result;
  }
  *usage = parsed;
  return result;
}

struct FlashCtx {
  Sha256 sha;
  size_t got = 0;
  bool ok = true;
};

bool on_flash(const uint8_t* data, size_t n, void* ctx) {
  FlashCtx* state = static_cast<FlashCtx*>(ctx);
  state->sha.update(data, n);
  if (Update.write(const_cast<uint8_t*>(data), n) != n) {
    state->ok = false;
    return false;
  }
  state->got += n;
  return true;
}

bool self_update(const Settings& settings) {
  if (!github_repo_configured(settings.owner, settings.repo) || std::strcmp(FW_ENV, "unknown") == 0) return false;
  char path[192];
  std::snprintf(path, sizeof path, "/repos/%s/%s/releases/tags/firmware", settings.owner, settings.repo);
  int status = 0;
  // Allocated only when the status is 200. A 404 does not hold a body across
  // the handshake. 6 KB covers a release with a few assets.
  char* release = nullptr;
  const bool got =
      api_get(settings, path, "application/vnd.github+json", &release, 6144, &status, nullptr, nullptr);
  if (!got || status != 200 || !release) {
    std::free(release);
    console_printf("firmware release http %d, heap %u maxblk %u\n", status, heap_free(),
                  heap_max_block());
    return false;
  }
  long manifest_id = 0;
  long bin_id = 0;
  char bin_name[40];
  std::snprintf(bin_name, sizeof bin_name, "firmware-%s.bin", FW_ENV);
  const bool have_manifest = find_release_asset(release, "manifest.json", &manifest_id);
  const bool have_bin = find_release_asset(release, bin_name, &bin_id);
  std::free(release);
  if (!have_manifest || !have_bin) {
    console_println("firmware release has no image for this board");
    return false;
  }
  std::snprintf(path, sizeof path, "/repos/%s/%s/releases/assets/%ld", settings.owner, settings.repo,
                manifest_id);
  char* manifest = nullptr;
  if (!api_get(settings, path, "application/octet-stream", &manifest, 512, &status, nullptr, nullptr) ||
      status != 200 || !manifest) {
    std::free(manifest);
    console_printf("manifest http %d\n", status);
    return false;
  }
  UpdateOffer offer;
  const bool manifest_ok = parse_update_manifest(manifest, FW_ENV, &offer);
  std::free(manifest);
  if (!manifest_ok) {
    console_println("manifest rejected");
    return false;
  }
  const int cmp = compare_versions(offer.version, FW_VERSION);
  if (cmp == -2) {
    console_println("bad release version");
    return false;
  }
  if (cmp <= 0) {
    console_printf("firmware %s is current (%s)\n", FW_VERSION, offer.version);
    return false;
  }
#if defined(ESP8266)
  const size_t room = (ESP.getFreeSketchSpace() - 0x1000) & 0xFFFFF000;
#else
  const size_t room = 0x1E0000 - 0x1000;
#endif
  if (static_cast<size_t>(offer.size) > room) {
    console_printf("image %d does not fit ota slot %u, keeping %s\n", offer.size,
                  static_cast<unsigned>(room), FW_VERSION);
    return false;
  }
  console_printf("updating %s -> %s (%d bytes)\n", FW_VERSION, offer.version, offer.size);
  render_notice(display(), "UPDATE", offer.version, FW_ENV, "");
  services_stop();
  if (!Update.begin(static_cast<size_t>(offer.size))) {
    console_println("ota begin failed");
    services_start(g_settings);
    return false;
  }
  FlashCtx ctx;
  std::snprintf(path, sizeof path, "/repos/%s/%s/releases/assets/%ld", settings.owner, settings.repo, bin_id);
  const bool downloaded =
      api_get(settings, path, "application/octet-stream", nullptr, 0, &status, on_flash, &ctx);
  uint8_t dig[32];
  ctx.sha.final(dig);
  char hex[65];
  sha256_hex(dig, hex);
  const bool hash_ok = downloaded && status == 200 && ctx.ok && ctx.got == static_cast<size_t>(offer.size) &&
                       std::strcmp(hex, offer.sha256) == 0;
  if (!hash_ok) {
    Update.end(false);
    console_printf("update aborted http %d bytes %u\n", status, static_cast<unsigned>(ctx.got));
    services_start(g_settings);
    return false;
  }
  if (!Update.end(true)) {
    console_println("ota end failed");
    services_start(g_settings);
    return false;
  }
  console_println("update ok, rebooting");
  delay(200);
  ESP.restart();
  return true;
}

void copy_ip(char* out, size_t cap) {
  if (!out || !cap) return;
  if (WiFi.status() != WL_CONNECTED) {
    out[0] = 0;
    return;
  }
  WiFi.localIP().toString().toCharArray(out, cap);
}
