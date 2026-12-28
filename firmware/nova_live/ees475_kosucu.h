// EES475 test kipi (2.9.34): ölçüm koşucusu. Donanıma bağlı değil, masaüstünde link.cpp ile sınanır.
//
// Ders projesi (EES475 Multimedia Information Systems): dört ses yolu aynı cümlelerle, aynı kartta,
// farklı ağ koşullarında karşılaştırılır. Koşucu bir yolu (ya da dördünü sırayla) şöyle çalıştırır:
//   1. Nova uykudayken yol hazırlanır (taşıma + ses biçimi + Opus ayarı), oturum açılır (test talimatıyla).
//   2. Dinleme anında sıradaki cümle mikrofonun yerine modele gider (flaştaki 16 kHz kayıt, 80 ms'lik parçalar
//      gerçek zamanda; mikrofon, yankı silme ve kapı devre dışı). Cümle bitince sessizlik akmaya devam eder.
//   3. Cevap bitince (ya da zaman aşımında) bir satır JSON yazılır, kısa aradan sonra sıradaki cümle.
//   4. Cümleler bitince oturum kapatılır; "hepsi"de sıradaki yola geçilir.
//
// Kayıt satırı (scripts/log2csv.py biçimi):
//   {"yol":"ws_pcm_24k","kosul":"ref","cumle":"s01","konusan":"kisi","kbps":384,"ilk_ses_ms":420,"takilma":0,
//    "giden_kbs":63.1,"gelen_kbs":62.8,"kodlama_ms":0.05,"ram_kb":168,"transkript":"..."}
//   (ilk_ses_ms, ilk_paket_ms, kodlama_ms bilinmiyorsa null.)
//   ilk_ses_ms   sözün bittiği andan (2.9.36-ees3: cümlenin başladığı an + dosya süresi - sondaki 500 ms sessizlik)
//                Nova'nın cevabının hoparlörde başladığı ana. Saatle hesaplanır: ağ gönderimi takılınca başlangıç
//                kaymaz, bekleme gecikmeye girer. (ees2'ye kadar son örneğin GÖNDERİLDİĞİ andan ölçülüyordu.)
//   ilk_paket_ms aynı başlangıçtan cevabın ilk sesli parçasının karta ulaştığı ana (ön tampon hariç).
//   takilma      cevap sürerken hoparlörün boş kaldığı an sayısı ("[nova] cevap bitti ... N duraklama").
//   giden_kbs / gelen_kbs  cümlenin başından cevabın sonuna uygulama katmanındaki ortalama (KB = 1024 B / sn).
//   kodlama_ms   20 ms'lik ses başına ortalama giden kodlama süresi (WebSocket: base64 + çevirme / G.711 süzgeci;
//                WebRTC: Opus).
//   ram_kb       bu cümle boyunca en az boş iç RAM (KB).
//   transkript   modelin bu cümle için session.input_transcript.delta parçalarının birleşimi.
//   kayip_ses_ms mikrofon kuyruğu dolduğu için atılan ses kadar atlanan cümle parçası (gerçek kullanımdaki gibi)
//   hata         (varsa) "cevap_yok", "baglanti_koptu", "erken_cevap" (model cümle bitmeden konuştu).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <stdarg.h>

