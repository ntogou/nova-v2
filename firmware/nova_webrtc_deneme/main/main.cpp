// Nova V2 — WebRTC deneme programı (WEBRTC_GECIS.md, Aşama 2, Adım 9-11)
//
// Ne yapar: WiFi'ye bağlanır, GPT-Live'a WebRTC ile bağlanır (POST /v1/live/sessions + SDP), mikrofonu Opus'la
// gönderir, gelen Opus'u hoparlörden çalar. Yazıları, bağlanma sürelerini, cevap gecikmesini, iç RAM'i ve
// işlemci süresini kayda yazar. Yankı silme, uyandırma sözü, ekran ve araçlar YOK.
//
// Nasıl yüklenir: nova.local panelinde "Yazılım yükle" ile bu programın .bin dosyası seçilir. Kart açılınca
// WiFi'yi, anahtarı ve ses ayarını Nova'nın bıraktığı yerden (NVS, "deneme"; Nova 2.9.6+) okur.
// Nasıl dönülür: kart yeniden başlayınca (RST, fişi çek-tak, sayfadaki "Nova'ya dön" ya da BOOT'a 3 sn basmak)
// Nova geri gelir: bu program kendini hiç kalıcı işaretlemez, önyükleyici eski yazılıma döner.
//
// Kullanım: açılınca oturumu kendisi açar. BOOT'a kısa bas: oturumu kapat / yeniden aç. Sayfa: http://nova.local
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../nova_live/config.h"   // nova_live: pinler, GPTLIVE_* (yalnızca #define)
#include "../../nova_live/kisilik.h"  // nova_live: KISILIK (Nova'nın karakteri)
#include "kayit.h"
#include "ses.h"
#include "ekran_tft.h"
#include "rtc.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_mac.h"
#include "mdns.h"
#include "esp_peer.h"
#include "mbedtls/base64.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"

#define DENEME_SURUM "0.5"

