/**
 * Minimal built-in control page (served from flash at "/").
 */
#pragma once

#include <Arduino.h>

static const char WEB_PAGE[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>RGBWW Controller</title>
<style>
:root{--bg:#f4f5f7;--card:#fff;--fg:#1d2330;--muted:#6b7385;--line:#dde1e8;--accent:#2f6fde}
@media(prefers-color-scheme:dark){:root{--bg:#14171d;--card:#1d222b;--fg:#e6e9ef;--muted:#949cad;--line:#2d3440;--accent:#5b8ff0}}
*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--fg)}
main{max-width:520px;margin:0 auto;padding:16px}h1{font-size:20px;margin:4px 0 16px}
h2{font-size:13px;text-transform:uppercase;letter-spacing:.06em;color:var(--muted);margin:0 0 12px}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:16px;margin-bottom:14px}
label{display:block;font-size:13px;color:var(--muted);margin:10px 0 4px}
input[type=range]{width:100%}input[type=text],input[type=password],select{width:100%;padding:8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);color:var(--fg);font:inherit}
input[type=color]{width:100%;height:44px;border:1px solid var(--line);border-radius:6px;background:none;padding:2px}
button{font:inherit;padding:8px 14px;border-radius:6px;border:1px solid var(--line);background:var(--bg);color:var(--fg);cursor:pointer}
button.primary{background:var(--accent);border-color:var(--accent);color:#fff}
.row{display:flex;gap:8px;align-items:center;flex-wrap:wrap}.grow{flex:1}
.kv{display:grid;grid-template-columns:auto 1fr;gap:2px 12px;font-size:13px}.kv span:nth-child(odd){color:var(--muted)}
#msg{font-size:13px;color:var(--muted);min-height:18px}
</style></head><body><main>
<h1 id="title">RGBWW Controller</h1>

<section><h2>Light</h2>
<div class="row"><button class="primary" id="power">Toggle</button><span id="state" class="grow"></span></div>
<label>Colour</label><input type="color" id="color" value="#ffffff">
<label>Brightness <span id="briv"></span></label><input type="range" id="bri" min="0" max="100">
<label>White (Kelvin) <span id="ctv"></span></label><input type="range" id="ct" min="2000" max="6500" step="50">
<div class="row" style="margin-top:12px"><button id="white">Set white</button><button id="test">Test channels</button></div>
</section>

<section><h2>Hue / Alexa</h2>
<label>Device name (as shown in Alexa)</label><input type="text" id="huename">
<label><input type="checkbox" id="hueon"> Hue bridge emulation enabled</label>
<div class="row" style="margin-top:8px"><button class="primary" id="huesave">Save</button></div>
</section>

<section><h2>WiFi</h2><div class="kv" id="wifistate"></div>
<label>Network</label>
<div class="row"><select id="ssids" class="grow"></select><button id="scan">Scan</button></div>
<label>SSID</label><input type="text" id="ssid">
<label>Password</label><input type="password" id="pass" placeholder="required when changing the network">
<div class="row" style="margin-top:8px"><button class="primary" id="connect">Connect</button></div>
</section>

<section><h2>Device</h2><div class="kv" id="info"></div>
<div class="row" style="margin-top:12px"><button id="restart">Restart</button></div></section>
<div id="msg"></div>
</main><script>
const $=id=>document.getElementById(id);
const msg=t=>{$('msg').textContent=t};
async function api(path,body){
  const o=body===undefined?{}:{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)};
  const r=await fetch(path,o);const j=await r.json().catch(()=>({}));
  if(!r.ok)throw new Error(j.error||r.status);return j;
}
function hsv2hex(h,s,v){s/=100;v/=100;const f=n=>{const k=(n+h/60)%6;return v-v*s*Math.max(Math.min(k,4-k,1),0)};
  return '#'+[f(5),f(3),f(1)].map(x=>Math.round(x*255).toString(16).padStart(2,'0')).join('')}
function hex2hs(hex){const n=parseInt(hex.slice(1),16),r=(n>>16&255)/255,g=(n>>8&255)/255,b=(n&255)/255;
  const mx=Math.max(r,g,b),mn=Math.min(r,g,b),d=mx-mn;let h=0;
  if(d){h=mx==r?((g-b)/d)%6:mx==g?(b-r)/d+2:(r-g)/d+4;h*=60;if(h<0)h+=360}
  return{h,s:mx?d/mx*100:0}}
