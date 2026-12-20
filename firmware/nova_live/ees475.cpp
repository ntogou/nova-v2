// EES475 test kipi (2.9.34): cümle deposu ve ölçüm kaydı (ffat bölümü). Yerleşim ees475.h'de.
#include "ees475.h"
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <new>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_heap_caps.h"
#include "esp_memory_utils.h"

namespace ees475 {

Kosucu kosucu;

namespace {

const uint32_t KORUNAN = 0x10000;                 // hafiza.cpp'nin alanı: buraya yazılmaz
const uint32_t DIZIN = 0x10000;
const uint32_t YUVA0 = 0x11000;
const uint32_t YUVA = 0x2E000;                    // 184 KB (46 kesim)
const uint32_t KAYIT = YUVA0 + (uint32_t)CUMLE_MAX * YUVA;   // 0x3A9000
const uint32_t SIHIR = 0x31534545u;               // "EES1"

struct Giris {
  uint32_t sihir, ornek, crc;
  char konusan[8];
  char ad[20];
};
static_assert(sizeof(Giris) * CUMLE_MAX <= 4096, "dizin bir kesime sığmalı");
static_assert(DIZIN >= KORUNAN, "hafızanın 64 KB'ına dokunulmaz");

const esp_partition_t *bol = nullptr;
Giris *dizin = nullptr;                           // CUMLE_MAX giriş, PSRAM (iç RAM'e dokunmasın)
const size_t DIZIN_BOY = sizeof(Giris) * CUMLE_MAX;
SemaphoreHandle_t kilit = nullptr;
uint32_t kayitSon = 0, kayitSatirN = 0, kayitKapB = 0;

// Yükleme (ana döngü; koşucu çalışırken yapılmaz)
struct Yukleme {
  bool acik = false;
  int i = -1;
  char konusan[8] = "";
  char ad[20] = "";
  uint8_t bas[512];
  size_t basN = 0;
  bool basBitti = false;
  uint32_t veriKalan = 0, yazilan = 0;
  uint8_t tampon[4096];
  size_t tamponN = 0;
  uint32_t crc = 0;
};
Yukleme *yp = nullptr;                            // PSRAM; ilk yüklemede ayrılır
#define Y (*yp)
uint8_t *gecici = nullptr;                        // 2 KB okuma tamponu, PSRAM
int16_t *onbellek = nullptr;                      // çalınan cümlenin tamamı (YUVA bayt, PSRAM); flaş cümle sürerken okunmaz
int onbellekI = -1;
// Flaştan PSRAM'e okuma: esp_flash_read PSRAM hedefi için her çağrıda iç RAM'den geçici tampon ayırır (okuma sırasında
// önbellek kapalı, PSRAM'e erişilemez). Bunun yerine 256 baytlık sabit bir iç tampondan parça parça kopyalanır.
uint8_t ic[256];
SemaphoreHandle_t okuKilit = nullptr;
bool oku(uint32_t ofs, void *out, size_t n) {
  if (esp_ptr_internal(out)) return esp_partition_read(bol, ofs, out, n) == ESP_OK;
  uint8_t *o = (uint8_t *)out;
  bool ok = true;
  xSemaphoreTake(okuKilit, portMAX_DELAY);
  while (n && ok) {
    size_t k = n < sizeof(ic) ? n : sizeof(ic);
    ok = esp_partition_read(bol, ofs, ic, k) == ESP_OK;
    if (ok) memcpy(o, ic, k);
    o += k;
    ofs += (uint32_t)k;
    n -= k;
  }
  xSemaphoreGive(okuKilit);
  return ok;
}

void *ps(size_t n) {
  void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT);
}

bool kesimYaz(uint32_t ofs, const void *b, size_t n) { return esp_partition_write(bol, ofs, b, n) == ESP_OK; }

bool dizinYaz() {
  if (esp_partition_erase_range(bol, DIZIN, 4096) != ESP_OK) return false;
  return kesimYaz(DIZIN, dizin, DIZIN_BOY);
}

bool gecerli(int i) {
  return i >= 0 && i < CUMLE_MAX && dizin[i].sihir == SIHIR && dizin[i].ornek > 0 && dizin[i].ornek * 2 <= YUVA;
}

uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

// Başlık: RIFF/WAVE, "fmt " PCM 1 kanal 16000 Hz 16 bit; "data" parçası. 1: tamam (veriBas = verinin başı), 0: daha çok bayt
// gerekli, -1: geçersiz.
int basCoz(const uint8_t *b, size_t n, size_t *veriBas, uint32_t *veriBoy, char *hata, size_t cap) {
  if (n < 12) return 0;
  if (memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) { snprintf(hata, cap, "WAV değil (RIFF/WAVE yok)"); return -1; }
  size_t p = 12;
  bool fmtOk = false;
  while (p + 8 <= n) {
    uint32_t boy = le32(b + p + 4);
    if (!memcmp(b + p, "fmt ", 4)) {
      if (p + 8 + 16 > n) return 0;
      const uint8_t *f = b + p + 8;
      if (le16(f) != 1 || le16(f + 2) != 1 || le32(f + 4) != 16000 || le16(f + 14) != 16) {
        snprintf(hata, cap, "biçim 16 kHz, 16 bit, mono PCM olmalı (dosya: %u Hz, %u kanal, %u bit)", (unsigned)le32(f + 4),
                 (unsigned)le16(f + 2), (unsigned)le16(f + 14));
        return -1;
      }
      fmtOk = true;
    } else if (!memcmp(b + p, "data", 4)) {
      if (!fmtOk) { snprintf(hata, cap, "\"fmt \" parçası \"data\"dan önce gelmeli"); return -1; }
      *veriBas = p + 8;
      *veriBoy = boy;
      return 1;
    }
    p += 8 + boy + (boy & 1);
  }
  if (n >= sizeof(Y.bas)) { snprintf(hata, cap, "başlıkta \"data\" bulunamadı"); return -1; }
  return 0;
}

bool tamponBosalt() {
  if (!Y.tamponN) return true;
  bool ok = kesimYaz(YUVA0 + (uint32_t)Y.i * YUVA + Y.yazilan, Y.tampon, Y.tamponN);
  Y.crc = esp_rom_crc32_le(Y.crc, Y.tampon, Y.tamponN);
  Y.yazilan += (uint32_t)Y.tamponN;
  Y.tamponN = 0;
  return ok;
}

bool veriYaz(const uint8_t *b, size_t n, char *hata, size_t cap) {
  if (n > Y.veriKalan) n = Y.veriKalan;            // "data"dan sonraki parçalar (LIST vb.) yazılmaz
  while (n) {
    if (Y.yazilan + Y.tamponN + n > YUVA) { snprintf(hata, cap, "cümle yuvaya sığmıyor (en çok %u KB)", (unsigned)(YUVA / 1024)); return false; }
    size_t k = sizeof(Y.tampon) - Y.tamponN;
    if (k > n) k = n;
    memcpy(Y.tampon + Y.tamponN, b, k);
    Y.tamponN += k;
    Y.veriKalan -= (uint32_t)k;
    b += k;
    n -= k;
    if (Y.tamponN == sizeof(Y.tampon) && !tamponBosalt()) { snprintf(hata, cap, "flaşa yazılamadı"); return false; }
  }
  return true;
}

}  // namespace