namespace {

const int OTURUM_EN_COK_SN = 300;          // bir oturum en çok 5 dk (bekleme kipinde 10 dk)
const int SESSIZ_KAPAT_SN = 60;            // normal kipte 60 sn kimse konuşmazsa kapanır
const int BEKLEME_SN = 15;                 // bekleme kipinde idle_timeout_s

char ssid[33] = "", pass[65] = "", anahtar[200] = "", panelSifre[65] = "";
int sesYuzde = DEFAULT_VOLUME;
const char *sesAdi = "marin";
static const char *const SESLER[] = {GPTLIVE_VOICES};
char *talimat = nullptr;
EventGroupHandle_t ag = nullptr;
volatile bool wifiVar = false;
char ip[20] = "";
volatile int istek = 0;                    // sayfa/düğme: 1 aç, 2 aç (bekleme), 3 kapat, 4 Nova'ya dön
bool beklemeKipi = false;

const char DENEME_NOTU[] =
    "\n\nBu konuşma bir deneme bağlantısı üzerinden yapılıyor (WebRTC). Bu deneme programında cihaz araçların, "
    "hafızan, saat ve hava bilgin yok: ses, parlaklık, alarm, hatırlatma gibi bir şey istenirse bu deneme "
    "programında yapamadığını kısaca söyle. Güncel bilgi gerekirse arka modele devret (web araması var). "
    "Sıradan sorulara bir iki kısa cümleyle cevap ver. Bu programda sen konuşurken kullanıcıyı duymuyorsun.";
const char ARKA_NOT[] = GPTLIVE_BACKEND_NOTE;

bool nvsOku(const char *alan, const char *ad, char *out, size_t cap) {
  nvs_handle_t h;
  if (nvs_open(alan, NVS_READONLY, &h) != ESP_OK) return false;
  size_t n = cap;
  bool ok = nvs_get_str(h, ad, out, &n) == ESP_OK && out[0];
  nvs_close(h);
  return ok;
}
int nvsSayi(const char *alan, const char *ad, int vars) {
  nvs_handle_t h;
  int32_t v = vars;
  if (nvs_open(alan, NVS_READONLY, &h) != ESP_OK) return vars;
  if (nvs_get_i32(h, ad, &v) != ESP_OK) v = vars;
  nvs_close(h);
  return (int)v;
}

// Nova'ya dön: bu program "deneme"de (kalıcı değil) ise geri al; değilse diğer yuvadaki yazılımı başlat
void novayaDon() {
  kayitYaz("[deneme] Nova'ya dönülüyor");
  rtcKapat();
  for (int i = 0; i < 300 && rtcDurumu() != RTC_KAPALI; i++) vTaskDelay(pdMS_TO_TICKS(20));
  vTaskDelay(pdMS_TO_TICKS(300));
  kayitYaz("[deneme] kayıt Nova'ya bırakıldı: Nova açılınca kendi kaydında \"[deneme] |\" satırlarıyla gösterecek");
  kayitSakla(true);
  esp_ota_mark_app_invalid_rollback_and_reboot();          // başarılıysa buradan dönmez
  const esp_partition_t *diger = esp_ota_get_next_update_partition(nullptr);
  esp_app_desc_t d;
  if (diger && esp_ota_get_partition_description(diger, &d) == ESP_OK && esp_ota_set_boot_partition(diger) == ESP_OK) {
    kayitYaz("[deneme] diğer yuvadaki yazılım başlatılıyor: %s %s", d.project_name, d.version);
    vTaskDelay(pdMS_TO_TICKS(200));
    esp_restart();
  }
  kayitYaz("[deneme] HATA: Nova'ya dönülemedi (diğer yuvada yazılım yok). Nova'yı Arduino IDE'den kabloyla yükle.");
}

void otaDurumu() {
  const esp_partition_t *r = esp_ota_get_running_partition();
  esp_ota_img_states_t st;
  bool deneme = r && esp_ota_get_state_partition(r, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  kayitYaz("[deneme] Nova WebRTC deneme programı %s (%s yuvası)%s", DENEME_SURUM, r ? r->label : "?",
           deneme ? ": deneme kipinde, kart yeniden başlayınca Nova geri gelir"
                  : ": deneme kipinde DEĞİL (kabloyla yüklenmiş olabilir); Nova'ya dönmek için sayfadaki düğmeyi kullan");
}

// ---- WiFi
void wifiOlay(void *, esp_event_base_t taban, int32_t id, void *veri) {
  if (taban == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
  else if (taban == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    wifiVar = false;
    esp_wifi_connect();
  } else if (taban == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    ip_event_got_ip_t *e = (ip_event_got_ip_t *)veri;
    snprintf(ip, sizeof(ip), IPSTR, IP2STR(&e->ip_info.ip));
    wifiVar = true;
    xEventGroupSetBits(ag, 1);
  }
}

bool wifiBasla() {
  ag = xEventGroupCreate();
  esp_netif_init();
  esp_event_loop_create_default();
  esp_netif_t *n = esp_netif_create_default_wifi_sta();
  esp_netif_set_hostname(n, HOSTNAME);
  wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&c) != ESP_OK) return false;
  esp_wifi_set_storage(WIFI_STORAGE_RAM);                 // Nova'nın kayıtlı WiFi ayarına dokunma
  esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifiOlay, nullptr, nullptr);
  esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifiOlay, nullptr, nullptr);
  wifi_config_t w = {};
  memcpy(w.sta.ssid, ssid, strnlen(ssid, sizeof(w.sta.ssid)));          // 32 bayt, sonu sıfır olmayabilir (WiFi böyle kabul eder)
  memcpy(w.sta.password, pass, strnlen(pass, sizeof(w.sta.password) - 1));
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &w);
  esp_wifi_set_ps(WIFI_PS_NONE);                           // ses için düşük gecikme (Nova'daki gibi)
  esp_wifi_start();
  kayitYaz("[ağ] WiFi'ye bağlanılıyor: %s", ssid);
  return (xEventGroupWaitBits(ag, 1, pdFALSE, pdTRUE, pdMS_TO_TICKS(20000)) & 1) != 0;
}

// ---- sayfa (http://nova.local): kayıt + düğmeler. Kullanıcı "nova", şifre Nova'nın panel şifresi.
char beklenenYetki[160] = "";

bool yetkili(httpd_req_t *r) {
  if (!beklenenYetki[0]) return true;                      // şifre yoksa açık (yalnızca ev ağı)
  char b[160] = "";
  if (httpd_req_get_hdr_value_str(r, "Authorization", b, sizeof(b)) == ESP_OK && !strcmp(b, beklenenYetki)) return true;
  httpd_resp_set_status(r, "401 Unauthorized");
  httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"Nova deneme\"");
  httpd_resp_send(r, "şifre gerekli", HTTPD_RESP_USE_STRLEN);
  return false;
}

