// Otomatik üretildi: nova_tools/panel.html -> sayfa_uret.py. Elle değiştirme; panel.html'i değiştirip yeniden üret.
// netlog.cpp içinde, isimsiz ad alanının içinden eklenir.
const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="tr"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Nova</title>
<style>
:root{--sen:#8A5B9B;--nova:#FF5900;--sy:#A380B0;--ny:#FFA473;--bg:#111214;--yz:#1B1C20;--cz:#2B2D33;--yazi:#ECEAE6;--soluk:#A2A3A9;--kir:#FF8A7A;--f:"Segoe UI Variable Text","Segoe UI",system-ui,-apple-system,sans-serif;--m:ui-monospace,"Cascadia Mono",Consolas,monospace;color-scheme:dark}
*{box-sizing:border-box}[hidden]{display:none!important}
body{margin:0;background:var(--bg);color:var(--yazi);font:16px/1.5 var(--f)}
.sar{max-width:1060px;margin:0 auto;padding:0 20px 64px;display:grid;grid-template-columns:168px minmax(0,1fr);gap:0 48px}
header{grid-column:1/-1;display:flex;flex-wrap:wrap;align-items:center;gap:6px 20px;padding:22px 0 20px}
.ad{font-weight:650;font-size:20px}.bos{flex:1 1 auto}
.hap{display:flex;align-items:center;gap:9px}.nok{width:10px;height:10px;border-radius:50%;background:var(--soluk);transition:background .3s}
.olc{display:flex;flex-wrap:wrap;gap:4px 18px;font-size:14px;color:var(--soluk)}.olc b{color:var(--yazi);font-weight:500}
nav{display:flex;flex-direction:column;gap:2px;position:sticky;top:16px;align-self:start}
nav button{border:0;text-align:left;padding:0 12px;color:var(--soluk);border-radius:6px;font-size:15px;white-space:nowrap}nav button[aria-selected=true]{background:var(--yz);color:var(--yazi)}
.sek{display:flex;flex-direction:column;gap:36px;min-width:0}section{display:flex;flex-direction:column;gap:16px;min-width:0}
h1{margin:0;font-size:28px;line-height:34px;font-weight:600;text-wrap:balance}h2{margin:0;font-size:17px;font-weight:600}
.bas{display:flex;justify-content:space-between;align-items:center;gap:10px;flex-wrap:wrap}.m{font-variant-numeric:tabular-nums}.sur{font-size:14px;line-height:20px;color:var(--soluk)}
button{font:500 15px var(--f);min-height:44px;padding:0 16px;border-radius:6px;cursor:pointer;background:transparent;color:var(--yazi);border:1px solid var(--cz)}
button:hover{border-color:var(--soluk)}button:disabled{opacity:.45;cursor:default}
.ana{background:var(--yazi);color:#111214;border-color:var(--yazi)}.cerc{color:var(--soluk)}
input[type=text],input[type=password],input[type=time],select{min-height:44px;padding:0 12px;background:var(--yz);color:var(--yazi);border:1px solid var(--cz);border-radius:6px;font:16px var(--f);min-width:0;max-width:100%}
input::placeholder{color:#8B8C93}input[type=range]{accent-color:var(--ny);width:100%;margin:0;min-height:28px}
input[type=color]{width:64px;height:44px;padding:3px;border:1px solid var(--cz);border-radius:6px;background:var(--yz);cursor:pointer}
:focus-visible{outline:2px solid var(--ny);outline-offset:2px}
.satir{display:flex;gap:10px;flex-wrap:wrap;align-items:center}.satir input[type=text],.satir input[type=password],.satir select{flex:1 1 180px}
.gizli{position:absolute;width:1px;height:1px;overflow:hidden;clip:rect(0 0 0 0)}
.konus{padding:0 0 0 14px;border-left:3px solid var(--sen);overflow-wrap:anywhere}.konus.n{border-color:var(--nova)}.konus .kim{font-size:13px;color:var(--sy)}.konus.n .kim{color:var(--ny)}
.kayit{background:#0B0C0E;border-radius:6px;padding:14px 16px;font:13px/21px var(--m);height:min(62vh,640px);overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;margin:0}
.cipler{display:flex;flex-wrap:wrap;gap:8px}.cip.on{background:var(--yz);border-color:var(--soluk)}
.ayar{display:flex;flex-direction:column;gap:8px}.ayar .ust{display:flex;justify-content:space-between}.deger{font-variant-numeric:tabular-nums;color:var(--soluk)}
.seg{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:3px;padding:3px;background:var(--yz);border-radius:8px}
.seg button{min-height:42px;padding:0 4px;border:0;font-size:14px;border-radius:6px;color:var(--soluk)}.seg button.on{background:#34363D;color:var(--yazi)}
.yan{display:flex;justify-content:space-between;align-items:center;gap:16px}
.anah{position:relative;width:52px;height:44px;flex:0 0 auto;border:0;padding:0;background:none}.anah:before{content:"";position:absolute;inset:7px 0;border-radius:15px;background:var(--cz);transition:background .15s}
.anah span{position:absolute;top:10px;left:3px;width:24px;height:24px;border-radius:50%;background:var(--yazi);transition:transform .15s}.anah[aria-pressed=true]:before{background:var(--nova)}.anah[aria-pressed=true] span{transform:translateX(22px)}
.liste{display:flex;flex-direction:column;gap:14px}.not{display:flex;gap:12px;align-items:flex-start;padding-bottom:12px;border-bottom:1px solid var(--cz)}
.not .no{color:var(--soluk);font-variant-numeric:tabular-nums;flex:0 0 34px}.not .gov{flex:1 1 auto;min-width:0;display:flex;flex-direction:column;gap:3px;overflow-wrap:anywhere}.not .alt{font-size:13px;color:var(--soluk)}
.sil{width:44px;padding:0;flex:0 0 auto;border:0;display:flex;align-items:center;justify-content:center}
.etiket{font-weight:600}.haber{max-width:68ch}.derece{font-size:40px;line-height:44px;font-weight:600}
.uc{display:flex;flex-wrap:wrap;gap:8px 28px}.uc div{display:flex;flex-direction:column}.uc div span:first-child{color:var(--soluk);font-size:14px}
.iki{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,230px),1fr));gap:14px 28px}.iki div{display:flex;flex-direction:column;min-width:0;overflow-wrap:anywhere}.iki div span:first-child{color:var(--soluk);font-size:14px}
.para{display:flex;justify-content:space-between;gap:10px}.yok{color:var(--soluk)}
.adim{display:grid;grid-template-columns:minmax(0,190px) minmax(0,1fr) 70px;gap:4px 14px;align-items:center}.sr{display:contents}.adim .d{text-align:right;font-variant-numeric:tabular-nums}
.yol{height:18px;position:relative;background:var(--yz);border-radius:3px}.yol i{position:absolute;top:0;bottom:0;min-width:2px;border-radius:3px;background:var(--nova)}.yol i.k{background:var(--sen)}.yol i.g{background:#62656F}
.gecmis{display:grid;grid-template-columns:74px minmax(0,1fr) 70px;gap:8px 14px;align-items:center;font-size:14px}.gecmis .d{text-align:right;font-variant-numeric:tabular-nums}
.anl{display:flex;flex-wrap:wrap;gap:4px 18px;font-size:14px;color:var(--soluk)}.anl i{display:inline-block;width:12px;height:12px;border-radius:3px;margin-right:7px;vertical-align:-1px}
.cift{width:84px;padding:0;overflow:hidden;display:flex;height:44px}.cift i{flex:1}.cift[aria-pressed=true]{outline:2px solid var(--yazi);outline-offset:2px}
.uyarik{color:var(--kir)}
#bildir{position:fixed;left:50%;bottom:20px;transform:translateX(-50%);width:max-content;max-width:min(560px,calc(100% - 32px));background:#34363D;padding:12px 16px;border-radius:6px;font-size:15px;opacity:0;pointer-events:none;transition:opacity .2s;z-index:9}#bildir.var{opacity:1}
@media (max-width:760px){.sar{grid-template-columns:minmax(0,1fr);padding:0 16px 48px}header{padding:16px 0 12px}nav{flex-direction:row;overflow-x:auto;top:0;margin:0 -16px 22px;padding:6px 16px;background:var(--bg);z-index:5}.adim{grid-template-columns:minmax(0,1fr);gap:12px}.adim .sr{display:grid;grid-template-columns:minmax(0,1fr) 70px;gap:4px}.adim .yol{grid-column:1/-1;order:1}}
@media (prefers-reduced-motion:reduce){*{transition:none!important}}
</style></head><body><div class="sar">
<header><span class="ad">Nova</span><span class="hap"><span class="nok" id="hn"></span><span id="hd">bağlanıyor…</span></span><span class="bos"></span>
<span class="olc m"><span id="hp"></span><span id="hw"></span><b id="hs"></b><span id="ver"></span></span></header>
<nav role="tablist" aria-label="Bölümler"><button role="tab" id="n_nova" data-s="nova" aria-controls="nova" aria-selected="true">Nova</button><button role="tab" id="n_hizS" data-s="hizS" aria-controls="hizS" aria-selected="false">Hız</button><button role="tab" id="n_ayarlar" data-s="ayarlar" aria-controls="ayarlar" aria-selected="false">Ayarlar</button><button role="tab" id="n_hafiza" data-s="hafiza" aria-controls="hafiza" aria-selected="false">Hafıza</button><button role="tab" id="n_uyandir" data-s="uyandir" aria-controls="uyandir" aria-selected="false">Uyandırma</button><button role="tab" id="n_kayitS" data-s="kayitS" aria-controls="kayitS" aria-selected="false">Kayıt</button><button role="tab" id="n_bakim" data-s="bakim" aria-controls="bakim" aria-selected="false">Bakım</button><button role="tab" id="n_eesS_" data-s="eesS_" aria-controls="eesS_" aria-selected="false">EES475</button></nav><main>
<div class="sek" role="tabpanel" id="nova" aria-labelledby="n_nova">
<section><h1 id="bt">…</h1><div class="uyarik" id="ba" hidden></div>
<div class="satir"><button class="ana" id="uyan">Uyandır</button><button id="kapat">Oturumu kapat</button></div>
<div class="satir"><label for="sor" class="gizli">Nova'ya yaz</label><input id="sor" type="text" placeholder="Nova'ya yaz…" autocomplete="off"><button id="gonder">Gönder</button></div></section>
<section><div class="bas"><h2>Son konuşma</h2><span class="sur" id="ks"></span></div>
<div id="konus" class="liste"><div class="yok">Henüz konuşma yok.</div></div>
</section>
<section><h2>Alarm ve zamanlayıcı</h2>
<div class="liste" id="alarmlar"></div>
<div class="satir" id="af" hidden><label for="as" class="gizli">Saat</label><input id="as" type="time" value="08:00"><label for="ae" class="gizli">Etiket</label><input id="ae" type="text" placeholder="ne için?" autocomplete="off"><button class="ikinci" id="akur">Kur</button></div>
<button class="cerc" id="aac" style="align-self:flex-start">Alarm kur</button>
</section>
<section><h2 id="hb">Hava</h2><div id="hava"><div class="yok">Hava henüz alınmadı.</div></div></section>
<section><div class="bas"><h2>Gündem</h2><span class="sur" id="gs"></span></div>
<div id="gundem"><div class="yok">Henüz gündem çekilmedi.</div></div>
</section>
</div>
<div class="sek" role="tabpanel" id="hizS" aria-labelledby="n_hizS" hidden>
<section><h1 id="zb">Uyanınca ölçülür</h1><div class="sur" id="za">Nova bir kez uyanınca bağlanmanın her adımı burada görünür.</div><div id="zs" class="adim"></div></section>
<section><div class="bas"><h2>Cevap süresi</h2><span class="sur m" id="zo"></span></div>
<div class="sur" id="zc">Sen sustuktan sonra Nova'nın sesi hoparlöre kaç milisaniyede ulaştı.</div><div class="anl"><span><i style="background:#62656F"></i>sunucu düşünüyor</span><span><i style="background:var(--nova)"></i>ön tampon</span></div><div id="zl" class="gecmis"></div>
</section>
<section><h2>Önceki bağlanmalar</h2>
<div class="anl"><span><i style="background:#62656F"></i>ağ ve şifreleme</span><span><i style="background:var(--sen)"></i>sunucunun hazırlığı</span></div><div id="zg" class="gecmis"></div>
</section>
<section><h2>Bağlantı yolu</h2>
<div class="yan" id="tasSatir" hidden><div><div>Taşıma</div><div class="sur" id="tas">–</div></div><button class="ikinci" id="tasBtn" data-c="T">Değiştir</button></div>
</section>
</div>
<div class="sek" role="tabpanel" id="ayarlar" aria-labelledby="n_ayarlar" hidden>
<section><h2>Renkler</h2>
<div class="satir"><label class="satir"><input type="color" id="rs" value="#470061">Sen</label><label class="satir"><input type="color" id="rn" value="#ff5900">Nova</label></div>
<div class="satir" id="rh" role="group" aria-label="Hazır çiftler"></div><div class="sur">Ekrandaki sıvı, yazılar ve arkadaki LED aynı iki rengi kullanır. Kartta saklanır.</div>
</section>
<section><h2>Ses ve ekran</h2>
<div class="ayar"><div class="ust"><label for="ses">Ses</label><span class="deger" id="sesD"></span></div><input id="ses" type="range" min="0" max="100" step="5"></div>
<div class="ayar"><div class="ust"><label for="par">Parlaklık</label><span class="deger" id="parD"></span></div><input id="par" type="range" min="5" max="100" step="5"></div>
</section>
<section><h2>Konuşma</h2>
<div class="ayar"><label for="ton">Konuşma sesi</label><div class="satir"><select id="ton"></select><button class="ikinci" id="dene">Dene</button></div></div>
<div class="ayar"><div>Konuşma hızı</div><div class="seg" id="hiz" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button>Yavaş</button><button>Normal</button><button>Hızlı</button></div></div>
<div class="ayar"><div>Enerji</div><div class="seg" id="enr" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button>Sakin</button><button>Normal</button><button>Canlı</button></div>
<div class="sur">Ses, hız ve enerji bir sonraki konuşmada geçerli. Dene: seçili ses aynı cümleyi söyler.</div></div>
<div class="yan"><div><div>Araya girme</div><div class="sur">Nova konuşurken de dinler</div></div><button class="anah" id="ara" aria-label="Araya girme" aria-pressed="false"><span></span></button></div>
<div class="yan"><div><div>Birlikte konuşma (deneme)</div><div class="sur">Sen konuşunca cihaz susturmaz, Nova kendi karar verir</div></div><button class="anah" id="kesm" aria-label="Birlikte konuşma" aria-pressed="false"><span></span></button></div>
</section>
<section><h2>OpenAI anahtarı</h2>
<div id="ak" class="sur">–</div>
<div class="satir"><label for="ai" class="gizli">Yeni anahtar</label><input id="ai" type="password" placeholder="sk-…" autocomplete="off" spellcheck="false"><button id="ab">Kaydet</button></div>
<div class="sur">Yalnızca kartta saklanır; burada ve kayıtta bir daha gösterilmez. Kaydedince Nova yeniden başlar. Sayfa evdeki ağda şifresiz (http) çalışır: anahtarı güvendiğin ağda gir.</div>
</section>
</div>
<div class="sek" role="tabpanel" id="hafiza" aria-labelledby="n_hafiza" hidden>
<section><div class="bas"><h2>Hafıza</h2><span class="sur m" id="ns"></span></div>
<div class="liste" id="notlar"></div>
<div class="satir"><label for="yeni" class="gizli">Not ekle</label><input id="yeni" type="text" placeholder="Not ekle…" autocomplete="off"><button class="ikinci" id="ekle">Ekle</button></div>
</section>
</div>
<div class="sek" role="tabpanel" id="uyandir" aria-labelledby="n_uyandir" hidden>
<section><h2>"Hey Nova"</h2>
<div class="ayar"><div>Uyandırma hassasiyeti</div><div class="seg" id="uyk"><button>Kapalı</button><button>Normal</button><button>Hassas</button><button>Çok hassas</button></div></div>
<div class="yan"><div><div>Motor</div><div class="sur" id="umo">–</div></div><button class="ikinci" data-c="N" id="umB">Değiştir</button></div>
<h2>Örnek kaydı</h2>
<div class="sur" id="uos">Özel "Hey Nova" modeli için Nova'nın mikrofonundan kayıt.</div>
<div class="satir"><button id="uoH" data-c="U">"Hey Nova" kaydı</button><button id="uoS" data-c="Y">Sözsüz kayıt</button><button class="ikinci" id="uoI">İndir</button></div>
<div class="sur">"Hey Nova" kaydında sözü 2-3 sn arayla normal sesinle söyle; her kayıtta yerini ve uzaklığını değiştir. Sözsüz kayıtta "Hey Nova" deme: konuş, televizyon ya da müzik açık olabilir. Kayıt bitince İndir.</div>
</section>
</div>
<div class="sek" role="tabpanel" id="kayitS" aria-labelledby="n_kayitS" hidden>
<section><div class="bas"><h2>Kayıt</h2><div class="cipler" id="cip"><button class="cip on" data-f="">Hepsi</button><button class="cip" data-f="k">Konuşma</button><button class="cip" data-f="a">Araçlar</button><button class="cip" data-f="u">Uyarılar</button><button class="cip" id="ayr" title="Sorun ararken aç: ölçüm satırları 5 sn'de bir yazılır">Ayrıntılı</button><button class="cip cerc" id="indir">Kaydı indir</button></div></div>
<pre class="kayit" id="log" tabindex="0"></pre><div class="sur" id="st">bağlanıyor…</div>
</section>
</div>
<div class="sek" role="tabpanel" id="bakim" aria-labelledby="n_bakim" hidden>
<section><h2>Yazılım</h2>
<div class="satir"><button id="yukle">Yazılım yükle</button><button data-c="a" title="Yaklaşık 30 sn sesli deneme çalar; oda sessiz olsun">Yankı ölç</button><button data-c="v">Ayrıntılı kayıt</button><button class="cerc" id="yb">Yeniden başlat</button></div>
<input type="file" id="dosya" accept=".bin" hidden>
<div class="yan"><div><div>Ekran DMA (deneme)</div><div class="sur" id="edms">–</div></div><button class="anah" id="edm" data-c="D" aria-label="Ekran DMA" aria-pressed="false"><span></span></button></div>
</section>
<section><h2>Ücret</h2>
<div class="para"><span>Bugün</span><span class="m" id="ub">–</span></div><div class="para"><span id="usl">Toplam</span><span class="m" id="ut">–</span></div><div class="sur" id="uo"></div>
</section>
<section><h2>Cihaz</h2>
<div class="iki" id="cihaz"></div>
</section>
<section><h2>Ses teşhisi</h2>
<div class="yan"><div><div>Ses kaydı</div><div class="sur" id="tks">Araya girme açıkken son saniyeler; modelin duyduğu dahil</div></div><button class="anah" id="tk" aria-label="Ses kaydı" aria-pressed="false"><span></span></button></div>
<div class="satir"><button data-k="model">Modelin duyduğu</button><button data-k="ham">Ham mikrofon</button><button class="ikinci" data-k="hepsi">Dört iz</button></div>
<div class="para"><span>En yüksek temiz ses</span><span class="m" id="tses">–</span></div>
<div class="yan"><div><div>Yankı silme (NLP)</div><div class="sur" id="nlp">–</div></div><button class="ikinci" data-c="E">Değiştir</button></div>
<div class="sur">Deneme: araya girme ve ses kaydı açık; Nova konuşurken sabit cümleni söyle; sonra "Modelin duyduğu"nu indir. NLP değişikliği bir sonraki konuşmada geçerli, kart yeniden başlayınca normale döner.</div>
</section>
</div>
<div class="sek" role="tabpanel" id="eesS_" aria-labelledby="n_eesS_" hidden>
<section id="ees"><div class="bas"><h2>EES475 testi</h2><span class="sur" id="eesK"></span></div>
<div class="sur" id="eesS">–</div>
<div class="ayar"><div>Yol</div><div class="seg" id="eesY" style="grid-template-columns:repeat(5,minmax(0,1fr))"><button data-v="ws_pcm_24k">PCM 24</button><button data-v="ws_pcm_16k">PCM 16</button><button data-v="ws_g711_8k">G.711</button><button data-v="webrtc_opus_16k">Opus</button><button data-v="hepsi">Dördü</button></div></div>
<div class="ayar"><div>Opus (WebRTC)</div><div class="satir"><label for="eesOb" class="gizli">Opus bit hızı</label><select id="eesOb"><option>6</option><option>8</option><option>12</option><option>16</option><option>24</option><option>32</option></select><label for="eesOk" class="gizli">Opus karmaşıklık</label><select id="eesOk"><option>0</option><option>1</option><option>3</option><option>5</option><option>10</option></select></div><div class="sur">kb/sn · karmaşıklık</div></div>
<div class="ayar"><div>Koşul ve cümle</div><div class="satir"><label for="eesC" class="gizli">Koşul</label><select id="eesC"></select><label for="eesN" class="gizli">Cümle sayısı</label><select id="eesN"></select></div></div>
<div class="satir"><button class="ana" id="eesB">Başlat</button><button class="cerc" id="eesD">Durdur</button></div>
<div class="yan"><div><div>Cümleler</div><div class="sur" id="eesU">–</div></div><button class="ikinci" id="eesUB">Yükle</button></div>
<input type="file" id="eesF" accept=".wav" multiple hidden>
<div class="yan"><div><div>Kayıt</div><div class="sur" id="eesR">–</div></div><div class="satir"><button class="ikinci" id="eesI">İndir</button><button class="cerc" id="eesX">Sil</button></div></div>
<div class="ayar"><div>Ses biçimi (WebSocket, her oturumda)</div><div class="seg" id="eesBc" style="grid-template-columns:repeat(3,minmax(0,1fr))"><button data-v="pcm24">PCM 24 kHz</button><button data-v="pcm16">PCM 16 kHz</button><button data-v="g711">G.711</button></div></div>
<div class="ayar"><div>Ağ</div><div class="seg" id="eesA" style="grid-template-columns:repeat(2,minmax(0,1fr))"><button data-v="ev">Kayıtlı ağ</button><button data-v="novatest">NovaTest</button></div><div class="sur" id="eesAs">–</div></div>
<div class="sur">Cümleler: data/ref/s01..s20_&lt;konuşan&gt;_16k.wav (hepsi birden seçilebilir). Test sürerken araya girme ve "Hey Nova" kapalı, cevaplar tek kısa cümle. Ölçüm sürerken bu sayfayı kapat: sayfa da aynı ağdan veri çeker. Kayıt data/device/ altına konup log2csv.py ile çevrilir.</div>
</section>
</div>
</main></div><div id="bildir" role="status" aria-live="polite"></div>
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
function ust(dur,bas,renk,canli){$('hd').textContent=dur;$('bt').textContent=bas;$('hn').style.background=renk}
function ciz(){const d=D;if(d.bakim){ust('Bakım kipi','Bakım kipi: yalnızca kayıt ve yükleme açık.','var(--kir)',false);$('ver').textContent=d.v||'';return}
$('ver').textContent=d.v;let [p,b]=DUR[d.durum]||[d.durum,d.durum];const uy=d.durum=='uyku',boot=d.uyan==0;
if(uy)p=boot?'Uykuda · BOOT':'Uykuda · "Hey Nova"';if(uy&&boot)b="Uykuda.";
if(d.durum=='düşünüyor'&&d.arka>=0)b='Arka modele sordum · '+d.arka+' sn';
ust(p,b,d.durum=='wifi'?'var(--kir)':uy?'var(--soluk)':d.durum=='dinliyor'?'var(--sen)':'var(--nova)',!uy&&d.durum!='wifi');
$('ba').hidden=d.anahtar!==false;$('ba').textContent=d.anahtar===false?'OpenAI anahtarı yok, Nova bağlanamaz. Ayarlar sekmesinden ekle.':'';
if(d.renkSen&&!(Date.now()-(dokun.renk||0)<4000)){$('rs').value=d.renkSen;$('rn').value=d.renkNova;renkGiy(d.renkSen,d.renkNova)}$('ak').textContent=d.anahtar===false?'Kartta anahtar yok.':'Kartta bir anahtar kayıtlı.';$('hp').innerHTML='';$('hp').append('pil ',E('b',null,d.pil>=0?'%'+d.pil:'–'),d.pil>=0?' · '+fmt(d.pilV,2)+' V':'');
$('hw').innerHTML='';$('hw').append('wifi ',E('b',null,d.rssi>-100?'−'+Math.abs(d.rssi)+' dBm':'yok'));$('hs').textContent=d.saat||'';
const t=Date.now();
if(!(t-(dokun.ses||0)<4000)){$('ses').value=d.ses;$('sesD').textContent='%'+d.ses}
if(!(t-(dokun.par||0)<4000)){$('par').value=d.parlak;$('parD').textContent='%'+d.parlak}
[...$('uyk').children].forEach((x,i)=>{x.classList.toggle('on',i==d.uyan);x.setAttribute('aria-pressed',i==d.uyan)});
$('ara').setAttribute('aria-pressed',!!d.araya);$('kesm').setAttribute('aria-pressed',!!d.kesmeModelde);$('ayr').classList.toggle('on',!!d.ayrinti);
$('tk').setAttribute('aria-pressed',!!d.kayit);$('edm').setAttribute('aria-pressed',!!d.ekrDma);$('edms').textContent='Yeniden başlatınca geçerli · şu an '+(d.ekrDmaAcik?'açık':'kapalı')+'. Açıkken kart çökerse kendiliğinden kapanır.';{const o=d.ornek|0,z=d.ornekSoz,t=z?'"Hey Nova"':'sözsüz';$('uoH').textContent=o==1&&z?'Durdur':'"Hey Nova" kaydı';$('uoS').textContent=o==1&&!z?'Durdur':'Sözsüz kayıt';$('uoI').disabled=o!=2;
$('umo').textContent=d.uyanOzel?(d.uyanMotor==1?'Özel "Hey Nova" modeli':'Espressif hazır modeli'):'Espressif hazır modeli';$('umB').hidden=!d.uyanOzel;
$('uos').textContent=o==1?'Kaydediliyor ('+t+'): '+d.ornekSn+' / '+d.ornekTop+' sn · model '+d.ornekDuy+' kez duydu':o==2?'Hazır ('+t+', '+d.ornekSn+' sn): model '+d.ornekDuy+' kez duydu'+(d.ornekIndi?' · indirildi':' · İndir\'e bas'):'Özel "Hey Nova" modeli için Nova\'nın mikrofonundan '+(d.ornekTop||60)+' sn kayıt.'}$('tks').textContent=d.kayitDonuk?'Bir olay yakalandı (söz kesildi ya da Nova kendini duydu): Dört iz\'i indir':(d.araya?'':'Araya girme kapalı: kayıt boş kalır. ')+'Araya girme açıkken son '+(d.kayitSn||15)+' sn; olay olunca kendiliğinden durur';$('nlp').textContent=d.nlp||'–';$('tses').textContent=d.temizSes?'%'+d.temizSes:'ölçülmedi';
$('tasSatir').hidden=!d.rtcVar;if(d.rtcVar){$('tas').textContent=d.tasima=='webrtc'?'WebRTC (Opus / UDP)':'WebSocket (PCM / TCP)';$('tasBtn').disabled=d.durum!=='uyku'}
for(const [id,v] of [['hiz',d.hiz],['enr',d.enerji]])[...$(id).children].forEach((x,i)=>{x.classList.toggle('on',i===v);x.setAttribute('aria-pressed',i===v)});
if(!ayni('ton',[d.sesler,d.sesTonu])){const s=$('ton');s.innerHTML='';d.sesler.forEach(v=>{const o=E('option',null,v+(SL[v]?' · '+SL[v]:''));o.value=v;if(v==d.sesTonu)o.selected=true;s.append(o)})}
if(!ayni('not',d.notlar)){const l=$('notlar');l.innerHTML='';const K={k:'sen istedin',o:'onayladın',n:'Nova ekledi'};
if(!d.notlar.length)l.append(E('div','yok','Hafıza boş.'));
d.notlar.slice().reverse().forEach(n=>{const r=E('div','not'),g=E('div','gov');g.append(E('span',null,n.m),E('span','alt',(n.t||'')+(n.t?' · ':'')+(K[n.k]||'')));
const x=E('button','sil');x.setAttribute('aria-label','Notu sil');x.innerHTML='<svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="M3 4h10M6 4V2.5h4V4M5 4l.6 9h4.8L11 4" fill="none" stroke="currentColor" stroke-width="1.4"/></svg>';
x.onclick=()=>{if(confirm('#'+n.id+' silinsin mi?\n\n'+n.m))arac('forget',{query:'#'+n.id})};r.append(E('span','no','#'+n.id),g,x);l.append(r)})}
$('ns').textContent=d.notlar.length+' / '+d.notSinir;
if(!ayni('zam',d.zaman)){const l=$('alarmlar');l.innerHTML='';if(!d.zaman.length)l.append(E('div','yok','Kurulu alarm yok.'));
d.zaman.forEach(z=>{const r=E('div','not'),g=E('div','gov');g.append(E('span',null,z.e),E('span','alt',z.tur+' · '+z.s));
const x=E('button','sil');x.setAttribute('aria-label','İptal et');x.innerHTML='<svg width="16" height="16" viewBox="0 0 16 16" aria-hidden="true"><path d="M4 4l8 8M12 4l-8 8" fill="none" stroke="currentColor" stroke-width="1.4"/></svg>';
x.onclick=()=>{if(confirm(z.e+' iptal edilsin mi?'))arac('cancel_timer',{query:'#'+z.id})};r.append(E('span','no','#'+z.id),g,x);l.append(r)})}
if(!ayni('gun',d.gundem||null)){const g=$('gundem');g.innerHTML='';$('gs').textContent=d.gundem?d.gundem.t:'';
if(!d.gundem)g.append(E('div','yok','Henüz gündem çekilmedi.'));else{const k=E('div');k.style.cssText='display:flex;flex-direction:column;gap:10px';
d.gundem.m.split('\n').forEach(s=>{s=s.trim();if(!s)return;if(/^[-•*]\s*/.test(s))k.append(E('div','haber',s.replace(/^[-•*]\s*/,'')));else if(/:$/.test(s)&&s.length<40)k.append(E('div','etiket',s.slice(0,-1)));else k.append(E('div','haber',s))});g.append(k)}}
if(!ayni('hava',d.hava||'')){const h=$('hava');h.innerHTML='';const s=d.hava||'';const y=s.match(/Hava durumu \(([^,]+),/);$('hb').textContent='Hava'+(y?', '+y[1]:'');
const a=s.match(/şu an (-?\d+)°C \(hissedilen (-?\d+)\), ([^,]+), nem %(\d+)/);if(!s)h.append(E('div','yok','Hava henüz alınmadı.'));
else if(!a)h.append(E('div','haber',s));else{const r=E('div');r.style.cssText='display:flex;align-items:baseline;gap:12px;flex-wrap:wrap';r.append(E('span','derece',a[1]+'°'),E('span','sur',a[3]+' · hissedilen '+a[2]+'° · nem %'+a[4]));h.append(r);
const u=E('div','uc');u.style.marginTop='10px';for(const m of s.matchAll(/(Bugün|Yarın|[A-ZÇĞİÖŞÜ][a-zçğıöşü]+): (-?\d+)–(-?\d+)°C/g)){const c=E('div');c.append(E('span',null,m[1]),E('span',null,m[2]+'–'+m[3]+'°'));u.append(c)}if(u.children.length)h.append(u)}}
const U=d.ucret;if(U){const usd=sn=>'~'+fmt(sn/60*U.dkUsd,2)+' $';$('ub').textContent=fmt(U.gunSn/60,1)+' dk · '+usd(U.gunSn);$('ut').textContent=fmt(U.topSn/60,1)+' dk · '+usd(U.topSn);
const AY=['Ocak','Şubat','Mart','Nisan','Mayıs','Haziran','Temmuz','Ağustos','Eylül','Ekim','Kasım','Aralık'];$('usl').textContent=U.bas?(U.bas%100)+' '+AY[Math.floor(U.bas/100)%100-1]+"'"+['tan','tan','tan','dan','tan','dan','dan','tan','den','den','dan','tan'][Math.floor(U.bas/100)%100-1]+' beri':'Toplam';$('uo').textContent=U.oturum+' oturum'}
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
async function durum(){clearTimeout(dT);if(!mesgul){try{const r=await fetch('/durum',{cache:'no-store'});if(r.ok){D=await r.json();ciz()}else if(r.status==401)$('st').textContent='şifre gerekli: sayfayı yenile'}catch(e){ust('Bağlantı yok',"Nova'ya ulaşamıyorum.",'var(--kir)',false)}}const canli=D&&D.durum&&D.durum!=='uyku'&&!D.bakim;dT=setTimeout(durum,document.hidden?10000:(canli?5000:2000))}
const ZK=s=>s.replace(/^\d+\.\d\d /,'');const SINIF=s=>(s=ZK(s),/^\[(sen|nova|uyan|bağ)\]/.test(s)?'k':/^\[(araç|hafıza|zaman|sayfa)\]/.test(s)?'a':'');const UYARI=/HATA|UYARI|hata|alınamadı|geç geldi|kopt|başarısız|reddet|çökme/;
const uyar=(s,f)=>!f||(f=='u'?UYARI.test(s):SINIF(s)==f);
function konusEkle(s){s=ZK(s);let m=s.match(/^\[sen\]  (?:\(yazılı\) )?(.+)$/),n=!m&&s.match(/^\[nova\] (?! )(.+)$/);if(!m&&!n)return false;konus.push([!!n,(m||n)[1]]);if(konus.length>10)konus.shift();return true}
function konusCiz(){const k=$('konus');k.innerHTML='';konus.forEach(([n,t])=>{const r=E('div','konus'+(n?' n':''));r.append(E('div','kim',n?'Nova':'Sen'),E('div','ne',t));k.append(r)});$('ks').textContent=konus.length?'son '+konus.length+' satır':''}
function ekle(t){if(!t)return;const son=L.scrollTop+L.clientHeight>=L.scrollHeight-40;const tum=yarim+t,par=tum.split('\n');yarim=par.pop();let yeni='',kd=false;
for(const s of par){satirlar.push(s);if(konusEkle(s))kd=true;if(uyar(s,filtre))yeni+=s+'\n'}if(satirlar.length>8000)satirlar=satirlar.slice(-6000);
if(yeni){L.append(yeni);if(L.textContent.length>600000){L.textContent=satirlar.filter(s=>uyar(s,filtre)).slice(-4000).join('\n')+'\n'}}if(kd)konusCiz();if(son)L.scrollTop=L.scrollHeight}
function yenidenCiz(){L.textContent=satirlar.filter(s=>uyar(s,filtre)).slice(-4000).join('\n')+'\n';L.scrollTop=L.scrollHeight}
async function kayit(){if(ucusta)return;ucusta=true;clearTimeout(lT);if(!mesgul){try{const r=await fetch('/log?from='+pos,{cache:'no-store'});
if(r.status==401)$('st').textContent='şifre gerekli: sayfayı yenile';else{const n=+r.headers.get('X-Next');if(r.headers.get('X-Skip'))ekle('[… kaydın bir kısmı atlandı …]\n');if(n<pos)ekle('--- kart yeniden başladı ---\n');
ekle(dec.decode(await r.arrayBuffer(),{stream:true}));pos=n;const h=(r.headers.get('X-Info')||'').split('|');$('st').textContent='bağlı'+(h[1]?' · '+h[1]+' dk açık · iç RAM '+h[2]+' KB':'')}}
catch(e){$('st').textContent='bağlantı yok, yeniden deneniyor…'}}ucusta=false;const canli=D&&D.durum&&D.durum!=='uyku'&&!D.bakim;lT=setTimeout(kayit,document.hidden?4000:(canli?1500:700))}
document.addEventListener('visibilitychange',()=>{if(!document.hidden){kayit();durum();hiz()}});
$('cip').querySelectorAll('[data-f]').forEach(b=>b.onclick=()=>{filtre=b.dataset.f;$('cip').querySelectorAll('[data-f]').forEach(x=>x.classList.toggle('on',x==b));yenidenCiz()});
$('indir').onclick=()=>{const a=E('a'),d=new Date(),z=x=>String(x).padStart(2,'0');a.href=URL.createObjectURL(new Blob([satirlar.join('\n')+'\n'+yarim],{type:'text/plain'}));
a.download='nova_kayit_'+d.getFullYear()+z(d.getMonth()+1)+z(d.getDate())+'_'+z(d.getHours())+z(d.getMinutes())+'.txt';a.click()};
$('uyan').onclick=()=>cmd('w');$('kapat').onclick=()=>cmd('x');
const I=$('sor');$('gonder').onclick=()=>{const v=I.value.trim();I.value='';if(!v)return;post('/say?t='+encodeURIComponent(v)).then(()=>bildir('Soru gitti; cevap sesli gelecek.')).catch(()=>bildir('Gönderilemedi'))};
I.onkeydown=e=>{if(e.key==='Enter')$('gonder').click()};
for(const [id,ad] of [['ses','set_volume'],['par','set_brightness']]){const r=$(id);r.oninput=()=>{dokun[id]=Date.now();$(id+'D').textContent='%'+r.value};r.onchange=()=>{dokun[id]=Date.now();arac(ad,{level:+r.value})}}
[...$('uyk').children].forEach((b,i)=>b.onclick=()=>arac('change_setting',{setting:'wake_sensitivity',value:['off','normal','sensitive','very_sensitive'][i]}));
$('ayr').onclick=()=>arac('change_setting',{setting:'detailed_log',value:$('ayr').classList.contains('on')?'off':'on'});
$('kesm').onclick=()=>arac('change_setting',{setting:'cut_by_model',value:$('kesm').getAttribute('aria-pressed')=='true'?'off':'on'});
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
F.onchange=()=>{const f=F.files[0];F.value='';if(!f)return;if(!/\.bin$/i.test(f.name)||/merged|bootloader|partitions/i.test(f.name)){bildir('Bu dosya olmaz: build klasöründeki nova_<sürüm>_idf_rtc.bin dosyasını seç.');return}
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
// renkler: panel de aynı çifti giyer
const CIFT=[['#470061','#ff5900'],['#a855f7','#ff6b1a'],['#2f6bff','#ff4d5e'],['#1f3fd6','#28d7c4'],['#00b8a9','#ffb000'],['#ff3d81','#4d7cff'],['#7bd63a','#6a4dff']];
const parlat=(h,k)=>'#'+[1,3,5].map(i=>{const v=parseInt(h.substr(i,2),16);return Math.round(v+(255-v)*k).toString(16).padStart(2,'0')}).join('');
// koyu renk panelin zemininde kaybolmasın: okunana kadar açılır (k: en az karşıtlık)
const okunur=(h,k)=>{const p=c=>[1,3,5].reduce((t,i,j)=>{const v=parseInt(c.substr(i,2),16)/255;return t+[.2126,.7152,.0722][j]*(v<=.04045?v/12.92:((v+.055)/1.055)**2.4)},0);let o=h;for(let i=1;i<20&&(p(o)+.05)/.056<k;i++)o=parlat(h,i*.05);return o};
function renkGiy(s,n){const r=document.documentElement.style;r.setProperty('--sen',okunur(s,3));r.setProperty('--nova',okunur(n,3));r.setProperty('--sy',okunur(parlat(s,.5),6));r.setProperty('--ny',okunur(parlat(n,.45),6));[...$('rh').children].forEach((b,i)=>b.setAttribute('aria-pressed',CIFT[i][0]==s&&CIFT[i][1]==n))}
function renkYolla(){const s=$('rs').value,n=$('rn').value;dokun.renk=Date.now();renkGiy(s,n);arac('renk',{sen:s,nova:n})}
CIFT.forEach(([s,n],i)=>{const b=E('button','cift');b.setAttribute('aria-label','Hazır çift '+(i+1));for(const c of [s,n]){const x=E('i');x.style.background=c;b.append(x)}b.onclick=()=>{$('rs').value=s;$('rn').value=n;renkYolla()};$('rh').append(b)});
for(const id of ['rs','rn']){$(id).oninput=()=>{dokun.renk=Date.now();renkGiy($('rs').value,$('rn').value)};$(id).onchange=renkYolla}
// OpenAI anahtarı
$('ab').onclick=async()=>{const v=$('ai').value.trim();if(!/^sk-[\w-]{17,217}$/.test(v)){bildir('"sk-" ile başlayan tam anahtarı yapıştır.');return}if(!confirm('Karttaki OpenAI anahtarı değişsin ve Nova yeniden başlasın mı? Eski anahtar silinir.'))return;
$('ai').value='';try{const r=await fetch('/anahtar',{method:'POST',headers:{'X-Nova':'1'},body:new URLSearchParams({a:v}),cache:'no-store'});bildir(await r.text())}catch(e){bildir('Gönderilemedi: '+e.message)}};
// Hız sekmesi
let hT=0;const ms=v=>v>=9950?fmt(v/1000,1)+' sn':fmt(v,0)+' ms',once_=s=>s<90?s+' sn':s<5400?Math.round(s/60)+' dk':Math.round(s/3600)+' sa',orta=a=>{a=a.slice().sort((x,y)=>x-y);return a.length?a.length%2?a[a.length>>1]:(a[a.length/2-1]+a[a.length/2])/2:0};
function cub(par,top){const y=E('div','yol');let x=0;for(const [v,c] of par){const i=E('i',c);i.style.left=x/top*100+'%';i.style.width=v/top*100+'%';y.append(i);x+=v}return y}
function hizCiz(h){const A=h.acilis,C=h.cevap,B=h.asama==1||h.asama==2;const s=$('zs');s.innerHTML='';
if(A.length){const [,ad,tl,ka,su,to,on,ks,rtc,de]=A[0],kal=Math.max(0,to-ad-tl-ka-su);const L=rtc?[['Bağlantı (WebRTC)',ka,'g']]:[['Adres ve TCP',ad,'g'],[ks?'Şifreleme (kısa)':'Şifreleme (tam)',tl,'g'],['WebSocket açılışı',ka,'g']];L.push(['Sunucunun hazırlığı',su,'k']);
if(kal>20)L.unshift([de>1?'Önceki denemeler':'Başlama payı',kal,'g']);let x=0;for(const [n,v,c] of L){const y=E('div','yol'),i=E('i',c);i.style.left=x/to*100+'%';i.style.width=Math.min(v/to*100,100-x/to*100)+'%';y.append(i);const q=E('div','sr');q.append(E('span',null,n),y,E('span','d',ms(v)));s.append(q);x+=v}
$('zb').textContent=B?(h.asama==1?'Bağlanıyor…':'Sunucuyu bekliyor…'):ms(to)+' içinde hazır';$('za').textContent='Uyanmadan "konuşabilirsin"e, '+once_(A[0][0])+' önce'+(de>1?', '+de+'. denemede':'')+(on?'. Bu sırada söylediğin '+fmt(on/1000,1)+' sn ses modele gitti.':'.')}
else if(B)$('zb').textContent='Bağlanıyor…';
const g=$('zg');g.innerHTML='';const mt=Math.max(1,...A.map(a=>a[5]));A.forEach(a=>g.append(E('span','sur',once_(a[0])),cub([[a[5]-a[4],'g'],[a[4],'k']],mt),E('span','d',ms(a[5]))));if(!A.length)g.append(E('span','sur','yok'));
const l=$('zl');l.innerHTML='';const mc=Math.max(1,...C.map(c=>c[3]));C.slice(0,12).forEach(c=>l.append(E('span','sur',once_(c[0])),cub([[c[2],'g'],[c[3]-c[2],'']],mc),E('span','d',ms(c[3]))));if(!C.length)l.append(E('span','sur','yok'));
$('zo').textContent=C.length?'ortanca '+ms(orta(C.map(c=>c[3])))+', son '+C.length+' cevap':''}
async function hiz(){clearTimeout(hT);if($('hizS').hidden||document.hidden)return;let b=2500;if(!mesgul){try{const r=await fetch('/hiz',{cache:'no-store'});if(r.ok){const h=await r.json();hizCiz(h);if(h.asama)b=h.asama<3?700:1500}}catch(e){}}hT=setTimeout(hiz,b)}
// sekmeler
const SK=[...document.querySelectorAll('nav [data-s]')];
function sekme(id){if(!SK.some(b=>b.dataset.s==id))id='nova';SK.forEach(b=>{const on=b.dataset.s==id;b.setAttribute('aria-selected',on);b.tabIndex=on?0:-1;$(b.dataset.s).hidden=!on});if(id=='kayitS')L.scrollTop=L.scrollHeight;hiz()}
SK.forEach((b,i)=>{b.onclick=()=>{sekme(b.dataset.s);try{history.replaceState(null,'','#s-'+b.dataset.s)}catch(e){}scrollTo(0,0)};b.onkeydown=e=>{const y={ArrowDown:1,ArrowRight:1,ArrowUp:-1,ArrowLeft:-1}[e.key];if(y){e.preventDefault();const n=SK[(i+y+SK.length)%SK.length];n.focus();n.click()}}});
sekme(location.hash.slice(3));kayit();durum();
</script></body></html>)HTML";
