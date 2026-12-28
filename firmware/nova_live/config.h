// Nova V2 — donanım ve ayar sabitleri (nova_live: modele doğrudan bağlanan firmware)
// Pin haritası 10 Ekim 2026'da lehimlenen haliyle.
#pragma once

#define NOVA_YEDEK_UYANMA 1   // 0: Espressif'in hazır "Hey Nova" modeli bağlanmaz (yalnız ölçüm sürümleri)
#define FW_VERSION "2.9.41"
// 2.9.41 (28 Aralık): ses açılınca Nova kendi yankısını söz sanıp susmaz (kapı yeniden öğrenir, yazısız hızlı kesme geri
// alınır), hoparlör tepesi sınırlı, 'a' ölçümü en yüksek temiz sesi bulur; teşekkür oturumu kapatmaz; ekran çizimi ~3 kat
// hafif; atılganlık (eagerness) sesle değişir. Önceki sürümlerin notları git geçmişinde.

// ---------- Pinler ----------
// Sağ amfi (MAX98357A)
// Ekran dili (2.9.0): 1 = İngilizce, 0 = Türkçe. Yalnızca ekrandaki sabit yazılar (durum, tarih, hava,
// araç etiketleri, kısa notlar). Konuşmanın dili, Serial kaydı ve nova.local paneli değişmez.
#ifndef UI_ENGLISH
#define UI_ENGLISH 1
#endif
#define UI_TR(tr, en) (UI_ENGLISH ? (en) : (tr))

#define PIN_AMP_R_BCLK 42
#define PIN_AMP_R_LRC   2
#define PIN_AMP_R_DIN  41
// Sol amfi (MAX98357A) — aynı I2S sinyali bu pinlere de kopyalanır
#define PIN_AMP_L_BCLK 10
#define PIN_AMP_L_LRC  11
#define PIN_AMP_L_DIN   9
// Mikrofonlar (2x INMP441, ortak hat, biri sol biri sağ kanal)
// Lehim listesinde WS=12, SCK=13 yazıyordu; kartta ters çıktı. Firmware'in
// öz-testi buldu, ses kaydıyla doğrulandı (10 Ekim 2026).
#define PIN_MIC_SCK    12
#define PIN_MIC_WS     13
#define PIN_MIC_SD     14
// Ekran (1.8" ST7735, SPI). Modülde SDA/SCL yazar ama SPI'dır.
#define PIN_TFT_BLK     4
#define PIN_TFT_CS      5
#define PIN_TFT_DC      6
#define PIN_TFT_RST     7
#define PIN_TFT_MOSI   15   // modülde "SDA"
#define PIN_TFT_SCK    16   // modülde "SCL"
// Pil ölçümü (47k/47k bölücü, pil voltajının yarısı)
#define PIN_BAT_ADC     3
// Hiçbir şeye bağlı olmayan bir pin: mikrofon hattı testlerinde karşılaştırma için ölçülür.
#define PIN_FREE_REF   17
// Kartın üstündeki BOOT butonu: basınca uyandırır / konuşmayı keser
#define PIN_BUTTON      0
// Kartın üstündeki RGB LED. Çoğu kartta 48, bazılarında 38. Kapatmak için -1.
#define PIN_RGB_LED    48

// ---------- Ekran ----------
// Renkler ters ya da kenarda çizgi varsa sırayla dene:
// INITR_BLACKTAB, INITR_GREENTAB, INITR_REDTAB
#define TFT_TAB        INITR_BLACKTAB
// Görüntü ters duruyorsa 1 yerine 3 yap (yatay kullanım).
#define TFT_ROTATION   1
#define TFT_SPI_HZ     16000000   // elle çekilmiş tellerde güvenli hız; sorun yoksa 27000000 yapılabilir
#define UI_FPS         20      // 2.9.41 (30 idi): kazanılan süre ağa ve sese kalsın; kare pahalıysa ui.cpp yavaşlar
#define UI_FPS_RTC     14      // WebRTC'de konuşurken (2.9.37): ekran çekirdek 0'ın %22'sini alıyordu, Opus da orada
// 2.9.30: kare ekrana ESP-IDF spi_master ve DMA ile gidebilir. 2.9.30-31'de kartta SPI kesmesinde çöktü (4 Aralık);
// 2.9.32'den beri yoklamalı (kesmesiz) ve panelde "Ekran DMA" ile açılır, varsayılan kapalı (eski yol: Adafruit).
// Açıkken kart çökerse sonraki açılışta kendiliğinden kapanır. 0: DMA kodu hiç derlenmez.
#define UI_SPI_DMA     1

// ---------- Ses ----------
#define MIC_RATE           16000
#define MIC_FRAME_SAMPLES  1280     // 80 ms: modele bu boyda parçalar gider
// 24 bit mikrofon verisinin 16 bite indirilmesi. Küçük sayı = daha yüksek ses.
// V1'deki değer 14'tü.
#define MIC_SHIFT          14
// 0: iki mikrofonun ortalaması (biri bozulursa sağlam olanla devam eder), 1: sadece sol, 2: sadece sağ
#define MIC_MODE           0
// Mikrofon saat hatlarının (SCK, WS) sürüş gücü: 0 en zayıf, 3 en güçlü. 2 ESP'nin varsayılanıdır.
// Serial'de 'd' karşılaştırma testi 2 ile 3'ü karşılaştırır.
#define MIC_DRIVE          2
// 1: mikrofonlardan veri gelmezse öz-test tellerin başka sırada lehimlenmiş olma ihtimalini de dener
// (5 sn sürer). Tel sırası doğrulandı (config.h'deki pinler doğru), bu yüzden kapalı.
#define MIC_TRY_PIN_ORDERS 0
// 1: bir mikrofon susunca saniyede bir kez veri hattı zayıfça yukarı çekilip "çip ayakta mı" diye
// bakılır (2.2.5'te açıktı; sonuç: her susuşta iki çip de ayakta ve hattı 0'da tutuyordu). 0: çalışırken
// mikrofon hatlarına hiç dokunulmaz, yalnızca gelen veri izlenir.
#define MIC_PROBE_SILENCE  0
// Bunun altındaki frekanslar atılır (uğultu, 50 Hz vınlaması). Konuşma 100 Hz'den başlar.
#define MIC_HPF_HZ         120

