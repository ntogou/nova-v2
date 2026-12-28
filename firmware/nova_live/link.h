// Nova'nın konuşma modeliyle (OpenAI GPT-Live) konuşma akışı.
//
//   uyku --("Hey Nova" / BOOT)--> bağlanıyor --> dinliyor <--> konuşuyor
//                                                   |
//                                                   +--(sessizlik / "görüşürüz")--> uyku
//
// GPT-Live aynı anda dinleyip konuşur; kimin sırası olduğuna model karar verir. Araya girme kapalıyken
// Nova konuşurken modele sessizlik gider. Açıkken (yankı silmeyle) mikrofon sesi de gider ve kullanıcının
// sözü yazıya dökülünce Nova'nın kalan sesi atılır.
//
// Sağlayıcıya özgü her şey (mesaj biçimleri, adres, anahtar) proto.h'deki Provider tablosunun
// arkasındadır: gptlive.cpp. Sırayla konuşan sağlayıcılar (Gemini Live, GPT Realtime) aynı arayüzle
// yazılmıştı ve firmware/arsiv/saglayicilar klasöründe duruyor.
//
// Donanıma doğrudan dokunmaz: ses için audio.h, ekran için ui.h, ağ için
// WsTransport kullanır. Bu sayede masaüstünde sahte sunucuyla sınanabiliyor.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "wsclient.h"
#include "gecikme.h"

enum LinkState : uint8_t { LINK_IDLE, LINK_CONNECTING, LINK_LISTEN, LINK_THINK, LINK_SPEAK };

