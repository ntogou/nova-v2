#!/usr/bin/env python3
# Nova V2 — kayıt çözümleyici (2.9.19). Panelden indirilen nova_kayit_*.txt dosyasını okur, her açılış ve
# her oturum için özet çıkarır: bellek, ağ, yankı silme, araya girme zinciri (sesin başlaması -> yazı ->
# kesme -> modelin susması), onay sesleri, "önceki sözün devamı" sayılanlar, bölünen cevaplar.
# Kullanım:  python kayit_analiz.py nova_kayit_20261128_1903.txt [--ayrinti]
#   Birkaç kayıt (ör. farklı ağlar) ve eğriler:
#   python kayit_analiz.py ev.txt hotspot.txt --etiket "ev WiFi,telefon hotspot" --csv cikti --grafik cikti
#   --csv: cikti/olcumler.csv (etiket, dosya, ölçü, an, değer ms); Excel'de açılır.
#   --grafik: kesme gecikmesi, Nova'nın ilk sesi, döküm gecikmesi ve sunucu pingi için birikimli dağılım
#             (PNG; matplotlib gerekir). Her kayıt bir çizgi.
import re
import sys
import statistics as st

SATIR = re.compile(r'^\s*(\d+\.\d+)\s+(.*)$')


def ortanca(xs):
    return statistics_or(xs, st.median)


def statistics_or(xs, f):
    return f(xs) if xs else None


def yuzde(xs, p):
    if not xs:
        return None
    s = sorted(xs)
    return s[min(len(s) - 1, int(round(p / 100 * (len(s) - 1))))]


def sf(x):
    return '-' if x is None else f'{x:.0f}'


def ms(x):
    return '-' if x is None else f'{x / 1000:.1f} sn' if abs(x) >= 1000 else f'{x:.0f} ms'


def acilislara_bol(satirlar):
    acilislar, simdiki, prev_t = [], None, None
    for ham in satirlar:
        ham = ham.rstrip('\n')
        if '=== Nova V2 firmware' in ham:
            m = re.search(r'firmware ([\w.\-]+)', ham)
            simdiki = {'surum': m.group(1) if m else '?', 'satirlar': []}
            acilislar.append(simdiki)
            prev_t = None
        m = SATIR.match(ham)
        if m:
            t = float(m.group(1))
            if simdiki is None or (prev_t is not None and t < prev_t - 5.0):
                # Panelden çekilen kayıtta başı ya da yeniden başlama satırı halka tampondan düşmüş olabilir
                simdiki = {'surum': '? (kaydın başı kesik)', 'satirlar': []}
                acilislar.append(simdiki)
            simdiki['satirlar'].append((t, m.group(2)))
            prev_t = t
    return acilislar


def sayi(r, s, tip=float):
    m = re.search(r, s)
    return tip(m.group(1)) if m else None


def acilis_ozeti(a):
    L = a['satirlar']
    o = {'surum': a['surum'], 'idf': False, 'rtc': False, 'sebep': '?', 'ota': '', 'sure': L[-1][0] if L else 0}
    durum_bellek, durum_psram, modem_max, wifi_kopma = [], [], [], 0
    yigin_min = {}
    oturumda = False
    for t, s in L:
        if s.startswith('[gptlive] bağlanıyor'):
            oturumda = True
        elif s.startswith('[gptlive] oturum kapandı'):
            oturumda = False
        if s.startswith('[kimlik] ESP-IDF'):
            o['idf'] = True
        elif s.startswith('[rtc] '):
            o['rtc'] = True
            o['idf'] = True
            if s.startswith('[rtc] WebRTC derlemesi:'):
                o['rtc_bilgi'] = s.split(':', 1)[1].strip()
        elif o['surum'].startswith('?') and 'yazılım ' in s:
            ys = sayi(r'yazılım ([\d.]+)', s, str)
            if ys:
                o['surum'] = f"{ys.rstrip('.')} (kaydın başı kesik)"
        elif s.startswith('[açılış] yeniden başlama sebebi'):
            o['sebep'] = s.split(':', 1)[1].strip()
        elif s.startswith('[ota] bu yazılım kablosuz yüklendi'):
            o['ota'] = 'deneme kipinde açıldı'
        elif s.startswith('[ota] yeni yazılım sorunsuz açıldı'):
            o['ota'] = f'kalıcı oldu ({t:.0f}. sn)'
        elif s.startswith('[ota] UYARI'):
            o['ota'] = 'GERİ DÖNÜLDÜ: ' + s
        elif s.startswith('[bellek] setup başında'):
            o['setup_bos'] = sayi(r'boş (\d+) KB', s, int)
        elif s.startswith('[bellek] açılış'):
            o['acilis_min'] = sayi(r'en düşük (\d+) B', s, int)
        elif s.startswith('[durum]'):
            b = sayi(r'bellek (\d+)', s, int)
            p = sayi(r'PSRAM (\d+)', s, int)
            mm = sayi(r'modem \d+ ms, en çok (\d+)', s, int)
            if b and not oturumda:           # boştayken (oturum dışında)
                durum_bellek.append(b)
            if p and not oturumda:
                durum_psram.append(p)
            if mm is not None:
                modem_max.append(mm)
        elif s.startswith('[yığın] en az boş:'):
            for k in ('net', 'mik', 'çal', 'ekran', 'döngü'):
                v = sayi(rf'{k} (\d+) B', s, int)
                if v is not None:
                    yigin_min[k] = min(yigin_min[k], v) if k in yigin_min else v
        elif s.startswith('[ağ] WiFi koptu'):
            wifi_kopma += 1
        elif s.startswith('[açılış] önceki çalışmanın son satırı'):
            o['onceki_son'] = s.split(':', 1)[1].strip()
    o['bellek_ort'] = ortanca(durum_bellek)
    o['psram_ort'] = ortanca(durum_psram)
    o['modem_max'] = max(modem_max) if modem_max else None
    o['modem_p95'] = yuzde(modem_max, 95)
    o['wifi_kopma'] = wifi_kopma
    o['yigin_min'] = yigin_min
    return o


