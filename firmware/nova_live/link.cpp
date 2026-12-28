#include "link.h"
#include <Arduino.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
#include "config.h"
#include "sozkesme.h"
#include "gecikme.h"
#include "utf8kopya.h"
#include "secrets.h"
#include "audio.h"
#include "ui.h"
#include "gptlive.h"
#include "tasima.h"
#include "netlog.h"

// Anahtar tanımlanmamışsa bağlanırken açık bir hata verilir.
#ifndef OPENAI_API_KEY
#define OPENAI_API_KEY ""
#endif

namespace {

// Modele giden sesin son okumadan beri en yüksek tepesi (yankı silme ve kapıdan sonra). Ekran görevi
// okuyup sıfırlar (linkModeleGiden, 2.9.15).
volatile uint16_t gModeleGiden = 0;

const size_t SYS_CAP = 32768;          // kişilik (~8,5 KB) + kişisel profil + hafıza (en çok ~11,5 KB) + gündem (~1,7 KB) + hava + zamanlayıcılar + tarih, PSRAM'de
const size_t BACKEND_CAP = 3072;       // arka modelin talimatı (tarih/saat + araç kuralları), PSRAM'de
const int TOOLQ_N = 4;                 // aynı anda bekleyebilecek araç çağrısı
const size_t TOOL_OUT_CAP = 1024;      // bir aracın modele dönen sonucu

// Satır tek parça yazılır (2.9.9): println iki ayrı yazma yapıyordu (yazı, sonra satır sonu); arada başka
// görevin satırı girince kayıtta "ayar basamağı 0[durum] …" gibi iç içe satırlar çıkıyordu.
static void satirYaz(char *b, size_t cap, int n) {
  size_t k = n < 0 ? 0 : (size_t)n;
  if (k > cap - 2) k = utf8Kirp(b, cap - 2);       // kesildiyse son harf bölünmesin
  b[k] = '\n';
  Log.write((const uint8_t *)b, k + 1);
}

void logLine(const char *fmt, ...) {
  char b[512];
  va_list a;
  va_start(a, fmt);
  int n = vsnprintf(b, sizeof(b) - 1, fmt, a);
  va_end(a);
  satirYaz(b, sizeof(b), n);
}

bool containsNoCase(const char *hay, const char *needle) {
  size_t n = strlen(needle);
  for (; *hay; hay++) {
    size_t i = 0;
    while (i < n && hay[i] && tolower((unsigned char)hay[i]) == needle[i]) i++;
    if (i == n) return true;
  }
  return false;
}

// Yeniden denemenin işe yaramayacağı retler: anahtar, yetki, kota.
bool isFatalReason(const char *r) {
  static const char *const K[] = {"api key", "api_key", "permission", "quota", "billing",
                                  "unauthenticated", "unregistered", "model_not_found",
                                  "do not have access", "does not have access"};
  for (size_t i = 0; i < sizeof(K) / sizeof(K[0]); i++) if (containsNoCase(r, K[i])) return true;
  return false;
}

struct Endpoint { const char *host; uint16_t port; const char *model; const char *voice; const char *key; const char *keyName; };

struct Link : ModelSink {
  WsTransport *t = nullptr;
  LinkHooks h{};
  // Taşıma (Aşama 3): link yalnızca Tasima arayüzünü bilir. Bugün WebSocket (wsTas); WebRTC Aşama 4'te.
  TasimaWs wsTas;
  Tasima *tas = &wsTas;
  // Sağlayıcı: GPT-Live. Akış proto.h'deki Provider arayüzü üzerinden yürür; sırayla konuşan sağlayıcılar
  // (2.4.3'e kadar Gemini Live ve GPT Realtime, şimdi firmware/arsiv/saglayicilar) aynı arayüzü uygular.
  const Provider *P = gptlive::provider();
  // Mikrofonlar çalışıyor mu (ana döngü bildirir). Çalışmıyorsa çerçeveler modele gitmez:
  // bozuk veri hem boşuna akar hem de sunucunun konuşma algısını yanıltabilir.
  volatile bool micOk = true;
  bool micWarned = false;
  bool setupFailed = false;             // kurulum sırasında sunucudan hata mesajı geldi
  char setupErr[300] = "";
  int unknownLogged = 0;

  const char *voiceOv = nullptr;       // kullanıcının seçtiği ses tonu (yoksa config.h'deki GPTLIVE_VOICE)
  const char *voiceName() const { return voiceOv && *voiceOv ? voiceOv : GPTLIVE_VOICE; }
  // 2.9.35: model seçimi ve yedeği. Sunucu seçili modeli reddederse modelYedek açılır ve oturum
  // GPTLIVE_MODEL_YEDEK ile yeniden açılır (yeniden başlatana ya da linkSetModel'e kadar).
  const char *modelOv = nullptr;
  bool modelYedek = false;
  const char *modelName() const {
    if (modelYedek) return GPTLIVE_MODEL_YEDEK;
    return modelOv && *modelOv ? modelOv : GPTLIVE_MODEL;
  }
  // 2.9.35: speech_eagerness (gpt-live-1.2). Sunucu reddederse eagerOff: sonraki kurulumlar onsuz.
  const char *eagerOv = nullptr;
  bool eagerOff = false;
  const char *eagerName() const {
    if (eagerOff) return "";
    return eagerOv ? eagerOv : GPTLIVE_SPEECH_EAGERNESS;
  }
  Endpoint endpoint() const {
    return Endpoint{OPENAI_HOST, OPENAI_PORT, modelName(), voiceName(), OPENAI_API_KEY, "OPENAI_API_KEY"};
  }

  // Sağlayıcı etiketiyle kayıt satırı: "[gptlive] ..."
  void tagLine(const char *fmt, ...) {
    char b[560];
    int n = snprintf(b, sizeof(b), "[%s] ", P->name);
    va_list a;
    va_start(a, fmt);
    int m = vsnprintf(b + n, sizeof(b) - 1 - (size_t)n, fmt, a);
    va_end(a);
    satirYaz(b, sizeof(b), n + (m < 0 ? 0 : m));
  }
  char *sysText = nullptr;
  char *backendBuf = nullptr;

  volatile LinkState state = LINK_IDLE;
  volatile bool netUp = false, verbose = false;   // verbose: ayrıntılı kayıt
  volatile bool reqWake = false, reqSleep = false, reqInterrupt = false, reqSay = false;
  char sayBuf[200] = "";
  char pendingText[200] = "";

  // bağlanma
  enum : uint8_t { PH_OPEN, PH_SETUP };
  uint8_t phase = PH_OPEN;
  int level = 0, attempts = 0;
  bool setupOk = false, resuming = false;
  uint32_t setupDeadline = 0, retryAt = 0;

  // konuşma
  bool genDone = true, dropTurn = false;
  uint32_t micOpenAt = 0, idleDeadline = 0, quietDeadline = 0, armedAt = 0;
  uint32_t lastAudioAt = 0, lastTxAt = 0, thinkSince = 0, dropSince = 0, stableSince = 0;
  uint32_t konusmaBasAt = 0, novaSonAt = 0;     // konuşmanın başı (yenilemede korunur), Nova'nın son cevabı (2.9.40: ücret sınırı)
  // gecikme ölçümü: yerelde son ses, yazılı sorunun gidişi
  uint32_t localSpeechAt = 0, askedAt = 0;
  // Kısa kapanış (2.7.1): Nova'nın cevabı soruyla bitmediyse ve kullanıcı birkaç saniye konuşmazsa oturum kapanır.
  // shortDeadline 0 = kapalı; localLoudAt: mikrofonda son yüksek ses (konuşmaya başlamış olabilir, yazısı gelmedi)
  uint32_t shortDeadline = 0, localLoudAt = 0;
  uint32_t turnAudioBytes = 0;
  int reconnects = 0;

  bool voiceOff = false;                // sunucu ses adını reddettiyse varsayılan sesle devam
  bool blocked = false;
  // Nova'nın yazısı sesle birlikte gelir ama ses gerçek zamandan hızlı iner;
  // ekrandaki yazı çalınan sese göre açılsın diye parçalar sıraya konur.
  struct Caption { uint32_t atMs; char text[92]; };
  static const int CAP_N = 96;
  Caption *caps = nullptr;             // CAP_N kayıt, PSRAM'de (linkBegin)
  int capHead = 0, capTail = 0;

  // sayaçlar
  uint32_t turns = 0, sentFrames = 0, backpressure = 0;

  // Serial'e tam cümle yazmak için biriktirilen yazı
  char (*lineBuf)[640] = nullptr;      // [2]: 0 = nova, 1 = sen; iki konuşanın yazısı ayrı birikir (PSRAM'de)
  uint32_t lineAt[2] = {0, 0};         // o konuşandan son yazı parçasının geldiği an

  // ---- Aynı anda dinleyip konuşan sağlayıcı (GPT-Live) için
  uint32_t tailSilentBytes = 0;        // son sesli parçadan sonra hoparlöre yazılan sessizlik
  uint32_t rxLoudAt = 0;               // son sesli parçanın geldiği an (atılan tur dahil)
  // Ses akışının kendisi (sessiz parçalar dahil): GPT-Live 100 ms'de bir parça yollar. Hoparlör boşaldığında
  // akışta uzun bir boşluk varsa ses ağdan geç gelmiştir; yoksa model duraksamıştır (sessizlik yollamıştır).
  uint32_t rxPrevAt = 0, turnMaxGap = 0;
  uint32_t silentFrames = 0;           // mikrofon kapalıyken gönderilen sessizlik çerçeveleri
  uint32_t speakSilentSkip = 0;        // konuşma sırasında seyreltilen sıfır çerçevesi sayacı
  uint32_t speakUnderruns = 0;         // konuşma başlarken hoparlörün "ses yetişmedi" sayacı
  uint32_t netLate = 0, modelPauses = 0;   // bu oturumda: ağdan geç gelen ses / modelin duraksaması
  uint32_t txPeakMax = 0, txLoudFrames = 0;  // son durum satırından beri modele giden en yüksek tepe, yüksek çerçeve sayısı
  uint32_t pingAt = 0;
  uint32_t lagSince = 0, lagArmAt = 0, lagRefreshAt = 0;   // ağ birikmesi (2.9.2)
  uint32_t lowRateUntil = 0;           // kötü ağ kipi bu ana kadar sürer (2.9.8; 0 = yok)
  int lagRefreshes = 0;
  // Ön tampon bu oturumda uyarlanır: cevabın ortasında ses ağdan geç gelip hoparlör beklediyse büyütülür
  int prebufMs = GPTLIVE_PREBUF_MS, prebufTaban = GPTLIVE_PREBUF_MS;
  int temizTur = 0;                    // son takılmadan beri takılmadan biten cevaplar
  uint32_t underrunSeen = 0;
  uint32_t speakAt = 0;                // bu cevabın ilk sesinin geldiği an
  uint32_t droppedSilentBytes = 0;     // model susarken gelen ve çalınmayan sessizlik
  // Gelen sesin "konuşma mı sessizlik mi" eşiği ve son birkaç saniyenin en yüksek seviyesi
  // (1,5 sn'lik iki pencere). Eşik, sunucu susarken hışırtı yolluyorsa çalışırken yükselir.
  uint32_t outSilenceRms = GPTLIVE_OUT_SILENCE_RMS;
  uint32_t winMax = 0, winPrevMax = 0, winAt = 0, silentMaxRms = 0;
  // Cevap sürüyor sayılıyor ama hoparlör sustu (cümle arası duraklama ya da cevabın sonu): mikrofon
  // açıktır. Ses yeniden gelirse kapanır; GPTLIVE_ANSWER_END_MS boyunca gelmezse cevap biter.
  bool spkQuiet = false;
  bool userCutPause = false;           // duraklamada kullanıcı konuştu: cevap bitmiş sayılacak
  bool userTurnOpen = false;           // kullanıcıdan yazı geldi; durunca ekran "düşünüyor"a geçer
  bool inUserBracket = false;          // döküm modelinin "[sniff]", "[breath]" etiketi sürüyor mu
  uint32_t backendAt = 0;              // arka modele sorunun devredildiği an (süresini yazmak için)

  // ---- Cihaz araçları: arka modelin çağrıları sırayla yürütülür (mesaj işlenirken değil, döngüde)
  struct ToolCall { char id[72]; char name[40]; char args[768]; };
  ToolCall *toolQ = nullptr;            // TOOLQ_N kayıt, PSRAM'de
  char *toolOut = nullptr;              // TOOL_OUT_CAP bayt, PSRAM'de
  int toolN = 0;
  uint32_t toolCalls = 0;
  // ---- Cihazdan Nova'ya not (zamanlayıcı çaldı gibi)
  volatile bool reqNote = false;
  char noteBuf[240] = "";
  char pendingNote[480] = "";          // 2.9.9: iki bildirim art arda gelirse ikisi de (inceleme B2)

  // ---- Uyandırma sözü: motor yalnızca uykudayken kurulu
  // ---- Araya girme (GPT-Live + yankı silme)
  volatile bool bargeIn = false;
  bool reqVoiceCut = false;            // Nova konuşurken kullanıcının sözü yazıya döküldü
  bool reqFastCut = false;             // 2.9.25: hibrit hızlı kesme (uzun net söz, dökümden önce)
  uint32_t fastCutMs = 0;
  uint32_t netEnCok = 0;               // 2.9.28: bu konuşmada hızlı kesme sayacının en yüksek değeri (kesme satırına)
  bool preSpeechUserText = false;      // konuşma başlamadan önce başlayan kullanıcı sözünün devamı mı
  uint32_t voiceCuts = 0;
  // 2.9.6: Nova konuşurken kullanıcının sözü geldi (üst üste konuşma). Cihaz kesmez; modelin ne kadar
  // sonra sustuğu ölçülüp kayda yazılır (WebRTC'de de aynı soru: model kendisi susuyor mu, ne kadar sürede).
  uint32_t overlapAt = 0;              // bu turda ilk üst üste sözün geldiği an (0 = yok)
  uint32_t overlapLoudAt = 0;          // o andan sonra gelen son sesli parça
  uint32_t overlaps = 0, overlapStops = 0;
  char ovText[128] = "";               // üst üste konuşmada kullanıcının söyledikleri (onay sesi mi, gerçek söz mü)
  sozkesme::SonSozler novaSoz;           // Nova'nın son kelimeleri (yankı koruması, 2.9.11)
  uint32_t yankilar = 0;                 // yankı yüzünden kesilmeyen üst üste söz
  bool ovYanki = false;                  // bu üst üste sözde yankı yazıldı mı
  uint32_t ovBekleAt = 0;                // 2.9.37: söz onaya dönüşebilir, devamı bekleniyor (son parçanın anı; 0 = yok)
  volatile bool kesmeModelde = GPTLIVE_KESME_MODELDE != 0;   // 2.9.37: susma kararı modelde (cihaz sesle kesmez)
  bool ovOnay = false;                   // bu üst üste sözde "onay sesi, kesilmedi" yazıldı mı (2.9.15)
  bool lateYazildi = false;              // bu turda "önceki sözün devamı" yazıldı mı (2.9.15)
  // Kapı izleme (2.9.15): Nova konuşurken modele ses giden kesintisiz aralık (çerçeve sayısı, tepe)
  uint32_t kapiCerceve = 0;
  int32_t kapiTepe = 0;
  // 2.9.19 ölçüm: araya girmenin zaman çizgisi ve döküm gecikmesi (sesin başlamasından ilk yazıya)
  uint32_t kapiZincirAt = 0, kapiSonAcikAt = 0;   // aralarında <= 300 ms boşluk olan kapı aralıklarının başı; son açık çerçeve
  uint32_t sesBasAt = 0, sesSonAt = 0;            // sessizlikten (>= 700 ms) sonraki ilk yüksek çerçeve; son yüksek çerçeve
  bool yaziBekliyor = false;                      // sesBasAt'tan beri yazı gelmedi
  // 2.9.23 ölçüm (inceleme D3 / D1): cevap gecikme kırılımı ([akış]) ve mikrofon kuyruğu taşması
  uint32_t turnRefAt = 0, turnFirstTextAt = 0, turnFirstAudioAt = 0;
  bool turnPlayLogged = false;
  uint32_t micDropBase = 0;
  uint32_t sonDokum = 0;                          // son ölçülen döküm gecikmesi (ms, 0 = yok)
  uint16_t dokum[48];                             // bu oturumdaki ölçümler
  uint8_t dokumN = 0;
  char etiket[24] = "", etiketSon[24] = "";       // dökümün ses etiketi ([laugh], [breath] ...)
  size_t etiketN = 0;
  uint32_t etiketSonAt = 0;
  uint32_t olaylar = 0;                  // kesme + yankı (teşhis kaydını o anda dondurmak için, nova_live.ino)
  size_t ovLen = 0;
  size_t ovYankiLen = 0;                 // ovText'in yankı çıkan baş kısmı: karar yalnızca ondan sonrasına bakar (2.9.39)
  // Geri alınabilir kesme (2.9.39): 0 değilse Nova'nın sesi bu andan beri bekletiliyor (durum LINK_SPEAK kalır)
  uint32_t tutAt = 0;
  uint32_t tutGeri = 0;                  // bu oturumda geri alınan kesme
  uint32_t yeniSesAt = 0;                // yazısız kesme geri alındıktan sonra gelen ses: yeni cevap olabilir (2.9.41)
  uint32_t hizliYasakAt = 0;             // yazısız hızlı kesmenin geri alındığı an: GPTLIVE_HIZLI_YASAK_MS hızlı kesme yok (2.9.41)
  bool duplexNow() const { return bargeIn && h.echoActive && h.echoActive(); }