const char SAYFA[] =
    "<!doctype html><html lang=tr><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Nova · WebRTC deneme</title><style>body{font:15px system-ui,sans-serif;background:#120D0A;color:#EADBC8;margin:0;padding:16px}"
    "h1{font-size:18px;color:#F4B26A;margin:0 0 4px}p{margin:4px 0 12px;color:#A38D7A}button{font:inherit;padding:10px 14px;margin:0 8px 8px 0;"
    "border-radius:8px;border:1px solid #6b5443;background:#2a1f18;color:#EADBC8}button.b{background:#D4844E;color:#120D0A;border-color:#D4844E}"
    "pre{background:#0b0806;border:1px solid #3a2c22;border-radius:8px;padding:10px;height:65vh;overflow:auto;white-space:pre-wrap;font:12px ui-monospace,monospace}"
    "</style></head><body><h1>Nova · WebRTC deneme</h1><p id=d>…</p>"
    "<button class=b onclick=\"k('/baslat')\">Oturumu aç</button><button onclick=\"k('/baslat?bekleme=1')\">Bekleme kipiyle aç</button>"
    "<button onclick=\"k('/kapat')\">Oturumu kapat</button><button onclick=\"if(confirm('Nova geri yüklensin mi?'))k('/nova')\">Nova'ya dön</button>"
    "<button onclick=\"const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([L.textContent],{type:'text/plain'}));"
    "a.download='nova_webrtc_kayit.txt';a.click()\">Kaydı indir</button>"
    "<pre id=l></pre><script>let p=0;const L=document.getElementById('l');"
    "function k(u){fetch(u,{method:'POST'}).then(r=>r.text()).then(t=>document.getElementById('d').textContent=t)}"
    "async function g(){try{const r=await fetch('/log?from='+p,{cache:'no-store'});const t=await r.text();p=+r.headers.get('X-Next');"
    "if(t){const s=L.scrollTop+L.clientHeight>=L.scrollHeight-30;"
    "L.textContent+=t;if(L.textContent.length>400000)L.textContent=L.textContent.slice(-300000);if(s)L.scrollTop=L.scrollHeight}}catch(e){}"
    "fetch('/durum').then(r=>r.text()).then(t=>document.getElementById('d').textContent=t).catch(()=>{});setTimeout(g,1000)}g()</script></body></html>";

const char *durumYazi() {
  switch (rtcDurumu()) {
    case RTC_KAPALI: return "Oturum kapalı. BOOT'a kısa bas ya da \"Oturumu aç\".";
    case RTC_BAGLANIYOR: return "Bağlanıyor…";
    case RTC_ACIK: return rtcBeklemede() ? "Oturum açık, model beklemede (konuşunca uyanır)." : "Oturum açık: konuşabilirsin.";
    case RTC_KAPANIYOR: return "Kapanıyor…";
  }
  return "";
}

esp_err_t sayfaGet(httpd_req_t *r) {
  if (!yetkili(r)) return ESP_OK;
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  return httpd_resp_send(r, SAYFA, HTTPD_RESP_USE_STRLEN);
}
esp_err_t logGet(httpd_req_t *r) {
  if (!yetkili(r)) return ESP_OK;
  char q[32] = "", v[16] = "";
  uint32_t from = 0;
  if (httpd_req_get_url_query_str(r, q, sizeof(q)) == ESP_OK && httpd_query_key_value(q, "from", v, sizeof(v)) == ESP_OK)
    from = (uint32_t)strtoul(v, nullptr, 10);
  static char *b = nullptr;
  if (!b) b = (char *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM);
  uint32_t next = from;
  size_t n = b ? kayitOku(from, b, 8192, &next) : 0;
  char nx[16];
  snprintf(nx, sizeof(nx), "%lu", (unsigned long)next);
  httpd_resp_set_hdr(r, "X-Next", nx);
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  httpd_resp_set_type(r, "text/plain; charset=utf-8");
  return httpd_resp_send(r, b ? b : "", (ssize_t)n);
}
esp_err_t durumGet(httpd_req_t *r) {
  if (!yetkili(r)) return ESP_OK;
  httpd_resp_set_type(r, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, durumYazi(), HTTPD_RESP_USE_STRLEN);
}
esp_err_t komutPost(httpd_req_t *r) {
  if (!yetkili(r)) return ESP_OK;
  const char *u = r->uri;
  if (!strncmp(u, "/baslat", 7)) istek = strstr(u, "bekleme=1") ? 2 : 1;
  else if (!strcmp(u, "/kapat")) istek = 3;
  else if (!strcmp(u, "/nova")) istek = 4;
  httpd_resp_set_type(r, "text/plain; charset=utf-8");
  return httpd_resp_send(r, istek == 4 ? "Nova'ya dönülüyor…" : "Tamam.", HTTPD_RESP_USE_STRLEN);
}