#define SPK_RATE           24000
#define SPK_BLOCK          240      // 10 ms
#define SPK_PREBUF_MS      120      // çalmaya başlamadan önce biriken ses
#define SPK_YENIDEN_MS     130      // cevabın ortasında boşalınca bu kadar ses gelince sürer (geciken paketler toplu gelir) (2.9.41)
// Sunucu sesi gerçek zamandan hızlı yollayabilir: uzun bir cevabın tamamı tamponda bekleyebilir.
#ifndef SPK_RING_MS
#define SPK_RING_MS        60000    // çalma tamponu (PSRAM'de 2,9 MB)
#endif
#define SPK_RING_MS_NOPSRAM 2500
#define DEFAULT_VOLUME     80       // 0-100. %100'de amfi bozuyor (Aşama 1 ölçümü); temiz tavan %80-90
// Gürlük artırma (loudness.h): modelin konuşması bu kadar yükseltilir, tavanı aşacak tepeler
// sınırlayıcıyla kısılır. Ses ayarı en sonda uygulanır: tepe seviyesi eskisiyle aynı kalır,
// ortalama yükselir. 0 yapılırsa eski davranışa yakın olur. Açılışta ve her cevaptan sonra
// "[ses]" satırı gelen sesin tepe ve ortalamasını yazar; bu sayı ona göre ayarlanır.
#define SPK_BOOST_DB       10.0f
// GPT-Live'ın sesi kısık geliyor (11 Ekim ölçümü, ortalama -25 dB; Gemini -20 dB'di). Oturum sırasında
// kazanç bu değere çıkar; açılış sesi ve testler SPK_BOOST_DB ile çalar.
#define SPK_BOOST_DB_GPTLIVE 14.0f
#define SPK_LIMIT_REL_MS   100.0f   // sınırlayıcının kısılan sesi geri açma süresi
// Sınırlayıcının tavanı (tam ölçeğe göre). Amfi tam ölçeğe yakın sürülünce bozuyor (10 Ekim: %100'de
// bozulma; 17 Ekim: %70 üstünde yankı 11 dB artıyor, bastırma düşüyor). Bozulmuş ses yankı silmeyle de
// silinemiyor. 18 Ekim: kullanıcı tavanın 3 dB aşağı çekilmesini seçti (%100 artık amfiyi bozmasın).
#define SPK_CEILING_DB     -3.0f
// 2.9.41: hoparlöre giden gerçek tepe (ses ayarından sonra). %80'in tepesi (0,64 x -3 dB = -6,9 dBFS) temiz: 1 kHz üstü
// yankı 12-14 dB bastırılıyor; %100'de (-3 dBFS) 2-5 dB (842 kayıt satırı, pil 3,2-4,2 V). Üstü yumuşak kırpılır, kırpma
// yankı referansında da olduğu için silinebilir. Tek sebep tepe olmayabilir: 'a' ölçümünün kademeleri gösterir.
#define SPK_OUT_MAX_DB     -6.9f
#define SPK_HPF_HZ         150.0f   // hoparlörün veremediği alt frekanslar atılır
#define DEFAULT_BRIGHTNESS 80       // 0-100

// ---------- Pil ----------
#define BAT_DIVIDER        2.0f     // 47k/47k
// Multimetreyle ölçtüğün pil voltajı / ekranda görünen voltaj. Önce 1.00 bırak.
#define BAT_CAL            1.00f
#define BAT_LOW_V          3.20f    // bunun altında 20 sn kalırsa uykuya geçer
#define BAT_VALID_MIN_V    2.50f    // bunun altı "ölçüm yok" sayılır

// ---------- Ağ ----------
#define HOSTNAME           "nova"   // ağdaki adı: http://nova.local, Arduino IDE'de "nova at ..."
// Kart art arda bu kadar çökerse güvenli kipte açılır (yalnızca WiFi + kayıt sayfası + kablosuz yükleme)
#define SAFE_MODE_CRASHES  3
// Kayıt satırları (2.9.37): 64 KB'lık kayıt konuşmaya kalsın diye düzenli satırlar seyrek yazılır. "Ayrıntılı kayıt"
// (panel ya da 'v') açıkken eskisi gibi 5 sn'de bir ve olay olay yazılır: sorun ararken.
#define STATUS_INTERVAL_MS 5000     // ayrıntılı kayıtta (uykuda 6 katı)
#define STATUS_SADE_MS     30000    // normalde, oturumda
#define STATUS_UYKU_MS     600000   // normalde, uykuda

// ---------- Konuşma modeli: OpenAI GPT-Live ----------
// ChatGPT uygulamasındaki sesli sohbetin modeli (API'de 10 Eylül 2026'dan beri). Aynı anda dinleyip
// konuşur. Anahtar secrets.h'deki OPENAI_API_KEY. 2.4.3'e kadar Gemini Live ve GPT Realtime da vardı
// ('p' ile seçiliyordu); 2.5.0'da firmware/arsiv/saglayicilar klasörüne taşındılar.
#ifndef OPENAI_HOST
#define OPENAI_HOST        "api.openai.com"
#endif
#ifndef OPENAI_PORT
#define OPENAI_PORT        443
#endif
// Ücret: bağlı kalınan süre (dakikası GPTLIVE_USD_PER_MIN dolar) + arka modelin jetonları.
// 2.9.5: gpt-live-1.1 (20 Kasım 2026'da API'ye geldi). 2.9.35: gpt-live-1.2 (18 Aralık; belgede 1.1'e göre
// bozan değişiklik yazmıyor, fiyat aynı 0,05 $/dk). Sunucu modeli reddederse oturum GPTLIVE_MODEL_YEDEK ile
// yeniden açılır (yeniden başlatana ya da /model komutuna kadar). Çalışırken seçmek: /model 1.1 | 1.2.
#ifndef GPTLIVE_MODEL
#define GPTLIVE_MODEL      "gpt-live-1.2"
#endif
#ifndef GPTLIVE_MODEL_YEDEK
#define GPTLIVE_MODEL_YEDEK "gpt-live-1.1"
#endif
// 2.9.35: gpt-live-1.2'nin speech_eagerness ayarı: modelin söz sırasını ne kadar çabuk aldığı. "low" kullanıcıya
// sözünü bitirmesi için daha çok zaman verir, "high" daha erken cevaplar; "" = gönderilmez (sunucunun
// varsayılanı "medium"). Oturum açılırken seçilir; çalışırken: /atilganlik low | medium | high | varsayilan.
#ifndef GPTLIVE_SPEECH_EAGERNESS
#define GPTLIVE_SPEECH_EAGERNESS ""
#endif
// Sesler: marin (varsayılan), cedar, alloy, ash, ballad, coral, echo, sage, shimmer, verse ve bu modelle
// gelenler: quartz, ripple, vesper, willow, stone, gleam, meridian, bossa, tempo, beacon, delta, cinder,
// brise, flitz, harema, juni, nira, noeul, nuri, shida, sillage. Hangisinin Türkçesi iyi, belgede yazmıyor.
// 2.9.35 (gpt-live-1.2 ile gelen 10 ses): yaz (Türkçe, kadın), orkun (Türkçe, erkek), tanyang / bailin (Çince),
// senda / lino (İspanyolca, İspanya), sandeul (Korece), aabha (İngilizce, Hindistan), yomna / nader (Mısır Arapçası).
// Kartta seçim listedeki sırayla saklandığı için yeniler sona eklenir.
#ifndef GPTLIVE_VOICE
#define GPTLIVE_VOICE      "marin"
#endif
// 'o' / 'O' (ya da sayfadaki "Ses tonu") bu listede ileri / geri gider; seçim kartta saklanır.
#define GPTLIVE_VOICES "marin", "cedar", "alloy", "ash", "ballad", "coral", "echo", "sage", "shimmer", "verse", \
  "quartz", "ripple", "vesper", "willow", "stone", "gleam", "meridian", "bossa", "tempo", "beacon", "delta", \
  "cinder", "brise", "flitz", "harema", "juni", "nira", "noeul", "nuri", "shida", "sillage", \
  "yaz", "orkun", "tanyang", "bailin", "senda", "lino", "sandeul", "aabha", "yomna", "nader"
