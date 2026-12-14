#pragma once
#include <Arduino.h>
static const char SHOP_RF_PAGE[] PROGMEM=R"WAYNEHTML(
<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>ShopShell engineering console</title>
<style>
:root{color-scheme:dark}*{box-sizing:border-box}body{margin:0;background:#10161b;color:#edf3f5;font:16px system-ui,sans-serif}main{max-width:1100px;margin:auto;padding:20px}h1{font-size:1.7rem;margin:6px 0}h2{font-size:1.2rem}p{line-height:1.45}small{color:#9eafb9}a{color:#91cdd1}section{border:1px solid #394852;border-radius:12px;background:#1c262e;padding:16px;margin:14px 0}.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(145px,1fr));gap:10px;margin-top:12px}.fans{display:grid;grid-template-columns:repeat(auto-fit,minmax(290px,1fr));gap:14px}.fans section{margin:0}button,select{font:inherit;border:1px solid #526570;border-radius:8px;background:#273742;color:#edf3f5;padding:13px;min-height:48px}button{cursor:pointer;touch-action:manipulation}button:active{background:#3e5663}button:disabled{opacity:.45;cursor:not-allowed}label{display:inline-flex;flex-direction:column;gap:5px;margin:4px 8px 4px 0}pre{white-space:pre-wrap;overflow-wrap:anywhere;font:13px ui-monospace,monospace}.pass{border-color:#559b73}.fail{border-color:#cf8d7e}#result{font-weight:600}.controls{display:flex;gap:8px;flex-wrap:wrap}.controls button{flex:1}
</style></head><body><main>
<h1>ShopShell engineering console</h1><small>v3.7 / local commissioning · 433.920 MHz OOK</small>
<section><h2>Radio and test parameters</h2><div id="radio">Reading radio status...</div>
<label>TX power<select id="power"><option value="-20">-20 dBm</option><option value="-15">-15 dBm</option><option value="-10">-10 dBm</option><option value="0" selected>0 dBm</option></select></label>
<label>Repetitions<select id="repeats"><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option><option selected>8</option><option>9</option><option>10</option></select></label>
<label>Fan/light counter<select id="counter"><option value="">Automatic</option><option>0</option><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option></select></label>
<p id="result" role="status">No command issued.</p><pre id="details"></pre>
<div class="controls"><button id="pass" disabled>Physical pass</button><button id="fail" disabled>No response / fail</button><button id="uncertain" disabled>Indeterminate</button></div>
<small>RF completion is not fan-state feedback. Observe target and other fan. Timer expiry requires a separate observation.</small></section>
<div class="fans"><section><h2>Shop fan — no light</h2><small>UU2022 / FFA562 · 14 captured commands</small><div class="grid" id="shop"></div></section>
<section><h2>Shop fan — with light</h2><small>Fan32 / 31B9 · 15 captured commands</small><div class="grid" id="shop_light"></div></section></div>
<section><h2>Klipsch R-15PM - wired speaker control</h2><small>All 15 known commands. Relative controls and toggles have no speaker-state feedback. Next-track code remains unknown.</small>
<div id="klipschradio">Reading speaker status...</div><p><button id="kbaseline">Run volume baseline (35 up / 25 down)</button></p><pre id="kboot">Reading baseline status...</pre>
<label>Press count (repeatable commands)<select id="kcount"><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option><option>6</option><option>7</option><option>8</option><option>9</option><option>10</option></select></label>
<label>NEC repeats<select id="krepeats"><option>0</option><option>1</option><option>2</option><option>3</option><option>4</option><option>5</option></select></label>
<div class="grid" id="klipsch"></div>
<p><label>Manual NEC command (hex)<input id="kmanual" placeholder="0xNN" maxlength="4" style="font:inherit;padding:12px;max-width:140px"></label><button id="ksend" disabled>Send manual NEC once</button> <button id="kstatus">Refresh status</button></p>
<pre id="kresult"></pre><small>Manual NEC is an explicit experiment. Use the known command buttons for normal operation.</small></section>

<section><h2>Existing ShopShell systems</h2><div class="grid"><button data-api="/viewsonic/power/on">Display on</button><button data-api="/viewsonic/standby">Display standby</button><button data-api="/viewsonic/input/dp">DisplayPort</button><button data-api="/viewsonic/input/hdmi1">HDMI 1</button><button data-api="/viewsonic/mute/on">Mute display</button><button data-api="/viewsonic/mute/off">Unmute display</button><button data-api="/extron/input/1">Extron input 1</button><button data-api="/extron/input/2">Extron input 2</button></div>
<p><a href="/klipsch/remote">Klipsch full remote</a> · <a href="/health">Health</a> · <a href="/viewsonic/status">Display status</a> · <a href="/extron/status">Extron status</a> · <a href="/ir/last">IR diagnostic</a></p><pre id="other"></pre><small>System shutdown excluded from test console; existing API unchanged.</small></section>
<section><h2>Physical validation log</h2><p id="coverage"></p><div class="controls"><button id="export">Export JSON</button><button id="clear">Clear browser log</button></div><pre id="history"></pre><small>Browser-local storage only. Export before clearing or changing devices.</small></section>
</main><script>
const $=id=>document.getElementById(id),key='wayne-shop-rf-v35';
let log=[],catalog={},active=false,ready=false,last=null;
try{log=JSON.parse(localStorage.getItem(key)||'[]');if(!Array.isArray(log))log=[]}catch(e){}
const label=s=>s.replace(/_/g,' ').replace(/\b\w/g,c=>c.toUpperCase());
function save(){try{localStorage.setItem(key,JSON.stringify(log))}catch(e){$('result').textContent+=' (storage unavailable; export log)'}render()}
function render(){
 const commands=Object.entries(catalog).flatMap(([d,cs])=>cs.map(c=>d+'/'+c)),latest={};
 for(const x of log)latest[x.device+'/'+x.cmd]=x.observation;
 $('coverage').textContent=commands.filter(x=>latest[x]==='pass').length+' / '+commands.length+' commands last observed as pass';
 $('history').textContent=log.slice(-20).reverse().map(x=>x.time+'  '+x.device+' / '+x.cmd+'  '+x.observation+'  '+x.packets+'  '+x.power+' dBm x'+x.repeats).join('\n')||'No observations recorded.';
 document.querySelectorAll('[data-fan]').forEach(b=>{const v=latest[b.dataset.fan+'/'+b.dataset.cmd];b.className=v==='pass'?'pass':v==='fail'?'fail':'';b.textContent=label(b.dataset.cmd)+(v?' · '+v:'');b.disabled=active||!!last||!ready});
}
function obs(on){['pass','fail','uncertain'].forEach(id=>$(id).disabled=!on)}
async function json(path,options){const r=await fetch(path,{cache:'no-store',...options});const d=await r.json();if(!r.ok)throw Error(d.error||r.status);return d}
async function status(){const d=await json('/rf/status');ready=d.radio_ready&&!d.busy&&!d.updating;$('radio').textContent=(d.radio_ready?'CC1101 ready':'CC1101 unavailable')+' | '+(d.busy?'TX busy':'TX idle')+' | Next Fan32 counter '+d.counter+' | version 0x'+Number(d.version_register).toString(16);render();return d}
async function transmit(device,cmd){
 if(active||last||!ready)return;active=true;render();obs(false);
 const repeats=Number($('repeats').value),power=Number($('power').value);
 const args=new URLSearchParams({device,cmd,repeats,power});if(device==='shop_light'&&$('counter').value!=='')args.set('counter',$('counter').value);
 $('result').textContent='Sending '+label(cmd)+' to '+device+'...';$('details').textContent='';
 try{
  const r=await json('/rf/send',{method:'POST',headers:{'X-Wayne-RF':'1'},body:args});
  let d;for(let i=0;i<30;i++){await new Promise(r=>setTimeout(r,150));d=await status();if(!d.busy&&d.tx_id===r.tx_id)break}
  $('details').textContent=JSON.stringify(d,null,2);
  if(!d||d.tx_id!==r.tx_id||d.result!=='sent_unverified')throw Error('TX completion not confirmed');
  last={time:new Date().toISOString(),device,cmd,packets:r.packets,power,repeats,tx_id:r.tx_id};
  $('result').textContent='RF sent — observe physical response.';obs(true);
 }catch(e){$('result').textContent='Error: '+e.message+'; inspect status before retrying.'}
 finally{active=false;render()}
}
for(const id of ['pass','fail','uncertain'])$(id).onclick=()=>{if(!last)return;log.push({...last,observation:id});last=null;obs(false);$('result').textContent='Observation recorded: '+id;save()};
$('export').onclick=()=>{const u=URL.createObjectURL(new Blob([JSON.stringify(log,null,2)],{type:'application/json'}));const a=document.createElement('a');a.href=u;a.download='shopshell-rf-validation.json';a.click();setTimeout(()=>URL.revokeObjectURL(u),1000)};
$('clear').onclick=()=>{if(confirm('Clear all browser validation observations?')){log=[];save()}};
document.querySelectorAll('[data-api]').forEach(b=>b.onclick=async()=>{b.disabled=true;try{$('other').textContent=JSON.stringify(await json(b.dataset.api,{method:'POST'}),null,2)}catch(e){$('other').textContent=e.message}finally{b.disabled=false}});
(async()=>{try{catalog=await json('/rf/commands');for(const [device,commands] of Object.entries(catalog))for(const cmd of commands){const b=document.createElement('button');b.dataset.fan=device;b.dataset.cmd=cmd;b.textContent=label(cmd);b.disabled=true;b.onclick=()=>transmit(device,cmd);$(device).appendChild(b)}await status()}catch(e){$('radio').textContent=e.message}})();
setInterval(()=>{if(!active)status().catch(e=>{ready=false;$('radio').textContent=e.message;render()})},3000);


let kBusy=false,kReady=false;
async function kStatus(){try{const d=await json('/klipsch/status');kReady=d.output_ready;$('klipschradio').textContent=(kReady?'Wired NEC ready':'Wired NEC unavailable')+' | Queue '+d.queue_depth+' | Sent '+d.commands_sent;return d}catch(e){kReady=false;$('klipschradio').textContent=e.message}finally{document.querySelectorAll('[data-klipsch]').forEach(b=>b.disabled=kBusy||!kReady);$('ksend').disabled=kBusy||!kReady}}
async function kSend(path,count=1,repeats=0){
 if(kBusy||!kReady)return;kBusy=true;await kStatus();
 try{const sep=path.includes('?')?'&':'?';const d=await json(path+sep+new URLSearchParams({count,repeats}),{method:'POST'});$('kresult').textContent='Accepted into wired NEC queue (speaker response unverified)\n'+JSON.stringify(d,null,2)}
 catch(e){$('kresult').textContent='Error: '+e.message}
 finally{kBusy=false;await kStatus()}
}
$('kstatus').onclick=()=>kStatus();
async function bootStatus(){try{const d=await json('/system/startup/status');const done=d.audio_stage==='complete'||d.audio_stage==='failed';$('kbaseline').disabled=!done; $('kboot').textContent=d.audio_stage+' | Up '+d.volume_up_sent+'/35 | Down '+d.volume_down_sent+'/25 | Optical '+d.optical_sent+'/1 | Min gap '+(d.min_press_gap_us/1000).toFixed(1)+' ms';}catch(e){$('kbaseline').disabled=true;$('kboot').textContent=e.message}}
$('kbaseline').onclick=async()=>{if(!confirm('This briefly drives the speakers to maximum volume. Pause playback first. Continue?'))return;$('kbaseline').disabled=true;try{await json('/system/audio/bootstrap',{method:'POST'})}catch(e){$('kboot').textContent=e.message}finally{await bootStatus()}};
bootStatus();setInterval(bootStatus,1000);
$('ksend').onclick=()=>{const v=$('kmanual').value.trim();if(!/^0x[0-9a-f]{1,2}$/i.test(v)){$('kresult').textContent='Enter a byte such as 0x1C';return}kSend('/klipsch/nec?cmd='+encodeURIComponent(v))};
(async()=>{try{const d=await json('/klipsch/commands');for(const c of d.commands){const b=document.createElement('button');b.textContent=c.label;b.dataset.klipsch='1';b.disabled=true;b.title=c.command+' / '+c.source;b.onclick=()=>kSend(c.path,c.repeatable?Number($('kcount').value):1,c.repeatable?Number($('krepeats').value):0);$('klipsch').appendChild(b)}await kStatus()}catch(e){$('klipschradio').textContent=e.message}})();
setInterval(()=>{if(!kBusy)kStatus()},5000);
</script></body></html>
)WAYNEHTML";
