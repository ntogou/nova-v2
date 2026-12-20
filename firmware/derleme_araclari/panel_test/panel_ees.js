// Panelin EES475 TEST kartını (2.9.34) sahte bir Nova ile dener: durum gösterimi, ayar komutları (/say "/ees ..."),
// başlat/durdur, cümle yükleme (/ees475/yukle, dosya başına bir istek). Kullanım: node panel_ees.js ../../nova_tools/panel.html
const fs = require('fs');
const { JSDOM } = require('jsdom');
const html = fs.readFileSync(process.argv[2], 'utf8');

const ees = { aktif: false, kip: 'kapalı', yol: 'hepsi', ayarYol: 'hepsi', kosul: 'ref', cumleN: 10, ilk: 1, cumle: 1, biten: 0, toplam: 0,
  yuklu: 18, maske: (1 << 18) - 1, bicim: 'pcm24', opusBit: 32, opusKar: 0, ag: 'ev', ssid: 'EvAgi', kayitSatir: 3, kayitKB: 1,
  kayitKapKB: 220, bilgi: 'Hazır.' };
const istekler = [], komutlar = [], yuklenen = [];

function cevap(body, ok = true) {
  return Promise.resolve({ ok, status: ok ? 200 : 400, text: () => Promise.resolve(body), json: () => Promise.resolve(JSON.parse(body)),
    arrayBuffer: () => Promise.resolve(new ArrayBuffer(0)), headers: { get: () => null } });
}
function sahteFetch(url, opt) {
  const u = new URL(url, 'http://nova.local');
  istekler.push(u.pathname);
  if (u.pathname === '/durum')
    return cevap(JSON.stringify({ v: '2.9.34-idf-rtc', durum: ees.aktif ? 'dinliyor' : 'uyku', sesTonu: 'marin', sesler: ['marin'], hiz: 1,
      enerji: 1, ses: 50, parlak: 50, uyan: 2, araya: false, notlar: [], zaman: [], ucret: {}, cihaz: {}, pil: 80, pilV: 4, rssi: -50, ees }));
  if (u.pathname === '/log') return cevap('');
  if (u.pathname === '/say') {
    const t = u.searchParams.get('t');
    komutlar.push(t);
    const [, k, a1, a2] = t.split(' ');
    if (k === 'yol') ees.ayarYol = a1;
    if (k === 'opus') { ees.opusBit = +a1; ees.opusKar = +a2; }
    if (k === 'kosul') ees.kosul = a1;
    if (k === 'cumle') ees.cumleN = +a1;
    if (k === 'bicim') ees.bicim = a1;
    if (k === 'baslat') { ees.aktif = true; ees.kip = 'cümle gidiyor'; ees.yol = 'ws_pcm_24k'; ees.toplam = 40; }
    if (k === 'durdur') { ees.aktif = false; ees.kip = 'kapalı'; }
    return cevap('ok');
  }
  if (u.pathname === '/ees475/yukle') {
    const f = opt.body.get('wav');
    yuklenen.push(f.name);
    return cevap(f.name.startsWith('s20') ? 'HATA: deneme hatası' : 'tamam: ' + f.name, !f.name.startsWith('s20'));
  }
  return cevap('');
}

const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true,
  beforeParse(w) { w.fetch = sahteFetch; w.TextDecoder = require('util').TextDecoder; w.confirm = () => true; } });
const w = dom.window, $ = id => w.document.getElementById(id);
const bekle = ms => new Promise(r => setTimeout(r, ms));
let hata = 0;
const CHECK = (c, m) => { if (!c) { hata++; console.log('  !! ' + m); } };
w.addEventListener('error', e => { hata++; console.log('  !! sayfa hatası: ' + e.message); });

(async () => {
  await bekle(500);
  CHECK($('eesY').children[4].classList.contains('on'), '"Dördü" seçili görünmüyor');
  CHECK($('eesU').textContent.startsWith('18 / 20 yüklü') && $('eesU').textContent.includes('s19 s20'), 'yüklü sayısı: ' + $('eesU').textContent);
  CHECK($('eesR').textContent === '3 satır · 1 / 220 KB', 'kayıt: ' + $('eesR').textContent);
  CHECK($('eesC').options.length === 21 && $('eesC').value === 'ref', 'koşul listesi');
  CHECK($('eesN').value === '10' && $('eesOb').value === '32' && $('eesOk').value === '0', 'seçimler');
  CHECK($('eesB').disabled === false && $('eesD').disabled === true, 'düğme durumları (boşta)');

  $('eesY').children[2].click(); await bekle(900);
  CHECK(komutlar.includes('/ees yol ws_g711_8k') && $('eesY').children[2].classList.contains('on'), 'yol komutu');
  $('eesOb').value = '12'; $('eesOb').dispatchEvent(new w.Event('change'));
  $('eesOk').value = '5'; $('eesOk').dispatchEvent(new w.Event('change')); await bekle(300);
  CHECK(komutlar.includes('/ees opus 12 5'), 'opus komutu: ' + komutlar.join(' | '));
  $('eesC').value = 'loss_3p'; $('eesC').dispatchEvent(new w.Event('change'));
  $('eesN').value = '4'; $('eesN').dispatchEvent(new w.Event('change')); await bekle(300);
  CHECK(komutlar.includes('/ees kosul loss_3p') && komutlar.includes('/ees cumle 4'), 'koşul / cümle komutları');
  $('eesBc').children[2].click(); await bekle(300);
  CHECK(komutlar.includes('/ees bicim g711'), 'biçim komutu');

  // Yükleme: yalnızca sNN_*_16k.wav, sırayla, dosya başına bir istek
  const F = $('eesF');
  const dosyalar = ['s02_kisi_16k.wav', 's01_kisi_16k.wav', 's01_kisi_8k.wav', 'notlar.txt', 's20_kisi_16k.wav'].map(n => new w.File(['RIFF'], n));
  Object.defineProperty(F, 'files', { value: dosyalar, configurable: true });
  F.dispatchEvent(new w.Event('change')); await bekle(500);
  CHECK(yuklenen.join(',') === 's01_kisi_16k.wav,s02_kisi_16k.wav,s20_kisi_16k.wav', 'yüklenen: ' + yuklenen.join(','));
  CHECK($('bildir').textContent.startsWith('2 / 3 cümle yüklendi') && $('bildir').textContent.includes('deneme hatası'), 'yükleme bildirimi: ' + $('bildir').textContent);

  $('eesB').click(); await bekle(900);
  CHECK(komutlar.includes('/ees baslat'), 'başlat');
  CHECK($('eesD').disabled === false && $('eesB').disabled === true && $('eesY').children[0].disabled, 'düğme durumları (test sürerken)');
  CHECK($('eesS').textContent.startsWith('ws_pcm_24k · loss_3p'), 'ilerleme: ' + $('eesS').textContent);
  $('eesD').click(); await bekle(900);
  CHECK(komutlar.includes('/ees durdur') && !$('eesB').disabled, 'durdur');
  console.log('komutlar:', komutlar.join(' | '));
  console.log('SONUC: ' + (hata ? 'BASARISIZ (' + hata + ')' : 'GECTI'));
  process.exit(hata ? 1 : 0);
})();