  volatile bool wakeEnabled = true, reqWakeRearm = false, hold = false;
  Tasima *volatile reqTas = nullptr;
  volatile bool reqTasSet = false;
  volatile bool netBusy = false;        // cihaz başka bir şifreli bağlantı kuruyor (hava durumu): motor iç RAM'i boşaltsın
  bool wakeArmed = false;
  uint32_t wakeArmAt = 0, wakeHits = 0;

  // ---- Sesle oturum kapatma (bütün sağlayıcılar): kullanıcının son sözlerinin sadeleştirilmiş hali
  char byeTail[112] = "";
  uint32_t byeFedAt = 0, byeAt = 0;
  bool byePending = false;
  bool bitirmeSozu = false;   // 2.9.41: kullanıcının son sözünde bitirme isteği var (Nova'nın vedası ancak o zaman kapatır)
  // 2.9.36: son oturum vedayla kapandı ve kullanıcı o zamandan beri konuşmadı: yeni oturuma GPTLIVE_BYE_NOTE gider
  bool vedaliBitti = false;
  bool vedaNotuOff = false, usedVedaNotu = false;   // sunucu notu reddederse geçmiş notsuz gönderilir
  // "Bekle" (2.9.4): bu ana kadar kısa kapanış ve uyku sayacı işlemez (0: kapalı)
  uint32_t holdUntil = 0;
  bool closing = false;                // kapanış onayı bekleniyor: gelen ses ve yazı yok sayılır
  // Ücret bağlı kalınan süreyle işler: oturum süresi ve açılıştan beri toplam
  uint32_t sessStartAt = 0;
  uint32_t acilisAt = 0, kurulumAt = 0, baglantiMs = 0;   // açılış adımları (2.9.38, gecikme.h)
  bool sessOpen = false;
  bool sessUserSpoke = false;          // bu oturumda kullanıcıdan söz ya da yazılı soru geldi
  float bootSeconds = 0;
  // Oturum kapanınca geçmiş sunucuda kalmaz; son satırlar burada tutulur ve yeni oturuma yazı olarak verilir.
  struct Hist { uint32_t at; bool user; char text[GPTLIVE_HISTORY_TEXT]; };
  Hist *hist = nullptr;
  int histN = 0;
  bool historyOff = false, usedHistory = false;
  uint32_t sadeAt = 0;                 // ayar basamağının indiği an: SADE_SURE_MS sonra tam ayar yeniden denenir (2.9.39)
  int kurulumKopma = 0;                // kurulum sürerken art arda kopan bağlantı
  uint32_t netYokAt = 0;               // bağlanırken WiFi'nin yok olduğu an
  uint32_t kapandiAt = 0;              // sunucu oturumu kendisi kapattı
  int usedHistoryN = 0;

  uint32_t now() { return h.nowMs(); }
  static bool after(uint32_t nowMs, uint32_t deadline) { return (int32_t)(nowMs - deadline) >= 0; }
  // t anından bu yana geçen süre. t "şimdi"den sonraysa (aynı turda güncellendiyse) 0 döner.
  static uint32_t since(uint32_t nowMs, uint32_t t) { int32_t d = (int32_t)(nowMs - t); return d < 0 ? 0 : (uint32_t)d; }

  // ---------------------------------------------------------------- yazı
  uint32_t turnAudioMs() const { return (uint32_t)((uint64_t)turnAudioBytes * 1000 / (2 * SPK_RATE)); }
  uint32_t playedMs() { uint32_t tot = turnAudioMs(), buf = spkBufferedMs(); return tot > buf ? tot - buf : 0; }

  void queueCaption(const char *text) {
    size_t len = strlen(text);
    while (len) {
      int next = (capHead + 1) % CAP_N;
      if (next == capTail) { showCaptions(true); next = (capHead + 1) % CAP_N; }   // kuyruk doldu: bekleyenleri göster
      Caption &c = caps[capHead];
      c.atMs = turnAudioMs();
      size_t take = len < sizeof(c.text) - 1 ? len : sizeof(c.text) - 1;
      while (take < len && take > 1 && ((uint8_t)text[take] & 0xC0) == 0x80) take--;   // UTF-8 harfi ortadan bölme
      memcpy(c.text, text, take);
      c.text[take] = 0;
      capHead = next;
      text += take;
      len -= take;
    }
  }
  void showCaptions(bool all) {
    uint32_t p = all ? 0xFFFFFFFFu : playedMs();
    while (capTail != capHead && caps[capTail].atMs <= p) {
      uiText("nova", caps[capTail].text, false);
      capTail = (capTail + 1) % CAP_N;
    }
  }
  void dropCaptions() { capTail = capHead; }

  // ---- Geri alınabilir kesme (2.9.39)
  const char *kararMetni() const { return ovText + (ovText[ovYankiLen] == ' ' || !ovText[ovYankiLen] ? ovYankiLen : 0); }   // hepsi yankıysa boş
  // Kesmeyi kesinleştirir: bekletilen ses atılır, dinlemeye geçilir. surer: model hâlâ konuşuyor, kalanı da atılsın.
  void kes(uint32_t n, bool surer) {
    if (tutAt) spkFlush(); else spkSoftFlush(BARGE_FADE_MS);
    tutAt = 0;
    atilaniAyir();
    dropCaptions();
    turnRefAt = turnFirstTextAt = turnFirstAudioAt = 0;
    turnPlayLogged = false;
    ovBekleAt = 0;
    if (surer) { dropTurn = true; dropSince = n; }
    genDone = true;
    flushLine(false);
    enterListen(false);
  }
  // Ses bekletilirken her adımda: model sustuysa kesme doğruydu; model sürdürüyor ve kullanıcı susuyorsa geri alınır.
  void tutAdim(uint32_t n) {
    uint32_t gecen = since(n, tutAt);
    if (since(n, rxLoudAt) > GPTLIVE_END_GAP_MS) {
      // 2.9.41: yazısı gelmemiş hızlı kesmede modelin susması kanıt değil: cümlesini zaten bitirmiş olabilir (28 Aralık:
      // 144 ve 161 sn, son kelimeler atıldı). Hoparlör susup yankı bitince mikrofon da sessizse kesme geri alınır.
      if (!kararMetni()[0] && spkBufferedMs() && (endsSentence(lineBuf[0]) || endsWithQuestion(lineBuf[0])) && gecen < GPTLIVE_TUT_EN_COK_MS) {
        bool sesVar = localLoudAt && since(n, localLoudAt) <= 250;      // mikrofonda ses sürüyorsa yazısı beklenir
        if (gecen >= GPTLIVE_TUT_YANKI_MS && !sesVar) tutSurdur(n, "söz gelmedi, model cümlesini bitirmişti");
        return;
      }
      logLine("[kesme] model de sustu (%u ms): kesme kesinleşti", (unsigned)gecen);
      reportOverlap();
      kes(n, false);
      return;
    }
    if (gecen > GPTLIVE_TUT_EN_COK_MS) {
      logLine("[kesme] %u ms beklendi, sen hâlâ konuşuyorsun: kesme kesinleşti", (unsigned)gecen);
      kes(n, true);
      return;
    }
    bool susuyor = (!localLoudAt || since(n, localLoudAt) > 500) && (!lineAt[1] || since(n, lineAt[1]) > 600);
    if (gecen >= GPTLIVE_GERI_AL_MS && susuyor) tutSurdur(n, "model konuşmayı sürdürdü");
  }
  void tutSurdur(uint32_t n, const char *neden) {
    logLine("[kesme] geri alındı: %s, Nova %u ms sonra kaldığı yerden devam ediyor (söz: \"%s\")", neden,
            (unsigned)since(n, tutAt), kararMetni());
    if (!kararMetni()[0]) hizliYasakAt = n | 1;       // yankıyı söz sandı: bir süre yalnızca yazı keser (2.9.41)
    tutAt = 0;
    tutGeri++;
    overlapAt = overlapLoudAt = 0;
    ovBekleAt = 0;
    userTurnOpen = false;
    preSpeechUserText = false;
    speakAt = n - GPTLIVE_BARGE_GUARD_MS - 1;       // yeni bir cevap değil: ilk an koruması yeniden başlamasın
    spkResume();
  }

  // Söz kesilince (2.9.15): sesi henüz çalınmamış altyazılar hiç duyulmadı. Bunlar Nova'nın satırından
  // ayrılır (satır, geçmiş ve notlar yalnızca duyulanı taşır) ve kayda ayrı yazılır.
  void atilaniAyir() {
    char at[640];
    size_t k = 0;
    for (int i = capTail; i != capHead; i = (i + 1) % CAP_N) {
      size_t l = strlen(caps[i].text);
      if (k + l >= sizeof(at)) break;
      memcpy(at + k, caps[i].text, l);
      k += l;
    }
    at[k] = 0;
    const char *g = at;
    while (*g == ' ') g++;
    if (!*g) return;
    char *l = lineBuf[0];
    size_t ll = strlen(l), gk = strlen(g);
    if (ll >= k && memcmp(l + ll - k, at, k) == 0) l[ll - k] = 0;
    else if (ll >= gk && memcmp(l + ll - gk, g, gk) == 0) l[ll - gk] = 0;
    ll = strlen(l);
    while (ll && l[ll - 1] == ' ') l[--ll] = 0;
    logLine("[nova]  çalınmadan atıldı (duyulmadı): \"%s\"", g);
  }

  // Nova konuşurken modele giden sesin kesintisiz aralıkları (2.9.15): yankı mı, gerçekten sen mi,
  // zamanıyla [sen] / [nova] satırlarının yanında görünsün. Tek çerçevelik (80 ms) kıpırtılar yazılmaz.
  void kapiIzle(int32_t peak) {
    if (peak > 0) {
      uint32_t t = now();
      if (!kapiCerceve && (!kapiSonAcikAt || since(t, kapiSonAcikAt) > 300)) kapiZincirAt = t;
      kapiSonAcikAt = t;
      kapiCerceve++;
      if (peak > kapiTepe) kapiTepe = peak;
    } else {
      kapiKapat();
    }
  }
  // 2.9.19: kesme anına göre geriye: modele ses gitmeye başladı (kapı, <= 300 ms boşluklar birleşik), yankı
  // silmenin "net söz" dediği an, ilk yazı. "döküm" bu sözün sesinin başlamasından ilk kelimesine geçen süre.
  void kesmeCizgisi(uint32_t n) {
    char a[40], b[40], c[40], d[40];
    if (kapiZincirAt && kapiSonAcikAt && since(n, kapiSonAcikAt) < 1000) snprintf(a, sizeof(a), "-%u ms", (unsigned)since(n, kapiZincirAt));
    else snprintf(a, sizeof(a), "kapı kapalı");
    uint32_t na = echoNetSince();
    if (na && (int32_t)(na - kapiZincirAt) >= -300 && since(n, na) < 15000) snprintf(b, sizeof(b), "-%u ms", (unsigned)since(n, na));
    else snprintf(b, sizeof(b), "yok");
    snprintf(c, sizeof(c), overlapAt ? "-%u ms" : "şimdi", (unsigned)(overlapAt ? since(n, overlapAt) : 0));
    if (sonDokum) snprintf(d, sizeof(d), "%u ms", (unsigned)sonDokum);
    else snprintf(d, sizeof(d), "ölçülemedi");
    logLine("[kesme] kesme anına göre: modele ses gitmeye başladı %s, net söz %s, ilk yazı %s | bu sözün dökümü %s", a, b, c, d);
  }
  void kapiKapat() {
    if (kapiCerceve >= (verbose ? 2 : 6))         // normalde yalnızca ~0,5 sn'den uzunu
      logLine("[kapı] Nova konuşurken modele ses gitti: %u ms (tepe %d)", (unsigned)(kapiCerceve * MIC_FRAME_SAMPLES / 16), (int)kapiTepe);
    kapiCerceve = 0;
    kapiTepe = 0;
  }

  // ---------------------------------------------------------------- sesle oturum kapatma
  // Bir UTF-8 harfini karşılaştırma için sadeleştirir: küçük harf, Türkçe harfler yalın karşılığına
  // (ı İ -> i, ş -> s, ğ -> g, ü -> u, ö -> o, ç -> c); harf ve rakam dışındaki her şey boşluk.
  static char foldChar(const char *&p) {
    uint8_t c = (uint8_t)*p++;
    if (c < 0x80) {
      if (c >= 'A' && c <= 'Z') return (char)(c + 32);
      if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) return (char)c;
      return ' ';
    }
    uint8_t d = (uint8_t)*p;
    if ((c & 0xE0) == 0xC0 && (d & 0xC0) == 0x80) {
      p++;
      uint16_t cp = (uint16_t)(((c & 0x1F) << 6) | (d & 0x3F));
      switch (cp) {
        case 0xC7: case 0xE7: return 'c';
        case 0xD6: case 0xF6: return 'o';
        case 0xDC: case 0xFC: case 0xDB: case 0xFB: return 'u';
        case 0xC2: case 0xE2: return 'a';
        case 0xCE: case 0xEE: case 0x130: case 0x131: return 'i';
        case 0x11E: case 0x11F: return 'g';
        case 0x15E: case 0x15F: return 's';
      }
      return ' ';
    }
    while (((uint8_t)*p & 0xC0) == 0x80) p++;      // daha uzun diziler: atla
    return ' ';
  }
  // text içinde, kelime başında başlayan son phrase'i bulur
  static const char *findPhrase(const char *text, const char *phrase) {
    const char *hit = nullptr;
    size_t n = strlen(phrase);
    for (const char *q = text; (q = strstr(q, phrase)) != nullptr; q += n)
      if (q == text || q[-1] == ' ') hit = q;
    return hit;
  }
  // Tam kelime eşleşmesi: öncesi ve sonrası boşluk ya da metnin ucu ("bekle" tutar, "beklemek" tutmaz)
  static const char *findWord(const char *text, const char *phrase) {
    size_t n = strlen(phrase);
    for (const char *q = text; (q = strstr(q, phrase)) != nullptr; q++)
      if ((q == text || q[-1] == ' ') && (q[n] == 0 || q[n] == ' ')) return q;
    return nullptr;
  }
  // 2.9.34: test kipinde oturumu yalnızca test kapatır (kısa kapanış, uyku ve sessizlik sayaçları işlemez)
  bool holding(uint32_t n) const { return testNow() || (holdUntil && !after(n, holdUntil)); }
  bool testNow() const { return h.testKipi && h.testKipi(); }
  void testOlay(int o, uint32_t d = 0, const char *y = nullptr) { if (h.testOlay) h.testOlay(o, d, y); }
  static int countWords(const char *t) {
    int w = 0;
    bool in = false;
    for (; *t; t++) {
      if (*t != ' ' && !in) { in = true; w++; }
      else if (*t == ' ') in = false;
    }
    return w;
  }
  static bool bitirmekIstiyor(const char *soz) {
    static const char *const KOK[] = {NOVA_BYE_KOKLER};
    static const char *const KELIME[] = {NOVA_BYE_KELIMELER};
    for (const char *k : KOK) if (findPhrase(soz, k)) return true;
    for (const char *k : KELIME) if (findWord(soz, k)) return true;
    return false;
  }
  // Kullanıcının sözünün yeni parçası geldi: son sözlerin sadeleştirilmiş halini güncelle, veda var mı bak.
  // yanki: Nova'nın kendi sözü gibi duruyor; saklanır (gerçek sözün ilk parçası olabilir) ama tek başına karar verdirmez (2.9.40)
  void byeFeed(const char *text, bool yanki) {
    uint32_t n = now();
    size_t len = strlen(byeTail);
    if (len && since(n, byeFedAt) > 6000) { byeTail[0] = 0; len = 0; }      // eski söz: yeni cümle
    byeFedAt = n;
    for (const char *p = text; *p;) {
      char c = foldChar(p);
      if (c == ' ' && (len == 0 || byeTail[len - 1] == ' ')) continue;
      if (len >= sizeof(byeTail) - 1) { memmove(byeTail, byeTail + 40, len - 40 + 1); len -= 40; }
      byeTail[len++] = c;
      byeTail[len] = 0;
    }
    if (yanki) return;
    bitirmeSozu = bitirmekIstiyor(byeTail);
    static const char *const CMD[] = {HANGUP_COMMANDS};
    static const char *const BYE[] = {HANGUP_FAREWELLS};
    const char *hit = nullptr;
    for (size_t i = 0; i < sizeof(CMD) / sizeof(CMD[0]) && !hit; i++)
      if (findPhrase(byeTail, CMD[i])) hit = CMD[i];
    for (size_t i = 0; i < sizeof(BYE) / sizeof(BYE[0]) && !hit; i++) {
      // Veda, kısa bir sözün sonunda olmalı: ardından en çok bir kelime ("görüşürüz nova")
      const char *q = findPhrase(byeTail, BYE[i]);
      if (!q) continue;
      const char *after = q + strlen(BYE[i]);
      if ((*after == 0 || *after == ' ') && countWords(after) <= 1 && countWords(byeTail) <= 7) hit = BYE[i];
    }
    // Bekleme isteği; bekleme sürerken konuşuldukça süre uzar (kullanıcı başkasıyla konuşuyor olabilir)
    static const char *const HOLD[] = {HOLD_PHRASES};
    const char *wait = nullptr;
    for (size_t i = 0; i < sizeof(HOLD) / sizeof(HOLD[0]) && !wait; i++)
      if (findWord(byeTail, HOLD[i])) wait = HOLD[i];
    if (wait && !holding(n))
      logLine("[bağ] bekleme istendi (\"%s\"): kimse konuşmasa da oturum %u sn açık kalacak", wait,
              (unsigned)(LINK_HOLD_MS / 1000));
    if (wait || holding(n)) holdUntil = (n + LINK_HOLD_MS) | 1;
    if (hit) {
      byeAt = n;
      if (!byePending) {
        byePending = true;
        logLine("[bağ] veda algılandı (\"%s\"): Nova'nın cevabı bitince oturum kapanacak", hit);
      }
    } else if (byePending) {
      byePending = false;
      logLine("[bağ] veda sayılmadı: söz devam etti");
    }
  }
  void byeClose() {
    tagLine("vedalaşıldı, oturum kapatıldı. %s", wakeHint());
    toIdle();
    vedaliBitti = true;                   // toIdle bekleyen satırları geçmişe yazdıktan sonra
  }
  const char *wakeHint() const {
    return wakeEnabled && h.wakeArm ? "Uyandırmak için \"Hey Nova\" de ya da BOOT'a bas." : "Uyandırmak için BOOT'a bas.";
  }
  // Nova vedalaştı mı: kısa bir cevap vedayı içeriyorsa ("Tabii, görüşürüz.") ya da cevap, uzunluğu ne olursa
  // olsun vedayla bitiyorsa ("Rica ederim, iyi uykular. Görüşürüz."; ardından en çok bir kelime: "görüşürüz" + ad).
  // 2.7.1: kullanıcı teşekkür edip konuyu kapatınca Nova kısa bir karşılık verip "Görüşürüz." diyor.
  static bool novaSaidBye(const char *text) {
    char f[200];
    size_t len = 0;
    bool kesildi = false;
    const char *p = text;
    while (*p) {
      char c = foldChar(p);
      if (c == ' ' && (len == 0 || f[len - 1] == ' ')) continue;
      if (len >= sizeof(f) - 1) { memmove(f, f + 60, len - 60); len -= 60; kesildi = true; }   // yalnızca son kısım
      f[len++] = c;
    }
    while (len && f[len - 1] == ' ') len--;
    f[len] = 0;
    if (!len) return false;
    bool kisa = !kesildi && countWords(f) <= NOVA_BYE_MAX_WORDS;
    static const char *const BYE[] = {NOVA_FAREWELLS};
    for (size_t i = 0; i < sizeof(BYE) / sizeof(BYE[0]); i++) {
      const char *q = findPhrase(f, BYE[i]);
      if (!q) continue;
      const char *after = q + strlen(BYE[i]);
      if (*after != 0 && *after != ' ') continue;
      if (kisa || countWords(after) <= 1) return true;
    }
    return false;
  }

