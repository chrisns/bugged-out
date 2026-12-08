// bugged out — sentry board control. Talks to a bugged-out-sentry board over Web
// Bluetooth: live detections, warmer/colder RSSI, and buzz / take over / MITM /
// release. A module, so its names never collide with the direct reader in app.js.
// All of its DOM ids are prefixed "sy-".
const SVC = "b0dd1e55-0001-4b7a-9c3e-0f1a2b3c4d5e";
const DET = "b0dd1e55-0002-4b7a-9c3e-0f1a2b3c4d5e";
const CMD = "b0dd1e55-0003-4b7a-9c3e-0f1a2b3c4d5e";
const STA = "b0dd1e55-0004-4b7a-9c3e-0f1a2b3c4d5e";

const $ = (id) => document.getElementById(id);
const devs = new Map();           // addr -> record
let server = null, cmdChar = null;

function log(m){ const c=$("sy-console"); if(!c) return; c.textContent += m+"\n"; c.scrollTop=c.scrollHeight; }

// RSSI (dBm) -> warmer/colder. -35 hot, -95 cold.
function warmth(rssi){
  const t = Math.max(0, Math.min(1, (rssi + 95) / 60));  // 0 cold .. 1 hot
  const hue = 220 - 220 * t;        // 220 blue -> 0 red
  const label = t > 0.8 ? "RIGHT HERE" : t > 0.6 ? "very warm" : t > 0.4 ? "warm" : t > 0.2 ? "cool" : "cold";
  return { pct: Math.round(t*100), color: `hsl(${hue},80%,50%)`, label };
}
function esc(s){ return (s||"").replace(/[&<>"]/g, c=>({"&":"&amp;","<":"&lt;",">":"&gt;",'"':"&quot;"}[c])); }
// epoch seconds (0 = board clock not set yet) -> local time string.
function tstr(epoch){ return epoch ? new Date(epoch*1000).toLocaleTimeString() : "—"; }

// The board has no RTC, only uptime, so its detection log is timestamp-less until
// we tell it the time. Set the board clock to this browser's UTC clock on connect
// (cmd 0x06 + u32 LE epoch); from then on every detection carries a real wall time,
// which is what makes the log useful for correlating when a device was encountered.
function setBoardClock(){
  if(!cmdChar) return;
  const e = Math.floor(Date.now()/1000);
  const cmd = new Uint8Array([0x06, e & 0xff, (e>>8) & 0xff, (e>>16) & 0xff, (e>>24) & 0xff]);
  cmdChar.writeValue(cmd)
    .then(()=>log("board clock set to "+new Date(e*1000).toLocaleString()))
    .catch(err=>log("clock set failed: "+err));
}

function render(){
  const list = [...devs.values()].sort((a,b)=> b.rssi - a.rssi);
  $("sy-count").textContent = list.length;
  $("sy-nearest").textContent = list.length ? list[0].rssi : "—";
  $("sy-empty").style.display = list.length ? "none" : "";
  const el = $("sy-devs");
  el.innerHTML = "";
  for(const d of list){
    const w = warmth(d.rssi);
    const scopeCls = d.scope && d.scope.startsWith("in-scope") ? "scope-in" : "scope-out";
    const div = document.createElement("div");
    div.className = "dev";
    div.innerHTML = `
      <div class="dev-top">
        <span class="dev-name">${esc(d.dev)}</span>
        <span class="pill ${scopeCls==='scope-in'?'bad':'unk'}">${esc(d.scope||"")}</span>
        <span class="dev-addr">${esc(d.addr)}${d.name?(" · '"+esc(d.name)+"'"):""}</span>
      </div>
      <div class="meter-wrap"><i style="width:${w.pct}%;background:${w.color}"></i></div>
      <div class="dev-foot">
        <span><span class="warmcold" style="color:${w.color}">${w.label}</span> · <span class="rssi-num">${d.rssi} dBm</span> · seen ${d.n}×${d.first?(" · first "+esc(tstr(d.first))+", last "+esc(tstr(d.last))):""}</span>
        <span></span>
      </div>`;
    const foot = div.querySelector(".dev-foot > span:last-child");
    if (d.scope && d.scope.startsWith("in-scope")) {
      const mk = (cls, text, op, label) => {
        const b = document.createElement("button");
        b.className = cls; b.textContent = text; b.style.marginLeft = "6px";
        b.onclick = () => sendTarget(d.addr, op, label);
        return b;
      };
      foot.appendChild(mk("btn", "Buzz", 0x01, "Buzz"));
      foot.appendChild(mk("btn danger", "Take over", 0x03, "Take over (hold off-air)"));
      foot.appendChild(mk("btn danger", "MITM", 0x05, "Full man-in-the-middle (mirror + clone)"));
    }
    el.appendChild(div);
  }
}

function onDetection(ev){
  let r; try { r = JSON.parse(new TextDecoder().decode(ev.target.value)); } catch(e){ return; }
  const rec = devs.get(r.addr) || {};
  Object.assign(rec, { dev:r.dev, addr:r.addr, name:r.name, rssi:r.rssi, scope:r.scope, n:r.n, first:r.first, last:r.last });
  devs.set(r.addr, rec);
  if (r.new) log(`${tstr(r.first)}  DETECTED ${r.dev}  ${r.addr}  ${r.rssi} dBm  (${r.scope})`);
  render();
}

// op: 0x01 buzz, 0x03 takeover(hold), 0x05 MITM. Cmd = [op, addr_type, 6 bytes LE].
function sendTarget(addrStr, op, label){
  if(!cmdChar){ log("not connected to a sentry board"); return; }
  if(!confirm(label+" "+addrStr+"?\nOnly do this on a device you own and are authorised to test.")) return;
  const m = addrStr.match(/([0-9A-Fa-f]{2}(:[0-9A-Fa-f]{2}){5})/);
  if(!m){ log("cannot parse address"); return; }
  const le = m[1].split(":").map(h=>parseInt(h,16)).reverse();  // display is MSB-first; a.val is LE
  const type = /public/i.test(addrStr) ? 0 : 1;                 // wearables use random addrs
  const cmd = new Uint8Array([op, type, ...le]);
  cmdChar.writeValue(cmd).then(()=>log(label+" sent to "+addrStr)).catch(e=>log("cmd error: "+e));
}
function release(){
  if(!cmdChar){ log("not connected"); return; }
  cmdChar.writeValue(new Uint8Array([0x04])).then(()=>log("release sent")).catch(e=>log("cmd error: "+e));
}
function onStatus(ev){
  let r; try { r = JSON.parse(new TextDecoder().decode(ev.target.value)); } catch(e){ return; }
  const held = r.mode && r.mode !== "scan";
  $("sy-mode").textContent = held ? (r.mode+": "+r.target) : "scanning";
  $("sy-mode").className = held ? "pill bad" : "pill good";
  $("sy-btnRelease").disabled = !held;
  const clk = r.clock ? (", board clock "+tstr(r.clock)) : ", board clock unset";
  log("status: "+r.mode+(held?(" "+r.target):"")+clk);
}

async function connect(){
  try{
    log("requesting sentry board ...");
    const dev = await navigator.bluetooth.requestDevice({ filters:[{ services:[SVC] }], optionalServices:[SVC] });
    dev.addEventListener("gattserverdisconnected", onDisc);
    server = await dev.gatt.connect();
    const svc = await server.getPrimaryService(SVC);
    const det = await svc.getCharacteristic(DET);
    cmdChar = await svc.getCharacteristic(CMD);
    setBoardClock();   // timestamp the board's detection log to this browser's clock
    await det.startNotifications();
    det.addEventListener("characteristicvaluechanged", onDetection);
    try {
      const sta = await svc.getCharacteristic(STA);
      await sta.startNotifications();
      sta.addEventListener("characteristicvaluechanged", onStatus);
    } catch(e){ log("status channel unavailable: "+e); }
    $("sy-connState").textContent = "connected"; $("sy-connState").className = "pill good";
    $("sy-btnConnect").disabled = true; $("sy-btnDisconnect").disabled = false;
    log("connected to "+(dev.name||"sentry")+"; listening for detections");
  }catch(e){ log("connect error: "+e); }
}
function onDisc(){
  $("sy-connState").textContent="not connected"; $("sy-connState").className="pill bad";
  $("sy-btnConnect").disabled=false; $("sy-btnDisconnect").disabled=true; cmdChar=null;
  $("sy-mode").textContent="scanning"; $("sy-mode").className="pill good"; $("sy-btnRelease").disabled=true;
  log("sentry disconnected");
}

if ($("sy-btnConnect")) {
  $("sy-btnConnect").onclick = connect;
  $("sy-btnDisconnect").onclick = ()=>{ if(server&&server.connected) server.disconnect(); };
  $("sy-btnRelease").onclick = release;
  if(!navigator.bluetooth){ $("sy-btnConnect").disabled=true; log("Web Bluetooth not available in this browser. Use desktop Chrome/Edge or Chrome on Android."); }
}
