# Nova WebRTC deneme programı (Aşama 2)

`nova_live`'dan ayrı, küçük bir ESP-IDF programı. GPT-Live'a WebSocket yerine **WebRTC** ile bağlanır. Amaç, karttaki gerçek bedeli ölçmek: bağlanma süresi, cevap gecikmesi, iç RAM, Opus'un işlemci süresi. Plan: `NOVA_V2_WEBRTC_GECIS.md`, Aşama 2, Adım 9-11.

Yalnızca ses ve yazı var. Yankı silme, "Hey Nova", ekran, araçlar ve hafıza yok. **Nova konuşurken seni duymuyor**: bu sırada modele sessizlik gidiyor, araya giremezsin. Yankı silme Aşama 4'te taşınacak.

## Yükleme ve geri dönme

1. Kartta Nova **2.9.7 ya da sonrası** olsun ve bir kez açılsın. Nova, WiFi'yi, anahtarı ve panel şifresini bu programın okuyacağı yere (NVS, "deneme") bırakır.
2. `nova.local` panelinde "Yazılım yükle"ye bas, `nova_webrtc_deneme.bin`'i seç.
3. Kart açılınca program oturumu kendisi açar (WiFi bağlanınca; çoğunlukla 4-5 sn, WiFi geç gelirse daha uzun. 0.3'te WiFi 20 sn'yi geçerse açmıyordu, 0.4'te düzeldi; o durumda BOOT'a kısa basmak da açar). **0.3:** hazır olunca iki kısa "bip" çalar ve Nova kendiliğinden "merhaba" der; ondan sonra konuşabilirsin. **0.5:** ekranda Nova'nın kendi görüntüsü var (dinliyor / konuşuyor, ses halkaları, altyazılar); oturum kapalıyken "BOOT'a bas" yazar.
   - Sayfa yine `http://nova.local` adresinde (kullanıcı "nova", şifre panelinkiyle aynı). Kayıt orada akar; oturumu açma ve kapatma düğmeleri de orada.
   - **BOOT'a kısa bas:** oturumu kapatır ya da yeniden açar.
4. **Nova'ya dönmek için** dört yol var:
   - kartı yeniden başlat (RST ya da fişi çek-tak),
   - sayfada "Nova'ya dön",
   - BOOT'a 3 sn bas,
   - Arduino IDE'den Nova'yı kabloyla yükle.

   Program kendini hiç kalıcı işaretlemiyor; önyükleyici eski yazılıma döner. Nova'nın ayarları, hafızası ve WiFi kaydı yerinde kalır.

Ücret için iki sınır var:
- Bir oturum en çok 5 dk sürer; bekleme kipinde 10 dk.
- Normal kipte 60 sn kimse konuşmazsa oturum kapanır.

## Kayıtta ne var

Kaydın son ~3 KB'ı 10 sn'de bir ve Nova'ya dönerken NVS'e yazılır (0.2). Nova 2.9.7 açılışta bunu kendi kaydına `[deneme] |` satırlarıyla basar, sonra siler. Yani deneme programının kaydını ayrıca indirmen gerekmez; Nova'nın kaydını atman yeter.


- `[rtc]`: Bağlanmanın her adımı, düğmeye basıştan itibaren ms olarak: SDP teklifi, POST, ICE + DTLS, veri kanalı, `session.started`. Burada ilk kez görülen olay türleri de yazılır.
- `[sen]`, `[nova]`: Yazıya dökülen konuşma.
- `[söz sırası]`: Sunucunun saatine göre model ne kadar sonra konuşmaya başladı.
- `[ölçüm] cevap`: Kartın saatine göre sözün bittiği andan Nova'nın sesinin gelmesine kadar geçen süre.
- `[durum]`: 5 sn'de bir şunlar:
  - giden ve gelen veri hızı,
  - Opus kodlama ve çözme süresi (ms / 20 ms),
  - çalma tamponu ve takılma,
  - iç RAM (boş, en düşük, en büyük blok) ve PSRAM.
- `[durum] model sesi` (0.3): modelden gelen sesli paket sayısı ve modele giden mikrofon sesinin tepesi (dBFS). 0.2'de model hiç konuşmamıştı; bu satır sesin geri gelip gelmediğini ve mikrofonun modele hangi seviyede gittiğini gösterir. `[ölçüm] modelden ilk konuşma sesi` ilk sesli cevabın anı.
- `[rtc] selamlama istendi` (0.3): oturum açılınca modelden kısa bir merhaba istenir; dönüş yolunun sınaması.
- `[ekran]` (0.5): ekran hazır mı, 30 sn'de bir çizim ve gönderim süresi.
- `[durum] gecikme birikmesin diye … ms sessizlik atıldı` (0.5): çalma tamponu şişince sessiz parçalar atılır. `[durum] yığın` 30 sn'de bir Opus görevlerinin yığınında kalan en az boş yer.
- 0.5'te ayrıca: Opus kodlayıcı karmaşıklığı 3 → 1, çözücü çekirdek 0'a taşındı (01:41 kaydında çekirdek 1 doluydu, gelen paket kuyruğu taştı, gecikme 650 ms'ye çıktı); modele giden seste sert kırpma yerine yumuşak sınır.
- `[bellek]`: Açılışta ve oturumun her aşamasında iç RAM.
- `[bekleme]`: Sayfadaki "Bekleme kipiyle aç" ile açılan oturumda `session.paused` ve `session.resumed`. Bekleme süresi 15 sn.

## Derleme

ESP-IDF 5.5 (denendi: v5.5.5), hedef `esp32s3`. `nova_live/config.h`, `kisilik.h` ve `loudness.h` buradan kullanılır, kopyası yok.

- İnternetli bilgisayarda bileşenler `main/idf_component.yml`'den kendiliğinden iner: `idf.py build`.
- Component Registry'ye erişim yoksa bileşenler GitHub'dan alınır:
  - `esp-webrtc-solution/components/esp_peer`,
  - `esp-adf-libs/esp_libsrtp` ve `esp_audio_codec`,
  - `esp-protocols/components/mdns`.

  Bunlar tek bir klasörde toplanıp şöyle derlenir: `NOVA_RTC_BILESEN=<klasör> IDF_COMPONENT_MANAGER=0 idf.py build`. Bu durumda `esp_peer`'in `CMakeLists.txt`'sindeki `PRIV_REQUIRES` satırına `esp_libsrtp` eklenmeli; registry bunu kendisi ekliyor.

Çıktı: `build/nova_webrtc_deneme.bin`. Panelden yüklenecek dosya bu.
