// Nova ekranının çizimi ("Lav" tasarımı, 24 Aralık 2026'da seçildi; gövde lav.h'de).
//
// Donanımdan bağımsızdır: 160x128 RGB565 bir tampona çizer, masaüstünde de çalışır (önizleme ve test).
// ui.cpp her karede veriyi toplar, ekranCiz() ile tampona çizer ve yalnızca değişen satırları ekrana yollar.
// Kenarlar yumuşatılmıştır: halkalar ve yazılar arka planla karıştırılarak çizilir.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace ekran {

const int GEN = 160, YUK = 128;

enum Durum : uint8_t { ACILIS, WIFI, BAGLANIYOR, UYKU, DINLIYOR, DUSUNUYOR, KONUSUYOR, GUNCELLEME, PIL_BITTI };

// Konuşma ekranındaki bir söz (2.9.15). kim: 0 sen, 1 Nova.
struct Mesaj { uint8_t kim; const char *s; };

struct Veri {
  Durum durum = UYKU;
  float t = 0;               // saniye (animasyon saati)
  float mik = 0, ses = 0;    // 0-1: modele giden ses (yankı silme ve kapıdan sonra) ve Nova'nın sesi
  int pil = -1;              // %; -1 = ölçüm yok
  bool wifi = false;
  int rssi = -100;
  int saat = -1, dakika = 0; // -1 = saat bilinmiyor
  int gun = 0, ay = 0, haftaGunu = 0;   // haftaGunu 0 = pazar
  const char *hava = "";     // "10° kapalı"
  const Mesaj *sohbet = nullptr;   // konuşma ekranı (dinliyor/düşünüyor/konuşuyor): eskiden yeniye
  int sohbetN = 0;
  const char *etkinlik = ""; // düşünürken: "web'de arıyor…" gibi
  int etkinlikSn = -1;       // arka modelin süresi (sn); -1 = gösterme
  const char *bildirim = ""; // kısa süre görünen not ("Mikrofon tamam." gibi): uykuda ve konuşma ekranının altında
  bool novaOnde = false;     // son gelen yazı Nova'nın: araya giren kullanıcı sözü ekranı değiştirmez (2.9.37)
  bool baglaniyor = false;   // oturum açılırken konuşma ekranı: söylenen ön kayda giriyor (2.9.37)
  bool bootIpucu = false;    // uyandırma kelimesi kapalı: "BOOT'a bas" yazar
  int ota = 0;               // %
};

// İki kişi rengi (2.9.38, 0xRRGGBB): açık, çekirdek, koyu ve yazı tonları bunlardan türetilir. Çizen görevden çağrılır.
const uint32_t RENK_SEN = 0x470061, RENK_NOVA = 0xFF5900;
void renkler(uint32_t sen, uint32_t nova);

// tampon: GEN*YUK uint16_t, RGB565 (yerel bayt sırası)
void ciz(uint16_t *tampon, const Veri &v);
// Uykuya dönüş geçişi sürüyor mu: ui.cpp o sırada uyku hızına inmez (2.9.38)
bool hareketli();

// Çizimin bölüm süreleri (2.9.29, kayıt için). saat verilmişse (ui.cpp: micros) her ciz() doldurur:
// zemin (tamponu silme), sekil (gövde), yazi (geri kalanı: yazılar, saat). Mikrosaniye.
struct CizimOlcum { uint32_t zemin = 0, sekil = 0, yazi = 0; };
extern uint32_t (*saat)();
extern CizimOlcum olcum;

// ---- yardımcılar (testte de kullanılır)
uint16_t rgb(uint8_t r, uint8_t g, uint8_t b);
// UTF-8 metnin yazı tipindeki genişliği (piksel). font: 0 saat, 1 yazı, 2 etiket, 3 küçük
int yaziGenislik(int font, const char *s, int aralik = 0, int bayt = -1);

// ---- yazı tamponu (ui.cpp kullanır; masaüstünde sınanır)
// UTF-8 yazıyı ekrana uygun hale getirir: satır sonları boşluk olur, art arda boşluklar teke iner,
// yazı tipinde olmayan simgeler (emoji vb.) atılır, Türkçe harfler kalır. bosBasla: önceki harf boşluk sayılsın.
size_t temizle(const char *src, char *out, size_t cap, bool bosBasla);
// buf'a (en çok maxLen bayt) ekler; dolarsa baştan kelime sınırında kırpar. vurgu: eklenen parçanın
// başı (bayt) buraya yazılır. gecici: temizlenmiş yazı için çalışma alanı.
void ekle(char *buf, size_t maxLen, const char *src, int *vurgu, char *gecici, size_t gcap);

}  // namespace ekran
