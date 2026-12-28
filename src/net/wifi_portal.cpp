// SPDX-License-Identifier: MIT
// Copyright (c) 2026 E.D.I.T.H. Lab (https://github.com/SporkDark/edith-cyd2.8-fw)
// Official Web Flasher: https://edith-dash.edithlab.workers.dev/
#include "net/wifi_portal.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <LittleFS.h>
#include "config.h"
#include "data/service_tracker.h"

namespace wifi_portal {

static WebServer sServer(80);
static DNSServer sDns;
static bool sActive = false;
static bool sRebootReq = false;
static bool sBeepReq = false;
static File sUploadFile;
static size_t sUploadBytes = 0;

static uint32_t parseHexColor(const String &s, uint32_t fallback) {
    if (s.length() < 6) return fallback;
    const char *p = s.c_str();
    if (p[0] == '#') p++;
    char *endp = nullptr;
    uint32_t v = strtoul(p, &endp, 16);
    if (endp == p) return fallback;
    return v & 0xFFFFFFu;
}

static String hexColorStr(uint32_t c) {
    char buf[10];
    snprintf(buf, sizeof buf, "#%06lx", (unsigned long)(c & 0xFFFFFFu));
    return String(buf);
}

static const char PORTAL_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>E.D.I.T.H. Studio Portal</title>
<style>
:root{--bg:#07090e;--card:#101521;--bdr:#243044;--txt:#eef2f7;--mut:#8fa0ba;--acc:#38bdf8;--ok:#22e58a;--warn:#f59e0b}
*{box-sizing:border-box}
body{margin:0;padding:12px 12px 76px;background:var(--bg);color:var(--txt);font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;font-size:13.5px}
.wrap{max-width:480px;margin:0 auto}
.hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:10px}
.hdr h1{margin:0;font-size:17px;color:var(--acc);letter-spacing:.4px}
.pill{font-size:10.5px;font-weight:800;padding:3px 9px;border-radius:99px;background:rgba(56,189,248,.15);color:var(--acc);border:1px solid rgba(56,189,248,.35)}
.pv-wrap{background:#04060a;border:1px solid var(--bdr);border-radius:14px;padding:8px;margin-bottom:10px;text-align:center}
#pv{width:100%;max-width:320px;height:auto;aspect-ratio:4/3;border-radius:8px;background:#000;display:block;margin:0 auto;border:1px solid #1c2536}
.presets{display:flex;gap:6px;overflow-x:auto;padding-bottom:6px;margin-bottom:8px}
.pre{flex:0 0 auto;background:#161e2e;border:1px solid var(--bdr);color:#cbd5e1;padding:6px 10px;border-radius:99px;font-size:11.5px;font-weight:700;cursor:pointer}
.pre:hover{border-color:var(--acc);color:#fff}
.tabs{display:grid;grid-template-columns:repeat(4,1fr);gap:5px;margin-bottom:10px}
.tab{background:var(--card);border:1px solid var(--bdr);color:var(--mut);padding:8px 2px;border-radius:9px;font-weight:700;font-size:11.5px;cursor:pointer;text-align:center}
.tab.active{background:#0e3344;border-color:var(--acc);color:#fff}
.card{background:var(--card);border:1px solid var(--bdr);border-radius:13px;padding:12px 14px;margin-bottom:10px}
.pane{display:none}.pane.active{display:block}
.row{display:flex;justify-content:space-between;align-items:center;padding:7px 0;border-bottom:1px solid #1b2333;gap:8px}
.row:last-child{border-bottom:none}
label{font-weight:600;color:#cbd5e1;font-size:12.5px}
select,input[type=text],input[type=range],input[type=color]{background:#182132;color:#fff;border:1px solid var(--bdr);border-radius:8px;padding:6px 8px;font-size:12.5px}
input[type=range]{width:135px;padding:0}
input[type=color]{width:50px;height:32px;padding:2px;cursor:pointer}
input[type=text]{width:155px}
.sw{position:relative;display:inline-block;width:44px;height:24px}
.sw input{opacity:0;width:0;height:0}
.sl{position:absolute;cursor:pointer;inset:0;background:#243044;border-radius:24px;transition:.2s}
.sl:before{position:absolute;content:"";height:18px;width:18px;left:3px;bottom:3px;background:#fff;border-radius:50%;transition:.2s}
input:checked+.sl{background:var(--acc)}
input:checked+.sl:before{transform:translateX(20px)}
.btn{width:100%;padding:11px;border:none;border-radius:10px;font-weight:800;font-size:13.5px;cursor:pointer;margin-top:6px}
.btn-p{background:var(--acc);color:#04101a}
.btn-s{background:#1b2434;color:#cbd5e1;border:1px solid var(--bdr);padding:7px 10px;border-radius:8px;font-weight:700;font-size:12px;cursor:pointer}
.btn-d{background:#2d1218;color:#ff7a88;border:1px solid #6b222e}
.sticky{position:fixed;left:0;right:0;bottom:0;background:rgba(7,9,14,.94);backdrop-filter:blur(8px);border-top:1px solid var(--bdr);padding:10px 12px;z-index:20}
.sticky .wrap{display:flex;gap:8px;align-items:center}
.btn-ok{flex:1;padding:11px;border:none;border-radius:10px;font-weight:800;font-size:14px;background:var(--ok);color:#041a10;cursor:pointer}
.msg{text-align:center;font-size:12px;color:var(--ok);min-height:16px;margin-top:4px;font-weight:700}
</style>
</head>
<body>
<div class="wrap">
  <div class="hdr">
    <h1>E.D.I.T.H. STUDIO</h1>
    <span class="pill" id="logoBadge">PRO WIFI</span>
  </div>

  <div class="pv-wrap">
    <canvas id="pv" width="320" height="240"></canvas>
    <div class="msg" id="msg">Ready</div>
  </div>

  <div class="presets">
    <button class="pre" onclick="applyPreset(0)">Cyber Cyan</button>
    <button class="pre" onclick="applyPreset(1)">JDM Green</button>
    <button class="pre" onclick="applyPreset(2)">GT3 Red</button>
    <button class="pre" onclick="applyPreset(3)">Day White</button>
    <button class="pre" onclick="applyPreset(4)">Diesel 5K</button>
  </div>

  <div class="tabs">
    <div class="tab active" onclick="showTab(0)">Display</div>
    <div class="tab" onclick="showTab(1)">Theme</div>
    <div class="tab" onclick="showTab(2)">Boot Logo</div>
    <div class="tab" onclick="showTab(3)">Cards &amp; Sys</div>
  </div>

  <div id="p0" class="pane active">
    <div class="card">
      <div class="row"><label>Flip Screen 180° (Left USB)</label><label class="sw"><input type="checkbox" id="flip180" onchange="drawPv()"><span class="sl"></span></label></div>
      <div class="row"><label>Speed Unit</label><select id="mph" onchange="drawPv()"><option value="0">KM/H</option><option value="1">MPH</option></select></div>
      <div class="row"><label>Temp Unit</label><select id="fahr" onchange="drawPv()"><option value="0">Celsius (°C)</option><option value="1">Fahrenheit (°F)</option></select></div>
      <div class="row"><label>Drive Layout</label><select id="driveui" onchange="drawPv()"><option value="0">RING (Dual-Ring)</option><option value="1">CLASSIC</option><option value="2">JDM80S (VFD)</option><option value="3">APEX ARC</option></select></div>
      <div class="row"><label>RPM Scale</label><select id="rpmsc" onchange="drawPv()"><option value="5000">5K (Diesel)</option><option value="6000">6K RPM</option><option value="8000">8K RPM</option></select></div>
      <div class="row"><label>Idle Mochi Buddy</label><label class="sw"><input type="checkbox" id="idlepet"><span class="sl"></span></label></div>
      <div class="row"><label>AI Anomaly Alert</label><label class="sw"><input type="checkbox" id="ai_on"><span class="sl"></span></label></div>
      <div class="row"><label>Shift RPM (<span id="v_sh">6200</span>)</label><input type="range" id="shrpm" min="2000" max="7500" step="100" oninput="v_sh.textContent=this.value"></div>
      <div class="row"><label>Coolant Warn (<span id="v_cl">110</span>°C)</label><input type="range" id="alrt" min="95" max="130" step="1" oninput="v_cl.textContent=this.value"></div>
      <div class="row"><label>Low Volt (<span id="v_lv">12.0</span>V)</label><input type="range" id="lowv" min="10.8" max="12.8" step="0.1" oninput="v_lv.textContent=Number(this.value).toFixed(1)"></div>
      <div class="row"><label>Brightness (<span id="v_bl">100</span>%)</label><input type="range" id="bright" min="10" max="100" step="5" oninput="v_bl.textContent=this.value"></div>
    </div>
    <button class="btn btn-p" onclick="saveDisp()">Save Display Settings</button>
  </div>

  <div id="p1" class="pane">
    <div class="card">
      <div class="row"><label>Base Background</label><select id="ct_base" onchange="drawPv()"><option value="0">Pure Black (BLK)</option><option value="1">Carbon (CRB)</option><option value="2">Deep Navy (NVY)</option><option value="3">Day Light (DAY)</option></select></div>
      <div class="row"><label>Accent Color</label><input type="color" id="ct_acc" value="#00e5ff" oninput="drawPv()"></div>
      <div class="row"><label>Shift Light Color</label><input type="color" id="ct_shf" value="#ff2244" oninput="drawPv()"></div>
      <div class="row"><label>Shift FX Style</label><select id="shst"><option value="0">Segmented</option><option value="1">Dot</option><option value="2">F1 Center</option><option value="3">Sweep</option></select></div>
      <div class="row"><label>Neon Glow</label><label class="sw"><input type="checkbox" id="ct_glow" onchange="drawPv()"><span class="sl"></span></label></div>
      <div class="row"><label>Thick 2px Borders</label><label class="sw"><input type="checkbox" id="ct_lw" onchange="drawPv()"><span class="sl"></span></label></div>
      <div class="row"><label>Value Text Outline</label><label class="sw"><input type="checkbox" id="ct_outl"><span class="sl"></span></label></div>
    </div>
    <button class="btn btn-p" onclick="saveTheme()">Save &amp; Activate Custom Theme</button>
  </div>

  <div id="p2" class="pane">
    <div class="card" style="border-color:rgba(245,158,11,.45);background:rgba(245,158,11,.08)">
      <div style="font-size:12px;color:#fde68a;margin-bottom:8px"><b>Phone Popup Tip:</b> If "Choose Photo" is blocked inside the Wi-Fi popup, open <b>Chrome / Safari</b> at <code>http://192.168.4.1</code>:</div>
      <div style="display:flex;gap:6px">
        <a class="btn-s" style="flex:1;text-align:center;text-decoration:none;color:#93e2ff" href="intent://192.168.4.1/#Intent;scheme=http;package=com.android.chrome;end">Open in Chrome</a>
        <button class="btn-s" style="flex:1" onclick="navigator.clipboard&&navigator.clipboard.writeText('http://192.168.4.1');msg.textContent='Copied! Paste in Chrome / Safari'">Copy 192.168.4.1</button>
      </div>
    </div>
    <div class="card">
      <div class="row"><label>Select Image</label><label for="logoFile" class="btn-s" style="background:#0e3a4d;border-color:var(--acc);color:#fff;cursor:pointer">Choose Photo</label><input type="file" id="logoFile" accept="image/*" style="display:none" onchange="loadLogoImg(this)"></div>
      <div class="row"><label>Scale Mode</label><select id="logoFit" onchange="renderLogoPv()"><option value="contain">Fit (Black Bars)</option><option value="cover">Fill (Crop Full)</option></select></div>
      <div class="row"><label>Zoom (<span id="v_zm">100</span>%)</label><input type="range" id="logoZoom" min="60" max="180" step="5" value="100" oninput="v_zm.textContent=this.value;renderLogoPv()"></div>
      <div class="row"><label>Caption Text</label><input type="text" id="logoCap" placeholder="e.g. CIVIC TYPE R" maxlength="22" oninput="renderLogoPv()"></div>
    </div>
    <button class="btn btn-p" onclick="uploadLogo()">Upload Boot Logo (320x240)</button>
    <button class="btn btn-d" onclick="resetLogo()">Reset to Default E.D.I.T.H. Logo</button>
  </div>

  <div id="p3" class="pane">
    <div class="card" id="cardMap"></div>
    <div class="card" id="svcList">Loading service items...</div>
    <div class="card">
      <div class="row"><label>Paired OBD MAC</label><span id="obdMac" style="font-family:monospace;color:var(--acc)">None</span></div>
      <div class="row"><label>Bluetooth OBD</label><button class="btn-s" onclick="forgetBt()">Forget / Re-Pair</button></div>
      <div class="row"><label>Speaker / Buzzer</label><button class="btn-s" onclick="fetch('/api/beep',{method:'POST'})">Test Beep</button></div>
      <div class="row"><label>Config Backup</label><button class="btn-s" onclick="exportCfg()">Export JSON</button></div>
    </div>
  </div>
</div>

<div class="sticky">
  <div class="wrap">
    <button class="btn-ok" onclick="saveAndReboot()">Save All &amp; Reboot to Gauge</button>
  </div>
</div>

<script>
const PIDS=['RPM','SPEED','COOLANT','BOOST','OIL TMP','IAT','TPS','LOAD','TIMING','MAF','VOLT','GEAR','ATF','STFT','LTFT','FUEL LVL','HV SOC','HV VOLT','HV AMP','HV TMP','HV PWR','HV dV','DPF SOOT','DPF DIFF','DPF EGT','DPF TMP'];
let logoImg=null, curTab=0;
const pv=document.getElementById('pv'), cx=pv.getContext('2d');

function showTab(n){
  curTab=n;
  document.querySelectorAll('.tab').forEach((t,i)=>t.classList.toggle('active',i===n));
  document.querySelectorAll('.pane').forEach((p,i)=>p.classList.toggle('active',i===n));
  if(n===2 && logoImg) renderLogoPv(); else drawPv();
}

function drawPv(){
  if(curTab===2 && logoImg){ renderLogoPv(); return; }
  const baseCols=['#000000','#0f0f0f','#040910','#e6eaee'];
  const b=Number(ct_base.value)||0, acc=ct_acc.value, shf=ct_shf.value;
  const bg=baseCols[b], txt=(b===3?'#0a1016':'#ffffff'), pan=(b===3?'#ffffff':'#0b0b12');
  const lw=ct_lw.checked?2:1, lay=Number(driveui.value)||0, sc=Number(rpmsc.value)||6000;
  cx.fillStyle=bg; cx.fillRect(0,0,320,240);
  // Top shift bar
  for(let i=0;i<16;i++){
    cx.fillStyle=i<10?acc:(i<13?'#f59e0b':shf);
    cx.fillRect(10+i*19,6,15,6);
  }
  // Center gauge preview
  const gcx=112, gcy=118, r=76;
  cx.strokeStyle='#1d2433'; cx.lineWidth=10;
  cx.beginPath(); cx.arc(gcx,gcy,r,Math.PI*0.75,Math.PI*2.25); cx.stroke();
  if(ct_glow.checked){ cx.shadowColor=acc; cx.shadowBlur=10; }
  cx.strokeStyle=acc; cx.lineWidth=10;
  cx.beginPath(); cx.arc(gcx,gcy,r,Math.PI*0.75,Math.PI*1.72); cx.stroke();
  cx.shadowBlur=0;
  cx.fillStyle=txt; cx.textAlign='center';
  cx.font='bold 34px sans-serif'; cx.fillText(lay===2?'4,850':'118',gcx,gcy+8);
  cx.font='bold 11px sans-serif'; cx.fillStyle='#8fa0ba';
  cx.fillText((mph.value==='1'?'MPH':'KM/H')+' · '+(sc/1000)+'K',gcx,gcy+26);
  // Side cards
  const selC=[0,1,2,3,4].map(i=>PIDS[Number((document.getElementById('c'+i)||{}).value||i)]||'PID');
  const vals=['14.8 PSI','91 C','14.1 V','G4'];
  for(let i=0;i<4;i++){
    const cy=24+i*48;
    cx.fillStyle=pan; cx.fillRect(204,cy,106,42);
    cx.strokeStyle=acc; cx.lineWidth=lw; cx.strokeRect(204,cy,106,42);
    cx.fillStyle='#8fa0ba'; cx.textAlign='left'; cx.font='bold 9px sans-serif';
    cx.fillText(selC[i+1]||selC[i],210,cy+13);
    cx.fillStyle=txt; cx.font='bold 16px sans-serif';
    cx.fillText(vals[i],210,cy+34);
  }
  cx.fillStyle='#141c2b'; cx.fillRect(0,220,320,20);
  cx.fillStyle=acc; cx.font='bold 10px sans-serif'; cx.textAlign='left';
  cx.fillText((flip180.checked?'FLIP:180  ':'')+'PREVIEW',10,234);
}

function loadLogoImg(inp){
  const f=inp.files&&inp.files[0]; if(!f) return;
  const img=new Image();
  img.onload=()=>{ logoImg=img; renderLogoPv(); };
  img.src=URL.createObjectURL(f);
}

function renderLogoPv(){
  cx.fillStyle='#000'; cx.fillRect(0,0,320,240);
  if(!logoImg) return;
  const zoom=(Number(logoZoom.value)||100)/100, mode=logoFit.value;
  const sBase=mode==='cover'?Math.max(320/logoImg.width,240/logoImg.height):Math.min(320/logoImg.width,240/logoImg.height);
  const s=sBase*zoom, dw=logoImg.width*s, dh=logoImg.height*s;
  cx.drawImage(logoImg,(320-dw)/2,(240-dh)/2,dw,dh);
  const cap=logoCap.value.trim();
  if(cap){
    cx.fillStyle='rgba(0,0,0,0.62)'; cx.fillRect(0,198,320,28);
    cx.fillStyle='#fff'; cx.font='bold 15px sans-serif'; cx.textAlign='center';
    cx.fillText(cap,160,217);
  }
}

async function uploadLogo(){
  if(!logoImg){ msg.textContent='Select an image first!'; return; }
  renderLogoPv();
  const d=cx.getImageData(0,0,320,240).data;
  const out=new Uint8Array(320*240*2);
  for(let i=0;i<320*240;i++){
    const r=d[i*4]>>3, g=d[i*4+1]>>2, b=d[i*4+2]>>3;
    const c=(r<<11)|(g<<5)|b;
    out[i*2]=c&0xFF; out[i*2+1]=(c>>8)&0xFF;
  }
  msg.textContent='Uploading 153 KB to LittleFS...';
  const fd=new FormData();
  fd.append('logo',new Blob([out],{type:'application/octet-stream'}),'boot_logo.bin');
  const res=await fetch('/api/logo',{method:'POST',body:fd});
  msg.textContent=res.ok?'Custom Boot Logo uploaded!':'Upload failed';
  logoBadge.textContent='CUSTOM LOGO';
}

async function resetLogo(){
  await fetch('/api/logo_reset',{method:'POST'});
  logoImg=null; drawPv();
  logoBadge.textContent='DEFAULT LOGO';
  msg.textContent='Restored default E.D.I.T.H. logo!';
}

function applyPreset(p){
  const P=[
    {b:0,acc:'#00e5ff',shf:'#ff2244',sc:6000,g:1},
    {b:1,acc:'#22e58a',shf:'#ffb800',sc:8000,g:1},
    {b:0,acc:'#ff2a3c',shf:'#ffffff',sc:8000,g:1},
    {b:3,acc:'#0284c7',shf:'#dc2626',sc:6000,g:0},
    {b:1,acc:'#ffb800',shf:'#ff3b30',sc:5000,g:1}
  ][p];
  ct_base.value=P.b; ct_acc.value=P.acc; ct_shf.value=P.shf;
  rpmsc.value=P.sc; ct_glow.checked=!!P.g;
  drawPv(); saveTheme();
}

async function loadState(){
  const r=await fetch('/api/state'); const d=await r.json();
  flip180.checked=d.flip180; mph.value=d.mph?1:0; fahr.value=d.fahr?1:0;
  driveui.value=d.driveui; rpmsc.value=d.rpmsc;
  idlepet.checked=d.idlepet; ai_on.checked=d.ai_on;
  shrpm.value=d.shrpm; v_sh.textContent=d.shrpm;
  alrt.value=d.alrt; v_cl.textContent=d.alrt;
  lowv.value=d.lowv; v_lv.textContent=Number(d.lowv).toFixed(1);
  bright.value=d.bright; v_bl.textContent=d.bright;
  ct_base.value=d.ct_base; ct_acc.value=d.ct_acc; ct_shf.value=d.ct_shf;
  shst.value=d.shst; ct_glow.checked=d.ct_glow; ct_lw.checked=d.ct_lw; ct_outl.checked=d.ct_outl;
  obdMac.textContent=d.obd_mac||'Auto-Scan (None)';
  if(d.has_logo) logoBadge.textContent='CUSTOM LOGO';
  cardMap.innerHTML='<div style="font-weight:700;margin-bottom:6px;color:var(--acc)">Card PIDs (1-5)</div>'+
    d.cards.map((cid,i)=>`<div class="row"><label>Card ${i+1}${i===0?' (Hero)':''}</label><select id="c${i}" onchange="saveCards();drawPv()">${PIDS.map((n,pi)=>`<option value="${pi}"${pi===cid?' selected':''}>${n}</option>`).join('')}</select></div>`).join('');
  svcList.innerHTML='<div style="font-weight:700;margin-bottom:6px;color:var(--acc)">Service Intervals</div>'+
    d.svc.map((s,i)=>`<div class="row"><div><b>${s.name}</b><br><small style="color:#8fa0ba">${s.used} / ${s.intv} km</small></div><button class="btn-s" onclick="rstSvc(${i})">Reset</button></div>`).join('');
  drawPv();
}

async function saveDisp(){
  const q=new URLSearchParams({
    flip180:flip180.checked?1:0,mph:mph.value,fahr:fahr.value,driveui:driveui.value,rpmsc:rpmsc.value,
    idlepet:idlepet.checked?1:0,ai_on:ai_on.checked?1:0,shrpm:shrpm.value,alrt:alrt.value,lowv:lowv.value,bright:bright.value
  });
  await fetch('/api/save?'+q.toString(),{method:'POST'});
  msg.textContent='Display settings saved!';
}
async function saveTheme(){
  const q=new URLSearchParams({
    ct_base:ct_base.value,ct_acc:ct_acc.value,ct_shf:ct_shf.value,shst:shst.value,
    ct_glow:ct_glow.checked?1:0,ct_lw:ct_lw.checked?1:0,ct_outl:ct_outl.checked?1:0
  });
  await fetch('/api/theme?'+q.toString(),{method:'POST'});
  msg.textContent='Custom Theme saved!';
}
async function saveCards(){
  const q=new URLSearchParams({c0:c0.value,c1:c1.value,c2:c2.value,c3:c3.value,c4:c4.value});
  await fetch('/api/cards?'+q.toString(),{method:'POST'});
  msg.textContent='Card PIDs updated!';
}
async function rstSvc(i){ await fetch('/api/svc_reset?idx='+i,{method:'POST'}); msg.textContent='Service reset!'; loadState(); }
async function forgetBt(){ await fetch('/api/bt_forget',{method:'POST'}); obdMac.textContent='Cleared'; msg.textContent='OBD pairing cleared!'; }
async function exportCfg(){
  const r=await fetch('/api/state'); const txt=await r.text();
  const a=document.createElement('a'); a.href=URL.createObjectURL(new Blob([txt],{type:'application/json'}));
  a.download='edith_config.json'; a.click();
}
async function saveAndReboot(){
  await saveDisp(); await saveCards();
  msg.textContent='Rebooting to E.D.I.T.H. Gauge...';
  fetch('/api/reboot',{method:'POST'});
}
loadState();
</script>
</body>
</html>)HTML";

static void handleRoot() {
    sServer.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

static void handleState() {
    Preferences p;
    bool flip180 = false, mph = false, fahr = false, idlepet = true, ai_on = true;
    uint8_t driveui = 0, shst = 0;
    int rpmsc = 6000, shrpm = 6200, alrt = 110, bright = 100;
    float lowv = 12.0f;
    uint32_t ct_bg = 0x000000, ct_acc = 0x00e5ff, ct_shf = 0xff2244;
    bool ct_glow = true, ct_outl = false;
    uint8_t ct_lw = 1;
    uint8_t cards[5] = { 1, 3, 2, 10, 11 };

    if (p.begin("mkui", true)) {
        flip180 = p.getBool("flip180", false);
        mph     = p.getBool("mph", false);
        fahr    = p.getBool("fahr", false);
        idlepet = p.getBool("idlepet", true);
        ai_on   = p.getBool("ai_on", true);
        driveui = p.getUChar("driveui", 0) % 4;
        shst    = p.getUChar("shst", 0) % 4;
        rpmsc   = p.getInt("rpmsc", 6000);
        shrpm   = p.getInt("shrpm", 6200);
        alrt    = p.getInt("alrt", 110);
        bright  = p.getInt("bright", 100);
        lowv    = p.getFloat("lowv", 12.0f);
        ct_bg   = p.getUInt("ct_bg", 0x000000);
        ct_acc  = p.getUInt("ct_acc", 0x00e5ff);
        ct_shf  = p.getUInt("ct_shf", 0xff2244);
        ct_glow = p.getBool("ct_glw", true);
        ct_outl = p.getBool("ct_out", false);
        ct_lw   = p.getUChar("ct_lw", 1);
        for (int i = 0; i < 5; i++) {
            char k[8]; snprintf(k, sizeof k, "c%d", i);
            cards[i] = p.getUChar(k, cards[i]);
        }
        p.end();
    }

    String obdMac = "";
    if (p.begin("obd", true)) {
        obdMac = p.getString("mac", "");
        p.end();
    }

    bool hasLogo = false;
    if (LittleFS.begin(true)) {
        File lf = LittleFS.open("/boot_logo.bin", "r");
        if (lf && lf.size() == (size_t)(320 * 240 * 2)) hasLogo = true;
        if (lf) lf.close();
    }

    int ctBase = 0;
    if (ct_bg == 0x0f0f0f) ctBase = 1;
    else if (ct_bg == 0x040910) ctBase = 2;
    else if (ct_bg == 0xe6eaee) ctBase = 3;

    ServiceTracker svc;
    svc.begin();

    String json = "{";
    json += "\"flip180\":" + String(flip180 ? "true" : "false") + ",";
    json += "\"mph\":" + String(mph ? "true" : "false") + ",";
    json += "\"fahr\":" + String(fahr ? "true" : "false") + ",";
    json += "\"driveui\":" + String(driveui) + ",";
    json += "\"rpmsc\":" + String(rpmsc) + ",";
    json += "\"idlepet\":" + String(idlepet ? "true" : "false") + ",";
    json += "\"ai_on\":" + String(ai_on ? "true" : "false") + ",";
    json += "\"shrpm\":" + String(shrpm) + ",";
    json += "\"alrt\":" + String(alrt) + ",";
    json += "\"lowv\":" + String(lowv, 1) + ",";
    json += "\"bright\":" + String(bright) + ",";
    json += "\"ct_base\":" + String(ctBase) + ",";
    json += "\"ct_acc\":\"" + hexColorStr(ct_acc) + "\",";
    json += "\"ct_shf\":\"" + hexColorStr(ct_shf) + "\",";
    json += "\"shst\":" + String(shst) + ",";
    json += "\"ct_glow\":" + String(ct_glow ? "true" : "false") + ",";
    json += "\"ct_lw\":" + String(ct_lw > 1 ? "true" : "false") + ",";
    json += "\"ct_outl\":" + String(ct_outl ? "true" : "false") + ",";
    json += "\"obd_mac\":\"" + obdMac + "\",";
    json += "\"has_logo\":" + String(hasLogo ? "true" : "false") + ",";
    json += "\"cards\":[";
    for (int i = 0; i < 5; i++) json += (i ? "," : "") + String(cards[i]);
    json += "],\"svc\":[";
    for (int i = 0; i < 4; i++) {
        if (i) json += ",";
        const SvcItem &it = svc.item(i);
        json += "{\"name\":\"" + String(svc.itemName(i)) + "\",\"used\":" + String((unsigned long)svc.usedKm(i)) + ",\"intv\":" + String((unsigned long)it.intervalKm) + "}";
    }
    json += "]}";
    sServer.send(200, "application/json", json);
}

static void handleSave() {
    Preferences p;
    if (p.begin("mkui", false)) {
        if (sServer.hasArg("flip180")) p.putBool("flip180", sServer.arg("flip180").toInt() != 0);
        if (sServer.hasArg("mph"))     p.putBool("mph", sServer.arg("mph").toInt() != 0);
        if (sServer.hasArg("fahr"))    p.putBool("fahr", sServer.arg("fahr").toInt() != 0);
        if (sServer.hasArg("driveui")) p.putUChar("driveui", (uint8_t)(sServer.arg("driveui").toInt() % 4));
        if (sServer.hasArg("rpmsc"))   p.putInt("rpmsc", sServer.arg("rpmsc").toInt());
        if (sServer.hasArg("idlepet")) p.putBool("idlepet", sServer.arg("idlepet").toInt() != 0);
        if (sServer.hasArg("ai_on"))   p.putBool("ai_on", sServer.arg("ai_on").toInt() != 0);
        if (sServer.hasArg("shrpm"))   p.putInt("shrpm", sServer.arg("shrpm").toInt());
        if (sServer.hasArg("alrt"))    p.putInt("alrt", sServer.arg("alrt").toInt());
        if (sServer.hasArg("lowv"))    p.putFloat("lowv", sServer.arg("lowv").toFloat());
        if (sServer.hasArg("bright"))  p.putInt("bright", sServer.arg("bright").toInt());
        p.end();
    }
    sServer.send(200, "application/json", "{\"ok\":true}");
}

static void handleTheme() {
    static const uint32_t bBg[4]  = { 0x000000, 0x0f0f0f, 0x040910, 0xe6eaee };
    static const uint32_t bPn[4]  = { 0x0b0b12, 0x161616, 0x07101a, 0xffffff };
    static const uint32_t bFr[4]  = { 0x12121d, 0x1d1b17, 0x0b1b2a, 0xcdd5dd };
    static const uint32_t bFl[4]  = { 0x2f2f46, 0x3a3a3a, 0x173048, 0x8f9ba7 };
    static const uint32_t bTx[4]  = { 0xffffff, 0xf2f2f2, 0xd2dce2, 0x0a1016 };
    static const uint32_t bLb[4]  = { 0x9ea3b8, 0x8a8a8a, 0x5b7685, 0x5a6875 };
    static const uint32_t bTr[4]  = { 0x1d1d2b, 0x262626, 0x11263a, 0xd7dde3 };

    Preferences p;
    if (p.begin("mkui", false)) {
        int b = sServer.arg("ct_base").toInt();
        if (b < 0 || b > 3) b = 0;
        p.putUInt("ct_bg", bBg[b]);
        p.putUInt("ct_pan", bPn[b]);
        p.putUInt("ct_frm", bFr[b]);
        p.putUInt("ct_fln", bFl[b]);
        p.putUInt("ct_bin", (b == 3) ? 0xf4f6f8 : 0x000000);
        p.putUInt("ct_txt", bTx[b]);
        p.putUInt("ct_lab", bLb[b]);
        p.putUInt("ct_trk", bTr[b]);
        p.putUInt("ct_ona", (b == 3) ? 0xffffff : 0x080810);

        uint32_t acc = parseHexColor(sServer.arg("ct_acc"), 0x00e5ff);
        uint32_t shf = parseHexColor(sServer.arg("ct_shf"), 0xff2244);
        p.putUInt("ct_acc", acc);
        p.putUInt("ct_lin", acc);
        p.putUInt("ct_shf", shf);
        p.putUChar("shst", (uint8_t)(sServer.arg("shst").toInt() % 4));
        p.putBool("ct_glw", sServer.arg("ct_glow").toInt() != 0);
        p.putUChar("ct_lw", sServer.arg("ct_lw").toInt() != 0 ? 2 : 1);
        p.putBool("ct_out", sServer.arg("ct_outl").toInt() != 0);
        p.putUChar("theme", 9); // Activate CUSTOM theme slot (MK_THEME_COUNT)
        p.end();
    }
    sServer.send(200, "application/json", "{\"ok\":true}");
}

static void handleCards() {
    Preferences p;
    if (p.begin("mkui", false)) {
        for (int i = 0; i < 5; i++) {
            char k[8]; snprintf(k, sizeof k, "c%d", i);
            if (sServer.hasArg(k)) p.putUChar(k, (uint8_t)sServer.arg(k).toInt());
        }
        p.end();
    }
    sServer.send(200, "application/json", "{\"ok\":true}");
}

static void handleLogoUploadData() {
    HTTPUpload &up = sServer.upload();
    if (up.status == UPLOAD_FILE_START) {
        sUploadBytes = 0;
        if (!LittleFS.begin(true)) return;
        sUploadFile = LittleFS.open("/boot_logo.bin", "w");
    } else if (up.status == UPLOAD_FILE_WRITE) {
        if (sUploadFile) sUploadBytes += sUploadFile.write(up.buf, up.currentSize);
    } else if (up.status == UPLOAD_FILE_END) {
        if (sUploadFile) sUploadFile.close();
        Serial.printf("[portal] /boot_logo.bin saved (%u bytes)\n", (unsigned)sUploadBytes);
    }
}

static void handleLogoReset() {
    if (LittleFS.begin(true) && LittleFS.exists("/boot_logo.bin")) {
        LittleFS.remove("/boot_logo.bin");
    }
    sServer.send(200, "application/json", "{\"ok\":true}");
}

static void handleBtForget() {
    Preferences p;
    if (p.begin("obd", false)) {
        p.remove("mac");
        p.remove("pin");
        p.end();
    }
    sServer.send(200, "application/json", "{\"ok\":true}");
}

static void handleSvcReset() {
    int idx = sServer.arg("idx").toInt();
    ServiceTracker svc;
    svc.begin();
    if (idx >= 0 && idx < 4) svc.markServiced(idx);
    sServer.send(200, "application/json", "{\"ok\":true}");
}

void begin() {
    if (sActive) return;
    sRebootReq = false;
    sBeepReq = false;
    WiFi.mode(WIFI_AP);
    WiFi.softAP("EDITH-SETUP");
    delay(80);
    sDns.start(53, "*", WiFi.softAPIP());
    sServer.on("/", HTTP_GET, handleRoot);
    sServer.on("/api/state", HTTP_GET, handleState);
    sServer.on("/api/save", HTTP_POST, handleSave);
    sServer.on("/api/theme", HTTP_POST, handleTheme);
    sServer.on("/api/cards", HTTP_POST, handleCards);
    sServer.on("/api/logo", HTTP_POST, []() { sServer.send(200, "application/json", "{\"ok\":true}"); }, handleLogoUploadData);
    sServer.on("/api/logo_reset", HTTP_POST, handleLogoReset);
    sServer.on("/api/bt_forget", HTTP_POST, handleBtForget);
    sServer.on("/api/svc_reset", HTTP_POST, handleSvcReset);
    sServer.on("/api/beep", HTTP_POST, []() { sBeepReq = true; sServer.send(200, "application/json", "{\"ok\":true}"); });
    sServer.on("/api/reboot", HTTP_POST, []() { sServer.send(200, "application/json", "{\"ok\":true}"); sRebootReq = true; });
    sServer.onNotFound([]() {
        sServer.sendHeader("Location", "http://192.168.4.1/", true);
        sServer.send(302, "text/plain", "");
    });
    sServer.begin();
    sActive = true;
    Serial.printf("[portal] AP EDITH-SETUP started at %s\n", WiFi.softAPIP().toString().c_str());
}

void poll() {
    if (!sActive) return;
    sDns.processNextRequest();
    sServer.handleClient();
}

void end() {
    if (!sActive) return;
    sServer.stop();
    sDns.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    sActive = false;
}

int clientCount() {
    return sActive ? WiFi.softAPgetStationNum() : 0;
}

bool rebootRequested() { return sRebootReq; }

bool consumeBeepReq() {
    bool r = sBeepReq;
    sBeepReq = false;
    return r;
}

} // namespace wifi_portal
