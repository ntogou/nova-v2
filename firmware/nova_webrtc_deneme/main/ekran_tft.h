// Deneme programının ekranı (0.5): Nova'nın kendi çizimi (nova_live/ekran.cpp, donanımdan bağımsız) +
// ESP-IDF ile küçük bir ST7735 sürücüsü. 0.4'e kadar ekran hiç kullanılmıyordu; Nova'nın son görüntüsü
// ("Updating") kalıyordu.
#pragma once
#include <stdint.h>

bool ekranBasla();                                // SPI + ST7735 + çizim görevi (çekirdek 0, düşük öncelik)
// Yazıya dökülen konuşma: kim 0 = kullanıcı, 1 = Nova. yeniTur: Nova'nın yeni cevabı (altyazı baştan)
void ekranYazi(int kim, const char *metin);
void ekranTemizle();                             // oturum kapanınca altyazılar silinir
void ekranAg(bool wifi, int rssi);               // ana döngü saniyede bir verir