void sayfaBasla() {
  if (panelSifre[0]) {
    char ham[100];
    snprintf(ham, sizeof(ham), "nova:%s", panelSifre);
    size_t olen = 0;
    char b64[140];
    if (mbedtls_base64_encode((unsigned char *)b64, sizeof(b64), &olen, (const unsigned char *)ham, strlen(ham)) == 0) {
      b64[olen] = 0;
      snprintf(beklenenYetki, sizeof(beklenenYetki), "Basic %s", b64);
    }
  }
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 6144;
  c.uri_match_fn = httpd_uri_match_wildcard;
  httpd_handle_t s = nullptr;
  if (httpd_start(&s, &c) != ESP_OK) { kayitYaz("[ağ] sayfa açılamadı"); return; }
  httpd_uri_t a = {};
  a.uri = "/"; a.method = HTTP_GET; a.handler = sayfaGet; httpd_register_uri_handler(s, &a);
  a.uri = "/log"; a.method = HTTP_GET; a.handler = logGet; httpd_register_uri_handler(s, &a);
  a.uri = "/durum"; a.method = HTTP_GET; a.handler = durumGet; httpd_register_uri_handler(s, &a);
  a.uri = "/*"; a.method = HTTP_POST; a.handler = komutPost; httpd_register_uri_handler(s, &a);
  if (mdns_init() == ESP_OK) {
    mdns_hostname_set(HOSTNAME);
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
  }
  kayitYaz("[ağ] sayfa: http://%s.local (%s)%s", HOSTNAME, ip, beklenenYetki[0] ? ", kullanıcı \"nova\", Nova'nın panel şifresi" : "");
}

// ---- oturum
void oturumAc(bool bekleme) {
  if (!wifiVar || rtcDurumu() != RTC_KAPALI) return;
  beklemeKipi = bekleme;
  RtcAyar a = {};
  a.anahtar = anahtar;
  a.model = GPTLIVE_MODEL;
  a.ses = sesAdi;
  a.talimat = talimat;
  a.arkaModel = GPTLIVE_BACKEND_MODEL;
  a.arkaNot = ARKA_NOT;
  a.bekleme = bekleme;
  a.beklemeSn = BEKLEME_SN;
  if (!rtcBaslat(a)) kayitYaz("[rtc] oturum açılamadı");
}