def oturumlara_bol(L):
    oturumlar, cur = [], None
    for t, s in L:
        if s.startswith('[gptlive] bağlanıyor') or (cur is None and s.startswith('[rtc]') and ('yeni bağlantı' in s or 'oturum hazır' in s)):
            cur = {'bas': t, 'satirlar': []}
            oturumlar.append(cur)
        if cur is not None:
            cur['satirlar'].append((t, s))
            if s.startswith('[gptlive] oturum kapandı') or s.startswith('[gptlive] oturum koptu'):
                cur['kapandi'] = t
            if 'kapandi' in cur and t - cur['kapandi'] > 1.0:
                cur = None
    return oturumlar


def kapi_zinciri(kapilar, t_kesme, bosluk=0.30):
    """Kesme anında açık olan (ya da hemen önce biten) kapı aralığından geriye, aradaki boşluk <= bosluk sn
    olan aralıkları birleştirir. Döner: (sesin başladığı an, birleşen aralık sayısı)."""
    # kapı satırı aralık bitince yazılır: [bitis - sure, bitis]
    aday = [k for k in kapilar if k[1] <= t_kesme + 0.25]
    if not aday:
        return None, 0
    bas, bit = aday[-1][0], aday[-1][1]
    if t_kesme - bit > 1.0:            # kesmeden önce kapanmış, uzak bir aralık: bağlı sayma
        return None, 0
    n = 1
    for k in reversed(aday[:-1]):
        if bas - k[1] <= bosluk:
            bas = k[0]
            n += 1
        else:
            break
    return bas, n