namespace ees475 {

enum { Y_PCM24 = 0, Y_PCM16, Y_G711, Y_OPUS, YOL_N, Y_HEPSI = -1 };
inline const char *yolKodu(int y) {
  static const char *K[] = {"ws_pcm_24k", "ws_pcm_16k", "ws_g711_8k", "webrtc_opus_16k"};
  return y >= 0 && y < YOL_N ? K[y] : "hepsi";
}
inline int yolBul(const char *s) {
  if (!s) return -2;
  for (int i = 0; i < YOL_N; i++) if (!strcmp(s, yolKodu(i))) return i;
  if (!strcmp(s, "pcm24")) return Y_PCM24;
  if (!strcmp(s, "pcm16")) return Y_PCM16;
  if (!strcmp(s, "g711")) return Y_G711;
  if (!strcmp(s, "opus") || !strcmp(s, "webrtc")) return Y_OPUS;
  if (!strcmp(s, "hepsi")) return Y_HEPSI;
  return -2;
}

static const int CUMLE_MAX = 20;
static const int ORNEK = 1280;                 // mikrofon parçası (80 ms, 16 kHz)
static const uint32_t SON_SESSIZ_MS = 500;     // kayıtların sonundaki sessizlik (paketin README'si)

// Ölçüm sayaçları (taşımanın; uygulama katmanı)
struct Sayac {
  uint32_t giden = 0, gelen = 0;
  uint64_t kodUs = 0;
  uint32_t kodMs = 0;
};

// Kartla bağlantı (nova_live.ino doldurur; masaüstü testi sahtesini verir)
struct Ortam {
  uint32_t (*ms)() = nullptr;
  uint32_t (*cumleOrnek)(int i) = nullptr;                 // i. cümlenin örnek sayısı (0: yüklenmemiş)
  const char *(*cumleKonusan)(int i) = nullptr;            // dosya adındaki konuşan
  bool (*cumleOku)(int i, uint32_t ilk, int16_t *out, size_t n) = nullptr;
  bool (*yolHazirla)(int yol) = nullptr;                   // yalnızca uykudayken; false: bu yol yok (WebRTC hazır değil)
  void (*uyandir)() = nullptr;
  void (*uyut)() = nullptr;
  bool (*bosta)() = nullptr;                               // link uykuda
  Sayac (*sayac)() = nullptr;
  uint32_t (*ramKb)() = nullptr;
  uint32_t (*mikDusen)() = nullptr;                        // kuyruk dolunca atılan mikrofon parçaları (toplam)
  int (*opusBit)() = nullptr;                              // b/sn
  int (*opusKar)() = nullptr;
  void (*satir)(const char *json) = nullptr;               // kayıt satırı
  void (*bilgi)(const char *metin) = nullptr;              // kayda bilgi satırı
  void (*bitti)() = nullptr;                               // test bitti ya da durduruldu (ayarlar geri alınsın)
  void *(*bellek)(size_t n) = nullptr;                     // tamponlar (kartta PSRAM: iç RAM'e dokunmasın)
};

struct Ayar {
  int yol = Y_PCM24;                   // Y_HEPSI: dördü sırayla
  int cumleN = 10;                     // s01..sNN
  int ilkCumle = 0;                    // 0 = s01
  char kosul[24] = "ref";
};

class Kosucu {
 public:
  enum Kip : uint8_t { K_KAPALI, K_YOL, K_YOL_BEKLE, K_BAGLANIYOR, K_ARA, K_CALIYOR, K_CEVAP, K_SONRA, K_KAPAT };
  // Süreler (ms)
  static const uint32_t ILK_ARA_MS = 1500;       // oturum hazır olunca ilk cümleden önce (hazır sesi + sessizlik)
  static const uint32_t ARA_MS = 700;            // cevap bitip sakinleşince sıradaki cümleye kadar
  static const uint32_t SAKIN_MS = 600;          // link "cevap bitti" dedikten (1,4 sn sessizlik) sonra ek bekleme
  static const uint32_t CEVAP_YOK_MS = 15000;    // cümle bittikten sonra hiç ses gelmezse
  static const uint32_t CEVAP_EN_COK_MS = 30000; // cevap başlayıp bitmezse
  static const uint32_t BAGLAN_MS = 30000;
  static const uint32_t UYKU_MS = 8000;

  bool kur(const Ortam &o) {
    O = o;
    if (!buf) buf = (char *)O.bellek(TR_CAP + JSON_CAP + TRJ_CAP + HATA_CAP);
    if (!buf) return false;
    transkript = buf;
    json = buf + TR_CAP;
    trJson = json + JSON_CAP;
    hataMetni = trJson + TRJ_CAP;
    transkript[0] = hataMetni[0] = 0;
    return true;
  }