// Arama ve ağır düşünme işini yapan arka model (OpenAI çalıştırır, jetonla ayrıca ücretlenir).
// "gpt-6-luna" en ucuzu; daha akıllısı "gpt-6.1-sol". "" yapılırsa arka model istenmez.
#ifndef GPTLIVE_BACKEND_MODEL
#define GPTLIVE_BACKEND_MODEL "gpt-6-luna"
#endif
#define GPTLIVE_BACKEND_NOTE "Cevabın sesli okunacak: en fazla iki kısa cümle, düz metin, kullanıcının konuştuğu dilde (genelde Türkçe). Liste, madde işareti ya da bağlantı kullanma. Arama gerekiyorsa tek arama yap, sonucu hemen ver."
// Arka modeli hızlandıran ayarlar (11 Ekim'de web araması 10-20 sn sürdü). Hızlı kip jeton ücretini
// iki katına çıkarır (günlük kullanımda kuruşlar). Sunucu kabul etmezse cihaz bunlarsız bağlanır ve
// Serial'e yazar. "" yapılırsa gönderilmez.
#ifndef GPTLIVE_BACKEND_TIER
#define GPTLIVE_BACKEND_TIER   "priority"
#endif
#ifndef GPTLIVE_BACKEND_EFFORT
#define GPTLIVE_BACKEND_EFFORT "low"
#endif
// 1: arka modele web araması aracı verilir (güncel bilgi sorulabilir)
#ifndef GPTLIVE_WEB_SEARCH
#define GPTLIVE_WEB_SEARCH 1
#endif
// Model "cevabım bitti" demez. Bu kadar süre sesli parça gelmezse cevap bitmiş sayılır ve mikrofon
// açılır. Küçültmek mikrofonu erken açar ama cümle arasındaki duraklamada da açabilir (zararı yok:
// Nova devam ederse yeniden kapanır).
#ifndef GPTLIVE_END_GAP_MS
#define GPTLIVE_END_GAP_MS 550
#endif
// GPT-Live ses biçimi (giriş ve çıkış aynı). 2.8.9: 24000 (16000 kartta kalitesiz duyuldu). 16000: ağda ~43 KB/sn; Nova'nın sesi 8 kHz'e kadar, cihazda
// 24 kHz'e çevrilip çalınır. 24000: ~64 KB/sn (2.8.7'ye kadar). ESP32'nin TCP alma penceresi küçük (5,7 KB)
// ve model susarken de gerçek zamanlı akış yolluyor: ağ yavaşlayınca 24 kHz'te birikme eriyemedi, ping 1-5 sn,
// cevaplar 5-9 sn geç geldi (2.8.7, 0334 kaydı). Mikrofon zaten 16 kHz, modele giden seste kayıp yok.
#ifndef GPTLIVE_AUDIO_RATE
#define GPTLIVE_AUDIO_RATE 24000
#endif
// GPT-Live sesi büyük olasılıkla gerçek zamanlı yolluyor (Gemini ve GPT Realtime gibi önden
// yığmıyor); ağ gecikince hoparlör boşta kalır ve ses takılır. Bu yüzden çalmaya başlamadan önce
// SPK_PREBUF_MS'ten fazla ses biriktirilir. Büyütmek takılmayı azaltır, cevabı o kadar geciktirir.
// "[nova] cevap bitti: ... akışta N duraklama" satırındaki N yüksekse büyüt.
#ifndef GPTLIVE_PREBUF_MS
#define GPTLIVE_PREBUF_MS  230   // 2.9.41: 100 ms'lik paket 64 + 36 ms çözülür; 36+100+100 = 236 da yetsin (300'de cevapların üçte biri 4. paketi bekliyordu)
#endif
// Cevabın ortasında ses ağdan geç gelirse (hoparlör tamponu boşalır, takılma duyulur) ön tampon o oturumda
// 150 ms'lik adımlarla en çok buna kadar büyütülür (2.6.2; iki kayıtta ~40 cevabın 2'sinde görüldü).
#define GPTLIVE_PREBUF_MAX_MS 650
#define GPTLIVE_PREBUF_IYI_TUR 4   // takılmadan biten bu kadar cevaptan sonra ön tampon 75 ms küçülür (2.9.37)
// Hoparlör boşaldığında akışta (sessiz parçalar dahil) bundan uzun boşluk varsa ses ağdan geç gelmiş sayılır
// ve ön tampon büyütülür; yoksa model duraksamıştır, ön tampon değişmez (2.8.1).
// Ağ birikmesi (2.9.2): ping (ya da cevabı gelmeyen pingin yaşı) GPTLIVE_LAG_HOLD_MS boyunca GPTLIVE_LAG_RTT_MS'in
// üstünde kalırsa yol tıkanmış demektir: gelen ses saniyelerce geride kalıyor ve kendiliğinden erimiyor (22-24 Ekim
// kayıtları: ping 4-9 sn, 40 sn sürdü). Kimse konuşmuyorken bağlantı kapatılıp açılır; son satırlar yeni oturuma geçer.
// Bekleme süresi içinde ve oturum başına en çok GPTLIVE_LAG_MAX kez. 0 = kapalı.
#ifndef GPTLIVE_LAG_RTT_MS
#define GPTLIVE_LAG_RTT_MS      2000
#endif
#define GPTLIVE_LAG_HOLD_MS     4000
#define GPTLIVE_LAG_COOLDOWN_MS 30000
#define GPTLIVE_LAG_MAX         3
// Kötü ağ kipi (2.9.8): ağ gecikmesi yüzünden bağlantı yenilenince Nova'nın sesi 16 kHz'e iner (~43 KB/sn; 24 kHz
// ~64 KB/sn, model susarken de akar). Son yenilemeden bu kadar süre sonraki yeni oturumlar da 16 kHz açılır, sonra
// 24 kHz'e döner. 22 Kasım 17:43 kaydı: evin içinde modeme ping 100-640 ms, sunucuya 9,3 sn, gelen 17-44 KB/sn;
// Nova kullanıcıyı saniyeler geç ve parça parça duydu. 0 = kapalı (hep GPTLIVE_AUDIO_RATE).
// mbedTLS belleği PSRAM'de (2.9.9, inceleme A1): şifreli bağlantının iki 16,7 KB'lık tamponu ve el sıkışma belleği
// iç RAM'den çıkar; açılışta ayrılan 2 x 17 KB TLS yedeği de tutulmaz (boşta +34 KB beklenir). Kartta sorun
// çıkarsa (bağlanamama, "SSL" hataları) 0 yap: eski düzen (iç RAM + yedek) geri gelir.
#ifndef TLS_PSRAM
#define TLS_PSRAM 1
#endif
// Emniyet: PSRAM düzeninde art arda bu kadar şifreli bağlantı kurulamazsa o açılış için eski düzene dönülür.
#define TLS_PSRAM_HATA_SINIRI 3
// Modem pingi bu değeri geçince kayda "ev ağı yavaş" yazılır (2.9.8; yalnızca uyarı)
#define MODEM_YAVAS_MS 150
#ifndef GPTLIVE_LOWRATE_KEEP_MS
#define GPTLIVE_LOWRATE_KEEP_MS (10UL * 60 * 1000)
#endif
#ifndef GPTLIVE_NET_GAP_MS
#define GPTLIVE_NET_GAP_MS 180   // 2.9.41: paketler 100 ms'de bir gelir, kartta takılmalar 230-244 ms (250 iken model duraksaması sayılırdı)
#endif
// Hoparlör sustuktan (yukarıdaki süre) sonra mikrofon açılır ama cevap hemen "bitti" sayılmaz: model
// cümle aralarında yarım saniyeyi aşan duraklamalar yapıyor. Bu kadar süre ses gelmezse cevap bitmiş
// sayılır (ekran "dinliyor"a döner, satır Serial'e basılır). Kullanıcı arada konuşursa hemen biter.
#ifndef GPTLIVE_ANSWER_END_MS
#define GPTLIVE_ANSWER_END_MS 1400
#endif
// Kullanıcının sözünün yazısı bu kadar süre durunca (ve mikrofonda ses yokken) ekran "düşünüyor"a geçer
#define GPTLIVE_THINK_AFTER_MS 900
// 1: her bağlantıda ilk kez görülen olay türleri ham haliyle Serial'e yazılır (inceleme için)
#ifndef GPTLIVE_LOG_FIRST_EVENTS
#define GPTLIVE_LOG_FIRST_EVENTS 0
#endif
// Bitiş anlaşıldıktan sonra mikrofonu açmadan önceki ek bekleme
#ifndef GPTLIVE_POST_SPEECH_GUARD_MS
#define GPTLIVE_POST_SPEECH_GUARD_MS 100
#endif
// Gelen ses parçasının ortalama seviyesi (RMS) bunun altındaysa sessizlik sayılır (32767 üzerinden;
// 100 = -50 dB). Model susarken de ses akıtıyorsa ve bu ses tam sessizlik değilse eşik çalışırken
// kendiliğinden yükseltilir: GPTLIVE_NOISE_CHECK_MS boyunca yazısı gelmeyen ve seviyesi
// GPTLIVE_NOISE_MAX_RMS'in altında kalan ses konuşma sayılmaz.
#ifndef GPTLIVE_OUT_SILENCE_RMS
#define GPTLIVE_OUT_SILENCE_RMS 100
#endif
#define GPTLIVE_NOISE_CHECK_MS  3000
#define GPTLIVE_NOISE_MAX_RMS   800
// Yükseltilen eşiğin üst sınırı (2.9.9). Eşik her yeni oturumda GPTLIVE_OUT_SILENCE_RMS'e döner; bağlantı
// yenilemede korunur.
#define GPTLIVE_SILENCE_RMS_MAX 1200
// Oturum kapanınca konuşma sunucuda kalmaz. Son satırlar cihazda tutulur ve bu süre içinde yeniden
// uyandırılırsa yeni oturuma yazı olarak verilir.
#define GPTLIVE_HISTORY_LINES 16
#define GPTLIVE_HISTORY_TEXT  360
#ifndef GPTLIVE_HISTORY_MAX_AGE_MS
#define GPTLIVE_HISTORY_MAX_AGE_MS (30UL * 60UL * 1000UL)
#endif
#define GPTLIVE_USD_PER_MIN 0.05f   // ses katmanının dakika ücreti (11 Ekim 2026 fiyat sayfası)

