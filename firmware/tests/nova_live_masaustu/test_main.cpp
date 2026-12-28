// Masaüstü testi: bağlantı mantığı (link.cpp + gptlive.cpp) sahte bir GPT-Live sunucusuyla.
// Sunucu süreç içinde sahte: WebSocket yükseltmesini kabul eder, "session.start"a "session.started" der,
// gelen ses ve yazı mesajlarını sayar. Zaman sahte (fakeNow), her şey tek iş parçacığında.
#include "link.h"
#include "config.h"
#include "audio.h"
#include "gptlive.h"
#include "tasima.h"
#include "rtc_govde.h"
#include "play_engine.h"
#include "sozkesme.h"
#include "uyanma_ornek.h"
#include "ees475_kosucu.h"
#include <math.h>
#include <string>
#include <vector>

uint32_t fakeNow = 1000;
static int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { fails++; printf("  !! BASARISIZ (%s:%d): ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

// Mesajdaki ses alanının (base64) içinde sıfır olmayan bayt var mı: mikrofon sesi mi, sessizlik mi
static bool audioNonZero(const std::string &m) {
  size_t p = m.find("\"data\":\"");
  if (p == std::string::npos) p = m.find("\"audio\":\"");
  if (p == std::string::npos) return false;
  p = m.find(':', p) + 2;
  size_t e = m.find('"', p);
  for (size_t i = p; i < e; i++) if (m[i] != 'A' && m[i] != '=') return true;   // "AAAA" = sıfır bayt
  return false;
}

struct FakeServer : WsTransport {
  bool failOpen = false, conn = false, upgraded = false, setupSeen = false;
  std::string req, in, rx, lastSetup;
  size_t rpos = 0;
  int opens = 0, audioMsgs = 0, setups = 0;
  uint32_t firstAudioAt = 0;
  int pings = 0, lastRate = 0;
  bool beklet = false;                 // 2.9.37: session.started gecikir (startYolla ile gönderilir)
  void startYolla() { push("{\"type\":\"session.started\",\"session\":{\"id\":\"s1\"}}"); }
  bool noPong = false;                 // ağ tıkalı: ping gider, pong gelmez
  // 2.9.35: kurulum bu yazıyı içeriyorsa session.started yerine rejectWith (error olayı) döner; tek seferlik
  std::string rejectIf, rejectWith;
  int rejects = 0;
  std::vector<std::string> texts;
  void push(const std::string &msg) {
    std::string f;
    f += (char)0x81;
    if (msg.size() < 126) f += (char)msg.size();
    else { f += (char)126; f += (char)(msg.size() >> 8); f += (char)(msg.size() & 255); }
    rx += f + msg;
  }
  void onMessage(const std::string &m) {
    if (!setupSeen) {
      setupSeen = true;
      setups++;
      lastSetup = m;
      CHECK(m.find("\"session.start\"") != std::string::npos, "ilk mesaj session.start degil: %.120s", m.c_str());
      {
        // Ses hızı: normalde GPTLIVE_AUDIO_RATE, kötü ağ kipinde 16000 (2.9.8)
        lastRate = m.find("\"rate\":16000") != std::string::npos ? 16000 : m.find("\"rate\":24000") != std::string::npos ? 24000
                 : m.find("\"rate\":8000") != std::string::npos && m.find("\"audio/pcmu\"") != std::string::npos ? 8000 : 0;
        CHECK(lastRate != 0, "kurulumda ses hizi yok");
      }
      if (!rejectIf.empty() && m.find(rejectIf) != std::string::npos) {
        rejects++;
        rejectIf.clear();
        push(rejectWith);
        return;
      }
      if (!beklet) startYolla();
      return;
    }
    if (m.find("\"type\":\"session.close\"") != std::string::npos) {
      push("{\"type\":\"session.closed\",\"reason\":\"close_requested\",\"usage\":{\"seconds\":3}}");
      return;
    }
    if (m.find("session.input_audio.append") != std::string::npos) {
      if (audioNonZero(m)) {                 // mikrofon sesi (GPT-Live'da kapalıyken sessizlik de gider)
        if (!audioMsgs) firstAudioAt = fakeNow;
        audioMsgs++;
      }
      return;
    }
    texts.push_back(m);
  }
  void parse() {
    for (;;) {
      if (in.size() < 2) return;
      const uint8_t *b = (const uint8_t *)in.data();
      uint8_t op = b[0] & 15;
      uint64_t len = b[1] & 127;
      size_t p = 2;
      if (len == 126) { if (in.size() < 4) return; len = (b[2] << 8) | b[3]; p = 4; }
      else if (len == 127) { if (in.size() < 10) return; len = 0; for (int i = 0; i < 8; i++) len = (len << 8) | b[2 + i]; p = 10; }
      if (in.size() < p + 4 + len) return;
      const uint8_t *mask = b + p;
      std::string pay(len, 0);
      for (uint64_t i = 0; i < len; i++) pay[i] = (char)(b[p + 4 + i] ^ mask[i & 3]);
      in.erase(0, p + 4 + len);
      if (op == 1) onMessage(pay);
      else if (op == 8) conn = false;
      else if (op == 9) { pings++; if (!noPong) rx += std::string("\x8a\x00", 2); }   // ping -> pong
    }
  }
  bool open(const char *, uint16_t, uint32_t) override {
    opens++;
    if (failOpen) return false;
    conn = true; upgraded = false; setupSeen = false; req.clear(); in.clear(); rx.clear(); rpos = 0;
    return true;
  }
  void close() override { conn = false; }
  bool connected() override { return conn; }
  int available() override { return (int)(rx.size() - rpos); }
  int read(uint8_t *buf, size_t n) override {
    size_t k = rx.size() - rpos < n ? rx.size() - rpos : n;
    memcpy(buf, rx.data() + rpos, k);
    rpos += k;
    return (int)k;
  }
  bool write(const uint8_t *buf, size_t n) override {
    if (!conn) return false;
    if (!upgraded) {
      req.append((const char *)buf, n);
      if (req.find("\r\n\r\n") != std::string::npos) {
        upgraded = true;
        rx += "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n\r\n";
      }
      return true;
    }
    in.append((const char *)buf, n);
    parse();
    return true;
  }
};

static FakeServer srv;
static bool armed = false, wakeTrigger = false, armedAtConnect = true;
static int armCalls = 0, disarmCalls = 0, feeds = 0, chimes = 0, connects = 0;
static uint32_t chimeAt = 0, lastArmAt = 0;

static bool fakeWakeArm(bool on) {
  if (on) { armCalls++; armed = true; lastArmAt = fakeNow; return true; }
  disarmCalls++; armed = false; return false;
}
static bool fakeWakeFeed(const int16_t *, size_t n) {
  CHECK(armed, "motor kurulu degilken ses verildi");
  CHECK(n == MIC_FRAME_SAMPLES, "cerceve boyu %zu", n);
  feeds++;
  if (wakeTrigger) { wakeTrigger = false; return true; }
  return false;
}
static uint32_t fakeChime() { chimes++; chimeAt = fakeNow; return 140; }
static int wakeChimes = 0;
static uint32_t wakeChimeAt = 0, wakeChimeSure = 140;
static uint32_t fakeWakeChime() { wakeChimes++; wakeChimeAt = fakeNow; return wakeChimeSure; }
static void fakeBeforeConnect() { armedAtConnect = armed; connects++; }
static uint32_t hookNow() { return fakeNow; }
static uint32_t hookRnd() { return 12345; }
static void hookIdle() { fakeNow++; }
static bool bigSys = false;
static void hookSys(char *b, size_t cap) {
  if (!bigSys) { snprintf(b, cap, "Adın Nova."); return; }
  // En büyük talimat (2.7.0): kişilik + kişisel profil ~14 KB, dolu hafıza ~11,5 KB, gündem, hava, zamanlayıcılar: ~31 KB
  size_t o = 0;
  while (o + 200 < 31000 && o + 200 < cap) o += (size_t)snprintf(b + o, cap - o, "- (18.10) Kullanıcı hakkında uzunca bir not, \"tırnaklı\" ve Türkçe harfli: şğüöçı.\n");
  snprintf(b + o, cap - o, "SON-ISARET");
}
static void *hookAlloc(size_t n) { return malloc(n); }
// Uyandırma örneği kaydı (2.9.31): nova_live.ino'daki kancaların aynısı
static uyornek::Kayit ornek;
static int ornekDuyulan = 0, ornekParca = 0;
static void fakeIdleAudio(const int16_t *pcm, size_t n, bool heard) {
  ornekParca++;
  if (ornek.durum != uyornek::KAYIT) return;
  if (heard && ornek.duyuldu(MIC_RATE) >= 0) ornekDuyulan++;
  ornek.yaz(pcm, n);
}
static bool fakeWakeCountOnly() { return ornek.durum == uyornek::KAYIT; }

static void run(uint32_t ms) {
  uint32_t end = fakeNow + ms;
  while ((int32_t)(fakeNow - end) < 0) {
    linkLoop();
    fakeNow += linkState() == LINK_IDLE ? 20 : 3;
  }
}
static bool runUntil(LinkState s, uint32_t ms) {
  uint32_t end = fakeNow + ms;
  while ((int32_t)(fakeNow - end) < 0) {
    linkLoop();
    if (linkState() == s) return true;
    fakeNow += linkState() == LINK_IDLE ? 20 : 3;
  }
  return linkState() == s;
}
extern std::string ekranNova;
static bool logHas(const char *s) { return Serial.all.find(s) != std::string::npos; }
static size_t logCount(const char *s) {
  size_t n = 0;
  for (size_t p = 0; (p = Serial.all.find(s, p)) != std::string::npos; p++) n++;
  return n;
}

// Ücret sayacı kancası
static int usageCalls = 0;
static bool usageSpoke = false;
static float usageSec = 0;
static void fakeUsage(float sec, bool spoke) { usageCalls++; usageSpoke = spoke; usageSec = sec; }


// GPT-Live'dan gelen sesli cevap: yüksek seviyeli PCM (GPTLIVE_AUDIO_RATE), base64
static std::string b64(const std::string &in) {
  static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string o;
  size_t i = 0;
  for (; i + 2 < in.size(); i += 3) {
    uint32_t v = ((uint8_t)in[i] << 16) | ((uint8_t)in[i + 1] << 8) | (uint8_t)in[i + 2];
    o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += T[v & 63];
  }
  if (i + 1 == in.size()) { uint32_t v = (uint8_t)in[i] << 16; o += T[v >> 18]; o += T[(v >> 12) & 63]; o += "=="; }
  else if (i + 2 == in.size()) { uint32_t v = ((uint8_t)in[i] << 16) | ((uint8_t)in[i + 1] << 8); o += T[v >> 18]; o += T[(v >> 12) & 63]; o += T[(v >> 6) & 63]; o += '='; }
  return o;
}
static std::string loudAudio(int ms) {
  std::string pcm;
  for (int i = 0; i < GPTLIVE_AUDIO_RATE / 1000 * ms; i++) { int16_t v = (i / 10) & 1 ? 4000 : -4000; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
  return b64(pcm);
}
// GPT-Live model susarken de akışı sürdürür: düşük seviyeli (hışırtı) parça
static std::string silentAudio(int ms) {
  std::string pcm;
  for (int i = 0; i < GPTLIVE_AUDIO_RATE / 1000 * ms; i++) { int16_t v = (i / 2) & 1 ? 12 : -12; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
  return b64(pcm);
}
// Verilen seviyede (kare dalga, RMS = amp) ses parçası
static std::string levelAudio(int ms, int amp) {
  std::string pcm;
  for (int i = 0; i < GPTLIVE_AUDIO_RATE / 1000 * ms; i++) { int16_t v = (i / 6) & 1 ? amp : -amp; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
  return b64(pcm);
}
// Yazı geçerli UTF-8 mi (yarım harf yok)
static bool utf8Gecerli(const std::string &t) {
  for (size_t i = 0; i < t.size();) {
    uint8_t c = (uint8_t)t[i];
    size_t n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 0;
    if (!n || i + n > t.size()) return false;
    for (size_t k = 1; k < n; k++) if (((uint8_t)t[i + k] & 0xC0) != 0x80) return false;
    i += n;
  }
  return true;
}
// Kullanıcının sözü (yazısı) ve ardından Nova'nın sesli cevabı (yazısıyla)
static void liveTurn(const char *user, const char *nova) {
  srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\"") + user + "\"}");
  run(300);
  srv.push(std::string("{\"type\":\"session.output_transcript.delta\",\"delta\":\"") + nova + "\"}");
  srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(300) + "\"}");
}

// Cihaz araçları ve duyulan söz kancaları
static int toolRuns = 0;
static std::string lastToolName, lastToolArgs, lastHeard;
static void fakeTool(const char *name, const char *args, char *out, size_t cap) {
  toolRuns++;
  lastToolName = name;
  lastToolArgs = args;
  snprintf(out, cap, "Ses %%30 yapıldı.");
}
static void fakeHeard(const char *t) { lastHeard = t; }
static std::string lines;
static void fakeLine(bool u, const char *t) { lines += u ? "S:" : "N:"; lines += t; lines += "|"; }
static void fakeBackend(char *b, size_t cap) { snprintf(b, cap, "Arka model talimatı (test)."); }
static const char TEST_TOOLS[] = "[{\"type\":\"function\",\"name\":\"set_volume\",\"description\":\"ses\",\"parameters\":{\"type\":\"object\",\"properties\":{}}}]";
static size_t textsWith(const char *k, size_t from = 0) {
  size_t n = 0;
  for (size_t i = from; i < srv.texts.size(); i++) if (srv.texts[i].find(k) != std::string::npos) n++;
  return n;
}

// Yankı silme kancaları (araya girme)
extern int spkFlushes;
extern int spkSoftFlushes;
extern int spkHolds, spkResumes;
extern int spkLastFadeMs;
extern int fakePrebuf;
extern uint32_t fakeBufferedMs;
extern uint32_t fakeNetHeldMs;
extern size_t spkBytes;
extern bool fakePlayStart;
extern bool fakeIsPlaying;
extern uint32_t fakeMicDrops;
extern int16_t fakeMicAmp;
extern int micDerinAc, micDerinKapa;
extern bool micDerin;
static bool echoOn = false, echoWorks = true;
static int echoOnCalls = 0, echoOffCalls = 0;
static void fakeEchoCancel(bool on) { if (on) echoOnCalls++; else echoOffCalls++; echoOn = on; }
static bool fakeEchoActive() { return echoOn && echoWorks; }

// Nova ms boyunca konuşur (100 ms'de bir sesli parça); bu sırada isteğe bağlı olarak kullanıcının sözü gelir
static void novaSpeaks(int ms, const char *userText = nullptr, int userAt = 500) {
  for (int t = 0; t < ms; t += 100) {
    srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}");
    if (userText && t == userAt)
      srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\"") + userText + "\"}");
    run(100);
  }
}

// EES475 test kipi (2.9.34): koşucu ve sahte ortamı
static ees475::Kosucu kos;
static std::vector<std::string> eesSatir, eesBilgi;
static int eesBitti = 0, eesYol = -1;
static bool tkKipi() { return kos.aktif(); }
static int tkSes(int16_t *f, size_t n, bool b) { return kos.ses(f, n, b); }
static void tkOlay(int o, uint32_t d, const char *y) { kos.olay(o, d, y); }
static uint32_t eesOrnek(int i) { return i < 3 ? 16000 : 0; }          // 1 sn'lik cümleler, s01..s03
static const char *eesKonusan(int) { return "kisi"; }
static bool eesOku(int, uint32_t ilk, int16_t *o, size_t n) {
  for (size_t k = 0; k < n; k++) o[k] = (int16_t)lrintf(3000.0f * sinf(2 * 3.14159265f * 440.0f * (ilk + k) / 16000.0f));
  return true;
}
static bool eesHazirla(int y) {
  eesYol = y;
  if (y == ees475::Y_OPUS) return false;                                  // masaüstünde WebRTC yok: atlanmalı
  gptlive::setBicim(y == ees475::Y_G711 ? gptlive::BICIM_G711 : y == ees475::Y_PCM16 ? gptlive::BICIM_PCM16 : gptlive::BICIM_PCM24);
  return true;
}
static bool eesBosta() { return linkState() == LINK_IDLE; }
static ees475::Sayac eesSayac() { ees475::Sayac s; linkSayaclar(&s.giden, &s.gelen, &s.kodUs, &s.kodMs); return s; }
static uint64_t sahteUs = 0;
static uint64_t eesUs() { return sahteUs += 25; }     // her okumada 25 µs: kodlama 25 µs / 80 ms parça
static uint32_t eesRam() { return 150; }
static void eesSatirYaz(const char *j) { eesSatir.push_back(j); printf("  [ees475] %s\n", j); }
static void eesBilgiYaz(const char *b) { eesBilgi.push_back(b); printf("  [ees475] %s\n", b); }
static void eesBittiF() { eesBitti++; }