struct LinkHooks {
  uint32_t (*nowMs)() = nullptr;
  uint32_t (*rnd)() = nullptr;
  void (*idle)() = nullptr;                                   // kısa bekleme (kartta 1 ms)
  void (*systemText)(char *buf, size_t cap) = nullptr;        // kişilik + tarih/saat; her oturum açılışında çağrılır
  void *(*bigAlloc)(size_t) = nullptr;                        // büyük tamponlar (kartta PSRAM)
  // Uyandırma sözü (yoksa nullptr). Uykudayken mikrofon sesi wakeFeed'e verilir, true dönerse uyanılır.
  // wakeArm(true) motoru kurar (uykuya geçince), wakeArm(false) kaldırır (uyanırken: iç RAM bağlantıya kalsın).
  bool (*wakeArm)(bool on) = nullptr;
  bool (*wakeFeed)(const int16_t *pcm, size_t n) = nullptr;
  // Uyandırma örneği kaydı (2.9.31). idleAudio: uykudaki her mikrofon parçası, uyandırma motoruna giden
  // haliyle (yükseltilmiş); heard: motor bu parçada sözü duydu mu. wakeCountOnly true dönerken duyulan söz
  // oturum açmaz, yalnızca sayılır (kayıt sürüyor). nullptr: yok.
  void (*idleAudio)(const int16_t *pcm, size_t n, bool heard) = nullptr;
  bool (*wakeCountOnly)() = nullptr;
  // Oturum hazır olunca çalınan kısa ses ("şimdi konuşabilirsin"); süresini (ms) döner. Bu süre boyunca
  // mikrofon modele verilmez. nullptr: ses yok.
  uint32_t (*wakeChime)() = nullptr;    // "Hey Nova" / düğme: hemen çalar (2.9.37); süresini (ms) döner
  uint32_t (*readyChime)() = nullptr;
  // Bağlanmadan hemen önce çağrılır (iç RAM durumunu kayda yazmak için). nullptr: yok.
  void (*beforeConnect)() = nullptr;
  // Süreyle ücretlenen oturum (GPT-Live) kapandı: ücretlenen saniye ve kullanıcının konuşup konuşmadığı
  // (yazılı soru da sayılır). Kalıcı sayaç için. nullptr: yok.
  void (*usage)(float seconds, bool userSpoke) = nullptr;
  // Yankı silme (araya girme açıkken, GPT-Live'da): oturum hazır olunca true, kapanınca false.
  // echoActive: yankı silme gerçekten çalışıyor mu (kurulamadıysa false; o zaman eski davranış).
  void (*echoCancel)(bool on) = nullptr;
  bool (*echoActive)() = nullptr;
  // Cihaz araçları: arka modelin kullanabileceği işlevlerin JSON tanımı (proto.h ModelConfig::toolsJson)
  // ve çağrıyı yürüten kanca. tool: aracı çalıştırır, sonucu out'a yazar (model bunu okur). Ağ görevinden
  // çağrılır, kısa sürmeli. nullptr: araç yok.
  const char *toolsJson = nullptr;
  void (*tool)(const char *name, const char *args, char *out, size_t cap) = nullptr;
  // Kullanıcının yazıya dökülmüş her tam sözü (yerel komut yedekleri için: "sesi kıs" gibi). nullptr: yok.
  void (*heard)(const char *text) = nullptr;
  // Konuşmanın her tam satırı (kullanıcı ve Nova); oturum sonu not çıkarma için. nullptr: yok.
  void (*line)(bool user, const char *text) = nullptr;
  // Arka modelin talimatı (tarih/saat ve araç kuralları eklenmiş); her oturum açılışında çağrılır.
  // nullptr: config.h'deki GPTLIVE_BACKEND_NOTE.
  void (*backendText)(char *buf, size_t cap) = nullptr;
  // ---- EES475 test kipi (2.9.34; ees475.h). nullptr: yok.
  // testKipi() true iken açılan oturum: önceki konuşma, arka model, araçlar, kötü ağ kipi, gecikmeyle yenileme, kısa
  // kapanış / uyku sayacı ve sesle kapatma yok (oturumu test kapatır). Talimat yine systemText'ten gelir.
  bool (*testKipi)() = nullptr;
  // Modele gidecek her mikrofon çerçevesinde (mikrofon açıkken) çağrılır. Dönüş: TS_YOK normal mikrofon,
  // TS_SES frame test sesiyle dolduruldu (kazanç uygulanmaz), TS_SESSIZ sessizlik gider (mikrofon hiç gitmez).
  // baslayabilir: dinliyor (Nova konuşmuyor, cevap beklenmiyor): yeni cümle bu anda başlayabilir.
  int (*testSes)(int16_t *frame, size_t n, bool baslayabilir) = nullptr;
  // Ölçüm olayları (TO_*). deger: TO_CEVAP_BITTI'de takılma sayısı, öbürlerinde 0. yazi: TO_YAZI'da kullanıcının
  // sözünün dökümü (parça), öbürlerinde nullptr.
  void (*testOlay)(int olay, uint32_t deger, const char *yazi) = nullptr;
  // Mikro saniye saati (kodlama süresi ölçümü; kartta esp_timer_get_time). nullptr: ölçülmez.
  uint64_t (*usNow)() = nullptr;
};
enum { TS_YOK = 0, TS_SES = 1, TS_SESSIZ = 2 };
enum { TO_HAZIR = 1, TO_KAPANDI, TO_ILK_SES, TO_HOPARLOR, TO_CEVAP_BITTI, TO_YAZI };

bool linkBegin(WsTransport *t, const LinkHooks &hooks);
void linkLoop();
// Uykudayken ağ görevi uzun bir HTTPS isteğindeyken çağrılır (2.9.39): uyandırma motoru dinlemeyi sürdürür.
// true: biri Nova'yı istiyor, istek yarıda bırakılsın.
bool linkBostaDinle();                  // ağ görevinden sürekli çağrılır
// Taşıma katmanını değiştirir (Aşama 3; tasima.h). nullptr: WebSocket'e döner. Önceki taşımayı döner;
// oturum sürerken değiştirmez ve nullptr döner. Ağ görevinden çağrılmalı. Bugün masaüstü testi kullanıyor; WebRTC Aşama 4'te.
class Tasima;
Tasima *linkTasimaKullan(Tasima *t);
// Başka görevden güvenli taşıma seçimi: bir sonraki uykuda (LINK_IDLE) uygulanır; nullptr = WebSocket (2.9.26).
void linkTasimaIste(Tasima *t);
const char *linkTasimaAdi();
// 2.9.34 (EES475): etkin taşımanın uygulama katmanı sayaçları (tasima.h TasimaSayac). Ağ görevinden çağrılmalı.
void linkSayaclar(uint32_t *giden, uint32_t *gelen, uint64_t *kodUs, uint32_t *kodMs);