def oturum_ozeti(ot):
    L = ot['satirlar']
    o = {'bas': ot['bas']}
    kapilar = []                         # (başlangıç, bitiş, tepe)
    kesmeler, onaylar, devamlar, yankilar = [], [], [], []
    cevap_bitti, konusuyor, soz_sirasi = [], [], []
    erken, gec = [], []
    ilk_ses, gec_ses, nova_dur, ev_agi = [], [], 0, []
    yanki = {'top': [], 'alt': [], 'ust': []}
    ping_max = 0
    sen, etiketler = [], []
    pingler, dokumler = [], []
    mik_tasma = 0
    akislar = []
    rtc = {'durumlar': [], 'akislar': []}
    ekran_st, takilmalar = [], []        # 2.9.29: [ekran] 5 sn'lik satırlar, [ekran] takıldı
    gorevler = []                        # 2.9.30: [görev] satırları (boş0, boş1, {ad: (pay, çekirdek)})
    eski_ilk_ses = any(s.startswith('[gptlive] <- ilk ses') for _, s in L)
    for i, (t, s) in enumerate(L):
        if s.startswith('[gptlive] bağlandı'):
            o['baglanma'] = sayi(r'\((\d+) ms\)', s, int)
        elif s.startswith('[gptlive] oturum kapandı'):
            o['sure'] = sayi(r'(\d+) sn bağlı', s, int)
            o['kapanis'] = sayi(r'kapandı \(([^)]+)\)', s, str)
        elif s.startswith('[gptlive] oturum koptu'):
            o['sure'] = sayi(r'(\d+) sn bağlı', s, int)
            o['kapanis'] = 'koptu' + (' (yazma hatası)' if any('yazma hatası' in x for _, x in L[max(0, i - 3):i]) else '')
        elif s.startswith('[ücret] GPT-Live bugün'):
            o['ucret'] = s
        elif s.startswith('[bellek] oturum:'):
            o['ram_min'] = sayi(r'en düşük (\d+) B', s, int)
        elif s.startswith('[bağ] '):
            if not s.startswith('[bağ] gptlive bağlanıyor'):
                mt = sayi(r'mik taşma (\d+)', s, int)
                if mt is not None:
                    mik_tasma = max(mik_tasma, mt)
            if s.startswith('[bağ] gptlive'):
                p = sayi(r'ping \d+ ms, en çok (\d+)', s, int)
                if p:
                    ping_max = max(ping_max, p)
                p0 = sayi(r'ping (\d+) ms, en çok', s, int)
                if p0 and 'pong' in s and not s.startswith('[bağ] gptlive bağlanıyor'):
                    pingler.append((t, p0))
        elif s.startswith('[akış] cevap #'):
            ak = {
                't': t,
                'no': sayi(r'cevap #(\d+)', s, int),
                'yazi': sayi(r'ilk yazı (\d+) ms', s, int),
                'ses': sayi(r'(?:ilk ses|son sesten ilk ses) (\d+) ms', s, int),
                'hop': sayi(r'(?:hoparlör|hoparlöre) (\d+) ms', s, int),
                'prebuf': sayi(r'ön tampon (\d+) ms', s, int),
                'fark': sayi(r'yazı->ses ([+-]?\d+) ms', s, int),
            }
            akislar.append(ak)
            if not eski_ilk_ses and ak['ses']:              # 2.9.37: ayrı '<- ilk ses' satırı yok
                ilk_ses.append(ak['ses'])
        elif s.startswith('[rtc] '):
            if 'oturum hazır (' in s:
                rtc['hazir'] = {
                    'toplam': sayi(r'\[rtc\]\s+(\d+) ms: oturum hazır', s, int),
                    'teklif': sayi(r'teklif (\d+) ms', s, int),
                    'post': sayi(r'POST (\d+) ms', s, int),
                    'ice_dtls': sayi(r'session\.started (\d+) ms', s, int),
                    'ram_kb': sayi(r'iç RAM boş (\d+) KB', s, int),
                }
            elif s.startswith('[rtc] Opus görevi: yığın '):
                rtc['opus_yigin_yer'] = s.split(':', 1)[1].strip()
            elif s.startswith('[rtc] çözülen ilk paket:'):
                rtc['ilk_cozulen'] = s.split(':', 1)[1].strip()
            elif s.startswith('[rtc] durum akış:') or s.startswith('[rtc] oturum özeti akış:'):
                rtc['akislar'].append({
                    't': t,
                    'ozet': s.startswith('[rtc] oturum özeti akış:'),
                    'gelen_aralik_max': sayi(r'gelen paket aralığı en çok ([\d.]+) ms', s, float),
                    'gelen_gec_n': sayi(r'>60 ms: (\d+)', s, int),
                    'gelen_bek_max': sayi(r'bekleyen en çok (\d+)', s, int),
                    'gidis_ort': sayi(r'giden gecikme ort\. ([\d.]+) ms', s, float),
                    'gidis_max': sayi(r'giden gecikme ort\. [\d.]+ ms, en çok (\d+) ms', s, int),
                    'giden_sesli': sayi(r'\(sesli (\d+),', s, int),
                    'giden_sessiz': sayi(r'sessiz (\d+)\)', s, int),
                })
            elif s.startswith('[rtc] durum: giden ') or s.startswith('[rtc] oturum özeti: giden '):
                rtc['paket'] = {
                    'ozet': s.startswith('[rtc] oturum özeti:'),
                    'giden_pkt': sayi(r'giden (\d+) paket', s, int),
                    'giden_hata': sayi(r'gönderilemeyen (\d+)', s, int),
                    'gelen_pkt': sayi(r'gelen ses (\d+) paket', s, int),
                    'olay': sayi(r'\| olay (\d+)', s, int),
                    'tas_mik': sayi(r'taşan: mikrofon (\d+)', s, int),
                    'tas_gelen': sayi(r'gelen paket (\d+)', s, int),
                    'tas_ses': sayi(r'çözülmüş ses (\d+)', s, int),
                    'tas_olay': sayi(r'çözülmüş ses \d+, olay (\d+)', s, int),
                }
            elif s.startswith('[rtc] durum: Opus kodlama ') or s.startswith('[rtc] oturum özeti: Opus kodlama '):
                rtc['durumlar'].append({
                    't': t,
                    'ozet': s.startswith('[rtc] oturum özeti:'),
                    'kod_ses_ort': sayi(r'sesli ort\. ([\d.]+) ms', s, float),
                    'kod_sifir_ort': sayi(r'sessiz ort\. ([\d.]+) ms', s, float),
                    'kod_max': sayi(r'en çok ([\d.]+) ms \(\d+ kodlandı', s, float),
                    'kod_n': sayi(r'\((\d+) kodlandı', s, int),
                    'onbellek_n': sayi(r'(\d+) sessiz önbellekten', s, int),
                    'coz_ort': sayi(r'çözme ort\. ([\d.]+) ms', s, float),
                    'coz_max': sayi(r'çözme ort\. [\d.]+ ms, en çok ([\d.]+) ms', s, float),
                    'coz_hata': sayi(r'hata (\d+)\)', s, int),
                    'cpu': sayi(r'işlemci payı son \d+ sn\'de %(\d+)', s, int),
                    'cpu_kod': sayi(r'işlemci payı son \d+ sn\'de kod %(\d+)', s, int),
                    'cpu_coz': sayi(r'kod %\d+[^,]*, çöz %(\d+)', s, int),
                    'mola': sayi(r'mola (\d+)', s, int),
                    'geride': sayi(r'kuyrukta en çok (\d+) çerçeve', s, int),
                    'yigin_yer': sayi(r'Opus yığını \(([^)]+)\)', s, str),
                    'yigin_bos': sayi(r'en az (\d+) B boş', s, int),
                    'coz_yigin_bos': sayi(r'en az \d+ B boş, çöz (\d+) B', s, int),
                    'ic_ram_kb': sayi(r'iç RAM boş (\d+) KB', s, int),
                    'peer_psram': sayi(r'esp_peer PSRAM\'den (\d+) ayırma', s, int),
                    'peer_ic': sayi(r'iç RAM\'e düşen (\d+)', s, int),
                })
        elif s.startswith('[kapı] Nova konuşurken modele ses gitti'):
            d = sayi(r'gitti: (\d+) ms', s, int) / 1000
            kapilar.append((t - d, t, sayi(r'tepe (\d+)', s, int)))
        elif s.startswith('[nova]  söz kesildi (araya girdin'):
            kesmeler.append({'t': t, 'soz': sayi(r'girdin: "([^"]*)"', s, str),
                             'atilan': sayi(r'tamponda (\d+) ms ses (?:atıldı|sönümlendi)', s, int),
                             'sayac': sayi(r'hızlı kesme sayacı en çok (\d+) ms', s, int)})
        elif s.startswith('[nova]  söz kesildi (hızlı kesme'):
            hms = sayi(r'hızlı kesme: (\d+) ms', s, int)
            kesmeler.append({'t': t, 'soz': f'(hızlı {hms}ms)' if hms is not None else '(hızlı)',
                             'hizli': True,
                             'atilan': sayi(r'tamponda (\d+) ms ses (?:atıldı|sönümlendi)', s, int)})
        elif s.startswith('[nova]  söz kesildi (buton'):
            kesmeler.append({'t': t, 'soz': '(buton)', 'atilan': None})
        elif s.startswith('[nova]  onay sesi'):
            onaylar.append((t, sayi(r'kesilmedi: "([^"]*)"', s, str)))
        elif s.startswith('[nova]  söz Nova\'nın cevabının ilk anlarında'):
            devamlar.append((t, sayi(r'\(kesilmez\): "([^"]*)"', s, str)))
        elif s.startswith('[nova]  kendi sesi yazıya döküldü'):
            yankilar.append(t)
        elif s.startswith('[nova]  üst üste konuşma'):
            x = sayi(r'geldikten (\d+) ms', s, int)
            for k in reversed(kesmeler):
                if 'sustu' not in k and t - k['t'] < 8:
                    k['sustu'] = x
                    k['devam'] = 'devam etti' in s
                    break
        elif s.startswith('[nova]  cevap bitti'):
            cevap_bitti.append((t, sayi(r'bitti: ([\d.]+) sn ses', s, float)))
        elif s.startswith('[ekran] konuşuyor'):
            konusuyor.append(t)
        elif s.startswith('[görev] son'):
            b0, b1 = sayi(r'ç0 boş %(\d+)', s, int), sayi(r'ç1 boş %(\d+)', s, int)
            g = {m.group(1): (float(m.group(2)), m.group(3)) for m in re.finditer(r' (\S+) (\d+\.\d)\((ç0|ç1|-)\)', s)}
            gorevler.append((b0, b1, g))
        elif s.startswith('[ekran] takıldı'):
            takilmalar.append((t, sayi(r'takıldı: (\d+) ms', s, int)))
        elif s.startswith('[ekran] çizim '):
            ekran_st.append({'fps': sayi(r'([\d.]+) kare/sn', s, float), 'ciz': sayi(r'^\[ekran\] çizim ([\d.]+) ms', s, float),
                             'gonder': sayi(r'gönderim ([\d.]+) ms', s, float), 'sekil': sayi(r'şekil ([\d.]+)', s, float),
                             'yazi': sayi(r'yazı ([\d.]+) ms', s, float), 'pencere': sayi(r'(\d+) pencere/kare', s, int),
                             'serit': sayi(r'şerit önbellekten %(\d+)', s, int),
                             'ara': sayi(r'en uzun kare arası (\d+) ms', s, int), 'takilma': sayi(r'takılma (\d+)', s, int)})
        elif s.startswith('[gptlive] <- söz sırası'):
            soz_sirasi.append(t)
            if 'bitmeden' in s:
                erken.append(sayi(r'bitmeden (\d+) ms', s, int))
            else:
                gec.append(sayi(r'bitiminden (\d+) ms', s, int))
        elif s.startswith('[gptlive] <- ilk ses'):
            ilk_ses.append(sayi(r'~(\d+) ms', s, int))
        elif s.startswith('[ses] ses geç geldi'):
            gec_ses.append(sayi(r'akışta (\d+) ms', s, int))
        elif s.startswith('[ses] Nova cümlenin ortasında duraksadı'):
            nova_dur += 1
        elif s.startswith('[ağ] ev ağı yavaş'):
            ev_agi.append(sayi(r'en çok (\d+) ms', s, int))
        elif s.startswith('[yankı] yankı') and 'Nova konuşurken' in s:
            for k, r in (('top', r'\(bastırma (-?\d+) dB\)'), ('alt', r'1 kHz altı (-?\d+) dB'), ('ust', r'üstü (-?\d+) dB')):
                v = sayi(r, s, int)
                if v is not None:
                    yanki[k].append(v)
        elif s.startswith('[sen]'):
            sen.append((t, s[5:].strip()))
        elif s.startswith('[döküm] ses etiketi'):
            etiketler.append((t, sayi(r'etiketi: \[([^\]]*)\]', s, str)))
        elif s.startswith('[kesme] kesme anına göre'):
            for k in reversed(kesmeler):
                if t - k['t'] < 0.5 and 'cizgi' not in k:
                    k['cizgi'] = {'ses': sayi(r'başladı -(\d+) ms', s, int), 'net': sayi(r'net söz -(\d+) ms', s, int),
                                  'yazi': sayi(r'ilk yazı -(\d+) ms', s, int), 'dokum': sayi(r'dökümü (\d+) ms', s, int)}
                    break
        elif s.startswith('[ölçüm] döküm gecikmesi'):
            o['dokum'] = s.split(':', 1)[1].strip()
        elif s.startswith('[ölçüm] döküm değerleri'):
            dokumler += [(t, int(x)) for x in s.split(':', 1)[1].split()]

    # Araya girme zinciri: sesin modele gitmeye başlaması -> kesme
    for k in kesmeler:
        bas, n = kapi_zinciri(kapilar, k['t'])
        k['bas'] = bas
        k['gecikme'] = None if bas is None else (k['t'] - bas) * 1000
        k['aralik'] = n
        c = k.get('cizgi')
        if c and c['ses'] is not None:          # 2.9.19+: cihazın kendi ölçümü
            k['gecikme'] = c['ses']
        k['onay_once'] = any(0 <= k['t'] - t < 3 for t, _ in onaylar)

    # Bölünen cevap: "cevap bitti"den sonra 1 sn içinde yeniden "konuşuyor", arada modelin yeni söz sırası yok
    bolunen = []
    for t, sure in cevap_bitti:
        sonraki = [x for x in konusuyor if t < x <= t + 1.0]
        if sonraki and not any(t - 0.3 < x <= sonraki[0] for x in soz_sirasi):
            bolunen.append((t, sure, sonraki[0] - t))
    devam_bolunen = [d for d in devamlar if any(0 < d[0] - b[0] - b[2] < 1.6 for b in bolunen)]

    # Sözsüz kapı aralıkları: >= 1 sn, ±1.5 sn içinde ne kesme ne [sen] ne onay ne devam
    olay_t = [k['t'] for k in kesmeler] + [t for t, _ in onaylar] + [t for t, _ in devamlar] + [t for t, _ in sen]
    sozsuz = [kp for kp in kapilar if kp[1] - kp[0] >= 1.0 and not any(kp[0] - 0.5 <= x <= kp[1] + 1.5 for x in olay_t)]
    sozsuz = [(a, b, p, ', '.join(sorted({e for te, e in etiketler if a - 0.5 <= te <= b + 2.0})))
              for a, b, p in sozsuz]

    o.update(kapilar=kapilar, kesmeler=kesmeler, onaylar=onaylar, devamlar=devamlar, yankilar=yankilar,
             cevap=len(cevap_bitti), bolunen=bolunen, devam_bolunen=devam_bolunen, erken=erken, gec=gec,
             ilk_ses=ilk_ses, gec_ses=gec_ses, nova_dur=nova_dur, ev_agi=ev_agi, ping_max=ping_max,
             yanki=yanki, sozsuz=sozsuz, etiketler=etiketler, pingler=pingler, dokumler=dokumler,
             mik_tasma=mik_tasma, akislar=akislar, rtc=rtc, ekran_st=ekran_st, takilmalar=takilmalar,
             gorevler=gorevler)
    return o