  void flushLine(bool user) {
    char *l = lineBuf[user ? 1 : 0];
    if (!l[0]) return;
    logLine("%s %s", user ? "[sen] " : "[nova]", l);
    if (user) sessUserSpoke = true;
    histAdd(user, l);
    if (user && h.heard) h.heard(l);
    if (h.line) h.line(user, l);
    l[0] = 0;
  }

  // ---------------------------------------------------------------- konuşma geçmişi (GPT-Live)
  void histAdd(bool user, const char *text) {
    if (!hist || !*text) return;
    if (user) vedaliBitti = false;
    uint32_t n = now();
    const size_t cap = sizeof(hist[0].text);
    size_t add = strlen(text);
    if (histN && hist[histN - 1].user == user && since(n, hist[histN - 1].at) < 20000) {
      // Aynı konuşanın art arda gelen satırları tek kayıtta birleşir
      Hist &e = hist[histN - 1];
      size_t len = strlen(e.text);
      if (len + 1 + add < cap) {
        e.text[len] = ' ';
        memcpy(e.text + len + 1, text, add + 1);
        e.at = n;
        return;
      }
    }
    if (histN == GPTLIVE_HISTORY_LINES) {
      memmove(hist, hist + 1, (size_t)(GPTLIVE_HISTORY_LINES - 1) * sizeof(Hist));
      histN--;
    }
    Hist &e = hist[histN++];
    e.at = n;
    e.user = user;
    if (add >= cap) {
      add = cap - 1;
      while (add > 1 && ((uint8_t)text[add] & 0xC0) == 0x80) add--;      // UTF-8 harfi ortadan bölme
    }
    memcpy(e.text, text, add);
    e.text[add] = 0;
  }
  // Eskimiş satırları atar; kalanları ModelConfig'e verilecek biçimde dizer. Satır sayısını döner.
  int histCollect(ChatLine *out) {
    if (!hist) return 0;
    uint32_t n = now();
    int drop = 0;
    while (drop < histN && since(n, hist[drop].at) > GPTLIVE_HISTORY_MAX_AGE_MS) drop++;
    if (drop) {
      memmove(hist, hist + drop, (size_t)(histN - drop) * sizeof(Hist));
      histN -= drop;
    }
    for (int i = 0; i < histN; i++) { out[i].user = hist[i].user; out[i].text = hist[i].text; }
    return histN;
  }

  // ---------------------------------------------------------------- ücretlendirilen süre (GPT-Live)
  void accountSession(float serverSeconds, const char *how) {
    if (!sessOpen) return;
    sessOpen = false;
    float sec = serverSeconds > 0 ? serverSeconds : since(now(), sessStartAt) / 1000.0f;
    bootSeconds += sec;
    tagLine("oturum %s: %.0f sn bağlı kalındı%s. Açılıştan beri %.1f dk, ses ücreti yaklaşık %.2f $ (arka model ayrıca).",
            how, sec, serverSeconds > 0 ? "" : " (cihazın ölçümü)", bootSeconds / 60.0f,
            bootSeconds / 60.0f * GPTLIVE_USD_PER_MIN);
    if (h.usage) h.usage(sec, sessUserSpoke);
    dokumOzet();
  }
  // 2.9.19: oturumdaki döküm gecikmeleri. Araya girmenin alt sınırı bu: cihaz kelimenin yazısını bekliyor.
  void dokumOzet() {
    if (!dokumN) return;
    uint16_t s[48];
    memcpy(s, dokum, dokumN * sizeof(uint16_t));
    for (int i = 1; i < dokumN; i++)
      for (int j = i; j > 0 && s[j - 1] > s[j]; j--) { uint16_t x = s[j]; s[j] = s[j - 1]; s[j - 1] = x; }
    logLine("[ölçüm] döküm gecikmesi (sesin başlamasından ilk yazıya, %u söz): ortanca %u ms, en az %u, %%90 %u, en çok %u",
            (unsigned)dokumN, s[dokumN / 2], s[0], s[(dokumN * 9) / 10 < dokumN ? (dokumN * 9) / 10 : dokumN - 1], s[dokumN - 1]);
    // Tek tek değerler (geliş sırasıyla): kayıt çözümleyicisi bunlardan dağılım eğrisi çiziyor
    char v[320];
    size_t k = 0;
    for (int i = 0; i < dokumN && k + 7 < sizeof(v); i++) k += snprintf(v + k, sizeof(v) - k, " %u", dokum[i]);
    logLine("[ölçüm] döküm değerleri (ms):%s", v);
    dokumN = 0;
  }
  void etiketBitti(uint32_t n) {
    etiket[etiketN] = 0;
    if (etiketN && (strcmp(etiket, etiketSon) != 0 || since(n, etiketSonAt) > 3000)) {
      logLine("[döküm] ses etiketi: [%s]%s", etiket, state == LINK_SPEAK && !spkQuiet ? " (Nova konuşurken)" : "");
      memcpy(etiketSon, etiket, etiketN + 1);
    }
    if (etiketN) etiketSonAt = n;
    etiketN = 0;
  }

  // Bağlantıyı kapatır. Sağlayıcı kapanış isteği tanımlıyorsa (GPT-Live) önce onu yollar ve
  // onayı kısa süre bekler: süre ücreti sunucuda kesinleşsin ve Serial'e yazılabilsin.
  void closeSession() {
    if (P->buildClose && tas->acik() && sessOpen) {
      size_t len = P->buildClose(tas->txTampon(), tas->txKap());
      if (len && tas->olayGonder(len)) {
        closing = true;
        uint32_t t0 = now();
        while (closing && tas->acik() && since(now(), t0) < 1500) {
          int r = tas->al();
          if (r == Tasima::KAPANDI) break;
          if (r == Tasima::OLAY) { P->handle((const char *)tas->gelen(), tas->gelenUzunluk(), *this); tas->birak(); }
          else if (r == Tasima::SES) tas->birak();     // kapanırken gelen ses çalınmaz
          else if (h.idle) h.idle();
        }
        closing = false;
      }
    }
    tas->kapat();
    accountSession(0, "kapandı (onay gelmedi)");
  }
  void flushLines() { flushLine(true); flushLine(false); }
  void addLine(bool user, const char *text) {
    // İki konuşanın yazısı iç içe gelir: her satır kendi bitişinde basılır
    char *l = lineBuf[user ? 1 : 0];
    const size_t cap = sizeof(lineBuf[0]);
    if (!l[0]) while (*text == ' ') text++;         // parçalar boşlukla başlar: satır başında gereksiz
    size_t len = strlen(l), n = strlen(text);
    if (len + n >= cap - 1) { flushLine(user); len = 0; }
    if (n >= cap - 1) n = cap - 2;
    memcpy(l + len, text, n);
    l[len + n] = 0;
  }

  // ---------------------------------------------------------------- durum geçişleri
  // Bağlantıya ait her şey: hem uykuya geçerken hem bağlantı yenilenirken sıfırlanır (2.9.39). Eskiden yenilemede bir
  // kısmı kalıyordu: arka model işi (oturum 25 yerine 60 sn açık kalıyordu), araç çağrısı, yarım kesme.
  void baglantiSifirla() {
    dropCaptions();                       // kopan cevabın çalınmamış altyazısı yeni cevabınkini bekletmesin (2.9.40)
    if (tutAt) spkFlush();
    tutAt = 0;
    hizliYasakAt = 0;
    dropTurn = false;
    toolN = 0;
    spkQuiet = false;
    userTurnOpen = false;
    inUserBracket = false;
    backendAt = 0;
    reqVoiceCut = false;
    reqFastCut = false;
    fastCutMs = 0;
    ovBekleAt = 0;
    ovLen = ovYankiLen = 0;
    ovText[0] = 0;
    preSpeechUserText = false;
    overlapAt = overlapLoudAt = 0;
    turnRefAt = turnFirstTextAt = turnFirstAudioAt = 0;
    turnPlayLogged = false;
    kapandiAt = 0;
  }

  void toIdle() {
    if (state != LINK_IDLE) testOlay(TO_KAPANDI);
    flushLines();
    dropCaptions();
    closeSession();
    state = LINK_IDLE;
    onBirak();
    reqWake = false;
    reqSleep = false;
    reqInterrupt = false;
    baglantiSifirla();
    pendingText[0] = 0;
    pendingNote[0] = 0;
    byePending = bitirmeSozu = false;
    byeTail[0] = 0;
    holdUntil = 0;
    if (h.echoCancel) h.echoCancel(false);   // yankı silme yalnızca oturumda (iç RAM uyandırma motoruna kalsın)
    spkSetBoostDb(SPK_BOOST_DB);          // açılış sesi ve testler varsayılan kazançla çalar
    wakeArmAt = now() + WAKE_HOLDOFF_MS;  // Nova'nın son sözünün yankısı sönsün
  }

  void fatal(const char *why) {
    tagLine("HATA: %s", why);
    char b[220];
    snprintf(b, sizeof(b), UI_TR("Hata: %s", "Error: %s"), why);
    uiText("nova", b, true);
    spkFlush();
    toIdle();
  }

  void beginConnect(bool resume) {
    // 2.9.40: ön kayıt giderken kopan bağlantı. Söz yenisine baştan gider (halkadaki gönderilmiş çerçeveler hâlâ duruyor);
    // Nova cevaba başladıysa yalnız kalanı.
    const bool onSurer = resume && onBosalt && micOk && !testNow();
    const int onGeri = state == LINK_SPEAK ? 0 : onCikan < ON_N - onSay ? onCikan : ON_N - onSay;
    attempts = 0;
    phase = PH_OPEN;
    retryAt = now();
    acilisAt = retryAt;
    resuming = resume;
    state = LINK_CONNECTING;
    tas->rttSifirla();                    // önceki bağlantının ölçümü yeni bağlantıyı yenilemesin
    lagSince = 0;
    micDropBase = micDropCount();
    baglantiSifirla();
    kurulumKopma = 0;
    netYokAt = 0;
    // Sade ayara bir ağ kopması ya da geçici bir sunucu hatası yüzünden inilmiş olabilir: bir süre sonra tam ayar denenir.
    // Test kipinde her yol tam ayarla başlar (22 Aralık: G.711 reddinden sonra Opus basamak 3'te ölçülmüştü).
    if (!resume && (testNow() || (sadeAt && since(now(), sadeAt) > SADE_SURE_MS))) {
      if (level || historyOff || vedaNotuOff) tagLine("tam ayar yeniden deneniyor");
      level = 0;
      historyOff = vedaNotuOff = false;
      sadeAt = 0;
    }
    if (onSurer) {
      onBas = (onBas - onGeri + ON_N) % ON_N;
      onSay += onGeri;
      onBosalt = false;
    } else {
      onBirak();
    }
    // Ön kayıt: sesle/düğmeyle uyanınca. Yazılı soru ve bildirimde ilk söz zaten belli; test kipinde mikrofon yok.
    if (!resume && ON_KAYIT_MS > 0 && onBuf && micOk && !pendingText[0] && !pendingNote[0] && !testNow()) {
      onTopla = true;
      micDerinKuyruk(true);
      // Uyanma sesi: "seni duydum, konuşabilirsin". Yankısı mikrofona da girer: o kadar çerçeve söz sayılmaz.
      uint32_t ms = h.wakeChime ? h.wakeChime() : 0;
      int c = ms ? (int)((ms + ON_KAYIT_SES_PAY_MS + CERCEVE_MS - 1) / CERCEVE_MS) : 0;
      onSayma = c > ON_KAYIT_KUYRUK ? c : ON_KAYIT_KUYRUK;
    } else if (resume && ON_KAYIT_MS > 0 && onBuf && micOk && !testNow()) {
      // 2.9.39: bağlantı yenilenirken söylenen de kaybolmasın. Kuyrukta gönderilememiş söz de olabilir.
      onTopla = true;
      micDerinKuyruk(true);
      onSayma = 0;
    }
    if (!resume) {
      konusmaBasAt = novaSonAt = now();
      uiClearText(); reconnects = 0; micWarned = false; lagRefreshes = 0; lagRefreshAt = 0;
      outSilenceRms = GPTLIVE_OUT_SILENCE_RMS;   // 2.9.9: yükseltilen sessizlik eşiği yeni oturumda sıfırlanır (D5)
      // Yeni oturum: kötü ağ kipi süresi dolduysa ses yeniden tam kaliteye döner
      if (P->setLowRate && P->lowRate && testNow()) {
        if (P->lowRate()) P->setLowRate(false);   // 2.9.34: test kipinde biçim sabit (seçilen yol)
      } else if (P->setLowRate && P->lowRate) {
        bool low = lowRateUntil && !after(now(), lowRateUntil);
        if (!low) lowRateUntil = 0;
        if (P->lowRate() != low) {
          P->setLowRate(low);
          logLine(low ? "[bağ] kötü ağ kipi sürüyor: Nova'nın sesi 16 kHz" : "[bağ] kötü ağ kipi bitti: Nova'nın sesi yeniden 24 kHz");
        }
      }
    }
  }

  void sendPendingText() {
    if (!pendingText[0] || !tas->acik()) return;
    bool sent = false;
    for (int part = 0; part < 4; part++) {
      size_t n = P->buildText(tas->txTampon(), tas->txKap(), pendingText, part);
      if (!n) break;
      if (!tas->olayGonder(n)) { sent = false; break; }
      sent = true;
    }
    if (sent) {
      logLine("[sen]  (yazılı) %s", pendingText);
      sessUserSpoke = true;
      uiText("user", pendingText, true);
      lastTxAt = askedAt = novaSonAt = now();
      armIdle(askedAt);
    }
    pendingText[0] = 0;
  }

  // Cihazdan not: model bunu kullanıcıya söyler (zamanlayıcı çaldı gibi)
  void sendPendingNote() {
    if (!pendingNote[0] || !tas->acik()) return;
    if (!P->buildNote) { pendingNote[0] = 0; return; }
    size_t len = P->buildNote(tas->txTampon(), tas->txKap(), pendingNote);
    if (len && !tas->olayGonder(len)) return;     // gitmedi: not durur, yenilenen bağlantıda gider (2.9.40)
    if (len) {
      logLine("[bildirim] %s", pendingNote);
      sessUserSpoke = true;               // cihazın açtığı oturum: yanlış uyanma sayılmasın
      lastTxAt = now();
      armIdle(lastTxAt);
    }
    pendingNote[0] = 0;
  }