void durumSatiri(uint32_t aralikMs) {
  SesSayac s;
  sesSayacAl(&s, true);
  float sn = aralikMs / 1000.0f;
  kayitYaz("[durum] giden %.1f KB/sn (%u paket), gelen %.1f KB/sn (%u paket) | Opus kodlama ort %.1f ms (en çok %.1f), "
           "çözme ort %.1f ms (en çok %.1f) | çalma tamponu %u ms, takılma %u | Nova konuşurken susturulan %%%u | "
           "iç RAM %u KB (en düşük %u, en büyük blok %u) | PSRAM %u KB%s",
           s.gidenBayt / 1024.0f / sn, (unsigned)s.gidenPaket, s.gelenBayt / 1024.0f / sn, (unsigned)s.gelenPaket,
           s.kodlamaN ? s.kodlamaUs / 1000.0f / s.kodlamaN : 0.0f, s.kodlamaEnCokUs / 1000.0f,
           s.cozmeN ? s.cozmeUs / 1000.0f / s.cozmeN : 0.0f, s.cozmeEnCokUs / 1000.0f, (unsigned)sesTamponMs(),
           (unsigned)s.bosalma, s.toplamCerceve ? (unsigned)(s.kapaliCerceve * 100 / s.toplamCerceve) : 0u,
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024),
           (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), rtcBeklemede() ? " | beklemede" : "");
  // 0.3: modelin sesi geldi mi, mikrofon modele ne seviyede gidiyor (0.2'de ayırt edilemedi)
  {
    float tepeDb = s.mikTepe ? 20.0f * log10f(s.mikTepe / 32768.0f) : -99.0f;
    kayitYaz("[durum] model sesi: %u sesli paket, %u konuşma parçası | mikrofon (modele giden, 2x): tepe %.0f dBFS, "
             "konuşma %u çerçeve (%%%u)%s", (unsigned)s.sesliPaket, (unsigned)s.hopSesliCerceve, tepeDb,
             (unsigned)s.mikSesliCerceve, s.toplamCerceve ? (unsigned)(s.mikSesliCerceve * 100 / s.toplamCerceve) : 0u,
             s.mikTepe >= 32767 ? " | KIRPILIYOR" : "");
    static bool ilkYazildi = false;
    uint32_t ilk = sesIlkModelSesiMs();
    if (ilk && !ilkYazildi) {
      ilkYazildi = true;
      kayitYaz("[ölçüm] modelden ilk konuşma sesi: oturum açıldıktan %u ms sonra (dönüş yolu çalışıyor)", (unsigned)ilk);
    }
  }
  if (s.atilanSessizMs) kayitYaz("[durum] gecikme birikmesin diye %u ms sessizlik atıldı", (unsigned)s.atilanSessizMs);
  static int yiginSay = 0;
  if (++yiginSay % 6 == 1) {                               // ~30 sn'de bir: görev yığınları (iç RAM'e taşımak için ölçü)
    uint32_t mb = 0, cb = 0;
    sesYigin(&mb, &cb);
    kayitYaz("[durum] yığın: mik en az %u B boş (40 KB'tan), çöz en az %u B boş (40 KB'tan)", (unsigned)mb, (unsigned)cb);
  }
  if (s.cozmeHatasi || s.gonderHatasi || s.kuyrukTasma)
    kayitYaz("[durum] UYARI: çözme hatası %u, gönderme hatası %u, gelen kuyruk taştı %u", (unsigned)s.cozmeHatasi,
             (unsigned)s.gonderHatasi, (unsigned)s.kuyrukTasma);
}

int sesGonder(const uint8_t *opus, int n, uint32_t pts) { return rtcSesGonder(opus, n, pts); }

}  // namespace