bool depoBasla() {
  if (!kilit) kilit = xSemaphoreCreateMutex();
  if (!okuKilit) okuKilit = xSemaphoreCreateMutex();
  bol = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "ffat");
  if (!dizin) dizin = (Giris *)ps(DIZIN_BOY);
  if (!gecici) gecici = (uint8_t *)ps(2048);
  if (!onbellek) onbellek = (int16_t *)ps(YUVA);
  if (!bol || bol->size <= KAYIT + 4096 || !dizin || !gecici || !onbellek || !kilit || !okuKilit) { bol = nullptr; return false; }
  kayitKapB = (uint32_t)bol->size - KAYIT;
  if (!oku(DIZIN, dizin, DIZIN_BOY)) memset(dizin, 0, DIZIN_BOY);
  for (int i = 0; i < CUMLE_MAX; i++) {
    dizin[i].konusan[sizeof(dizin[i].konusan) - 1] = 0;
    dizin[i].ad[sizeof(dizin[i].ad) - 1] = 0;
  }
  // Kaydın sonu: ilk 0xFF baytı (UTF-8 metinde 0xFF olmaz; silinmiş flaş 0xFF)
  uint8_t *b = gecici;
  const size_t B = 2048;
  kayitSon = 0;
  kayitSatirN = 0;
  bool bitti = false, satirBasi = true;
  for (uint32_t o = 0; o < kayitKapB && !bitti; o += B) {
    size_t n = kayitKapB - o < B ? kayitKapB - o : B;
    if (!oku(KAYIT + o, b, n)) break;
    for (size_t k = 0; k < n; k++) {
      if (b[k] == 0xFF) { bitti = true; break; }
      if (satirBasi && b[k] == '{') kayitSatirN++;
      satirBasi = b[k] == '\n';
      kayitSon++;
    }
  }
  return true;
}