int main() {
  LinkHooks h;
  h.testKipi = tkKipi; h.testSes = tkSes; h.testOlay = tkOlay; h.usNow = eesUs;
  h.nowMs = hookNow; h.rnd = hookRnd; h.idle = hookIdle; h.systemText = hookSys; h.bigAlloc = hookAlloc;
  h.wakeArm = fakeWakeArm; h.wakeFeed = fakeWakeFeed; h.readyChime = fakeChime; h.wakeChime = fakeWakeChime; h.beforeConnect = fakeBeforeConnect;
  h.usage = fakeUsage;
  h.idleAudio = fakeIdleAudio; h.wakeCountOnly = fakeWakeCountOnly;
  h.echoCancel = fakeEchoCancel; h.echoActive = fakeEchoActive;
  h.toolsJson = TEST_TOOLS; h.tool = fakeTool; h.heard = fakeHeard; h.line = fakeLine; h.backendText = fakeBackend;
  CHECK(linkBegin(&srv, h), "linkBegin");
  linkSetNetUp(true);
  linkSetVerbose(true);                // testler ayrıntılı kaydın satırlarına bakıyor
  linkSetMicOk(true);

  printf("== 1) uykuda motor kurulur ve ses alır\n");
  run(1000);
  CHECK(armed && armCalls == 1, "kurulmadi (kurulum %d)", armCalls);
  CHECK(feeds >= 10 && feeds <= 14, "1 sn'de %d cerceve verildi", feeds);

  printf("== 2) \"Hey Nova\" -> motor kalkar, bağlanır, hazır sesi, mikrofon sesten sonra açılır\n");
  wakeTrigger = true;
  CHECK(runUntil(LINK_LISTEN, 3000), "dinlemeye gecmedi (durum %s)", linkStateName());
  CHECK(logHas("\"Hey Nova\" duyuldu (açılıştan beri 1. kez)"), "uyanma satiri yok");
  CHECK(!armedAtConnect && connects == 1 && disarmCalls == 1, "baglanirken motor kurulu (bagl %d, kaldirma %d)", connects, disarmCalls);
  CHECK(srv.setups == 1 && chimes == 1, "kurulum %d, hazir sesi %d", srv.setups, chimes);
  CHECK(wakeChimes == 1 && wakeChimeAt < chimeAt, "uyanma sesi %d", wakeChimes);
  int feedsAtListen = feeds;
  run(1000);
  CHECK(srv.audioMsgs > 0 && srv.firstAudioAt >= chimeAt + 190, "ilk ses %u ms sonra gitti (hazir sesi %u)", srv.firstAudioAt - chimeAt, chimeAt);
  CHECK(feeds == feedsAtListen && !armed, "oturumdayken motora ses verildi");

  printf("== 3) sessizlikte oturum kapanır, motor %d ms bekleyip yeniden kurulur\n", WAKE_HOLDOFF_MS);
  CHECK(runUntil(LINK_IDLE, LINK_IDLE_SLEEP_MS + 5000), "uyumadi");
  uint32_t idleAt = fakeNow;
  int a0 = armCalls;
  run(WAKE_HOLDOFF_MS + 200);
  CHECK(armCalls == a0 + 1 && lastArmAt >= idleAt + WAKE_HOLDOFF_MS - 30 && lastArmAt <= idleAt + WAKE_HOLDOFF_MS + 60,
        "yeniden kurulum %d ms sonra (kurulum %d)", (int)(lastArmAt - idleAt), armCalls - a0);

  printf("== 4) 'n' kapalı: motor kalkar, ses verilmez; açınca yeniden kurulur\n");
  linkSetWakeEnabled(false);
  run(300);
  int f0 = feeds;
  run(1000);
  CHECK(!armed && feeds == f0, "kapaliyken motor kurulu ya da ses verildi");
  linkSetWakeEnabled(true);
  linkWakeRearm();
  run(300);
  CHECK(armed, "acinca kurulmadi");

  printf("== 5) yeniden kur (ayar değişti): kaldırılıp hemen kurulur\n");
  int d0 = disarmCalls; a0 = armCalls;
  linkWakeRearm();
  run(200);
  CHECK(disarmCalls == d0 + 1 && armCalls == a0 + 1 && armed, "yeniden kurulmadi (%d/%d)", disarmCalls - d0, armCalls - a0);

  printf("== 5b) uyandırma örneği kaydı: motora giden ses kaydedilir, duyulan söz oturum açmaz, sayılır\n");
  {
    extern int16_t fakeMicAmp;
    int c0 = connects, p0 = ornekParca;
    CHECK(ornek.baslat(true, 2 * MIC_RATE, hookAlloc), "kayit baslamadi");
    run(500);
    CHECK(ornekParca > p0 && ornek.durum == uyornek::KAYIT && ornek.n > 0, "kayda ses gelmedi (%u)", (unsigned)ornek.n);
    wakeTrigger = true;
    run(500);
    CHECK(!wakeTrigger && ornekDuyulan == 1 && ornek.duyulan == 1, "duyulan soz sayilmadi (%d)", ornekDuyulan);
    CHECK(linkState() == LINK_IDLE && connects == c0, "kayit surerken oturum acildi (%s)", linkStateName());
    linkSetWakeEnabled(false);                      // motor kapalıyken de kayıt sürer
    run(500);
    CHECK(!armed && ornek.durum == uyornek::KAYIT, "motor kapaliyken kayit durdu");
    uint32_t nKapali = ornek.n;
    run(1500);
    CHECK(ornek.durum == uyornek::HAZIR && ornek.n == ornek.kap && ornek.n > nKapali, "kayit dolmadi (%u / %u)",
          (unsigned)ornek.n, (unsigned)ornek.kap);
    int16_t bek = (int16_t)(fakeMicAmp * MIC_UPLINK_GAIN_Q8 >> 8);
    CHECK(ornek.tepe == bek && ornek.kirpik == 0 && (ornek.buf[0] == bek || ornek.buf[0] == -bek),
          "kayittaki seviye %d (beklenen %d; yukseltme uygulanmali)", ornek.tepe, bek);
    CHECK(ornek.seviyeDb() > -40.0f && ornek.seviyeDb() < -30.0f, "seviye %.1f dBFS", ornek.seviyeDb());
    CHECK(!fakeWakeCountOnly(), "kayit bitti ama soz hala yalnizca sayiliyor");
    // Durdurma: yarıda kesilen kayıt indirilebilir kalır; tampon yeniden kullanılır
    int16_t *tampon = ornek.buf;
    CHECK(ornek.baslat(false, 2 * MIC_RATE, hookAlloc) && ornek.buf == tampon && ornek.n == 0, "ikinci kayit tamponu");
    linkSetWakeEnabled(true);
    linkWakeRearm();
    run(300);
    ornek.durdur(fakeNow);
    CHECK(ornek.durum == uyornek::HAZIR && ornek.n > 0 && ornek.n < ornek.kap && !ornek.sozlu, "durdurulan kayit (%u)",
          (unsigned)ornek.n);
    ornek.birak(free);
    CHECK(ornek.durum == uyornek::BOS && !ornek.buf, "birakilmadi");
    CHECK(armed, "kayittan sonra motor kurulu degil");
  }

  printf("== 6) bakım (kablosuz yükleme): oturum kapanır, uyandırma ve bağlanma durur\n");
  wakeTrigger = true;
  CHECK(runUntil(LINK_LISTEN, 3000), "ikinci uyanma olmadi");
  linkSetHold(true);
  CHECK(runUntil(LINK_IDLE, 500), "bakimda oturum kapanmadi");
  CHECK(logHas("bakım (kablosuz yükleme): oturum kapatıldı"), "bakim satiri yok");
  run(WAKE_HOLDOFF_MS + 500);
  CHECK(!armed, "bakimda motor kuruldu");
  int c0 = connects;
  linkWake();
  linkSay("merhaba");
  run(2000);
  CHECK(linkState() == LINK_IDLE && connects == c0, "bakimda baglanildi");
  linkSetHold(false);
  run(200);
  CHECK(armed, "bakim bitince motor kurulmadi");

  printf("== 7) bağlantı kurulamazsa uykuya dönülür, motor yeniden kurulur\n");
  srv.failOpen = true;
  wakeTrigger = true;
  run(200);
  CHECK(linkState() == LINK_CONNECTING, "baglanmaya baslamadi (%s)", linkStateName());
  CHECK(runUntil(LINK_IDLE, 120000), "baglanamayinca uykuya donmedi");
  idleAt = fakeNow;
  run(WAKE_HOLDOFF_MS + 200);
  CHECK(armed && lastArmAt >= idleAt + WAKE_HOLDOFF_MS - 30, "basarisiz baglantidan sonra kurulmadi");
  srv.failOpen = false;

  printf("== 8) mikrofon yoksa motor kurulmaz\n");
  linkSetMicOk(false);
  run(300);
  f0 = feeds;
  run(1000);
  CHECK(!armed && feeds == f0, "mikrofonsuz motor calisti");
  linkSetMicOk(true);
  run(300);
  CHECK(armed, "mikrofon gelince kurulmadi");

  printf("== 9) sayfadan yazılı soru: bağlanır ve yazıyı gönderir\n");
  size_t t0 = srv.texts.size();
  linkSay("Bugün hava nasıl?");
  CHECK(runUntil(LINK_LISTEN, 3000) || linkState() == LINK_THINK, "yazili soruda baglanmadi");
  run(500);
  bool sent = false;
  for (size_t i = t0; i < srv.texts.size(); i++) if (srv.texts[i].find("Bugün hava nasıl?") != std::string::npos) sent = true;
  CHECK(sent, "soru sunucuya gitmedi (%zu mesaj)", srv.texts.size() - t0);

  printf("== 10) ses tonu: seçilen ses sonraki oturumun kurulumunda gider, boş seçim varsayılana döner\n");
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  linkSetVoice("cedar");
  CHECK(!strcmp(linkVoiceName(), "cedar"), "ses adi");
  linkSay("Yeni sesinle kendini tanıt.");
  CHECK(runUntil(LINK_LISTEN, 4000), "yeni sesle baglanmadi");
  CHECK(srv.lastSetup.find("\"voice\":\"cedar\"") != std::string::npos, "kurulumda ses yok: %.200s", srv.lastSetup.c_str());
  CHECK(logHas("ses cedar, ayar basamağı"), "baglanti satirinda ses yok");
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  linkSetVoice(nullptr);
  CHECK(!strcmp(linkVoiceName(), GPTLIVE_VOICE), "varsayilan ses adi");
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "varsayilan sesle baglanmadi");
  CHECK(srv.lastSetup.find("\"voice\":\"" GPTLIVE_VOICE "\"") != std::string::npos, "varsayilan ses gitmedi");
  CHECK(srv.lastSetup.find("\"model\":\"" GPTLIVE_MODEL "\"") != std::string::npos, "varsayilan model gitmedi");
  CHECK(srv.lastSetup.find("speech_eagerness") == std::string::npos, "ayarlanmamis speech_eagerness gitti");

  printf("== 10b) 2.9.35: model reddedilirse yedek modelle; speech_eagerness gider, reddedilirse onsuz\n");
  {
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    srv.rejectIf = "\"model\":\"" GPTLIVE_MODEL "\"";
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"type\":\"invalid_request_error\",\"code\":\"invalid_model\","
                     "\"message\":\"The model " GPTLIVE_MODEL " does not exist.\",\"param\":\"session.model\"}}";
    srv.rejects = 0;
    Serial.all.clear();
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "yedek modelle baglanmadi (%s)", linkStateName());
    CHECK(srv.rejects == 1, "ret sayisi %d", srv.rejects);
    CHECK(srv.lastSetup.find("\"model\":\"" GPTLIVE_MODEL_YEDEK "\"") != std::string::npos, "yedek model gitmedi: %.160s",
          srv.lastSetup.c_str());
    CHECK(logHas("modeli kabul edilmedi, yedek model " GPTLIVE_MODEL_YEDEK " ile deneniyor"), "yedek satiri yok");
    CHECK(linkModelYedekte() && !strcmp(linkModelName(), GPTLIVE_MODEL_YEDEK), "yedek durumu");
    CHECK(!logHas("daha sade ayarla") && !logHas("geçmişsiz deneniyor"), "model reddi merdivene gitti");
    // yedekteyken model yine reddedilirse döngü yok: ölümcül (model_not_found) ya da merdiven
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    srv.rejectIf.clear();
    // kullanıcı modeli seçince yedekten çıkılır
    linkSetModel(nullptr);
    CHECK(!linkModelYedekte() && !strcmp(linkModelName(), GPTLIVE_MODEL), "model secimi yedekten cikarmadi");
    linkSetModel("gpt-live-1.1");
    CHECK(!strcmp(linkModelName(), "gpt-live-1.1"), "model secimi");
    linkSetModel(nullptr);

    // sesin reddi (mesajda model adı da geçiyor) model yedeğine değil ses yedeğine gider
    linkSetVoice("yaz");
    srv.rejectIf = "\"voice\":\"yaz\"";
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"code\":\"invalid_value\",\"message\":\"Voice yaz is not "
                     "available for " GPTLIVE_MODEL ".\",\"param\":\"session.audio.output.voice\"}}";
    srv.rejects = 0;
    Serial.all.clear();
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "ses reddinden sonra baglanmadi (%s)", linkStateName());
    CHECK(srv.rejects == 1 && logHas("\"yaz\" sesi kabul edilmedi"), "ses yedegi calismadi");
    CHECK(!logHas("yedek model") && !linkModelYedekte(), "ses reddi modeli yedege aldi");
    CHECK(srv.lastSetup.find("\"model\":\"" GPTLIVE_MODEL "\"") != std::string::npos, "ses modeli degisti");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    linkSetVoice(nullptr);

    linkSetSpeechEagerness("high");
    CHECK(!strcmp(linkSpeechEagerness(), "high"), "atilganlik adi");
    Serial.all.clear();
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "atilganlikla baglanmadi");
    CHECK(srv.lastSetup.find("\"speech_eagerness\":\"high\"") != std::string::npos, "speech_eagerness gitmedi: %.200s",
          srv.lastSetup.c_str());
    CHECK(logHas(", atılganlık high"), "baglanti satirinda atilganlik yok");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    srv.rejectIf = "speech_eagerness";
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"code\":\"unknown_parameter\",\"message\":\"Unknown parameter: "
                     "'session.speech_eagerness'.\",\"param\":\"session.speech_eagerness\"}}";
    srv.rejects = 0;
    Serial.all.clear();
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "atilganlik reddinden sonra baglanmadi (%s)", linkStateName());
    CHECK(srv.rejects == 1 && srv.lastSetup.find("speech_eagerness") == std::string::npos, "onsuz denenmedi");
    CHECK(logHas("speech_eagerness \"high\" kabul edilmedi, onsuz deneniyor"), "atilganlik ret satiri yok");
    CHECK(!linkModelYedekte(), "atilganlik reddi modeli yedege aldi");
    srv.rejectIf.clear();
    linkSetSpeechEagerness(nullptr);
    CHECK(!strcmp(linkSpeechEagerness(), GPTLIVE_SPEECH_EAGERNESS), "atilganlik varsayilana donmedi");
  }

  printf("== 11) kullanıcının sözü listede yok ama Nova \"görüşürüz\" dedi -> oturum kapanır, sayaç işler\n");
  run(1500);
  CHECK(linkState() == LINK_LISTEN, "oturum dinlemiyor (%s)", linkStateName());
  int u0 = usageCalls;
  liveTurn("Artık bitirelim mi", "Tabii, görüşürüz.");
  CHECK(runUntil(LINK_IDLE, 5000), "Nova vedalasti ama oturum kapanmadi (%s)", linkStateName());
  CHECK(logHas("Nova vedalaştı"), "Nova veda satiri yok");
  CHECK(usageCalls == u0 + 1 && usageSpoke && usageSec > 2.5f, "sayac: cagri %d, konustu %d, %.1f sn", usageCalls - u0, usageSpoke, usageSec);

  printf("== 12) Nova birine selam iletirken \"kendine iyi bak\" der: oturum kapanmaz\n");
  run(WAKE_HOLDOFF_MS + 300);
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  run(1500);
  size_t v0 = logCount("Nova vedalaştı");
  liveTurn("Arkadaşıma selam söyler misin", "Selam, kendine iyi bak.");
  run(4000);
  CHECK(linkState() != LINK_IDLE && logCount("Nova vedalaştı") == v0, "selamda oturum kapandi (%s)", linkStateName());
  CHECK(logHas("[nova] Selam, kendine iyi bak."), "Nova satiri yok");

  printf("== 13) konuşmasız oturum sayaçta ayrı sayılır\n");
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  run(WAKE_HOLDOFF_MS + 300);
  u0 = usageCalls;
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  run(1000);
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  CHECK(usageCalls == u0 + 1 && !usageSpoke, "konusmasiz oturum: cagri %d, konustu %d", usageCalls - u0, usageSpoke);

  printf("== 14) araya girme kapalı (varsayılan): Nova konuşurken modele yalnızca sessizlik gider, yankı silme kurulmaz\n");
  CHECK(!linkBargeIn(), "varsayilan acik");
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  run(1000);
  CHECK(echoOnCalls == 0, "kapaliyken yanki silme istendi");
  novaSpeaks(300);
  CHECK(linkState() == LINK_SPEAK, "Nova konusmuyor (%s)", linkStateName());
  a0 = srv.audioMsgs;
  int fl0 = spkFlushes;
  novaSpeaks(1000, "dur bir saniye");
  CHECK(srv.audioMsgs == a0, "kapaliyken konusma sirasinda mikrofon gitti (%d)", srv.audioMsgs - a0);
  CHECK(spkFlushes == fl0 && !logHas("araya girdin"), "kapaliyken soz kesildi");
  run(3000);
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");

  printf("== 15) araya girme açık: Nova konuşurken mikrofon gider; gerçek söz Nova'yı keser, onay sesi kesmez (2.9.7)\n");
  linkSetBargeIn(true);
  run(WAKE_HOLDOFF_MS + 300);
  int on0 = echoOnCalls, off0 = echoOffCalls;
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  run(1000);
  CHECK(echoOnCalls == on0 + 1 && echoOn, "oturumda yanki silme istenmedi");
  CHECK(logHas("araya girme açık"), "araya girme satiri yok");
  novaSpeaks(300);
  CHECK(linkState() == LINK_SPEAK, "Nova konusmuyor (%s)", linkStateName());
  a0 = srv.audioMsgs;
  run(400);
  CHECK(srv.audioMsgs > a0, "Nova konusurken mikrofon gitmedi");
  // a) Gerçek söz: cihaz keser, turun kalan sesi çalınmaz, yeni cevap çalınır
  fl0 = spkFlushes;
  novaSpeaks(1500, "dur bir saniye", 1200);            // cevabın başından ~1,9 sn sonra
  CHECK(spkFlushes > fl0 && logHas("söz kesildi (araya girdin: \"dur bir saniye\""), "gercek soz kesmedi (flush %d)", spkFlushes - fl0);
  CHECK(logHas("hızlı kesme sayacı en çok 0 ms)"), "kesme satirinda hizli kesme sayaci yok");   // 2.9.28
  CHECK(linkState() == LINK_LISTEN || linkState() == LINK_THINK, "kesildikten sonra dinlemiyor (%s)", linkStateName());
  size_t b0 = spkBytes;
  novaSpeaks(300);                                     // turun gecikmeli gelen sesi atılmalı
  CHECK(spkBytes == b0, "kesilen turun sesi calindi (%zu bayt)", spkBytes - b0);
  run(1500);
  CHECK(logHas("üst üste konuşma: model söz geldikten "), "kesilen turda model olcumu yok");
  // b) Onay sesi: kesmez, sesin hepsi çalınır; model sözünü sürdürür
  b0 = spkBytes;
  fl0 = spkFlushes;
  size_t k0 = logCount("söz kesildi (araya girdin");
  novaSpeaks(4000, "hı hı", 1600);
  CHECK(spkFlushes == fl0 && logCount("söz kesildi (araya girdin") == k0 && linkState() == LINK_SPEAK,
        "hi hi Nova'yi kesti (%s)", linkStateName());
  CHECK(spkBytes - b0 == (size_t)4000 * 48, "onay sirasinda ses calinmadi (%zu bayt)", spkBytes - b0);
  run(4000);
  CHECK(logCount("(sözüne devam etti)") >= 1, "devam eden konusma kayda yazilmadi");
  // c) "Tamam." ve "Mm-hmm" de onay; d) önce onay, sonra gerçek kelime: ikincisinde keser
  b0 = spkBytes;
  novaSpeaks(1700);
  novaSpeaks(400, "Tamam.", 100);
  novaSpeaks(400, " Mm-hmm", 100);
  CHECK(spkFlushes == fl0 && linkState() == LINK_SPEAK, "tamam / mm-hmm kesti");
  novaSpeaks(400, " ama dur", 100);
  CHECK(spkFlushes > fl0 && logHas("söz kesildi (araya girdin: \"Tamam. Mm-hmm ama dur\""), "onaydan sonra gelen gercek soz kesmedi");
  run(1500);
  linkPrintStats();
  CHECK(logHas("| üst üste 3 ("), "durum satiri sayaci yanlis");
  // Cevabın ilk anlarında gelen yazı kullanıcının önceki sözünün geç parçasıdır: kesmez (17 Ekim'deki hata)
  novaSpeaks(300);
  fl0 = spkFlushes;
  size_t ov0 = logCount("Nova konuşurken söz geldi");
  novaSpeaks(600, "ın", 200);
  CHECK(spkFlushes == fl0 && logCount("Nova konuşurken söz geldi") == ov0 && linkState() == LINK_SPEAK,
        "cevabin basinda gelen gec yazi kesti");
  // Konuşma başlamadan önceki cümlenin parçaları 1,5 sn'yi aşsa da (araları <1,2 sn) kesmez (2.8.2)
  novaSpeaks(700, " sen az", 400);
  novaSpeaks(600, " önce", 300);
  CHECK(spkFlushes == fl0 && logCount("Nova konuşurken söz geldi") == ov0 && linkState() == LINK_SPEAK,
        "devam eden gec kullanici yazisi kesti");
  run(3000);
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  CHECK(echoOffCalls > off0 && !echoOn, "oturum kapaninca yanki silme kaldirilmadi");

  printf("== 16) araya girme açık ama yankı silme kurulamadı: eski davranış (sessizlik, kesme yok)\n");
  echoWorks = false;
  run(WAKE_HOLDOFF_MS + 300);
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  run(1000);
  novaSpeaks(300);
  a0 = srv.audioMsgs; fl0 = spkFlushes;
  novaSpeaks(1000, "dur bir saniye");
  CHECK(srv.audioMsgs == a0 && spkFlushes == fl0, "yanki silme yokken mikrofon gitti ya da soz kesildi");
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  echoWorks = true;
  linkSetBargeIn(false);

  printf("== 17) araç: kurulumda araçlar gider; arka modelin çağrısı yürütülür, sonuç ve devam mesajı gider\n");
  run(WAKE_HOLDOFF_MS + 300);
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
  CHECK(srv.lastSetup.find("\"name\":\"set_volume\"") != std::string::npos && srv.lastSetup.find("\"web_search\"") != std::string::npos &&
        srv.lastSetup.find("\"parallel_tool_calls\":false") != std::string::npos &&
        srv.lastSetup.find("Arka model talimatı (test).") != std::string::npos, "kurulumda araclar yok: %.400s", srv.lastSetup.c_str());
  run(800);
  size_t tx0 = srv.texts.size();
  const char *CALL = "{\"type\":\"response.event\",\"delegation_id\":\"d1\",\"event\":{\"type\":\"response.output_item.done\","
                     "\"item\":{\"type\":\"function_call\",\"call_id\":\"call_1\",\"name\":\"set_volume\",\"arguments\":\"{\\\"level\\\":30}\"}}}";
  srv.push(CALL);
  srv.push(CALL);                                       // aynı çağrı ikinci kez: bir kez yürütülür
  run(400);
  CHECK(toolRuns == 1 && lastToolName == "set_volume" && lastToolArgs == "{\"level\":30}", "arac calismadi (%d, %s %s)", toolRuns,
        lastToolName.c_str(), lastToolArgs.c_str());
  CHECK(textsWith("\"response.item.create\"", tx0) == 1 && textsWith("\"call_id\":\"call_1\"", tx0) == 1 &&
        textsWith("Ses %30 yapıldı.", tx0) == 1, "sonuc gitmedi");
  CHECK(textsWith("\"response.create\"", tx0) == 1, "devam mesaji gitmedi (%zu)", textsWith("\"response.create\"", tx0));
  {
    size_t a = 0, b = 0;
    for (size_t i = tx0; i < srv.texts.size(); i++) {
      if (srv.texts[i].find("response.item.create") != std::string::npos) a = i;
      if (srv.texts[i].find("\"response.create\"") != std::string::npos) b = i;
    }
    CHECK(b > a, "devam mesaji sonuctan once gitti");
  }
  CHECK(logHas("[araç] set_volume {\"level\":30} -> Ses %30 yapıldı."), "arac satiri yok");
  // Kullanıcının tam sözü kancaya gelir (yerel ses komutu yedeği için)
  srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"Sesi biraz kıs\"}");
  run(2000);
  CHECK(lastHeard == "Sesi biraz kıs", "duyulan soz kancaya gelmedi: '%s'", lastHeard.c_str());
  CHECK(lines.find("S:Sesi biraz kıs|") != std::string::npos, "satir kancasi: %s", lines.c_str());
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");

  printf("== 18) bildirim: uykudayken oturum açılır, not modele gider\n");
  run(WAKE_HOLDOFF_MS + 300);
  tx0 = srv.texts.size();
  int ch0 = chimes, uy0 = wakeChimes;
  linkNotify("Zamanlayıcı çaldı: çay. Kullanıcıya kısaca söyle.");
  CHECK(runUntil(LINK_LISTEN, 4000), "bildirimde baglanmadi (%s)", linkStateName());
  run(800);
  CHECK(chimes == ch0 + 1 && wakeChimes == uy0, "hazir sesi / bildirimde uyanma sesi");
  CHECK(textsWith("\"session.instructions.append\"", tx0) == 1 && textsWith("Zamanlayıcı çaldı: çay.", tx0) == 1, "not gitmedi");
  CHECK(logHas("[bildirim] Zamanlayıcı çaldı: çay."), "bildirim satiri yok");
  // Oturum açıkken gelen bildirim hemen gider
  tx0 = srv.texts.size();
  linkNotify("Alarm çaldı: ilaç.");
  run(300);
  CHECK(textsWith("Alarm çaldı: ilaç.", tx0) == 1, "acik oturumda not gitmedi");
  int uc = usageCalls;
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  CHECK(usageCalls == uc + 1 && usageSpoke, "bildirim oturumu konusmasiz sayildi");

  printf("== 19) en büyük talimat (dolu hafıza) + araçlar + geçmiş kurulum mesajına sığar\n");
  run(WAKE_HOLDOFF_MS + 300);
  bigSys = true;
  linkWake();
  CHECK(runUntil(LINK_LISTEN, 4000), "buyuk talimatla baglanmadi (%s)", linkStateName());
  CHECK(srv.lastSetup.find("SON-ISARET") != std::string::npos && srv.lastSetup.find("\"name\":\"set_volume\"") != std::string::npos,
        "kurulum kesildi (%zu bayt)", srv.lastSetup.size());
  printf("   kurulum mesajı %zu bayt\n", srv.lastSetup.size());
  bigSys = false;
  linkSleep();
  CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");

  printf("== 20) cevabın ortasında ses geç gelince ön tampon oturum boyunca büyür, yeni oturumda sıfırlanır\n");
  {
    extern uint32_t fakeUnderruns;
    extern int fakePrebuf;
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS, "baslangic on tampon %d", fakePrebuf);
    run(800);
    novaSpeaks(400);
    run(350);                                           // akış durdu: 350 ms hiç parça gelmedi
    fakeUnderruns++;                                    // hoparlör tamponu boşaldı
    novaSpeaks(300);                                    // ses geç geldi
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS + 150 && logHas((std::string("ön tampon ") + std::to_string(GPTLIVE_PREBUF_MS + 150) + " ms").c_str()), "on tampon buyumedi: %d", fakePrebuf);
    for (int k = 0; k < 4; k++) { run(300); fakeUnderruns++; novaSpeaks(200); }
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MAX_MS, "ust sinir: %d", fakePrebuf);
    run(4000);
    // 2.9.37: takılmadan biten cevaplardan sonra geri küçülür, tabanın altına inmez
    int tb0 = fakePrebuf;
    for (int k = 0; k < GPTLIVE_PREBUF_IYI_TUR; k++) { novaSpeaks(600); run(2500); }
    CHECK(fakePrebuf < tb0, "ag duzelince on tampon kuculmedi: %d", fakePrebuf);
    for (int k = 0; k < 6 * GPTLIVE_PREBUF_IYI_TUR; k++) { novaSpeaks(600); run(2500); }
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS, "tabana donmedi: %d", fakePrebuf);
    // 1,5 sn'lik kopuş: tampon örtemez, büyümez
    novaSpeaks(400);
    fakeUnderruns++;
    run(850);
    novaSpeaks(300);
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS, "uzun kopusta on tampon buyudu: %d", fakePrebuf);
    run(3000);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS, "yeni oturumda sifirlanmadi: %d", fakePrebuf);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 20d) 100 ms'lik paket 64 + 36 ms çözülür: ses hangi parçada başlarsa başlasın 3. pakette çalınır\n");
  for (int ilk : {3072, 1728}) {
    static uint8_t ring[48 * 2000];
    static uint8_t ses[4800];
    memset(ses, 0x10, sizeof(ses));
    int16_t st[480], mo[240];
    PlayEngine e;
    e.init(ring, sizeof(ring), 240, (size_t)48 * GPTLIVE_PREBUF_MS);
    e.write(ses, ilk == 3072 ? 4800 : 1728);
    e.write(ses, 4800);
    e.renderBlock(st, mo, 0);
    CHECK(!e.takeStart(), "2. pakette basladi (ilk parca %d)", ilk);
    e.write(ses, 4800);
    e.renderBlock(st, mo, 10);
    CHECK(e.takeStart(), "3. pakette baslamadi (ilk parca %d)", ilk);
  }

  printf("== 20e) 240 ms'lik ağ boşluğu da ağ sayılır, ön tampon büyür\n");
  {
    extern uint32_t fakeUnderruns;
    extern int fakePrebuf;
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(800);
    novaSpeaks(400);
    run(130);                                           // novaSpeaks'in son 100 ms'siyle ~230 ms boşluk
    fakeUnderruns++;
    novaSpeaks(300);
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS + 150, "240 ms bosluk model duraksamasi sayildi: %d", fakePrebuf);
    run(4000);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 20b) model cümlenin ortasında duraksarsa (akış sessizlikle sürer) ön tampon büyümez (2.8.1)\n");
  {
    extern uint32_t fakeUnderruns;
    extern int fakePrebuf;
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(800);
    novaSpeaks(400);
    for (int t = 0; t < 900; t += 100) {                // model 0,9 sn susuyor ama sessizlik parçaları geliyor
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + silentAudio(100) + "\"}");
      run(100);
    }
    fakeUnderruns++;                                    // sessizlik çalınmadığı için hoparlör boşaldı
    novaSpeaks(300);
    CHECK(fakePrebuf == GPTLIVE_PREBUF_MS, "model duraksamasinda on tampon buyudu: %d", fakePrebuf);
    CHECK(logHas("cümlenin ortasında duraksadı") && !logHas("ses geç geldi (akışta 1"), "duraksama yazilmadi");
    run(4000);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 20c) oturumda 2 sn'de bir ping gider, pong'la gidiş-dönüş süresi durum satırına yazılır\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    int p0 = srv.pings;
    run(5000);
    CHECK(srv.pings - p0 >= 2 && srv.pings - p0 <= 3, "ping sayisi %d", srv.pings - p0);
    linkPrintStats();
    CHECK(logHas(" pong, 0 kayıp)") && !logHas("(0 pong"), "ping/pong durum satirinda yok");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 21) uzun cevap \"görüşürüz\" ile bitiyorsa oturum kapanır; ortasında geçiyorsa kapanmaz\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t v0 = logCount("Nova vedalaştı");
    liveTurn("Görüşmek için erken mi", "Görüşürüz demek için daha erken bence, anlat bakalım ne oldu?");
    run(4000);
    CHECK(linkState() != LINK_IDLE && logCount("Nova vedalaştı") == v0, "ortadaki gorusuruz kapatti (%s)", linkStateName());
    liveTurn("Tamam, ben artık yatayım", "İyi yaparsın, yarın uzun bir gün olacak. İyi uykular, görüşürüz.");
    CHECK(runUntil(LINK_IDLE, 5000), "sonundaki gorusuruz kapatmadi (%s)", linkStateName());
    CHECK(logCount("Nova vedalaştı") == v0 + 1, "Nova veda satiri yok");
  }

  printf("== 21b) 2.9.36: vedadan sonra yeni oturuma not gider, kullanıcı konuşunca düşer\n");
  {
    const std::string NOT = "\"role\":\"developer\"";
    auto ac = [&]() { run(WAKE_HOLDOFF_MS + 300); linkWake(); CHECK(runUntil(LINK_LISTEN, 6000), "baglanmadi (%s)", linkStateName()); };
    auto uyut = [&]() { linkSleep(); CHECK(runUntil(LINK_IDLE, 3000), "uyumadi"); };
    // a) 21 vedayla bitti: not, geçmişin son mesajı olarak gider
    Serial.all.clear();
    ac();
    size_t n = srv.lastSetup.find(NOT);
    CHECK(n != std::string::npos && srv.lastSetup.find("yeniden çağırdı") != std::string::npos, "veda notu gitmedi");
    CHECK(srv.lastSetup.rfind("\"role\":\"assistant\"") < n && srv.lastSetup.rfind("\"role\":\"user\"") < n, "not sonda degil");
    CHECK(logHas("(vedayla bitmişti)"), "baglanti satirinda veda yok");
    // b) kullanıcı hiç konuşmadan kapandı: geçmiş hâlâ vedayla bitiyor, not yine gider
    uyut();
    ac();
    CHECK(srv.lastSetup.find(NOT) != std::string::npos, "konusulmayan oturumdan sonra not dustu");
    run(1500);
    liveTurn("Bugün ne yapsak", "Yürüyüşe çıkalım mı?");
    run(3000);
    // c) kullanıcı konuştu, oturum vedasız kapandı: not gitmez, geçmiş gider
    uyut();
    ac();
    CHECK(srv.lastSetup.find(NOT) == std::string::npos, "vedasiz oturumdan sonra not gitti");
    CHECK(srv.lastSetup.find("Bugün ne yapsak") != std::string::npos, "gecmis gitmedi");
    run(1500);
    liveTurn("Tamam görüşürüz", "Görüşürüz.");
    CHECK(runUntil(LINK_IDLE, 5000), "veda kapatmadi (%s)", linkStateName());
    // c2) 2.9.41: Nova teşekkürden sonra vedalaştı, oturum açık kaldı, sessizlikte kapandı: geçmiş vedayla bitiyor, not gider
    ac();
    run(1500);
    liveTurn("Sağ ol", "Rica ederim. Görüşürüz.");
    run(4000);
    CHECK(linkState() == LINK_LISTEN && logHas("sen vedalaşmadın"), "tesekkur kapatti (%s)", linkStateName());
    CHECK(runUntil(LINK_IDLE, LINK_VEDA_KAPANIS_MS + 1500), "kisa kapanis olmadi (%s)", linkStateName());
    ac();
    CHECK(srv.lastSetup.find(NOT) != std::string::npos, "Nova'nin vedasindan sonra not gitmedi");
    uyut();
    // d) sunucu developer mesajını reddederse yalnızca not bırakılır, geçmiş kalır
    srv.rejectIf = NOT;
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"code\":\"invalid_value\",\"message\":\"Invalid role: developer\",\"param\":\"session.input\"}}";
    srv.rejects = 0;
    ac();
    CHECK(srv.rejects == 1 && srv.lastSetup.find(NOT) == std::string::npos && srv.lastSetup.find("\"input\"") != std::string::npos,
          "not reddinde gecmis de gitti (ret %d)", srv.rejects);
    CHECK(!logHas("geçmişsiz deneniyor"), "gecmis birakildi");
    uyut();
  }

  printf("== 21c) 2.9.41: Nova'nın vedası yalnız kullanıcı da bitirmek istediyse kapatır\n");
  {
    auto ac = [&]() { run(WAKE_HOLDOFF_MS + 300); Serial.all.clear(); linkWake(); CHECK(runUntil(LINK_LISTEN, 6000), "baglanmadi (%s)", linkStateName()); run(1500); };
    auto uyut = [&]() { linkSleep(); CHECK(runUntil(LINK_IDLE, 3000), "uyumadi"); };
    const struct { const char *sen, *nova; bool kapanir; } T[] = {
        {"Sağ ol, tarif çok işime yaradı", "Rica ederim, afiyet olsun. Görüşürüz.", false},
        {"Teşekkürler", "Görüşürüz.", false},
        {"Merhaba", "Görüşürüz.Merhaba, buradayım.", false},
        {"Bayağı güzel anlattın", "Sevindim. Görüşürüz.", false},          // "bay" ile başlar ama veda değil
        {"Şimdi kapatabilirsin", "Görüşürüz.", true},
        {"Tamam kapatartık", "Tamam. Görüşürüz.", true},                    // döküm kelimeleri birleştirdi
        {"Tamam bay", "Görüşürüz.", true},
        {"Sus", "Görüşürüz.", true},                                        // "sus" tek başına bekletir ama Nova vedalaştıysa kapanır
        {"Hadi eyvallah", "Görüşürüz.", true},
        {"Gitmem lazım", "Tamam, görüşürüz.", true},
        {"Yatıcam ben", "İyi uykular, görüşürüz.", true},
        {"Bu kadar yeter bugünlük", "Görüşürüz.", true},
        {"Ödevi bitirdim, sağ ol", "Kolay gelsin, görüşürüz.", false},
        {"Ekiple görüştüm bugün", "İyi olmuş. Görüşürüz.", false},
        {"Ben artık gideyim", "Güle güle, görüşürüz.", true},
        {"Bu akşamlık bu kadar kayıt yeter bence yarın devam ederiz hadi görüşürüz", "Görüşürüz.", true},   // 7 kelimeden uzun
    };
    for (auto &t : T) {
      ac();
      liveTurn(t.sen, t.nova);
      bool kapandi = runUntil(LINK_IDLE, 5000);
      CHECK(kapandi == t.kapanir, "\"%s\" -> \"%s\": %s", t.sen, t.nova, kapandi ? "kapandi" : "kapanmadi");
      if (!kapandi) uyut();
    }
    // Kullanıcı hiç konuşmadı, Nova kendiliğinden vedalaştı: açık kalır, dinler; konuşulmazsa kısa kapanış kapatır
    ac();
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Görüşürüz.\"}");
    srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(300) + "\"}");
    run(3000);
    CHECK(linkState() == LINK_LISTEN, "sozsuz veda kapatti (%s)", linkStateName());
    CHECK(runUntil(LINK_IDLE, LINK_VEDA_KAPANIS_MS), "kisa kapanis olmadi (%s)", linkStateName());
    // Noktasız veda da kısa sürede kapanır (25 sn beklemez); o arada konuşulursa sürer
    ac();
    liveTurn("Sağ ol", "Rica ederim, görüşürüz");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    CHECK(runUntil(LINK_IDLE, LINK_VEDA_KAPANIS_MS + 1500), "noktasiz veda acik kaldi (%s)", linkStateName());
    ac();
    liveTurn("Sağ ol", "Rica ederim. Görüşürüz.");
    run(4000);
    liveTurn("Kapattın mı", "Kapatmadım, buradayım.");
    run(LINK_VEDA_KAPANIS_MS + 2000);
    CHECK(linkState() == LINK_LISTEN, "itiraz edince kapandi (%s)", linkStateName());
    uyut();
    ac();
    // Önceki sözdeki "kapat" sonraki cevaba taşınmaz
    liveTurn("Işığı kapat", "Lambaya erişemiyorum, başka bir şey deneyelim mi?");
    run(4000);
    liveTurn("Sağ ol", "Rica ederim. Görüşürüz.");
    run(4000);
    CHECK(linkState() != LINK_IDLE, "eski sozdeki 'kapat' kapatti");
    uyut();
    // Nova iki ayrı cevapla kapatırsa ("Tabii." ... "Görüşürüz.") bitirme isteği unutulmaz
    ac();
    liveTurn("Şimdi kapatabilirsin", "Tabii.");
    CHECK(runUntil(LINK_LISTEN, 4000), "ilk cevap bitmedi (%s)", linkStateName());
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Görüşürüz.\"}");
    srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(300) + "\"}");
    CHECK(runUntil(LINK_IDLE, 5000), "iki parcali veda kapatmadi (%s)", linkStateName());
  }

  printf("== 22) cevap soruyla bitmedi ve %d ms konuşulmadı: oturum kapanır\n", LINK_SHORT_CLOSE_MS);
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    liveTurn("Saat kaç", "Üçü çeyrek geçiyor.");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    uint32_t t0 = fakeNow;
    CHECK(runUntil(LINK_IDLE, LINK_SHORT_CLOSE_MS + 2000), "kisa kapanis olmadi (%s)", linkStateName());
    uint32_t sure = fakeNow - t0;
    CHECK(sure >= LINK_SHORT_CLOSE_MS - 100 && sure < LINK_SHORT_CLOSE_MS + 1500, "kisa kapanis suresi %u ms", (unsigned)sure);
    CHECK(logHas("cevap soruyla bitmedi"), "kisa kapanis satiri yok");
  }

  printf("== 23) cevap soruyla bittiyse kısa kapanış yok, normal uyku süresi geçerli\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t k0 = logCount("cevap soruyla bitmedi");
    liveTurn("Yarın erken kalkacağım", "Alarm kurayım mı?");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    run(LINK_SHORT_CLOSE_MS + 3000);
    CHECK(linkState() == LINK_LISTEN, "soruda kapandi (%s)", linkStateName());
    CHECK(runUntil(LINK_IDLE, LINK_IDLE_SLEEP_MS + 2000), "normal uyku olmadi");
    CHECK(logCount("cevap soruyla bitmedi") == k0, "soruda kisa kapanis satiri");
  }

  printf("== 23b) cevap cümlenin ortasında kesildiyse (ses takıldı) kısa kapanış yok (2.8.1)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t k0 = logCount("cevap soruyla bitmedi");
    liveTurn("Bu tarif nasıl yapılıyor", "Önce unu eleyip suyla iyice yoğuruyorsun, ardından");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    run(LINK_SHORT_CLOSE_MS + 3000);
    CHECK(linkState() == LINK_LISTEN, "yarim cumlede kapandi (%s)", linkStateName());
    CHECK(logCount("cevap soruyla bitmedi") == k0, "yarim cumlede kisa kapanis satiri");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 24) kısa kapanıştan önce kullanıcı konuşursa oturum sürer\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    liveTurn("Saat kaç", "Üçü çeyrek geçiyor.");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    run(LINK_SHORT_CLOSE_MS - 1500);
    srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"Bir de şunu\"}");
    run(LINK_SHORT_CLOSE_MS + 1000);
    CHECK(linkState() != LINK_IDLE, "kullanici konusurken kisa kapanis (%s)", linkStateName());
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 25) 16 kHz ses biçimi: gelen ses 24 kHz'e kesintisiz çevrilir, eşit parçalarla verilir; giden ses olduğu gibi gider (2.8.8)\n");
  if (GPTLIVE_AUDIO_RATE == 16000) {
    struct TS : ModelSink {
      std::vector<int16_t> smp; std::vector<size_t> parts;
      void onSetupComplete() override {}
      void onAudio(const uint8_t *pcm, size_t bytes) override {
        parts.push_back(bytes / 2);
        for (size_t i = 0; i + 1 < bytes; i += 2) smp.push_back((int16_t)(pcm[i] | (pcm[i + 1] << 8)));
      }
      void onText(bool, const char *) override {}
      void onError(const char *) override {}
      void onOther(const char *, const char *, size_t) override {}
    } ts;
    gptlive::reset();
    long ph = 0;
    auto sine = [&](int n) {
      std::string pcm;
      for (int i = 0; i < n; i++, ph++) {
        int16_t v = (int16_t)lrintf(10000.0f * sinf(2 * 3.14159265f * 1000.0f * ph / 16000.0f));
        pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255);
      }
      return "{\"type\":\"session.output_audio.delta\",\"delta\":\"" + b64(pcm) + "\"}";
    };
    const int lens[] = {1600, 1600, 1601, 1599, 1600};      // 100 ms'lik parçalar; tek sayılı ikisi birbirini tamamlar
    for (int L : lens) { std::string m = sine(L); gptlive::handle(m.c_str(), m.size(), ts); }
    CHECK(ts.smp.size() == 8000 * 3 / 2, "cikis %u ornek (12000 olmali)", (unsigned)ts.smp.size());
    CHECK(ts.parts.size() >= 2 && ts.parts[0] == 1200 && ts.parts[1] == 1200, "100 ms'lik parca esit bolunmedi: %u + %u",
          (unsigned)(ts.parts.size() > 0 ? ts.parts[0] : 0), (unsigned)(ts.parts.size() > 1 ? ts.parts[1] : 0));
    size_t enKucuk = 99999;
    for (size_t p : ts.parts) if (p < enKucuk) enKucuk = p;
    CHECK(enKucuk >= 1000, "cok kucuk parca: %u ornek", (unsigned)enKucuk);
    double sq = 0; int maxStep = 0;
    for (size_t i = 200; i < ts.smp.size(); i++) {
      sq += (double)ts.smp[i] * ts.smp[i];
      int st = abs((int)ts.smp[i] - (int)ts.smp[i - 1]);
      if (st > maxStep) maxStep = st;
    }
    float rms = sqrtf((float)(sq / (ts.smp.size() - 200)));
    printf("   çıkış %u örnek, %u parça, 1 kHz RMS %.0f (7071), en büyük adım %d (kesintisizse ~2600)\n",
           (unsigned)ts.smp.size(), (unsigned)ts.parts.size(), rms, maxStep);
    CHECK(fabsf(rms - 7071.0f) < 150.0f, "seviye degisti: %.0f", rms);
    CHECK(maxStep < 2900, "parca sinirinda sicrama: %d", maxStep);
    // giden: 80 ms'lik mikrofon çerçevesi çevrilmeden gider
    int16_t fr[1280];
    for (int i = 0; i < 1280; i++) fr[i] = (int16_t)(i * 37 - 20000);
    static char out[8192];
    size_t n = gptlive::buildAudio(out, sizeof(out), fr, 1280);
    std::string js(out, n);
    size_t a = js.find("\"audio\":\"");
    CHECK(a != std::string::npos && js.find("session.input_audio.append") != std::string::npos, "giden ses mesaji bozuk");
    if (a != std::string::npos) {
      std::string enc = js.substr(a + 9, js.size() - (a + 9) - 2);
      std::string raw;
      for (int i = 0; i < 1280; i++) { raw += (char)(fr[i] & 255); raw += (char)((fr[i] >> 8) & 255); }
      CHECK(enc == b64(raw), "giden ses cevrilmis ya da bozuk (%u karakter, %u olmali)", (unsigned)enc.size(), (unsigned)b64(raw).size());
    }
    CHECK(gptlive::buildAudio(out, 100, fr, 1280) == 0, "sigmayan ses mesaji yazildi");
  }

  printf("== 26) ağ tıkanınca (ping 2 sn'yi aşıp sürüyor) kimse konuşmuyorken bağlantı yenilenir, geçmiş taşınır (2.9.2)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    liveTurn("Yarın hava nasıl", "Güneşli, yirmi derece.");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    int s0 = srv.setups, c0 = chimes;
    run(3000);
    CHECK(srv.setups == s0, "ag normalken baglanti yenilendi");
    srv.noPong = true;
    run(8000);
    CHECK(srv.setups == (int)s0 + 1, "tikali agda baglanti yenilenmedi (%d)", srv.setups - s0);
    CHECK(srv.lastSetup.find("Yarın hava nasıl") != std::string::npos, "yeni oturuma gecmis tasinmadi");
    CHECK(srv.lastRate == 16000 && logHas("kötü ağ kipi: Nova'nın sesi 16 kHz'e indi"), "kotu ag kipine gecmedi (hiz %d)", srv.lastRate);
    CHECK(chimes == c0, "yenilemede hazir sesi caldi");
    CHECK(logHas("bağlantı yenileniyor"), "yenileme kayitta yok");
    CHECK(runUntil(LINK_LISTEN, 4000), "yenilemeden sonra dinlemeye donmedi");
    run(15000);                                  // ağ hâlâ tıkalı: bekleme süresi dolmadan yeniden yenilemez
    CHECK(srv.setups == (int)s0 + 1, "bekleme suresinde yine yenilendi (%d)", srv.setups - s0);
    srv.noPong = false;
    // 16 kHz'te gelen ses 24 kHz'e çevrilip çalınır
    size_t sb = spkBytes;
    novaSpeaks(500);
    CHECK(spkBytes > sb, "kotu ag kipinde ses calinmadi");
    run(3000);
    linkPrintStats();
    CHECK(logHas("| ses 16 kHz |"), "durum satirinda ses hizi yok");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    // Süre dolmadan açılan yeni oturum da 16 kHz; süre dolunca 24 kHz'e döner
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    CHECK(srv.lastRate == 16000, "kotu ag suresi icinde yeni oturum 16 kHz degil (%d)", srv.lastRate);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    run((uint32_t)GPTLIVE_LOWRATE_KEEP_MS + 1000);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    CHECK(srv.lastRate == (int)GPTLIVE_AUDIO_RATE && logHas("kötü ağ kipi bitti"), "sure dolunca 24 kHz'e donmedi (%d)", srv.lastRate);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }
  printf("== 26b) ağ tıkalıyken kullanıcı konuşuyorsa yenilenmez\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(6000);
    int s0 = srv.setups;
    srv.noPong = true;
    for (int i = 0; i < 16; i++) {               // 8 sn boyunca yarım saniyede bir kullanıcı yazısı geliyor
      srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\" kelime\"}"));
      run(500);
    }
    CHECK(srv.setups == s0, "kullanici konusurken baglanti yenilendi");
    srv.noPong = false;
    run(2500);
    // Yanıtı 13 sn geciken ping: ölçülen süre gerçek gecikme olmalı (eskiden 10 sn sonra yeni ping gidiyor, ~1 sn görünüyordu)
    srv.noPong = true;
    run(2100);
    int p0 = srv.pings;
    for (int i = 0; i < 26; i++) {
      srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\" kelime\"}"));
      run(500);
    }
    CHECK(srv.pings - p0 <= 1, "yanit beklenirken %d ping gitti", srv.pings - p0);
    srv.rx += std::string("\x8a\x00", 2);
    run(50);
    Serial.all.clear();
    linkPrintStats();
    size_t pp = Serial.all.find("| ping ");
    CHECK(pp != std::string::npos && atoi(Serial.all.c_str() + pp + 7) > 11000, "geciken ping: %.60s", pp == std::string::npos ? "yok" : Serial.all.c_str() + pp);
    srv.noPong = false;
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 27) \"bekle\" denince kısa kapanış ve uyku sayacı işlemez; sessizlik LINK_HOLD_MS'i bulunca kapanır (2.9.4)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t k0 = logCount("cevap soruyla bitmedi");
    liveTurn("Bekle, ben söyleyene kadar sessiz kal", "Tamam, sessizdeyim.");
    CHECK(logHas("bekleme istendi"), "bekleme satiri yok");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    uint32_t t0 = fakeNow;
    run(LINK_SHORT_CLOSE_MS + LINK_IDLE_SLEEP_MS + 5000);         // eski kurala göre çoktan kapanmıştı
    CHECK(linkState() != LINK_IDLE, "beklerken kapandi (%s)", linkStateName());
    CHECK(logCount("cevap soruyla bitmedi") == k0, "beklerken kisa kapanis satiri");
    CHECK(runUntil(LINK_IDLE, LINK_HOLD_MS + 3000), "bekleme bitince kapanmadi (%s)", linkStateName());
    uint32_t sure = fakeNow - t0;
    CHECK(sure >= LINK_HOLD_MS - 4000 && sure < LINK_HOLD_MS + 3000, "bekleme suresi %u ms", (unsigned)sure);
  }

  printf("== 27b) beklerken konuşma sürdükçe oturum açık kalır; \"beklemek\" gibi kelimeler bekleme sayılmaz\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t b0 = logCount("bekleme istendi");
    liveTurn("Beklemek istemiyorum, saat kaç", "Üçü çeyrek geçiyor.");
    CHECK(logCount("bekleme istendi") == b0, "beklemek bekleme sayildi");
    CHECK(runUntil(LINK_IDLE, LINK_SHORT_CLOSE_MS + 2000), "bekleme yokken kisa kapanis olmadi (%s)", linkStateName());
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    liveTurn("Sus biraz", "Peki.");
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi");
    for (int i = 0; i < 4; i++) {                 // 4 x 90 sn: arada başka biri konuşuyor (yazı geliyor)
      run(90000);
      CHECK(linkState() != LINK_IDLE, "konusma surerken kapandi (%d)", i);
      srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"Bak bu Nova\"}");
    }
    CHECK(runUntil(LINK_IDLE, LINK_HOLD_MS + 5000), "sessizlikte kapanmadi (%s)", linkStateName());
  }

  printf("== 28) bağlanırken gelen ikinci bildirim öncekinin üstüne yazılmaz, ikisi de modele gider (2.9.9, inceleme B2)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t tx0 = srv.texts.size();
    // Nova konuşurken bildirim bekletilir; o sırada ikincisi gelir
    for (int t = 0; t < 1200; t += 100) {
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}");
      if (t == 300) linkNotify("Cihazdan bildirim: zamanlayıcı doldu (etiket: çay).");
      if (t == 700) {
        CHECK(linkState() == LINK_SPEAK, "Nova konusmuyor (%s)", linkStateName());
        linkNotify("Cihazdan bildirim: alarm çaldı (etiket: ilaç).");
      }
      run(100);
    }
    CHECK(runUntil(LINK_LISTEN, 4000), "cevap bitmedi (%s)", linkStateName());
    run(800);
    CHECK(textsWith("etiket: çay", tx0) == 1 && textsWith("etiket: ilaç", tx0) == 1, "iki bildirimden biri kayboldu (cay %zu, ilac %zu)",
          textsWith("etiket: çay", tx0), textsWith("etiket: ilaç", tx0));
    CHECK(logHas("ikisi birlikte gidecek"), "birlestirme kayitta yok");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 29) 200 bayttan uzun Türkçe yazılı soru harf sınırında kesilir, giden mesaj geçerli UTF-8 (2.9.9, inceleme C1)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    for (int kay = 0; kay < 2; kay++) {          // 199. bayt bir harfin ortasına denk gelsin (kay=0) ve gelmesin (kay=1)
      std::string q(kay ? "a" : "");
      while (q.size() < 300) q += "ş";
      size_t tx0 = srv.texts.size();
      linkSay(q.c_str());
      CHECK(runUntil(LINK_LISTEN, 4000) || linkState() == LINK_THINK, "soruda baglanmadi");
      run(500);
      bool bulundu = false;
      for (size_t i = tx0; i < srv.texts.size(); i++)
        if (srv.texts[i].find("şşşş") != std::string::npos) {
          bulundu = true;
          CHECK(utf8Gecerli(srv.texts[i]), "giden soru gecersiz UTF-8 (kay %d)", kay);
        }
      CHECK(bulundu, "soru gitmedi (kay %d)", kay);
      linkSleep();
      CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
      run(WAKE_HOLDOFF_MS + 300);
    }
  }

  printf("== 30) yazısız kısık ses sessizlik eşiğini yükseltir; üst sınır var, yeni oturumda sıfırlanır (2.9.9, inceleme D5)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1500);
    size_t n0 = logCount("sessizlik eşiği");
    for (int t = 0; t < 4500 && logCount("sessizlik eşiği") == n0; t += 100) {   // yazısı olmayan ±300'lük uğultu
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + levelAudio(100, 300) + "\"}");
      run(100);
    }
    CHECK(logHas("sessizlik eşiği 600 yapıldı"), "esik 600'e cikmadi");
    run(1000);
    n0 = logCount("sessizlik eşiği");
    for (int t = 0; t < 4500 && logCount("sessizlik eşiği") == n0; t += 100) {   // daha yüksek uğultu: eşik üst sınırda durur
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + levelAudio(100, 700) + "\"}");
      run(100);
    }
    char beklenen[64];
    snprintf(beklenen, sizeof(beklenen), "sessizlik eşiği %d yapıldı", (int)GPTLIVE_SILENCE_RMS_MAX);
    CHECK(logHas(beklenen), "esik ust sinirda durmadi");
    linkPrintStats();
    char es[48];
    snprintf(es, sizeof(es), "eşik %d)", (int)GPTLIVE_SILENCE_RMS_MAX);
    CHECK(logHas(es), "durum satirinda esik %d yok", (int)GPTLIVE_SILENCE_RMS_MAX);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    size_t k0 = logCount("eşik 100)");
    linkPrintStats();
    CHECK(logCount("eşik 100)") == k0 + 1, "yeni oturumda esik sifirlanmadi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 31) Nova'nın kendi sözünün yankısı kesmez; gerçek söz yine keser; olay sayacı artar (2.9.11)\n");
  {
    linkSetBargeIn(true);
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1000);
    uint32_t ol0 = linkOlaySayaci();
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Benim bulutlarımın nasıl oluştuğunu dünyada az kişi anlar.\"}");
    novaSpeaks(2000);
    CHECK(linkState() == LINK_SPEAK, "Nova konusmuyor (%s)", linkStateName());
    int fl0 = spkFlushes;
    size_t k0 = logCount("söz kesildi (araya girdin");
    novaSpeaks(1200, " Bulut", 300);                    // kendi sesi
    CHECK(spkFlushes == fl0 && logCount("söz kesildi (araya girdin") == k0 && linkState() == LINK_SPEAK,
          "yanki Nova'yi kesti (%s)", linkStateName());
    CHECK(logHas("kendi sesi yazıya döküldü (yankı): \" Bulut\""), "yanki kayda yazilmadi");
    CHECK(linkOlaySayaci() == ol0 + 1, "yanki olay sayacini artirmadi");
    novaSpeaks(800, "larının nasıl oluştuğunu", 100);   // yankının devamı (kelimenin devamı, boşluksuz) da kesmez
    CHECK(spkFlushes == fl0, "yankinin devami kesti");
    novaSpeaks(800, " ama dur bir dakika", 100);         // aynı üst üste sözde gerçek söz: keser
    CHECK(spkFlushes > fl0 && logHas("söz kesildi (araya girdin:"), "yankidan sonra gelen gercek soz kesmedi");
    CHECK(linkOlaySayaci() >= ol0 + 2, "kesme olay sayacini artirmadi");
    run(1500);
    linkPrintStats();
    CHECK(logHas(", yankı 1) |") || logHas(", yankı 2) |"), "durum satirinda yanki sayaci yok");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 32) taşıma katmanı (Aşama 3): olaylar ve ses ayrı yoldan; gelen ses izden (SES) doğrudan çalınır\n");
  {
    // WebRTC'nin yerine geçen sahte taşıma: olaylar JSON, mikrofon sesi ham PCM, gelen ses 24 kHz PCM
    struct SahteTasima : Tasima {
      bool ac = false;
      int baglanti = 0, sesCerceve = 0, sesliCerceve = 0;
      std::vector<std::pair<int, std::string>> kuyruk;
      std::vector<std::string> giden;
      std::string cur;
      char tx[64 * 1024];
      const char *ad() const override { return "sahte"; }
      bool baglan(const char *, uint16_t, const char *, const char *, uint32_t) override { baglanti++; ac = true; kuyruk.clear(); return true; }
      bool acik() const override { return ac; }
      void kapat() override { ac = false; }
      char *txTampon() override { return tx; }
      size_t txKap() const override { return sizeof(tx); }
      bool olayGonder(size_t n) override {
        if (!ac) return false;
        std::string m(tx, n);
        giden.push_back(m);
        if (m.find("\"session.start\"") != std::string::npos)
          kuyruk.push_back({OLAY, "{\"type\":\"session.started\",\"session\":{\"id\":\"r1\"}}"});
        if (m.find("\"type\":\"session.close\"") != std::string::npos)
          kuyruk.push_back({OLAY, "{\"type\":\"session.closed\",\"reason\":\"close_requested\",\"usage\":{\"seconds\":3}}"});
        return true;
      }
      bool sesGonder(const int16_t *p, size_t n) override {
        if (!ac) return false;
        CHECK(n == MIC_FRAME_SAMPLES, "ses cercevesi %zu ornek", n);
        sesCerceve++;
        for (size_t i = 0; i < n; i++) if (p[i]) { sesliCerceve++; break; }
        return true;
      }
      int al() override {
        if (!ac) return KAPANDI;
        if (kuyruk.empty()) return YOK;
        cur = kuyruk.front().second;
        return kuyruk.front().first;
      }
      const uint8_t *gelen() override { return (const uint8_t *)cur.data(); }
      size_t gelenUzunluk() const override { return cur.size(); }
      bool gelenKesildi() const override { return false; }
      size_t gelenKap() const override { return 0; }
      void birak() override { if (!kuyruk.empty()) kuyruk.erase(kuyruk.begin()); }
      bool yokla() override { return false; }
      uint32_t yoklamaYasi() const override { return 0; }
      TasimaSayac sayac() const override { return TasimaSayac(); }
      void rttSifirla() override {}
      void rttEnCokSifirla() override {}
      uint16_t kapanisKodu() const override { return 1000; }
      const char *kapanisSebebi() const override { return ""; }
      const char *hata() const override { return ""; }
      int httpDurum() const override { return 0; }
      const char *httpGovde() const override { return ""; }
      void sesYolla(int ms) {                       // modelin sesi: yüksek seviyeli 24 kHz PCM, 20 ms'lik paketler
        for (int t = 0; t < ms; t += 20) {
          std::string pcm;
          for (int i = 0; i < 24 * 20; i++) { int16_t v = (i / 10) & 1 ? 4000 : -4000; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
          kuyruk.push_back({SES, pcm});
        }
      }
    };
    static SahteTasima st;
    linkSetBargeIn(false);
    run(WAKE_HOLDOFF_MS + 300);
    int ws0 = srv.opens, kur0 = srv.setups;
    Tasima *eski = linkTasimaKullan(&st);
    CHECK(eski != nullptr, "uykudayken tasima degismedi");
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "sahte tasimayla baglanmadi (%s)", linkStateName());
    CHECK(st.baglanti == 1 && srv.opens == ws0 && srv.setups == kur0, "WebSocket'e gidildi (sahte %d, ws %d)", st.baglanti, srv.opens - ws0);
    CHECK(!st.giden.empty() && st.giden[0].find("\"session.start\"") != std::string::npos, "kurulum olayi sahte tasimaya gitmedi");
    CHECK(linkTasimaKullan(nullptr) == nullptr, "oturum surerken tasima degisti");
    run(1000);
    CHECK(st.sesCerceve > 0, "mikrofon sesi sesGonder'den gitmedi");
    bool jsonSes = false;
    for (auto &m : st.giden) if (m.find("session.input_audio.append") != std::string::npos) jsonSes = true;
    CHECK(!jsonSes, "ses olay olarak (JSON) gitti");
    // modelin cevabı: yazısı olay, sesi izden
    size_t b0 = spkBytes;
    st.kuyruk.push_back({Tasima::OLAY, "{\"type\":\"session.output_transcript.delta\",\"delta\":\"Merhaba, buradayım.\"}"});
    st.sesYolla(600);
    run(300);
    CHECK(linkState() == LINK_SPEAK, "izden gelen sesle konusmaya gecmedi (%s)", linkStateName());
    run(700);
    CHECK(spkBytes - b0 == (size_t)600 * 48, "izden gelen ses calinmadi: %zu bayt (beklenen %d)", spkBytes - b0, 600 * 48);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    CHECK(logHas("[nova] Merhaba, buradayım."), "olayla gelen yazi kayda gecmedi");
    bool kapanis = false;
    for (auto &m : st.giden) if (m.find("\"type\":\"session.close\"") != std::string::npos) kapanis = true;
    CHECK(kapanis && !st.ac, "kapanis olayi gitmedi ya da baglanti kapanmadi");
    CHECK(linkTasimaKullan(eski) == &st, "eski tasimaya donulmedi");
    // WebSocket'e dönünce eski yol çalışır
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000) && srv.opens == ws0 + 1, "WebSocket'e donulmedi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 33) söz kesilince çalınmamış yazı Nova'nın satırından ayrılır, kayda ayrı yazılır; kararlar yazılır (2.9.15)\n");
  {
    run(WAKE_HOLDOFF_MS + 300);
    linkSetBargeIn(true);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1000);
    fakeBufferedMs = 1500;           // hoparlörde 1,5 sn çalınmamış ses: o kadarın yazısı henüz duyulmadı
    size_t k0 = logCount("çalınmadan atıldı");
    for (int t = 0; t < 2600; t += 100) {
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}");
      if (t == 100) srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Birinci cümle.\"}");
      if (t == 2000) srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" İkinci cümle hiç duyulmadı.\"}");
      if (t == 2300) srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"dur bir saniye\"}");
      run(100);
    }
    fakeBufferedMs = 0;
    CHECK(logHas("söz kesildi (araya girdin: \"dur bir saniye\""), "gercek soz kesmedi");
    CHECK(logCount("çalınmadan atıldı") == k0 + 1 && logHas("çalınmadan atıldı (duyulmadı): \"İkinci cümle hiç duyulmadı.\""),
          "atilan yazi kayda yazilmadi");
    CHECK(logHas("[nova] Birinci cümle.\n") && !logHas("[nova] Birinci cümle. İkinci"), "Nova'nin satiri duyulmayani da tasiyor");
    run(1500);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
  }

  printf("== 34) ölçüm: kesmenin zaman çizgisi, döküm gecikmesi, ses etiketi (2.9.19)\n");
  {
    extern int16_t fakeMicAmp;
    run(WAKE_HOLDOFF_MS + 300);
    linkSetBargeIn(true);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 4000), "baglanmadi");
    run(1000);
    fakeBufferedMs = 800;
    for (int t = 0; t < 3000; t += 100) {
      srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}");
      if (t == 100) srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Uzun bir cevap veriyorum.\"}");
      if (t == 1000) fakeMicAmp = 3000;                // kullanıcı konuşmaya başladı
      if (t == 1500) srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"[laugh]\"}");
      if (t == 2200) srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"dur bir dakika\"}");   // ilk kelime ~1200 ms sonra
      run(100);
    }
    fakeMicAmp = 300;
    fakeBufferedMs = 0;
    CHECK(logHas("[döküm] ses etiketi: [laugh] (Nova konuşurken)"), "ses etiketi yazilmadi");
    CHECK(logHas("söz kesildi (araya girdin: \"dur bir dakika\""), "gercek soz kesmedi");
    size_t p = Serial.all.rfind("[kesme] kesme anına göre: modele ses gitmeye başladı -");
    CHECK(p != std::string::npos, "kesme zaman cizgisi yok");
    unsigned d = 0;
    if (p != std::string::npos) {
      size_t q = Serial.all.find("bu sözün dökümü ", p);
      if (q != std::string::npos) sscanf(Serial.all.c_str() + q + strlen("bu sözün dökümü "), "%u", &d);
    }
    CHECK(d >= 1000 && d <= 1500, "dokum gecikmesi yanlis: %u ms (beklenen ~1200)", d);
    run(1500);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    CHECK(logHas("[ölçüm] döküm gecikmesi (sesin başlamasından ilk yazıya, "), "oturum sonunda dokum ozeti yok");
    CHECK(logHas("[ölçüm] döküm değerleri (ms): 1"), "dokum degerleri satiri yok");
  }

  printf("== 35) WebRTC (Aşama 4): POST gövdesi, hata olayı, kurulamayan bağlantı merdiveni indirmez, sessizlik seyreltilmez (2.9.20)\n");
  {
    // a) session.start -> POST gövdesi: audio.format çıkar, ses/kişilik/geçmiş kalır, transport eklenir
    static char kur[48 * 1024], gov[64 * 1024];
    ChatLine gecmis[2] = {{true, "selam"}, {false, "merhaba"}};
    ModelConfig mc;
    mc.model = "gpt-live-1.1";
    mc.voice = "marin";
    mc.systemText = "Sen Nova'sın.";
    mc.history = gecmis;
    mc.historyCount = 2;
    mc.backendModel = "gpt-5";
    size_t kl = gptlive::buildSetup(kur, sizeof(kur), mc);
    CHECK(kl > 0 && strstr(kur, "\"format\""), "kurulum metni beklenen bicimde degil");
    const char *sdp = "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=rtpmap:111 opus/48000/2\r\na=setup:actpass\r\na=candidate:1 1 UDP 1 10.0.0.2 5000 typ host\r\n";
    size_t gl = rtcgovde::govdeYaz(kur, kl, sdp, gov, sizeof(gov));
    CHECK(gl > 0, "POST govdesi yazilmadi");
    std::string g(gov, gl);
    CHECK(g.find("\"format\"") == std::string::npos, "audio.format POST govdesinde kaldi");
    CHECK(g.find("\"voice\":\"marin\"") != std::string::npos, "ses ayari gitti");
    CHECK(g.find("speech_eagerness") == std::string::npos, "bos speech_eagerness gitti");
    {
      ModelConfig me = mc;                 // 2.9.35: speech_eagerness POST gövdesinde session altında
      me.model = "gpt-live-1.2";
      me.eagerness = "low";
      static char k2[48 * 1024], g2[64 * 1024];
      size_t l2 = gptlive::buildSetup(k2, sizeof(k2), me);
      size_t gl2 = rtcgovde::govdeYaz(k2, l2, sdp, g2, sizeof(g2));
      CHECK(gl2 > 0 && strstr(g2, "{\"session\":{\"model\":\"gpt-live-1.2\",\"speech_eagerness\":\"low\""),
            "speech_eagerness POST govdesinde yok: %.120s", g2);
      me.level = 2;                        // en sade basamakta gönderilmez
      l2 = gptlive::buildSetup(k2, sizeof(k2), me);
      CHECK(l2 > 0 && !strstr(k2, "speech_eagerness"), "sade basamakta speech_eagerness gitti");
    }
    CHECK(g.find("\"instructions\":\"Sen Nova'sın.\"") != std::string::npos, "kisilik gitti");
    CHECK(g.find("\"input\"") != std::string::npos && g.find("merhaba") != std::string::npos, "gecmis gitti");
    CHECK(g.find("\"session.start\"") == std::string::npos && g.find("event_id") == std::string::npos, "olay alanlari kaldi");
    CHECK(g.rfind("\"transport\":{\"type\":\"webrtc\",\"sdp\":\"v=0\\r\\nm=audio", 0) == std::string::npos &&
          g.find("\"transport\":{\"type\":\"webrtc\",\"sdp\":\"v=0\\r\\nm=audio") != std::string::npos, "transport yanlis: %.200s", gov);
    CHECK(g.rfind("{\"session\":{", 0) == 0, "govde session ile baslamiyor: %.60s", gov);
    // sesi varsayılan (audio yalnızca format) -> audio tamamen çıkar
    mc.voice = "";
    kl = gptlive::buildSetup(kur, sizeof(kur), mc);
    gl = rtcgovde::govdeYaz(kur, kl, sdp, gov, sizeof(gov));
    CHECK(gl > 0 && !strstr(gov, "\"audio\""), "bos audio nesnesi kaldi");
    CHECK(rtcgovde::govdeYaz("{\"type\":\"session.close\"}", 24, sdp, gov, sizeof(gov)) == 0, "session.start olmayan olay govdeye cevrildi");
    CHECK(rtcgovde::govdeYaz(kur, kl, sdp, gov, 100) == 0, "kucuk tampona tasti");

    // b) POST reddi -> link'in "error" olayı: 400 merdivene, 401 ölümcül sözcükle
    static char h[1024];
    struct HataAl : ModelSink {
      std::string m;
      void onSetupComplete() override {}
      void onAudio(const uint8_t *, size_t) override {}
      void onText(bool, const char *) override {}
      void onError(const char *x) override { m = x; }
      void onOther(const char *, const char *, size_t) override {}
    } ha;
    size_t hl = rtcgovde::hataOlayi(400, "{\"error\":{\"message\":\"Unknown parameter: session.input\",\"type\":\"invalid_request_error\",\"param\":\"session.input\",\"code\":\"unknown_parameter\"}}", h, sizeof(h));
    CHECK(hl > 0 && gptlive::handle(h, hl, ha), "400 olayi islenmedi");
    CHECK(ha.m.find("unknown_parameter: HTTP 400: Unknown parameter: session.input") == 0, "400 mesaji: %s", ha.m.c_str());
    hl = rtcgovde::hataOlayi(401, "{\"error\":{\"message\":\"Incorrect key\",\"code\":null}}", h, sizeof(h));
    ha.m.clear();
    gptlive::handle(h, hl, ha);
    CHECK(ha.m.find("http_401") == 0 && ha.m.find("api key") != std::string::npos, "401 olumcul sayilmaz: %s", ha.m.c_str());
    hl = rtcgovde::hataOlayi(429, "rate limited", h, sizeof(h));
    ha.m.clear();
    gptlive::handle(h, hl, ha);
    CHECK(ha.m.find("quota") != std::string::npos && ha.m.find("rate limited") != std::string::npos, "429 (JSON degil): %s", ha.m.c_str());

    // c) anahtar başlığı, olay türü (alan sırası farklı), SDP özeti
    char y[200];
    CHECK(rtcgovde::yetkiAl("Authorization: Bearer sk-abc\r\nX: y\r\n", y, sizeof(y)) && !strcmp(y, "Bearer sk-abc"), "yetki: %s", y);
    CHECK(!rtcgovde::yetkiAl("X: y\r\n", y, sizeof(y)), "yetkisiz baslik kabul edildi");
    std::string uzun = "{\"session\":{\"instructions\":\"" + std::string(3000, 'a') + "\"},\"type\":\"session.started\"}";
    CHECK(rtcgovde::turMu(uzun.c_str(), uzun.size(), "session.started"), "sonda yazan tur bulunmadi");
    CHECK(!rtcgovde::turMu("{\"type\":\"session.closed\"}", 25, "session.started"), "yanlis tur");
    char oz[200];
    int aday = rtcgovde::sdpOzet(sdp, oz, sizeof(oz));
    CHECK(aday == 1 && !strcmp(oz, "m=audio 9 UDP/TLS/RTP/SAVPF 111 | a=rtpmap:111 opus/48000/2 | a=setup:actpass"), "sdp ozeti: %d %s", aday, oz);

    // c2) teklife Opus tercihleri (2.9.21): fmtp yoksa rtpmap'in altına, varsa eksik anahtarlar sona
    {
      static char d[2048];
      const char *t1 = "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=rtpmap:111 opus/48000/2\r\na=setup:actpass\r\n";
      size_t dl = rtcgovde::teklifDuzelt(t1, d, sizeof(d));
      CHECK(dl == strlen(d) && !strcmp(d, "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=rtpmap:111 opus/48000/2\r\n"
                                       "a=fmtp:111 stereo=0;sprop-stereo=0;maxplaybackrate=24000;sprop-maxcapturerate=16000\r\n"
                                       "a=setup:actpass\r\n"), "fmtp eklenmedi: %s", d);
      const char *t2 = "v=0\r\na=rtpmap:96 opus/48000/2\r\na=fmtp:96 minptime=10;useinbandfec=1;stereo=1\r\na=x\r\n";
      dl = rtcgovde::teklifDuzelt(t2, d, sizeof(d));
      CHECK(dl && !strcmp(d, "v=0\r\na=rtpmap:96 opus/48000/2\r\na=fmtp:96 minptime=10;useinbandfec=1;stereo=1;sprop-stereo=0;"
                              "maxplaybackrate=24000;sprop-maxcapturerate=16000\r\na=x\r\n"), "fmtp tamamlanmadi: %s", d);
      CHECK(rtcgovde::teklifDuzelt("v=0\r\na=rtpmap:0 PCMU/8000\r\n", d, sizeof(d)) == 0, "opus yokken degismemeli");
      CHECK(rtcgovde::teklifDuzelt(t1, d, 40) == 0, "kucuk tampona tasti");
      char oz2[300];
      rtcgovde::sdpOzet(t2, oz2, sizeof(oz2));
      CHECK(strstr(oz2, "a=fmtp:96 minptime=10") != nullptr, "ozet fmtp'yi gostermiyor: %s", oz2);
    }

    // d) link: kurulum sırasında bağlantı hatası (WebRTC'de ICE/DTLS) yeniden dener, ayar merdiveni inmez;
    //    Nova konuşurken mikrofon kapalıysa sessizlik her çerçevede gider (WebRTC seyreltmez)
    struct SahteRtc : Tasima {
      bool ac = false, bagHata = false;
      int baglanti = 0, kurulum = 0, kurulumHata = 1, konusurkenCerceve = 0;
      std::vector<std::pair<int, std::string>> kuyruk;
      std::string cur;
      char tx[64 * 1024];
      const char *ad() const override { return "sahte-rtc"; }
      bool baglan(const char *, uint16_t, const char *, const char *, uint32_t) override { baglanti++; ac = true; bagHata = false; kuyruk.clear(); return true; }
      bool acik() const override { return ac; }
      void kapat() override { ac = false; }
      char *txTampon() override { return tx; }
      size_t txKap() const override { return sizeof(tx); }
      bool olayGonder(size_t n) override {
        if (!ac) return false;
        std::string m(tx, n);
        if (m.find("\"session.start\"") != std::string::npos) {
          if (kurulum++ < kurulumHata) kuyruk.push_back({KAPANDI, ""});   // ICE kurulamadı
          else kuyruk.push_back({OLAY, "{\"type\":\"session.started\",\"session\":{\"id\":\"r2\"}}"});
        }
        if (m.find("\"type\":\"session.close\"") != std::string::npos)
          kuyruk.push_back({OLAY, "{\"type\":\"session.closed\",\"reason\":\"close_requested\",\"usage\":{\"seconds\":3}}"});
        return true;
      }
      bool sesGonder(const int16_t *, size_t) override {
        if (linkState() == LINK_SPEAK) konusurkenCerceve++;
        return ac;
      }
      int al() override {
        if (!ac) return KAPANDI;
        if (kuyruk.empty()) return YOK;
        if (kuyruk.front().first == KAPANDI) { kuyruk.erase(kuyruk.begin()); bagHata = true; return KAPANDI; }
        cur = kuyruk.front().second;
        return kuyruk.front().first;
      }
      const uint8_t *gelen() override { return (const uint8_t *)cur.data(); }
      size_t gelenUzunluk() const override { return cur.size(); }
      bool gelenKesildi() const override { return false; }
      size_t gelenKap() const override { return 0; }
      void birak() override { if (!kuyruk.empty()) kuyruk.erase(kuyruk.begin()); }
      bool yokla() override { return false; }
      uint32_t yoklamaYasi() const override { return 0; }
      TasimaSayac sayac() const override { return TasimaSayac(); }
      void rttSifirla() override {}
      void rttEnCokSifirla() override {}
      uint16_t kapanisKodu() const override { return 0; }
      const char *kapanisSebebi() const override { return bagHata ? "webrtc: ICE/DTLS kurulamadı" : ""; }
      const char *hata() const override { return "webrtc: ICE/DTLS kurulamadı (BAĞLANAMADI)"; }
      int httpDurum() const override { return 0; }
      const char *httpGovde() const override { return ""; }
      bool baglantiHatasi() const override { return bagHata; }
      bool sessizlikSeyrelt() const override { return false; }
    };
    static SahteRtc sr;
    linkSetBargeIn(false);
    run(WAKE_HOLDOFF_MS + 300);
    Serial.all.clear();
    Tasima *eski = linkTasimaKullan(&sr);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "kurulamayan baglantidan sonra baglanmadi (%s)", linkStateName());
    CHECK(sr.baglanti == 2 && sr.kurulum == 2, "yeniden denenmedi: baglanti %d, kurulum %d", sr.baglanti, sr.kurulum);
    CHECK(logHas("bağlantı kurulamadı: webrtc: ICE/DTLS kurulamadı (BAĞLANAMADI)"), "baglanti hatasi yazilmadi");
    CHECK(!logHas("kurulum reddedildi") && !logHas("daha sade ayarla") && !logHas("konuşma geçmişi bırakıldı"),
          "baglanti hatasi ayar reddi sayildi");
    // Nova konuşuyor (1,6 sn), mikrofon kapalı: sessizlik çerçevelerinin hepsi gider (80 ms'de bir ~20)
    for (int t = 0; t < 1600; t += 20) {
      std::string pcm;
      for (int i = 0; i < 24 * 20; i++) { int16_t v = (i / 10) & 1 ? 4000 : -4000; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
      sr.kuyruk.push_back({Tasima::SES, pcm});
    }
    run(1700);
    CHECK(sr.konusurkenCerceve >= 15, "Nova konusurken sessizlik seyreltildi: %d cerceve", sr.konusurkenCerceve);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    CHECK(linkTasimaKullan(eski) == &sr, "eski tasimaya donulmedi");
  }

  printf("== 36) WebRTC Aşama 6 özellik eşitliği ve [akış] / mik taşma telemetrisi (2.9.23)\n");
  {
    struct SahteRtcTam : Tasima {
      bool ac = false, bagHata = false, red400Once = true, olumcul401 = false;
      int baglanti = 0, toolSonuc = 0, continueN = 0, closeN = 0;
      std::string sonPostGovde, sonSoru, sonNot;
      std::vector<std::pair<int, std::string>> kuyruk;
      std::string cur;
      char tx[64 * 1024];
      const char *ad() const override { return "sahte-rtc-tam"; }
      bool baglan(const char *, uint16_t, const char *, const char *, uint32_t) override {
        baglanti++; ac = true; bagHata = false; kuyruk.clear(); return true;
      }
      bool acik() const override { return ac; }
      void kapat() override { ac = false; }
      char *txTampon() override { return tx; }
      size_t txKap() const override { return sizeof(tx); }
      bool olayGonder(size_t n) override {
        if (!ac) return false;
        std::string m(tx, n);
        if (m.find("\"session.start\"") != std::string::npos) {
          static char gov[64 * 1024], errEv[1024];
          size_t gl = rtcgovde::govdeYaz(tx, n, "v=0\r\nm=audio 9 UDP/TLS/RTP/SAVPF 111\r\na=rtpmap:111 opus/48000/2\r\n", gov, sizeof(gov));
          if (gl) sonPostGovde.assign(gov, gl);
          if (olumcul401) {
            size_t el = rtcgovde::hataOlayi(401, "{\"error\":{\"message\":\"Bad key\",\"code\":null}}", errEv, sizeof(errEv));
            kuyruk.push_back({OLAY, std::string(errEv, el)});
          } else if (red400Once) {
            red400Once = false;
            size_t el = rtcgovde::hataOlayi(400, "{\"error\":{\"message\":\"Unsupported delegation effort\",\"code\":\"invalid_param\"}}", errEv, sizeof(errEv));
            kuyruk.push_back({OLAY, std::string(errEv, el)});
          } else {
            kuyruk.push_back({OLAY, "{\"type\":\"session.started\",\"session\":{\"id\":\"r6\"}}"});
          }
        } else if (m.find("\"soru\"") != std::string::npos) {
          sonSoru = m;
        } else if (m.find("\"not_") != std::string::npos) {
          sonNot = m;
        } else if (m.find("\"function_call_output\"") != std::string::npos) {
          toolSonuc++;
        } else if (m.find("\"response.create\"") != std::string::npos) {
          continueN++;
        } else if (m.find("\"type\":\"session.close\"") != std::string::npos) {
          closeN++;
          kuyruk.push_back({OLAY, "{\"type\":\"session.closed\",\"reason\":\"close_requested\",\"usage\":{\"seconds\":5}}"});
        }
        return true;
      }
      bool sesGonder(const int16_t *, size_t) override { return ac; }
      int al() override {
        if (!ac) return KAPANDI;
        if (kuyruk.empty()) return YOK;
        cur = kuyruk.front().second;
        return kuyruk.front().first;
      }
      const uint8_t *gelen() override { return (const uint8_t *)cur.data(); }
      size_t gelenUzunluk() const override { return cur.size(); }
      bool gelenKesildi() const override { return false; }
      size_t gelenKap() const override { return 0; }
      void birak() override { if (!kuyruk.empty()) kuyruk.erase(kuyruk.begin()); }
      bool yokla() override { return false; }
      uint32_t yoklamaYasi() const override { return 0; }
      TasimaSayac sayac() const override { return TasimaSayac(); }
      void rttSifirla() override {}
      void rttEnCokSifirla() override {}
      uint16_t kapanisKodu() const override { return 0; }
      const char *kapanisSebebi() const override { return ""; }
      const char *hata() const override { return ""; }
      int httpDurum() const override { return 0; }
      const char *httpGovde() const override { return ""; }
      bool baglantiHatasi() const override { return bagHata; }
      bool sessizlikSeyrelt() const override { return false; }
    };
    static SahteRtcTam srt;
    run(WAKE_HOLDOFF_MS + 300);
    Serial.all.clear();
    Tasima *eski = linkTasimaKullan(&srt);

    // a) POST 400 -> ayar merdiveni iner ve ikinci denemede oturum açılır
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "400 sonrasinda baglanmadi (%s)", linkStateName());
    CHECK(srt.baglanti == 2 && logHas("daha sade ayarla deneniyor (basamak 1)"), "400 merdiveni inemedi");

    // b) Kullanıcı konuşur -> output_transcript -> SES -> fakePlayStart => [akış] kırılımı yazılır
    run(300);                                // hazır sesi koruma süresi (200 ms) geçsin
    int16_t eskiAmp = fakeMicAmp;
    fakeMicAmp = 4000;
    run(250);
    fakeMicAmp = eskiAmp;
    run(120);
    srt.kuyruk.push_back({Tasima::OLAY, "{\"type\":\"session.input_transcript.delta\",\"delta\":\"Merhaba Nova\"}"});
    run(100);
    srt.kuyruk.push_back({Tasima::OLAY, "{\"type\":\"session.output_transcript.delta\",\"delta\":\"Selam.\"}"});
    run(60);
    {
      std::string pcm;
      for (int i = 0; i < 24 * 40; i++) { int16_t v = (i / 10) & 1 ? 4000 : -4000; pcm += (char)(v & 255); pcm += (char)((v >> 8) & 255); }
      srt.kuyruk.push_back({Tasima::SES, pcm});
    }
    run(30);
    fakePlayStart = true;
    run(20);
    CHECK(logHas("[akış] cevap #") && logHas("son sesten ilk yazı ") && logHas("ilk ses ") &&
          logHas("hoparlör ") && logHas("yazı->ses "),
          "akis kirilimi yazilmadi: %s", Serial.all.c_str() + (Serial.all.size() > 600 ? Serial.all.size() - 600 : 0));

    // c) Yazılı soru, cihaz bildirimi, araç çağrısı, mik taşma sayacı ve veda
    linkSay("Hava nasıl?");
    run(2500);
    CHECK(srt.sonSoru.find("Hava nasıl?") != std::string::npos, "yazili soru veri kanalina gitmedi");
    linkNotify("Zamanlayıcı bitti.");
    run(200);
    CHECK(srt.sonNot.find("Zamanlayıcı bitti.") != std::string::npos, "bildirim veri kanalina gitmedi");

    int tr0 = toolRuns;
    srt.kuyruk.push_back({Tasima::OLAY, "{\"type\":\"response.event\",\"delegation_id\":\"d9\",\"event\":{\"type\":\"response.output_item.done\","
                                        "\"item\":{\"type\":\"function_call\",\"call_id\":\"c_rtc\",\"name\":\"set_volume\",\"arguments\":\"{\\\"level\\\":45}\"}}}"});
    run(200);
    CHECK(toolRuns == tr0 + 1 && srt.toolSonuc == 1 && srt.continueN == 1, "RTC arac cagrisi/devam gitmedi (%d/%d/%d)", toolRuns - tr0, srt.toolSonuc, srt.continueN);

    fakeMicDrops += 3;
    linkPrintStats();
    CHECK(logHas("mik taşma 3"), "mik tasma sayaci durum satirina yazilmadi");

    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    CHECK(srt.closeN == 1, "session.close veri kanalina gitmedi");

    // d) İkinci oturum: önceki konuşma POST gövdesine (input) taşınır
    run(WAKE_HOLDOFF_MS + 300);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "ikinci RTC oturumu acilmadi");
    CHECK(srt.sonPostGovde.find("\"input\"") != std::string::npos && srt.sonPostGovde.find("Merhaba Nova") != std::string::npos,
          "gecmis POST govdesine tasinmadi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");

    // e) 401 ölümcül hata: yeniden denemeden uyur
    run(WAKE_HOLDOFF_MS + 300);
    Serial.all.clear();
    srt.olumcul401 = true;
    int b0 = srt.baglanti;
    linkWake();
    CHECK(runUntil(LINK_IDLE, 3000), "401 olumcul hatada durmadi (%s)", linkStateName());
    CHECK(srt.baglanti == b0 + 1 && logHas("HATA:"), "401 sonrasinda yeniden denedi (%d)", srt.baglanti - b0);

    CHECK(linkTasimaKullan(eski) == &srt, "eski tasimaya donulmedi");
  }

  // ---- 37) 2.9.25: yumuşak sönümleme, hibrit hızlı kesme, RTC ön tampon 180 ms ve kesintisiz [akış] ----
  {
    printf("Test 37: PlayEngine::softFlush, onTamponMs, hizli kesme ve kesintisiz akis\n");

    // a) PlayEngine::softFlush: 80 ms sönümleme + yeni ses korunumu + isActive()
    {
      static uint8_t ring[48000];               // 1000 ms @ 24 kHz
      PlayEngine eng;
      const int B = 240;                        // 10 ms
      eng.init(ring, sizeof(ring), B, (size_t)B * 2 * 4);   // 40 ms ön tampon
      std::vector<int16_t> s1(B * 20, 10000);   // 200 ms @ +10000
      eng.write((const uint8_t *)s1.data(), s1.size() * 2);
      int16_t stereo[B * 2], scratch[B];
      for (int k = 0; k < 5; k++) eng.renderBlock(stereo, scratch, (uint32_t)(k * 10));
      CHECK(eng.isActive(), "calma aktif olmali");
      CHECK(!eng.takeEnd(), "henuz bitmemeli");
      eng.softFlush((size_t)B * 4);             // 40 ms sönümle
      CHECK(!eng.isActive(), "softFlush aninda isActive false donmeli");
      std::vector<int16_t> s2(B * 8, 20000);    // 80 ms yeni tur sesi hemen arkasına
      eng.write((const uint8_t *)s2.data(), s2.size() * 2);
      uint16_t pFirst = eng.renderBlock(stereo, scratch, 60);
      uint16_t pMid = eng.renderBlock(stereo, scratch, 70);
      uint16_t pEnd1 = eng.renderBlock(stereo, scratch, 80);
      uint16_t pEnd2 = eng.renderBlock(stereo, scratch, 90);
      CHECK(pFirst < 10000 && pMid < pFirst && pEnd2 < pMid && stereo[B * 2 - 2] == 0,
            "sonumleme azalmadi: %u -> %u -> %u -> %u", pFirst, pMid, pEnd1, pEnd2);
      CHECK(eng.takeEnd(), "sonumleme bitince evEnd uretilmeli");
      // Yeni turun sesi (+20000) korunup ön tampon sonrası çalınmalı
      uint16_t pNew = 0;
      for (int k = 0; k < 6; k++) { uint16_t pk = eng.renderBlock(stereo, scratch, (uint32_t)(100 + k * 10)); if (pk > pNew) pNew = pk; }
      CHECK(pNew >= 19000, "yeni ses korunmadi (tepe %u)", pNew);
    }

    // b) Tasima::onTamponMs + hibrit hızlı kesme + kesintisiz devam
    struct SahteRtcFast : public Tasima {
      bool ac = false;
      std::vector<std::pair<int, std::string>> kuyruk;
      std::string cur;
      char tx[64 * 1024];
      const char *ad() const override { return "sahte-rtc-fast"; }
      bool baglan(const char *, uint16_t, const char *, const char *, uint32_t) override { ac = true; kuyruk.clear(); return true; }
      bool acik() const override { return ac; }
      void kapat() override { ac = false; }
      char *txTampon() override { return tx; }
      size_t txKap() const override { return sizeof(tx); }
      bool olayGonder(size_t n) override {
        std::string m(tx, n);
        if (m.find("\"session.start\"") != std::string::npos)
          kuyruk.push_back({OLAY, "{\"type\":\"session.started\",\"session\":{\"id\":\"rf\"}}"});
        else if (m.find("\"session.close\"") != std::string::npos)
          kuyruk.push_back({OLAY, "{\"type\":\"session.closed\",\"reason\":\"close_requested\"}"});
        return true;
      }
      bool sesGonder(const int16_t *, size_t) override { return ac; }
      int al() override {
        if (!ac) return KAPANDI;
        if (kuyruk.empty()) return YOK;
        cur = kuyruk.front().second;
        return kuyruk.front().first;
      }
      const uint8_t *gelen() override { return (const uint8_t *)cur.data(); }
      size_t gelenUzunluk() const override { return cur.size(); }
      bool gelenKesildi() const override { return false; }
      size_t gelenKap() const override { return 0; }
      void birak() override { if (!kuyruk.empty()) kuyruk.erase(kuyruk.begin()); }
      bool yokla() override { return false; }
      uint32_t yoklamaYasi() const override { return 0; }
      TasimaSayac sayac() const override { return TasimaSayac(); }
      void rttSifirla() override {}
      void rttEnCokSifirla() override {}
      uint16_t kapanisKodu() const override { return 0; }
      const char *kapanisSebebi() const override { return ""; }
      const char *hata() const override { return ""; }
      int httpDurum() const override { return 0; }
      const char *httpGovde() const override { return ""; }
      bool sessizlikSeyrelt() const override { return false; }
      int onTamponMs() const override { return RTC_PREBUF_MS; }
    };
    static SahteRtcFast srf;
    run(WAKE_HOLDOFF_MS + 300);
    Serial.all.clear();
    fakeNetHeldMs = 0;
    fakeIsPlaying = false;
    int sf0 = spkSoftFlushes;
    Tasima *eski37 = linkTasimaKullan(&srf);
    linkSetBargeIn(true);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "fast-rtc acilmadi");
    CHECK(fakePrebuf == RTC_PREBUF_MS, "RTC on tampon %d != %d", fakePrebuf, RTC_PREBUF_MS);

    std::string pcm40;
    for (int i = 0; i < 24 * 40; i++) { int16_t v = (i / 10) & 1 ? 4000 : -4000; pcm40 += (char)(v & 255); pcm40 += (char)((v >> 8) & 255); }
    auto keepSpeaking = [&](uint32_t ms) {
      for (uint32_t t = 0; t < ms; t += 100) {
        srf.kuyruk.push_back({Tasima::SES, pcm40});
        run(100);
      }
    };
    keepSpeaking(100);
    CHECK(linkState() == LINK_SPEAK, "konusmaya gecmedi");

    // Guard içinde net söz uzun olsa da kesmez
    fakeNetHeldMs = 700;
    keepSpeaking(200);
    CHECK(linkState() == LINK_SPEAK && spkSoftFlushes == sf0, "barge guard icinde kesmemeli");

    // Guard geçtikten sonra kısa "hı hı" (300 ms) kesmez
    fakeNetHeldMs = 0;
    keepSpeaking(GPTLIVE_BARGE_GUARD_MS + 100);
    fakeNetHeldMs = 300;
    keepSpeaking(200);
    CHECK(linkState() == LINK_SPEAK && spkSoftFlushes == sf0, "kisa seste kesmemeli (%s)", linkStateName());

    // 800 ms'yi aşan net söz -> döküm olmadan hibrit hızlı kesme + yumuşak sönümleme!
    fakeBufferedMs = 180;
    fakeNetHeldMs = 700;                  // 2.9.37: "değil mi" kadar bir onay (500-700 ms) dökümden önce kesmez
    keepSpeaking(200);
    CHECK(linkState() == LINK_SPEAK && spkSoftFlushes == sf0, "700 ms soz hizli kesti");
    int th0 = spkHolds, tr0 = spkResumes;
    fakeNetHeldMs = 900;
    run(60);
    CHECK(linkState() == LINK_SPEAK && spkHolds == th0 + 1 && spkSoftFlushes == sf0, "hizli kesme sesi bekletmedi");   // 2.9.39
    run(GPTLIVE_END_GAP_MS + 100);         // model de susar: kesme kesinleşir
    CHECK(linkState() == LINK_LISTEN && spkResumes == tr0,
          "hizli kesme calismadi (%s, sf=%d, fade=%d)", linkStateName(), spkSoftFlushes - sf0, spkLastFadeMs);
    CHECK(logHas("hızlı kesme: 900 ms net söz") && logHas("sönümlendi"), "hizli kesme logu eksik");
    fakeNetHeldMs = 0;
    fakeBufferedMs = 0;

    // Kesilen turun kalan akışının bitmesini bekle (dropTurn kapansın), sonra yeni cevap ama hoparlör zaten çalıyorsa
    run(GPTLIVE_END_GAP_MS + 100);
    Serial.all.clear();
    fakeIsPlaying = true;
    srf.kuyruk.push_back({Tasima::SES, pcm40});
    run(40);
    fakePlayStart = true;
    run(40);
    CHECK(logHas("ön tampon 0 ms, kesintisiz devam"), "kesintisiz devam akis satiri eksik");
    size_t akisPos = Serial.all.find("[akış] cevap #");
    CHECK(akisPos != std::string::npos && Serial.all.find("[akış] cevap #", akisPos + 1) == std::string::npos,
          "akis satiri cift yazildi");
    fakeIsPlaying = false;

    linkSleep();
    CHECK(runUntil(LINK_IDLE, 3000), "uyumadi");
    CHECK(linkTasimaKullan(eski37) == &srf, "eski tasimaya donulmedi");
    CHECK(strcmp(linkTasimaAdi(), "websocket") == 0, "baslangic tasimasi websocket olmali");
    linkTasimaIste(&srf);
    run(30);
    CHECK(strcmp(linkTasimaAdi(), "sahte-rtc-fast") == 0, "linkTasimaIste uygulayamadi");
    linkTasimaIste(nullptr);
    run(30);
    CHECK(strcmp(linkTasimaAdi(), "websocket") == 0, "linkTasimaIste(nullptr) websocket'e donmedi");
  }

  {
    printf("Test 38: EES475 test kipi (koşucu + link): cümle gider, cevap ölçülür, satır yazılır, oturum kapanır\n");
    linkSleep();
    run(2000);
    ees475::Ortam O;
    O.ms = hookNow; O.cumleOrnek = eesOrnek; O.cumleKonusan = eesKonusan; O.cumleOku = eesOku; O.yolHazirla = eesHazirla;
    O.uyandir = linkWake; O.uyut = linkSleep; O.bosta = eesBosta; O.sayac = eesSayac; O.ramKb = eesRam;
    O.satir = eesSatirYaz; O.bilgi = eesBilgiYaz; O.bitti = eesBittiF; O.bellek = hookAlloc;
    CHECK(kos.kur(O), "kosucu bellegi");
    // Sunucu: her cümle bitince (koşucu "cevap bekleniyor"a geçince) döküm + 1 sn sesli cevap
    auto kosuSur = [&](uint32_t ms) {
      uint32_t end = fakeNow + ms;
      int cevaplanan = -1;
      while ((int32_t)(fakeNow - end) < 0 && (kos.aktif() || cevaplanan < 0)) {
        kos.adim();
        int anahtar = kos.yol() * 100 + kos.cumle();
        if (kos.durum() == ees475::Kosucu::K_CEVAP && cevaplanan != anahtar) {
          cevaplanan = anahtar;
          srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\"Merhaba \\\"Nova\\\"\"}");
          run(200);
          srv.push("{\"type\":\"session.input_transcript.delta\",\"delta\":\" çiçekçi\"}");
          srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"Tamam.\"}");
          srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}");
          run(30);
          fakePlayStart = true;
          for (int t = 0; t < 9; t++) { srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(100) + "\"}"); run(100); kos.adim(); }
          continue;
        }
        linkLoop();
        fakeNow += linkState() == LINK_IDLE ? 20 : 3;
      }
    };
    size_t s0 = srv.setups;
    int am0 = srv.audioMsgs;
    eesSatir.clear();
    ees475::Ayar a;
    a.yol = ees475::Y_PCM24;
    a.cumleN = 2;
    snprintf(a.kosul, sizeof(a.kosul), "bw_100k");
    kos.baslat(a);
    kosuSur(60000);
    CHECK(!kos.aktif() && eesBitti == 1, "kosu bitmedi (%s)", kos.kipAdi());
    CHECK(eesSatir.size() == 2, "satir sayisi %zu", eesSatir.size());
    CHECK(srv.setups == (int)s0 + 1, "tek oturum acilmali (%zu)", srv.setups - s0);
    CHECK(srv.lastSetup.find("delegation") == std::string::npos && srv.lastSetup.find("\"input\"") == std::string::npos,
          "test kipinde arka model ve gecmis olmamali: %.200s", srv.lastSetup.c_str());
    CHECK(srv.lastRate == 24000, "pcm24 hizi %d", srv.lastRate);
    CHECK(srv.audioMsgs - am0 == 26, "cumle sesi %d parca (beklenen 2 x 13; mikrofon gitmemeli)", srv.audioMsgs - am0);
    CHECK(linkState() == LINK_IDLE, "test sonunda oturum kapanmali");
    if (eesSatir.size() == 2) {
      const std::string &j = eesSatir[0];
      CHECK(j.find("\"yol\":\"ws_pcm_24k\"") != std::string::npos && j.find("\"kosul\":\"bw_100k\"") != std::string::npos &&
            j.find("\"cumle\":\"s01\"") != std::string::npos && j.find("\"konusan\":\"kisi\"") != std::string::npos &&
            j.find("\"kbps\":384") != std::string::npos, "alanlar: %s", j.c_str());
      CHECK(j.find("\"transkript\":\"Merhaba \\\"Nova\\\" çiçekçi\"") != std::string::npos, "transkript: %s", j.c_str());
      CHECK(j.find("\"hata\"") == std::string::npos, "hata olmamali: %s", j.c_str());
      // Sayaçlar: giden ~ 13 x 64 KB/sn'lik 80 ms parçası + sessizlik; kodlama 25 µs / 80 ms = 0,006 ms / 20 ms
      double giden = -1, gelen = -1, kod = -1;
      size_t q = j.find("\"giden_kbs\":");
      if (q != std::string::npos) giden = atof(j.c_str() + q + 12);
      q = j.find("\"gelen_kbs\":");
      if (q != std::string::npos) gelen = atof(j.c_str() + q + 12);
      q = j.find("\"kodlama_ms\":");
      if (q != std::string::npos) kod = atof(j.c_str() + q + 13);
      CHECK(giden > 30 && giden < 80 && gelen > 1 && fabs(kod - 0.00625) < 0.001, "sayaclar: giden %.2f gelen %.2f kodlama %.4f", giden, gelen, kod);
      long ilk = -9, paket = -9;
      size_t p = j.find("\"ilk_ses_ms\":");
      if (p != std::string::npos) ilk = atol(j.c_str() + p + 13);
      p = j.find("\"ilk_paket_ms\":");
      if (p != std::string::npos) paket = atol(j.c_str() + p + 15);
      CHECK(paket >= 700 && paket < 900 && ilk >= paket && ilk < paket + 100, "ilk_paket %ld, ilk_ses %ld", paket, ilk);
      CHECK(eesSatir[1].find("\"cumle\":\"s02\"") != std::string::npos, "ikinci satir: %s", eesSatir[1].c_str());
    }

    printf("  hepsi: dört yol sırayla (WebRTC masaüstünde yok: atlanır), G.711 kurulumu audio/pcmu\n");
    eesSatir.clear();
    a.yol = ees475::Y_HEPSI;
    a.cumleN = 1;
    a.ilkCumle = 2;
    // pcm16 kurulumu bir kez reddedilsin (basamak 1'e iner); sonraki yol yine tam ayarla (basamak 0) açılmalı
    srv.rejectIf = "\"rate\":16000";
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"code\":\"unknown_parameter\",\"message\":\"deneme reddi\"}}";
    srv.rejects = 0;
    kos.baslat(a);
    kosuSur(120000);
    CHECK(srv.rejects == 1, "ret sayisi %d", srv.rejects);
    CHECK(srv.lastSetup.find("speech_eagerness") != std::string::npos || srv.lastSetup.find("\"voice\"") != std::string::npos,
          "son kurulum sade ayarda: %.300s", srv.lastSetup.c_str());
    CHECK(!kos.aktif() && eesBitti == 2, "hepsi bitmedi");
    CHECK(eesSatir.size() == 3, "hepsi: %zu satir (beklenen 3)", eesSatir.size());
    if (eesSatir.size() == 3) {
      CHECK(eesSatir[0].find("ws_pcm_24k") != std::string::npos && eesSatir[1].find("ws_pcm_16k") != std::string::npos &&
            eesSatir[2].find("ws_g711_8k") != std::string::npos && eesSatir[2].find("\"cumle\":\"s03\"") != std::string::npos,
            "yol sirasi");
      CHECK(eesSatir[2].find("\"kbps\":64") != std::string::npos, "g711 kbps");
      for (auto &j : eesSatir) CHECK(j.find("\"hata\"") == std::string::npos, "hepsi: hata olmamali: %s", j.c_str());
    }
    CHECK(srv.lastRate == 8000 && srv.lastSetup.find("audio/pcmu") != std::string::npos, "son oturum G.711 olmali");
    bool atlandi = false;
    for (auto &b : eesBilgi) if (b.find("webrtc_opus_16k hazırlanamadı") != std::string::npos) atlandi = true;
    CHECK(atlandi, "webrtc atlanmali");

    printf("  sondaki sessizlikte gelen cevap geçerli, söz bitmeden gelen erken; atılan ses atlanır (ees3)\n");
    for (int tur = 0; tur < 3; tur++) {            // 0: sessizlikte cevap, 1: erken + ikinci cevap yok, 2: 3 parça atıldı
      eesSatir.clear();
      a.yol = ees475::Y_PCM24; a.ilkCumle = 0; a.cumleN = 1;
      static uint32_t dusen; dusen = 0;
      ees475::Ortam O2 = O;
      O2.mikDusen = []() -> uint32_t { return dusen; };
      kos.kur(O2);
      int am1 = srv.audioMsgs, biten = eesBitti;
      kos.baslat(a);
      uint32_t bas = 0, son = fakeNow + 60000;
      bool verdi = false;
      while (eesBitti == biten && (int32_t)(fakeNow - son) < 0) {
        kos.adim(); linkLoop(); fakeNow += linkState() == LINK_IDLE ? 20 : 3;
        if (!bas && kos.durum() == ees475::Kosucu::K_CALIYOR) { bas = fakeNow; if (tur == 2) dusen = 3; }
        bool simdi = bas && (tur == 2 ? kos.durum() == ees475::Kosucu::K_CEVAP : fakeNow - bas >= (tur ? 200u : 700u));
        if (simdi && !verdi) {
          verdi = true;
          srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + loudAudio(300) + "\"}");
          run(30);
          fakePlayStart = true;
        }
      }
      CHECK(eesSatir.size() == 1, "tur %d: %zu satir", tur, eesSatir.size());
      if (eesSatir.size() != 1) continue;
      const std::string &j = eesSatir[0];
      size_t p = j.find("\"ilk_ses_ms\":");
      long ilk = atol(j.c_str() + p + 13);
      if (tur == 0) CHECK(j.find("\"hata\"") == std::string::npos && ilk > 200 && ilk < 450, "sessizlikte cevap: %s", j.c_str());
      if (tur == 1) CHECK(j.find("erken_cevap") != std::string::npos && j.find("\"ilk_ses_ms\":null") != std::string::npos, "erken: %s", j.c_str());
      if (tur == 2) CHECK(j.find("\"kayip_ses_ms\":240") != std::string::npos && j.find("\"hata\"") == std::string::npos && srv.audioMsgs - am1 == 10,
                          "atilan ses: %d parca, %s", srv.audioMsgs - am1, j.c_str());
      CHECK(runUntil(LINK_IDLE, 3000), "oturum kapanmali");
    }
    // ees4: gönderim takılınca biriken parçalar art arda gelirken cümle başlamaz, gerçek hız dönünce başlar
    {
      static uint32_t zaman; zaman = 100000;
      static std::vector<uint32_t> cumleAt; cumleAt.clear();
      ees475::Kosucu k2;
      ees475::Ortam O3 = O;
      O3.ms = []() { return zaman; };
      static bool uyku; uyku = true;
      O3.bosta = []() { return uyku; };
      O3.uyandir = []() { uyku = false; };
      O3.uyut = []() { uyku = true; };
      O3.yolHazirla = [](int) { return true; };
      O3.bitti = []() {};
      k2.kur(O3);
      a.cumleN = 1; a.ilkCumle = 0;
      k2.baslat(a);
      k2.adim(); k2.adim(); zaman += 400; k2.adim();
      k2.olay(1, 0, nullptr);
      int16_t f[1280];
      for (int i = 0; i < 10; i++) { zaman += 80; k2.ses(f, 1280, true); }
      zaman += 1300;                                // takılma, sonra 16 parça 3 ms arayla
      int biriken = 0;
      for (int i = 0; i < 16; i++) { biriken += k2.ses(f, 1280, true) == 1; zaman += 3; }
      CHECK(biriken == 0 && k2.durum() == ees475::Kosucu::K_ARA, "cumle birikmis parcalarla basladi (%d)", biriken);
      int basladi = -1;
      for (int i = 0; i < 6 && basladi < 0; i++) { zaman += 80; if (k2.ses(f, 1280, true) == 1) basladi = i; }
      CHECK(basladi >= 2 && basladi <= 3, "gercek hizda baslamadi (%d)", basladi);
    }
    kos.kur(O);
    eesBitti = 2;

    printf("  yüklenmemiş cümle ve durdurma\n");
    eesSatir.clear();
    a.yol = ees475::Y_PCM16;
    a.ilkCumle = 5;
    a.cumleN = 2;
    kos.baslat(a);
    kos.adim();
    CHECK(!kos.aktif() && eesBitti == 3, "yuklenmemis cumlelerle baslamamali");
    a.ilkCumle = 0;
    kos.baslat(a);
    for (int i = 0; i < 4000 && kos.durum() != ees475::Kosucu::K_CALIYOR; i++) { kos.adim(); linkLoop(); fakeNow += 3; }
    CHECK(kos.durum() == ees475::Kosucu::K_CALIYOR, "cumle baslamadi (%s)", kos.kipAdi());
    kos.durdur();
    kos.adim();
    CHECK(!kos.aktif() && eesBitti == 4 && eesSatir.empty(), "durdurma");
    CHECK(runUntil(LINK_IDLE, 3000), "durdurunca oturum kapanmali");
    gptlive::setBicim(GPTLIVE_AUDIO_RATE == 16000 ? gptlive::BICIM_PCM16 : gptlive::BICIM_PCM24);
  }

  printf("== 2.9.37: yarım gelen onay sözü kesmez, gerçek söz hemen keser\n");
  {
    linkSetBargeIn(true);
    echoWorks = true;
    fakeNetHeldMs = 0;
    auto soz = [](const char *t) { srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\"") + t + "\"}"); };
    auto ac = [&]() {                                  // yeni oturum, Nova konuşuyor, ilk anların koruması geçti
      run(WAKE_HOLDOFF_MS + 300);
      linkWake();
      CHECK(runUntil(LINK_LISTEN, 6000), "acilmadi");
      run(300);
      fakeBufferedMs = 200;
      novaSpeaks(GPTLIVE_BARGE_GUARD_MS + 300);
      CHECK(linkState() == LINK_SPEAK, "konusmuyor (%s)", linkStateName());
      Serial.all.clear();
    };
    auto kapa = [&]() { fakeBufferedMs = 0; linkSleep(); CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi"); };

    ac();
    int k0 = spkSoftFlushes;
    soz(" Değ");
    novaSpeaks(300);
    CHECK(spkSoftFlushes == k0, "ilk parcada kesti");
    soz("il mi");
    novaSpeaks(1500);
    CHECK(spkSoftFlushes == k0 && linkState() == LINK_SPEAK && logHas("onay sesi, Nova'nın sözü kesilmedi"), "\"degil mi\" kesti");
    soz(" Dur");
    novaSpeaks(100);
    CHECK(spkSoftFlushes == k0 + 1 && logHas("söz kesildi (araya girdin"), "onaydan sonraki gercek soz kesmedi");
    kapa();

    ac();
    k0 = spkSoftFlushes;
    soz(" Değ");
    novaSpeaks(GPTLIVE_SOZ_BEKLE_MS - 200);
    CHECK(spkSoftFlushes == k0, "bekleme dolmadan kesti");
    int b0 = spkHolds;
    novaSpeaks(400);
    CHECK(spkHolds == b0 + 1 && spkSoftFlushes == k0, "devami gelmeyen soz bekletmedi");
    kapa();

    // ---- 2.9.39: geri alınabilir kesme
    printf("== 2.9.39: geri alınabilir kesme\n");
    ac();
    int h0 = spkHolds, r0 = spkResumes, f0 = spkFlushes;
    for (const char *m : {" Um", " Umm.", " Uhm", " Ya"}) soz(m);
    novaSpeaks(1500);
    CHECK(spkHolds == h0 && linkState() == LINK_SPEAK, "miriltida sustu");
    soz(" şey");                                        // kısa, belirsiz: ses bekletilir
    novaSpeaks(100);
    CHECK(spkHolds == h0 + 1 && spkFlushes == f0 && linkState() == LINK_SPEAK, "belirsiz soz bekletmedi");
    size_t sb = spkBytes;
    novaSpeaks(600);
    CHECK(spkBytes > sb && spkResumes == r0, "bekletirken gelen ses saklanmiyor");
    fakeMicAmp = 0;
    novaSpeaks(1500);                                   // model sürdürdü, kullanıcı sustu
    CHECK(spkResumes == r0 + 1 && spkFlushes == f0 && linkState() == LINK_SPEAK && logHas("geri alındı"), "geri alinmadi");
    soz(" şey");
    novaSpeaks(100);
    run(GPTLIVE_END_GAP_MS + 200);                      // model de sustu
    CHECK(spkFlushes == f0 + 1 && linkState() == LINK_LISTEN && logHas("model de sustu"), "kesme kesinlesmedi (%s)", linkStateName());
    kapa();

    // 2.9.41: yazısız hızlı kesme, model cümlesini zaten bitirmiş (28 Aralık 144/161 sn): kalan ses atılmaz
    ac();
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu işin sonunu ben de bekleme\"}");
    novaSpeaks(300);
    fakeBufferedMs = 1800;                              // hoparlörde kalan ses var: son kelimelerin altyazısı kuyrukta bekliyor
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\"dim açıkçası.\"}");
    novaSpeaks(200);
    fakeMicAmp = 0;
    run(300);                                           // akış durdu
    h0 = spkHolds; r0 = spkResumes; f0 = spkFlushes;
    fakeNetHeldMs = 800;
    run(30);
    fakeNetHeldMs = 0;
    CHECK(spkHolds == h0 + 1, "hizli kesme bekletmedi");
    run(GPTLIVE_TUT_YANKI_MS - 150);                    // Nova'nın yankısı sönene kadar karar verilmez
    CHECK(spkResumes == r0, "yanki sonmeden surdurdu");
    run(250);
    CHECK(spkResumes == r0 + 1 && spkFlushes == f0 && linkState() == LINK_SPEAK, "biten cumlenin sonu atildi (%s)", linkStateName());
    fakeNetHeldMs = 2000;                               // geri alınan hızlı kesmeden sonra sayaç tek başına kesmez
    novaSpeaks(300);
    CHECK(spkHolds == h0 + 1, "geri alinan hizli kesme hemen yinelendi");
    fakeNetHeldMs = 0;
    int k9 = spkSoftFlushes;
    fakeMicAmp = 9000;
    novaSpeaks(100);
    soz(" Dur");                                        // yazı yine keser
    novaSpeaks(100);
    fakeMicAmp = 0;
    CHECK(spkSoftFlushes == k9 + 1, "yasak sirasinda dur kesmedi");
    fakeBufferedMs = 0;
    kapa();

    // Bekletirken model susmuşsa kesin söz ("hayır") yalnızca kalan sesi atar; hemen ardından gelen cevap yutulmaz
    for (int gec : {0, 50, 300, 700}) {
      ac();
      srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu kadar.\"}");
      novaSpeaks(400);
      fakeBufferedMs = 1800;
      fakeMicAmp = 9000;
      run(500);
      fakeNetHeldMs = 800;
      run(30);
      fakeNetHeldMs = 0;
      run(700);
      soz(" Hayır onu demedim");
      if (gec) run(gec);
      fakeBufferedMs = 0;
      fakeMicAmp = 0;
      size_t sb = spkBytes;
      novaSpeaks(2000);
      CHECK(spkBytes - sb >= 48 * 1800, "kesin sozden %d ms sonraki cevap yutuldu: %u ms", gec, (unsigned)((spkBytes - sb) / 48));
      kapa();
    }
    // Gerçek kesmenin yazısı, geri alındıktan ve yeni cevap başladıktan sonra geldi: yeni cevap kesilmez
    for (int yazi : {100, 400, 900}) {
      ac();
      srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu kadar.\"}");
      novaSpeaks(400);
      fakeBufferedMs = 1800;
      fakeMicAmp = 9000;
      run(500);
      fakeNetHeldMs = 800;
      run(30);
      fakeNetHeldMs = 0;
      run(100);
      fakeMicAmp = 0;
      run(GPTLIVE_TUT_YANKI_MS + 200);
      size_t sb = spkBytes;
      f0 = spkFlushes;
      for (int t = 0; t < 2000; t += 100) { if (t == yazi) soz(" Hayır onu demedim"); novaSpeaks(100); }
      CHECK(spkFlushes == f0 && spkBytes - sb >= 48 * 1800, "gec yazi (%d ms) yeni cevabi kesti: %u ms", yazi, (unsigned)((spkBytes - sb) / 48));
      kapa();
    }
    // Hızlı kesmenin yazısı Nova'nın kendi yankısı çıktı: yazısız sayılır, cümlenin sonu atılmaz ve yasak başlar
    ac();
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu işin sonunu ben de beklemedim açıkçası.\"}");
    novaSpeaks(500);
    fakeBufferedMs = 1800;
    fakeMicAmp = 0;
    run(300);
    r0 = spkResumes; f0 = spkFlushes; h0 = spkHolds;
    fakeNetHeldMs = 800;
    run(30);
    fakeNetHeldMs = 0;
    run(400);
    soz(" beklemedim");
    { size_t sb = spkBytes;                             // bekletirken gelen sessizlik tampona yazılmaz
      for (int t = 0; t < 300; t += 100) { srv.push("{\"type\":\"session.output_audio.delta\",\"delta\":\"" + silentAudio(100) + "\"}"); run(100); }
      CHECK(spkBytes == sb, "bekletirken %u ms sessizlik yazildi", (unsigned)((spkBytes - sb) / 48)); }
    run(GPTLIVE_TUT_YANKI_MS);
    CHECK(spkResumes == r0 + 1 && spkFlushes == f0, "yanki yazisi kesmeyi kesinlestirdi (%s)", linkStateName());
    fakeNetHeldMs = 2000;
    novaSpeaks(300);
    fakeNetHeldMs = 0;
    CHECK(spkHolds == h0 + 1, "yanki yazisindan sonra hizli kesme yinelendi");
    fakeBufferedMs = 0;
    kapa();

    ac();                                               // geri alınan söz gerçekmiş: yazısı 0,3 sn sonra geldi, yasak kalkar
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu kadar.\"}");
    novaSpeaks(500);
    fakeBufferedMs = 1800;
    fakeMicAmp = 0;
    run(300);
    r0 = spkResumes;
    fakeNetHeldMs = 800;
    run(30);
    fakeNetHeldMs = 0;
    run(GPTLIVE_TUT_YANKI_MS + 100);
    CHECK(spkResumes == r0 + 1, "surdurmedi");
    novaSpeaks(300);
    soz(" bir");
    novaSpeaks(2500);
    h0 = spkHolds;
    fakeNetHeldMs = 2000;
    novaSpeaks(300);
    fakeNetHeldMs = 0;
    CHECK(spkHolds == h0 + 1, "gec gelen gercek sozden sonra hizli kesme hala yasak");
    fakeBufferedMs = 0;
    kapa();

    ac();                                               // cihaz "cevap bitti" demiş olsa da (genDone) yazısız kesme geri alınabilir
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu kadar mı?\"}");
    novaSpeaks(400);
    fakeBufferedMs = 1800;
    run(GPTLIVE_END_GAP_MS + 100);
    r0 = spkResumes; f0 = spkFlushes; k9 = spkSoftFlushes;
    fakeNetHeldMs = 800;
    run(30);
    fakeNetHeldMs = 0;
    run(GPTLIVE_TUT_YANKI_MS + 100);
    CHECK(spkResumes == r0 + 1 && spkFlushes == f0 && spkSoftFlushes == k9, "genDone iken yazisiz kesme kesinlesti");
    fakeBufferedMs = 0;
    kapa();

    ac();                                               // aynı durumda kullanıcı gerçekten konuşuyorsa bekletme sürer, yazı gelince kesilir
    srv.push("{\"type\":\"session.output_transcript.delta\",\"delta\":\" Bu kadar.\"}");
    novaSpeaks(400);
    fakeBufferedMs = 1800;
    fakeMicAmp = 9000;
    h0 = spkHolds; r0 = spkResumes; f0 = spkFlushes;
    run(300);
    fakeNetHeldMs = 800;
    run(30);
    fakeNetHeldMs = 0;
    run(1000);
    CHECK(spkHolds == h0 + 1 && spkResumes == r0 && linkState() == LINK_SPEAK, "konusurken bekletme bitti (%s)", linkStateName());
    soz(" Bir şey");
    run(100);
    CHECK(spkFlushes == f0 + 1 && spkResumes == r0 && linkState() == LINK_LISTEN, "yazi gelince kesmedi (%s)", linkStateName());
    fakeMicAmp = 0;
    fakeBufferedMs = 0;
    kapa();

    ac();                                               // bekletilirken "dur" gelirse beklemeden kesilir
    h0 = spkHolds; f0 = spkFlushes;
    soz(" şey");
    novaSpeaks(100);
    soz(" dur");
    novaSpeaks(100);
    CHECK(spkHolds == h0 + 1 && spkFlushes == f0 + 1 && linkState() == LINK_LISTEN, "bekletirken dur kesmedi");
    kapa();

    ac();                                               // hızlı kesme onay sesiymiş: model sussa da söz tamamlanır
    h0 = spkHolds; r0 = spkResumes; f0 = spkFlushes;
    fakeNetHeldMs = 900;
    novaSpeaks(100);
    fakeNetHeldMs = 0;
    CHECK(spkHolds == h0 + 1, "hizli kesme yok");
    fakeNetHeldMs = 1000;                               // "aynen aynen": ses hâlâ sürüyor, yeniden kesmemeli
    soz(" Aynen");
    novaSpeaks(300);
    fakeNetHeldMs = 0;
    CHECK(spkResumes == r0 + 1 && spkFlushes == f0 && spkHolds == h0 + 1, "onay cikinca surdurmedi (%d)", spkHolds - h0);
    kapa();

    ac();                                               // yazısı onay çıkan sözde hızlı kesme daha uzun söz ister
    h0 = spkHolds; k0 = spkSoftFlushes;
    soz(" Evet, evet, aynen");
    run(50);
    fakeNetHeldMs = 1000;
    novaSpeaks(100);
    CHECK(spkHolds == h0 && spkSoftFlushes == k0, "uzun onay hizli kesti");
    fakeNetHeldMs = GPTLIVE_FAST_CUT_ONAY_MS + 100;
    novaSpeaks(100);
    fakeNetHeldMs = 0;
    CHECK(spkHolds == h0 + 1, "cok uzun soz bekletmedi");
    kapa();

    ac();                                               // uzun onay zinciri tamponu doldurunca "dur" yine görülür
    k0 = spkSoftFlushes;
    for (int i = 0; i < 60; i++) { soz(" evet"); novaSpeaks(100); }
    soz(" dur");
    novaSpeaks(100);
    CHECK(spkSoftFlushes == k0 + 1, "dolu tamponda dur gorulmedi");
    kapa();

    for (const char *m : {"Um", "um hım", "Uhm.", "Hımm", "Mhm", "Mm-hm", "Evet canım"})
      CHECK(sozkesme::karar(m, true) == sozkesme::ONAY_SOZU, "onay sayilmadi: %s", m);
    for (const char *m : {"Dur", "Yok", "mi", "kes", "Şimdi anlatma", "Um dur"})
      CHECK(sozkesme::karar(m, true) == sozkesme::GERCEK, "gercek soz sayilmadi: %s", m);
    CHECK(sozkesme::kesinKes("evet dur") && sozkesme::kesinKes("bana hava durumunu anlat") && !sozkesme::kesinKes("şey") &&
          !sozkesme::kesinKes("evet evet aynen tamam"), "kesinKes");

    printf("   susma kararı modelde (deneme): cihaz sesle kesmez, düğme keser\n");
    linkSetKesmeModelde(true);
    ac();
    k0 = spkSoftFlushes;
    soz(" Dur");
    fakeNetHeldMs = 3000;
    novaSpeaks(1000);
    fakeNetHeldMs = 0;
    CHECK(spkSoftFlushes == k0 && linkState() == LINK_SPEAK, "model kipinde cihaz kesti");
    CHECK(logCount("susma kararı modelde") == 1, "model kipi satiri %d", (int)logCount("susma kararı modelde"));
    linkButton();
    run(50);
    CHECK(logHas("söz kesildi (buton)"), "dugme kesmedi");
    linkSetKesmeModelde(false);
    kapa();
  }

  printf("== 2.9.37: ön kayıt: bağlanırken söylenen modele gider\n");
  {
    auto bagla = [&](int sesliMs, int sessizMs) {      // bağlanırken önce konuşulur, sonra susulur; oturum sonra açılır
      run(WAKE_HOLDOFF_MS + 300);
      Serial.all.clear();
      srv.beklet = true;
      srv.audioMsgs = 0;
      fakeMicAmp = 300;
      wakeTrigger = true;
      CHECK(runUntil(LINK_CONNECTING, 3000), "baglanmaya gecmedi");
      run(400);                                        // "Hey Nova"nın kuyruğu ve kısa bir ara
      fakeMicAmp = 6000;
      run((uint32_t)sesliMs);
      fakeMicAmp = 300;
      run((uint32_t)sessizMs);
      CHECK(linkState() == LINK_CONNECTING && micDerin, "baglanirken kuyruk derin degil");
      srv.beklet = false;
      srv.startYolla();
      CHECK(runUntil(LINK_LISTEN, 1000), "acilmadi");
    };
    linkSetBargeIn(false);
    int c0 = chimes;
    int u0 = wakeChimes;
    bagla(1600, 800);                                  // söz bitmiş: hazır sesi çalar ama ön kaydı geciktirmez
    CHECK(wakeChimes == u0 + 1 && chimes == c0 + 1, "uyanma sesi %d, hazir sesi %d", wakeChimes - u0, chimes - c0);
    CHECK(logHas("ön kayıt: bağlanırken konuştun"), "on kayit satiri yok");
    run(1500);
    CHECK(srv.audioMsgs >= 1600 / 80 + 800 / 80 + 1500 / 80 - 4 && srv.audioMsgs <= 1600 / 80 + 800 / 80 + 1500 / 80 + 8,
          "giden cerceve %d", srv.audioMsgs);
    CHECK(!micDerin && logHas("ön kayıt bitti"), "on kayittan sonra kuyruk sigi degil");
    {                                                  // 2.9.38: panelin "Hız" sekmesine giden açılış kaydı
      const gecikme::Acilis &g = gecikme::K.acilis[(gecikme::K.acilisSay - 1) % gecikme::ACILIS_N];
      CHECK(gecikme::K.acilisSay > 0 && g.toplam >= 2600 && g.toplam < 4500 && g.sunucu >= 2600 && g.sunucu <= g.toplam,
            "acilis kaydi: sunucu %u, toplam %u ms", g.sunucu, g.toplam);
      CHECK(g.adres + g.sifre + g.kapi + g.sunucu <= g.toplam && g.onKayit > 1400 && !g.webrtc && g.deneme == 1,
            "acilis adimlari: %u %u %u %u, on kayit %u", g.adres, g.sifre, g.kapi, g.sunucu, g.onKayit);
      CHECK(linkAsama() == gecikme::DINLIYOR && gecikme::K.cevapSay > 0, "asama %d, cevap %u", linkAsama(), (unsigned)gecikme::K.cevapSay);
      const gecikme::Cevap &c = gecikme::K.cevap[(gecikme::K.cevapSay - 1) % gecikme::CEVAP_N];
      CHECK(c.hoparlor >= c.ses && c.ses < 20000, "cevap kirilimi: %u %u %u", c.yazi, c.ses, c.hoparlor);
    }
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi");

    // Oturum açılırken söz sürüyor: hazır sesi çalınmaz
    c0 = chimes;
    bagla(1600, 0);
    CHECK(chimes == c0 && logHas("söz sürüyor, hazır sesi çalınmadı"), "sozun ustune hazir sesi caldi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi");

    // Uyanma sesinin yankısı söz sayılmaz (400 ms'lik ses + oda kuyruğu: sayılmayan bölüm sesin süresine uymalı)
    wakeChimeSure = 400;
    run(WAKE_HOLDOFF_MS + 300);
    srv.beklet = true;
    fakeMicAmp = 6000;
    linkWake();
    CHECK(runUntil(LINK_CONNECTING, 3000), "baglanmadi");
    run(600);
    fakeMicAmp = 300;
    run(2000);
    wakeChimeSure = 140;
    Serial.all.clear();
    srv.beklet = false;
    srv.startYolla();
    CHECK(runUntil(LINK_LISTEN, 1000) && !logHas("ön kayıt: bağ"), "uyanma sesinin yankisi soz sayildi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi");

    // Konuşulmadıysa: hazır sesi çalar, bağlanırken gelen ses gitmez
    c0 = chimes;
    bagla(0, 2400);
    CHECK(chimes == c0 + 1 && !logHas("ön kayıt: bağ") && !micDerin, "sessiz baglanmada on kayit gitti");
    CHECK(srv.audioMsgs <= 2, "sessiz on kayit gonderildi (%d)", srv.audioMsgs);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi");

    // Uzun bağlanma: son ON_KAYIT_MS kalır; bağlanırken vazgeçilirse kuyruk sığ kalır
    bagla(ON_KAYIT_MS + 1000, 0);
    CHECK(logHas("ön kayıt: bağlanırken konuştun, 8000 ms"), "uzun on kayit siniri");
    {                                                  // 2.9.40: sunucuya gerçek zamanın en çok 4 sn önünde ses yığılır
      uint32_t t0 = fakeNow;
      int m0 = srv.audioMsgs, enOnde = 0;
      fakeMicAmp = 6000;                               // söz sürüyor: sessizlik atlanamaz
      for (int i = 0; i < 100; i++) {
        run(50);
        int onde = (srv.audioMsgs - m0) * 80 - (int)(fakeNow - t0);
        if (onde > enOnde) enOnde = onde;
      }
      CHECK(enOnde > 3000 && enOnde <= ON_KAYIT_ONDE_MS + 200, "on kayit yigini %d ms", enOnde);
      fakeMicAmp = 300;                                // susunca fazla sessizlik atlanır, canlı sese yetişilir
      run(9000);
      CHECK(logHas("ön kayıt bitti") && !micDerin, "yigin sinirindan sonra canli sese gecilmedi");
    }
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000) && !micDerin, "kapaninca kuyruk derin kaldi");
    run(WAKE_HOLDOFF_MS + 300);
    srv.beklet = true;
    linkWake();
    CHECK(runUntil(LINK_CONNECTING, 3000), "baglanmadi");
    run(200);
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000) && !micDerin, "vazgecince kuyruk derin kaldi");
    srv.beklet = false;

    // Yazılı soruda ön kayıt yok
    int d0 = micDerinAc;
    run(WAKE_HOLDOFF_MS + 300);
    linkSay("saat kac");
    CHECK(runUntil(LINK_LISTEN, 6000) || linkState() == LINK_THINK, "yazili soru acilmadi");
    CHECK(micDerinAc == d0, "yazili soruda on kayit basladi");
    linkSleep();
    CHECK(runUntil(LINK_IDLE, 4000), "kapanmadi");
  }

  printf("== 2.9.39: kurulumda kopan bağlantı ayar reddi sayılmaz, WiFi kopması beklenir, bekletme motoru\n");
  {
    auto temiz = [&] { linkSleep(); runUntil(LINK_IDLE, 4000); run(WAKE_HOLDOFF_MS + 300); Serial.all.clear(); };
    temiz();
    srv.beklet = true;
    linkWake();
    CHECK(runUntil(LINK_CONNECTING, 1000), "baglanmadi");
    run(300);
    int s0 = srv.setups;
    CHECK(s0 > 0 && srv.lastSetup.find("web_search") != std::string::npos, "kurulumda web aramasi yok");
    srv.conn = false;                                   // kapanış çerçevesi yok: ağ koptu
    srv.beklet = false;
    CHECK(runUntil(LINK_LISTEN, 15000), "kopmadan sonra acilmadi");
    CHECK(srv.setups == s0 + 1 && !logHas("kurulum reddedildi") && srv.lastSetup.find("web_search") != std::string::npos &&
          srv.lastSetup.find("set_volume") != std::string::npos, "ag kopmasi ayari sadelestirdi");
    temiz();

    linkSetNetUp(false);
    linkWake();
    run(3000);
    CHECK(linkState() == LINK_CONNECTING && logHas("WiFi yok"), "WiFi kisa sure yokken bekledi mi (%s)", linkStateName());
    linkSetNetUp(true);
    CHECK(runUntil(LINK_LISTEN, 8000), "WiFi gelince acilmadi");
    temiz();
    linkSetNetUp(false);
    linkWake();
    run(LINK_WIFI_BEKLE_MS + 2000);
    CHECK(linkState() == LINK_IDLE, "WiFi hic gelmedi, uykuya donmedi");
    linkSetNetUp(true);
    temiz();

    linkWake();
    CHECK(runUntil(LINK_LISTEN, 6000), "acilmadi");
    int o0 = srv.opens;
    srv.push("{\"type\":\"session.closed\",\"reason\":\"expired\"}");    // sunucu kapattı, soket açık kaldı
    run(3000);
    CHECK(srv.opens == o0 + 1 || linkState() == LINK_IDLE, "olu oturumda bekledi");
    temiz();

    // Ağ görevi uzun istekteyken motor dinler; duyunca istek bırakılır
    run(500);
    CHECK(linkState() == LINK_IDLE && armed && !linkBostaDinle(), "bosta: istek birakilmamali");
    wakeTrigger = true;
    bool birakti = false;
    for (int i = 0; i < 20 && !birakti; i++) { fakeNow += 20; birakti = linkBostaDinle(); }
    CHECK(birakti && linkState() == LINK_IDLE, "istek beklerken Hey Nova duyulmadi");
    CHECK(runUntil(LINK_LISTEN, 6000), "ardindan oturum acilmadi");
    linkSleep();
    runUntil(LINK_IDLE, 4000);

    // Motor: bekletilen ses kaybolmaz, kaldığı yerden sürer
    static uint8_t halka[96000];
    PlayEngine e;
    e.init(halka, sizeof(halka), 240, 4800);
    std::vector<int16_t> pcm(24000);
    for (size_t i = 0; i < pcm.size(); i++) pcm[i] = (int16_t)(1000 + i % 20000);
    e.write((const uint8_t *)pcm.data(), pcm.size() * 2);
    int16_t cik[480], monoB[240];
    uint32_t t = 1000;
    size_t son = 0;
    for (int i = 0; i < 40; i++, t += 10) e.renderBlock(cik, monoB, t);
    son = e.count() / 2;
    e.hold(1200);
    for (int i = 0; i < 100; i++, t += 10) e.renderBlock(cik, monoB, t);
    CHECK(!e.isActive() && cik[0] == 0 && cik[479] == 0, "bekletirken ses var");
    CHECK(e.count() / 2 == son, "bekletilen ses degisti: %zu -> %zu", son, e.count() / 2);
    e.resume();
    int sesli = 0;
    for (int i = 0; i < 60; i++, t += 10) { e.renderBlock(cik, monoB, t); if (cik[0]) sesli++; }
    CHECK(e.isActive() && sesli > 30, "devam etmedi (%d)", sesli);
    e.hold(1200);
    for (int i = 0; i < 20; i++, t += 10) e.renderBlock(cik, monoB, t);
    e.flush();
    e.renderBlock(cik, monoB, t += 10);
    CHECK(e.count() == 0, "bekletilen ses atilmadi");
    e.write((const uint8_t *)pcm.data(), 9600 * 2);
    sesli = 0;
    for (int i = 0; i < 20; i++, t += 10) { e.renderBlock(cik, monoB, t); if (cik[0]) sesli++; }
    CHECK(sesli > 10, "atildiktan sonra yeni ses calmadi (%d)", sesli);
  }

  printf("== 2.9.40: ücret sınırı, yankı veda sayılmaz, ses adı, yenilemede ön kayıt ve altyazı, bitişik kelimeler\n");
  {
    auto temiz = [&] { linkSleep(); runUntil(LINK_IDLE, 4000); run(WAKE_HOLDOFF_MS + 300); Serial.all.clear(); lines.clear(); };
    auto ac = [&] { temiz(); linkWake(); CHECK(runUntil(LINK_LISTEN, 6000), "acilmadi"); run(500); };
    auto soz = [](const char *t) { srv.push(std::string("{\"type\":\"session.input_transcript.delta\",\"delta\":\"") + t + "\"}"); };
    auto sozN = [](const char *t) { srv.push(std::string("{\"type\":\"session.output_transcript.delta\",\"delta\":\"") + t + "\"}"); };

    // Odada televizyon: 12 sn'de bir yabancı söz, Nova hiç cevap vermiyor
    ac();
    uint32_t t0 = fakeNow;
    while (linkState() != LINK_IDLE && fakeNow - t0 < 1200000) { soz(" haberlerin devami birazdan"); run(12000); }
    CHECK(fakeNow - t0 > LINK_CEVAPSIZ_MS - 20000 && fakeNow - t0 < LINK_CEVAPSIZ_MS + 20000 && logHas("Nova cevap vermedi"),
          "televizyon: oturum %u sn acik kaldi", (unsigned)((fakeNow - t0) / 1000));
    // Karşılıklı konuşma bu sınıra takılmaz; toplam sınırda ilk sessizlikte kapanır
    ac();
    t0 = fakeNow;
    while (linkState() != LINK_IDLE && fakeNow - t0 < 2 * LINK_KONUSMA_EN_COK_MS) { liveTurn(" peki sonra ne oldu", "Sonra yola devam ettiler, ister misin?"); run(15000); }
    CHECK(fakeNow - t0 > LINK_KONUSMA_EN_COK_MS - 1000 && fakeNow - t0 < LINK_KONUSMA_EN_COK_MS + 20000 && logHas("ücret sınırı"),
          "uzun konusma %u sn", (unsigned)((fakeNow - t0) / 1000));

    // Nova'nın kendi sözünün yankısı veda ya da "bekle" sayılmaz; aynı sözü kullanıcı söylerse sayılır
    linkSetBargeIn(true);
    for (const char *y : {" kendine iyi bak", " bekle"}) {
      ac();
      sozN("Ona kendine iyi bak de, biraz bekle, sonra ne yapalım?");
      novaSpeaks(3000, y, 2500);
      run(2500);
      CHECK(logHas("yankı"), "yanki taninmadi: %s", y);
      CHECK(linkState() != LINK_IDLE && !logHas("veda algılandı") && !logHas("bekleme istendi"), "yanki komut sayildi: %s", y);
    }
    ac();
    soz(" bekle");
    run(200);
    CHECK(logHas("bekleme istendi"), "gercek 'bekle' sayilmadi");
    linkSetBargeIn(false);

    // Yalnız boşluk olan parça kelimeleri ayırır; tek başına konuşma sayılmaz
    ac();
    soz(" ");
    run(100);
    soz("bana hava");
    soz(" ");
    soz("durumunu anlat");
    run(4000);
    CHECK(lines.find("S:bana hava durumunu anlat|") != std::string::npos, "kelimeler: %s", lines.c_str());

    // Reddedilen ses adı, model değişince yeniden denenir
    temiz();
    linkSetVoice("yaz");
    srv.rejectIf = "\"yaz\"";
    srv.rejectWith = "{\"type\":\"error\",\"error\":{\"code\":\"invalid_value\",\"message\":\"Invalid voice\",\"param\":\"session.audio.output.voice\"}}";
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 15000) && srv.lastSetup.find("\"yaz\"") == std::string::npos, "ses reddi");
    temiz();
    linkSetModel(GPTLIVE_MODEL);
    linkWake();
    CHECK(runUntil(LINK_LISTEN, 15000) && srv.lastSetup.find("\"yaz\"") != std::string::npos, "model degisince ses geri gelmedi");
    linkSetVoice("");

    // Ön kayıt giderken bağlantı koptu: söz yeni bağlantıya baştan gider
    temiz();
    srv.beklet = true;
    wakeTrigger = true;
    CHECK(runUntil(LINK_CONNECTING, 3000), "baglanmadi");
    run(400);
    fakeMicAmp = 6000;
    run(2400);
    fakeMicAmp = 300;
    run(600);
    srv.beklet = false;
    srv.startYolla();
    CHECK(runUntil(LINK_LISTEN, 1000) && logCount("ön kayıt: bağlanırken konuştun") == 1, "on kayit baslamadi");
    size_t p = Serial.all.find("ön kayıt: bağlanırken konuştun, ");
    int ilkMs = atoi(Serial.all.c_str() + p + strlen("ön kayıt: bağlanırken konuştun, "));
    run(200);
    srv.conn = false;
    run(20);
    CHECK(runUntil(LINK_LISTEN, 10000), "yenilenmedi");
    p = Serial.all.rfind("ön kayıt: bağlanırken konuştun, ");
    int sonMs = atoi(Serial.all.c_str() + p + strlen("ön kayıt: bağlanırken konuştun, "));
    CHECK(logCount("ön kayıt: bağlanırken konuştun") == 2 && sonMs >= ilkMs, "yenilemede on kayit %d -> %d ms", ilkMs, sonMs);

    // Hoparlörde ses varken kopan cevabın altyazısı, yeni cevabınkini bekletmez
    ac();
    sozN("Eski cevap başlıyor.");
    novaSpeaks(3000);
    fakeBufferedMs = 2500;
    sozN(" Eski cevabın duyulmamış sonu.");
    run(100);
    srv.conn = false;
    run(20);
    fakeBufferedMs = 0;
    CHECK(runUntil(LINK_LISTEN, 10000), "yenilenmedi");
    ekranNova.clear();
    novaSpeaks(200);
    sozN("Yeni cevap.");
    novaSpeaks(600);
    CHECK(linkState() == LINK_SPEAK && ekranNova.find("Yeni cevap.") != std::string::npos && ekranNova.find("Eski") == std::string::npos,
          "altyazi: '%s'", ekranNova.c_str());
    temiz();

    // Başlamadan durdurulan test: çağıran ayarlarını geri alır
    ees475::Kosucu k;
    ees475::Ortam o = {};
    static int bitti = 0;
    o.ms = hookNow;
    o.bitti = [] { bitti++; };
    o.bellek = hookAlloc;
    o.bilgi = eesBilgiYaz;
    k.kur(o);
    k.baslat(ees475::Ayar());
    k.durdur();
    k.adim();
    CHECK(bitti == 1 && !k.aktif(), "baslamadan durdurma bildirilmedi (%d)", bitti);
    k.durdur();
    k.adim();
    CHECK(bitti == 1, "bostayken durdurma bitti dedi");
  }

  printf("\nSONUC: %s (%d hata)\n", fails ? "BASARISIZ" : "GECTI", fails);
  return fails ? 1 : 0;
}
