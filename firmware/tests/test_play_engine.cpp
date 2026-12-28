// Çalma motorunun bilgisayarda testi (donanım gerekmez).
//   g++ -std=c++17 -O1 -Wall -I../nova_v2 test_play_engine.cpp -o t && ./t
#include "play_engine.h"
#include <cstdio>
#include <cstdlib>
#include <vector>

static const int RATE = 24000, BLOCK = 240;
static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("  HATA: %s (satır %d)\n", msg, __LINE__); failures++; } } while (0)

struct Rig {
  std::vector<uint8_t> mem;
  PlayEngine e;
  uint32_t now = 0;
  int starts = 0, ends = 0;
  std::vector<int16_t> out;       // sol kanal
  explicit Rig(size_t capBytes = 48000) : mem(capBytes) {
    e.init(mem.data(), capBytes, BLOCK, (size_t)RATE * 2 * 120 / 1000);
    e.setGainQ15(32768);
  }
  // ms milisaniye boyunca çal
  void run(int ms) {
    int16_t st[BLOCK * 2], mono[BLOCK];
    for (int i = 0; i < ms / 10; i++) {
      e.renderBlock(st, mono, now);
      for (int k = 0; k < BLOCK; k++) out.push_back(st[2 * k]);
      if (e.takeStart()) starts++;
      if (e.takeEnd()) ends++;
      now += 10;
    }
  }
  // value değerinde ms milisaniyelik sabit ses yaz
  void feed(int ms, int16_t value) {
    std::vector<int16_t> s((size_t)RATE * ms / 1000, value);
    size_t w = e.write((const uint8_t *)s.data(), s.size() * 2);
    CHECK(w == s.size() * 2, "tampon taştı");
  }
  long countValue(int16_t value) const { long n = 0; for (auto v : out) if (v == value) n++; return n; }
  int maxStep() const { int m = 0; for (size_t i = 1; i < out.size(); i++) { int d = abs(out[i] - out[i - 1]); if (d > m) m = d; } return m; }
};