size_t depoDurum(char *out, size_t cap) {
  if (!bol) return (size_t)snprintf(out, cap, "ffat bölümü yok ya da küçük: test kipi kullanılamaz");
  int n = snprintf(out, cap, "%d/20 cümle yüklü, kayıt %u satır (%u / %u KB)", yukluSayi(), (unsigned)kayitSatirN,
                   (unsigned)(kayitSon / 1024), (unsigned)(kayitKapB / 1024));
  return n < 0 ? 0 : ((size_t)n < cap ? (size_t)n : cap - 1);
}

uint32_t cumleOrnek(int i) { return bol && gecerli(i) ? dizin[i].ornek : 0; }   // bol varsa dizin de var
const char *cumleKonusan(int i) { return gecerli(i) && dizin[i].konusan[0] ? dizin[i].konusan : "kisi"; }
// Cümlenin ilk okumasında tamamı PSRAM'e alınır (~185 KB, birkaç on ms, cümlenin başında); sonra yalnızca kopyalanır.
bool cumleOku(int i, uint32_t ilk, int16_t *out, size_t n) {
  if (!bol || !gecerli(i) || ilk + n > dizin[i].ornek) return false;
  if (onbellekI != i) {
    onbellekI = -1;
    if (!oku(YUVA0 + (uint32_t)i * YUVA, onbellek, dizin[i].ornek * 2)) return false;
    onbellekI = i;
  }
  memcpy(out, onbellek + ilk, n * 2);
  return true;
}
int yukluSayi() {
  int n = 0;
  for (int i = 0; i < CUMLE_MAX; i++) if (gecerli(i)) n++;
  return n;
}
uint32_t yukluMaske() {
  uint32_t m = 0;
  for (int i = 0; i < CUMLE_MAX; i++) if (gecerli(i)) m |= 1u << i;
  return m;
}

bool yukleBasla(const char *ad, char *hata, size_t cap) {
  if (!bol) { snprintf(hata, cap, "ffat bölümü yok"); return false; }
  if (!yp) yp = (Yukleme *)ps(sizeof(Yukleme));
  if (!yp) { snprintf(hata, cap, "bellek yok"); return false; }
  if (Y.acik) yukleIptal();
  if (kosucu.aktif()) { snprintf(hata, cap, "test sürüyor; önce durdur"); return false; }
  // Ad: yolun son parçası, "s01_kisi_16k.wav" gibi
  const char *a = ad;
  for (const char *p = ad; *p; p++) if (*p == '/' || *p == '\\') a = p + 1;
  if ((a[0] != 's' && a[0] != 'S') || !isdigit((unsigned char)a[1])) {
    snprintf(hata, cap, "dosya adı sNN_konusan_16k.wav olmalı (%s)", a);
    return false;
  }
  int no = atoi(a + 1);
  if (no < 1 || no > CUMLE_MAX) { snprintf(hata, cap, "cümle numarası 1-20 olmalı (%s)", a); return false; }
  if (strstr(a, "_8k") || strstr(a, "_48k")) { snprintf(hata, cap, "16 kHz dosyası seçilmeli (%s)", a); return false; }
  new (yp) Yukleme();
  Y.i = no - 1;
  const char *k = strchr(a, '_');
  if (k) {
    k++;
    size_t l = 0;
    while (k[l] && k[l] != '_' && k[l] != '.' && l + 1 < sizeof(Y.konusan)) { Y.konusan[l] = (char)tolower((unsigned char)k[l]); l++; }
    Y.konusan[l] = 0;
  }
  if (!Y.konusan[0]) snprintf(Y.konusan, sizeof(Y.konusan), "kisi");
  snprintf(Y.ad, sizeof(Y.ad), "%s", a);
  // Önce dizinden düşür (yarım yükleme geçerli sayılmasın), sonra yuvayı sil
  if (onbellekI == Y.i) onbellekI = -1;
  if (gecerli(Y.i)) {
    dizin[Y.i].sihir = 0;
    if (!dizinYaz()) { snprintf(hata, cap, "dizin yazılamadı"); return false; }
  }
  if (esp_partition_erase_range(bol, YUVA0 + (uint32_t)Y.i * YUVA, YUVA) != ESP_OK) { snprintf(hata, cap, "yuva silinemedi"); return false; }
  Y.acik = true;
  return true;
}

