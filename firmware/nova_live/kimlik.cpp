// Kimlik bilgileri NVS'ten (kimlik.h). Değerler PSRAM'de tutulur, bir kez okunur.
#include "kimlik.h"
#include <string.h>
#include <stdlib.h>
#include "nvs.h"
#include "esp_heap_caps.h"

namespace {
char *ssid = nullptr, *pass = nullptr, *key = nullptr, *panel = nullptr, *kisisel = nullptr;
bool yuklendi = false;

char *oku(nvs_handle_t h, const char *ad, bool blob) {
  size_t n = 0;
  esp_err_t e = blob ? nvs_get_blob(h, ad, nullptr, &n) : nvs_get_str(h, ad, nullptr, &n);
  char *b = (char *)heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!b) b = (char *)malloc(n + 1);
  if (!b) return nullptr;
  b[0] = 0;
  if (e == ESP_OK && n) {
    e = blob ? nvs_get_blob(h, ad, b, &n) : nvs_get_str(h, ad, b, &n);
    if (e != ESP_OK) n = 0;
    b[blob ? n : (n ? n - 1 : 0)] = 0;
  }
  return b;
}
const char *ya(const char *s) { return s ? s : ""; }
}  // namespace

void kimlikYukle() {
  if (yuklendi) return;
  yuklendi = true;
  nvs_handle_t h;
  if (nvs_open("deneme", NVS_READONLY, &h) != ESP_OK) return;
  ssid = oku(h, "ssid", false);
  pass = oku(h, "pass", false);
  key = oku(h, "key", false);
  panel = oku(h, "panel", false);
  kisisel = oku(h, "kisisel", true);
  nvs_close(h);
}

bool kimlikAnahtarYaz(const char *a) {
  size_t n = a ? strlen(a) : 0;
  if (n < 20 || n > 220 || strncmp(a, "sk-", 3)) return false;       // bağlantı başlığı 320 bayt
  for (size_t i = 0; i < n; i++)
    if (!((a[i] >= '0' && a[i] <= '9') || (a[i] >= 'A' && a[i] <= 'Z') || (a[i] >= 'a' && a[i] <= 'z') || a[i] == '-' || a[i] == '_'))
      return false;
  nvs_handle_t h;
  if (nvs_open("deneme", NVS_READWRITE, &h) != ESP_OK) return false;
  bool ok = nvs_set_str(h, "key", a) == ESP_OK && nvs_commit(h) == ESP_OK;
  nvs_close(h);
  return ok;
}

const char *kimlikSsid() { kimlikYukle(); return ya(ssid); }
const char *kimlikPass() { kimlikYukle(); return ya(pass); }
const char *kimlikKey() { kimlikYukle(); return ya(key); }
const char *kimlikPanel() { kimlikYukle(); return ya(panel); }
const char *kimlikKisisel() { kimlikYukle(); return ya(kisisel); }