  // Başka görevden güvenli: istek bir sonraki adim()'da işlenir
  void baslat(const Ayar &a) { istAyar = a; istBaslat = true; }
  void durdur() { istDurdur = true; }

  bool aktif() const { return kip != K_KAPALI; }
  Kip durum() const { return kip; }
  int yol() const { return yolSu; }
  int cumle() const { return cumleI; }            // şu anki cümle (0 tabanlı, ilkCumle dahil)
  int bitenCumle() const { return biten; }        // bu çalıştırmada kaydı yazılan cümle
  int toplamCumle() const { return toplam; }
  const Ayar &ayar() const { return A; }
  const char *kipAdi() const {
    static const char *K[] = {"kapalı", "yol hazırlanıyor", "yol hazırlanıyor", "bağlanıyor", "sıradaki cümle", "cümle gidiyor",
                              "cevap bekleniyor", "cevap bitti", "kapanıyor"};
    return K[kip];
  }
  const char *sonHata() const { return hataMetni ? hataMetni : ""; }

  // ---- ağ görevi: periyodik
  void adim() {
    uint32_t n = O.ms();
    if (istDurdur) {
      const bool bekleyen = istBaslat;
      istDurdur = false;
      istBaslat = false;
      if (kip == K_KAPALI && bekleyen && O.bitti) O.bitti();   // başlamadan durduruldu: çağıran ayarlarını geri alsın (2.9.40)
      if (kip != K_KAPALI) {
        if (kip == K_CALIYOR || kip == K_CEVAP || kip == K_SONRA) bilgiYaz("durduruldu (%s, s%02d yarım kaldı, kaydı yazılmadı)", yolKodu(yolSu), cumleI + 1);
        else bilgiYaz("durduruldu");
        bitir();
      }
      return;
    }
    if (istBaslat) {
      istBaslat = false;
      if (kip != K_KAPALI) { bilgiYaz("zaten çalışıyor; önce durdur"); }
      else if (!buf) { if (O.bilgi) O.bilgi("başlatılmadı: bellek yok"); if (O.bitti) O.bitti(); }
      else basla(n);
    }
    if (ramMin && O.ramKb) { uint32_t r = O.ramKb(); if (r < ramMin) ramMin = r; }
    switch (kip) {
      case K_KAPALI: return;
      case K_YOL:
        if (!O.bosta()) {
          if (!uykuIstendi) { uykuIstendi = true; O.uyut(); kipAt = n; }
          else if (gecti(n, kipAt) > UYKU_MS) { kipAt = n; O.uyut(); }
          return;
        }
        if (!O.yolHazirla(yolSu)) {
          bilgiYaz("%s hazırlanamadı (WebRTC bu açılışta hazır değil); atlanıyor", yolKodu(yolSu));
          sonrakiYol(n);
          return;
        }
        kipGec(K_YOL_BEKLE, n);
        return;
      case K_YOL_BEKLE:                     // taşıma seçimi bir sonraki uykuda uygulanır: birkaç döngü bekle
        if (gecti(n, kipAt) < 300) return;
        O.uyandir();
        kipGec(K_BAGLANIYOR, n);
        return;
      case K_BAGLANIYOR:
        if (gecti(n, kipAt) > BAGLAN_MS) {
          bilgiYaz("%s: oturum %u sn'de açılmadı; yol atlanıyor", yolKodu(yolSu), (unsigned)(BAGLAN_MS / 1000));
          O.uyut();
          sonrakiYol(n);
        } else if (O.bosta() && gecti(n, kipAt) > 3000) {
          bilgiYaz("%s: oturum açılamadı (kayda bak); yol atlanıyor", yolKodu(yolSu));
          sonrakiYol(n);
        }
        return;
      case K_ARA:
        if (O.bosta()) { bilgiYaz("%s: oturum kapandı; yol atlanıyor", yolKodu(yolSu)); sonrakiYol(n); }
        return;                             // cümle testSes'te başlar (dinlerken)
      case K_CALIYOR:
        if (O.bosta()) cumleHata(n, "baglanti_koptu");
        return;
      case K_CEVAP:
        if (O.bosta()) { cumleHata(n, "baglanti_koptu"); return; }
        if (!tIlkPaket && gecti(n, kipAt) > CEVAP_YOK_MS) { cumleBitir(n, "cevap_yok"); return; }
        if (tIlkPaket && gecti(n, kipAt) > CEVAP_EN_COK_MS) { cumleBitir(n, "cevap_bitmedi"); return; }
        return;
      case K_SONRA:
        if (O.bosta()) { cumleBitir(n, nullptr); return; }
        if (gecti(n, tBitti) >= SAKIN_MS) cumleBitir(n, nullptr);
        return;
      case K_KAPAT:
        if (O.bosta() || gecti(n, kipAt) > UYKU_MS) {
          if (yolSira + 1 < yolSayisi()) { yolSira++; yolSu = yolSec(); cumleI = A.ilkCumle; uykuIstendi = false; kipGec(K_YOL, n); }
          else { bilgiYaz("bitti: %d cümle kaydı yazıldı", biten); bitir(); }
        }
        return;
    }
  }