extern "C" void app_main() {
  esp_err_t e = nvs_flash_init();
  kayitBasla();
  otaDurumu();
  if (e != ESP_OK) {
    kayitYaz("[deneme] HATA: NVS açılamadı (%s). Silmiyorum: Nova'nın ayarları orada.", esp_err_to_name(e));
    vTaskDelay(pdMS_TO_TICKS(10000));
    novayaDon();
    return;
  }
  bool tamam = nvsOku("deneme", "ssid", ssid, sizeof(ssid)) && nvsOku("deneme", "key", anahtar, sizeof(anahtar));
  nvsOku("deneme", "pass", pass, sizeof(pass));
  nvsOku("deneme", "panel", panelSifre, sizeof(panelSifre));
  if (!tamam) {
    kayitYaz("[deneme] HATA: WiFi ya da anahtar yok. Önce Nova 2.9.6'yı yükleyip bir kez açılmasını bekle, sonra bu programı yükle.");
    kayitYaz("[deneme] 15 sn sonra Nova'ya dönülecek.");
    vTaskDelay(pdMS_TO_TICKS(15000));
    novayaDon();
    return;
  }
  sesYuzde = nvsSayi("nova", "vol", DEFAULT_VOLUME);
  int si = nvsSayi("nova", "vglive", 0);
  if (si > 0 && si < (int)(sizeof(SESLER) / sizeof(SESLER[0]))) sesAdi = SESLER[si];
  size_t tl = strlen(KISILIK) + strlen(DENEME_NOTU) + 1;
  talimat = (char *)heap_caps_malloc(tl, MALLOC_CAP_SPIRAM);
  if (talimat) snprintf(talimat, tl, "%s%s", KISILIK, DENEME_NOTU);
  bellekSatir("açılış");
  int64_t sa = esp_timer_get_time();
  esp_peer_pre_generate_cert();                            // DTLS sertifikası önceden: bağlanma kısalır
  kayitYaz("[rtc] DTLS sertifikası hazırlandı (%d ms)", (int)((esp_timer_get_time() - sa) / 1000));
  if (!sesBasla(sesYuzde, sesGonder)) kayitYaz("[ses] ses kurulamadı; yine de bağlanılacak");
  ekranBasla();                                            // 0.5: Nova'nın ekranı (WiFi beklenirken de görünsün)
  if (!wifiBasla()) kayitYaz("[ağ] 20 sn'de WiFi'ye bağlanılamadı; denemeye devam ediyor");
  else kayitYaz("[ağ] WiFi bağlandı: %s", ip);
  sayfaBasla();
  bellekSatir("WiFi ve sayfa açıldıktan sonra");
  gpio_set_direction((gpio_num_t)PIN_BUTTON, GPIO_MODE_INPUT);
  gpio_set_pull_mode((gpio_num_t)PIN_BUTTON, GPIO_PULLUP_ONLY);

  // 0.4: WiFi açılışın ilk 20 sn'sinde gelmezse oturum hiç açılmıyordu (23 Kasım 01:37: WiFi 34 sn'de geldi, program
  // bekledi, ekran Nova'nın son görüntüsünde kaldı). WiFi ilk geldiğinde bir kez kendiliğinden açılır.
  bool ilkAcildi = false;
  if (wifiVar) { oturumAc(false); ilkAcildi = true; }
  int64_t acildi = 0, sonDurum = 0, sonSakla = 0;
  bool basili = false;
  int64_t basildi = 0;
  RtcDurum onceki = RTC_KAPALI;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(20));
    int64_t t = esp_timer_get_time() / 1000;
    // BOOT düğmesi: kısa = aç/kapat, 3 sn = Nova'ya dön
    bool b = gpio_get_level((gpio_num_t)PIN_BUTTON) == 0;
    if (b && !basili) { basili = true; basildi = t; }
    if (!b && basili) {
      basili = false;
      if (t - basildi >= 3000) istek = 4;
      else if (t - basildi >= 40) istek = rtcDurumu() == RTC_KAPALI ? 1 : 3;
    }
    if (basili && t - basildi >= 3000) { istek = 4; basili = false; }
    if (t - sonSakla >= 10000) { kayitSakla(false); sonSakla = t; }   // kara kutu: 10 sn'de bir
    static int64_t sonAg = 0;
    if (t - sonAg >= 1000) {                                 // ekran için WiFi durumu
      sonAg = t;
      wifi_ap_record_t ap = {};
      int rssi = wifiVar && esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : -100;
      ekranAg(wifiVar, rssi);
    }
    if (!ilkAcildi && wifiVar && rtcDurumu() == RTC_KAPALI) {
      ilkAcildi = true;
      kayitYaz("[deneme] WiFi geç geldi; oturum şimdi açılıyor");
      oturumAc(false);
    }
    int k = istek;
    istek = 0;
    if (k == 1 || k == 2) { ilkAcildi = true; oturumAc(k == 2); }
    else if (k == 3) rtcKapat();
    else if (k == 4) novayaDon();

    RtcDurum d = rtcDurumu();
    if (d == RTC_ACIK && onceki != RTC_ACIK) {
      acildi = t;
      sonDurum = t;
      SesSayac bos;
      sesSayacAl(&bos, true);
    }
    if (d == RTC_KAPALI && onceki != RTC_KAPALI) kayitYaz("[deneme] oturum kapandı. BOOT'a kısa bas ya da sayfadan yeniden aç.");
    onceki = d;
    if (d != RTC_ACIK) continue;
    if (t - sonDurum >= 5000) { durumSatiri((uint32_t)(t - sonDurum)); sonDurum = t; }
    int cg = sesCevapGecikmesi();
    if (cg >= 0) kayitYaz("[ölçüm] cevap: sözün bittiği andan %d ms sonra Nova'nın sesi geldi (+ çalma tamponu ~%u ms)", cg,
                          (unsigned)sesTamponMs());
    int enCok = beklemeKipi ? 2 * OTURUM_EN_COK_SN : OTURUM_EN_COK_SN;
    if (t - acildi > (int64_t)enCok * 1000) {
      kayitYaz("[deneme] oturum %d dk sınırına geldi, kapanıyor (ücret için)", enCok / 60);
      rtcKapat();
    } else if (!beklemeKipi && t - acildi > SESSIZ_KAPAT_SN * 1000 &&
               t - (int64_t)sesSonKonusmaMs() > SESSIZ_KAPAT_SN * 1000 && sesTamponMs() == 0) {
      kayitYaz("[deneme] %d sn konuşma yok, oturum kapanıyor", SESSIZ_KAPAT_SN);
      rtcKapat();
    }
  }
}