let cur={h:0,s:0,v:0,ct:2700},wwK=2700,lastPick=0,curSsid='';
const esc=x=>String(x).replace(/&/g,'&amp;').replace(/</g,'&lt;');
const kv=rows=>rows.map(r=>`<span>${r[0]}</span><span>${esc(r[1])}</span>`).join('');
// Show the target state (what was set), not the in-flight fade value.
async function load(){
  const c=await api('/color'),t=c.target;
  cur={h:+t.h,s:+t.s,v:+t.v,ct:+t.ct||wwK};
  $('state').textContent=c.on?'On':'Off';
  $('bri').value=cur.v;$('briv').textContent=Math.round(cur.v)+' %';
  $('ct').value=cur.ct;$('ctv').textContent=cur.ct+' K';
  if(cur.s>0&&Date.now()-lastPick>1500)$('color').value=hsv2hex(cur.h,cur.s,100);
}
async function loadInfo(){
  const [i,cfg]=await Promise.all([api('/info'),api('/config')]);
  wwK=cfg.color.colortemp.ww||2700;
  $('huename').value=cfg.hue.name;$('hueon').checked=cfg.hue.enabled;$('title').textContent=cfg.hue.name;
  const c=i.connection;
  $('info').innerHTML=kv([['Firmware',i.firmware+' '+i.version+' ('+i.git_version+')'],['IP',c.ip],['Hostname',c.hostname+'.local'],
    ['Uptime',Math.round(i.uptime/60)+' min'],['Free heap',i.heap_free+' B']]);
  $('wifistate').innerHTML=kv([['Status',c.connected?'Connected':'Not connected'+(c.error?' ('+c.error+')':'')],
    ['Network',c.ssid||'-'],['Station',c.station+(c.bssid?' ('+c.bssid+', ch '+c.channel+')':'')],
    ['Signal',c.connected?c.rssi+' dBm':'-'],['Setup AP',c.ap_active?'active':'off']]);
  curSsid=c.ssid||'';
  if(!$('ssids').options.length)$('ssids').innerHTML=curSsid?`<option>${esc(curSsid)}</option>`:'<option value="">(press Scan)</option>';
  if(!$('ssid').value)$('ssid').value=curSsid;
}
// One request in flight at a time; only the latest pending change is sent.
let busy=false,pending=null;
function send(b){
  pending=Object.assign({t:300},b);
  if(busy)return;
  busy=true;const body=pending;pending=null;
  api('/color',body).catch(e=>msg(e.message)).finally(()=>{busy=false;pending?send(pending):load().catch(()=>{})});
}
$('power').onclick=()=>api('/toggle',{}).then(load);
$('color').oninput=e=>{lastPick=Date.now();const hs=hex2hs(e.target.value);send({hsv:{h:hs.h,s:hs.s,v:cur.v||100}})};
$('bri').oninput=e=>{$('briv').textContent=e.target.value+' %'};
$('bri').onchange=e=>send({hsv:{v:+e.target.value}});
$('ct').oninput=e=>{$('ctv').textContent=e.target.value+' K'};
$('ct').onchange=e=>send({hsv:{s:0,ct:+e.target.value,v:cur.v||100}});
$('white').onclick=()=>send({hsv:{s:0,ct:+$('ct').value,v:cur.v||100}});
$('test').onclick=()=>api('/system',{cmd:'test_channels'});
$('huesave').onclick=()=>api('/config',{hue:{name:$('huename').value,enabled:$('hueon').checked}})
  .then(()=>{msg('Saved. Ask Alexa to "discover devices" after renaming.');loadInfo()}).catch(e=>msg(e.message));
$('scan').onclick=async()=>{await api('/scan_networks',{});msg('Scanning...');
  for(let i=0;i<10;i++){await new Promise(r=>setTimeout(r,1500));const n=await api('/networks');
    if(!n.scanning){const seen=new Set(),list=n.available.sort((a,b)=>b.signal-a.signal)
        .filter(x=>x.ssid&&!seen.has(x.ssid)&&seen.add(x.ssid));
      $('ssids').innerHTML=list.map(x=>`<option value="${esc(x.ssid)}"${x.ssid==curSsid?' selected':''}>${esc(x.ssid)} (${x.signal} dBm${x.ssid==curSsid?', connected':''})</option>`).join('');
      $('ssid').value=$('ssids').value;msg('');return}}
  msg('Scan timed out')};
$('ssids').onchange=e=>{$('ssid').value=e.target.value;$('pass').value=''};
// Poll until connected or the firmware gives up (retries paused => retry_in_s).
// Requests may fail while the AP follows the station to the new channel.
const hint=e=>/ 201$/.test(e)?': network not found':/ (15|202|204)$/.test(e)?': wrong password?':'';
$('connect').onclick=async()=>{const ssid=$('ssid').value;
  try{await api('/connect',{ssid,password:$('pass').value})}catch(e){return msg(e.message)}
  msg('Connecting to '+ssid+'...');
  for(let i=0;i<40;i++){await new Promise(r=>setTimeout(r,2000));   // 80 s > WIFI_CONNECT_TIMEOUT_MS
    let c;try{c=(await api('/info')).connection}catch(e){continue}
    if(c.connected&&c.ssid==ssid){loadInfo().catch(()=>{});
      return msg(`Connected to ${ssid}, IP ${c.ip}. The setup access point closes in one minute; then join ${ssid} and open http://${c.ip}/ or http://${c.hostname}.local/`)}
    if(c.retry_in_s!==undefined){loadInfo().catch(()=>{});
      return msg(`Could not connect to ${ssid}`+(c.error?` (${c.error}${hint(c.error)})`:'')+'. Check name and password and try again.')}}
  loadInfo().catch(()=>{});msg('No result yet - see the WiFi status above.')};
$('restart').onclick=()=>confirm('Restart the controller?')&&api('/system',{cmd:'restart'}).then(()=>msg('Restarting...'));
loadInfo().catch(()=>{}).finally(()=>load().catch(e=>msg(e.message)));
</script></body></html>)HTML";