  // ---- ağ görevi: link'ten (LinkHooks::testSes)
  int ses(int16_t *frame, size_t n, bool baslayabilir) {
    if (kip == K_KAPALI) return 0;                 // TS_YOK
    uint32_t t = O.ms();
    // Cümle yalnızca mikrofon parçaları gerçek hızda (80 ms) gelirken başlar (ees4). Gönderim takılınca kuyrukta
    // biriken parçalar art arda okunur; o sırada başlayan cümle saatten önde gider ve gecikme kısa/eksi çıkardı.
    uint32_t ara = t - sesSon;
    sesSon = t;
    duzenli = ara >= 50 && ara <= 130 ? (duzenli < 100 ? duzenli + 1 : 100) : 0;
    if (kip == K_ARA && baslayabilir && duzenli >= 3 && !gecti0(t, araSonu)) {
      if (cumleI >= A.ilkCumle + A.cumleN || cumleI >= CUMLE_MAX) { yolBitti(t); return 2; }
      uint32_t boy = O.cumleOrnek(cumleI);
      if (!boy) {
        bilgiYaz("s%02d yüklenmemiş (panel: EES475 TEST > cümleleri yükle); atlanıyor", cumleI + 1);
        cumleI++;
        return 2;
      }
      cumleBasla(t, boy);
    }
    if (kip != K_CALIYOR) return 2;                // TS_SESSIZ
    if (O.mikDusen) {                              // gönderim beklerken atılan ses: cümlenin o kısmı da gitmez
      uint32_t d = O.mikDusen(), f = d - dusenSon;
      dusenSon = d;
      if (f) {
        uint32_t atla = f * ORNEK;
        if (atla > boyOrnek - ofs) atla = boyOrnek - ofs;
        ofs += atla;
        kayip += atla / 16;
      }
    }
    size_t k = n;
    if (ofs + k > boyOrnek) k = boyOrnek - ofs;
    if (!O.cumleOku(cumleI, ofs, frame, k)) {
      bilgiYaz("s%02d flaştan okunamadı", cumleI + 1);
      k = 0;
    }
    if (k < n) memset(frame + k, 0, (n - k) * 2);
    ofs += (uint32_t)k;
    if (ofs >= boyOrnek || k == 0) {
      kipGec(K_CEVAP, O.ms());
    }
    return 1;                                      // TS_SES
  }