  void onToolCall(const char *callId, const char *name, const char *args) override {
    if (closing || !toolQ) return;
    if (toolN >= TOOLQ_N) { tagLine("araç çağrısı sığmadı, atlandı: %s", name); return; }
    ToolCall &c = toolQ[toolN++];
    strncpy(c.id, callId, sizeof(c.id) - 1);
    c.id[sizeof(c.id) - 1] = 0;
    strncpy(c.name, name, sizeof(c.name) - 1);
    c.name[sizeof(c.name) - 1] = 0;
    strncpy(c.args, args, sizeof(c.args) - 1);
    c.args[sizeof(c.args) - 1] = 0;
  }

  // Bekleyen araç çağrılarını yürütür, sonuçları yollar, sonra arka modeli bir kez devam ettirir.
  void runTools(uint32_t n) {
    char *result = toolOut;
    const size_t RES = TOOL_OUT_CAP;
    bool sentAny = false;
    for (int i = 0; i < toolN; i++) {
      ToolCall &c = toolQ[i];
      result[0] = 0;
      if (h.tool) h.tool(c.name, c.args, result, RES);
      else snprintf(result, RES, "Bu cihazda '%s' aracı yok.", c.name);
      if (!result[0]) snprintf(result, RES, "tamam");
      toolCalls++;
      logLine("[araç] %s %s -> %s", c.name, c.args, result);
      if (!P->buildToolResult || !tas->acik()) continue;
      size_t len = P->buildToolResult(tas->txTampon(), tas->txKap(), c.id, result);
      if (len && tas->olayGonder(len)) sentAny = true;
      else tagLine("araç sonucu gönderilemedi: %s", c.name);
    }
    toolN = 0;
    if (sentAny && P->buildContinue) {
      size_t len = P->buildContinue(tas->txTampon(), tas->txKap());
      if (len) tas->olayGonder(len);
    }
    lastTxAt = n;
    armIdle(n);                           // araç kullanımı da konuşmanın parçası: oturum açık kalsın
  }

  // Uyku sayaçlarını yeniden kurar. Yalnızca gerçek bir olayda çağrılır: oturumun açılması,
  // Nova'nın cevabının bitmesi, sunucunun konuşma algılaması, yazıya dökülen söz.
  void armIdle(uint32_t n) {
    armedAt = n;
    idleDeadline = n + LINK_IDLE_SLEEP_MS;
    quietDeadline = n + LINK_MAX_QUIET_MS;
    shortDeadline = 0;                    // gerçek bir olay (söz, araç, yeni cevap): kısa kapanış iptal
  }
  // Nova'nın cevabı soruyla mı bitti ("… kurayım mı?"): o zaman cevap beklenir, kısa kapanış olmaz
  static bool endsWithQuestion(const char *t) {
    size_t n = strlen(t);
    while (n && (t[n - 1] == ' ' || t[n - 1] == '"' || t[n - 1] == '\'' || t[n - 1] == ')' || t[n - 1] == '\n')) n--;
    return n && t[n - 1] == '?';
  }
  // Cümle bitmiş mi (". ! …" ile). Ses takılıp cevap yarıda "bitti" sayılınca ("…kendi") kısa kapanış kurulmaz.
  static bool endsSentence(const char *t) {
    size_t n = strlen(t);
    while (n && (t[n - 1] == ' ' || t[n - 1] == '"' || t[n - 1] == '\'' || t[n - 1] == ')' || t[n - 1] == '\n')) n--;
    if (!n) return false;
    if (t[n - 1] == '.' || t[n - 1] == '!') return true;
    return n >= 3 && (uint8_t)t[n - 3] == 0xE2 && (uint8_t)t[n - 2] == 0x80 && (uint8_t)t[n - 1] == 0xA6;   // …
  }

  // Yeni dinleme dönemi (oturum açıldı ya da Nova'nın sözü bitti)
  void enterListen(bool afterSpeech) {
    uint32_t n = now();
    kapiKapat();
    state = LINK_LISTEN;
    // Buraya gelindiğinde hoparlör zaten bir süredir susmuştur (bitiş, ses akışının durmasından anlaşılır)
    micOpenAt = n + (afterSpeech ? GPTLIVE_POST_SPEECH_GUARD_MS : 0);
    armIdle(n);
    sendPendingText();
  }

  // Cevabın gecikme kırılımı: son sesten yazıya, sese, hoparlöre
  void akisSatiri(uint32_t n, bool kesintisiz) {
    if (turnRefAt)                        // 2.9.38: panelin "Hız" sekmesi
      gecikme::cevap(n, turnFirstTextAt ? since(turnFirstTextAt, turnRefAt) : 0, since(turnFirstAudioAt, turnRefAt), since(n, turnRefAt));
    char on[48], yazi[40] = "", ek[32] = "";
    if (kesintisiz) snprintf(on, sizeof(on), "0 ms, kesintisiz devam");
    else snprintf(on, sizeof(on), "%u ms", (unsigned)since(n, turnFirstAudioAt));
    if (!turnRefAt) {
      logLine("[akış] cevap #%u: ilk sesten hoparlöre %u ms (ön tampon %s)", (unsigned)(turns + 1),
              (unsigned)since(n, turnFirstAudioAt), on);
      return;
    }
    if (turnFirstTextAt) {
      snprintf(yazi, sizeof(yazi), "ilk yazı %u ms, ", (unsigned)since(turnFirstTextAt, turnRefAt));
      snprintf(ek, sizeof(ek), ", yazı->ses %+ld ms", (long)(int32_t)(turnFirstAudioAt - turnFirstTextAt));
    }
    logLine("[akış] cevap #%u: son sesten %silk ses %u ms, hoparlör %u ms (ön tampon %s%s)", (unsigned)(turns + 1), yazi,
            (unsigned)since(turnFirstAudioAt, turnRefAt), (unsigned)since(n, turnRefAt), on, ek);
  }

  void enterSpeak() {
    uint32_t n = now();
    testOlay(TO_ILK_SES);
    if (!turnRefAt) turnRefAt = askedAt ? askedAt : localSpeechAt;
    turnFirstAudioAt = n;
    turnPlayLogged = false;
    localSpeechAt = askedAt = 0;
    state = LINK_SPEAK;
    netEnCok = 0;
    genDone = false;
    turnAudioBytes = 0;
    tailSilentBytes = 0;
    spkQuiet = false;
    speakSilentSkip = 0;
    lateYazildi = false;
    userCutPause = false;
    userTurnOpen = false;
    speakUnderruns = spkUnderrunCount();
    underrunSeen = speakUnderruns;
    turnMaxGap = 0;
    speakAt = n;
    yeniSesAt = 0;
    lastAudioAt = n;
    overlapAt = overlapLoudAt = 0;
    preSpeechUserText = lineAt[1] && since(n, lineAt[1]) < 1500;
    if (!lineAt[1] || since(n, lineAt[1]) > 800) flushLine(true);   // devam eden sözü ("Sel"+"am") ortadan bölme
    bool alreadyPlaying = audioIsPlaying();
    audioTakePlayStart();                 // önceki turdan kalan olayları temizle
    audioTakePlayEnd();
    if (alreadyPlaying) {
      turnPlayLogged = true;
      testOlay(TO_HOPARLOR);
      akisSatiri(n, true);
    }
    lastTxAt = n;
  }

  // Üst üste konuşmanın sonucu: model kullanıcının sözünden sonra ne kadar daha ses yolladı.
  void reportOverlap() {
    if (!overlapAt) return;
    uint32_t more = overlapLoudAt && (int32_t)(overlapLoudAt - overlapAt) > 0 ? overlapLoudAt - overlapAt : 0;
    if (more <= GPTLIVE_OVERLAP_STOP_MS) overlapStops++;
    if (verbose)
      logLine("[nova]  üst üste konuşma: model söz geldikten %u ms sonra sustu%s", (unsigned)more,
              more <= GPTLIVE_OVERLAP_STOP_MS ? "" : " (sözüne devam etti)");
    overlapAt = overlapLoudAt = 0;
  }

  void finishSpeak() {
    novaSonAt = now();
    reportOverlap();
    turns++;
    reconnects = 0;
    showCaptions(true);
    {
      uint32_t gaps = spkUnderrunCount() - speakUnderruns;
      testOlay(TO_CEVAP_BITTI, gaps);   // takılma: "[nova] cevap bitti ... N duraklama" ile aynı sayı
    }
    bool novaBye = !testNow() && !byePending && novaSaidBye(lineBuf[0]);
    // yazısı yoksa bilinmez; cümle yarım kaldıysa (ses takıldı) cevap sürüyor olabilir: ikisinde de kısa kapanış yok
    bool sorusuz = lineBuf[0][0] && !endsWithQuestion(lineBuf[0]) && endsSentence(lineBuf[0]);
    flushLine(false);
    {
      // "X sn'de geldi": sesle aynıysa sunucu gerçek zamanlı yolluyor, çok kısaysa önden yığıyor. Duraklama: hoparlörün
      // boşta kaldığı anlar (cümle arasındaki doğal duraklama da, ağ gecikmesi de buraya düşer).
      uint32_t gaps = spkUnderrunCount() - speakUnderruns;
      logLine("[nova]  cevap bitti: %.1f sn ses (%.1f sn'de geldi), akışta %u duraklama, en uzun ağ boşluğu %u ms",
              turnAudioBytes / (2.0f * SPK_RATE), since(lastAudioAt, speakAt) / 1000.0f, (unsigned)gaps,
              (unsigned)turnMaxGap);
    }
    // 2.9.37: ağ düzeldiyse ön tampon geri küçülür (eskiden bir kez takılınca oturum boyunca büyük kalıyordu)
    if (prebufMs > prebufTaban && ++temizTur >= GPTLIVE_PREBUF_IYI_TUR) {
      temizTur = 0;
      prebufMs = prebufMs - 75 < prebufTaban ? prebufTaban : prebufMs - 75;
      spkSetPrebufMs(prebufMs);
    }
    bool wasQuiet = spkQuiet;
    spkQuiet = false;
    userCutPause = false;
    turnRefAt = turnFirstTextAt = turnFirstAudioAt = 0;
    turnPlayLogged = false;
    if (byePending) { byeClose(); return; }       // kullanıcı vedalaşmıştı: Nova'nın cevabı da bitti
    if (novaBye && bitirmeSozu) {                 // kullanıcının sözü HANGUP listesinde yoktu ama ikisi de bitirdi
      logLine("[bağ] Nova vedalaştı (\"görüşürüz\"): oturum kapanıyor");
      byeClose();
      return;
    }
    if (novaBye) {                                // 2.9.41: kullanıcı bitirmek istemedi: açık kal, dinle
      logLine("[bağ] Nova \"görüşürüz\" dedi ama sen vedalaşmadın: oturum açık kalıyor");
      flushLine(true);                            // bekleyen kullanıcı satırı sonradan yazılıp işareti düşürmesin
      vedaliBitti = true;                         // geçmiş vedayla bitiyor; kullanıcı konuşunca düşer (histAdd)
    }
    byeTail[0] = 0;                               // yeni söz, yeni cümle
    // GPT-Live'da buraya gelindiğinde mikrofon zaten açıktır (hoparlör susalı beri): yeniden bekletilmez.
    enterListen(!wasQuiet);
    if (LINK_SHORT_CLOSE_MS > 0 && (sorusuz || novaBye) && !holding(now()))
      shortDeadline = now() + (novaBye ? LINK_VEDA_KAPANIS_MS : LINK_SHORT_CLOSE_MS);
  }

  // Hoparlör sustu: mikrofonu aç ama cevabı hemen bitmiş sayma (GPT-Live cümle aralarında duraklar).
  void speakerQuiet(uint32_t n) {
    spkQuiet = true;
    micOpenAt = n + GPTLIVE_POST_SPEECH_GUARD_MS;
  }

  // ---------------------------------------------------------------- modelden gelenler
  void onSetupComplete() override {
    setupOk = true;
    if (verbose) tagLine("<- setupComplete");
  }

  void onAudio(const uint8_t *pcm, size_t bytes) override {
    if (closing || state == LINK_IDLE || state == LINK_CONNECTING) return;
    // Bu sağlayıcı cevabın bittiğini bildirmez ve akışta sessizlik de taşıyabilir: parçanın
    // seviyesine (RMS) bakılır. Sessiz parça konuşmayı başlatmaz, sürdürmez.
    uint64_t sq = 0;
    for (size_t i = 0; i + 1 < bytes; i += 2) {
      int32_t v = (int16_t)(pcm[i] | (pcm[i + 1] << 8));
      sq += (uint64_t)(v * v);
    }
    uint32_t rms = bytes >= 2 ? (uint32_t)sqrtf((float)(sq / (bytes / 2))) : 0;
    uint32_t t = now();
    uint32_t rxGap = rxPrevAt ? since(t, rxPrevAt) : 0;
    rxPrevAt = t;
    if (state == LINK_SPEAK && rxGap > turnMaxGap) turnMaxGap = rxGap;
    if (since(t, winAt) > 1500) { winPrevMax = winMax; winMax = 0; winAt = t; }
    if (rms > winMax) winMax = rms;
    if (rms < outSilenceRms) {
      if (rms > silentMaxRms) silentMaxRms = rms;
      // Bekletirken model sustuysa sessizliği de yazılmaz: geri alınınca sıradaki cevabı geciktirirdi (2.9.41)
      if (dropTurn || state != LINK_SPEAK || genDone || (tutAt && since(t, rxLoudAt) > GPTLIVE_END_GAP_MS)) { droppedSilentBytes += (uint32_t)bytes; return; }
      spkWrite(pcm, bytes);             // konuşmanın içindeki duraklama: ritim bozulmasın diye çalınır
      turnAudioBytes += (uint32_t)bytes;
      tailSilentBytes += (uint32_t)bytes;
      return;
    }
    uint32_t prevLoudAt = rxLoudAt;
    rxLoudAt = now();
    // Üst üste sözden sonra akış kesintisiz sürüyorsa model hâlâ aynı cümlede; 600 ms'lik boşluktan
    // sonra gelen ses yeni bir cevaptır ("dinliyorum" gibi), ölçüme katılmaz.
    if (overlapAt) {
      if (prevLoudAt && since(rxLoudAt, prevLoudAt) < 600) overlapLoudAt = rxLoudAt;
      else reportOverlap();
    }
    if (dropTurn) return;
    // Ses bekletilirken akış durup yeniden başladıysa bu yeni bir cevaptır: bekletilen eskisi atılır
    if (tutAt && prevLoudAt && since(rxLoudAt, prevLoudAt) > GPTLIVE_END_GAP_MS) {
      logLine("[kesme] model yeni bir cevaba geçti: kesme kesinleşti");
      kes(t, false);
      reqVoiceCut = reqFastCut = false;   // aynı adımda gelen yazı eski cevap içindi: yeni cevabı kesmesin (2.9.41)
    }
    // Cevap sürerken hoparlörün tamponu boşalmış ve ses şimdi geliyor. İki sebep ayrılır:
    //  - akışta uzun boşluk var: ses ağdan geç geldi (sunucu ya da internet yolu). Bu oturumun kalanında
    //    daha çok biriktirilir; takılma azalır, ilk ses biraz gecikir.
    //  - akış sürüyordu (sessiz parçalar geliyordu): model cümlenin ortasında duraksadı. Ön tampon büyütülmez;
    //    büyütmek takılmayı çözmez, her cevabın başını geciktirir (2.8.0'da öyle oluyordu).
    uint32_t ur = spkUnderrunCount();
    if (state == LINK_SPEAK && ur != underrunSeen) {
      underrunSeen = ur;
      if (rxGap >= GPTLIVE_NET_GAP_MS) {
        netLate++;
        temizTur = 0;
        // 2.9.37: 1-2 sn'lik kopuşu hiçbir tampon örtmez; onda büyütmek yalnızca sonraki cevapları geciktiriyordu
        // Test kipinde ön tampon sabit: büyürse ilk_ses_ms koşula değil cümlenin sırasına bağlı kalır (2.9.40)
        if (prebufMs < GPTLIVE_PREBUF_MAX_MS && rxGap <= GPTLIVE_PREBUF_MAX_MS + 100 && !testNow()) {
          prebufMs = prebufMs + 150 > GPTLIVE_PREBUF_MAX_MS ? GPTLIVE_PREBUF_MAX_MS : prebufMs + 150;
          spkSetPrebufMs(prebufMs);
        }
        logLine("[ses] ses geç geldi (akışta %u ms boşluk, son ping %u ms), hoparlör bekledi; bu oturumda ön tampon %d ms",
                (unsigned)rxGap, (unsigned)tas->sayac().rttSon, prebufMs);
      } else {
        modelPauses++;
        logLine("[ses] Nova cümlenin ortasında duraksadı (akış sürüyordu, ağ değil); ön tampon %d ms kaldı", prebufMs);
      }
    }
    if (state == LINK_SPEAK && genDone) {
      genDone = false;                                                    // bitti sanılmıştı, konuşma sürüyor
      if (hizliYasakAt && since(t, hizliYasakAt) < 5000) yeniSesAt = t | 1;
    }
    spkQuiet = false;                                                     // duraklama bitti: mikrofon kapanır
    userCutPause = false;
    tailSilentBytes = 0;
    if (dropTurn) return;
    if (state != LINK_SPEAK) enterSpeak();
    spkWrite(pcm, bytes);
    lastAudioAt = now();
    turnAudioBytes += (uint32_t)bytes;
  }