bool yukleYaz(const uint8_t *b, size_t n, char *hata, size_t cap) {
  if (!yp || !Y.acik) { snprintf(hata, cap, "yükleme açık değil"); return false; }
  if (!Y.basBitti) {
    size_t k = sizeof(Y.bas) - Y.basN;
    if (k > n) k = n;
    memcpy(Y.bas + Y.basN, b, k);
    Y.basN += k;
    size_t veriBas = 0;
    uint32_t veriBoy = 0;
    int r = basCoz(Y.bas, Y.basN, &veriBas, &veriBoy, hata, cap);
    if (r < 0) { Y.acik = false; return false; }
    if (r == 0) {
      if (k < n) { snprintf(hata, cap, "başlık çözülemedi"); Y.acik = false; return false; }
      return true;
    }
    Y.basBitti = true;
    Y.veriKalan = veriBoy & ~1u;
    // Tampondaki başlıktan sonrası ses verisi; sonra parçanın geri kalanı
    if (Y.basN > veriBas && !veriYaz(Y.bas + veriBas, Y.basN - veriBas, hata, cap)) { Y.acik = false; return false; }
    if (k < n && !veriYaz(b + k, n - k, hata, cap)) { Y.acik = false; return false; }
    return true;
  }
  if (!veriYaz(b, n, hata, cap)) { Y.acik = false; return false; }
  return true;
}

bool yukleBitir(char *msg, size_t cap) {
  if (!yp || !Y.acik) { snprintf(msg, cap, "yükleme yarıda kaldı"); return false; }
  Y.acik = false;
  if (!Y.basBitti) { snprintf(msg, cap, "WAV başlığı eksik"); return false; }
  if (!tamponBosalt()) { snprintf(msg, cap, "flaşa yazılamadı"); return false; }
  if (Y.veriKalan) { snprintf(msg, cap, "dosya eksik geldi (%u bayt eksik)", (unsigned)Y.veriKalan); return false; }
  // Geri oku ve denetle
  uint8_t *b = gecici;
  uint32_t crc = 0;
  for (uint32_t o = 0; o < Y.yazilan; o += 2048) {
    size_t n = Y.yazilan - o < 2048 ? Y.yazilan - o : 2048;
    if (!oku(YUVA0 + (uint32_t)Y.i * YUVA + o, b, n)) { snprintf(msg, cap, "geri okunamadı"); return false; }
    crc = esp_rom_crc32_le(crc, b, n);
  }
  if (crc != Y.crc) { snprintf(msg, cap, "flaştan geri okunan veri tutmadı (CRC)"); return false; }
  Giris &g = dizin[Y.i];
  memset(&g, 0, sizeof(g));
  g.sihir = SIHIR;
  g.ornek = Y.yazilan / 2;
  g.crc = crc;
  snprintf(g.konusan, sizeof(g.konusan), "%s", Y.konusan);
  snprintf(g.ad, sizeof(g.ad), "%s", Y.ad);
  if (!dizinYaz()) { g.sihir = 0; snprintf(msg, cap, "dizin yazılamadı"); return false; }
  snprintf(msg, cap, "s%02d (%s) yüklendi: %.2f sn, %u bayt, CRC %08X", Y.i + 1, g.konusan, g.ornek / 16000.0f, (unsigned)Y.yazilan,
           (unsigned)crc);
  return true;
}

void yukleIptal() { if (yp) Y.acik = false; }

bool cumleSil(int i) {
  if (!bol || kosucu.aktif()) return false;
  for (int k = 0; k < CUMLE_MAX; k++) if (i < 0 || k == i) dizin[k].sihir = 0;
  onbellekI = -1;
  return dizinYaz();
}

bool kayitEkle(const char *satir) {
  if (!bol || !kilit) return false;
  size_t n = strlen(satir);
  xSemaphoreTake(kilit, portMAX_DELAY);
  bool ok = kayitSon + n + 1 <= kayitKapB;
  if (ok) {
    ok = kesimYaz(KAYIT + kayitSon, satir, n) && kesimYaz(KAYIT + kayitSon + (uint32_t)n, "\n", 1);
    kayitSon += (uint32_t)n + 1;               // yarım yazıldıysa da ilerle: üstüne yazılamaz
    if (ok && satir[0] == '{') kayitSatirN++;
  }
  xSemaphoreGive(kilit);
  return ok;
}

size_t kayitBoy() { return kayitSon; }
size_t kayitKap() { return kayitKapB; }
int kayitSatir() { return (int)kayitSatirN; }

size_t kayitOku(size_t ofs, char *out, size_t n) {
  if (!bol || ofs >= kayitSon) return 0;
  if (ofs + n > kayitSon) n = kayitSon - ofs;
  return oku(KAYIT + (uint32_t)ofs, out, n) ? n : 0;
}

bool kayitSil() {
  if (!bol || !kilit) return false;
  xSemaphoreTake(kilit, portMAX_DELAY);
  uint32_t sil = (kayitSon + 4095) / 4096 * 4096;
  if (sil > kayitKapB) sil = kayitKapB;
  bool ok = !sil || esp_partition_erase_range(bol, KAYIT, sil) == ESP_OK;
  if (ok) { kayitSon = 0; kayitSatirN = 0; }
  xSemaphoreGive(kilit);
  return ok;
}

}  // namespace ees475