  // ---- ağ görevi: link'ten (LinkHooks::testOlay)
  void olay(int o, uint32_t deger, const char *yazi) {
    if (kip == K_KAPALI) return;
    uint32_t n = O.ms();
    switch (o) {
      case 1:                                      // TO_HAZIR
        if (kip == K_BAGLANIYOR) {
          if (!yolBasladi) { yolBasladi = true; yolBilgi(); }
          araSonu = n + ILK_ARA_MS;
          kipGec(K_ARA, n);
        }
        break;
      case 2:                                      // TO_KAPANDI
        if (kip == K_CALIYOR || kip == K_CEVAP) cumleHata(n, "baglanti_koptu");
        else if (kip == K_SONRA) cumleBitir(n, nullptr);
        if (kip == K_ARA) kipGec(K_BAGLANIYOR, n);  // link yeniden bağlanıyor (ya da uyudu: adim() anlar)
        break;
      case 3:                                      // TO_ILK_SES
        if (kip == K_CALIYOR) {
          if (!tIlkPaket) tIlkPaket = n;
          // Söz bittiyse geçerli cevaptır: dosyanın sonundaki sessizlik gönderilmeden kalır
          if (!gecti0(n, tSozSonu)) kipGec(K_CEVAP, n);
          else erken = true;
        }
        else if (kip == K_CEVAP) { if (!tIlkPaket) tIlkPaket = n; }
        else if (kip == K_SONRA) kipGec(K_CEVAP, n);   // cevap sürüyormuş (cümle arası duraklama)
        break;
      case 4:                                      // TO_HOPARLOR
        if ((kip == K_CEVAP || kip == K_CALIYOR || kip == K_SONRA) && !tHoparlor) tHoparlor = n;
        break;
      case 5:                                      // TO_CEVAP_BITTI
        if (kip == K_CEVAP || kip == K_CALIYOR) {
          takilma += deger;
          if (kip == K_CEVAP && tIlkPaket) { tBitti = n; kipGec(K_SONRA, n); }
          else if (kip == K_CALIYOR) {             // erken cevap bitti; cümlenin kalanı şimdi gider, ikinci cevap beklenir
            tIlkPaket = tHoparlor = 0;
            if (O.mikDusen) dusenSon = O.mikDusen();
          }
        }
        break;
      case 6:                                      // TO_YAZI
        if ((kip == K_CALIYOR || kip == K_CEVAP || kip == K_SONRA) && yazi) yaziEkle(yazi);
        break;
    }
  }

 private:
  Ortam O;
  Ayar A, istAyar;
  volatile bool istBaslat = false, istDurdur = false;
  Kip kip = K_KAPALI;
  uint32_t kipAt = 0;
  int yolSira = 0, yolSu = Y_PCM24, cumleI = 0, biten = 0, toplam = 0;
  bool uykuIstendi = false, yolBasladi = false;
  uint32_t araSonu = 0;
  // cümle
  uint32_t boyOrnek = 0, ofs = 0, tBas = 0, tSozSonu = 0, dusenSon = 0, kayip = 0, sesSon = 0, duzenli = 0, tIlkPaket = 0, tHoparlor = 0, tBitti = 0, takilma = 0, ramMin = 0;
  bool erken = false;
  Sayac s0;
  static const size_t TR_CAP = 480, JSON_CAP = 1536, TRJ_CAP = 1024, HATA_CAP = 200;
  char *buf = nullptr, *transkript = nullptr, *json = nullptr, *trJson = nullptr, *hataMetni = nullptr;
  size_t trN = 0;

  static uint32_t gecti(uint32_t n, uint32_t t) { return n - t; }
  static bool gecti0(uint32_t n, uint32_t t) { return (int32_t)(t - n) > 0; }   // t henüz gelmedi
  void kipGec(Kip k, uint32_t n) { kip = k; kipAt = n; }

  int yolSayisi() const { return A.yol == Y_HEPSI ? YOL_N : 1; }
  int yolSec() const { return A.yol == Y_HEPSI ? yolSira : A.yol; }

  void bilgiYaz(const char *fmt, ...) __attribute__((format(printf, 2, 3))) {
    char b[200];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    if (hataMetni) snprintf(hataMetni, HATA_CAP, "%s", b);
    if (O.bilgi) O.bilgi(b);
  }