def yaz_acilis(o):
    kim = ('ESP-IDF / WebRTC' if o.get('rtc') else 'ESP-IDF / WebSocket') if o['idf'] else (
        'derleme bilinmiyor' if o['surum'].startswith('?') else 'Arduino IDE')
    print(f"== {o['surum']} ({kim}) | {o['sure'] / 60:.1f} dk | yeniden başlama: {o['sebep']}"
          + (f" | yükleme: {o['ota']}" if o['ota'] else ''))
    if o.get('rtc_bilgi'):
        print(f"   WebRTC: {o['rtc_bilgi']}")
    if 'onceki_son' in o:
        print(f"   önceki çalışmanın son satırı: {o['onceki_son']}")
    print(f"   iç RAM: setup başında boş {o.get('setup_bos', '-')} KB, açılışta en düşük {o.get('acilis_min', '-')} B, "
          f"boştayken ortanca {sf(o['bellek_ort'])} B | PSRAM boş ortanca {sf(o['psram_ort'])} B")
    if o.get('yigin_min'):
        ym = ', '.join(f"{k} {v} B" for k, v in o['yigin_min'].items())
        print(f"   görev yığını en az boş: {ym}")
    if o['modem_max'] is not None:
        print(f"   ev ağı: modem pingi 30 sn'lik en çoklarda %95'lik {o['modem_p95']} ms, en kötü {o['modem_max']} ms"
              f" | WiFi kopması {o['wifi_kopma']}")