// Modele giden mikrofon sesinin yükseltilmesi (256 = 1x, 512 = 2x)
#define MIC_UPLINK_GAIN_Q8 512
// Yükseltilmiş seste bu tepeyi aşan çerçeve yerel olarak "ses var" sayılır. Yalnızca
// gecikme ölçümünde ve sunucu konuşma işareti yollamıyorsa kullanılır (GPT-Live yollamıyor).
#define MIC_ACTIVITY_PEAK  2500
// Dinlerken bu kadar süre konuşma olmazsa oturum kapanır (ücret ve pil için).
// Sayaç yazıya dökülen söze ve Nova'nın sesine bakar; odadaki tıkırtı sayacı sıfırlamaz.
#ifndef LINK_IDLE_SLEEP_MS
#define LINK_IDLE_SLEEP_MS 25000
#endif
// Kısa kapanış (2.7.1, kullanıcının isteği): Nova'nın cevabı soruyla bitmediyse ve ardından bu kadar süre kimse
// konuşmazsa oturum kapanır ("teşekkürler" deyip susunca beklemesin). Cevap soruyla bittiyse normal süre geçerli.
// Kapandıktan sonra "Hey Nova" ile açılan oturum son konuşmayı bilir. 0 yapılırsa kapalı.
#ifndef LINK_SHORT_CLOSE_MS
#define LINK_SHORT_CLOSE_MS 12000
#endif
// Sunucudan hiçbir işaret gelmeden en çok bu kadar dinlenir
#ifndef LINK_MAX_QUIET_MS
#define LINK_MAX_QUIET_MS  90000
#endif
// Ücret sınırı (2.9.40): odada televizyon ya da sohbet varken her yazı uyku sayacını baştan kuruyor, oturum saatlerce ücretli
// açık kalabiliyordu (~3 $/saat). Nova bu kadar süredir hiç cevap vermediyse, yazı gelse de oturum kapanır ("bekle"de iki katı).
#ifndef LINK_CEVAPSIZ_MS
#define LINK_CEVAPSIZ_MS 300000
#endif
// Tek konuşmanın üst sınırı: aşılınca ilk sessizlikte kapanır; "Hey Nova" ile kaldığı yerden sürer. En uzun gerçek konuşma 11 dk.
#ifndef LINK_KONUSMA_EN_COK_MS
#define LINK_KONUSMA_EN_COK_MS 3600000
#endif
// Söz bittikten sonra cevap gelmezse (ve arka model çalışmıyorsa) "düşünüyor" en çok bu kadar gösterilir
#ifndef LINK_THINK_MAX_MS
#define LINK_THINK_MAX_MS  3500
#endif
// ---------- Uyandırma sözü ("Hey Nova") ----------
// Espressif'in hazır wn10_heynova modeli (heynova_model.c). Serial'de / sayfada 'n' ile kapalı / normal /
// hassas / çok hassas; seçim kartta saklanır, bu yalnızca ilk açılışın varsayılanı.
// Hassas kipler daha çok yakalar, daha sık yanlış uyanır (yanlış uyanma ~25 sn'lik boş oturum demek).
#define WAKE_DEFAULT_MODE  1      // 0 kapalı, 1 normal, 2 hassas, 3 çok hassas ('n' ile sırayla)
// Oturum kapandıktan sonra motor bu kadar bekleyip kurulur (Nova'nın son sözünün yankısı sönsün)
#ifndef WAKE_HOLDOFF_MS
#define WAKE_HOLDOFF_MS    1500
#endif
// Uyandırma örneği kaydı (2.9.31; uyanma_ornek.h): panelde "Hey Nova" / sözsüz kayıt. Uyandırma motoruna giden ses
// bu kadar saniye PSRAM'e yazılır (60 sn = 1,9 MB), /uyanma.wav olarak indirilir. İndirilmezse bu süre sonra silinir.
#define UYANMA_ORNEK_SN      60
#define UYANMA_ORNEK_TUT_MS  (15UL * 60 * 1000)

