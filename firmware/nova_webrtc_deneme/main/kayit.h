// Kayıt: Serial'e yazılır, son 48 KB'ı PSRAM'de tutulur (sayfa buradan okur). ESP_LOG satırları da girer.
#pragma once
#include <stddef.h>
#include <stdint.h>

void kayitBasla();
void kayitYaz(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // sonuna satır sonu eklenir
// 'bas'tan itibaren en çok cap bayt; *sonraki: bir sonraki okumanın başı. Kart yeniden başladıysa baştan.
// Kara kutu: kaydın son ~3 KB'ı NVS'e ("deneme"/"kayit"). Kart Nova'ya dönünce Nova açılışta basar ve siler.
// zorla değilse yalnızca kayıt büyüdüyse yazılır.
void kayitSakla(bool zorla);
// İç RAM ve PSRAM durumu tek satır: "[bellek] <aşama>: ..."
void bellekSatir(const char *asama);
size_t kayitOku(uint32_t bas, char *out, size_t cap, uint32_t *sonraki);