def yaz_oturum(o, ayrinti):
    print(f"\n   -- oturum {o['bas']:.0f}. sn: {o.get('sure', '?')} sn, kapanış {o.get('kapanis', '?')}, "
          f"bağlanma {ms(o.get('baglanma'))}, iç RAM en düşük {o.get('ram_min', '-')} B")
    print(f"      cevap {o['cevap']} | model söz bitmeden başladı {len(o['erken'])}, sonra başladı {len(o['gec'])} "
          f"(ortanca {ms(ortanca(o['gec']))}) | kullanıcının son sesinden Nova'nın ilk sesine ortanca {ms(ortanca(o['ilk_ses']))}")
    if o['akislar']:
        yz = [a['yazi'] for a in o['akislar'] if a['yazi'] is not None]
        ss = [a['ses'] for a in o['akislar'] if a['ses'] is not None]
        hp = [a['hop'] for a in o['akislar'] if a['hop'] is not None]
        pb = [a['prebuf'] for a in o['akislar'] if a['prebuf'] is not None]
        print(f"      akış kırılımı ({len(o['akislar'])} cevap, ortanca): son sesten ilk yazı {ms(ortanca(yz))}, "
              f"ilk ses {ms(ortanca(ss))}, hoparlör {ms(ortanca(hp))} (ön tampon {ms(ortanca(pb))})")
    K = o['kesmeler']
    g = [k['gecikme'] for k in K if k['gecikme'] is not None]
    print(f"      araya girme: {len(K)} kesme | sesin başlamasından kesmeye ortanca {ms(ortanca(g))}, "
          f"%90'lık {ms(yuzde(g, 90))}, en çok {ms(max(g) if g else None)} | kesmede atılan tampon ortanca "
          f"{ms(ortanca([k['atilan'] for k in K if k['atilan'] is not None]))}")
    hz = [k for k in K if k.get('hizli')]
    sy = [k['sayac'] for k in K if k.get('sayac') is not None]
    if hz or sy:
        print(f"      hızlı kesme: {len(hz)} kez | dökümle kesilenlerde sayacın en yükseği ortanca {ms(ortanca(sy))}, "
              f"en çok {ms(max(sy) if sy else None)} ({len(sy)} kesme)")
    s = [k['sustu'] for k in K if 'sustu' in k]
    dv = [k for k in K if k.get('devam')]
    print(f"      model kesmeden sonra ortanca {ms(ortanca(s))} içinde sustu; {len(dv)} kez sözüne devam etti "
          f"(cihaz yine de sesi attı) | onay sesi (kesilmedi) {len(o['onaylar'])} | yankı {len(o['yankilar'])}")
    print(f"      önceki sözün devamı sayılan (kesilmeyen) {len(o['devamlar'])}; bunların {len(o['devam_bolunen'])}'ü "
          f"bölünen bir cevabın hemen ardından | bölünen cevap (cevap bitti, 1 sn içinde aynı cevap sürdü) {len(o['bolunen'])}")
    etk = [x for x in o['sozsuz'] if x[3]]
    print(f"      sözsüz kapı aralığı (>=1 sn, yazı yok: gülme / gürültü / yankı?) {len(o['sozsuz'])}"
          + (f", toplam {sum(b - a for a, b, _, _ in o['sozsuz']):.1f} sn" if o['sozsuz'] else '')
          + (f"; {len(etk)}'inde döküm etiketi var" if etk else '')
          + (f" | döküm etiketleri {len(o['etiketler'])}" if o['etiketler'] else ''))
    if 'dokum' in o:
        print(f"      döküm gecikmesi: {o['dokum']}")
    y = o['yanki']
    if y['top']:
        print(f"      yankı silme (Nova konuşurken, 5 sn'lik): bastırma ortanca {ortanca(y['top'])} dB "
              f"(en kötü {min(y['top'])}) | 1 kHz altı {ortanca(y['alt'])} dB, üstü {ortanca(y['ust'])} dB (en kötü {min(y['ust'])})")
    print(f"      ağ: ses geç geldi {len(o['gec_ses'])}" + (f" (en uzun akış boşluğu {max(o['gec_ses'])} ms)" if o['gec_ses'] else '')
          + f" | sunucu pingi en çok {o['ping_max']} ms | ev ağı yavaş uyarısı {len(o['ev_agi'])} | Nova duraksaması (model) {o['nova_dur']}"
          + (f" | mik taşma {o['mik_tasma']}" if o['mik_tasma'] else ''))
    E = o.get('ekran_st') or []
    if E:
        def ort(k):
            xs = [e[k] for e in E if e.get(k) is not None]
            return round(ortanca(xs), 1) if xs else None
        aralar = [e['ara'] for e in E if e.get('ara') is not None]
        tk = sum(e['takilma'] or 0 for e in E)
        TK = o.get('takilmalar') or []
        print(f"      ekran: {ort('fps')} kare/sn ortanca (en düşük {min(e['fps'] for e in E if e.get('fps') is not None)}) | "
              f"çizim ortanca {ort('ciz')} ms (şekil {ort('sekil')}, yazı {ort('yazi')}), gönderim {ort('gonder')} ms, "
              f"{ort('pencere')} pencere/kare" + (f", yazı şeridi önbellekten %{ort('serit')}" if ort('serit') is not None else '')
              + (f" | en uzun kare arası {max(aralar)} ms, takılma {tk}" if aralar else '')
              + (f" | 300 ms'yi aşan {len(TK)} (en uzun {max(x for _, x in TK if x is not None)} ms)" if TK else ''))
    G = o.get('gorevler') or []
    if G:
        b0 = [x[0] for x in G if x[0] is not None]
        b1 = [x[1] for x in G if x[1] is not None]
        top = {}
        for _, _, g in G:
            for ad, (pay, c) in g.items():
                top.setdefault((ad, c), []).append(pay)
        ort_g = sorted(((sum(v) / len(G), ad, c) for (ad, c), v in top.items()), reverse=True)[:8]
        print(f"      işlemci (10 sn'lik, {len(G)} satır): ç0 boş ortanca %{ortanca(b0)} (en az %{min(b0) if b0 else '-'}), "
              f"ç1 boş ortanca %{ortanca(b1)} (en az %{min(b1) if b1 else '-'}) | ortalama: "
              + ', '.join(f"{ad} %{p:.1f}({c})" for p, ad, c in ort_g))
    R = o.get('rtc') or {}
    if R:
        hz = R.get('hazir')
        if hz:
            print(f"      webrtc kurulum: toplam {ms(hz['toplam'])} (teklif {ms(hz['teklif'])}, POST {ms(hz['post'])}, "
                  f"ICE+DTLS+kanal+started {ms(hz['ice_dtls'])}; iç RAM {hz['ram_kb']} KB)"
                  + (f" | {R['opus_yigin_yer']}" if R.get('opus_yigin_yer') else ''))
        if R.get('ilk_cozulen'):
            print(f"      webrtc ilk ses paketi: {R['ilk_cozulen']}")
        ds = R.get('durumlar') or []
        if ds:
            son = ds[-1]
            cpus = [d['cpu'] for d in ds if d['cpu'] is not None]
            cpuk = [d['cpu_kod'] for d in ds if d.get('cpu_kod') is not None]
            cpuc = [d['cpu_coz'] for d in ds if d.get('cpu_coz') is not None]
            kods = [d['kod_ses_ort'] for d in ds if d['kod_ses_ort'] is not None]
            cozs = [d['coz_ort'] for d in ds if d['coz_ort'] is not None]
            rams = [d['ic_ram_kb'] for d in ds if d['ic_ram_kb'] is not None]
            cpu_str = (f"CPU kod ort. %{st.mean(cpuk):.0f} (ç0), çöz %{st.mean(cpuc):.0f} (ç1)"
                       if cpuk and cpuc else (f"CPU ort. %{st.mean(cpus):.0f} (max %{max(cpus)})" if cpus else "CPU -"))
            coz_yig = f", çöz {son['coz_yigin_bos']} B" if son.get('coz_yigin_bos') is not None else ""
            onb = f", önbellek {son['onbellek_n']}" if son.get('onbellek_n') is not None else ""
            print(f"      webrtc opus ({son['yigin_yer'] or '?'}, en az {son['yigin_bos']} B boş{coz_yig}): "
                  f"kodlama sesli {son['kod_ses_ort']:.1f} ms (oturum ort. {st.mean(kods):.1f}, max {max(d['kod_max'] or 0 for d in ds):.1f}{onb}), "
                  f"çözme {son['coz_ort']:.2f} ms (ort. {st.mean(cozs):.2f}, max {max(d['coz_max'] or 0 for d in ds):.1f}) | "
                  f"{cpu_str}, mola {son['mola']}, kuyruk max {max(d['geride'] or 0 for d in ds)} | "
                  f"iç RAM min {min(rams) if rams else '-'} KB"
                  + (f", esp_peer PSRAM {son['peer_psram']} (iç {son['peer_ic']})" if son['peer_psram'] is not None else ''))
        pk = R.get('paket')
        if pk:
            print(f"      webrtc paketler: giden {pk['giden_pkt']} (hata {pk['giden_hata']}), gelen {pk['gelen_pkt']}, olay {pk['olay']} | "
                  f"taşan mik={pk['tas_mik']} gelen={pk['tas_gelen']} ses={pk['tas_ses']} olay={pk['tas_olay']}")
        aks = R.get('akislar') or []
        if aks:
            sona = aks[-1]
            print(f"      webrtc akış: gelen max aralık {max(a['gelen_aralik_max'] or 0 for a in aks):.0f} ms "
                  f"(>60 ms: {sona['gelen_gec_n']}, bekleyen max {max(a['gelen_bek_max'] or 0 for a in aks)}) | "
                  f"giden gecikme ort. {sona['gidis_ort']:.1f} ms (max {max(a['gidis_max'] or 0 for a in aks)} ms; "
                  f"sesli {sona['giden_sesli']}, sessiz {sona['giden_sessiz']})")
    if 'ucret' in o:
        print(f"      {o['ucret']}")
    if ayrinti and o['akislar']:
        print("      akış kırılımı (cevap # | ilk yazı | ilk ses | hoparlör | ön tampon | yazı->ses):")
        for a in o['akislar']:
            fark = '-' if a['fark'] is None else f"{a['fark']:+d} ms"
            print(f"        #{a['no'] or '?':<3} @ {a['t']:7.2f} | {ms(a['yazi']):>8} | {ms(a['ses']):>8} | {ms(a['hop']):>8} | {ms(a['prebuf']):>8} | {fark:>8}")
    if ayrinti and K:
        print("      kesmeler (an | sesin başlamasından kesmeye | net söz | döküm | söz | atılan | model sustu):")
        for k in K:
            c = k.get('cizgi') or {}
            print(f"        {k['t']:7.2f} | {ms(k['gecikme']):>8} | {ms(c.get('net')):>8} | {ms(c.get('dokum')):>8} | {k['soz']!r:22} | "
                  f"{ms(k['atilan']):>7} | {ms(k.get('sustu'))}{' (devam etti)' if k.get('devam') else ''}"
                  f"{' | önce onay sesi' if k['onay_once'] else ''}")
    if ayrinti and o['sozsuz']:
        print("      sözsüz kapı aralıkları: " + ', '.join(f"{a:.1f}-{b:.1f} sn (tepe {p}{', ' + e if e else ''})" for a, b, p, e in o['sozsuz']))
    if ayrinti and o['bolunen']:
        print("      bölünen cevaplar (cevap bitti anı, o ana kadarki ses): " + ', '.join(f"{t:.1f} ({s} sn)" for t, s, _ in o['bolunen']))