  void onText(bool fromUser, const char *text) override {
    if (closing) return;
    uint32_t n = now();
    uint32_t prevUserAt = lineAt[1];
    if (fromUser) {
      // Döküm modelinin ürettiği "[sniff]", "[breath]", "[laugh" gibi ses etiketlerini ayıkla;
      // yalnızca etiket ya da noktalama (".") geldiyse konuşma sayma (Nova'nın sözünü kesmesin,
      // ekranı boşuna "düşünüyor"da bekletmesin — 2.8.4 kaydı satır 228-238).
      char clean[256];
      size_t co = 0;
      bool hasWord = false;
      for (const char *p = text; *p && co + 1 < sizeof(clean); p++) {
        uint8_t c = (uint8_t)*p;
        if (c == '[') { inUserBracket = true; etiketN = 0; continue; }
        if (inUserBracket) {
          if (c == ']' || c == ' ' || c == '\n') {
            inUserBracket = false;
            if (c == ']') etiketBitti(n); else etiketN = 0;
          } else if (etiketN + 1 < sizeof(etiket)) {
            etiket[etiketN++] = (char)c;
          }
          continue;
        }
        if (c == ']') continue;
        clean[co++] = (char)c;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || (c >= 0xC3 && c <= 0xC5))
          hasWord = true;
      }
      clean[co] = 0;
      if (!hasWord) {                     // boşluk ya da noktalama: konuşma sayılmaz, ama kelimeler bitişmesin (22 Aralık dökümleri: "satansatıcı")
        if (co && lineBuf[1][0]) {
          addLine(true, clean);
          uiText("user", clean, false);
          size_t b = strlen(byeTail);
          if (clean[0] == ' ' && b && b + 1 < sizeof(byeTail) && byeTail[b - 1] != ' ') memcpy(byeTail + b, " ", 2);
          if (ovLen && clean[0] == ' ' && ovLen + 1 < sizeof(ovText)) { memcpy(ovText + ovLen, " ", 2); ovLen++; }
        }
        testOlay(TO_YAZI, 0, clean);
        return;
      }
      // 2.9.19: döküm gecikmesi (sessizlikten sonraki ilk yüksek çerçeveden ilk kelimeye)
      if (yaziBekliyor && sesBasAt) {
        yaziBekliyor = false;
        uint32_t g = since(n, sesBasAt);
        if (g < 15000) {
          sonDokum = g ? g : 1;
          if (dokumN < sizeof(dokum) / sizeof(dokum[0])) dokum[dokumN++] = (uint16_t)g;
        }
      }
      lineAt[1] = n;
      // Duraklamada kullanıcı konuştu: Nova'nın cevabı burada bitmiş sayılır (ana döngü bitirir;
      // buradan oturum kapatılamaz, sunucu mesajı işlenirken çağrılıyoruz).
      if (state == LINK_SPEAK && spkQuiet) userCutPause = true;
      // Cevabın ilk anlarında gelen yazı ya da konuşma başlamadan önceki sözün kesintisiz devamı
      // önceki sözün geç gelen parçasıdır: Nova'yı kesmez.
      bool lateTail = state == LINK_SPEAK && (since(n, speakAt) <= GPTLIVE_BARGE_GUARD_MS ||
                      (preSpeechUserText && prevUserAt && since(n, prevUserAt) < 1200) ||
                      // 2.9.41: yazısız kesme geri alındı, sonra yeni cevap başladı; mikrofondaki ses ondan önceydi: geç gelen yazı
                      (yeniSesAt && since(n, yeniSesAt) <= GPTLIVE_BARGE_GUARD_MS && (!localLoudAt || (int32_t)(localLoudAt - yeniSesAt) < 0)));
      if (lateTail && hizliYasakAt && since(n, hizliYasakAt) < 5000 && !novaSoz.yankiMi(clean, n, GPTLIVE_YANKI_PENCERE_MS)) hizliYasakAt = 0;
      if (state != LINK_SPEAK || lateTail) preSpeechUserText = true;
      else preSpeechUserText = false;
      if (state == LINK_SPEAK && !spkQuiet && duplexNow() && lateTail && !lateYazildi) {
        lateYazildi = true;
        logLine("[nova]  söz Nova'nın cevabının ilk anlarında geldi, önceki sözün devamı sayıldı (kesilmez): \"%s\"", clean);
      }
      bool yanki = false;
      // Araya girme: Nova konuşurken kullanıcının yeni sözü geldi (yankı silinmiş mikrofondan).
      // 2.9.7 (GPTLIVE_DEVICE_CUT 2): onay sesi kesmez, gerçek söz keser. 0: hiç kesme (2.9.6), 1: her söz (2.9.5).
      if (state == LINK_SPEAK && !spkQuiet && duplexNow() && !lateTail) {
        if (!overlapAt) {
          overlapAt = n;
          overlapLoudAt = 0;
          overlaps++;
          ovSifirla();
          if (verbose) logLine("[nova]  Nova konuşurken söz geldi (tamponda %u ms ses var)", (unsigned)spkBufferedMs());
        }
        size_t cl = strlen(clean);
        if (ovLen + cl + 1 >= sizeof(ovText)) {      // doldu: en eskisi atılır, yeni söz ("dur") hep görülür
          ovLen = ovYankiLen = 0;
          ovText[0] = 0;
        }
        if (cl + 1 < sizeof(ovText)) {
          memcpy(ovText + ovLen, clean, cl + 1);
          ovLen += cl;
        }
        // 2.9.11: Nova'nın kendi sözünün yankısı kesmez (sozkesme.h SonSozler)
        yanki = GPTLIVE_YANKI_PENCERE_MS > 0 && (novaSoz.yankiMi(ovText, n, GPTLIVE_YANKI_PENCERE_MS) ||
                      novaSoz.yankiMi(kararMetni(), n, GPTLIVE_YANKI_PENCERE_MS));
        if (yanki) ovYankiLen = ovLen;       // sonraki söz ("hım") yankıyla birlikte değil, tek başına değerlendirilir
        if (yanki && !ovYanki) {
          ovYanki = true;
          yankilar++;
          olaylar++;
          logLine("[nova]  kendi sesi yazıya döküldü (yankı): \"%s\"; Nova'nın sözü kesilmedi", ovText);
        }
        ovBekleAt = 0;
        if (!yanki && hizliYasakAt && since(n, hizliYasakAt) < 1500) hizliYasakAt = 0;   // geri alınan söz gerçekmiş, yazısı geç geldi (2.9.41)
        if (!yanki) sozKarari(n, false);
      }
      if (state == LINK_THINK) state = LINK_LISTEN;
      if (state != LINK_SPEAK || !lateTail) userTurnOpen = true;
      testOlay(TO_YAZI, 0, clean);
      if (!testNow()) byeFeed(clean, yanki);     // 2.9.34: test kipinde sesle kapatma yok
      armIdle(n);
      addLine(true, clean);
      uiText("user", clean, false);
      return;
    }
    lineAt[0] = n;
    novaSoz.ekle(text, n);                // yankı koruması: kesilen turun sözü de yankı olarak dönebilir
    if (dropTurn) return;                 // kesilen turun yazısı da atılır
    if (!turnFirstTextAt) {
      turnFirstTextAt = n;
      if (state != LINK_SPEAK && !turnRefAt) turnRefAt = askedAt ? askedAt : localSpeechAt;
    }
    addLine(false, text);
    if (state == LINK_SPEAK) queueCaption(text);
    else uiText("nova", text, false);     // sesten önce gelen yazı beklemeden gösterilir
  }

  void ovSifirla() {
    ovLen = ovYankiLen = 0;
    ovText[0] = 0;
    ovYanki = false;
    ovOnay = false;
    ovBekleAt = 0;
  }
  // Üst üste konuşmada ovText'e göre: onaysa sürer, gerçek sözse kesilir, yarımsa GPTLIVE_SOZ_BEKLE_MS beklenir (2.9.37)
  void sozKarari(uint32_t n, bool bitti) {
    if (GPTLIVE_DEVICE_CUT == 0) return;
    sozkesme::Karar k = GPTLIVE_DEVICE_CUT == 1 ? sozkesme::GERCEK : sozkesme::karar(kararMetni(), bitti);
    if (k == sozkesme::GERCEK) {
      if (!kesmeModelde) reqVoiceCut = true;
      else if (!ovOnay) {
        ovOnay = true;
        logLine("[nova]  araya girdin, cihaz kesmedi (susma kararı modelde): \"%s\"", ovText);
      }
    } else if (k == sozkesme::BEKLE) {
      ovBekleAt = n ? n : 1;
    } else if (tutAt) {
      tutSurdur(n, "onay sesiymiş");      // hızlı kesme onay sesiydi: Nova hemen sürdürür
      overlapAt = n | 1;                  // söz bitmediyse hızlı kesme onay eşiğini kullansın, hemen yeniden susmasın
      ovOnay = true;
    } else if (!ovOnay) {
      ovOnay = true;
      logLine("[nova]  onay sesi, Nova'nın sözü kesilmedi: \"%s\"", ovText);
    }
  }

  void onSessionEnd(const char *reason, float seconds) override {
    bool asked = closing;
    closing = false;
    char how[96];
    snprintf(how, sizeof(how), "kapandı (%s)", reason);
    if (!asked) {
      tagLine("<- sunucu oturumu kapattı: %s", reason);
      kapandiAt = now() | 1;              // soket açık kalsa bile ölü oturumda beklenmez
    }
    accountSession(seconds, how);
  }

  void onOther(const char *kind, const char *raw, size_t len) override {
    if (!strcmp(kind, "söz sırası")) {    // modelin tepki süresi (sunucunun saatiyle): yalnızca ayrıntılı kayıtta
      if (verbose) tagLine("<- söz sırası: %s", raw);
      return;
    }
    if (!strcmp(kind, "arka model")) {    // devredilen işin ne kadar sürdüğü de yazılır
      uint32_t n = now();
      if (!strncmp(raw, "soru", 4)) { backendAt = n; tagLine("<- arka model: %s", raw); }
      else if (backendAt) {
        tagLine("<- arka model: %s (%.1f sn sürdü)", raw, since(n, backendAt) / 1000.0f);
        backendAt = 0;
        armIdle(n);                       // cevap şimdi söylenecek: uyku sayacı baştan
      }
      else tagLine("<- arka model: %s", raw);
      return;
    }
    if (!strcmp(kind, "olay")) {          // bu bağlantıda ilk kez görülen olay türü: yalnızca ayrıntılı kayıtta
      if (verbose) tagLine("<- ilk kez: %.260s%s", raw, len > 260 ? "..." : "");
      return;
    }
    if (!strcmp(kind, "bilinmeyen") && ++unknownLogged > 12) {
      if (unknownLogged == 13) tagLine("<- tanınmayan mesajlar artık yazılmayacak");
      return;
    }
    tagLine("<- %s: %.300s%s", kind, raw, len > 300 ? "..." : "");
  }

  void onError(const char *message) override {
    if (state == LINK_CONNECTING) {       // kurulum reddi: ayar merdiveni karar verir
      strncpy(setupErr, message, sizeof(setupErr) - 1);
      setupErr[sizeof(setupErr) - 1] = 0;
      setupFailed = true;
      return;
    }
    tagLine("<- sunucu hatası: %s", message);
    if (strstr(message, "arka model cevap veremedi")) backendAt = 0;
    if (level == 0 && strstr(message, "arka model cevap veremedi")) {
      // Hızlandırma ayarları oturum açılırken kabul edilmiş ama arka model çalışırken hata verdi:
      // sonraki oturum bunlarsız açılsın.
      level = 1;
      sadeAt = now() | 1;
      tagLine("arka modelin hızlandırma ayarları bırakıldı (sonraki oturumdan itibaren)");
    }
  }

  // ---------------------------------------------------------------- bağlanma
  // Sunucu kurulumu kabul etmedi: sebebe göre bir şeyi bırakıp yeniden dene ya da vazgeç.
  void setupRejected(unsigned code, const char *reason) {
    tagLine("kurulum reddedildi: kod %u, sebep: %s", code, reason[0] ? reason : "(yazmıyor)");
    sadeAt = now() | 1;
    // 2.9.35: ses modeli reddedildi (yeni model bu hesapta / bu taşımada yok): bir kez yedek modelle dene.
    // Arka modelin (delegation) hatası ve anahtar/kota hataları buraya girmez.
    const char *m = modelName();
    bool modelReason = !containsNoCase(reason, "delegation") && !containsNoCase(reason, "api key") &&
                       !containsNoCase(reason, "api_key") && !containsNoCase(reason, "quota") &&
                       !containsNoCase(reason, "voice") && !containsNoCase(reason, "eagerness") &&
                       (containsNoCase(reason, "invalid_model") || containsNoCase(reason, "model_not_found") ||
                        containsNoCase(reason, "session.model") || containsNoCase(reason, m));
    if (modelReason && !modelYedek && strcmp(m, GPTLIVE_MODEL_YEDEK)) {
      modelYedek = true;
      tagLine("\"%s\" modeli kabul edilmedi, yedek model %s ile deneniyor", m, GPTLIVE_MODEL_YEDEK);
      phase = PH_OPEN;
      retryAt = now() + 500;
      return;
    }
    if (isFatalReason(reason)) { fatal(reason); return; }
    if (!eagerOff && eagerName()[0] && containsNoCase(reason, "eagerness")) {
      eagerOff = true;
      tagLine("speech_eagerness \"%s\" kabul edilmedi, onsuz deneniyor", eagerOv ? eagerOv : GPTLIVE_SPEECH_EAGERNESS);
      phase = PH_OPEN;
      retryAt = now() + 500;
      return;
    }
    bool voiceReason = !voiceOff && level <= 1 && containsNoCase(reason, "voice");
    if (usedHistory && !voiceReason && !containsNoCase(reason, "delegation") && !containsNoCase(reason, "tool")) {
      if (usedVedaNotu) {                 // 2.9.36: önce yalnızca veda notunu bırak, geçmiş kalsın
        vedaNotuOff = true;
        tagLine("veda notu bırakıldı, geçmiş notsuz deneniyor");
      } else {
        historyOff = true;
        tagLine("konuşma geçmişi bırakıldı, geçmişsiz deneniyor");
      }
    } else if (voiceReason) {
      voiceOff = true;
      tagLine("\"%s\" sesi kabul edilmedi, varsayılan sesle deneniyor", endpoint().voice);
    } else if (level < P->maxLevel) {
      level++;
      tagLine("daha sade ayarla deneniyor (basamak %d)", level);
    } else {
      fatal(reason[0] ? reason : "sunucu kurulumu kabul etmedi");
      return;
    }
    phase = PH_OPEN;
    retryAt = now() + 500;
  }

  void connectStep() {
    uint32_t n = now();
    if (reqSleep) { reqSleep = false; tagLine("vazgeçildi"); toIdle(); return; }
    if (phase == PH_OPEN) {
      // 2.9.39: kısa WiFi kopmasında beklenir (24 Aralık kaydı: 3,9 sn'de geri geldi); eskiden konuşma hemen bitiyordu
      if (!netUp) {
        if (!netYokAt) { netYokAt = n | 1; tagLine("WiFi yok, %d sn beklenecek", LINK_WIFI_BEKLE_MS / 1000); }
        else if (since(n, netYokAt) > LINK_WIFI_BEKLE_MS) fatal("WiFi yok");
        return;
      }
      netYokAt = 0;
      if (!after(n, retryAt)) return;
      if (attempts >= 6) { fatal("sunucuya bağlanılamadı"); return; }
      attempts++;
      Endpoint ep = endpoint();
      if (!ep.key[0] || strstr(ep.key, "BURAYA")) {
        char b[96];
        snprintf(b, sizeof(b), "secrets.h içinde %s yok", ep.keyName);
        fatal(b);
        return;
      }
      static ChatLine histLines[GPTLIVE_HISTORY_LINES];
      usedHistoryN = level <= 1 && !historyOff && !testNow() ? histCollect(histLines) : 0;
      usedHistory = usedHistoryN > 0;
      usedVedaNotu = usedHistory && vedaliBitti && !vedaNotuOff;
      char histNote[80] = "";
      if (usedHistory) snprintf(histNote, sizeof(histNote), ", önceki konuşmadan %d satırla%s", usedHistoryN,
                                usedVedaNotu ? " (vedayla bitmişti)" : "");
      char egNote[32] = "";
      if (eagerName()[0]) snprintf(egNote, sizeof(egNote), ", atılganlık %s", eagerName());
      tagLine("bağlanıyor: model %s, ses %s, ayar basamağı %d%s%s", ep.model, voiceOff ? "(varsayılan)" : ep.voice, level,
           egNote, histNote);

      static char path[320], hdrs[320];
      P->buildPath(path, sizeof(path), ep.key, ep.model);
      size_t hl = P->buildHeaders ? P->buildHeaders(hdrs, sizeof(hdrs), ep.key) : 0;
      hdrs[hl] = 0;
      if (!tas->baglan(ep.host, ep.port, path, hl ? hdrs : nullptr, 15000)) {
        tagLine("%s", tas->hata());
        if (tas->httpGovde()[0]) tagLine("sunucunun yanıtı: %.380s", tas->httpGovde());
        int st = tas->httpDurum();
        char b[160];
        if (st == 401) { snprintf(b, sizeof(b), "API anahtarı reddedildi (secrets.h içindeki %s)", ep.keyName); fatal(b); return; }
        if (st == 403) { snprintf(b, sizeof(b), "API anahtarı reddedildi ya da hesabın bu modele erişimi yok (%s; sunucunun yanıtı üstte)", ep.keyName); fatal(b); return; }
        if (st == 400) { snprintf(b, sizeof(b), "istek reddedildi (HTTP 400): %s ya da model adı; sunucunun yanıtı üstte", ep.keyName); fatal(b); return; }
        if (st == 404) { fatal("adres ya da model bulunamadı (HTTP 404)"); return; }
        if (st == 429) { fatal("kota doldu (HTTP 429)"); return; }
        retryAt = now() + (attempts <= 2 ? 400 : 1500);
        return;
      }
      baglantiMs = now() - n;
      kurulumAt = now();
      tagLine("bağlandı (%u ms), kurulum gönderiliyor", (unsigned)baglantiMs);

      P->reset();
      setupFailed = false;
      unknownLogged = 0;
      ModelConfig c;
      c.model = ep.model;
      c.voice = voiceOff ? "" : ep.voice;
      sysText[0] = 0;
      if (h.systemText) h.systemText(sysText, SYS_CAP);
      c.systemText = sysText;
      c.backendModel = GPTLIVE_BACKEND_MODEL;
      c.backendNote = GPTLIVE_BACKEND_NOTE;
      if (h.backendText && backendBuf) {
        backendBuf[0] = 0;
        h.backendText(backendBuf, BACKEND_CAP);
        if (backendBuf[0]) c.backendNote = backendBuf;
      }
      c.toolsJson = h.toolsJson ? h.toolsJson : "";
      if (testNow()) {                    // 2.9.34: test kipi: arka model ve araç yok (her cevap ses modelinden)
        c.backendModel = "";
        c.toolsJson = "";
      }
      c.eagerness = eagerName();          // 2.9.35: speech_eagerness ("" = gönderilmez)
      c.webSearch = GPTLIVE_WEB_SEARCH;
      c.backendTier = GPTLIVE_BACKEND_TIER;
      c.backendEffort = GPTLIVE_BACKEND_EFFORT;
      c.history = histLines;
      c.historyCount = usedHistoryN;
      c.historyNote = usedVedaNotu ? GPTLIVE_BYE_NOTE : "";
      c.level = level;
      size_t len = P->buildSetup(tas->txTampon(), tas->txKap(), c);
      if (!len || !tas->olayGonder(len)) {
        tagLine("kurulum gönderilemedi");
        tas->kapat();
        retryAt = now() + 1500;
        return;
      }
      setupOk = false;
      setupDeadline = now() + 10000;
      lastTxAt = now();
      phase = PH_SETUP;
      return;
    }

    int r = tas->al();
    if (r == Tasima::SES) { tas->birak(); return; }   // kurulum bitmeden gelen ses çalınmaz
    if (r == Tasima::OLAY) {
      P->handle((const char *)tas->gelen(), tas->gelenUzunluk(), *this);
      tas->birak();
      if (setupFailed) {                  // sunucu bağlantıyı kapatmadan hata mesajıyla reddetti (OpenAI)
        setupFailed = false;
        tas->kapat();
        setupRejected(0, setupErr);
        return;
      }
      if (setupOk) {
        tagLine("hazır%s. Konuşabilirsin.", resuming ? " (bağlantı yenilendi)" : "");
        if (!resuming)
          gecikme::acildi(acilisAt, baglantiMs, since(now(), kurulumAt), since(now(), acilisAt), attempts, !strcmp(tas->ad(), "webrtc"));
        lagArmAt = now() + 5000;
        prebufTaban = tas->onTamponMs() > 0 ? tas->onTamponMs() : testNow() ? 300 : GPTLIVE_PREBUF_MS;   // test kipi: EES475 ölçümleri 300 ms ile alındı
        prebufMs = prebufTaban;
        temizTur = 0;
        spkSetPrebufMs(prebufMs);
        netLate = modelPauses = 0;
        overlaps = overlapStops = 0;
        yankilar = 0;
        novaSoz.temizle();
        rxPrevAt = 0;
        spkSetBoostDb(SPK_BOOST_DB_GPTLIVE);
        sessOpen = true;
        sessStartAt = now();
        sessUserSpoke = false;
        micDropBase = micDropCount();          // bağlanma sırasındaki taşmalar oturuma yazılmasın (2.9.24)
        stableSince = now();
        genDone = true;
        enterListen(false);
        testOlay(TO_HAZIR);
        if (bargeIn && h.echoCancel) {
          h.echoCancel(true);               // mikrofon görevi bir sonraki okumada kurar; kurulamazsa eski davranış
          if (!resuming) logLine("[bağ] araya girme açık: Nova konuşurken de dinliyorum (yankı silme)");
        }
        bool konusuyor = false;
        bool onVar = onHazirla(&konusuyor);     // 2.9.37: bağlanırken konuşuldu
        if (!onVar) onBirak();
        // "Bağlandım" sesi. Tam o anda konuşuluyorsa çalınmaz: yankı kapısı sözün ortasını keserdi. Bağlanırken
        // konuşulmadıysa çalarken mikrofon modele gitmez (yerine sessizlik gider).
        uint32_t ms = !resuming && h.readyChime && !konusuyor ? h.readyChime() : 0;
        if (onVar) micOpenAt = now();
        else if (ms) micOpenAt = now() + ms + 60;
      }
      return;
    }
    if (r == Tasima::KAPANDI) {
      // Bağlantı koptu, ayar reddi değil: merdiven inmez. 2.9.39: WebSocket'te de (eskiden her kopuşta geçmiş, araçlar ve
      // web araması bırakılıyordu). Üç kez üst üste sebepsiz kapanırsa ayardan şüphelenilir.
      if (tas->baglantiHatasi() && (++kurulumKopma < 3 || !strcmp(tas->ad(), "webrtc"))) {
        tagLine("bağlantı kurulamadı: %s", tas->hata());
        tas->kapat();
        phase = PH_OPEN;
        retryAt = now() + 1000;
        return;
      }
      setupRejected(tas->kapanisKodu(), tas->kapanisSebebi());
      return;
    }
    if (after(n, setupDeadline)) {
      tagLine("kurulum yanıtı gelmedi, yeniden deneniyor");
      tas->kapat();
      phase = PH_OPEN;
      retryAt = now() + 1000;
    }
  }

  // ---------------------------------------------------------------- oturum
  void onClosed() {
    testOlay(TO_KAPANDI);                 // 2.9.34: süren test cümlesi geçersiz (bağlantı yenileniyor)
    const char *reason = tas->kapanisSebebi();
    tagLine("bağlantı kapandı: kod %u, sebep: %s (%s)", (unsigned)tas->kapanisKodu(),
         reason[0] ? reason : "(yazmıyor)", tas->hata());
    flushLines();
    spkFlush();
    accountSession(0, "koptu");
    if (isFatalReason(reason)) { fatal(reason); return; }
    if (reconnects >= 2) { fatal("bağlantı sürekli kopuyor"); return; }
    reconnects++;
    beginConnect(true);
  }

  // Mikrofon çerçevesi (MIC_FRAME_SAMPLES örnek, PSRAM'de): oturumda, bağlanırken ve uykuda aynı
  // görevden sırayla kullanılır
  int16_t *frame = nullptr;

  // ---- Ön kayıt (2.9.37): bağlanırken gelen mikrofon çerçeveleri (ON_KAYIT_MS'lik halka, PSRAM)
  static const int CERCEVE_MS = MIC_FRAME_SAMPLES * 1000 / MIC_RATE;
  static const int ON_N = ON_KAYIT_MS > 0 ? ON_KAYIT_MS / CERCEVE_MS : 1;
  int16_t *onBuf = nullptr;
  int onBas = 0, onSay = 0;
  int onCikan = 0;                     // gönderim başladığından beri halkadan çıkan çerçeve
  int onSayma = 0;                     // baştaki bu kadar çerçeve söz sayılmaz ("Hey Nova"nın sonu, uyanma sesinin yankısı)
  bool onTopla = false;                // bağlanılıyor: çerçeveler atılmaz, biriktirilir
  bool onBosalt = false;               // oturum açık: önce birikenler gider, canlı ses arkasına eklenir
  uint32_t onSonraki = 0;              // sıradaki çerçevenin gönderileceği an
  int onSessiz = 0;                    // art arda sessiz çerçeve (WebRTC'de birikmeyi eritmek için)
  uint32_t onAtlanan = 0;
  uint32_t onBasla = 0, onGiden = 0;   // gönderimin başladığı an, o andan beri giden ses (ms)

  static int32_t cerceveTepe(const int16_t *f) {    // modele giden seviyede
    int32_t t = 0;
    for (int j = 0; j < MIC_FRAME_SAMPLES; j++) {
      int32_t v = f[j] < 0 ? -(int32_t)f[j] : f[j];
      if (v > t) t = v;
    }
    return (t * MIC_UPLINK_GAIN_Q8) >> 8;
  }
  static bool cerceveYuksek(const int16_t *f) { return cerceveTepe(f) > MIC_ACTIVITY_PEAK; }
  int16_t *onCerceve(int i) { return onBuf + (size_t)((onBas + i) % ON_N) * MIC_FRAME_SAMPLES; }
  void onAt() { onBas = (onBas + 1) % ON_N; onSay--; onCikan++; }
  void onOku() {                                    // kuyruktakileri halkaya taşır; dolduysa en eski atılır
    for (int i = 0; i < ON_N + 8 && micReadFrame((uint8_t *)frame); i++) {
      if (onSay == ON_N) { onAt(); if (onSayma) onSayma--; }
      memcpy(onCerceve(onSay), frame, MIC_FRAME_BYTES);
      onSay++;
      if (onTopla) {                                // ekranın çekirdeği bağlanırken de sese tepki versin
        int32_t t = cerceveTepe(frame);
        if (t > gModeleGiden) gModeleGiden = (uint16_t)(t > 65535 ? 65535 : t);
      }
    }
  }
  void onBirak() {
    if (onTopla || onBosalt) micDerinKuyruk(false);
    onTopla = onBosalt = false;
    onBas = onSay = 0;
  }
  // Oturum açıldı: bağlanırken konuşulduysa sözün başından öncesi atılır ve true döner (gönderilecek).
  // konusuyor: söz şu anda da sürüyor (son 400 ms'de yüksek çerçeve var).
  bool onHazirla(bool *konusuyor) {
    if (!onTopla) return false;
    onOku();
    int yuksek = 0, ilk = -1, son = -1;
    for (int i = onSayma; i < onSay; i++)
      if (cerceveYuksek(onCerceve(i))) { yuksek++; son = i; if (ilk < 0) ilk = i; }
    if (yuksek < ON_KAYIT_YUKSEK || !micOk) {
      if (yuksek) logLine("[bağ] ön kayıt atıldı: yalnızca %d yüksek çerçeve (en az %d)", yuksek, ON_KAYIT_YUKSEK);
      onBirak();
      return false;
    }
    // Söz sayılmayan bölümde başladıysa ("Hey Nova, saat kaç" bir solukta) başı da gitsin
    while (ilk > 0 && (cerceveYuksek(onCerceve(ilk - 1)) || (ilk > 1 && cerceveYuksek(onCerceve(ilk - 2))))) ilk--;
    *konusuyor = son >= onSay - 400 / CERCEVE_MS;
    for (int i = ilk - ON_KAYIT_PAY; i > 0; i--) onAt();
    onTopla = false;
    onBosalt = true;
    onSonraki = onBasla = now();
    onGiden = 0;
    onCikan = 0;
    onSessiz = 0;
    onAtlanan = 0;
    gecikme::onKayit((uint32_t)onSay * CERCEVE_MS);
    logLine("[bağ] ön kayıt: bağlanırken konuştun, %u ms ses modele gidiyor%s",
            (unsigned)(onSay * CERCEVE_MS), *konusuyor ? " (söz sürüyor, hazır sesi çalınmadı)" : "");
    return true;
  }
  // Oturumdaki mikrofon kaynağı: ön kayıt bitene kadar halkadan (ölçülü hızla), sonra doğrudan kuyruktan
  bool mikrofonAl(uint32_t n) {
    if (!onBosalt) return micReadFrame((uint8_t *)frame);
    onOku();
    int aralik = tas->onKayitAralikMs();
    if (onGiden > since(n, onBasla) + ON_KAYIT_ONDE_MS) aralik = CERCEVE_MS;   // 2.9.40: yığın sınırı
    if (aralik >= CERCEVE_MS) {
      // Gerçek zamanlı taşıma: 400 ms'den uzun sessizliğin fazlası atlanır, canlı sese böyle yetişilir
      while (onSay > 1 && !cerceveYuksek(onCerceve(0)) && onSessiz >= 5) { onAt(); onAtlanan++; }
    }
    if (!onSay) {
      logLine("[bağ] ön kayıt bitti, canlı sese geçildi (atlanan sessizlik %u ms)",
              (unsigned)(onAtlanan * CERCEVE_MS));
      onBirak();
      return false;
    }
    if (!after(n, onSonraki)) return false;
    onSonraki += aralik;
    if (since(n, onSonraki) > 500) onSonraki = n + aralik;      // uzun duraklamadan sonra patlama olmasın
    memcpy(frame, onCerceve(0), MIC_FRAME_BYTES);
    onGiden += CERCEVE_MS;
    onSessiz = cerceveYuksek(frame) ? 0 : onSessiz + 1;
    onAt();
    return true;
  }

  void pumpMic(uint32_t n) {
    bool open = (state == LINK_LISTEN || state == LINK_THINK || (state == LINK_SPEAK && spkQuiet)) && after(n, micOpenAt) && tas->acik();
    // Araya girme açık ve yankı silme çalışıyorsa Nova konuşurken de mikrofon gider (yankısı silinmiş ve
    // kapıdan geçmiş ses: Nova'nın kendi sesi yerine sessizlik, kullanıcı konuşunca onun sesi)
    if (state == LINK_SPEAK && tas->acik() && duplexNow()) open = true;
    if (open && !micOk) {
      if (!micWarned) {
        micWarned = true;
        logLine("[mik] UYARI: mikrofonlardan ses gelmiyor, model seni duyamaz. Yazılı deneme: 's'. Arıza bulma: 'c'.");
        uiText("nova", UI_TR("Mikrofonlardan ses gelmiyor.", "No sound from the mics."), true);
      }
      open = false;
    } else if (open && micWarned) {
      micWarned = false;
      logLine("[mik] mikrofon geri geldi, dinliyorum");
      uiText("nova", UI_TR("Mikrofon geri geldi.", "Mics are back."), true);
    }
    for (int i = 0; i < 4 && mikrofonAl(n); i++) {
      if (!open) {
        // Kapalıyken çerçeveler atılır: kuyrukta eski ses birikmesin. Akış kesilmez
        // (oturumun saati giriş sesidir): mikrofonun yerine sessizlik gider.
        if (!tas->acik()) continue;
        // Nova konuşurken karşıdan yoğun ses (64 KB/s) gelir; aynı anda 64 KB/s sıfır çerçevesi
        // göndermek TCP alım penceresini tıkayabiliyor (2.8.3 İngilizce kaydı: 2,5 sn boşluk).
        // Hoparlör tamponu dolarken hiç gönderilmez, normalde 4 çerçevede 1 gönderilir.
        if (state == LINK_SPEAK && !spkQuiet && tas->sessizlikSeyrelt() &&
            ((!genDone && spkBufferedMs() < (uint32_t)prebufMs) || (++speakSilentSkip & 3) != 0)) {
          silentFrames++;
          continue;
        }
        memset(frame, 0, MIC_FRAME_BYTES);
        if (!tas->sesGonder(frame, MIC_FRAME_SAMPLES)) { onClosed(); return; }
        silentFrames++;
        lastTxAt = n;
        if (state == LINK_SPEAK) break;   // konuşurken adım başına en çok 1 gönderim: önce gelen ses okunsun
        continue;
      }
      int32_t peak = 0;
      // 2.9.34 (EES475): test kipinde mikrofonun yerine kayıtlı cümle ya da sessizlik gider (kazanç ve tavan yok)
      int ts = h.testSes && testNow() ? h.testSes(frame, MIC_FRAME_SAMPLES, state == LINK_LISTEN && !spkQuiet) : TS_YOK;
      if (ts != TS_YOK) {
        if (ts == TS_SESSIZ) memset(frame, 0, MIC_FRAME_BYTES);
        for (int j = 0; j < MIC_FRAME_SAMPLES; j++) {
          int32_t v = frame[j] < 0 ? -(int32_t)frame[j] : frame[j];
          if (v > peak) peak = v;
        }
      } else
      for (int j = 0; j < MIC_FRAME_SAMPLES; j++) {
        int32_t v = ((int32_t)frame[j] * MIC_UPLINK_GAIN_Q8) >> 8;
        // Yumuşak tavan (2.8.7): yüksek sesle konuşunca tepe kırpılmasın (2.8.5 kaydı: tepe 32768, 48 çerçeve)
        if (v > 24000) v = 24000 + ((v - 24000) >> 2);
        else if (v < -24000) v = -24000 + ((v + 24000) >> 2);
        if (v > 32767) v = 32767; else if (v < -32768) v = -32768;
        frame[j] = (int16_t)v;
        if (v < 0) v = -v;
        if (v > peak) peak = v;
      }
      // Nova konuşurken yankı kapısı kapalıysa (peak == 0, kullanıcı susuyor) sıfır çerçeveleri seyreltilir;
      // kullanıcı konuşmaya başladığı anda (peak > 0) her çerçeve gecikmesiz gider.
      if (state == LINK_SPEAK && !spkQuiet && peak == 0 && tas->sessizlikSeyrelt()) {
        if ((!genDone && spkBufferedMs() < (uint32_t)prebufMs) || (++speakSilentSkip & 3) != 0) {
          silentFrames++;
          continue;
        }
      } else {
        speakSilentSkip = 0;
      }
      // Sırayı model belirler; mikrofon düşünürken de akmaya devam eder.
      bool loud = peak > MIC_ACTIVITY_PEAK;
      if (loud) {                                      // 2.9.19 ölçüm: sözün başladığı an (döküm gecikmesi için)
        uint32_t t = now();
        if (!sesSonAt || since(t, sesSonAt) > 700) { sesBasAt = t; yaziBekliyor = true; sonDokum = 0; }
        sesSonAt = t;
      }
      if ((uint32_t)peak > txPeakMax) txPeakMax = (uint32_t)peak;   // durum satırı: modele giden ses (yankı silme ve kapıdan sonra)
      if ((uint16_t)peak > gModeleGiden) gModeleGiden = (uint16_t)peak;   // ekranın sol çubuğu (2.9.15)
      if (state == LINK_SPEAK && !spkQuiet && duplexNow()) kapiIzle(peak);
      else kapiKapat();
      if (loud) txLoudFrames++;
      // Konuşma olup olmadığına gelen yazı karar verir (onText). Yerel ses seviyesi klavye tıkırtısını konuşmadan
      // ayıramaz: uyku sayacına ve ekrana karışmaz, yalnızca kaba gecikme ölçümünde kullanılır.
      if (loud) { localSpeechAt = n; localLoudAt = n; }
      if (!tas->sesGonder(frame, MIC_FRAME_SAMPLES)) { onClosed(); return; }
      sentFrames++;
      lastTxAt = n;
      if (state == LINK_SPEAK) break;     // konuşurken adım başına en çok 1 gönderim: gelen ses bekletilmesin
    }
  }

  void sessionStep() {
    uint32_t n = now();

    // 1) gelen mesajlar
    for (int i = 0; i < 24; i++) {
      int r = tas->al();
      if (r == Tasima::YOK) break;
      if (r == Tasima::KAPANDI) { onClosed(); return; }
      if (r == Tasima::SES) {             // ses izinden çözülmüş 24 kHz PCM (WebRTC; WebSocket'te gelmez)
        if (!dropTurn && spkFree() < tas->gelenUzunluk()) {
          if (!blocked) { blocked = true; backpressure++; }
          break;
        }
        blocked = false;
        onAudio(tas->gelen(), tas->gelenUzunluk());
        tas->birak();
        if (state == LINK_IDLE || state == LINK_CONNECTING) return;
        continue;
      }
      // Çalma tamponunda yer yoksa mesaj bekletilir; TCP gönderimi kendiliğinden yavaşlar.
      size_t enCok = protoMaxAudioBytes(tas->gelenUzunluk());
      if (P->rxKat2) enCok = enCok * (size_t)P->rxKat2() / 2;          // 2.9.34: 16 kHz x1,5, G.711 x6
      else if (P->lowRate && P->lowRate()) enCok = enCok * 3 / 2;     // 16 kHz gelir, 24 kHz'e çevrilip yazılır
      if (!dropTurn && spkFree() < enCok) {
        if (!blocked) { blocked = true; backpressure++; }
        break;
      }
      blocked = false;
      if (tas->gelenKesildi()) tagLine("uyarı: %u bayttan büyük mesaj kesildi", (unsigned)tas->gelenKap());
      P->handle((const char *)tas->gelen(), tas->gelenUzunluk(), *this);
      tas->birak();
      if (state == LINK_IDLE || state == LINK_CONNECTING) return;
    }
    n = now();                            // mesajlar işlenirken zaman damgaları güncellendi

    // 2) komutlar
    if (reqSleep) {
      reqSleep = false;
      tagLine("oturum kapatıldı");
      spkFlush();
      toIdle();
      return;
    }
    if (reqInterrupt) {
      reqInterrupt = false;
      if (state == LINK_SPEAK) {
        logLine("[nova]  söz kesildi (buton)");
        uint32_t heard = playedMs();                         // kullanıcının gerçekten duyduğu kadarı
        tutAt = 0;
        spkFlush();
        atilaniAyir();
        dropCaptions();
        turnRefAt = turnFirstTextAt = turnFirstAudioAt = 0;
        turnPlayLogged = false;
        // Sağlayıcı destekliyorsa üretimi durdur ve cevabı duyulan yerde kırp (OpenAI)
        for (int part = 0; part < 4 && tas->acik(); part++) {
          size_t len = P->buildInterrupt(tas->txTampon(), tas->txKap(), part, heard);
          if (!len) break;
          tas->olayGonder(len);
        }
        if (!genDone) { dropTurn = true; dropSince = n; }   // turun kalan sesi gelince atılacak
        flushLines();
        enterListen(true);
      }
    }
    if (state == LINK_SPEAK) {
      uint32_t h = echoNetHeldMs();
      if (h > netEnCok) netEnCok = h;
    }
    if (ovBekleAt && (state != LINK_SPEAK || spkQuiet)) ovBekleAt = 0;
    if (ovBekleAt && since(n, ovBekleAt) >= GPTLIVE_SOZ_BEKLE_MS) {
      ovBekleAt = 0;
      sozKarari(n, true);                 // devamı gelmedi: eldeki sözle karar
    }
    if (state == LINK_SPEAK && !spkQuiet && !tutAt && duplexNow() && !kesmeModelde &&
        GPTLIVE_DEVICE_CUT >= 1 && GPTLIVE_FAST_CUT_MS > 0 && !reqVoiceCut) {
      bool lateTail = since(n, speakAt) <= GPTLIVE_BARGE_GUARD_MS ||
                      (preSpeechUserText && lineAt[1] && since(n, lineAt[1]) < 1200);
      uint32_t held = echoNetHeldMs();
      // Yazısı onay ("evet, evet, aynen") ya da Nova'nın yankısı çıktıysa süre tek başına yetmez (2.9.39)
      uint32_t esik = overlapAt && (ovOnay || ovYanki) ? GPTLIVE_FAST_CUT_ONAY_MS : GPTLIVE_FAST_CUT_MS;
      if (hizliYasakAt && since(n, hizliYasakAt) > GPTLIVE_HIZLI_YASAK_MS) hizliYasakAt = 0;
      if (!lateTail && !hizliYasakAt && held >= esik) {
        if (!overlapAt) {
          overlapAt = n;
          overlapLoudAt = 0;
          overlaps++;
          ovSifirla();
        }
        ovBekleAt = 0;
        reqFastCut = true;
        fastCutMs = held;
        reqVoiceCut = true;
      }
    }
    if (reqVoiceCut) {
      reqVoiceCut = false;
      bool hizli = reqFastCut;
      uint32_t hizliMs = fastCutMs;
      reqFastCut = false;
      fastCutMs = 0;
      bool kesin = GPTLIVE_GERI_AL_MS == 0 || (genDone && !hizli) || sozkesme::kesinKes(kararMetni());
      if (state == LINK_SPEAK && tutAt) {
        if (kesin) {
          logLine("[kesme] söz kesin: \"%s\"", kararMetni());
          kes(n, since(n, rxLoudAt) <= GPTLIVE_END_GAP_MS);   // model çoktan sustuysa atılacak ses yok: yeni cevabı yutma (2.9.41)
        }
      } else if (state == LINK_SPEAK && !spkQuiet) {
        // Nova BARGE_FADE_MS içinde yumuşakça susar. Söz kesinse ("dur", bir cümle) ses atılır. Değilse bekletilir ve
        // tutAdim() modele bakarak karar verir: model de susarsa atılır, konuşmayı sürdürürse Nova devam eder (2.9.39).
        voiceCuts++;
        olaylar++;
        if (hizli)
          logLine("[nova]  söz kesildi (hızlı kesme: %u ms net söz; tamponda %u ms ses sönümlendi)",
                  (unsigned)hizliMs, (unsigned)spkBufferedMs());
        else
          logLine("[nova]  söz kesildi (araya girdin: \"%s\"; tamponda %u ms ses sönümlendi; hızlı kesme sayacı en çok %u ms)",
                  ovText, (unsigned)spkBufferedMs(), (unsigned)netEnCok);
        kesmeCizgisi(n);
        if (kesin) {
          kes(n, !genDone);
        } else {
          spkHold(BARGE_FADE_MS);
          tutAt = n | 1;
        }
      }
    }
    if (tutAt && state == LINK_SPEAK) tutAdim(n);
    if (pendingText[0] && (state == LINK_LISTEN || state == LINK_THINK)) sendPendingText();
    if (pendingNote[0] && (state == LINK_LISTEN || state == LINK_THINK)) sendPendingNote();
    if (toolN) runTools(n);
    if (dropTurn && since(n, dropSince) > 15000) dropTurn = false;
    // "Cevap bitti" işareti gelmez: kesilen turun sesi, akış durunca atılmış sayılır.
    if (dropTurn && since(n, dropSince) > GPTLIVE_END_GAP_MS && since(n, rxLoudAt) > GPTLIVE_END_GAP_MS) {
      dropTurn = false;
      reportOverlap();                  // kesilen turun akışı durdu: model ne kadar sonra sustu
    }
    // Yazıların da bitiş işareti yok: bir süre yeni parça gelmeyen ve mikrofonda konuşma sürmeyen satır Serial'e basılır.
    if (lineBuf[1][0] && since(n, lineAt[1]) > GPTLIVE_THINK_AFTER_MS && (!localLoudAt || since(n, localLoudAt) > 600)) flushLine(true);
    if (state != LINK_SPEAK && lineBuf[0][0] && since(n, lineAt[0]) > 1200) flushLine(false);
    // Sunucunun cihazdan beklediği yanıt varsa gönder (arka model yokken devredilen iş)
    if (P->buildPending && tas->acik()) {
      for (int k = 0; k < 4; k++) {
        size_t len = P->buildPending(tas->txTampon(), tas->txKap());
        if (!len) break;
        tas->olayGonder(len);
      }
    }

    if (kapandiAt && since(n, kapandiAt) > 500) { onClosed(); return; }

    // 3) duruma göre
    if (state == LINK_SPEAK && tutAt) {
      // ses bekletiliyor: bitiş ve altyazı hesabı durur, kararı tutAdim() verir
    } else if (state == LINK_SPEAK) {
      showCaptions(false);
      bool ended = audioTakePlayEnd();
      if (audioTakePlayStart() && !turnPlayLogged) {
        turnPlayLogged = true;
        testOlay(TO_HOPARLOR);
        akisSatiri(n, false);
      }
      if (!genDone && since(n, speakAt) > GPTLIVE_NOISE_CHECK_MS && since(n, lineAt[0]) > GPTLIVE_NOISE_CHECK_MS &&
          since(n, winAt) < 2000 && (winMax > winPrevMax ? winMax : winPrevMax) < GPTLIVE_NOISE_MAX_RMS) {
        // Ses "konuşma" eşiğini aşıyor ama düşük seviyeli ve yazısı yok: sunucu susarken hışırtı
        // yolluyor demektir. Eşik yükseltilir; yoksa cihaz hep "konuşuyor" kalır, mikrofon açılmaz.
        uint32_t lvl = winMax > winPrevMax ? winMax : winPrevMax;
        // 2.9.9: üst sınır var; eşik konuşma seviyesine (~1840) yaklaşınca kısık heceler sessizlik sayılıyordu (inceleme D5)
        uint32_t yeni = lvl * 2 < GPTLIVE_SILENCE_RMS_MAX ? lvl * 2 : GPTLIVE_SILENCE_RMS_MAX;
        if (yeni > outSilenceRms) outSilenceRms = yeni;
        tagLine("not: %u sn'dir yazısı olmayan, düşük seviyeli ses geliyor (seviye %u). Konuşma sayılmayacak; sessizlik eşiği %u yapıldı.",
                (unsigned)(GPTLIVE_NOISE_CHECK_MS / 1000), (unsigned)lvl, (unsigned)outSilenceRms);
        genDone = true;
        spkFlush();
        finishSpeak();
        return;
      }
      if (!genDone && since(n, lastAudioAt) > GPTLIVE_END_GAP_MS) {
        // Bitiş işareti gelmez: bir süredir sesli parça gelmediyse cevap bitmiş sayılır.
        // Tampon sıfırlanmaz (spkFlush çağrılmaz): model cümle ortasında duraksadıysa yeni ses geldiğinde
        // ön tamponu baştan doldurmak zorunda kalmadan kesintisiz devam eder.
        genDone = true;
        uint32_t tailMs = (uint32_t)((uint64_t)tailSilentBytes * 1000 / (2 * SPK_RATE));
        spkMarkEnd();
        if (spkBufferedMs() <= tailMs) speakerQuiet(n);
      }
      if (ended && genDone && !spkQuiet) speakerQuiet(n);
      // Hoparlör sustu ve yeterince uzun süredir ses gelmiyor: cevap bitti.
      if (spkQuiet && (userCutPause || since(n, lastAudioAt) > GPTLIVE_ANSWER_END_MS)) { finishSpeak(); return; }
      if (genDone && spkBufferedMs() == 0 && since(n, lastAudioAt) > 2500) { finishSpeak(); return; }
      if (!genDone && since(n, lastAudioAt) > 15000) {
        tagLine("cevap yarım kaldı (15 sn ses gelmedi)");
        spkMarkEnd();
        genDone = true;
        finishSpeak();
        return;
      }
    } else {
      if (byePending && since(n, byeAt) > LINK_BYE_WAIT_MS) { byeClose(); return; }      // vedaya cevap gelmedi
      if (lagRefreshDue(n)) {
        lagRefreshes++;
        lagRefreshAt = n;
        uint32_t rtt = tas->sayac().rttSon, yas = tas->yoklamaYasi(), lag = rtt > yas ? rtt : yas;
        tagLine("ağ gecikmesi %u ms, %u sn'dir sürüyor: bağlantı yenileniyor (bu oturumda %d. kez)", (unsigned)lag,
                (unsigned)(since(n, lagSince) / 1000), lagRefreshes);
        flushLines();
        spkFlush();
        closeSession();
        // Biçim eski oturum kapandıktan sonra değişir: kapanırken gelen 24 kHz ses 16 kHz diye çözülmesin
        if (GPTLIVE_LOWRATE_KEEP_MS > 0 && P->setLowRate && P->lowRate) {
          if (!P->lowRate()) {
            P->setLowRate(true);
            logLine("[bağ] kötü ağ kipi: Nova'nın sesi 16 kHz'e indi (ağda ~43 KB/sn, 24 kHz'te ~64 KB/sn); %u dk sürecek",
                    (unsigned)(GPTLIVE_LOWRATE_KEEP_MS / 60000));
          }
          lowRateUntil = n + GPTLIVE_LOWRATE_KEEP_MS;
          if (!lowRateUntil) lowRateUntil = 1;
        }
        beginConnect(true);
        return;
      }
      if (state == LINK_LISTEN && userTurnOpen && since(n, lineAt[1]) > GPTLIVE_THINK_AFTER_MS &&
          (!localLoudAt || since(n, localLoudAt) > 600)) {
        state = LINK_THINK;               // kullanıcının yazısı ve sesi durdu: cevap bekleniyor
        thinkSince = n;
        userTurnOpen = false;
      }
      // Sunucu "konuşma sürüyor" diyorsa uyku sayacı bekler; işaret takılı kalırsa üst sınır keser.
      // Arka model bir işi sürdürürken (arama 10-20 sn sürebiliyor) oturum sessizlik yüzünden kapatılmaz.
      bool backendWait = backendAt && since(n, backendAt) < LINK_BACKEND_WAIT_MS;
      if (state == LINK_THINK && !backendWait && since(n, thinkSince) > LINK_THINK_MAX_MS) state = LINK_LISTEN;   // cevap gelmedi: yalnızca ekran değişir
      // Kısa kapanış: cevap soruyla bitmedi, ardından kimse konuşmadı. Mikrofonda yeni bir ses varsa (konuşmaya
      // başlamış olabilir, yazısı henüz gelmedi) biraz daha beklenir; klavye bunu en çok normal uyku süresine uzatır.
      if (shortDeadline && state == LINK_LISTEN && !backendWait && !userTurnOpen && !holding(n) &&
          after(n, shortDeadline)) {
        if (localLoudAt && since(n, localLoudAt) < 1500) {
          shortDeadline = n + 1000;
        } else {
          tagLine("cevap soruyla bitmedi ve %u sn konuşulmadı, oturum kapatıldı. %s",
                  (unsigned)((since(n, armedAt) + 500) / 1000), wakeHint());
          toIdle();
          return;
        }
      }
      if (!testNow() && !backendWait) {     // 2.9.40: ücret sınırı
        bool cevapsiz = since(n, novaSonAt) > (holding(n) ? 2 : 1) * (uint32_t)LINK_CEVAPSIZ_MS;
        bool uzun = since(n, konusmaBasAt) > LINK_KONUSMA_EN_COK_MS && since(n, lineAt[1]) > 1500;
        if (cevapsiz || uzun) {
          tagLine(cevapsiz ? "%u dk'dır söz geliyor ama Nova cevap vermedi (televizyon ya da sohbet olabilir), oturum kapatıldı. %s"
                           : "konuşma %u dk sürdü (ücret sınırı), oturum kapatıldı. %s",
                  (unsigned)(since(n, cevapsiz ? novaSonAt : konusmaBasAt) / 60000), wakeHint());
          toIdle();
          return;
        }
      }
      if (state == LINK_LISTEN && !backendWait && !holding(n) &&
          (after(n, quietDeadline) || after(n, idleDeadline))) {
        tagLine("%u sn konuşma yok, oturum kapatıldı. %s", (unsigned)((since(n, armedAt) + 500) / 1000), wakeHint());
        toIdle();
        return;
      }
    }
    if (reconnects && since(n, stableSince) > 60000) reconnects = 0;

    // 4) mikrofon
    pumpMic(n);

    // 5) bağlantıyı canlı tut
    if (tas->acik() && since(now(), lastTxAt) > 15000) { tas->yokla(); lastTxAt = now(); }
    // Oturumda 2 sn'de bir ping: ses takılınca gidiş-dönüş süresi de uzuyorsa yol (ağ) yavaştır;
    // süre normalken ses gelmiyorsa sunucu (model) yavaştır. Durum satırına yazılır.
    if (sessOpen && tas->acik() && state != LINK_CONNECTING && since(now(), pingAt) >= 2000) { pingAt = now(); tas->yokla(); }
  }

  // Ağ birikmesi (2.9.2): ping ya da cevapsız pingin yaşı GPTLIVE_LAG_HOLD_MS boyunca eşiğin üstündeyse ve
  // kimse konuşmuyorsa (Nova'nın sözü bitti, kullanıcının sesi ve yazısı yok) bağlantı yenilenir.
  bool lagRefreshDue(uint32_t n) {
    if (!GPTLIVE_LAG_RTT_MS || !sessOpen || !tas->acik() || testNow()) { lagSince = 0; return false; }
    uint32_t rtt = tas->sayac().rttSon, yas = tas->yoklamaYasi(), lag = rtt > yas ? rtt : yas;
    if (lag < GPTLIVE_LAG_RTT_MS) { lagSince = 0; return false; }
    if (!lagSince) lagSince = n ? n : 1;
    if (since(n, lagSince) < GPTLIVE_LAG_HOLD_MS || !after(n, lagArmAt)) return false;
    if (lagRefreshes >= GPTLIVE_LAG_MAX || (lagRefreshAt && since(n, lagRefreshAt) < GPTLIVE_LAG_COOLDOWN_MS)) return false;
    bool backendWait = backendAt && since(n, backendAt) < LINK_BACKEND_WAIT_MS;
    bool userQuiet = !localLoudAt || since(n, localLoudAt) > 1500;
    return state == LINK_LISTEN && genDone && !userTurnOpen && !byePending && !backendWait &&
           userQuiet && spkBufferedMs() == 0;
  }

  void drainMic() {
    for (int i = 0; i < 4 && micReadFrame((uint8_t *)frame); i++) {}
  }

  void wakeDisarm() {
    if (wakeArmed && h.wakeArm) h.wakeArm(false);
    wakeArmed = false;
  }

  // Uykuda mikrofon: uyandırma sözü açıksa motora verilir, değilse atılır.
  // WiFi bağlanmadan (netUp) motor kurulmaz: açılışta ağ servisleri kurulurken iç RAM'i ortadan bölmesin.
  void idleMic() {
    uint32_t n = now();
    if (reqWakeRearm) { reqWakeRearm = false; wakeDisarm(); }
    bool use = h.wakeFeed && h.wakeArm && wakeEnabled && netUp && micOk && !hold && !netBusy;
    if (!use && wakeArmed) wakeDisarm();
    if (wakeArmAt && after(n, wakeArmAt)) wakeArmAt = 0;     // 0: bekleme yok (eski an 25 gün sonra "gelecek" sayılmasın)
    if (use && !wakeArmed && !wakeArmAt) {
      wakeArmed = h.wakeArm(true);
      if (!wakeArmed) wakeArmAt = n + 30000;     // kurulamadı: bir süre sonra yeniden dene
    }
    for (int i = 0; i < 4 && micReadFrame((uint8_t *)frame); i++) {
      bool motor = use && wakeArmed;
      if (!motor && !(h.idleAudio && micOk)) continue;
      for (int j = 0; j < MIC_FRAME_SAMPLES; j++) {     // modele giden sesle aynı seviye
        int32_t v = ((int32_t)frame[j] * MIC_UPLINK_GAIN_Q8) >> 8;
        frame[j] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
      }
      bool duydu = motor && h.wakeFeed(frame, MIC_FRAME_SAMPLES);
      if (h.idleAudio && micOk) h.idleAudio(frame, MIC_FRAME_SAMPLES, duydu);   // örnek kaydı (2.9.31)
      if (duydu && h.wakeCountOnly && h.wakeCountOnly()) continue;   // kayıt sürüyor: oturum açılmaz, idleAudio sayar
      if (duydu) {
        wakeHits++;
        logLine("[uyan] \"Hey Nova\" duyuldu (açılıştan beri %u. kez), bağlanılıyor", (unsigned)wakeHits);
        reqWake = true;
        break;
      }
    }
  }

  void loop() {
    if (reqNote) {
      reqNote = false;
      // Önceki bildirim henüz gitmediyse (bağlanırken, Nova konuşurken) üstüne yazılmaz, arkasına eklenir
      if (pendingNote[0]) {
        utf8Ekle(pendingNote, sizeof(pendingNote), "\n", noteBuf);
        tagLine("bildirim: öncekisi henüz gitmedi, ikisi birlikte gidecek");
      } else {
        utf8Kopyala(pendingNote, sizeof(pendingNote), noteBuf);
      }
      if (state == LINK_IDLE) reqWake = true;
    }
    if (reqSay) {
      reqSay = false;
      utf8Kopyala(pendingText, sizeof(pendingText), sayBuf);
      if (state == LINK_IDLE) reqWake = true;
    }
    switch (state) {
      case LINK_IDLE:
        if (reqTasSet) {
          reqTasSet = false;
          tas = reqTas ? reqTas : &wsTas;
        }
        idleMic();
        reqSleep = false;
        reqInterrupt = false;
        if (hold) reqWake = false;          // kablosuz yükleme sürüyor: bağlanılmaz
        if (reqWake) {
          reqWake = false;
          wakeDisarm();                     // uyandırma motoru kalkar: iç RAM şifreli bağlantıya kalsın
          beginConnect(false);              // önce uyanma sesi ve ön kayıt, sonra WiFi'yi uyandırma
          if (h.beforeConnect) h.beforeConnect();
        }
        break;
      case LINK_CONNECTING:
        if (onTopla) onOku(); else drainMic();
        reqWake = false;
        reqInterrupt = false;
        if (hold) { tagLine("bakım (kablosuz yükleme): bağlantı bırakıldı"); toIdle(); break; }
        connectStep();
        break;
      default:
        reqWake = false;
        if (hold) { tagLine("bakım (kablosuz yükleme): oturum kapatıldı"); toIdle(); break; }
        sessionStep();
        break;
    }
  }
};

