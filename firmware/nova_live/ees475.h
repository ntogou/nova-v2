// EES475 test kipi (2.9.34): kartın tarafı. Cümle deposu (flaşın ffat bölümü), ölçüm kaydı ve koşucu.
// Koşucunun kendisi ees475_kosucu.h'de (donanımsız, masaüstünde sınanır). Panel ve komutlar nova_live.ino'da.
//
// ffat bölümünün yerleşimi (dosya sistemi yok, hafiza.cpp gibi doğrudan):
//   0x000000 - 0x00FFFF  hafıza notları ve zamanlayıcılar (hafiza.cpp, 2 x 32 KB): DOKUNULMAZ
//   0x010000 - 0x010FFF  cümle dizini (20 giriş)
//   0x011000 - 0x3A8FFF  20 cümle yuvası, her biri 184 KB (16 kHz 16 bit mono; en uzun cümle 92.640 örnek = 181 KB)
//   0x3A9000 - bölüm sonu  ölçüm kaydı (220 KB; satır satır eklenir, panelden indirilip silinir)
// WAV'ın başlığı (44 bayt) yüklenirken ayrıştırılıp atlanır; yalnızca ses verisi yazılır.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ees475_kosucu.h"

namespace ees475 {

extern Kosucu kosucu;

bool depoBasla();                      // açılışta bir kez: dizini okur, kaydın sonunu bulur
size_t depoDurum(char *out, size_t cap);   // açılış satırı: yüklü cümleler, kayıt boyu

// Cümleler
uint32_t cumleOrnek(int i);            // 0: yüklü değil
const char *cumleKonusan(int i);
bool cumleOku(int i, uint32_t ilk, int16_t *out, size_t n);
int yukluSayi();
uint32_t yukluMaske();                 // bit i: s(i+1) yüklü

// Panelden yükleme (tek WAV: 16 kHz, 16 bit, mono; adı "sNN_konusan_16k.wav")
bool yukleBasla(const char *ad, char *hata, size_t cap);
bool yukleYaz(const uint8_t *b, size_t n, char *hata, size_t cap);
bool yukleBitir(char *msg, size_t cap);
void yukleIptal();
bool cumleSil(int i);                  // -1: hepsi

// Ölçüm kaydı (log2csv.py'nin okuduğu satırlar; '#' ile başlayanlar açıklama)
bool kayitEkle(const char *satir);
size_t kayitBoy();
size_t kayitOku(size_t ofs, char *out, size_t n);
int kayitSatir();                      // JSON satırı sayısı
size_t kayitKap();
bool kayitSil();

}  // namespace ees475