def olcu_topla(oturumlar):
    """Oturum özetlerinden eğri verisi: (ölçü adı, an, değer ms) listesi."""
    r = []
    for o in oturumlar:
        r += [('kesme_gecikmesi', k['t'], k['gecikme']) for k in o['kesmeler'] if k['gecikme'] is not None]
        r += [('model_sustu', k['t'], k['sustu']) for k in o['kesmeler'] if 'sustu' in k]
        r += [('ilk_ses', None, x) for x in o['ilk_ses'] if x is not None]
        r += [('akis_hoparlor', a['t'], a['hop']) for a in o['akislar'] if a['hop'] is not None]
        r += [('sunucu_pingi', t, x) for t, x in o['pingler']]
        r += [('ses_gec_geldi_boslugu', None, x) for x in o['gec_ses'] if x is not None]
        d = [x for _, x in o['dokumler']]
        if not d:                                   # 2.9.19'un ilk sürümü: yalnızca kesmelerdeki döküm
            d = [k['cizgi']['dokum'] for k in o['kesmeler'] if k.get('cizgi') and k['cizgi'].get('dokum')]
        r += [('dokum', None, x) for x in d]
    return r


GRAFIKLER = [  # (ölçü, başlık, x ekseni)
    ('kesme_gecikmesi', 'Araya girme: sesin başlamasından Nova\'nın kesilmesine', 'süre (sn)'),
    ('ilk_ses', 'Cevap: kullanıcının son sesinden Nova\'nın ilk sesine', 'süre (sn)'),
    ('dokum', 'Döküm: sözün başlamasından ilk kelimenin yazısına', 'süre (sn)'),
    ('sunucu_pingi', 'Sunucu pingi (oturumda 5 sn\'de bir)', 'süre (sn)'),
]
RENK = ['#257de0', '#f47230', '#00b894', '#f2a600', '#ee7fac', '#008a17', '#6a4ce2', '#ec4647']   # sabit sıra


