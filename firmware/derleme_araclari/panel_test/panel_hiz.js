// Panelin 2.9.38 bölümleri: sekmeler, Hız (gecikme adımları), iki renk, OpenAI anahtarı.
const fs = require('fs');
const { JSDOM } = require('jsdom');
const html = fs.readFileSync(process.argv[2], 'utf8');
let sen = '#2f6bff', nova = '#ff4d5e', hizSay = 0, asama = 0;
const istek = [];
const cevap = (b, ok = true) => Promise.resolve({ ok, status: ok ? 200 : 400, text: () => Promise.resolve(b), json: () => Promise.resolve(JSON.parse(b)), arrayBuffer: () => Promise.resolve(new ArrayBuffer(0)), headers: { get: () => null } });
function sahte(url, opt) {
  const u = new URL(url, 'http://nova.local');
  istek.push({ yol: u.pathname, q: u.searchParams, govde: opt && opt.body ? String(opt.body) : '', url: String(url), baslik: opt && opt.headers });
  if (u.pathname === '/durum') return cevap(JSON.stringify({ v: '2.9.38', durum: 'uyku', sesTonu: 'yaz', sesler: ['yaz'], hiz: 1, enerji: 1, ses: 50, parlak: 50, uyan: 2, notlar: [], zaman: [], ucret: {}, cihaz: {}, pil: 80, pilV: 4, rssi: -50, renkSen: sen, renkNova: nova, anahtar: true }));
  if (u.pathname === '/hiz') { hizSay++; return cevap(JSON.stringify({ asama, ms: 1, tasima: 'websocket', say: 2, acilis: [[40, 45, 72, 610, 1700, 2450, 2560, 1, 0, 1], [300, 50, 1356, 590, 1650, 3660, 0, 0, 0, 1]], cevap: [[5, 300, 600, 910], [20, 0, 900, 1210], [31, 200, 322, 640]] })); }
  if (u.pathname === '/arac' && u.searchParams.get('ad') === 'renk') { const a = JSON.parse(u.searchParams.get('args')); sen = a.sen; nova = a.nova; return cevap('Renkler kaydedildi.'); }
  if (u.pathname === '/anahtar') return cevap('Anahtar kaydedildi. Nova yeniden başlıyor.');
  return cevap('ok');
}
const dom = new JSDOM(html, { url: 'http://nova.local/', runScripts: 'dangerously', pretendToBeVisual: true,
  beforeParse(w) { w.fetch = sahte; w.TextDecoder = require('util').TextDecoder; w.confirm = () => true; w.scrollTo = () => {}; } });
const w = dom.window, d = w.document, $ = i => d.getElementById(i), bekle = ms => new Promise(r => setTimeout(r, ms));
let hata = 0;
const CHECK = (c, m) => { if (!c) { hata++; console.log('  !! ' + m); } };
(async () => {
  await bekle(300);
  const gorunen = () => [...d.querySelectorAll('.sek')].filter(x => !x.hidden).map(x => x.id).join();
  CHECK(gorunen() === 'nova' && hizSay === 0, 'ilk sekme ' + gorunen() + ', hız isteği ' + hizSay);
  for (const b of d.querySelectorAll('nav button')) { b.click(); CHECK(gorunen() === b.dataset.s && b.getAttribute('aria-selected') === 'true', 'sekme ' + b.dataset.s); }
  $('n_hizS').click(); await bekle(200);
  CHECK($('zb').textContent === '2.450 ms içinde hazır', 'başlık: ' + $('zb').textContent);
  CHECK($('zs').textContent.includes('Şifreleme (kısa)72 ms') && $('zs').textContent.includes('Sunucunun hazırlığı1.700 ms'), 'adımlar: ' + $('zs').textContent);
  CHECK($('za').textContent.includes('2,6 sn ses'), 'ön kayıt: ' + $('za').textContent);
  CHECK($('zo').textContent.startsWith('ortanca 910 ms'), 'ortanca: ' + $('zo').textContent);
  CHECK([...$('zs').querySelectorAll('i')].every(i => parseFloat(i.style.left) + parseFloat(i.style.width) <= 100.01), 'çubuk taşıyor');
  asama = 2; await bekle(2700);
  CHECK($('zb').textContent === 'Sunucuyu bekliyor…', 'canlı adım: ' + $('zb').textContent);
  asama = 0; $('n_ayarlar').click(); await bekle(1000);
  const n = hizSay; await bekle(1200);
  CHECK(hizSay === n, 'sekme kapalıyken /hiz isteniyor');
  CHECK($('rs').value === '#2f6bff' && d.documentElement.style.getPropertyValue('--nova') === '#ff4d5e', 'karttaki renk gelmedi');
  $('rh').children[3].click(); await bekle(400);
  CHECK(sen === '#1f3fd6' && nova === '#28d7c4' && $('rh').children[3].getAttribute('aria-pressed') === 'true', 'hazır çift kaydedilmedi');
  $('ai').value = 'yanlis'; $('ab').click(); await bekle(50);
  CHECK(!istek.some(x => x.yol === '/anahtar'), 'bozuk anahtar yollandı');
  $('ai').value = 'sk-deneme_0123456789abcdefgh'; $('ab').click(); await bekle(100);
  const a = istek.find(x => x.yol === '/anahtar');
  CHECK(a && a.govde.includes('sk-deneme') && !a.url.includes('sk-') && a.baslik['X-Nova'] === '1' && $('ai').value === '', 'anahtar isteği');
  console.log(hata ? `SONUC: BASARISIZ (${hata} hata)` : 'SONUC: GECTI');
  process.exit(hata ? 1 : 0);
})();
