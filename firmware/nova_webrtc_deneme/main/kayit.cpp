#include "kayit.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace {
const size_t HALKA = 48 * 1024;
char *halka = nullptr;
uint32_t bas = 0;                 // toplam yazılan bayt
SemaphoreHandle_t kilit = nullptr;
vprintf_like_t eskiVprintf = nullptr;

void halkayaYaz(const char *s, size_t n) {
  if (!halka || !kilit || !n) return;
  if (xSemaphoreTake(kilit, 0) != pdTRUE) return;      // başka görev yazıyorsa bu satır yalnızca Serial'e gider
  for (size_t i = 0; i < n; i++) halka[(bas + i) % HALKA] = s[i];
  bas += (uint32_t)n;
  xSemaphoreGive(kilit);
}

int logYakala(const char *fmt, va_list ap) {
  char b[256];
  va_list k;
  va_copy(k, ap);
  int n = vsnprintf(b, sizeof(b), fmt, k);
  va_end(k);
  if (n > 0) halkayaYaz(b, (size_t)n < sizeof(b) ? (size_t)n : sizeof(b) - 1);
  return eskiVprintf ? eskiVprintf(fmt, ap) : vprintf(fmt, ap);
}
}  // namespace

void kayitBasla() {
  if (halka) return;
  halka = (char *)heap_caps_malloc(HALKA, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  kilit = xSemaphoreCreateMutex();
  eskiVprintf = esp_log_set_vprintf(logYakala);
}

void kayitYaz(const char *fmt, ...) {
  char b[768];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(b, sizeof(b) - 1, fmt, ap);
  va_end(ap);
  if (n < 0) return;
  if ((size_t)n > sizeof(b) - 2) n = (int)sizeof(b) - 2;
  b[n++] = '\n';
  b[n] = 0;
  fputs(b, stdout);
  halkayaYaz(b, (size_t)n);
}

size_t kayitOku(uint32_t from, char *out, size_t cap, uint32_t *sonraki) {
  size_t n = 0;
  uint32_t next = from;
  if (halka && kilit && xSemaphoreTake(kilit, pdMS_TO_TICKS(100)) == pdTRUE) {
    uint32_t h = bas, eski = h > HALKA ? h - (uint32_t)HALKA : 0;
    if (from > h || from < eski) from = eski;
    n = h - from;
    if (n > cap) n = cap;
    for (size_t i = 0; i < n; i++) out[i] = halka[(from + i) % HALKA];
    next = from + (uint32_t)n;
    xSemaphoreGive(kilit);
  }
  if (sonraki) *sonraki = next;
  return n;
}

void kayitSakla(bool zorla) {
  static uint32_t sonBas = 0;
  if (!halka || !kilit) return;
  if (!zorla && bas == sonBas) return;
  const size_t N = 3000;
  static char *b = nullptr;
  if (!b) b = (char *)heap_caps_malloc(N, MALLOC_CAP_SPIRAM);
  if (!b) return;
  size_t n = 0;
  if (xSemaphoreTake(kilit, pdMS_TO_TICKS(100)) != pdTRUE) return;
  uint32_t h = bas, from = h > N ? h - (uint32_t)N : 0;
  if (h > HALKA && from < h - (uint32_t)HALKA) from = h - (uint32_t)HALKA;
  n = h - from;
  for (size_t i = 0; i < n; i++) b[i] = halka[(from + i) % HALKA];
  xSemaphoreGive(kilit);
  size_t bas0 = 0;                                 // yarım satırla başlamasın
  if (from > 0) while (bas0 < n && b[bas0] != '\n') bas0++;
  if (bas0 < n && from > 0) bas0++;
  nvs_handle_t nh;
  if (nvs_open("deneme", NVS_READWRITE, &nh) != ESP_OK) return;
  if (nvs_set_blob(nh, "kayit", b + bas0, n - bas0) == ESP_OK) nvs_commit(nh);
  nvs_close(nh);
  sonBas = h;
}

void bellekSatir(const char *asama) {
  kayitYaz("[bellek] %s: iç RAM boş %u KB (açılıştan beri en düşük %u KB), en büyük blok %u KB | PSRAM boş %u KB", asama,
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
}