def grafik_ciz(veri, klasor):
    try:
        import matplotlib
        matplotlib.use('Agg')
        import matplotlib.pyplot as plt
    except ImportError:
        print('grafik için matplotlib gerekli: pip install matplotlib')
        return
    import os
    os.makedirs(klasor, exist_ok=True)
    for olcu, baslik, xad in GRAFIKLER:
        seriler = [(et, sorted(v / 1000 for o, _, v in olc if o == olcu)) for et, olc in veri]
        seriler = [(et, xs) for et, xs in seriler if xs]
        if not seriler:
            continue
        fig, ax = plt.subplots(figsize=(7.2, 4.2), dpi=150)
        fig.patch.set_facecolor('#ffffff')
        for i, (et, xs) in enumerate(seriler[:8]):
            ys = [100 * (j + 1) / len(xs) for j in range(len(xs))]
            r = RENK[i]
            ax.step([0] + xs, [0] + ys, where='post', color=r, linewidth=2, label=f'{et} (n={len(xs)})')
            med = xs[len(xs) // 2]
            ax.plot([med], [50], 'o', color=r, markersize=6, markeredgecolor='#ffffff', markeredgewidth=1.5, zorder=3)
            if len(seriler) <= 4:
                ax.annotate((f'{et}: ' if len(seriler) >= 2 else '') + f'ortanca {med:.2f} sn', (med, 50), xytext=(6, -14 - 12 * i), textcoords='offset points',
                            fontsize=8, color='#191919')
        ax.set_title(baslik, fontsize=11, color='#191919', loc='left')
        ax.set_xlabel(xad, fontsize=9, color='#666666')
        ax.set_ylabel('bu süreden kısa olanlar (%)', fontsize=9, color='#666666')
        ax.set_ylim(0, 101)
        ax.set_xlim(left=0)
        ax.grid(True, color='#e6e6e6', linewidth=0.8)
        for k in ('top', 'right'):
            ax.spines[k].set_visible(False)
        for k in ('left', 'bottom'):
            ax.spines[k].set_color('#bdbdbd')
        ax.tick_params(colors='#666666', labelsize=8)
        if len(seriler) >= 2:
            ax.legend(frameon=False, fontsize=8, loc='lower right')
        fig.tight_layout()
        yol = os.path.join(klasor, olcu + '.png')
        fig.savefig(yol)
        plt.close(fig)
        print('grafik:', yol)


def arg(ad):
    if ad in sys.argv:
        i = sys.argv.index(ad)
        return sys.argv[i + 1] if i + 1 < len(sys.argv) else None
    return None


def main():
    dosyalar = []
    atla = False
    for i, a in enumerate(sys.argv[1:], 1):
        if atla:
            atla = False
            continue
        if a in ('--etiket', '--csv', '--grafik'):
            atla = True
            continue
        if not a.startswith('--'):
            dosyalar.append(a)
    if not dosyalar:
        print(__doc__ or 'kullanım: kayit_analiz.py <kayıt.txt> [--ayrinti] [--etiket a,b] [--csv klasör] [--grafik klasör]')
        return
    ayrinti = '--ayrinti' in sys.argv
    etiketler = (arg('--etiket') or '').split(',') if arg('--etiket') else []
    veri = []
    for n, yol in enumerate(dosyalar):
        et = etiketler[n].strip() if n < len(etiketler) and etiketler[n].strip() else yol.rsplit('/', 1)[-1].rsplit('\\', 1)[-1]
        if len(dosyalar) > 1:
            print(f'######## {et}')
        with open(yol, encoding='utf-8', errors='replace') as f:
            acilislar = acilislara_bol(f.readlines())
        oturumlar = []
        for a in acilislar:
            o = acilis_ozeti(a)
            yaz_acilis(o)
            for ot in oturumlara_bol(a['satirlar']):
                oo = oturum_ozeti(ot)
                yaz_oturum(oo, ayrinti)
                oturumlar.append(oo)
            print()
        veri.append((et, olcu_topla(oturumlar), yol))
    if arg('--csv'):
        import os, csv
        os.makedirs(arg('--csv'), exist_ok=True)
        yol = os.path.join(arg('--csv'), 'olcumler.csv')
        with open(yol, 'w', newline='', encoding='utf-8-sig') as f:
            w = csv.writer(f, delimiter=';')
            w.writerow(['etiket', 'dosya', 'olcu', 'an_sn', 'deger_ms'])
            for et, olc, dy in veri:
                for o, t, v in olc:
                    w.writerow([et, dy, o, '' if t is None else f'{t:.2f}', int(round(v))])
        print('csv:', yol)
    if arg('--grafik'):
        grafik_ciz([(et, olc) for et, olc, _ in veri], arg('--grafik'))


if __name__ == '__main__':
    main()
