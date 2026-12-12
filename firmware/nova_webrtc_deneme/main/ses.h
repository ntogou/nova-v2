// Ses: mikrofon (I2S1, 16 kHz) -> Opus kodlayıcı -> WebRTC; WebRTC -> Opus çözücü (24 kHz) -> sınırlayıcı -> amfiler (I2S0).
// Pinler ve mikrofon ayarı nova_live/config.h'deki gibi. Yankı silme YOK: Nova konuşurken modele sessizlik gider
// (nova_live'da araya girme kapalıyken olduğu gibi). Yankı silme Aşama 4'te taşınacak.
#pragma once
#include <stddef.h>
#include <stdint.h>

struct SesSayac {
  uint32_t gidenBayt, gidenPaket, gelenBayt, gelenPaket;
  uint32_t kodlamaUs, kodlamaEnCokUs, kodlamaN;
  uint32_t cozmeUs, cozmeEnCokUs, cozmeN;
  uint32_t bosalma;            // çalma tamponu cümle ortasında boşaldı (ses yetişmedi)
  uint32_t kapaliCerceve, toplamCerceve;   // Nova konuşurken modele sessizlik giden çerçeveler
  uint32_t cozmeHatasi, gonderHatasi, kuyrukTasma;
  // 0.3: modelin sesi gelmiş mi, mikrofon ne seviyede (0.2'de model hiç konuşmadı; ayırt edilemedi)
  uint32_t sesliPaket;         // 20 bayttan büyük gelen paket (sessizlik paketleri 3-8 bayt)
  uint32_t hopSesliCerceve;    // çözülen seste konuşma seviyesini geçen parça
  uint32_t mikTepe;            // modele giden sesin tepesi (yükseltmeden sonra, 16 bit)
  uint32_t mikSesliCerceve;    // konuşma eşiğini geçen mikrofon çerçevesi (20 ms)
  uint32_t atilanSessizMs;     // 0.5: tampon şişince atılan sessiz parça (gecikme birikmesin)
};

// gonder: kodlanmış Opus paketini WebRTC'ye verir (0 = tamam)
bool sesBasla(int sesYuzde, int (*gonder)(const uint8_t *opus, int n, uint32_t ptsMs));
void sesAkis(bool acik);               // oturum açıkken mikrofon gönderilir, gelen ses çalınır
void sesGelen(const uint8_t *opus, int n);   // WebRTC'den gelen Opus paketi (kuyruğa alınır, ayrı görevde çözülür)
void sesSayacAl(SesSayac *s, bool sifirla);
uint32_t sesTamponMs();
// Cevap gecikmesi: kullanıcının sözü bittikten sonra ilk yüksek ses ne kadar sonra geldi (yoksa -1). Okununca sıfırlanır.
int sesCevapGecikmesi();
bool sesKullaniciKonusuyor();
uint32_t sesSonKonusmaMs();            // kullanıcının en son konuştuğu an (esp_timer ms)
void sesBip();                         // 0.3: oturum hazır sesi (iki kısa ton); çalarken modele sessizlik gider
uint32_t sesIlkModelSesiMs();          // 0.3: sesAkis(true)'dan sonra ilk konuşma seviyeli ses (yoksa 0)
// 0.5: ekran için
bool sesNovaKonusuyor();               // hoparlörden şu an (ya da tampondan birazdan) Nova'nın sesi çıkıyor
uint32_t sesMikTepeAl();               // son okumadan beri mikrofonun tepesi (16 bit), okununca sıfırlanır
uint32_t sesHopTepeAl();               // son okumadan beri çözülen sesin tepesi
void sesYigin(uint32_t *mikBos, uint32_t *cozBos);   // görevlerin en az boş yığını (bayt)