Link L;

}  // namespace

uint16_t linkModeleGiden() {
  uint16_t v = gModeleGiden;
  gModeleGiden = 0;
  return v;
}

bool linkBegin(WsTransport *t, const LinkHooks &hooks) {
  L.t = t;
  L.h = hooks;
  uint8_t *rx = (uint8_t *)hooks.bigAlloc(WS_RX_BYTES);
  uint8_t *tx = (uint8_t *)hooks.bigAlloc(WS_TX_BYTES);
  L.sysText = (char *)hooks.bigAlloc(SYS_CAP);
  L.backendBuf = (char *)hooks.bigAlloc(BACKEND_CAP);
  L.toolQ = (Link::ToolCall *)hooks.bigAlloc(sizeof(Link::ToolCall) * TOOLQ_N);
  L.toolOut = (char *)hooks.bigAlloc(TOOL_OUT_CAP);
  L.hist = (Link::Hist *)hooks.bigAlloc(sizeof(Link::Hist) * GPTLIVE_HISTORY_LINES);
  // Büyük tamponlar PSRAM'de (bigAlloc): iç RAM şifreli bağlantıya ve WiFi'ye kalsın
  L.caps = (Link::Caption *)hooks.bigAlloc(sizeof(Link::Caption) * Link::CAP_N);
  L.lineBuf = (char (*)[640])hooks.bigAlloc(sizeof(L.lineBuf[0]) * 2);
  L.frame = (int16_t *)hooks.bigAlloc(MIC_FRAME_BYTES);
  if (ON_KAYIT_MS > 0) L.onBuf = (int16_t *)hooks.bigAlloc((size_t)Link::ON_N * MIC_FRAME_BYTES);   // yoksa ön kayıt kapalı
  if (!rx || !tx || !L.sysText || !L.backendBuf || !L.toolQ || !L.toolOut || !L.hist || !L.caps || !L.lineBuf || !L.frame) return false;
  L.sysText[0] = 0;
  L.lineBuf[0][0] = L.lineBuf[1][0] = 0;
  L.wsTas.basla(t, rx, WS_RX_BYTES, tx, WS_TX_BYTES, hooks.nowMs, hooks.rnd, hooks.idle, L.P->buildAudio);
  L.wsTas.usSaatKur(hooks.usNow);
  L.tas = &L.wsTas;
  gptlive::setFirstEventLog(GPTLIVE_LOG_FIRST_EVENTS);
  return true;
}