// Aşağıdakiler başka görevden çağrılabilir
void linkSetNetUp(bool up);
void linkSetMicOk(bool ok);       // mikrofonlar çalışmıyorsa ses modele gönderilmez
void linkButton();                // uykudaysa uyandırır, konuşuyorsa sözünü keser, dinliyorsa uyutur
void linkWake();
void linkSleep();
void linkSay(const char *text);   // yazılı soru: mikrofon olmadan bağlantıyı denemek için
// Modele giden sesin son çağrıdan beri en yüksek tepesi (yankı silme ve kapıdan sonra; 0 = sessizlik ya da
// kapı kapalı). Ekranın konuşma görünümü kullanır; okuyunca sıfırlanır (2.9.15).
uint16_t linkModeleGiden();
// Cihazdan Nova'ya not (zamanlayıcı çaldı gibi): Nova bunu kullanıcıya söyler. Uykudaysa oturum açılır.
void linkNotify(const char *text);
void linkSetVerbose(bool on);
void linkSetWakeEnabled(bool on);  // uyandırma sözünü aç/kapa (kapalıyken motor kaldırılır)
bool linkOnKayitta();   // bağlanırken mikrofon ön kayda alınıyor (2.9.37)
void linkWakeRearm();              // uyandırma ayarı değişti: motoru kaldırıp yeniden kur
void linkSetHold(bool on);         // bakım (kablosuz yükleme, yankı ölçümü): oturumu kapat, uyandırmayı ve bağlanmayı durdur
// Uykudayken cihaz başka bir şifreli bağlantı kuracak (hava durumu): uyandırma motoru kaldırılır (iç RAM
// bağlantıya kalsın). Bir linkLoop çağrısından sonra geçerli; bitince false.
void linkSetNetBusy(bool on);
// Ses tonu (ör. "gleam"). nullptr ya da "" = config.h'deki GPTLIVE_VOICE. Sonraki oturumda geçerli.
void linkSetVoice(const char *voice);
// 2.9.35: ses modeli (nullptr = GPTLIVE_MODEL) ve speech_eagerness (nullptr = GPTLIVE_SPEECH_EAGERNESS,
// "" = gönderilmez). İkisi de sonraki oturumda geçerli; işaretçi kalıcı bir yazıyı göstermeli.
void linkSetModel(const char *model);
bool linkModelYedekte();                // seçili model reddedildi, yedek modelle çalışılıyor
void linkSetSpeechEagerness(const char *e);
const char *linkSpeechEagerness();
const char *linkVoiceName();
// Araya girme: açıkken oturumda yankı silme çalışır, Nova konuşurken de mikrofon sesi
// gider; kullanıcının sözü yazıya dökülünce Nova'nın kalan sesi kesilir. Sonraki oturumda geçerli.
void linkSetBargeIn(bool on);
bool linkBargeIn();
// 2.9.37 (deneme): Nova konuşurken gelen sözde cihaz kesmez, susma kararı modelin. Hemen geçerli.
void linkSetKesmeModelde(bool on);
bool linkKesmeModelde();
bool linkVerbose();
LinkState linkState();
gecikme::Asama linkAsama();          // panelin "Hız" sekmesi: bağlanmanın hangi adımında (2.9.38)
const char *linkStateName();
uint32_t linkBackendSince();       // arka modele soru devredildiyse o an (millis), değilse 0
void linkPrintStats();
// Nova'nın sözünün kesildiği ya da kendi sesinin yazıya döküldüğü olay sayısı (2.9.11; teşhis kaydını dondurmak için)
uint32_t linkOlaySayaci();

const char *linkProviderName();   // "OpenAI (GPT-Live)"
const char *linkModelName();
bool linkKeyPresent();            // secrets.h'de OPENAI_API_KEY doldurulmuş mu