// ---------- Yankı silme ve araya girme (Aşama 3) ----------
// 'a': yankı ölçümü (buluta bağlanmadan; 3 sn hışırtı çalar). Hoparlörden mikrofona gecikmeyi ve yankı
// silmenin ne kadar bastırdığını ölçer, kartta saklar. 'e': araya girme açık / kapalı.
// Açıkken oturumda mikrofon sesi ESP-SR yankı silmesinden geçer ve Nova konuşurken de modele gider;
// yalnızca ölçülen artık yankının belirgin üstündeki ses geçer (kapı), gerisi sessizlik.
#define ECHO_AEC_MODE       5      // 5 = AEC_MODE_FD_LOW_COST (Aşama 1: %25 işlemci), 6 = FD_HIGH_PERF
// Doğrusal silmeden sonra kalan yankıyı bastıran ek katman (NLP). 0 normal, 1 güçlü (ESP-SR'nin FD varsayılanı),
// 3 kapalı (yalnızca doğrusal). 17 Ekim: güçlüyken Nova konuşurken kullanıcının sesi modele ulaşmadı (yazıya hiç
// dökülmedi); NLP iki kişi aynı anda konuşurken yakındaki sesi de bastırıyor olabilir. Varsayılan normal.
// 'E' ile sırayla değişir (sonraki oturumda geçerli), kartta saklanır.
#define ECHO_NLP_DEFAULT    0
#define ECHO_FILTER_LEN     4      // ESP-SR'nin önerdiği
// Yankı silmenin girişi bu kadar kısılır, çıkışı aynı kadar yükseltilir (modele giden seviye değişmez).
// 17 Ekim: ses %100'deyken Nova konuşurken mikrofon örneklerinin %6'ya kadarı kırpıldı; kırpılan yankı
// silinemiyor (canlı bastırma 4-18 dB, ölçümde 35 dB). 12 dB pay kırpılmayı önler.
#define ECHO_IN_HEADROOM_DB 12
// Yankı silmenin çalışma belleği: 1 = PSRAM, 0 = iç RAM (daha hızlı). İç RAM'de toplam boş yer çok ama parçalı
// (en büyük blok 30 KB); ESP-SR büyük bir blok alamazsa çökebiliyor. 'a' ölçümü işlem süresini yazar.
#define ECHO_AEC_PSRAM      1
#define ECHO_ADVANCE        32     // referans, ölçülen gecikmeden 2 ms önce verilir (süzgeç penceresinin içinde kalsın)
#define ECHO_DELAY_MAX      4800   // ölçümde aranan en büyük gecikme (300 ms)
#define ECHO_GATE_MARGIN_DB 8.0f   // Nova konuşurken kapı, ölçülen artık yankının bu kadar üstünde açılır
#define ECHO_GATE_HANG_MS   250    // kapı açıldıktan sonra açık kalma (hece aralarında kesilmesin)
// "Net söz": Nova konuşurken kapı eşiğinin bu kadar dB üstünde, ardışık bu kadar parça (32 ms) süren ses.
// Hızlı kesme bunun birikmiş süresine bakar. (2.8.7-2.9.16'daki ses kısma 2.9.37'de kaldırıldı.)
#define ECHO_NET_DB    10.0f
#define ECHO_NET_N     3
// Kapı açılınca, kapalıyken sıfırlanmış son bu kadar ms'lik ses de gönderilir: sözün başı kaybolmaz (0 = kapalı)
#ifndef ECHO_LOOKBACK_MS
#define ECHO_LOOKBACK_MS    256
#endif
// Teşhis kaydı (2.9.6): panelden açılınca son bu kadar saniye tutulur; 4 iz x 32 KB/sn PSRAM (15 sn: 1,9 MB)
// Kesme/yankı olayından bu kadar ms sonra teşhis kaydı dondurulur (olay kaydın sonundan önce kalsın)
#define KAYIT_OLAY_MS 3000
#ifndef ECHO_KAYIT_SN
#define ECHO_KAYIT_SN       15
#endif
#define ECHO_DEFAULT_ON     0      // ilk açılışta araya girme (sonra 'e' ile değişir, kartta saklanır)
// Nova'nın cevabı başladıktan sonra bu süre içinde gelen kullanıcı yazısı araya girme sayılmaz: o, kullanıcının
// bir önceki sözünün geç gelen parçasıdır (model sözün bitiminden ~200 ms önce konuşmaya başlayabiliyor, yazı
// sesten geç geliyor). 17 Ekim'de bu yüzden Nova'nın cevabının başı kesildi.
#define GPTLIVE_BARGE_GUARD_MS 1500
// Nova konuşurken kullanıcının sözü gelince cihaz Nova'yı susturur mu (tamponu atar, turun kalan sesini çalmaz)?
//   2 (2.9.7): yalnızca gerçek sözde; "hı hı", "evet", "tamam" gibi onay sesleri kesmez (sozkesme.h)
//   1 (2.9.5): her sözde; Nova'nın kendi araya girmelerini ve onaylara verdiği tepkiyi de kesiyordu
//   0 (2.9.6): hiç; karar modelde. 22 Kasım 16:57 kaydında model 8 sözün 4'ünde 2-4 sn devam etti, ağ takılınca
//      tampon 1,3-4 sn'ye çıktı; Nova geç susuyordu.
#ifndef GPTLIVE_DEVICE_CUT
#define GPTLIVE_DEVICE_CUT 2
#endif
// Sesli araya girmede (kesmede) hoparlörün yumuşak sönümleme süresi (ms; 0 = anında kes)
#ifndef BARGE_FADE_MS
#define BARGE_FADE_MS 80
#endif
// Hibrit hızlı kesme (2.9.25): Nova konuşurken kesintisiz net söz bu süreyi (ms) aşarsa döküm beklenmeden
// yumuşakça kesilir; kısa "hı hı" / "okay" (200-350 ms) kesilmez. 0 = kapalı (hep dökümü bekler).
#ifndef GPTLIVE_FAST_CUT_MS
#define GPTLIVE_FAST_CUT_MS 800
#endif
// 2.9.37: 550 -> 800. Döküm söz başladıktan 1,2-2,5 sn sonra geliyor; 550 ms'de "değil mi" gibi bir onay da
// (500-700 ms) yazısı görülmeden Nova'yı kesiyordu.
// Ön kayıt (2.9.37): "Hey Nova"dan sonra bağlanırken (4-6 sn) söylenenler PSRAM'de tutulur, oturum açılınca modele
// gider; hazır sesini beklemek gerekmez. 0 = kapalı (eski davranış: bağlanırken mikrofon atılır).
#ifndef ON_KAYIT_MS
#define ON_KAYIT_MS 8000
#endif
#define ON_KAYIT_YUKSEK   4    // en az bu kadar yüksek çerçeve (4 x 80 ms) yoksa söz sayılmaz, kayıt atılır
#define ON_KAYIT_KUYRUK   3    // baştaki bu kadar çerçeve sayılmaz: "Hey Nova"nın son hecesi olabilir
#define ON_KAYIT_SES_PAY_MS 180  // uyanma sesinin süresine eklenir: hoparlör -> mikrofon ~82 ms + odadaki kuyruk
#define ON_KAYIT_PAY      3    // sözün başından önce gönderilen çerçeve
#define ON_KAYIT_ONDE_MS  4000 // 2.9.40: gerçek zamanın en çok bu kadar önünde gider (sunucu 5 sn'yi aşan yığını reddediyor: LiveKit gpt_live.py)
// 2.9.37: yarım gelen döküm onaya dönüşebilecekse ("Değ" -> "değil mi") kesmeden önce devamı bu kadar ms beklenir.
// 2.9.39: kesme geri alınabilir. Kısa ya da yazısı henüz gelmemiş sözde ses atılmaz, bekletilir. Model konuşmayı sürdürür
// ve kullanıcı susarsa bu süreden sonra Nova kaldığı yerden devam eder (0 = her kesme kesin, eski davranış). Ölçü:
// 21 Aralık kaydında model 11 kesmenin 7'sinde 1008 ms içinde sustu, 4'ünde 1731 ms ve sonrasına kadar sürdü.
#define SADE_SURE_MS (30UL * 60 * 1000)   // sadeleşen ayar bu kadar sonra yeniden tam denenir (2.9.39)
#define AG_YAZMA_MS 5000               // gönderim bu kadar hiç ilerlemezse bağlantı yenilenir (2.9.39; önce 15 sn)
#define TLS_BILET_YENILE_MS (6UL * 60 * 60 * 1000)   // boştayken TLS bileti bu kadar sonra yenilenir (2.9.39)
#define LINK_WIFI_BEKLE_MS 8000        // bağlanırken WiFi yoksa bu kadar beklenir (2.9.39)
#ifndef GPTLIVE_GERI_AL_MS
#define GPTLIVE_GERI_AL_MS 1200
#endif
#define GPTLIVE_TUT_EN_COK_MS 5000     // bu kadar bekletildiyse karar kesmedir
// Yazısız hızlı kesmede model susmuşsa karar anı: yankı bitmiş, gerçek sözün yazısı büyük olasılıkla gelmiştir (34 dökümün 31'i
// söz başlangıcından 1,9 sn içinde geldi) (2.9.41)
#define GPTLIVE_TUT_YANKI_MS 1000
#define GPTLIVE_HIZLI_YASAK_MS 60000   // yazısız hızlı kesme geri alınınca bu kadar süre yalnızca yazı keser (2.9.41)
#define GPTLIVE_FAST_CUT_ONAY_MS 1600  // yazısı onay ya da yankı çıkan sözde hızlı kesme bu kadar net söz ister
#ifndef GPTLIVE_SOZ_BEKLE_MS
#define GPTLIVE_SOZ_BEKLE_MS 700
#endif
// 2.9.37 (deneme, panelden / "/kesme model"): Nova'yı sesle cihaz hiç kesmez, susma kararı modelindir; kullanıcıyla
// aynı anda konuşabilir. Düğmeyle kesme her zaman çalışır.
#ifndef GPTLIVE_KESME_MODELDE
#define GPTLIVE_KESME_MODELDE 0
#endif
// 2.9.28: söz EchoGate::net ile başladıktan sonra yankı silme çıkışı eşiğin bu kadar dB üstündeyse sözün devamı
// sayılır (echo_math.h NetSozSayac). Sızan yankı eşiğin 0-5 dB üstünde, araya giren kullanıcı 15-25 dB.
#define ECHO_FAST_DEVAM_DB    5.0f
// Üst üste konuşmada model sözün gelişinden sonra en çok bu kadar ms daha ses yolladıysa "sustu" sayılır
// (kayıttaki "üst üste N (model sustu M)" için; davranışı değiştirmez).
#define GPTLIVE_OVERLAP_STOP_MS 1200
// Yankı koruması (2.9.11, sozkesme.h SonSozler): Nova konuşurken gelen "kullanıcı sözü" Nova'nın son bu kadar ms'de
// söylediği kelimelerin tekrarıysa (kendi sesi yazıya dökülmüş) cihaz Nova'yı kesmez. 0 = kapalı.
#ifndef GPTLIVE_YANKI_PENCERE_MS
#define GPTLIVE_YANKI_PENCERE_MS 8000
#endif

