// Panelin ses bölümünü sahte bir Nova ile dener: etiketler, hız/enerji düğmeleri, Dene akışı.
const fs = require('fs');
const { JSDOM } = require('jsdom');
const html = fs.readFileSync(process.argv[2], 'utf8');

let durum = 'konuşuyor', sesTonu = 'marin', hiz = 1, enerji = 1;
const istekler = [];
const SESLER = ['marin', 'cedar', 'gleam', 'nira'];

function cevap(body, ok = true) {
  return Promise.resolve({ ok, status: ok ? 200 : 500, text: () => Promise.resolve(body), json: () => Promise.resolve(JSON.parse(body)), arrayBuffer: () => Promise.resolve(new ArrayBuffer(0)), headers: { get: () => null } });
}
function sahteFetch(url, opt) {
  const u = new URL(url, 'http://nova.local');
  istekler.push(u.pathname + (u.search || ''));
  if (u.pathname === '/durum')
    return cevap(JSON.stringify({ v: '2.9.5', durum, sesTonu, sesler: SESLER, hiz, enerji, ses: 50, parlak: 50, uyan: 2,
      araya: false, notlar: [], zaman: [], ucret: {}, cihaz: {}, pil: 80, pilV: 4, rssi: -50 }));
  if (u.pathname === '/log') return cevap('');
  if (u.pathname === '/arac') {
    const a = JSON.parse(u.searchParams.get('args'));
    if (a.setting === 'voice') sesTonu = a.value;
    if (a.setting === 'speech_pace') hiz = ['slow', 'normal', 'fast'].indexOf(a.value);
    if (a.setting === 'speech_energy') enerji = ['calm', 'normal', 'lively'].indexOf(a.value);
    return cevap('tamam');
  }
  if (u.pathname === '/cmd') { if (u.searchParams.get('c') === 'x') setTimeout(() => { durum = 'uyku'; }, 1200); return cevap('ok'); }
  if (u.pathname === '/say') return cevap('ok');
  return cevap('');
}

const dom = new JSDOM(html, { runScripts: 'dangerously', pretendToBeVisual: true,
  beforeParse(w) { w.fetch = sahteFetch; w.TextDecoder = require('util').TextDecoder; } });
const w = dom.window, $ = id => w.document.getElementById(id);
const bekle = ms => new Promise(r => setTimeout(r, ms));
let hata = 0;
const CHECK = (c, m) => { if (!c) { hata++; console.log('  !! ' + m); } };

(async () => {
  await bekle(400);
  const opt = [...$('ton').options].map(o => o.textContent);
  console.log('seçenekler:', opt.join(' | '));
  CHECK(opt[0] === 'marin · varsayılan' && opt[2] === 'gleam · İngilizce, K. Amerika · kadın' && opt[1] === 'cedar', 'ses etiketleri');
  CHECK($('hiz').children[1].classList.contains('on') && $('enr').children[1].classList.contains('on'), 'normal seçili değil');

  $('hiz').children[0].click(); await bekle(400);
  CHECK(istekler.some(x => x.includes('speech_pace') && x.includes('slow')), 'hız isteği gitmedi');
  CHECK(hiz === 0 && $('hiz').children[0].classList.contains('on'), 'yavaş seçili görünmüyor');
  $('enr').children[2].click(); await bekle(400);
  CHECK(enerji === 2 && $('enr').children[2].classList.contains('on'), 'canlı seçili görünmüyor');

  // Dene: oturum açıkken -> ses değişir, oturum kapanır, sonra yazılı cümle gider
  $('ton').value = 'nira';
  const once = istekler.length;
  $('dene').click();
  await bekle(3500);
  const sonra = istekler.slice(once).filter(x => !x.startsWith('/durum') && !x.startsWith('/log'));
  console.log('Dene istekleri:', sonra.map(x => x.split('?')[0] + (x.includes('setting') ? '(ses)' : x.includes('c=x') ? '(kapat)' : '')).join(' -> '));
  const iVoice = sonra.findIndex(x => x.startsWith('/arac') && x.includes('voice')),
        iKapat = sonra.findIndex(x => x.startsWith('/cmd') && x.includes('c=x')),
        iSay = sonra.findIndex(x => x.startsWith('/say'));
  CHECK(iVoice >= 0 && iKapat > iVoice && iSay > iKapat, 'sıra yanlış (ses, kapat, söyle)');
  CHECK(durum === 'uyku' && sesTonu === 'nira', 'durum/ses');
  if (iSay < 0) { console.log("istekler:", istekler.slice(once)); process.exit(1); }
  const say = decodeURIComponent(sonra[iSay].split('t=')[1]);
  CHECK(Buffer.byteLength(say) < 200, 'cümle 200 baytı geçiyor');

  // Dene: uykudayken -> kapatma gönderilmez
  const once2 = istekler.length;
  $('dene').click(); await bekle(600);
  const s2 = istekler.slice(once2);
  CHECK(!s2.some(x => x.includes('c=x')) && s2.some(x => x.startsWith('/say')), 'uykudayken akış');

  console.log(hata ? `SONUC: BASARISIZ (${hata} hata)` : 'SONUC: GECTI');
  process.exit(hata ? 1 : 0);
})();
