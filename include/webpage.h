#pragma once
// Single-page web UI. Self-contained (no CDN), so it works on the setup access
// point without internet.

static const char WEB_PAGE[] = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tube furnace</title>
<style>
:root{color-scheme:dark;--bg:#111417;--panel:#1a1f24;--ink:#e8ecef;--mute:#8b969f;--line:#2c343c;--tc1:#ff8a3d;--tc2:#4fb3ff;--on:#d93638}
*{box-sizing:border-box;min-width:0}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,sans-serif}
main{max-width:980px;margin:0 auto;padding:16px}
header{display:flex;justify-content:space-between;align-items:baseline;flex-wrap:wrap;gap:4px 16px}
h1{font-size:28px;margin:0}
.mute{color:var(--mute);font-size:14px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(220px,1fr));gap:12px;margin:16px 0}
.card{background:var(--panel);border-radius:10px;padding:14px}
.big{font-size:clamp(36px,8vw,52px);font-weight:700;font-variant-numeric:tabular-nums;line-height:1.1}
.t1{color:var(--tc1)}.t2{color:var(--tc2)}
button{font:inherit;border:0;border-radius:10px;padding:10px 16px;cursor:pointer;background:#39424b;color:#fff;min-height:44px}
button:focus-visible,input:focus-visible{outline:2px solid var(--tc2);outline-offset:2px}
.modes{display:grid;grid-template-columns:1fr 1fr;gap:8px}
.modes button{font-size:20px;font-weight:700;min-height:64px}
#man.on{background:var(--on)}#auto.on{background:#dc6e00}
.kv{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:8px;margin-top:12px}
.kv b{display:block;font-size:20px;font-variant-numeric:tabular-nums}
.kv .knob{color:#ffd43b}
#trip{color:#ff7b7b;min-height:1.4em;margin-top:8px}
.bar{display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px;margin-bottom:8px}
.key{display:inline-block;width:14px;height:3px;vertical-align:middle;margin:0 4px 0 10px}
.ranges button{min-height:36px;padding:4px 12px;background:transparent;border:1px solid var(--line)}
.ranges button.sel{background:#39424b}
canvas{width:100%;height:320px;display:block}
details{background:var(--panel);border-radius:10px;padding:4px 14px;margin-top:12px}
summary{cursor:pointer;font-weight:600;padding:10px 0}
form{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:4px 16px;padding-bottom:14px}
label{display:block;margin:8px 0 2px;font-size:14px;color:var(--mute)}
input{font:inherit;width:100%;padding:9px;border-radius:8px;border:1px solid var(--line);background:#0d1013;color:var(--ink)}
.full{grid-column:1/-1}
.warn{background:#4a3410;color:#ffd58a;padding:10px 14px;border-radius:10px;margin-top:12px}
.msg{margin-left:12px}
</style></head><body><main>
<header><h1>Tube furnace</h1><span class="mute" id="net">connecting…</span></header>
<div id="warn" class="warn" hidden>The default web password is still set. Anyone on this network can control the heater: change it under Settings.</div>
<div class="grid">
<div class="card"><div class="mute">TC1 °C</div><div class="big t1" id="tc1">–</div></div>
<div class="card"><div class="mute">TC2 °C</div><div class="big t2" id="tc2">–</div></div>
<div class="card"><div class="modes"><button id="man">Manual</button><button id="auto">Auto</button></div>
<div class="kv"><div><span class="mute">Target</span><b class="knob" id="target">–</b></div><div><span class="mute">Max rate</span><b class="knob" id="rate">–</b></div><div><span class="mute">Setpoint</span><b id="sp">–</b></div><div><span class="mute">Power</span><b id="power">–</b></div></div>
<div id="trip"></div><div class="mute">Target and max rate are set with the knobs on the furnace. <span id="ain"></span></div></div>
</div>
<div class="card">
<div class="bar"><span class="mute">Temperature °C<span class="key" style="background:var(--tc1)"></span>TC1<span class="key" style="background:var(--tc2)"></span>TC2<span class="key" style="border-top:2px dashed #e8ecef;height:0"></span>setpoint<span class="key" style="background:rgba(217,54,56,.5);height:10px"></span>heater power</span>
<span class="ranges" id="ranges"></span></div>
<canvas id="ch"></canvas>
</div>
<details><summary>Settings</summary>
<form id="cfg">
<div><label for="sta_ssid">WiFi network to join (blank = access point only)</label><input id="sta_ssid" name="sta_ssid" maxlength="32" autocomplete="off"></div>
<div><label for="sta_pass">WiFi password (blank = keep)</label><input id="sta_pass" name="sta_pass" type="password" maxlength="63" autocomplete="new-password"></div>
<div><label for="ap_ssid">Setup access point name</label><input id="ap_ssid" name="ap_ssid" maxlength="32" required></div>
<div><label for="ap_pass">Setup access point password (blank = keep)</label><input id="ap_pass" name="ap_pass" type="password" maxlength="63" autocomplete="new-password"></div>
<div><label for="host">Hostname (.local)</label><input id="host" name="host" maxlength="32" pattern="[A-Za-z0-9-]+" required></div>
<div></div>
<div><label for="user">Web and OTA user</label><input id="user" name="user" required autocomplete="off"></div>
<div><label for="pass">Web and OTA password (blank = keep)</label><input id="pass" name="pass" type="password" autocomplete="new-password"></div>
<div class="full"><button>Save and restart</button><span class="msg" id="cfgmsg"></span></div>
</form></details>
<details><summary>Firmware update</summary>
<form id="fw"><div class="full"><label for="fwfile">Firmware .bin (.pio/build/esp32c3/firmware.bin). The heater switches off during the update.</label>
<input id="fwfile" type="file" accept=".bin" required></div>
<div class="full"><button>Upload</button><span class="msg" id="fwmsg"></span></div></form></details>
</main>
<script>
{
const $=id=>document.getElementById(id);
const RANGES=[["10 min",10],["30 min",30],["2 h",120]];
let data=[],seq=-1,interval=2000,range=30*60e3,mode="off";
const fmt=v=>v==null?"OPEN":v.toFixed(1);
async function j(u,o){const r=await fetch(u,o);const b=await r.json().catch(()=>({}));if(!r.ok&&!b.error)throw new Error("HTTP "+r.status);return b;}

$("ranges").innerHTML=RANGES.map(([l,m])=>`<button data-m="${m}">${l}</button>`).join("");
function selRange(){for(const b of $("ranges").children)b.classList.toggle("sel",+b.dataset.m*60e3===range);}
$("ranges").onclick=e=>{const m=e.target.dataset.m;if(m){range=m*60e3;selRange();draw();}};
selRange();

async function loadHist(){
  const h=await j("/api/history");interval=h.interval;const now=Date.now(),n=h.d.length;
  data=h.d.map((s,i)=>({t:now-(n-1-i)*interval,a:s[0],b:s[1],sp:s[2],h:s[3]}));seq=h.seq;draw();
}

async function poll(){
  try{
    const s=await j("/api/status");
    $("tc1").textContent=fmt(s.tc1);$("tc2").textContent=fmt(s.tc2);
    mode=s.mode;
    $("man").classList.toggle("on",s.mode==="manual");$("man").textContent=s.mode==="manual"?"Manual: ON":"Manual";
    $("auto").classList.toggle("on",s.mode==="auto");$("auto").textContent=s.mode==="auto"?"Auto: ON":"Auto";
    $("target").textContent=`${s.target} °C`;$("rate").textContent=`${s.rate.toFixed(1)} °C/min`;
    $("sp").textContent=s.sp==null?"–":`${s.sp.toFixed(0)} °C`;$("power").textContent=`${s.power} %`;
    $("trip").textContent=s.trip||"";
    $("ain").textContent=`(AIN1 ${s.ain1} mV, AIN2 ${s.ain2} mV)`;
    $("net").textContent=s.net;$("warn").hidden=!s.defpass;
    if(s.seq!==seq){
      if(seq>=0&&s.seq===seq+1&&s.last){data.push({t:Date.now(),a:s.last[0],b:s.last[1],sp:s.last[2],h:s.last[3]});if(data.length>4000)data.shift();seq=s.seq;draw();}
      else await loadHist();
    }
  }catch(e){$("net").textContent="offline";}
  setTimeout(poll,1000);
}

async function setMode(m){
  try{const r=await j("/api/mode",{method:"POST",body:new URLSearchParams({mode:m})});if(!r.ok)$("trip").textContent=r.error;}
  catch(e){$("trip").textContent="Not sent: "+e.message;}
}
$("man").onclick=()=>setMode(mode==="manual"?"off":"manual");
$("auto").onclick=()=>setMode(mode==="auto"?"off":"auto");

function step(r){const p=10**Math.floor(Math.log10(r));for(const m of[1,2,5,10])if(m*p>=r)return m*p;}
function draw(){
  const c=$("ch"),d=devicePixelRatio||1,W=c.clientWidth,H=c.clientHeight;
  c.width=W*d;c.height=H*d;const g=c.getContext("2d");g.scale(d,d);
  const L=46,R=12,T=8,B=24,now=Date.now(),t0=now-range;
  const p=data.filter(q=>q.t>=t0-interval);
  let lo=Infinity,hi=-Infinity;
  for(const q of p)for(const v of[q.a,q.b,q.sp])if(v!=null){lo=Math.min(lo,v);hi=Math.max(hi,v);}
  if(lo===Infinity){lo=0;hi=100;}
  const pad=Math.max(5,(hi-lo)*.1),st=step((hi-lo+2*pad)/5);
  lo=Math.floor((lo-pad)/st)*st;hi=Math.ceil((hi+pad)/st)*st;
  const x=t=>L+(t-t0)/range*(W-L-R),y=v=>T+(hi-v)/(hi-lo)*(H-T-B);
  for(let i=0;i<p.length;i++)if(p[i].h){g.fillStyle=`rgba(217,54,56,${(.08+.3*p[i].h/100).toFixed(3)})`;const a=Math.max(L,x(p[i].t)),b=i+1<p.length?x(p[i+1].t):x(now);if(b>a)g.fillRect(a,T,b-a,H-T-B);}
  g.font="12px system-ui";g.lineWidth=1;g.strokeStyle="#2c343c";g.fillStyle="#8b969f";g.textAlign="right";
  for(let v=lo;v<=hi+1e-9;v+=st){const yy=Math.round(y(v))+.5;g.beginPath();g.moveTo(L,yy);g.lineTo(W-R,yy);g.stroke();g.fillText(String(+v.toFixed(2)),L-6,yy+4);}
  g.textAlign="center";
  const m=range/60e3,ts=(m<=10?2:m<=30?5:20)*60e3;
  for(let t=now;t>=t0-1;t-=ts){const lbl=t===now?"now":`−${Math.round((now-t)/60e3)} min`;g.fillText(lbl,Math.min(Math.max(x(t),L+20),W-R-20),H-6);}
  g.save();g.beginPath();g.rect(L,T,W-L-R,H-T-B);g.clip();
  for(const[k,col,dash]of[["sp","#e8ecef",[6,4]],["a","#ff8a3d",[]],["b","#4fb3ff",[]]]){
    g.strokeStyle=col;g.lineWidth=2;g.setLineDash(dash);g.beginPath();let pen=false;
    for(const q of p){const v=q[k];if(v==null){pen=false;continue;}const X=x(q.t),Y=y(v);if(pen)g.lineTo(X,Y);else g.moveTo(X,Y);pen=true;}
    g.stroke();
  }
  g.restore();
}
const ro=new ResizeObserver(draw);ro.observe($("ch"));

j("/api/config").then(c=>{for(const k of["sta_ssid","ap_ssid","host","user"])$(k).value=c[k]??"";}).catch(()=>{});
$("cfg").onsubmit=async e=>{
  e.preventDefault();$("cfgmsg").textContent="Saving…";
  try{const r=await j("/api/config",{method:"POST",body:new URLSearchParams(new FormData($("cfg")))});
    $("cfgmsg").textContent=r.ok?"Saved. Restarting; reconnect in a few seconds (on the new network if you changed it).":r.error;}
  catch(err){$("cfgmsg").textContent="Failed: "+err.message;}
};
$("fw").onsubmit=e=>{
  e.preventDefault();const f=$("fwfile").files[0];if(!f)return;
  const fd=new FormData();fd.append("firmware",f,f.name);
  const x=new XMLHttpRequest();x.open("POST","/update");
  x.upload.onprogress=ev=>{if(ev.lengthComputable)$("fwmsg").textContent=`Uploading ${Math.round(ev.loaded/ev.total*100)} %`;};
  x.onload=()=>{if(x.status===200){$("fwmsg").textContent="Updated. Restarting…";setTimeout(()=>location.reload(),8000);}else $("fwmsg").textContent="Failed: "+x.responseText;};
  x.onerror=()=>{$("fwmsg").textContent="Upload failed";};
  x.send(fd);$("fwmsg").textContent="Uploading…";
};
poll();
}
</script>
</body></html>
)HTML";