int main() {
  printf("1) normal cevap\n");
  {
    Rig r;
    for (int i = 0; i < 10; i++) { r.feed(100, 1000); r.run(100); }   // 1 sn ses, gerçek zamanlı
    r.e.markEnd();
    r.run(500);
    CHECK(r.starts == 1, "tek başlangıç olayı bekleniyordu");
    CHECK(r.ends == 1, "tek bitiş olayı bekleniyordu");
    // açılış yumuşatması 240 örnek sürer, gerisi tam seviyede çıkmalı
    CHECK(r.countValue(1000) >= RATE - 240 - 1, "ses eksik çalındı");
    CHECK(r.e.count() == 0, "tamponda ses kaldı");
    CHECK(r.maxStep() <= 1000 / 96 + 2, "seste sıçrama var (çıt sesi)");
  }

  printf("2) çok kısa cevap (ön tampondan kısa)\n");
  {
    Rig r;
    r.feed(50, 2000);
    r.e.markEnd();
    r.run(300);
    CHECK(r.starts == 1 && r.ends == 1, "kısa ses çalınıp bitmeliydi");
    CHECK(r.e.count() == 0, "tamponda ses kaldı");
  }

  printf("3) ses olmadan bitiş işareti\n");
  {
    Rig r;
    r.e.markEnd();
    r.run(100);
    CHECK(r.ends == 1, "boş cevapta da bitiş olayı gelmeli");
    r.run(2000);
    CHECK(r.ends == 1, "fazladan bitiş olayı");
  }

  printf("4) ağ gecikmesi (tampon boşalıyor, sonra devam)\n");
  {
    Rig r;
    r.feed(300, 1500);
    r.run(600);                      // 300 ms çalar, 300 ms bekler
    CHECK(r.starts == 1 && r.ends == 0, "gecikmede bitiş olayı gelmemeli");
    r.feed(300, 1500);
    r.e.markEnd();
    r.run(600);
    CHECK(r.starts == 1 && r.ends == 1, "devam edip tek bitiş vermeli");
    CHECK(r.countValue(1500) >= (long)RATE * 600 / 1000 - 2 * 240 - 1, "ses eksik çalındı");
    CHECK(r.maxStep() <= 1500 / 96 + 2, "gecikmede çıt sesi");
  }

  printf("5) kesme, hemen ardından yeni cevap\n");
  {
    Rig r;
    r.feed(900, -1000);              // tampon neredeyse dolu
    r.run(200);
    r.e.flush();                     // beyin: sus
    r.feed(400, 3000);               // hemen yeni cevap: kesilen sesin yeri kullanılabilmeli
    r.e.markEnd();
    size_t mark = r.out.size();
    r.run(1000);
    CHECK(r.starts == 2 && r.ends == 2, "kesmede bitiş, yeni cevapta başlangıç+bitiş bekleniyordu");
    long oldAfter = 0;
    for (size_t i = mark + 96; i < r.out.size(); i++) if (r.out[i] == -1000) oldAfter++;
    CHECK(oldAfter == 0, "kesilen cevabın sesi çalmaya devam etti");
    CHECK(r.countValue(3000) >= (long)RATE * 400 / 1000 - 240 - 1, "yeni cevap eksik çalındı");
    CHECK(r.e.count() == 0, "tamponda ses kaldı");
  }

  printf("6) cevap yarım kalıyor (bitiş işareti hiç gelmiyor)\n");
  {
    Rig r;
    r.feed(300, 1000);
    r.run(3000);
    CHECK(r.starts == 1 && r.ends == 1, "1.5 sn sonra kendiliğinden bitmeli");
    r.e.markEnd();                   // geç gelen işaret
    r.run(100);
    CHECK(r.ends == 2, "geç işaret de bir bitiş üretmeli (beyin onu bekliyor olabilir)");
    r.feed(300, 2000);               // sonraki cevap normal çalışmalı
    r.e.markEnd();
    r.run(600);
    CHECK(r.starts == 2 && r.ends == 3, "sonraki cevap bozuldu");
    CHECK(r.countValue(2000) >= (long)RATE * 300 / 1000 - 240 - 1, "sonraki cevap eksik çalındı");
  }

  printf("7) tampon başa sarıyor (uzun süre)\n");
  {
    Rig r(9600);                     // 200 ms'lik küçük tampon
    for (int i = 0; i < 100; i++) { r.feed(50, (int16_t)(100 + i)); r.run(50); }
    r.e.markEnd();
    r.run(500);
    CHECK(r.starts == 1 && r.ends == 1, "uzun akışta olay sayısı yanlış");
    CHECK(r.e.overflowCount() == 0, "taşma olmamalıydı");
    long total = 0;
    for (auto v : r.out) if (v >= 100 && v < 200) total++;
    CHECK(total >= (long)RATE * 5 - 240 - 1, "başa sararken ses kayboldu");
  }

  printf("8) taşma: fazlası atılır, çökme olmaz\n");
  {
    Rig r(9600);
    std::vector<int16_t> s(RATE, 500);       // 1 sn, tampon 200 ms
    size_t w = r.e.write((const uint8_t *)s.data(), s.size() * 2);
    CHECK(w == 9600 - 2, "tampon kapasitesi kadar yazılmalıydı");
    CHECK(r.e.overflowCount() == 1, "taşma sayılmadı");
    r.e.markEnd();
    r.run(500);
    CHECK(r.ends == 1, "taşmadan sonra bitiş gelmedi");
  }

  printf("9) ses seviyesi\n");
  {
    Rig r;
    r.e.setGainQ15(8192);            // 0.25
    r.feed(300, 4000);
    r.e.markEnd();
    r.run(500);
    CHECK(r.countValue(1000) > RATE / 5, "kazanç uygulanmadı");
  }

  printf("10) cevabın ortasında boşalınca az sesle sürer, yeni cevap ön tamponu bekler (2.9.41)\n");
  for (int yeniden : {0, 130}) {
    Rig r;
    r.e.setPrebuf(48 * 230);
    r.e.setYeniden(48 * yeniden);
    r.feed(200, 1000);
    r.run(100);
    CHECK(r.starts == 0, "ön tampon dolmadan başladı");
    r.feed(100, 1000);
    r.run(500);                       // 300 ms çalındı, tampon boşaldı
    CHECK(r.starts == 1 && r.e.underrunCount() == 1, "boşalma sayılmadı");
    r.e.setPrebuf(48 * 380);          // ağ gecikti: ön tampon büyüdü
    r.feed(200, 2000);
    r.run(150);
    CHECK((r.countValue(2000) > 0) == (yeniden > 0), yeniden ? "az sesle sürmedi" : "ayar kapalıyken ön tamponu beklemedi");
    r.e.flush();
    r.run(50);
    r.feed(200, 3000);
    r.run(100);
    CHECK(r.countValue(3000) == 0, "yeni cevap ön tamponu beklemedi");
  }

  if (failures == 0) printf("\nTüm testler geçti.\n");
  else printf("\n%d hata.\n", failures);
  return failures ? 1 : 0;
}