// ---------- Sesle oturum kapatma ----------
// Kullanıcının sözünün yazısında bunlardan biri geçerse cihaz, Nova'nın cevabı bitince oturumu kendisi
// kapatır. Modelin "kapatıyorum" demesine güvenilmez: GPT-Live'ın ses modeli araç
// kullanamıyor. Karşılaştırma küçük harfe çevrilip Türkçe harfler sadeleştirilerek yapılır; listeye
// eklerken de öyle yaz (ı->i, ş->s, ğ->g, ü->u, ö->o, ç->c).
// Komutlar: sözün içinde geçmesi yeter ("oturumu bitirir misin" de tutar).
#define HANGUP_COMMANDS  "oturumu kapat", "oturumu bitir", "oturumu sonlandir", "konusmayi bitir", "konusmayi kapat", \
                         "konusmayi sonlandir", "gorusmeyi bitir", "gorusmeyi kapat", "gorusmeyi sonlandir", "uyuyabilirsin", "uykuya gec", \
                         "kapat kendini", "kendini kapat", "kapan artik"
// "Bekle" (2.9.4): kullanıcı Nova'dan susup beklemesini isterse kısa kapanış ve uyku sayacı LINK_HOLD_MS boyunca
// işlemez; bu sürede konuşuldukça süre yeniden başlar, sessizlik LINK_HOLD_MS'i bulunca oturum kapanır.
// Bu olmadan Nova susunca oturum 12 sn sonra kısa kapanışla kapanıyordu. Bedeli: beklenen her dakika ~0,05 $. Kelimenin tamamı eşleşmeli ("bekle" tutar,
// "beklemek" tutmaz); yazım HANGUP_COMMANDS gibi sadeleştirilmiş.
#ifndef LINK_HOLD_MS
#define LINK_HOLD_MS 120000
#endif
#define HOLD_PHRASES "bekle", "bekleyin", "beklesene", "bekler misin", "beni bekle", "sus", "susun", "sussana", \
                     "sessiz ol", "sessiz kal", "sessizde kal", "konusmak yok", "konusulana kadar", "simdi konusma", \
                     "konusma simdi", "sen konusma", "wait", "hold on", "be quiet"
