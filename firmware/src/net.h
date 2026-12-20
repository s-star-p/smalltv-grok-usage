#pragma once

#include "logic/usage.h"
#include "settings.h"

// Wi-Fi portal, NTP, the GitHub fetch, the local status page and OTA.
// Outbound traffic is only api.github.com:443 and the NTP pools.

struct FetchResult {
  bool ok = false;
  int http_status = 0;
  char error[16] = {0};  // offline, auth, http, parse
};

void wifi_prepare();
// Bring up GrokUsage-Setup at 192.168.71.1 immediately and leave it up. Call
// this before the panel init so a display hang cannot hide the cube.
void wifi_hold_setup_ap();
bool wifi_connected();
// Blocks while the setup portal is up. Saves settings when the form is submitted.
// reopen forces the portal even when the station is already connected (serial p).
// After it returns, a connected station is WIFI_STA with the AP gone.
void run_setup_portal(Settings* settings, bool reopen = false);
bool sync_clock();
void services_start(Settings* settings);
void services_stop();
void services_handle();
// On success, *body is a malloc'd NUL-terminated response. The caller frees it.
// On any other result *body is nullptr. Nothing is allocated until HTTP 200.
FetchResult fetch_repo_file(const Settings& settings, const char* repo_path, char** body);
FetchResult fetch_usage(const Settings& settings, Usage* usage, char** body);
// Serial `f` and GET /fetch set this. loop() runs one usage fetch and one
// release check, then clears it. The web handler does not run the TLS itself.
void queue_fetch_cycle();
bool take_fetch_cycle();
unsigned heap_free();
unsigned min_free_heap();
unsigned heap_max_block();
// Downloads a newer GitHub release, checks sha256, then reboots. False means "stay on this image".
bool self_update(const Settings& settings);
void copy_ip(char* out, size_t cap);
