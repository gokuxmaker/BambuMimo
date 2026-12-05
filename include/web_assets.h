#pragma once
#include <Arduino.h>

// =============================================================================
// Bambu Companion Hub - Green & Dark OLED Web Assets (Bahnschrift Typography)
// =============================================================================

// -----------------------------------------------------------------------------
// 1. Setup / Captive Portal Web Page (SoftAP Mode @ 192.168.4.1)
// -----------------------------------------------------------------------------
static const char SETUP_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Mimo Setup</title>
<style>
@font-face{
  font-family:'Bahnschrift';
  src:local('Bahnschrift'),local('DIN Alternate'),local('Segoe UI');
  font-weight:300 700;
  font-display:swap;
}
:root{
  --bg:#070b0e;
  --card:rgba(13,20,28,0.92);
  --border:rgba(0,240,96,0.18);
  --border-focus:#00f060;
  --green:#00f060;
  --green-glow:rgba(0,240,96,0.28);
  --green-dark:#00ae42;
  --text:#ffffff;
  --muted:#8b9bb4;
  --input-bg:#0a1017;
}
*{box-sizing:border-box;margin:0;padding:0;font-family:'Bahnschrift','DIN Alternate',-apple-system,sans-serif}
body{
  background:radial-gradient(circle at 85% 15%, rgba(0,240,96,0.08) 0%, transparent 45%),
             radial-gradient(circle at 15% 85%, rgba(0,174,66,0.08) 0%, transparent 45%),
             var(--bg);
  color:var(--text);
  display:flex;
  justify-content:center;
  align-items:center;
  min-height:100vh;
  padding:16px;
}
.card{
  background:var(--card);
  backdrop-filter:blur(18px);
  border:1px solid var(--border);
  border-radius:20px;
  max-width:440px;
  width:100%;
  padding:28px 24px;
  box-shadow:0 16px 40px rgba(0,0,0,0.8),0 0 24px var(--green-glow);
}
.header{text-align:center;margin-bottom:22px}
.header .logo{font-size:12px;font-weight:700;letter-spacing:3px;color:var(--green);text-transform:uppercase;margin-bottom:4px}
.header h1{font-size:24px;color:#fff;letter-spacing:1px;font-weight:700}
.header p{font-size:13px;color:var(--muted);margin-top:6px}
.field{margin-bottom:16px}
label{display:block;font-size:11px;font-weight:700;text-transform:uppercase;letter-spacing:1px;color:var(--muted);margin-bottom:6px}
input,select{
  width:100%;
  padding:11px 14px;
  background:var(--input-bg);
  border:1px solid rgba(255,255,255,0.1);
  border-radius:10px;
  color:#fff;
  font-size:14px;
  outline:none;
  transition:all 0.2s ease;
}
input:focus,select:focus{
  border-color:var(--green);
  box-shadow:0 0 12px var(--green-glow);
  background:#0e1722;
}
.btn{
  width:100%;
  padding:13px;
  background:linear-gradient(135deg,#00f060,#00ae42);
  border:none;
  border-radius:10px;
  color:#000;
  font-weight:700;
  font-size:14px;
  cursor:pointer;
  margin-top:10px;
  text-transform:uppercase;
  letter-spacing:1px;
  transition:transform 0.15s,filter 0.2s,box-shadow 0.2s;
  box-shadow:0 0 16px var(--green-glow);
}
.btn:hover{filter:brightness(1.15);transform:translateY(-1px)}
.btn:active{transform:translateY(1px)}
.status{margin-top:14px;padding:12px;border-radius:10px;font-size:13px;text-align:center;display:none;line-height:1.4}
.status.info{background:rgba(0,240,96,0.12);color:var(--green);border:1px solid var(--green);display:block}
.status.success{background:rgba(0,240,96,0.18);color:#fff;border:1px solid var(--green);display:block}
.divider{border-top:1px solid rgba(255,255,255,0.08);margin:20px 0}
.tip{font-size:12px;color:var(--muted);margin-top:6px;line-height:1.4}
</style>
</head>
<body>
<div class="card">
  <div class="header">
    <div class="logo">MIMO</div>
    <h1>Wi-Fi & Cloud Setup</h1>
    <p>Connect Mimo to home Wi-Fi and Bambu Cloud</p>
  </div>
  <form id="setupForm">
    <div class="field">
      <label>Select Wi-Fi Network</label>
      <select id="ssidSelect" onchange="checkManualSSID()">
        <option value="">Scanning Wi-Fi networks...</option>
      </select>
    </div>
    <div class="field" id="manualSsidField" style="display:none">
      <label>Manual SSID (Network Name)</label>
      <input type="text" id="manualSsid" placeholder="Enter network name">
    </div>
    <div class="field">
      <label>Wi-Fi Password</label>
      <input type="password" id="wifiPass" placeholder="Enter Wi-Fi password">
    </div>
    <div class="divider"></div>
    <div class="field">
      <label>Bambu Cloud Access Token (Optional)</label>
      <input type="text" id="cloudToken" placeholder="Paste access token (or configure later in Dashboard)">
      <div class="tip">No LAN mode needed! Token enables immediate Bambu Cloud MQTT connection.</div>
    </div>
    <button type="submit" class="btn">Connect & Save</button>
  </form>
  <div id="statusBox" class="status"></div>
</div>
<script>
async function scanNetworks(){
  try{
    const res = await fetch('/api/scan');
    const nets = await res.json();
    const sel = document.getElementById('ssidSelect');
    sel.innerHTML = '<option value="">-- Choose your Wi-Fi --</option>';
    nets.forEach(n=>{
      const opt = document.createElement('option');
      opt.value = n.ssid;
      opt.textContent = `${n.ssid} (${n.rssi} dBm)`;
      sel.appendChild(opt);
    });
    const manual = document.createElement('option');
    manual.value = '__MANUAL__';
    manual.textContent = "+ Enter Hidden / Other SSID...";
    sel.appendChild(manual);
  }catch(e){
    document.getElementById('ssidSelect').innerHTML = '<option value="__MANUAL__">+ Enter SSID manually</option>';
    checkManualSSID();
  }
}
function checkManualSSID(){
  const sel = document.getElementById('ssidSelect');
  const man = document.getElementById('manualSsidField');
  man.style.display = (sel.value === '__MANUAL__') ? 'block' : 'none';
}
document.getElementById('setupForm').onsubmit = async(e)=>{
  e.preventDefault();
  const selVal = document.getElementById('ssidSelect').value;
  const ssid = (selVal === '__MANUAL__') ? document.getElementById('manualSsid').value : selVal;
  const pass = document.getElementById('wifiPass').value;
  const token = document.getElementById('cloudToken').value.trim();

  if(!ssid){alert('Please select or enter your Wi-Fi network!');return;}

  const sBox = document.getElementById('statusBox');
  sBox.className = 'status info';
  sBox.textContent = 'Saving configuration & connecting to ' + ssid + '...';

  await fetch('/api/save_setup', {
    method: 'POST',
    headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({ssid, pass, token})
  });
  sBox.className = 'status success';
  sBox.textContent = 'Configuration saved! Look at your 1.47" display for the assigned IP address.';
};
window.onload = scanNetworks;
</script>
</body>
</html>
)rawliteral";

// -----------------------------------------------------------------------------
// 2. Full Bambu Green & Dark All-in-One Dashboard (http://<device-ip>/)
// -----------------------------------------------------------------------------
static const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>Mimo Hub</title>
<style>
@font-face{
  font-family:'Bahnschrift';
  src:local('Bahnschrift'),local('DIN Alternate'),local('Segoe UI');
  font-weight:300 700;
  font-display:swap;
}
:root{
  --bg:#070b0e;
  --card:rgba(13,20,28,0.92);
  --card-hover:rgba(18,28,39,0.95);
  --border:rgba(0,240,96,0.18);
  --border-focus:#00f060;
  --green:#00f060;
  --green-glow:rgba(0,240,96,0.28);
  --green-dark:#00ae42;
  --amber:#ffaa00;
  --amber-glow:rgba(255,170,0,0.25);
  --cyan:#00f0ff;
  --cyan-glow:rgba(0,240,255,0.25);
  --red:#ff3344;
  --text:#ffffff;
  --muted:#8b9bb4;
  --input-bg:#0a1017;
}
*{box-sizing:border-box;margin:0;padding:0;font-family:'Bahnschrift','DIN Alternate',-apple-system,BlinkMacSystemFont,sans-serif}
body{
  background:radial-gradient(circle at 90% 10%, rgba(0,240,96,0.06) 0%, transparent 45%),
             radial-gradient(circle at 10% 90%, rgba(0,174,66,0.06) 0%, transparent 45%),
             var(--bg);
  color:var(--text);
  padding:16px;
  min-height:100vh;
}
.container{max-width:1100px;margin:0 auto}

/* Header */
header{
  display:flex;
  justify-content:space-between;
  align-items:center;
  flex-wrap:wrap;
  gap:12px;
  padding:16px 22px;
  background:var(--card);
  backdrop-filter:blur(18px);
  border:1px solid var(--border);
  border-radius:18px;
  margin-bottom:18px;
  box-shadow:0 8px 32px rgba(0,0,0,0.6),0 0 18px var(--green-glow);
}
.header-left h1{font-size:22px;color:#fff;letter-spacing:1px;font-weight:700;display:flex;align-items:center;gap:8px}
.header-left h1 span{color:var(--green)}
.header-left p{font-size:13px;color:var(--muted);margin-top:2px}
.header-center{display:flex;align-items:center;gap:6px;flex-wrap:wrap}
.page-btn{
  padding:8px 14px;
  background:var(--input-bg);
  border:1px solid var(--border);
  border-radius:10px;
  color:var(--muted);
  font-size:14px;
  font-weight:700;
  cursor:pointer;
  transition:all 0.2s;
  letter-spacing:0.5px;
}
.page-btn:hover{color:#fff;border-color:var(--green)}
.page-btn.active{background:rgba(0,240,96,0.18);border-color:var(--green);color:var(--green);box-shadow:0 0 10px var(--green-glow)}
.header-right{display:flex;align-items:center;gap:10px}
.badge{
  padding:7px 16px;
  border-radius:20px;
  font-size:12px;
  font-weight:700;
  letter-spacing:1px;
  text-transform:uppercase;
  display:inline-flex;
  align-items:center;
  gap:6px;
}
.badge::before{content:'';width:7px;height:7px;border-radius:50%;display:inline-block}
.badge.online{background:rgba(0,240,96,0.15);color:var(--green);border:1px solid var(--green)}
.badge.online::before{background:var(--green);box-shadow:0 0 8px var(--green)}
.badge.offline{background:rgba(255,51,68,0.15);color:var(--red);border:1px solid var(--red)}
.badge.offline::before{background:var(--red);box-shadow:0 0 8px var(--red)}

/* Bento Grid */
.bento-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(310px,1fr));gap:16px;margin-bottom:18px}
.card{
  background:var(--card);
  backdrop-filter:blur(18px);
  border:1px solid var(--border);
  border-radius:18px;
  padding:20px;
  box-shadow:0 8px 24px rgba(0,0,0,0.5);
  transition:border-color 0.2s;
}
.card:hover{border-color:rgba(0,240,96,0.35)}
.card-header{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
.card h3{font-size:13px;font-weight:700;text-transform:uppercase;letter-spacing:1px;color:var(--muted)}
.card .val-hero{font-size:68px;font-weight:700;color:#fff;line-height:1.1;letter-spacing:1px}

/* Progress Bar */
.progress-bar{height:12px;background:#0d151e;border-radius:6px;overflow:hidden;margin:12px 0}
.progress-fill{
  height:100%;
  background:linear-gradient(90deg,var(--green),#00f0ff);
  width:0%;
  border-radius:6px;
  transition:width 0.4s ease;
  box-shadow:0 0 12px var(--green-glow);
}

/* Thermal Gauge */
.temp-row{display:flex;justify-content:space-between;align-items:center;padding:12px 0;border-bottom:1px solid rgba(255,255,255,0.06)}
.temp-row:last-child{border-bottom:none}
.temp-info h4{font-size:15px;font-weight:700;color:#fff}
.temp-info p{font-size:12px;color:var(--muted)}
.temp-val{font-size:24px;font-weight:700;letter-spacing:0.5px}
.temp-val.noz{color:var(--amber)}
.temp-val.bed{color:var(--cyan)}

/* Eye Interactive Preview */
.face-preview{
  height:95px;
  background:#000;
  border-radius:12px;
  border:1px solid var(--border);
  display:flex;
  justify-content:center;
  align-items:center;
  gap:48px;
  margin-bottom:12px;
  box-shadow:inset 0 0 16px rgba(0,240,96,0.1);
}
.eye-shape{width:32px;height:52px;background:#fff;border-radius:14px;transition:all 0.15s ease}

/* Color Pills */
.color-pills{display:flex;gap:8px;margin-top:8px}
.color-pill{width:28px;height:28px;border-radius:50%;cursor:pointer;border:2px solid transparent;transition:transform 0.15s}
.color-pill:hover{transform:scale(1.12)}
.color-pill.active{border-color:#fff;transform:scale(1.18);box-shadow:0 0 10px rgba(255,255,255,0.5)}

/* Forms & Inputs */
.field{margin-bottom:12px}
label{display:block;font-size:11px;font-weight:700;color:var(--muted);margin-bottom:5px;text-transform:uppercase;letter-spacing:0.8px}
input,select,textarea{
  width:100%;
  padding:10px 12px;
  background:var(--input-bg);
  border:1px solid rgba(255,255,255,0.1);
  border-radius:10px;
  color:#fff;
  font-size:13px;
  outline:none;
  transition:all 0.2s;
}
input:focus,select:focus,textarea:focus{
  border-color:var(--green);
  box-shadow:0 0 10px var(--green-glow);
  background:#0e1722;
}
textarea{resize:vertical;min-height:65px}

/* Buttons */
.btn{
  padding:10px 16px;
  background:linear-gradient(135deg,#00f060,#00ae42);
  border:none;
  border-radius:10px;
  color:#000;
  font-weight:700;
  font-size:12px;
  cursor:pointer;
  letter-spacing:0.5px;
  text-transform:uppercase;
  transition:all 0.2s;
  box-shadow:0 0 12px var(--green-glow);
}
.btn:hover{filter:brightness(1.15);transform:translateY(-1px)}
.btn:active{transform:translateY(1px)}
.btn.secondary{background:var(--input-bg);color:#fff;border:1px solid var(--border);box-shadow:none}
.btn.secondary:hover{border-color:var(--green);background:#101a26}

/* Alert Boxes */
.alert-box{padding:10px 14px;border-radius:8px;font-size:12px;margin-top:10px;display:none;line-height:1.4}
.alert-box.info{background:rgba(0,240,96,0.12);color:var(--green);border:1px solid var(--green);display:block}
.alert-box.success{background:rgba(0,240,96,0.18);color:#fff;border:1px solid var(--green);display:block}
.alert-box.error{background:rgba(255,51,68,0.15);color:var(--red);border:1px solid var(--red);display:block}

/* Lower Section Bento */
.lower-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(310px,1fr));gap:16px}
.ota-bar{height:10px;background:#0d151e;border-radius:5px;overflow:hidden;margin-top:12px;display:none}
.ota-fill{height:100%;background:linear-gradient(90deg,var(--green),#00f0ff);width:0%}
</style>
</head>
<body>
<div class="container">
  <!-- Top Navigation & Header -->
  <header>
    <div class="header-left">
      <h1><span>MIMO</span></h1>
      <p id="subStatusText">Live Telemetry & Screen Control</p>
    </div>

    <!-- On-Device Screen Page Switcher -->
    <div class="header-center">
      <button class="page-btn active" id="btnPage0" onclick="switchDevicePage(0)">Eyes</button>
      <button class="page-btn" id="btnPage1" onclick="switchDevicePage(1)">Progress</button>
      <button class="page-btn" id="btnPage2" onclick="switchDevicePage(2)">Temps</button>
      <button class="page-btn" id="btnPage3" onclick="switchDevicePage(3)">Job ETA</button>
      <button class="page-btn" id="btnPage4" onclick="switchDevicePage(4)">Network</button>
      <button class="page-btn" id="btnAutoCycle" onclick="toggleAutoCycle()">Auto-Cycle</button>
    </div>

    <div class="header-right">
      <div id="connBadge" class="badge offline">CONNECTING...</div>
    </div>
  </header>

  <!-- Bento Grid: Main Live Cards -->
  <div class="bento-grid">
    <!-- Card 1: 3D Print Hero -->
    <div class="card">
      <div class="card-header">
        <h3>Current 3D Print Job</h3>
        <span id="jobStageBadge" style="font-size:11px;font-weight:700;color:var(--green);text-transform:uppercase">Standby</span>
      </div>
      <div id="jobFile" style="font-size:20px;font-weight:700;color:#fff;white-space:nowrap;overflow:hidden;text-overflow:ellipsis">Idle / Ready</div>
      
      <div style="display:flex;align-items:baseline;justify-content:space-between;margin-top:14px">
        <div id="jobPct" class="val-hero">0%</div>
        <div id="jobEta" style="font-size:16px;font-weight:700;color:var(--green)">-- left</div>
      </div>

      <div class="progress-bar"><div id="jobProgFill" class="progress-fill"></div></div>

      <div style="display:flex;justify-content:space-between;font-size:14px;color:var(--muted)">
        <span id="jobLayer">Layer: -- / --</span>
      </div>
    </div>

    <!-- Card 2: Thermal & Machine Telemetry -->
    <div class="card">
      <div class="card-header">
        <h3>Thermal & Telemetry</h3>
        <span id="printerModelText" style="font-size:11px;font-weight:700;color:var(--cyan)">BAMBU 3D</span>
      </div>

      <div class="temp-row">
        <div class="temp-info">
          <h4>Nozzle Temperature</h4>
          <p id="nozTargetText">Target: --°C</p>
        </div>
        <div id="nozCurTemp" class="temp-val noz">--°C</div>
      </div>

      <div class="temp-row">
        <div class="temp-info">
          <h4>Heatbed Temperature</h4>
          <p id="bedTargetText">Target: --°C</p>
        </div>
        <div id="bedCurTemp" class="temp-val bed">--°C</div>
      </div>

      <div class="temp-row">
        <div class="temp-info">
          <h4>Wi-Fi Connection</h4>
          <p id="wifiSignalText">Signal: -- dBm</p>
        </div>
        <div id="wifiStatusText" class="temp-val" style="color:var(--green);font-size:16px">Connected</div>
      </div>
    </div>

    <!-- Card 3: Companion Face Controller -->
    <div class="card">
      <div class="card-header">
        <h3>1.47" Display Character</h3>
        <span id="brightVal" style="font-size:11px;font-weight:700;color:var(--green)">100% Bright</span>
      </div>

      <div class="face-preview" id="facePreview">
        <div class="eye-shape" id="leftEye"></div>
        <div class="eye-shape" id="rightEye"></div>
      </div>

      <div class="field">
        <label>Character Expression / Mood</label>
        <select id="moodSelect" onchange="setMood(this.value)">
          <option value="AUTO">Auto (Driven by 3D Printer)</option>
          <option value="IDLE">Relaxed Idle (Breathing)</option>
          <option value="PRINTING">Printing Scan (Tracking)</option>
          <option value="PREPARING">Attentive Preparing</option>
          <option value="PAUSED">Inquisitive Squint</option>
          <option value="FINISH">Ecstatic Joyful (^ ^)</option>
          <option value="ERROR">Alert / Shocked (> <)</option>
        </select>
      </div>

      <div style="display:flex;justify-content:space-between;align-items:center;margin-top:10px">
        <div>
          <label>Eye Color</label>
          <div class="color-pills">
            <div class="color-pill active" style="background:#ffffff" onclick="setColor(0,this,'#ffffff')"></div>
            <div class="color-pill" style="background:#00f0ff" onclick="setColor(1,this,'#00f0ff')"></div>
            <div class="color-pill" style="background:#00f060" onclick="setColor(2,this,'#00f060')"></div>
            <div class="color-pill" style="background:#ffaa00" onclick="setColor(3,this,'#ffaa00')"></div>
            <div class="color-pill" style="background:#f43f5e" onclick="setColor(4,this,'#f43f5e')"></div>
            <div class="color-pill" style="background:#ef4444" onclick="setColor(5,this,'#ef4444')"></div>
          </div>
        </div>
        <button class="btn secondary" onclick="toggleFlip()" style="margin-top:14px">Flip 180°</button>
      </div>
    </div>
  </div>

  <!-- Lower Section: Unified Connection & Tools -->
  <div class="lower-grid">
    <!-- Printer Connection Card -->
    <div class="card">
      <div class="card-header">
        <h3>Printer Connection Method</h3>
        <span id="connModeTag" style="font-size:11px;color:var(--green)">HYBRID</span>
      </div>

      <div class="field">
        <label>Connection Mode</label>
        <select id="connModeSelect" onchange="changeConnMode(this.value)">
          <option value="2">Hybrid (recommended)</option>
          <option value="0">Cloud only</option>
          <option value="1">Local only</option>
        </select>
        <p id="connModeDesc" style="font-size:12px;color:var(--muted);margin-top:8px;line-height:1.45">
          Hybrid (recommended): combines cloud and local data and automatically uses the better status path. Local camera snapshots remain available on supported printers.
        </p>
      </div>

      <!-- Local LAN Settings (Hybrid & Local only) -->
      <div id="localSection" style="border-top:1px solid rgba(255,255,255,0.06);padding-top:12px;margin-top:8px">
        <label style="color:var(--cyan);margin-bottom:8px">Local Printer (LAN)</label>
        <div class="field">
          <label>Printer IP Address</label>
          <input type="text" id="cfgLocalIp" placeholder="e.g. 192.168.1.71">
        </div>
        <div class="field">
          <label>Printer Serial Number</label>
          <input type="text" id="cfgLocalSerial" placeholder="e.g. 03900D641301285">
        </div>
        <div class="field">
          <label>LAN Access Code</label>
          <input type="password" id="cfgLocalCode" placeholder="8-digit Access Code">
        </div>
        <button class="btn secondary" onclick="saveLocalConfig()" style="width:100%;margin-bottom:12px">Save Local Connection</button>
      </div>

      <!-- Cloud Settings (Hybrid & Cloud only) -->
      <div id="cloudSection" style="border-top:1px solid rgba(255,255,255,0.06);padding-top:12px;margin-top:4px">
        <label style="color:var(--green);margin-bottom:8px">Bambu Cloud</label>
        <div style="display:flex;gap:8px;margin-bottom:12px">
          <button type="button" class="btn secondary" id="methodTokenBtn" onclick="toggleCloudMethod('token')" style="flex:1">Paste Access Token</button>
          <button type="button" class="btn secondary" id="methodLoginBtn" onclick="toggleCloudMethod('login')" style="flex:1">Account Login</button>
        </div>

        <!-- Token Method -->
        <div id="cloudMethodToken">
          <div class="field">
            <label>Bambu JWT Access Token</label>
            <textarea id="cfgCloudToken" placeholder="Paste your Bambu Access Token (starts with eyJ...)"></textarea>
          </div>
          <div class="field">
            <label>Cloud Region</label>
            <select id="cfgCloudRegion">
              <option value="us">Global / North America / Europe (us.mqtt.bambulab.com)</option>
              <option value="cn">China (cn.mqtt.bambulab.com)</option>
            </select>
          </div>
          <button class="btn" onclick="connectViaToken()" style="width:100%">Connect via Token</button>
        </div>

        <!-- Login Method -->
        <div id="cloudMethodLogin" style="display:none">
          <div class="field">
            <label>Bambu Account Email</label>
            <input type="text" id="cfgEmail" placeholder="your-bambu-email@example.com">
          </div>
          <div class="field">
            <label>Password</label>
            <input type="password" id="cfgPassword" placeholder="Enter password">
          </div>
          <div class="field">
            <label>Region</label>
            <select id="cfgLoginRegion">
              <option value="us">Global / North America / Europe</option>
              <option value="cn">China</option>
            </select>
          </div>
          <button class="btn" onclick="submitCloudLogin()" style="width:100%">Sign In & Connect</button>
        </div>

        <!-- 2FA Modal -->
        <div id="verifyCodeBox" style="display:none;margin-top:12px;padding:12px;background:#0a1017;border-radius:10px;border:1px solid var(--border)">
          <label style="color:var(--green)">Enter 6-Digit Email Verification Code</label>
          <input type="text" id="cfgVerifyCode" placeholder="Enter code" style="margin-bottom:8px">
          <button class="btn" onclick="submitVerifyCode()" style="width:100%">Verify Code</button>
        </div>

        <!-- Bound Printer Selector -->
        <div id="devicePickerBox" style="margin-top:14px;display:none">
          <div class="field">
            <label>Discovered Printers on Account</label>
            <select id="boundDeviceSelect" onchange="selectBoundDevice(this.value)">
              <option value="">Discovering printers...</option>
            </select>
          </div>
        </div>
      </div>

      <div id="cloudAlert" class="alert-box"></div>
    </div>

    <!-- OTA Firmware & Tools Card -->
    <div class="card">
      <div class="card-header">
        <h3>Firmware OTA Update (WLED-Style)</h3>
        <span style="font-size:11px;color:var(--muted)">v2.0 PlatformIO</span>
      </div>
      <p style="font-size:12px;color:var(--muted);margin-bottom:12px">Upload compiled <code>firmware.bin</code> directly over Wi-Fi without USB.</p>

      <div style="border:1px dashed var(--border);border-radius:12px;padding:18px;text-align:center">
        <input type="file" id="otaFile" accept=".bin" style="margin-bottom:12px">
        <button class="btn" onclick="performOta()" style="width:100%">Upload & Flash Firmware</button>
        <div id="otaBar" class="ota-bar"><div id="otaFill" class="ota-fill"></div></div>
        <p id="otaStatus" style="font-size:12px;margin-top:10px;color:var(--green)"></p>
      </div>

      <div style="margin-top:16px;border-top:1px solid rgba(255,255,255,0.06);padding-top:14px">
        <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:8px">
          <label style="margin:0">Animated GIF Player &amp; Gallery (320x172)</label>
          <span id="gifStorageBadge" style="font-size:11px;font-weight:700;color:var(--cyan)">CHECKING...</span>
        </div>
        <form id="gifForm" style="display:flex;gap:8px;margin-bottom:10px">
          <input type="file" id="gifInput" accept=".gif" style="flex:1">
          <button type="submit" class="btn secondary">Upload GIF</button>
        </form>
        <div style="display:flex;gap:8px;margin-bottom:10px">
          <button type="button" class="btn" style="flex:1;background:var(--green);color:#000;font-weight:700" onclick="playGifOnDevice()">Play Default GIF</button>
          <button type="button" class="btn secondary" style="flex:1" onclick="stopGifOnDevice()">Back to Eyes</button>
          <button type="button" class="btn secondary" onclick="rescanSdGallery()">Refresh</button>
        </div>
        <div id="gifGallery" style="max-height:210px;overflow-y:auto;border:1px solid rgba(255,255,255,0.08);border-radius:10px;padding:8px;background:var(--input-bg)">
          <p style="font-size:12px;color:var(--muted);text-align:center">Loading saved GIFs...</p>
        </div>
        <p id="gifStatus" style="font-size:12px;margin-top:8px;color:var(--muted);text-align:center">Upload or copy .gif files to SD card</p>
      </div>
    </div>
  </div>
</div>

<script>
let g_autoCycle = false;

// Screen Page Switcher
async function switchDevicePage(p){
  document.querySelectorAll('.header-center .page-btn').forEach((b,i)=>{
    if(i < 5) b.classList.toggle('active', i === p);
  });
  await fetch('/api/screen/page?val=' + p, {method:'POST'});
}

async function toggleAutoCycle(){
  g_autoCycle = !g_autoCycle;
  document.getElementById('btnAutoCycle').classList.toggle('active', g_autoCycle);
  await fetch('/api/screen/autocycle?val=' + (g_autoCycle ? 1 : 0), {method:'POST'});
}

function toggleCloudMethod(m){
  document.getElementById('cloudMethodToken').style.display = (m==='token') ? 'block' : 'none';
  document.getElementById('cloudMethodLogin').style.display = (m==='login') ? 'block' : 'none';
  document.getElementById('methodTokenBtn').style.borderColor = (m==='token') ? 'var(--green)' : 'var(--border)';
  document.getElementById('methodLoginBtn').style.borderColor = (m==='login') ? 'var(--green)' : 'var(--border)';
}

async function updateTelemetry(){
  try{
    const res = await fetch('/api/status');
    const d = await res.json();
    const isOnline = d.mqtt;
    const modeLabel = d.is_cloud ? 'CLOUD' : 'LAN';
    
    document.getElementById('connBadge').textContent = isOnline ? `BAMBU ${modeLabel} ONLINE` : `OFFLINE`;
    document.getElementById('connBadge').className = 'badge ' + (isOnline ? 'online' : 'offline');
    document.getElementById('subStatusText').textContent = d.status_msg || (isOnline ? 'Connected to Bambu MQTT' : 'Disconnected');

    // Page indicator synchronization
    if(typeof d.current_page !== 'undefined'){
      document.querySelectorAll('.header-center .page-btn').forEach((b,i)=>{
        if(i < 5) b.classList.toggle('active', i === d.current_page);
      });
    }
    if(typeof d.auto_cycle !== 'undefined'){
      g_autoCycle = d.auto_cycle;
      document.getElementById('btnAutoCycle').classList.toggle('active', g_autoCycle);
    }

    // Print Telemetry
    document.getElementById('jobFile').textContent = d.file || 'Idle / Ready';
    document.getElementById('jobStageBadge').textContent = d.stage || d.gcode || 'Standby';
    document.getElementById('jobPct').textContent = d.percent + '%';
    document.getElementById('jobProgFill').style.width = d.percent + '%';

    const hrs = Math.floor(d.remaining / 60);
    const mins = d.remaining % 60;
    document.getElementById('jobEta').textContent = (hrs > 0) ? `${hrs}h ${mins}m left` : `${mins}m left`;
    document.getElementById('jobLayer').textContent = `Layer: ${d.layer_cur || 0} / ${d.layer_total || 0}`;

    // Thermal
    document.getElementById('nozCurTemp').textContent = `${Math.round(d.nozzle_temp || 0)}°C`;
    document.getElementById('nozTargetText').textContent = `Target: ${Math.round(d.nozzle_target || 0)}°C`;
    document.getElementById('bedCurTemp').textContent = `${Math.round(d.bed_temp || 0)}°C`;
    document.getElementById('bedTargetText').textContent = `Target: ${Math.round(d.bed_target || 0)}°C`;

    if(typeof d.conn_mode !== 'undefined' && !g_connModeInit){
      g_connModeInit = true;
      updateConnModeUI(String(d.conn_mode), false);
    }
  }catch(e){}
}

let g_connModeInit = false;
const CONN_DESC = {
  '2': 'Hybrid (recommended): combines cloud and local data and automatically uses the better status path. Local camera snapshots remain available on supported printers.',
  '0': 'Cloud only: uses Bambu Cloud for status and cover previews. Local MQTT and local camera snapshots are disabled.',
  '1': 'Local only: connects directly to the printer without requiring a Bambu Cloud account. Cloud cover previews are unavailable.'
};
const CONN_TAG = {'2':'HYBRID', '0':'CLOUD ONLY', '1':'LOCAL ONLY'};

function updateConnModeUI(val, save){
  const sel = document.getElementById('connModeSelect');
  if(sel) sel.value = val;
  document.getElementById('connModeDesc').textContent = CONN_DESC[val] || CONN_DESC['2'];
  document.getElementById('connModeTag').textContent = CONN_TAG[val] || 'HYBRID';
  document.getElementById('localSection').style.display = (val === '0') ? 'none' : 'block';
  document.getElementById('cloudSection').style.display = (val === '1') ? 'none' : 'block';
  if(save){
    fetch('/api/conn_mode', {method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({mode: parseInt(val,10)})});
  }
}

function changeConnMode(val){
  updateConnModeUI(val, true);
}

async function saveLocalConfig(){
  const ip = document.getElementById('cfgLocalIp').value.trim();
  const serial = document.getElementById('cfgLocalSerial').value.trim();
  const code = document.getElementById('cfgLocalCode').value.trim();
  const mode = parseInt(document.getElementById('connModeSelect').value || '1', 10);
  const alertEl = document.getElementById('cloudAlert');
  if(!ip || !serial){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Please enter Printer IP and Serial Number.';
    return;
  }
  alertEl.className = 'alert-box info';
  alertEl.textContent = 'Saving local connection...';
  try{
    const res = await fetch('/api/config', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify({ip, serial, code, mode})
    });
    if(res.ok){
      alertEl.className = 'alert-box success';
      alertEl.textContent = 'Local connection saved! Connecting...';
    }else{
      alertEl.className = 'alert-box error';
      alertEl.textContent = 'Failed to save local connection.';
    }
  }catch(e){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Network error: ' + e;
  }
}

async function setMood(m){await fetch('/api/mood?val='+m);}
async function setColor(c,el,hex){
  document.querySelectorAll('.color-pill').forEach(p=>p.classList.remove('active'));
  el.classList.add('active');
  document.getElementById('leftEye').style.background = hex;
  document.getElementById('rightEye').style.background = hex;
  await fetch('/api/color?val='+c);
}
async function toggleFlip(){await fetch('/api/flip');}

// Cloud Token Connect
async function connectViaToken(){
  const token = document.getElementById('cfgCloudToken').value.trim();
  const region = document.getElementById('cfgCloudRegion').value;
  const alertEl = document.getElementById('cloudAlert');

  if(!token){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Please paste your Bambu Access Token.';
    return;
  }

  alertEl.className = 'alert-box info';
  alertEl.textContent = 'Validating token & discovering printers...';

  try{
    const res = await fetch('/api/bambu/token', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({token, region})
    });
    const d = await res.json();
    if(d.success){
      alertEl.className = 'alert-box success';
      alertEl.textContent = `Connected as ${d.username}! Linked: ${d.serial}`;
      populateDeviceList(d.devices, d.serial);
      updateTelemetry();
    }else{
      alertEl.className = 'alert-box error';
      alertEl.textContent = 'Error: ' + (d.message || 'Token verification failed');
    }
  }catch(e){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Network error contacting device.';
  }
}

// Cloud Account Login
async function submitCloudLogin(){
  const email = document.getElementById('cfgEmail').value.trim();
  const password = document.getElementById('cfgPassword').value;
  const region = document.getElementById('cfgLoginRegion').value;
  const alertEl = document.getElementById('cloudAlert');

  if(!email || !password){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Please enter both email and password.';
    return;
  }

  alertEl.className = 'alert-box info';
  alertEl.textContent = 'Signing in to Bambu Cloud...';

  try{
    const res = await fetch('/api/bambu/login', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({email, password, region})
    });
    const d = await res.json();
    if(d.success){
      alertEl.className = 'alert-box success';
      alertEl.textContent = `Successfully signed in as ${d.username}!`;
      populateDeviceList(d.devices, d.serial);
      updateTelemetry();
    }else if(d.verify_required){
      alertEl.className = 'alert-box info';
      alertEl.textContent = 'Verification code required! Check your email and enter code below.';
      document.getElementById('verifyCodeBox').style.display = 'block';
    }else{
      alertEl.className = 'alert-box error';
      alertEl.textContent = 'Login failed: ' + (d.message || 'Invalid credentials');
    }
  }catch(e){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Connection error.';
  }
}

// 2FA Verification Submission
async function submitVerifyCode(){
  const email = document.getElementById('cfgEmail').value.trim();
  const code = document.getElementById('cfgVerifyCode').value.trim();
  const region = document.getElementById('cfgLoginRegion').value;
  const alertEl = document.getElementById('cloudAlert');

  if(!code){alert('Please enter the 6-digit code.');return;}

  alertEl.className = 'alert-box info';
  alertEl.textContent = 'Verifying code...';

  try{
    const res = await fetch('/api/bambu/verify', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({email, code, region})
    });
    const d = await res.json();
    if(d.success){
      alertEl.className = 'alert-box success';
      alertEl.textContent = 'Verified and logged in! Connected to printer.';
      document.getElementById('verifyCodeBox').style.display = 'none';
      populateDeviceList(d.devices, d.serial);
      updateTelemetry();
    }else{
      alertEl.className = 'alert-box error';
      alertEl.textContent = 'Verification failed: ' + (d.message || 'Invalid code');
    }
  }catch(e){
    alertEl.className = 'alert-box error';
    alertEl.textContent = 'Connection error.';
  }
}

function populateDeviceList(devices, activeSerial){
  if(!devices || !devices.length) return;
  const box = document.getElementById('devicePickerBox');
  const sel = document.getElementById('boundDeviceSelect');
  box.style.display = 'block';
  sel.innerHTML = '';
  devices.forEach(dev => {
    const opt = document.createElement('option');
    opt.value = dev.dev_id;
    opt.textContent = `${dev.name} (${dev.model}) - ${dev.dev_id} ${dev.online ? '[Online]' : '[Offline]'}`;
    if(dev.dev_id === activeSerial) opt.selected = true;
    sel.appendChild(opt);
  });
}

async function selectBoundDevice(serial){
  if(!serial) return;
  await fetch('/api/bambu/select_device', {
    method: 'POST',
    headers: {'Content-Type': 'application/json'},
    body: JSON.stringify({serial})
  });
  updateTelemetry();
}

// GIF Upload, Gallery & Playback Controls
async function loadGifGallery(){
  const box = document.getElementById('gifGallery');
  const badge = document.getElementById('gifStorageBadge');
  try{
    const res = await fetch('/api/gifs');
    const d = await res.json();
    badge.textContent = d.sd ? 'SD CARD READY' : 'INTERNAL FLASH';
    badge.style.color = d.sd ? 'var(--green)' : 'var(--amber)';

    const files = d.files || [];
    if(!files.length){
      box.innerHTML = '<p style="font-size:12px;color:var(--muted);text-align:center;padding:10px 0">No .gif files found. Upload one or copy .gif files to your SD card.</p>';
      return;
    }
    box.innerHTML = '';
    files.forEach(f=>{
      const row = document.createElement('div');
      row.style.cssText = 'display:flex;align-items:center;justify-content:space-between;gap:8px;padding:7px 8px;border-bottom:1px solid rgba(255,255,255,0.06)';
      const kb = (f.size / 1024).toFixed(1);
      const isActive = d.playing && d.current === f.name;

      const info = document.createElement('div');
      info.style.cssText = 'min-width:0;flex:1';
      const title = document.createElement('div');
      title.style.cssText = 'font-size:13px;font-weight:700;color:' + (isActive ? 'var(--green)' : '#fff') + ';white-space:nowrap;overflow:hidden;text-overflow:ellipsis';
      title.textContent = f.name.replace(/^\//, '');
      const meta = document.createElement('div');
      meta.style.cssText = 'font-size:11px;color:var(--muted)';
      meta.textContent = `${kb} KB | ${(f.src || 'sd').toUpperCase()}` + (isActive ? ' | PLAYING' : '');
      info.appendChild(title);
      info.appendChild(meta);

      const btns = document.createElement('div');
      btns.style.cssText = 'display:flex;gap:6px;flex-shrink:0';
      const playBtn = document.createElement('button');
      playBtn.type = 'button';
      playBtn.className = 'btn';
      playBtn.style.cssText = 'padding:5px 10px;font-size:12px;background:var(--green);color:#000;font-weight:700';
      playBtn.textContent = 'Play';
      playBtn.onclick = ()=>playGifOnDevice(f.name);

      const delBtn = document.createElement('button');
      delBtn.type = 'button';
      delBtn.className = 'btn secondary';
      delBtn.style.cssText = 'padding:5px 9px;font-size:12px;color:var(--red)';
      delBtn.textContent = 'Del';
      delBtn.onclick = ()=>deleteGifFile(f.name);

      btns.appendChild(playBtn);
      btns.appendChild(delBtn);
      row.appendChild(info);
      row.appendChild(btns);
      box.appendChild(row);
    });
  }catch(e){
    box.innerHTML = '<p style="font-size:12px;color:var(--red);text-align:center">Failed to load gallery</p>';
  }
}

async function rescanSdGallery(){
  const statusEl = document.getElementById('gifStatus');
  statusEl.textContent = 'Scanning SD card...';
  statusEl.style.color = 'var(--cyan)';
  try{
    await fetch('/api/sd/rescan', {method:'POST'});
    await loadGifGallery();
    statusEl.textContent = 'Gallery refreshed.';
    statusEl.style.color = 'var(--green)';
  }catch(e){
    statusEl.textContent = 'Rescan failed: ' + e;
    statusEl.style.color = 'var(--red)';
  }
}

document.getElementById('gifForm').onsubmit = async(e)=>{
  e.preventDefault();
  const file = document.getElementById('gifInput').files[0];
  if(!file){alert('Choose a .gif file!');return;}
  const statusEl = document.getElementById('gifStatus');
  statusEl.textContent = 'Uploading ' + file.name + '...';
  statusEl.style.color = 'var(--cyan)';
  const fd = new FormData();
  fd.append('file', file);
  try{
    const res = await fetch('/api/upload_gif', {method:'POST', body: fd});
    statusEl.textContent = (await res.text()) + ': ' + file.name;
    statusEl.style.color = 'var(--green)';
    loadGifGallery();
  }catch(err){
    statusEl.textContent = 'Upload failed: ' + err;
    statusEl.style.color = 'var(--red)';
  }
};

async function playGifOnDevice(filePath){
  const statusEl = document.getElementById('gifStatus');
  statusEl.textContent = 'Starting GIF playback...';
  statusEl.style.color = 'var(--green)';
  try{
    const url = filePath ? ('/api/gif/play?file=' + encodeURIComponent(filePath)) : '/api/gif/play';
    const res = await fetch(url, {method:'POST'});
    statusEl.textContent = await res.text();
    loadGifGallery();
  }catch(e){
    statusEl.textContent = 'Error: ' + e;
    statusEl.style.color = 'var(--red)';
  }
}

async function deleteGifFile(filePath){
  if(!confirm('Delete ' + filePath + '?')) return;
  const statusEl = document.getElementById('gifStatus');
  try{
    const res = await fetch('/api/gif/delete?file=' + encodeURIComponent(filePath), {method:'POST'});
    statusEl.textContent = await res.text();
    statusEl.style.color = 'var(--muted)';
    loadGifGallery();
  }catch(e){
    statusEl.textContent = 'Delete error: ' + e;
    statusEl.style.color = 'var(--red)';
  }
}

async function stopGifOnDevice(){
  const statusEl = document.getElementById('gifStatus');
  statusEl.textContent = 'Returning screen to Eyes...';
  statusEl.style.color = 'var(--green)';
  try{
    const res = await fetch('/api/gif/stop', {method:'POST'});
    statusEl.textContent = await res.text();
    loadGifGallery();
  }catch(e){
    statusEl.textContent = 'Error: ' + e;
    statusEl.style.color = 'var(--red)';
  }
}
loadGifGallery();

// WLED-Style OTA Updater
function performOta(){
  const fileInput = document.getElementById('otaFile');
  if(!fileInput.files.length){alert('Please select a firmware .bin file first!');return;}
  const file = fileInput.files[0];
  const otaBar = document.getElementById('otaBar');
  const otaFill = document.getElementById('otaFill');
  const otaStatus = document.getElementById('otaStatus');

  otaBar.style.display = 'block';
  otaStatus.textContent = 'Uploading firmware ' + file.name + '...';

  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);

  xhr.upload.onprogress = (e)=>{
    if(e.lengthComputable){
      const pct = Math.round((e.loaded / e.total) * 100);
      otaFill.style.width = pct + '%';
      otaStatus.textContent = 'Uploading: ' + pct + '%';
    }
  };

  xhr.onload = ()=>{
    if(xhr.status === 200){
      otaStatus.style.color = '#00f060';
      otaStatus.textContent = 'OTA Flash Successful! Rebooting device in 3 seconds...';
      setTimeout(()=>{window.location.reload();}, 6000);
    }else{
      otaStatus.style.color = '#ff3344';
      otaStatus.textContent = 'OTA Update Failed: ' + xhr.responseText;
    }
  };

  xhr.onerror = ()=>{
    otaStatus.style.color = '#ff3344';
    otaStatus.textContent = 'Network error during OTA upload.';
  };

  const fd = new FormData();
  fd.append('update', file);
  xhr.send(fd);
}

setInterval(updateTelemetry, 2500);
updateTelemetry();
</script>
</body>
</html>
)rawliteral";
