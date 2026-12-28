// Konuşma modelinin (GPT-Live, gptlive.cpp) link.cpp'ye görünen arayüzü.
// Donanıma bağlı değil.
#pragma once
#include <stdint.h>
#include <stddef.h>

// Önceki oturumdan taşınan konuşma satırı (yalnızca geçmişi yazı olarak alabilen sağlayıcıda)
struct ChatLine {
  bool user;
  const char *text;
};

struct ModelConfig {
  const char *model = "";
  const char *voice = "";         // boşsa sunucunun varsayılanı
  const char *systemText = "";    // kişilik ve bağlam
  // Ayar merdiveni: sunucu kurulumu reddederse bir basamak inilir (0 = hepsi, 2 = en sade)
  int level = 0;

  const char *eagerness = "";     // speech_eagerness: low / medium / high (2.9.35); boşsa gönderilmez
  const char *backendModel = "";  // arama ve ağır düşünme işini yapan arka model (boşsa istenmez)
  const char *backendNote = "";   // arka modele verilen talimat
  bool webSearch = false;         // arka modele web araması aracı verilsin mi
  const char *backendTier = "";   // arka modelin hizmet katmanı ("priority" = hızlı kip); boşsa gönderilmez
  const char *backendEffort = ""; // arka modelin düşünme payı ("low" gibi); boşsa gönderilmez
  const ChatLine *history = nullptr;   // önceki oturumun son satırları, eskiden yeniye
  int historyCount = 0;
  const char *historyNote = "";   // 2.9.36: geçmişin sonuna developer rolüyle eklenen not (geçmiş yoksa gitmez)
  // Arka modele verilen cihaz araçları: Responses "function" araçlarının JSON dizisi (boşsa yok).
  // Arka model bir aracı çağırınca onToolCall gelir; sonuç buildToolResult + buildContinue ile döner.
  const char *toolsJson = "";
};

// Sunucudan gelenler. Hepsi mesajı işleyen görevin içinde çağrılır.
struct ModelSink {
  virtual void onSetupComplete() = 0;
  virtual void onAudio(const uint8_t *pcm, size_t bytes) = 0;   // 24 kHz mono int16, çift sayıda bayt
  virtual void onText(bool fromUser, const char *text) = 0;     // yazıya dökülmüş parça
  // Sunucu oturumu kapattığını bildirdi (GPT-Live). seconds: ücretlendirilen süre, bilinmiyorsa 0
  virtual void onSessionEnd(const char *reason, float seconds) {}
  virtual void onError(const char *message) = 0;                // bağlantı açıkken gelen hata mesajı
  // Arka model bir cihaz aracını çağırdı (GPT-Live). args: aracın JSON argümanları (yazı olarak).
  virtual void onToolCall(const char *callId, const char *name, const char *args) {}
  // kind: "json-hata", "bilinmeyen", "söz sırası", "arka model", "olay" ...
  virtual void onOther(const char *kind, const char *raw, size_t len) = 0;
  virtual ~ModelSink() {}
};

// Bir sağlayıcının yapabildikleri. build* işlevleri yazılan bayt sayısını döner;
// sığmazsa ya da gönderilecek bir şey yoksa 0.
struct Provider {
  const char *name;       // kayıt etiketi
  const char *label;      // cümle içinde
  int maxLevel;           // ayar merdiveninin son basamağı
  size_t (*buildPath)(char *out, size_t cap, const char *key, const char *model);     // WebSocket yolu
  size_t (*buildHeaders)(char *out, size_t cap, const char *key);                     // ek HTTP başlıkları ("Ad: değer\r\n")
  void   (*reset)();                                                                  // yeni bağlantı: iç durumu sıfırla
  size_t (*buildSetup)(char *out, size_t cap, const ModelConfig &c);
  size_t (*buildAudio)(char *out, size_t cap, const int16_t *pcm16k, size_t samples); // 16 kHz mono mikrofon
  size_t (*buildText)(char *out, size_t cap, const char *text, int part);             // yazılı soru; part 0,1,.. (0 dönünce biter)
  size_t (*buildInterrupt)(char *out, size_t cap, int part, uint32_t playedMs);       // cevap yarıda kesilirken
  bool   (*handle)(const char *msg, size_t len, ModelSink &sink);                     // sunucu mesajı; JSON değilse false
  size_t (*buildClose)(char *out, size_t cap);                                        // oturumu kapatma isteği (yoksa nullptr)
  size_t (*buildPending)(char *out, size_t cap);                                      // sunucunun beklediği yanıt (yoksa nullptr; 0 dönünce biter)
  // Cihaz araçları
  size_t (*buildToolResult)(char *out, size_t cap, const char *callId, const char *output);  // aracın sonucu
  size_t (*buildContinue)(char *out, size_t cap);                                     // sonuçlar gitti: arka model devam etsin
  size_t (*buildNote)(char *out, size_t cap, const char *text);                       // cihazdan modele not (ör. zamanlayıcı çaldı)
  // Kötü ağ kipi (2.9.8): ses biçimini küçült (GPT-Live: 24 -> 16 kHz). Sonraki kurulumda geçerli. Yoksa nullptr.
  void   (*setLowRate)(bool on);
  bool   (*lowRate)();
  // 2.9.34: gelen bir mesajın açılacağı en çok PCM (24 kHz), protoMaxAudioBytes'in iki katı cinsinden
  // (24 kHz: 2, 16 kHz: 3, G.711 8 kHz: 12). Yoksa nullptr (lowRate'e bakılır).
  int    (*rxKat2)();
};

// Bu uzunluktaki bir mesajdan en çok kaç bayt ses çıkabileceği (tampon yer kontrolü için)
inline size_t protoMaxAudioBytes(size_t msgLen) { return msgLen / 4 * 3 + 4; }