// Vedalar: kısa bir sözün sonunda olmalı ("tamam görüşürüz"). Uzun cümlenin ortasındaki "görüşürüz" sayılmaz.
#define HANGUP_FAREWELLS "gorusuruz", "gorusmek uzere", "hosca kal", "hoscakal", "iyi geceler", "bay bay", "bye bye", "kendine iyi bak"
// Nova'nın kendi vedası: kısa cevabı (en çok NOVA_BYE_MAX_WORDS kelime) bunlardan birini içeriyorsa cevap
// bitince oturum kapanır. Kullanıcının listede olmayan bir sözle bitirmek istediği durumu yakalar
// (prompt Nova'ya bu kelimeyi yalnızca konuşmayı bitirirken kullanmasını söyler).
// "kendine iyi bak" burada yok: Nova onu birine selam iletirken de söylüyor.
#define NOVA_FAREWELLS     "gorusuruz"
#define NOVA_BYE_MAX_WORDS 5
// 2.9.41: Nova'nın vedası tek başına kapatmaz; kullanıcının son sözünde de bitirme isteği olmalı. Kökler kelime başında
// aranır ("kapat" -> "kapatabilirsin"), kelimeler tam eşleşir ("bay" -> "bayağı" değil). Yoksa oturum açık kalır ve
// LINK_VEDA_KAPANIS_MS konuşulmazsa kapanır. Teşekkür bilerek yok: konu kapanır, konuşma kapanmaz.
#define NOVA_BYE_KOKLER    "gorusur", "goruselim", "gorusmek uzere", "kapat", "kapan", "bitirelim", "bitirebil", "hosca", \
                           "iyi gece", "iyi aksam", "iyi uyku", "iyi gunler", "hayirli gece", "allah rahatlik", "allahaismarla", \
                           "ismarladik", "saglicakla", "kendine iyi", "kendine dikkat", "hadi eyvallah", "opuyorum", "optum", \
                           "gideyim", "gidiyorum", "gidiyom", "gidece", "gidice", "gitmem ", "kactim", "kaciyo", "kacayim", "cikiyorum", \
                           "cikmam ", "yatayim", "yatiyo", "yataca", "yatica", "uyuyayim", "uyuyaca", "uyuca", "hadi ben", \
                           "simdilik", "bu kadar yeter", "yeter bu kadar", "sonra konus", "yarin konus", "musaade", \
                           "sus artik", "baybay", "goodbye", "good night", "see you"
#define NOVA_BYE_KELIMELER "sus", "susun", "sussana", "bay", "bye", "git", "uyu", "yat", "kapa", "gorus", "bitir", "kacar", "ciao"
// Nova vedalaştı ama kullanıcı vedalaşmadı: oturum bu kadar sessizlikten sonra kapanır (soruyla bitse de)
#ifndef LINK_VEDA_KAPANIS_MS
#define LINK_VEDA_KAPANIS_MS 6000
#endif
// 2.9.36: önceki oturum vedayla bittiyse yeni oturumun geçmişinin sonuna developer rolüyle eklenir. Yoksa model
// taşınan geçmişteki "Görüşürüz"e cevap verip yeniden vedalaşıyordu.
#define GPTLIVE_BYE_NOTE   "Önceki konuşma vedalaşılarak bitti. Kullanıcı seni şimdi yeniden çağırdı; bu yeni bir " \
                           "konuşma. Eski vedaya cevap verme, kendiliğinden vedalaşma; yalnızca bundan sonra gelen söze " \
                           "ya da cihaz notuna karşılık ver."
// Veda algılandıktan sonra Nova hiç cevap vermezse bu kadar beklenip kapatılır
#ifndef LINK_BYE_WAIT_MS
#define LINK_BYE_WAIT_MS   4000
#endif
// Arka model bir işi sürdürürken oturum sessizlik yüzünden kapatılmaz; en çok bu kadar beklenir
#ifndef LINK_BACKEND_WAIT_MS
#define LINK_BACKEND_WAIT_MS 60000
#endif
// Sunucudan gelen tek bir mesajın sığacağı tampon (PSRAM) ve gönderme tamponu
#define WS_RX_BYTES        (256 * 1024)
#define WS_TX_BYTES        (48 * 1024)   // GPT-Live'ın açılış mesajı kişilik + hafıza + konuşma geçmişi + araçları taşır

// ---------- WebRTC (Aşama 4, 2.9.20; yalnızca ESP-IDF'in NOVA_RTC derlemesi, tasima_rtc.cpp) ----------
// 2.9.24: kodlama çekirdek 0'da, çözme ayrı görevle çekirdek 1'de (yankı silme 5 ve çalma 6'nın altında, öncelik 4);
// böylece kodlama gelen sesi bekletmez, çekirdek 0 darboğazı ve 650 ms ön tampon / ekran takılması kalkar.
#define RTC_OPUS_CEKIRDEK     0
#define RTC_OPUS_ONCELIK      5
#define RTC_OPUS_COZ_CEKIRDEK 1
#define RTC_OPUS_COZ_ONCELIK  4
#define RTC_OPUS_COZ_YIGIN    (16 * 1024)   // PSRAM yedeği (oturumda ~8,7 KB kullanılıyor)
#define RTC_OPUS_COZ_IC_YIGIN (14 * 1024)   // iç RAM'de çözme yığını (2.9.25; yer kalırsa iç RAM'e alınır)
#ifndef RTC_PREBUF_MS
#define RTC_PREBUF_MS         180           // WebRTC başlangıç ön tamponu (UDP; TCP'nin 300 ms'ine gerek yok)
#endif
#define RTC_OPUS_BIT_HIZI     32000    // 2.9.22: 24000'den (giden ~4 KB/sn; WebSocket'te ~32 KB/sn); kodlama süresi bit hızına pek bağlı değil
// 2.9.22: 02:42 kaydında yığın PSRAM'deyken sesli çerçeve 12,3 ms / 20 ms, çözme 3,6-4,1 ms (Espressif'in tablosunda
// 48 kHz stereo çözme ~1,2 ms). Yığın, yankı silme kurulduktan sonra iç RAM'e alınır; iç RAM'de bu kadar kalmayacaksa
// PSRAM'de (40 KB) kalır. Karmaşıklık 0'da kullanılan ~22 KB (karmaşıklık 1'de ~23 KB); karmaşıklık artarsa bunu da artır.
#define RTC_OPUS_IC_YIGIN     (26 * 1024)
#define RTC_OPUS_IC_PAY       (35 * 1024)   // yığından sonra iç RAM'de en az bu kadar boş kalmalı (WiFi, oturum dalgalanması)
#define RTC_OPUS_NEFES_MS     15            // Opus görevi bu kadar aralıksız çalışınca 1-2 ms bırakır (02:42: çekirdek 0 kilitlendi)
#define RTC_OPUS_KARMASIKLIK  0        // 2.9.21: 1'de sesli çerçeve ort. 13,6 ms / 20 ms (02:11 kaydı; 3'te 10-15 ms, deneme 0.5)
#define RTC_OPUS_FEC          0        // 2.9.21: kapalı (kodlamaya ikinci, düşük hızlı bir kopya ekliyor; esp_peer NACK'le yeniden gönderiyor)
#define RTC_SESSIZ_ONBELLEK   3        // art arda bu kadar sıfır çerçeve kodlanınca sonrakiler son paketin kopyası (kodlanmaz)
#define RTC_KURULUM_MS        9000     // SDP cevabından session.started'a en çok (deneme programında 2,5 sn)
#define RTC_DURUM_MS          30000    // oturumda "[rtc] durum" satırı aralığı