  void basla(uint32_t n) {
    A = istAyar;
    if (A.cumleN < 1) A.cumleN = 1;
    if (A.ilkCumle < 0) A.ilkCumle = 0;
    if (A.ilkCumle + A.cumleN > CUMLE_MAX) A.cumleN = CUMLE_MAX - A.ilkCumle;
    if (!A.kosul[0]) snprintf(A.kosul, sizeof(A.kosul), "ref");
    int var = 0;
    for (int i = A.ilkCumle; i < A.ilkCumle + A.cumleN; i++) if (O.cumleOrnek(i)) var++;
    hataMetni[0] = 0;
    if (!var) { bilgiYaz("başlatılmadı: cümleler yüklenmemiş (panel: EES475 TEST > cümleleri yükle)"); if (O.bitti) O.bitti(); return; }
    yolSira = 0;
    yolSu = yolSec();
    cumleI = A.ilkCumle;
    biten = 0;
    toplam = A.cumleN * yolSayisi();
    uykuIstendi = false;
    bilgiYaz("başladı: yol %s, koşul %s, s%02d..s%02d (%d cümle yüklü)", yolKodu(A.yol), A.kosul, A.ilkCumle + 1,
             A.ilkCumle + A.cumleN, var);
    kipGec(K_YOL, n);
  }

  void yolBilgi() {
    if (yolSu == Y_OPUS && O.opusBit) bilgiYaz("%s: oturum hazır (Opus %d kb/sn, karmaşıklık %d)", yolKodu(yolSu), O.opusBit() / 1000, O.opusKar());
    else bilgiYaz("%s: oturum hazır", yolKodu(yolSu));
  }

  void sonrakiYol(uint32_t n) {
    yolBasladi = false;
    if (yolSira + 1 < yolSayisi()) { yolSira++; yolSu = yolSec(); cumleI = A.ilkCumle; uykuIstendi = false; kipGec(K_YOL, n); }
    else { bilgiYaz("bitti: %d cümle kaydı yazıldı", biten); bitir(); }
  }

  void yolBitti(uint32_t n) {
    yolBasladi = false;
    O.uyut();
    kipGec(K_KAPAT, n);
  }

  void bitir() {
    if (!O.bosta()) O.uyut();
    kip = K_KAPALI;
    yolBasladi = false;
    if (O.bitti) O.bitti();
  }

  void cumleBasla(uint32_t n, uint32_t boy) {
    boyOrnek = boy;
    ofs = 0;
    tBas = n;
    uint32_t parca = (boy + ORNEK - 1) / ORNEK;    // son parça tBas + (parca-1)*80 ms'de verilir
    uint32_t dosya = parca ? (parca - 1) * (ORNEK / 16) : 0;
    tSozSonu = n + (dosya > SON_SESSIZ_MS ? dosya - SON_SESSIZ_MS : 0);
    dusenSon = O.mikDusen ? O.mikDusen() : 0;
    kayip = 0;
    tIlkPaket = tHoparlor = tBitti = takilma = 0;
    erken = false;
    transkript[0] = 0;
    trN = 0;
    s0 = O.sayac();
    ramMin = O.ramKb ? O.ramKb() : 0;
    if (!ramMin) ramMin = 1;
    kipGec(K_CALIYOR, n);
  }

  void yaziEkle(const char *y) {
    size_t l = strlen(y);
    if (trN + l + 1 >= TR_CAP) l = TR_CAP - 1 - trN;
    // UTF-8 harfini ortadan bölme
    while (l && ((uint8_t)y[l] & 0xC0) == 0x80) l--;
    memcpy(transkript + trN, y, l);
    trN += l;
    transkript[trN] = 0;
  }

  void cumleHata(uint32_t n, const char *hata) { cumleBitir(n, hata); }

  static size_t jsonYazi(char *out, size_t cap, const char *s) {
    size_t o = 0;
    for (const char *p = s; *p && o + 7 < cap; p++) {
      uint8_t c = (uint8_t)*p;
      if (c == '"' || c == '\\') { out[o++] = '\\'; out[o++] = (char)c; }
      else if (c == '\n') { out[o++] = '\\'; out[o++] = 'n'; }
      else if (c < 0x20) o += (size_t)snprintf(out + o, cap - o, "\\u%04x", c);
      else out[o++] = (char)c;
    }
    out[o] = 0;
    return o;
  }

