// Panelin TEŞHİS kartını sahte bir Nova ile dener (2.9.6): kayıt düğmesi, indirme, NLP, hava kartı.
const fs = require('fs');
const { JSDOM } = require('jsdom');
const html = fs.readFileSync(process.argv[2], 'utf8');
let kayit = false, araya = true, nlp = 'normal', donuk = false;
const istekler = [];
function cevap(body, ok = true) {
  return Promise.resolve({ ok, status: ok ? 200 : 500, text: () => Promise.resolve(body), json: () => Promise.resolve(JSON.parse(body)), arrayBuffer: () => Promise.resolve(new ArrayBuffer(0)), headers: { get: () => null } });
}
const HAVA = 'Hava durumu (Ankara, saat 15:30 itibarıyla): şu an 17°C (hissedilen 16), çoğunlukla açık, nem %55, rüzgâr 8 km/sa. Bugün: 10–18°C, en kötü hâli kapalı. Yarın: 11–19°C, en kötü hâli yağmurlu, yağış ihtimali %70. (Günlük durum o günün en kötü hâli, bütün gün öyle demek değil; şimdiki hava "şu an" kısmında.)';
function sahteFetch(url) {
  const u = new URL(url, 'http://nova.local');
  istekler.push(u.pathname + (u.search || ''));
  if (u.pathname === '/durum')
    return cevap(JSON.stringify({ v: '2.9.6', durum: 'uyku', sesTonu: 'marin', sesler: ['marin'], hiz: 1, enerji: 1, ses: 50, parlak: 50, uyan: 2,
      araya, kayit, kayitDonuk: donuk, kayitSn: 15, nlp, hava: HAVA, notlar: [], zaman: [], ucret: {}, cihaz: {}, pil: 80, pilV: 4, rssi: -50 }));
  if (u.pathname === '/cmd') { const c = u.searchParams.get('c'); if (c === 'K') kayit = !kayit; if (c === 'E') nlp = nlp === 'normal' ? 'güçlü' : 'normal'; return cevap('ok'); }
  return cevap('');
}
const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true, url: 'http://nova.local/',
  beforeParse(w) { w.fetch = sahteFetch; w.TextDecoder = require('util').TextDecoder; } });
const w = dom.window, $ = id => w.document.getElementById(id);
let gidilen = null;
dom.virtualConsole.on('jsdomError', e => { if (/navigation/i.test(e.message)) gidilen = 'gitti'; else console.log('jsdom:', e.message); });
const bekle = ms => new Promise(r => setTimeout(r, ms));
let hata = 0;
const CHECK = (c, m) => { if (!c) { hata++; console.log('  !! ' + m); } };
(async () => {
  await bekle(400);
  CHECK($('tk').getAttribute('aria-pressed') === 'false' && $('nlp').textContent === 'normal', 'başlangıç durumu');
  const indir = [...w.document.querySelectorAll('button[data-k]')];
  CHECK(indir.length === 3, 'üç indirme düğmesi yok');
  indir[0].click(); await bekle(100);
  CHECK($('bildir').textContent.includes('Önce ses kaydını aç') && !gidilen, 'kayıt kapalıyken uyarı yok');
  $('tk').click(); await bekle(900);
  CHECK(istekler.some(x => x === '/cmd?c=K') && $('tk').getAttribute('aria-pressed') === 'true', 'kayıt açılmadı');
  indir[0].click(); await bekle(200);
  CHECK(gidilen === 'gitti', 'indirme adresine gidilmedi');
  w.document.querySelector('button[data-c="E"]').click(); await bekle(900);
  CHECK($('nlp').textContent === 'güçlü', 'NLP değişmedi');
  araya = false; await bekle(2300);
  CHECK($('tks').textContent.startsWith('Araya girme kapalı'), 'araya girme kapalı uyarısı yok');
  donuk = true; await bekle(2300);   // 2.9.11: olayda dondurulan kayıt
  CHECK($('tks').textContent.includes('Bir olay yakalandı'), 'donmuş kayıt uyarısı yok: ' + $('tks').textContent);
  // Hava kartı yeni özetle de çalışıyor
  CHECK($('hava').textContent.includes('17°') && $('hava').textContent.includes('çoğunlukla açık') && $('hava').textContent.includes('Bugün'), 'hava kartı: ' + $('hava').textContent);
  console.log(hata ? `SONUC: BASARISIZ (${hata} hata)` : 'SONUC: GECTI');
  process.exit(hata ? 1 : 0);
})();