void linkLoop() { L.loop(); }
bool linkBostaDinle() {
  if (L.state == LINK_IDLE && !L.reqWake) L.idleMic();
  return L.reqWake || L.reqNote || L.reqSay || L.state != LINK_IDLE;
}

Tasima *linkTasimaKullan(Tasima *t) {
  if (L.state != LINK_IDLE) return nullptr;         // oturum sürerken değişmez
  Tasima *eski = L.tas;
  L.tas = t ? t : &L.wsTas;
  return eski;
}
void linkTasimaIste(Tasima *t) { L.reqTas = t; L.reqTasSet = true; }
const char *linkTasimaAdi() { return L.tas ? L.tas->ad() : "websocket"; }
void linkSayaclar(uint32_t *giden, uint32_t *gelen, uint64_t *kodUs, uint32_t *kodMs) {
  TasimaSayac s;
  if (L.tas) s = L.tas->sayac();
  *giden = s.agGiden;
  *gelen = s.agGelen;
  *kodUs = s.kodUs;
  *kodMs = s.kodMs;
}

const char *linkProviderName() { return "OpenAI (GPT-Live)"; }
const char *linkModelName() { return L.endpoint().model; }
bool linkKeyPresent() {
  const char *k = OPENAI_API_KEY;
  return k[0] && !strstr(k, "BURAYA") && strlen(k) >= 20;
}
void linkSetNetUp(bool up) { L.netUp = up; }
void linkSetMicOk(bool ok) { L.micOk = ok; }
void linkWake() { if (L.state == LINK_IDLE) L.reqWake = true; }
void linkSleep() { if (L.state != LINK_IDLE) L.reqSleep = true; }

