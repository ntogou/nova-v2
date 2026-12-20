// Otomatik üretildi: nova_tools/panel.html -> sayfa_uret.py. Elle değiştirme; panel.html'i değiştirip yeniden üret.
// netlog.cpp içinde, isimsiz ad alanının içinden eklenir.
const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="tr"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Nova</title>
<link rel="preconnect" href="https://fonts.googleapis.com"><link rel="preconnect" href="https://fonts.gstatic.com" crossorigin>
<link href="https://fonts.googleapis.com/css2?family=Chakra+Petch:wght@400;500;600&family=JetBrains+Mono:wght@400;500&display=swap" rel="stylesheet">
<style>
:root{--bg:#0E0A08;--kart:#17110D;--cizgi:#2C2018;--yazi:#F2E6D8;--soluk:#A38D7A;--bakir:#D4844E;--keh:#F4B26A;--koyu:#5A3520;--derin:#2A1A10;--kesik:#3A2516;--kir:#E8735A;--kay:#D9C9B6;--zemin:#0B0705;
--f:'Chakra Petch',system-ui,'Segoe UI',sans-serif;--m:'JetBrains Mono',ui-monospace,Consolas,monospace;color-scheme:dark}
*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0;background:var(--bg);color:var(--yazi);font:16px/1.4 var(--f)}
.sar{max-width:1320px;margin:0 auto;padding:24px 20px 48px;display:flex;flex-direction:column;gap:20px}
header{display:flex;flex-wrap:wrap;align-items:center;gap:14px 24px;padding:14px 20px;background:var(--kart);border:1px solid var(--cizgi);border-radius:10px}
.marka{display:flex;align-items:center;gap:12px}
.logo{position:relative;width:34px;height:34px}.logo i{position:absolute;inset:0;border-radius:50%;border:2px dashed var(--koyu)}.logo b{position:absolute;left:10px;top:10px;width:14px;height:14px;border-radius:50%;background:var(--bakir)}
.ad{font-weight:600;font-size:22px;letter-spacing:6px}
.m{font-family:var(--m)}.sur{font:13px var(--m);color:var(--soluk)}
.hap{display:flex;align-items:center;gap:10px;padding:6px 14px;border:1px solid var(--koyu);border-radius:999px;font-size:14px}
.nok{width:8px;height:8px;border-radius:50%;background:var(--bakir);animation:nab 1.6s ease-in-out infinite;flex:0 0 auto}
@keyframes nab{0%,100%{opacity:.6}50%{opacity:1}}@keyframes don{to{transform:rotate(360deg)}}
.bos{flex:1 1 auto}
.olc{display:flex;flex-wrap:wrap;gap:8px 20px;font:14px var(--m);color:var(--soluk)}.olc b{color:var(--yazi);font-weight:400}
.izgara{display:flex;flex-wrap:wrap;gap:20px;align-items:flex-start}
.sut{min-width:0;display:flex;flex-direction:column;gap:20px}.s1{flex:2 1 520px}.s2,.s3{flex:1 1 300px}
section{background:var(--kart);border:1px solid var(--cizgi);border-radius:10px;padding:22px 24px;display:flex;flex-direction:column;gap:14px;min-width:0}
h2{margin:0;font-size:13px;letter-spacing:3px;font-weight:500;color:var(--soluk)}
.bas{display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap}
button{font:500 15px var(--f);min-height:44px;padding:0 18px;border-radius:8px;cursor:pointer;background:transparent;color:var(--yazi);border:1px solid var(--kesik)}
button:hover{border-color:var(--koyu)}button:disabled{opacity:.5;cursor:default}
.ana{background:var(--bakir);color:#120D0A;border:0;font-weight:600}.ana:hover{background:#E0965F}
.ikinci{background:var(--derin);color:var(--keh);border-color:var(--koyu)}.cerc{color:var(--keh);border-color:var(--koyu)}
input[type=text],input[type=time],select{min-height:44px;padding:0 14px;background:var(--bg);color:var(--yazi);border:1px solid var(--kesik);border-radius:8px;font:15px var(--f);min-width:0}
input::placeholder{color:#7A6656}
input[type=range]{accent-color:var(--bakir);width:100%;margin:0}
:focus-visible{outline:2px solid var(--keh);outline-offset:2px}
.cek{flex-direction:row;flex-wrap:wrap;gap:28px;align-items:center;padding:24px}
.reak{position:relative;width:200px;height:200px;flex:0 0 auto}.reak i{position:absolute;border-radius:50%}
.r1{inset:0;border:2px dashed var(--kesik);animation:don 14s linear infinite}
.r2{inset:22px;border:3px solid var(--derin);border-top-color:var(--bakir);border-left-color:var(--bakir);transition:transform .6s}
.r3{inset:48px;border:2px solid var(--kesik)}
.r4{left:76px;top:76px;width:48px;height:48px;background:var(--bakir);box-shadow:0 0 0 8px var(--derin);animation:nab 1.6s ease-in-out infinite}
.canli .r2{animation:don 1.4s linear infinite}
.cek .ic{flex:1 1 260px;min-width:0;display:flex;flex-direction:column;gap:16px}
.baslik{font-weight:600;font-size:30px;line-height:36px}.acik{font-size:15px;color:var(--soluk)}
.satir{display:flex;gap:10px;flex-wrap:wrap}.satir input,.satir select{flex:1 1 160px}
.gizli{position:absolute;width:1px;height:1px;overflow:hidden;clip:rect(0 0 0 0)}
.konus{display:flex;gap:14px;align-items:baseline}.konus .kim{flex:0 0 44px;font:13px var(--m);color:var(--soluk)}.konus .ne{flex:1 1 auto;min-width:0;line-height:23px;color:var(--kay);overflow-wrap:anywhere}
.konus.n .kim{color:var(--keh)}.konus.n .ne{color:var(--yazi)}
.kayit{background:var(--zemin);border:1px solid var(--cizgi);border-radius:8px;padding:14px 16px;font:13px/21px var(--m);height:360px;overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;color:var(--kay);margin:0}
.cipler{display:flex;flex-wrap:wrap;gap:8px}
.cip{min-height:36px;padding:0 12px;font:13px var(--f);border-radius:6px;color:var(--kay)}.cip.on{background:var(--bakir);color:#120D0A;border-color:var(--bakir)}
.ayar{display:flex;flex-direction:column;gap:8px}.ayar .ust{display:flex;justify-content:space-between;gap:10px}.deger{font:14px var(--m);color:var(--keh)}
.seg{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:4px;padding:4px;background:var(--bg);border:1px solid var(--cizgi);border-radius:8px}
.seg button{min-height:40px;padding:0 4px;border:0;font:13px var(--f);border-radius:6px;color:var(--kay)}.seg button.on{background:var(--bakir);color:#120D0A;font-weight:500}
.yan{display:flex;justify-content:space-between;align-items:center;gap:12px}
.anah{position:relative;width:56px;height:32px;flex:0 0 auto;border-radius:999px;border:1px solid var(--kesik);background:var(--bg);padding:0;min-height:0}
.anah span{position:absolute;top:3px;left:3px;width:24px;height:24px;border-radius:50%;background:var(--soluk);transition:left .15s}
.anah[aria-pressed=true]{background:var(--bakir);border-color:var(--bakir)}.anah[aria-pressed=true] span{left:27px;background:#120D0A}
.liste{display:flex;flex-direction:column;gap:8px;max-height:430px;overflow:auto}
.not{display:flex;gap:12px;align-items:flex-start;padding:12px 14px;background:var(--bg);border:1px solid var(--cizgi);border-radius:8px}
.not .no{font:13px var(--m);color:var(--bakir);padding-top:2px;flex:0 0 auto}
.not .gov{flex:1 1 auto;min-width:0;display:flex;flex-direction:column;gap:6px;font-size:15px;line-height:21px;overflow-wrap:anywhere}.not .alt{font-size:12px;color:var(--soluk)}
.sil{width:44px;height:44px;padding:0;flex:0 0 auto;border-color:var(--cizgi);display:flex;align-items:center;justify-content:center}
.etiket{font-size:12px;letter-spacing:2px;color:var(--bakir);text-transform:uppercase}.haber{font-size:14px;line-height:20px}
.derece{font-weight:600;font-size:44px;line-height:48px}
.uc{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:8px;font:13px var(--m)}
.uc div,.iki div{display:flex;flex-direction:column;gap:2px;min-width:0}.uc div span:first-child{color:var(--soluk)}
.iki{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:12px 16px;font-size:14px}.iki div span:first-child{color:var(--soluk);font-size:12px}.iki div span:last-child{overflow-wrap:anywhere}
.para{display:flex;justify-content:space-between;gap:10px;font-size:15px}.para .m{white-space:nowrap}
.yok{font-size:15px;color:var(--soluk)}
#bildir{position:fixed;left:50%;bottom:20px;transform:translateX(-50%);width:max-content;max-width:min(560px,calc(100% - 32px));background:var(--derin);border:1px solid var(--koyu);padding:12px 16px;border-radius:8px;font-size:14px;opacity:0;pointer-events:none;transition:opacity .2s;z-index:9}
#bildir.var{opacity:1}
@media (max-width:640px){.sar{padding:16px 16px 40px;gap:16px}.izgara{flex-direction:column;flex-wrap:nowrap;align-items:stretch;gap:16px}.sut{display:contents}section{order:var(--o)}header{padding:12px 16px}.cek{padding:18px;gap:20px}
.reak{width:120px;height:120px}.r2{inset:14px}.r3{inset:30px}.r4{left:44px;top:44px;width:32px;height:32px;box-shadow:0 0 0 6px var(--derin)}
.baslik{font-size:24px;line-height:30px}section{padding:18px}.kayit{height:300px}}
@media (prefers-reduced-motion:reduce){*{animation:none!important}}
</style></head><body><div class="sar">
<header><div class="marka"><div class="logo"><i></i><b></b></div><div class="ad">NOVA</div><div class="sur" id="ver"></div></div>
<div class="hap"><div class="nok" id="hn"></div><span id="hd">bağlanıyor…</span></div><div class="bos"></div>
<div class="olc"><span id="hp"></span><span id="hw"></span><b id="hs"></b></div></header>
<div class="izgara">
<div class="sut s1">
<section style="--o:1" class="cek"><div class="reak" id="rk"><i class="r1"></i><i class="r2"></i><i class="r3"></i><i class="r4" id="r4"></i></div>
<div class="ic"><h2>ÇEKİRDEK</h2><div class="baslik" id="bt">…</div>
<div class="acik" id="ba" hidden></div>
<div class="satir"><button class="ana" id="uyan">Uyandır</button><button id="kapat">Oturumu kapat</button></div>
<div class="satir"><label for="sor" class="gizli">Nova'ya yaz</label><input id="sor" type="text" placeholder="Nova'ya yaz…" autocomplete="off"><button class="ikinci" id="gonder">Gönder</button></div></div></section>
<section style="--o:2"><div class="bas"><h2>SON KONUŞMA</h2><span class="sur" id="ks"></span></div><div id="konus" class="liste"><div class="yok">Henüz konuşma yok.</div></div></section>
<section style="--o:10"><div class="bas"><h2>KAYIT</h2><div class="cipler" id="cip"><button class="cip on" data-f="">Hepsi</button><button class="cip" data-f="k">Konuşma</button><button class="cip" data-f="a">Araçlar</button><button class="cip" data-f="u">Uyarılar</button><button class="cip cerc" id="indir">Kaydı indir</button></div></div>
<pre class="kayit" id="log"></pre><div class="sur" id="st">bağlanıyor…</div></section>
</div>
<div class="sut s2">
<section style="--o:3"><h2>AYARLAR</h2>
<div class="ayar"><div class="ust"><label for="ses">Ses</label><span class="deger" id="sesD"></span></div><input id="ses" type="range" min="0" max="100" step="5"></div>
<div class="ayar"><div class="ust"><label for="par">Parlaklık</label><span class="deger" id="parD"></span></div><input id="par" type="range" min="5" max="100" step="5"></div>
<div class="ayar"><div>Uyandırma hassasiyeti</div><div class="seg" id="uyk"><button>Kapalı</button><button>Normal</button><button>Hassas</button><button>Çok hassas</button></div></div>
<div class="yan"><div><div>Araya girme</div><div class="sur" style="font-family:var(--f)">Nova konuşurken de dinler</div></div><button class="anah" id="ara" aria-label="Araya girme" aria-pressed="false"><span></span></button></div>
<div class="ayar"><label for="ton">Konuşma sesi</label><div class="satir"><select id="ton"></select><button class="ikinci" id="dene">Dene</button></div></div>
<div class="ayar"><div>Konuşma hızı</div><div class="seg" id="hiz" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button>Yavaş</button><button>Normal</button><button>Hızlı</button></div></div>
<div class="ayar"><div>Enerji</div><div class="seg" id="enr" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button>Sakin</button><button>Normal</button><button>Canlı</button></div>
<div class="sur" style="font-family:var(--f)">Ses, hız ve enerji bir sonraki konuşmada geçerli. Dene: seçili ses aynı cümleyi söyler.</div></div>
</section>
<section style="--o:4"><div class="bas"><h2>HAFIZA</h2><span class="sur" id="ns"></span></div><div class="liste" id="notlar"></div>
<div class="satir"><label for="yeni" class="gizli">Not ekle</label><input id="yeni" type="text" placeholder="Not ekle…" autocomplete="off"><button class="ikinci" id="ekle">Ekle</button></div></section>
<section style="--o:5"><h2>ALARM VE ZAMANLAYICI</h2><div class="liste" id="alarmlar"></div>
<div class="satir" id="af" hidden><label for="as" class="gizli">Saat</label><input id="as" type="time" value="08:00"><label for="ae" class="gizli">Etiket</label><input id="ae" type="text" placeholder="ne için?" autocomplete="off"><button class="ikinci" id="akur">Kur</button></div>
<button class="cerc" id="aac" style="align-self:flex-start">Alarm kur</button></section>
<section style="--o:14" id="ees"><div class="bas"><h2>EES475 TEST</h2><span class="sur" id="eesK"></span></div>
<div class="sur" style="font-family:var(--f)" id="eesS">–</div>
<div class="ayar"><div>Yol</div><div class="seg" id="eesY" style="grid-template-columns:repeat(5,minmax(0,1fr))"><button data-v="ws_pcm_24k">PCM 24</button><button data-v="ws_pcm_16k">PCM 16</button><button data-v="ws_g711_8k">G.711</button><button data-v="webrtc_opus_16k">Opus</button><button data-v="hepsi">Dördü</button></div></div>
<div class="ayar"><div>Opus (WebRTC)</div><div class="satir"><label for="eesOb" class="gizli">Opus bit hızı</label><select id="eesOb"><option>6</option><option>8</option><option>12</option><option>16</option><option>24</option><option>32</option></select><label for="eesOk" class="gizli">Opus karmaşıklık</label><select id="eesOk"><option>0</option><option>1</option><option>3</option><option>5</option><option>10</option></select></div><div class="sur" style="font-family:var(--f)">kb/sn · karmaşıklık</div></div>
<div class="ayar"><div>Koşul ve cümle</div><div class="satir"><label for="eesC" class="gizli">Koşul</label><select id="eesC"></select><label for="eesN" class="gizli">Cümle sayısı</label><select id="eesN"></select></div></div>
<div class="satir"><button class="ana" id="eesB">Başlat</button><button class="cerc" id="eesD">Durdur</button></div>
<div class="yan"><div><div>Cümleler</div><div class="sur" style="font-family:var(--f)" id="eesU">–</div></div><button class="ikinci" id="eesUB">Yükle</button></div>
<input type="file" id="eesF" accept=".wav" multiple hidden>
<div class="yan"><div><div>Kayıt</div><div class="sur" style="font-family:var(--f)" id="eesR">–</div></div><div class="satir"><button class="ikinci" id="eesI">İndir</button><button class="cerc" id="eesX">Sil</button></div></div>
<div class="ayar"><div>Ses biçimi (WebSocket, her oturumda)</div><div class="seg" id="eesBc" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button data-v="pcm24">PCM 24 kHz</button><button data-v="pcm16">PCM 16 kHz</button><button data-v="g711">G.711</button></div></div>
<div class="ayar"><div>Ağ</div><div class="seg" id="eesA" style="grid-template-columns:repeat(2,minmax(0,1fr))"><button data-v="ev">Kayıtlı ağ</button><button data-v="novatest">NovaTest</button></div><div class="sur" style="font-family:var(--f)" id="eesAs">–</div></div>
<div class="sur" style="font-family:var(--f)">Cümleler: data/ref/s01..s20_&lt;konuşan&gt;_16k.wav (hepsi birden seçilebilir). Test sürerken araya girme ve "Hey Nova" kapalı, cevaplar tek kısa cümle. Ölçüm sürerken bu sayfayı kapat: sayfa da aynı ağdan veri çeker. Kayıt data/device/ altına konup log2csv.py ile çevrilir.</div></section>
</div>
<div class="sut s3">
<section style="--o:6"><div class="bas"><h2>GÜNDEM</h2><span class="sur" id="gs"></span></div><div id="gundem"><div class="yok">Henüz gündem çekilmedi.</div></div></section>
<section style="--o:7"><h2 id="hb">HAVA</h2><div id="hava"><div class="yok">Hava henüz alınmadı.</div></div></section>
<section style="--o:8"><h2>ÜCRET</h2><div class="para"><span>Bugün</span><span class="m" id="ub">–</span></div><div class="para"><span id="usl">Toplam</span><span class="m" id="ut">–</span></div><div class="sur" style="font-family:var(--f)" id="uo"></div></section>
<section style="--o:9"><h2>CİHAZ</h2><div class="iki" id="cihaz"></div></section>
<section style="--o:11"><h2>BAKIM</h2><div class="satir"><button id="yukle">Yazılım yükle</button><button data-c="a">Yankı ölç</button><button data-c="v">Ayrıntılı kayıt</button><button class="cerc" id="yb">Yeniden başlat</button></div>
<input type="file" id="dosya" accept=".bin" hidden>
<div class="yan" style="margin-top:12px"><div><div>Ekran DMA (deneme)</div><div class="sur" style="font-family:var(--f)" id="edms">–</div></div><button class="anah" id="edm" data-c="D" aria-label="Ekran DMA" aria-pressed="false"><span></span></button></div></section>
<section style="--o:12"><h2>TEŞHİS</h2>
<div class="yan"><div><div>Ses kaydı</div><div class="sur" style="font-family:var(--f)" id="tks">Araya girme açıkken son saniyeler; modelin duyduğu dahil</div></div><button class="anah" id="tk" aria-label="Ses kaydı" aria-pressed="false"><span></span></button></div>
<div class="satir" style="margin-top:12px"><button data-k="model">Modelin duyduğu</button><button data-k="ham">Ham mikrofon</button><button class="ikinci" data-k="hepsi">Dört iz</button></div>
<div class="yan" style="margin-top:12px"><div><div>Yankı silme (NLP)</div><div class="sur" style="font-family:var(--f)" id="nlp">–</div></div><button class="ikinci" data-c="E">Değiştir</button></div>
<div class="yan" id="tasSatir" hidden style="margin-top:12px"><div><div>Taşıma</div><div class="sur" style="font-family:var(--f)" id="tas">–</div></div><button class="ikinci" id="tasBtn" data-c="T">Değiştir</button></div>
<div class="sur" style="font-family:var(--f);margin-top:10px">Deneme: araya girme ve ses kaydı açık; Nova konuşurken sabit cümleni söyle; sonra "Modelin duyduğu"nu indir. NLP değişikliği bir sonraki konuşmada geçerli, kart yeniden başlayınca normale döner.</div></section>
<section style="--o:13"><h2>UYANDIRMA SÖZÜ</h2>
<div class="yan"><div><div>Motor</div><div class="sur" style="font-family:var(--f)" id="umo">–</div></div><button class="ikinci" data-c="N" id="umB">Değiştir</button></div>
<div style="margin-top:12px">Örnek kaydı</div>
<div class="sur" style="font-family:var(--f)" id="uos">Özel "Hey Nova" modeli için Nova'nın mikrofonundan kayıt.</div>
<div class="satir" style="margin-top:12px"><button id="uoH" data-c="U">"Hey Nova" kaydı</button><button id="uoS" data-c="Y">Sözsüz kayıt</button><button class="ikinci" id="uoI">İndir</button></div>
<div class="sur" style="font-family:var(--f);margin-top:10px">"Hey Nova" kaydında sözü 2-3 sn arayla normal sesinle söyle; her kayıtta yerini ve uzaklığını değiştir. Sözsüz kayıtta "Hey Nova" deme: konuş, televizyon ya da müzik açık olabilir. Kayıt bitince İndir.</div></section>
</div></div></div><div id="bildir" role="status" aria-live="polite"></div>
<script>
const $=i=>document.getElementById(i),E=(t,c,x)=>{const e=document.createElement(t);if(c)e.className=c;if(x!=null)e.textContent=x;return e};
let D=null,dT=0,lT=0,pos=0,mesgul=false,ucusta=false,filtre='',yarim='',satirlar=[],konus=[],dokun={},once={};const dec=new TextDecoder(),L=$('log');
const fmt=(x,n)=>Number(x).toLocaleString('tr-TR',{minimumFractionDigits:n,maximumFractionDigits:n});
function bildir(t){const b=$('bildir');b.textContent=t;b.classList.add('var');clearTimeout(b.t);b.t=setTimeout(()=>b.classList.remove('var'),4500)}
async function post(u){const r=await fetch(u,{method:'POST',headers:{'X-Nova':'1'},cache:'no-store'});const t=await r.text();if(!r.ok)throw new Error(t||r.status);return t}
async function arac(ad,args){try{bildir(await post('/arac?ad='+ad+'&args='+encodeURIComponent(JSON.stringify(args))))}catch(e){bildir('Gönderilemedi: '+e.message)}setTimeout(durum,250)}
function cmd(c){post('/cmd?c='+encodeURIComponent(c)).catch(()=>bildir('Gönderilemedi'));setTimeout(durum,600)}
function ayni(k,v){const s=JSON.stringify(v);if(once[k]===s)return true;once[k]=s;return false}
const SL={marin:'varsayılan',quartz:'İngilizce, Avustralya · kadın',ripple:'İngilizce, Avustralya · erkek',vesper:'İngilizce, İngiliz · erkek',willow:'İngilizce, İrlanda · kadın',stone:'İngilizce, İrlanda · erkek',gleam:'İngilizce, K. Amerika · kadın',meridian:'İngilizce, K. Amerika · erkek',bossa:'Portekizce, Brezilya · kadın',tempo:'Portekizce, Brezilya · erkek',beacon:'İngilizce, Filipin · erkek',delta:'İngilizce, ABD güneyi · kadın',cinder:'İngilizce, ABD güneyi · erkek',nuri:'Almanca · kadın',juni:'Almanca · kadın',flitz:'Almanca · erkek',brise:'Fransızca · kadın',sillage:'Fransızca · erkek',nira:'Hintçe · kadın',harema:'Japonca · kadın',shida:'Japonca · erkek',noeul:'Korece · kadın',yaz:'Türkçe · kadın (gpt-live-1.2)',orkun:'Türkçe · erkek (gpt-live-1.2)',tanyang:'Çince · erkek',bailin:'Çince · kadın',senda:'İspanyolca, İspanya · kadın',lino:'İspanyolca, İspanya · erkek',sandeul:'Korece · erkek',aabha:'İngilizce, Hindistan · kadın',yomna:'Arapça, Mısır · kadın',nader:'Arapça, Mısır · erkek'};
const DENE='Yeni sesini deniyorum. Yalnızca şu cümleyi söyle, başka bir şey ekleme: Merhaba, ben Nova. Doğrusu çay demlendi, ışıklar yandı; güzel bir gün olacak.';
const DUR={'uyku':['Uykuda',"Uykuda. Kulağım açık."],'bağlanıyor':['Bağlanıyor','Bağlanıyorum…'],'dinliyor':['Dinliyor','Seni dinliyorum.'],'düşünüyor':['Düşünüyor','Düşünüyorum…'],'konuşuyor':['Konuşuyor','Konuşuyorum.'],'güncelleniyor':['Güncelleniyor','Yeni yazılım yükleniyor.'],'wifi':['WiFi yok','WiFi arıyorum.']};
function ust(dur,bas,renk,canli){$('hd').textContent=dur;$('bt').textContent=bas;$('hn').style.background=renk;$('r4').style.background=renk;$('rk').classList.toggle('canli',canli)}
function ciz(){const d=D;if(d.bakim){ust('Bakım kipi','Bakım kipi: yalnızca kayıt ve yükleme açık.','#E8735A',false);$('ver').textContent=d.v||'';return}
$('ver').textContent=d.v;let [p,b]=DUR[d.durum]||[d.durum,d.durum];const uy=d.durum=='uyku',boot=d.uyan==0;
if(uy)p=boot?'Uykuda · BOOT':'Uykuda · "Hey Nova"';if(uy&&boot)b="Uykuda.";
if(d.durum=='düşünüyor'&&d.arka>=0)b='Arka modele sordum · '+d.arka+' sn';
ust(p,b,d.durum=='wifi'?'#E8735A':uy?'#D4844E':'#F4B26A',!uy&&d.durum!='wifi');
$('ba').hidden=d.anahtar!==false;$('ba').textContent=d.anahtar===false?'secrets.h içinde OpenAI anahtarı yok: Nova bağlanamaz.':'';
$('hp').innerHTML='';$('hp').append('pil ',E('b',null,d.pil>=0?'%'+d.pil:'–'),d.pil>=0?' · '+fmt(d.pilV,2)+' V':'');
$('hw').innerHTML='';$('hw').append('wifi ',E('b',null,d.rssi>-100?'−'+Math.abs(d.rssi)+' dBm':'yok'));$('hs').textContent=d.saat||'';
const t=Date.now();
if(!(t-(dokun.ses||0)<4000)){$('ses').value=d.ses;$('sesD').textContent='%'+d.ses}
if(!(t-(dokun.par||0)<4000)){$('par').value=d.parlak;$('parD').textContent='%'+d.parlak}
[...$('uyk').children].forEach((x,i)=>{x.classList.toggle('on',i==d.uyan);x.setAttribute('aria-pressed',i==d.uyan)});
$('ara').setAttribute('aria-pressed',!!d.araya);
$('tk').setAttribute('aria-pressed',!!d.kayit);$('edm').setAttribute('aria-pressed',!!d.ekrDma);$('edms').textContent='Yeniden başlatınca geçerli · şu an '+(d.ekrDmaAcik?'açık':'kapalı')+'. Açıkken kart çökerse kendiliğinden kapanır.';{const o=d.ornek|0,z=d.ornekSoz,t=z?'"Hey Nova"':'sözsüz';$('uoH').textContent=o==1&&z?'Durdur':'"Hey Nova" kaydı';$('uoS').textContent=o==1&&!z?'Durdur':'Sözsüz kayıt';$('uoI').disabled=o!=2;
$('umo').textContent=d.uyanOzel?(d.uyanMotor==1?'Özel model (senin sesinle eğitilen)':'Espressif hazır modeli'):'Espressif hazır modeli';$('umB').hidden=!d.uyanOzel;
$('uos').textContent=o==1?'Kaydediliyor ('+t+'): '+d.ornekSn+' / '+d.ornekTop+' sn · model '+d.ornekDuy+' kez duydu':o==2?'Hazır ('+t+', '+d.ornekSn+' sn): model '+d.ornekDuy+' kez duydu'+(d.ornekIndi?' · indirildi':' · İndir\'e bas'):'Özel "Hey Nova" modeli için Nova\'nın mikrofonundan '+(d.ornekTop||60)+' sn kayıt.'}$('tks').textContent=d.kayitDonuk?'Bir olay yakalandı (söz kesildi ya da Nova kendini duydu): Dört iz\'i indir':(d.araya?'':'Araya girme kapalı: kayıt boş kalır. ')+'Araya girme açıkken son '+(d.kayitSn||15)+' sn; olay olunca kendiliğinden durur';$('nlp').textContent=d.nlp||'–';
$('tasSatir').hidden=!d.rtcVar;if(d.rtcVar){$('tas').textContent=d.tasima=='webrtc'?'WebRTC (Opus / UDP)':'WebSocket (PCM / TCP)';$('tasBtn').disabled=d.durum!=='uyku'}
for(const [id,v] of [['hiz',d.hiz],['enr',d.enerji]])[...$(id).children].forEach((x,i)=>{x.classList.toggle('on',i===v);x.setAttribute('aria-pressed',i===v)});
if(!ayni('ton',[d.sesler,d.sesTonu])){const s=$('ton');s.innerHTML='';d.sesler.forEach(v=>{const o=E('option',null,v+(SL[v]?' · '+SL[v]:''));o.value=v;if(v==d.sesTonu)o.selected=true;s.append(o)})}
if(!ayni('not',d.notlar)){const l=$('notlar');l.innerHTML='';const K={k:'sen istedin',o:'onayladın',n:'Nova ekledi'};
if(!d.notlar.length)l.append(E('div','yok','Hafıza boş.'));
d.notlar.slice().reverse().forEach(n=>{const r=E('div','not'),g=E('div','gov');g.append(E('span',null,n.m),E('span','alt',(n.t||'')+(n.t?' · ':'')+(K[n.k]||'')));
const x=E('button','sil');x.setAttribute('aria-label','Notu sil');x.innerHTML='<svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="M3 4h10M6 4V2.5h4V4M5 4l.6 9h4.8L11 4" fill="none" stroke="#A38D7A" stroke-width="1.4"/></svg>';
x.onclick=()=>{if(confirm('#'+n.id+' silinsin mi?\n\n'+n.m))arac('forget',{query:'#'+n.id})};r.append(E('span','no','#'+n.id),g,x);l.append(r)})}
$('ns').textContent=d.notlar.length+' / '+d.notSinir;
if(!ayni('zam',d.zaman)){const l=$('alarmlar');l.innerHTML='';if(!d.zaman.length)l.append(E('div','yok','Kurulu alarm yok.'));
d.zaman.forEach(z=>{const r=E('div','not'),g=E('div','gov');g.append(E('span',null,z.e),E('span','alt',z.tur+' · '+z.s));
const x=E('button','sil');x.setAttribute('aria-label','İptal et');x.innerHTML='<svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="M4 4l8 8M12 4l-8 8" fill="none" stroke="#A38D7A" stroke-width="1.4"/></svg>';
x.onclick=()=>{if(confirm(z.e+' iptal edilsin mi?'))arac('cancel_timer',{query:'#'+z.id})};r.append(E('span','no','#'+z.id),g,x);l.append(r)})}
if(!ayni('gun',d.gundem||null)){const g=$('gundem');g.innerHTML='';$('gs').textContent=d.gundem?d.gundem.t:'';
if(!d.gundem)g.append(E('div','yok','Henüz gündem çekilmedi.'));else{const k=E('div');k.style.cssText='display:flex;flex-direction:column;gap:10px';
d.gundem.m.split('\n').forEach(s=>{s=s.trim();if(!s)return;if(/^[-•*]\s*/.test(s))k.append(E('div','haber',s.replace(/^[-•*]\s*/,'')));else if(/:$/.test(s)&&s.length<40)k.append(E('div','etiket',s.slice(0,-1)));else k.append(E('div','haber',s))});g.append(k)}}
if(!ayni('hava',d.hava||'')){const h=$('hava');h.innerHTML='';const s=d.hava||'';const y=s.match(/Hava durumu \(([^,]+),/);$('hb').textContent='HAVA'+(y?' · '+y[1].toLocaleUpperCase('tr-TR'):'');
const a=s.match(/şu an (-?\d+)°C \(hissedilen (-?\d+)\), ([^,]+), nem %(\d+)/);if(!s)h.append(E('div','yok','Hava henüz alınmadı.'));
else if(!a)h.append(E('div','haber',s));else{const r=E('div');r.style.cssText='display:flex;align-items:baseline;gap:12px;flex-wrap:wrap';r.append(E('span','derece',a[1]+'°'),E('span','sur',a[3]+' · hissedilen '+a[2]+'° · nem %'+a[4]));r.lastChild.style.fontFamily='var(--f)';r.lastChild.style.fontSize='15px';h.append(r);
const u=E('div','uc');u.style.marginTop='10px';for(const m of s.matchAll(/(Bugün|Yarın|[A-ZÇĞİÖŞÜ][a-zçğıöşü]+): (-?\d+)–(-?\d+)°C/g)){const c=E('div');c.append(E('span',null,m[1]),E('span',null,m[2]+'–'+m[3]+'°'));u.append(c)}if(u.children.length)h.append(u)}}
const U=d.ucret;if(U){const usd=sn=>'~'+fmt(sn/60*U.dkUsd,2)+' $';$('ub').textContent=fmt(U.gunSn/60,1)+' dk · '+usd(U.gunSn);$('ut').textContent=fmt(U.topSn/60,1)+' dk · '+usd(U.topSn);
const AY=['Ocak','Şubat','Mart','Nisan','Mayıs','Haziran','Temmuz','Ağustos','Eylül','Ekim','Kasım','Aralık'];$('usl').textContent=U.bas?(U.bas%100)+' '+AY[Math.floor(U.bas/100)%100-1]+"'dan beri":'Toplam';$('uo').textContent=U.oturum+' oturum'}
if(d.ees){const e=d.ees,ak=e.aktif;$('eesK').textContent=ak?e.kip:'';
$('eesS').textContent=ak?(e.yol+' · '+e.kosul+' · s'+String(e.cumle).padStart(2,'0')+' · '+e.biten+' / '+e.toplam+' kayıt'):(e.bilgi||'Hazır.');
[...$('eesY').children].forEach(x=>{const on=x.dataset.v==e.ayarYol;x.classList.toggle('on',on);x.setAttribute('aria-pressed',on);x.disabled=ak});
[...$('eesBc').children].forEach(x=>{const on=x.dataset.v==e.bicim;x.classList.toggle('on',on);x.setAttribute('aria-pressed',on)});
[...$('eesA').children].forEach(x=>{const on=x.dataset.v==e.ag;x.classList.toggle('on',on);x.setAttribute('aria-pressed',on)});
$('eesAs').textContent=e.ssid?'Bağlı: '+e.ssid:'Bağlı değil';
if(!ayni('eesC',e.kosul)&&document.activeElement!==$('eesC')){if(![...$('eesC').options].some(o=>o.value==e.kosul)){const o=E('option',null,e.kosul);o.value=e.kosul;$('eesC').append(o)}$('eesC').value=e.kosul}
if(document.activeElement!==$('eesN'))$('eesN').value=String(e.cumleN);
if(document.activeElement!==$('eesOb'))$('eesOb').value=String(e.opusBit);if(document.activeElement!==$('eesOk'))$('eesOk').value=String(e.opusKar);
for(const id of ['eesC','eesN','eesOb','eesOk','eesX','eesUB'])$(id).disabled=ak;$('eesB').disabled=ak;$('eesD').disabled=!ak;
const ys=[];for(let i=0;i<20;i++)if(!(e.maske>>i&1))ys.push('s'+String(i+1).padStart(2,'0'));
$('eesU').textContent=e.yuklu+' / 20 yüklü'+(e.yuklu&&e.yuklu<20?' · eksik: '+ys.slice(0,6).join(' ')+(ys.length>6?' …':''):'');
$('eesR').textContent=e.kayitSatir+' satır · '+e.kayitKB+' / '+e.kayitKapKB+' KB'}
const C=d.cihaz||{},sa=Math.floor(d.dk/60),cz=[['Mikrofonlar',C.mik||'–'],['İç RAM',C.icRam+' KB (en büyük blok '+C.blok+' KB)'],['PSRAM',fmt(C.psram/1024,1)+' MB boş'],['Açık kalma',(sa?sa+' sa ':'')+d.dk%60+' dk'],['Depo',C.depo||'–'],['Ekran',C.ekran||'–'],['Taşıma',d.tasima=='webrtc'?'WebRTC':d.tasima=='websocket'?'WebSocket':'–'],['Yazılım',d.v],['Doğum günü','10 Ekim 2026']];
if(!ayni('cz',cz)){const g=$('cihaz');g.innerHTML='';cz.forEach(([k,v])=>{const c=E('div');c.append(E('span',null,k),E('span',null,v));g.append(c)})}}
async function durum(){clearTimeout(dT);if(!mesgul){try{const r=await fetch('/durum',{cache:'no-store'});if(r.ok){D=await r.json();ciz()}else if(r.status==401)$('st').textContent='şifre gerekli: sayfayı yenile'}catch(e){ust('Bağlantı yok',"Nova'ya ulaşamıyorum.",'#E8735A',false)}}const canli=D&&D.durum&&D.durum!=='uyku'&&!D.bakim;dT=setTimeout(durum,document.hidden?10000:(canli?5000:2000))}
const ZK=s=>s.replace(/^\d+\.\d\d /,'');const SINIF=s=>(s=ZK(s),/^\[(sen|nova|uyan|bağ)\]/.test(s)?'k':/^\[(araç|hafıza|zaman|sayfa)\]/.test(s)?'a':'');const UYARI=/HATA|UYARI|hata|alınamadı|geç geldi|kopt|başarısız|reddet|çökme/;
const uyar=(s,f)=>!f||(f=='u'?UYARI.test(s):SINIF(s)==f);
function konusEkle(s){s=ZK(s);let m=s.match(/^\[sen\]  (?:\(yazılı\) )?(.+)$/),n=!m&&s.match(/^\[nova\] (?! )(.+)$/);if(!m&&!n)return false;konus.push([!!n,(m||n)[1]]);if(konus.length>10)konus.shift();return true}
function konusCiz(){const k=$('konus');k.innerHTML='';konus.forEach(([n,t])=>{const r=E('div','konus'+(n?' n':''));r.append(E('div','kim',n?'nova':'sen'),E('div','ne',t));k.append(r)});$('ks').textContent=konus.length?'son '+konus.length+' satır':''}
function ekle(t){if(!t)return;const son=L.scrollTop+L.clientHeight>=L.scrollHeight-40;const tum=yarim+t,par=tum.split('\n');yarim=par.pop();let yeni='',kd=false;
for(const s of par){satirlar.push(s);if(konusEkle(s))kd=true;if(uyar(s,filtre))yeni+=s+'\n'}if(satirlar.length>8000)satirlar=satirlar.slice(-6000);
if(yeni){L.append(yeni);if(L.textContent.length>600000){L.textContent=satirlar.filter(s=>uyar(s,filtre)).slice(-4000).join('\n')+'\n'}}if(kd)konusCiz();if(son)L.scrollTop=L.scrollHeight}
function yenidenCiz(){L.textContent=satirlar.filter(s=>uyar(s,filtre)).slice(-4000).join('\n')+'\n';L.scrollTop=L.scrollHeight}
async function kayit(){if(ucusta)return;ucusta=true;clearTimeout(lT);if(!mesgul){try{const r=await fetch('/log?from='+pos,{cache:'no-store'});
if(r.status==401)$('st').textContent='şifre gerekli: sayfayı yenile';else{const n=+r.headers.get('X-Next');if(r.headers.get('X-Skip'))ekle('[… kaydın bir kısmı atlandı …]\n');if(n<pos)ekle('--- kart yeniden başladı ---\n');
ekle(dec.decode(await r.arrayBuffer(),{stream:true}));pos=n;const h=(r.headers.get('X-Info')||'').split('|');$('st').textContent='bağlı'+(h[1]?' · '+h[1]+' dk açık · iç RAM '+h[2]+' KB':'')}}
catch(e){$('st').textContent='bağlantı yok, yeniden deneniyor…'}}ucusta=false;const canli=D&&D.durum&&D.durum!=='uyku'&&!D.bakim;lT=setTimeout(kayit,document.hidden?4000:(canli?1500:700))}
document.addEventListener('visibilitychange',()=>{if(!document.hidden){kayit();durum()}});
$('cip').querySelectorAll('[data-f]').forEach(b=>b.onclick=()=>{filtre=b.dataset.f;$('cip').querySelectorAll('[data-f]').forEach(x=>x.classList.toggle('on',x==b));yenidenCiz()});
$('indir').onclick=()=>{const a=E('a'),d=new Date(),z=x=>String(x).padStart(2,'0');a.href=URL.createObjectURL(new Blob([satirlar.join('\n')+'\n'+yarim],{type:'text/plain'}));
a.download='nova_kayit_'+d.getFullYear()+z(d.getMonth()+1)+z(d.getDate())+'_'+z(d.getHours())+z(d.getMinutes())+'.txt';a.click()};
$('uyan').onclick=()=>cmd('w');$('kapat').onclick=()=>cmd('x');
const I=$('sor');$('gonder').onclick=()=>{const v=I.value.trim();I.value='';if(!v)return;post('/say?t='+encodeURIComponent(v)).then(()=>bildir('Soru gitti; cevap sesli gelecek.')).catch(()=>bildir('Gönderilemedi'))};
I.onkeydown=e=>{if(e.key==='Enter')$('gonder').click()};
for(const [id,ad] of [['ses','set_volume'],['par','set_brightness']]){const r=$(id);r.oninput=()=>{dokun[id]=Date.now();$(id+'D').textContent='%'+r.value};r.onchange=()=>{dokun[id]=Date.now();arac(ad,{level:+r.value})}}
[...$('uyk').children].forEach((b,i)=>b.onclick=()=>arac('change_setting',{setting:'wake_sensitivity',value:['off','normal','sensitive','very_sensitive'][i]}));
$('ara').onclick=()=>arac('change_setting',{setting:'barge_in',value:$('ara').getAttribute('aria-pressed')=='true'?'off':'on'});
$('ton').onchange=()=>arac('change_setting',{setting:'voice',value:$('ton').value});
[...$('hiz').children].forEach((b,i)=>b.onclick=()=>arac('change_setting',{setting:'speech_pace',value:['slow','normal','fast'][i]}));
[...$('enr').children].forEach((b,i)=>b.onclick=()=>arac('change_setting',{setting:'speech_energy',value:['calm','normal','lively'][i]}));
$('dene').onclick=async()=>{const b=$('dene');if(b.disabled)return;b.disabled=true;try{const v=$('ton').value;
if(D&&D.sesTonu!==v)await arac('change_setting',{setting:'voice',value:v});
if(D&&D.durum!=='uyku'){bildir('Açık konuşma kapanıyor; sonra '+v+' konuşacak…');cmd('x');
for(let i=0;i<30;i++){await new Promise(r=>setTimeout(r,500));await durum();if(D&&D.durum==='uyku')break}}
await post('/say?t='+encodeURIComponent(DENE));bildir(v+' konuşacak.')}catch(e){bildir('Denenemedi: '+e.message)}finally{b.disabled=false}};
const Y=$('yeni');$('ekle').onclick=()=>{const v=Y.value.trim();if(!v)return;Y.value='';arac('remember',{text:v,source:'user_asked'})};Y.onkeydown=e=>{if(e.key==='Enter')$('ekle').click()};
$('aac').onclick=()=>{const f=$('af');f.hidden=!f.hidden;$('aac').textContent=f.hidden?'Alarm kur':'Vazgeç';if(!f.hidden)$('ae').focus()};
$('akur').onclick=()=>{const s=$('as').value,e=$('ae').value.trim()||'alarm';if(!s)return;arac('set_alarm',{time:s,label:e});$('ae').value='';$('af').hidden=true;$('aac').textContent='Alarm kur'};
document.querySelectorAll('button[data-c]').forEach(b=>b.onclick=()=>cmd(b.dataset.c));
$('uoI').onclick=()=>{if(D&&D.ornek==2)location.href='/uyanma.wav';else bildir('Önce kaydet; kayıt bitince indir.')};
$('tk').onclick=()=>cmd('K');
document.querySelectorAll('button[data-k]').forEach(b=>b.onclick=()=>{if(!D||!D.kayit){bildir('Önce ses kaydını aç, sonra Nova konuşurken konuş.');return}location.href='/kayit.wav?k='+b.dataset.k});
$('yb').onclick=()=>{if(confirm('Nova yeniden başlatılsın mı?'))cmd('R')};
const F=$('dosya');$('yukle').onclick=()=>F.click();
F.onchange=()=>{const f=F.files[0];F.value='';if(!f)return;if(!/\.bin$/i.test(f.name)||/merged|bootloader|partitions/i.test(f.name)){bildir('Bu dosya olmaz: build klasöründeki nova_live.ino.bin dosyasını seç.');return}
mesgul=true;const x=new XMLHttpRequest();x.open('POST','/update?size='+f.size);x.setRequestHeader('X-Nova','1');
x.upload.onprogress=e=>{if(e.lengthComputable)$('st').textContent='yükleniyor %'+Math.round(e.loaded*100/e.total)+' ('+f.name+')'};
x.onload=()=>{mesgul=false;$('st').textContent=x.responseText;bildir(x.responseText);setTimeout(()=>{kayit();durum()},4000)};x.onerror=()=>{mesgul=false;bildir('Yükleme bağlantısı koptu.')};
const v=new FormData();v.append('firmware',f,f.name);x.send(v);$('st').textContent='yükleniyor…'};
const KOS=['ref','bw_600k','bw_400k','bw_200k','bw_100k','bw_50k','delay_100ms','delay_200ms','delay_400ms','delay_800ms','jitter_100_20ms','jitter_100_50ms','jitter_100_100ms','loss_1p','loss_3p','loss_5p','loss_10p','combo_loss3p_jit50ms','real_home_wifi','real_hotspot','real_campus'];
KOS.forEach(k=>{const o=E('option',null,k);o.value=k;$('eesC').append(o)});for(let i=1;i<=20;i++){const o=E('option',null,i+' cümle');o.value=String(i);$('eesN').append(o)}
function ees(t){return post('/say?t='+encodeURIComponent('/ees '+t)).then(()=>setTimeout(durum,500)).catch(()=>bildir('Gönderilemedi'))}
[...$('eesY').children].forEach(b=>b.onclick=()=>ees('yol '+b.dataset.v));
[...$('eesBc').children].forEach(b=>b.onclick=()=>{if(D&&D.durum!=='uyku'){bildir('Ses biçimi yalnızca uykudayken değişir.');return}ees('bicim '+b.dataset.v)});
[...$('eesA').children].forEach(b=>b.onclick=()=>{if(D&&D.ees&&b.dataset.v==D.ees.ag)return;if(confirm('Nova '+(b.dataset.v=='ev'?'kayıtlı ağa':'NovaTest ağına')+' geçsin mi? Panel bağlantısı kopar; yeni ağda nova.local adresinden açılır.'))ees('ag '+b.dataset.v)});
$('eesOb').onchange=$('eesOk').onchange=()=>ees('opus '+$('eesOb').value+' '+$('eesOk').value);
$('eesC').onchange=()=>ees('kosul '+$('eesC').value);$('eesN').onchange=()=>ees('cumle '+$('eesN').value);
$('eesB').onclick=()=>{if(D&&D.ees&&!D.ees.yuklu){bildir('Önce cümleleri yükle.');return}ees('baslat');bildir('Test başlıyor: '+(D&&D.ees?D.ees.ayarYol+' · '+D.ees.kosul:''))};
$('eesD').onclick=()=>ees('durdur');
$('eesI').onclick=()=>{location.href='/ees475/kayit.txt'};
$('eesX').onclick=()=>{if(confirm('Ölçüm kaydı silinsin mi? Önce indirdiğinden emin ol.'))ees('kayit sil')};
const EF=$('eesF');$('eesUB').onclick=()=>EF.click();
EF.onchange=async()=>{const fs=[...EF.files].filter(f=>/^s\d\d_.*_16k\.wav$/i.test(f.name)).sort((a,b)=>a.name<b.name?-1:1);EF.value='';
if(!fs.length){bildir('16 kHz cümle dosyalarını seç: s01_<konuşan>_16k.wav … s20_<konuşan>_16k.wav');return}
mesgul=true;let ok=0,hata='';for(let i=0;i<fs.length;i++){const f=fs[i];$('eesU').textContent='yükleniyor '+(i+1)+' / '+fs.length+': '+f.name;
const v=new FormData();v.append('wav',f,f.name);try{const r=await fetch('/ees475/yukle',{method:'POST',headers:{'X-Nova':'1'},body:v,cache:'no-store'});const t=await r.text();if(r.ok)ok++;else hata=t}catch(e){hata=e.message}}
mesgul=false;bildir(ok+' / '+fs.length+' cümle yüklendi'+(hata?' · '+hata:''));durum()};
kayit();durum();
</script></body></html>)HTML";
