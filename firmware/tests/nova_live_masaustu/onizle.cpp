// Masaüstü önizleme: ekranın her durumunu 160x128 ham RGB565 dosyalarına yazar
#include "ekran.h"
#include <cstdio>
#include <cstring>
#include "config.h"
static uint16_t buf[ekran::GEN * ekran::YUK];
static void kaydet(const char *ad, const ekran::Veri &v) {
  ekran::ciz(buf, v);
  FILE *f = fopen(ad, "wb");
  fwrite(buf, 2, ekran::GEN * ekran::YUK, f);
  fclose(f);
}
int main() {
  ekran::Veri v;
  v.pil = 79; v.wifi = true; v.rssi = -52; v.saat = 3; v.dakika = 15; v.gun = 19; v.ay = 10; v.haftaGunu = 1;
  v.hava = UI_TR("10° kapalı", "10° overcast"); v.t = 1.3f;
  // kartta ui.cpp hava yazısını hava.cpp'nin havaKisa()'sından alır: "18° parçalı bulut" gibi
  v.durum = ekran::UYKU; kaydet("1_uyku.raw", v);
  v.bildirim = "Mikrofonlardan ses gelmiyor."; kaydet("1b_uyku_bildirim.raw", v); v.bildirim = "";
  // Konuşma ekranı (2.9.15): sol çubuk modele giden ses, sağda Nova; sözler aşağı doğru akar
  v.durum = ekran::DINLIYOR; v.mik = 0.0f; kaydet("2_dinliyor_bos.raw", v);
  v.baglaniyor = true; v.mik = 0.6f; kaydet("2a_baglanirken.raw", v); v.baglaniyor = false;
  const ekran::Mesaj k1[] = {{0, "Çiçekleri salı günleri suladığımı hafızana yazar mısın"}};
  v.sohbet = k1; v.sohbetN = 1; v.mik = 0.62f; kaydet("2b_dinliyor_soz.raw", v);
  v.bildirim = "Mikrofonlardan ses gelmiyor."; kaydet("2c_dinliyor_bildirim.raw", v); v.bildirim = "";
  v.mik = 0;
  v.durum = ekran::DUSUNUYOR; v.etkinlik = UI_TR("araştırıyor…", "searching…"); v.etkinlikSn = 4; kaydet("3_dusunuyor.raw", v);
  v.etkinlik = UI_TR("not alıyor", "taking a note"); v.etkinlikSn = -1; kaydet("3b_dusunuyor_arac.raw", v);
  v.etkinlik = ""; v.etkinlikSn = -1;
  const ekran::Mesaj k2[] = {{0, "Bugün hava nasıl olacak"}, {1, "Öğlene kadar güneşli. Akşama doğru biraz bulut geliyor."}};
  v.durum = ekran::KONUSUYOR; v.ses = 0.75f; v.sohbet = k2; v.sohbetN = 2; kaydet("4_konusuyor.raw", v);
  const ekran::Mesaj k3[] = {{0, "Bugün hava nasıl olacak"}, {1, "Öğlene kadar güneşli, sonra bulutlu."},
    {0, "Saat kaç oldu"},
    {1, "Saat 3'ü 15 geçiyor. İstersen sabah için bir alarm kurayım, uyanınca da günün hava durumunu ve haberlerini kısaca anlatırım."},
    {0, "Dur bir saniye"}};
  v.sohbet = k3; v.sohbetN = 4; kaydet("4a_uzun_cevap.raw", v);
  v.sohbetN = 5; v.mik = 0.7f; v.novaOnde = true; kaydet("4b_ust_uste.raw", v);
  v.novaOnde = false; v.ses = 0; v.durum = ekran::DINLIYOR; kaydet("4c_kullanici.raw", v);
  v.sohbet = nullptr; v.sohbetN = 0; v.mik = 0; v.ses = 0;
  v.durum = ekran::ACILIS; kaydet("5_acilis.raw", v);
  v.bildirim = "Güvenli kip: art arda çöktü. Yeni yazılım yükle ya da R.  nova.local  192.168.1.23"; kaydet("5c_bakim.raw", v); v.bildirim = "";
  v.durum = ekran::WIFI; kaydet("5b_wifi.raw", v);
  v.durum = ekran::GUNCELLEME; v.ota = 43; kaydet("6_ota.raw", v);
  v.durum = ekran::PIL_BITTI; kaydet("7_pil.raw", v);
  return 0;
}