  void cumleBitir(uint32_t n, const char *hata) {
    Sayac s1 = O.sayac();
    uint32_t sure = gecti(n, tBas);
    float sn = sure ? sure / 1000.0f : 1.0f;
    uint32_t dg = s1.giden >= s0.giden ? s1.giden - s0.giden : s1.giden;
    uint32_t dl = s1.gelen >= s0.gelen ? s1.gelen - s0.gelen : s1.gelen;
    uint64_t du = s1.kodUs >= s0.kodUs ? s1.kodUs - s0.kodUs : s1.kodUs;
    uint32_t dm = s1.kodMs >= s0.kodMs ? s1.kodMs - s0.kodMs : s1.kodMs;
    float kod = dm ? (float)du / dm * 20.0f / 1000.0f : -1.0f;      // 20 ms'lik ses başına ms
    if (erken && (!hata || strcmp(hata, "baglanti_koptu"))) hata = "erken_cevap";
    long ilk = -1, ilkPaket = -1;
    if (!erken) {
      if (tIlkPaket) ilkPaket = (long)(int32_t)(tIlkPaket - tSozSonu);
      if (tHoparlor) ilk = (long)(int32_t)(tHoparlor - tSozSonu);
      else if (tIlkPaket) ilk = ilkPaket;
    }
    int kbps = yolSu == Y_PCM24 ? 384 : yolSu == Y_PCM16 ? 256 : yolSu == Y_G711 ? 64 : (O.opusBit ? O.opusBit() / 1000 : 0);
    char *tr = trJson;
    jsonYazi(tr, TRJ_CAP, transkript);
    // Bilinmeyen değerler null (log2csv.py boş yazar; ortalamaya -1 karışmasın)
    char ilkS[16], paketS[16], kodS[16];
    if (ilk >= 0) snprintf(ilkS, sizeof(ilkS), "%ld", ilk); else snprintf(ilkS, sizeof(ilkS), "null");
    if (ilkPaket >= 0) snprintf(paketS, sizeof(paketS), "%ld", ilkPaket); else snprintf(paketS, sizeof(paketS), "null");
    if (kod >= 0) snprintf(kodS, sizeof(kodS), "%.3f", kod); else snprintf(kodS, sizeof(kodS), "null");
    char kar[24] = "";
    if (yolSu == Y_OPUS && O.opusKar) snprintf(kar, sizeof(kar), ",\"karmasiklik\":%d", O.opusKar());
    char ha[48] = "";
    if (hata) snprintf(ha, sizeof(ha), ",\"hata\":\"%s\"", hata);
    char kosul[64];
    jsonYazi(kosul, sizeof(kosul), A.kosul);
    char *b = json;
    snprintf(b, JSON_CAP,
             "{\"yol\":\"%s\",\"kosul\":\"%s\",\"cumle\":\"s%02d\",\"konusan\":\"%s\",\"kbps\":%d%s,\"ilk_ses_ms\":%s,"
             "\"ilk_paket_ms\":%s,\"takilma\":%u,\"giden_kbs\":%.2f,\"gelen_kbs\":%.2f,\"kodlama_ms\":%s,\"ram_kb\":%u,"
             "\"sure_ms\":%u,\"kayip_ses_ms\":%u%s,\"transkript\":\"%s\"}",
             yolKodu(yolSu), kosul, cumleI + 1, O.cumleKonusan ? O.cumleKonusan(cumleI) : "kisi", kbps, kar, ilkS, paketS,
             (unsigned)takilma, dg / 1024.0f / sn, dl / 1024.0f / sn, kodS, (unsigned)(ramMin > 1 ? ramMin : 0), (unsigned)sure, (unsigned)kayip, ha, tr);
    if (O.satir) O.satir(b);
    biten++;
    cumleI++;
    araSonu = n + ARA_MS;
    kipGec(K_ARA, n);
    if (hata && !strcmp(hata, "baglanti_koptu")) kipGec(K_BAGLANIYOR, n);   // link yeniden bağlanıyor
  }
};

}  // namespace ees475