void linkButton() {
  switch (L.state) {
    case LINK_IDLE:  L.reqWake = true; break;
    case LINK_SPEAK: L.reqInterrupt = true; break;
    default:         L.reqSleep = true; break;
  }
}

void linkNotify(const char *text) {
  if (L.reqNote) utf8Ekle(L.noteBuf, sizeof(L.noteBuf), "\n", text);   // önceki henüz alınmadı: ezilmesin (2.9.39)
  else utf8Kopyala(L.noteBuf, sizeof(L.noteBuf), text);
  L.reqNote = true;
}

void linkSay(const char *text) {
  utf8Kopyala(L.sayBuf, sizeof(L.sayBuf), text);   // harf sınırında keser (inceleme C1)
  L.reqSay = true;
}

void linkSetVerbose(bool on) { L.verbose = on; }
void linkSetWakeEnabled(bool on) { L.wakeEnabled = on; }
bool linkOnKayitta() { return L.onTopla; }
void linkWakeRearm() { L.reqWakeRearm = true; }
void linkSetHold(bool on) { L.hold = on; }
void linkSetNetBusy(bool on) { L.netBusy = on; }
void linkSetBargeIn(bool on) { L.bargeIn = on; }
void linkSetKesmeModelde(bool on) { L.kesmeModelde = on; }
bool linkKesmeModelde() { return L.kesmeModelde; }
bool linkBargeIn() { return L.bargeIn; }
void linkSetVoice(const char *voice) {
  L.voiceOv = voice;
  L.voiceOff = false;                   // yeni ses: sunucu yeniden denesin
}
const char *linkVoiceName() { return L.voiceName(); }
void linkSetModel(const char *model) {
  L.modelOv = model;
  L.modelYedek = false;                 // kullanıcının seçimi: yedekten çık, sunucu yeniden denesin
  L.voiceOff = L.eagerOff = false;      // eski modelin reddettiği ses ve atılganlık yenisinde geçerli olabilir (2.9.40)
}
bool linkModelYedekte() { return L.modelYedek; }
void linkSetSpeechEagerness(const char *e) {
  L.eagerOv = e;
  L.eagerOff = false;
}
const char *linkSpeechEagerness() { return L.eagerName(); }
bool linkVerbose() { return L.verbose; }
LinkState linkState() { return L.state; }

gecikme::Asama linkAsama() {
  switch (L.state) {
    case LINK_CONNECTING: return L.phase == Link::PH_SETUP ? gecikme::KURULUM : gecikme::BAGLANTI;
    case LINK_LISTEN: return gecikme::DINLIYOR;
    case LINK_THINK: return gecikme::DUSUNUYOR;
    case LINK_SPEAK: return gecikme::KONUSUYOR;
    default: return gecikme::UYKU;
  }
}
uint32_t linkBackendSince() {
  uint32_t b = L.backendAt;
  if (!b || L.state == LINK_IDLE || L.since(L.now(), b) >= LINK_BACKEND_WAIT_MS) return 0;
  return b;
}

const char *linkStateName() {
  switch (L.state) {
    case LINK_IDLE:       return "uyku";
    case LINK_CONNECTING: return "bağlanıyor";
    case LINK_LISTEN:     return "dinliyor";
    case LINK_THINK:      return "düşünüyor";
    case LINK_SPEAK:      return "konuşuyor";
  }
  return "?";
}

uint32_t linkOlaySayaci() { return L.olaylar; }

void linkPrintStats() {
  const TasimaSayac ts = L.tas->sayac();
  float live = L.bootSeconds + (L.sessOpen ? L.since(L.now(), L.sessStartAt) / 1000.0f : 0);
  // Alım hızı (2.9.3): son satırdan beri gelen veri. 24 kHz akış gerçek zamanda ~62 KB/sn ister; altında kalırsa
  // gelen ses gittikçe geride kalır (ping de büyür).
  static uint32_t prevBytes = 0, prevAt = 0;
  uint32_t nowMs = L.now(), rate = 0;
  if (ts.alinanBayt < prevBytes) prevBytes = 0;                 // yeni bağlantı: sayaç baştan
  if (prevAt && nowMs != prevAt) rate = (uint32_t)((uint64_t)(ts.alinanBayt - prevBytes) * 1000 / (nowMs - prevAt) / 1024);
  prevBytes = ts.alinanBayt;
  prevAt = nowMs;
  logLine("[bağ] %s %s | tampon %u ms | alınan %u KB (%u KB/sn), %u mesaj (en büyük %u B) | giden %u çerçeve + %u sessizlik | gelen sessizlik %.0f sn (en yüksek seviye %u, eşik %u) | modele giden tepe %u (%u yüksek çerçeve) | ping %u ms, en çok %u (%u pong, %u kayıp) | tur %u | bekletme %u | taşma %u | mik taşma %u | geri alınan kesme %u | geç gelen ses %u, Nova duraksaması %u | üst üste %u (model sustu %u, yankı %u) | ses %u kHz | bağlı kalınan %.1f dk (~%.2f $)",
       L.P->name, linkStateName(), (unsigned)spkBufferedMs(), (unsigned)(ts.alinanBayt / 1024), (unsigned)rate,
       (unsigned)ts.alinanMesaj, (unsigned)ts.enBuyukMesaj, (unsigned)L.sentFrames, (unsigned)L.silentFrames,
       L.droppedSilentBytes / (2.0f * SPK_RATE),
       (unsigned)L.silentMaxRms, (unsigned)L.outSilenceRms, (unsigned)L.txPeakMax, (unsigned)L.txLoudFrames,
       (unsigned)ts.rttSon, (unsigned)ts.rttEnCok, (unsigned)ts.pong, (unsigned)ts.kayipYoklama, (unsigned)L.turns,
       (unsigned)L.backpressure, (unsigned)spkOverflowCount(), (unsigned)(micDropCount() - L.micDropBase), (unsigned)L.tutGeri,
       (unsigned)L.netLate, (unsigned)L.modelPauses,
       (unsigned)L.overlaps, (unsigned)L.overlapStops, (unsigned)L.yankilar,
       (unsigned)(gptlive::etkinHiz() / 1000), live / 60.0f, live / 60.0f * GPTLIVE_USD_PER_MIN);   // 2.9.34: 24 / 16 / 8 (G.711)
  L.txPeakMax = L.txLoudFrames = 0;
  L.tas->rttEnCokSifirla();
}