// ---------- Hafıza ve zamanlayıcılar (hafiza.cpp) ----------
#define HAFIZA_MAX_NOT     60       // kalıcı not sayısı (her oturumda talimata eklenir)
#define HAFIZA_METIN       180      // bir notun en uzun hali (bayt; Türkçe harfler iki bayt)
#define ZAMANLAYICI_MAX    8
#define YEREL_SAAT_FARKI   10800    // Türkiye UTC+3 (yaz saati yok)

// ---------- Hava durumu (hava.cpp; Open-Meteo, anahtarsız) ----------
// Cihaz boştayken çekilir, oturum açılınca talimata eklenir: "hava nasıl" sorusu aramasız cevaplanır.
// Çekerken uyandırma motoru birkaç saniye kalkar (iç RAM şifreli bağlantıya kalsın).
#define HAVA_ACIK          1
// Yer kişiye özel: yerel.h (GitHub'a gitmez; örneği yerel.example.h). Yoksa aşağıdaki varsayılan.
#if __has_include("yerel.h")
#include "yerel.h"
#endif
#ifndef HAVA_YER
#define HAVA_YER           "Ankara"
#endif
#ifndef HAVA_ENLEM
#define HAVA_ENLEM         39.93f
#endif
#ifndef HAVA_BOYLAM
#define HAVA_BOYLAM        32.86f
#endif
#define HAVA_YENILE_MS     (60UL * 60UL * 1000UL)   // bu kadar eskiyince yenilenir
#define HAVA_TEKRAR_MS     (10UL * 60UL * 1000UL)   // alınamazsa bu kadar sonra yeniden denenir
#define HAVA_ESKI_MS       (6UL * 60UL * 60UL * 1000UL)   // bundan eskisi modele verilmez

// ---------- Gündem özeti (gundem.cpp; arka model + web araması) ----------
// Günün en çarpıcı genel olayları ve önemli teknoloji gelişmeleri. Aşağıdaki her yerel saatten sonraki ilk
// boş anda bir kez çekilir, oturum açılınca talimata eklenir. İstek arka planda çalışır (background):
// gönderip bırakır, sonucu 10 sn arayla yoklar; uyandırma motoru her seferinde yalnızca 1-2 sn kalkar.
// Ücret (OpenAI fiyat sayfası, 18 Ekim 2026): web araması 0,01 $/arama + arama metni jetonları (gpt-6-luna
// 0,10 $/M giriş). Bir çekiş en çok GUNDEM_MAX_ARAMA arama yapar: çekiş başına ~0,01-0,035 $.
#define GUNDEM_ACIK        1
#define GUNDEM_SAATLER     {8, 13, 19}
#define GUNDEM_MAX_ARAMA   3
#define GUNDEM_ESKI_SAAT   14                              // bundan eskisi modele verilmez
#define GUNDEM_CAP         1600                            // özetin en çok bayt sayısı (NVS'de de saklanır)
#define GUNDEM_TEKRAR_MS   (15UL * 60UL * 1000UL)          // ağ hatasında yeniden deneme
#define GUNDEM_YOKLA_MS    10000                           // sonucu yoklama aralığı
#define GUNDEM_YOKLA_MAX   24                              // ~4 dk sonra vazgeçilir

// ---------- Oda ısı ölçeri (2.9.4) ----------
// Xiaomi LYWSD03MMC'nin Bluetooth yayınları (isiolcer.h). Ölçer pvvx yazılımıyla (BTHome v2, şifresiz) okunur;
// Xiaomi'nin kendi yazılımında değerler şifreli. Tarama boştayken ISIOLCER_TEKRAR_MS'de bir yapılır ve
// ISIOLCER_SURE_MS sürer; bu sırada "Hey Nova" duyulmaz (uyandırma motoru iç RAM'i Bluetooth'a bırakır).
// Sayfadan "/oda" yazılırsa hemen taranır.
// BEDELİ: Bluetooth derlenince denetleyicinin ROM yamaları iç RAM'e (IRAM) yerleşir; tarama yapılmasa da
// iç RAM ~23 KB azalır (derleme ölçümü, 2.9.4: yığın başlangıcı 23.520 bayt ileri kaydı). Bu yüzden şimdilik
// kapalı: 2.9.4'ün aşama aşama RAM ölçümü oturumdaki payı gösterince açılması kararlaştırılacak.
// 1 yapılırsa açılır; 0'da Bluetooth hiç derlenmez ve belleği açılışta sisteme geri verilir.
#ifndef ISIOLCER_ACIK
#define ISIOLCER_ACIK       0
#endif
#define ISIOLCER_SURE_MS    6000
#define ISIOLCER_TEKRAR_MS  (10UL * 60UL * 1000UL)
#define ISIOLCER_ESKI_MS    (45UL * 60UL * 1000UL)     // bundan eskisi modele verilmez
#define ISIOLCER_MIN_IC_RAM (48 * 1024)                // Bluetooth kurulmadan önce en az bu kadar boş iç RAM

// ---------- Boşta güç ----------
// Uykudayken (yalnızca "Hey Nova" dinlenirken) bu kadar süre sonra ekran kısılır ve WiFi güç tasarrufuna
// geçer; uyanınca ikisi de geri gelir. 0 yapılırsa kapalı.
#define BOSTA_KIS_MS       30000
#define BOSTA_PARLAKLIK    24       // % (0 = ekran kapalı; 2.9.27: 3 -> 24, uyku saati rahat okunsun)
#define BOSTA_WIFI_UYKU    1

// ---------- Sesle ses ayarı (yerel yedek) ----------
// "Sesi kıs / aç / yüzde 50 yap" yazıya dökülünce cihaz modeli beklemeden uygular (model de aracı çağırırsa
// ikinci kez değiştirilmez). Adım: "biraz" denirse yarısı.
#define SESLI_SES_ADIM     20

