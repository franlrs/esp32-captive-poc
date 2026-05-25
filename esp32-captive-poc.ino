/*
  =============================================================================
  ⚠️ LEGAL NOTICE AND DISCLAIMER ⚠️
  This project ("ESP32 Captive Portal") is published strictly for EDUCATIONAL
  and network/IoT research purposes.
  
  It MUST NOT be used to deploy fake networks (Evil Twin), intercept user 
  traffic without consent, or for any illegal activity.
  The author is not responsible for the misuse of this code. By using it, 
  you agree that you do so at your own risk and in controlled test environments.
  =============================================================================

  Captive Portal v1.0 - ESP32-S3
  ─────────────────────────────────────────────────────────────────────────────
*/

#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <LittleFS.h>

DNSServer dnsServer;
WebServer server(80);

const byte DNS_PORT = 53;
const char* AP_SSID    = "Guest WiFi (Test)";     // Test network name
const char* FW_VERSION = "1.0";
const char* ADMIN_URL  = "/admin-logs";           // Admin panel URL
const char* ADMIN_PASS = "CHANGE_THIS_PASS_123";  // Change this before deploying!

const unsigned long SESSION_DURATION_MS = 30UL * 60UL * 1000UL; // 30 min user session
const unsigned long ADMIN_SESSION_MS    = 15UL * 60UL * 1000UL; // 15 min admin session

// ─── IP Auth (Users) ──────────────────────────────────────────────────────────
struct AuthedIP { String ip; unsigned long expiryMs; String name; };
const int MAX_AUTHED = 15;
AuthedIP authedIPs[MAX_AUTHED];

bool isIPAuthed(const String &ip) {
  for (int i = 0; i < MAX_AUTHED; i++) {
    if (authedIPs[i].ip == ip && authedIPs[i].expiryMs > 0 && millis() < authedIPs[i].expiryMs)
      return true;
  }
  return false;
}

void addAuthedIP(const String &ip, const String &name) {
  for (int i = 0; i < MAX_AUTHED; i++) {
    if (authedIPs[i].ip == ip) {
      authedIPs[i].expiryMs = millis() + SESSION_DURATION_MS;
      authedIPs[i].name = name;
      return;
    }
  }
  for (int i = 0; i < MAX_AUTHED; i++) {
    if (authedIPs[i].expiryMs == 0 || millis() >= authedIPs[i].expiryMs) {
      authedIPs[i].ip = ip;
      authedIPs[i].expiryMs = millis() + SESSION_DURATION_MS;
      authedIPs[i].name = name; return;
    }
  }
  int oldest = 0;
  for (int i = 1; i < MAX_AUTHED; i++)
    if (authedIPs[i].expiryMs < authedIPs[oldest].expiryMs) oldest = i;
  authedIPs[oldest].ip = ip; authedIPs[oldest].expiryMs = millis() + SESSION_DURATION_MS;
  authedIPs[oldest].name = name;
}

void removeAuthedIP(const String &ip) {
  for (int i = 0; i < MAX_AUTHED; i++)
    if (authedIPs[i].ip == ip) { authedIPs[i].expiryMs = 0;
      authedIPs[i].ip = ""; }
}

// ─── Admin session (cookie-based) ─────────────────────────────────────────────
String adminToken  = "";
unsigned long adminExpiry = 0;

bool checkAdminSession() {
  if (adminToken.length() == 0 || millis() >= adminExpiry) return false;
  if (!server.hasHeader("Cookie")) return false;
  return server.header("Cookie").indexOf("adm=" + adminToken) >= 0;
}

String genToken() {
  String t;
  for (int i = 0; i < 16; ++i) t += "0123456789ABCDEF"[random(0,16)]; return t;
}

// ─── Static HTML — Login ──────────────────────────────────────────────────────
const char DEFAULT_INDEX[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Guest WiFi</title>
<style>
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
html,body{height:100%}
body{min-height:100vh;background:#0a0f1e;background-image:radial-gradient(ellipse at 20% 50%,rgba(59,130,246,.15) 0,transparent 60%),radial-gradient(ellipse at 80% 20%,rgba(99,102,241,.1) 0,transparent 50%);display:flex;align-items:center;justify-content:center;font-family:-apple-system,BlinkMacSystemFont,'SF Pro Display','Segoe UI',sans-serif;padding:1.5rem}
.card{background:rgba(30,41,59,.95);backdrop-filter:blur(20px);-webkit-backdrop-filter:blur(20px);border:1px solid rgba(255,255,255,.08);border-radius:1.75rem;padding:2.25rem 1.75rem;width:100%;max-width:380px;box-shadow:0 32px 80px rgba(0,0,0,.6)}
.icon{text-align:center;margin-bottom:1.25rem;font-size:2.5rem;line-height:1}
h1{color:#f1f5f9;font-size:1.5rem;font-weight:700;text-align:center;letter-spacing:-.02em;margin-bottom:.5rem}
.sub{color:#64748b;font-size:.9rem;text-align:center;margin-bottom:2rem;line-height:1.5}
label{display:block;color:#94a3b8;font-size:.8rem;font-weight:600;letter-spacing:.05em;text-transform:uppercase;margin-bottom:.6rem}
input[type=text]{width:100%;background:#0f172a;border:1.5px solid #1e293b;color:#f1f5f9;font-size:1.05rem;padding:.9rem 1.1rem;border-radius:.9rem;outline:none;transition:border-color .2s,box-shadow .2s;-webkit-appearance:none;appearance:none}
input[type=text]:focus{border-color:#3b82f6;box-shadow:0 0 0 3px rgba(59,130,246,.15)}
input[type=text]::placeholder{color:#334155}
button{margin-top:1.1rem;width:100%;background:linear-gradient(135deg,#3b82f6,#6366f1);color:#fff;border:none;padding:1rem;font-size:1rem;font-weight:700;border-radius:.9rem;cursor:pointer;letter-spacing:.01em;transition:opacity .15s,transform .1s;-webkit-appearance:none}
button:active{opacity:.85;transform:scale(.98)}
.sep{border:none;border-top:1px solid rgba(255,255,255,.06);margin:1.5rem 0}
.links{text-align:center;font-size:.8rem;color:#475569}
.links a{color:#3b82f6;text-decoration:none}
.badge{display:inline-block;margin-top:1.25rem;width:100%;text-align:center;background:rgba(59,130,246,.1);border:1px solid rgba(59,130,246,.2);border-radius:.6rem;padding:.5rem;color:#60a5fa;font-size:.78rem}
.edu-badge{display:inline-block;margin-bottom:1rem;width:100%;text-align:center;background:rgba(245,158,11,.1);border:1px solid rgba(245,158,11,.3);border-radius:.6rem;padding:.3rem;color:#fbbf24;font-size:.7rem;font-weight:bold;text-transform:uppercase}
</style>
</head>
<body>
<div class="card">
  <div class="edu-badge">⚠️ IoT Lab Environment</div>
  <div class="icon">📶</div>
  <h1>WiFi Access</h1>
  <p class="sub">Enter your name to access the guest network</p>
  <form action="/login" method="POST">
    <label for="n">Your full name</label>
    <input type="text" id="n" name="name" placeholder="E.g., John Doe" required autocomplete="off" autofocus>
    <button type="submit">Connect →</button>
  </form>
  <hr class="sep">
  <div class="links"><a href="/info">Information</a> &nbsp;·&nbsp;<a href="/terms">Terms of use</a></div>
  <div class="badge">🔒 Locally managed connection · No external internet access</div>
</div>
</body>
</html>
)rawliteral";

const char DEFAULT_INFO[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Info</title>
<style>*{box-sizing:border-box}body{background:#0a0f1e;color:#cbd5e1;font-family:-apple-system,sans-serif;padding:2rem 1.5rem;max-width:480px;margin:0 auto}h3{color:#f1f5f9;margin-bottom:1rem}p{margin-bottom:.75rem;line-height:1.6;color:#94a3b8}a{color:#3b82f6}</style>
</head>
<body>
<h3>📋 Portal Information</h3>
<p>This portal is an educational access control system for IoT networks based on the ESP32.</p>
<p>Upon connecting, your name, local IP address, and device type are logged for demonstration purposes.</p>
<p>Data is strictly stored on the device's local flash memory and is not transmitted to the internet.</p>
<p><a href="/">← Go back</a></p>
</body>
</html>
)rawliteral";

const char DEFAULT_TERMS[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Terms</title>
<style>*{box-sizing:border-box}body{background:#0a0f1e;color:#cbd5e1;font-family:-apple-system,sans-serif;padding:2rem 1.5rem;max-width:480px;margin:0 auto}h3{color:#f1f5f9;margin-bottom:1rem}p{margin-bottom:.75rem;line-height:1.6;color:#94a3b8}a{color:#3b82f6}</style>
</head>
<body>
<h3>📄 Terms and Conditions (PoC)</h3>
<p>By using this test network, you agree that your name, local IP, and device type will be logged for technical demonstration purposes.</p>
<p>This is an isolated network with no internet breakout. The administrator may revoke access and clear logs at any time.</p>
<p><a href="/">← Go back</a></p>
</body>
</html>
)rawliteral";

// ─── Helpers ──────────────────────────────────────────────────────────────────

void writeFile(const char* path, const char* content) {
  File f = LittleFS.open(path, "w");
  if (f) { f.print(content); f.close(); Serial.printf("[FS] Written %s\n", path); }
  else    { Serial.printf("[FS] ERROR writing %s\n", path); }
}

void migrateLogsCSV() {
  if (!LittleFS.exists("/logs.csv")) return;
  File f = LittleFS.open("/logs.csv", "r");
  if (!f) return;
  String hdr = f.readStringUntil('\n'); f.close();
  hdr.trim();
  if (hdr == "Time(s),Name,IP,Device,Event") { Serial.println("[LOG] CSV format OK"); return; }
  Serial.println("[LOG] Old CSV format → migrating…");
  
  File fr = LittleFS.open("/logs.csv", "r");
  String old = ""; bool first = true;
  while (fr.available()) {
    String l = fr.readStringUntil('\n'); l.trim();
    if (l.length()==0) continue;
    if (first) { first=false; continue; }
    old += l + "\n";
  }
  fr.close();
  
  File fw = LittleFS.open("/logs.csv","w");
  if (!fw) return;
  fw.println("Time(s),Name,IP,Device,Event");
  int pos=0;
  while (pos<(int)old.length()) {
    int end=old.indexOf('\n',pos); if(end<0)end=old.length();
    String line=old.substring(pos,end); line.trim(); pos=end+1;
    if(line.length()) fw.printf("migrated,\"(history)\",\"-\",\"-\",\"%s\"\n",line.c_str());
  }
  fw.close();
  Serial.println("[LOG] Migration completed");
}

void appendLog(const String &name, const String &ip,
               const String &device, const String &event) {
  unsigned long t = millis() / 1000;
  Serial.println();
  Serial.println("┌────────────────────────────────────────────────────┐");
  Serial.printf ("│ [LOG] t=%lus\n", t);
  Serial.printf ("│  Name       : %s\n", name.c_str());
  Serial.printf ("│  IP         : %s\n", ip.c_str());
  Serial.printf ("│  Device     : %s\n", device.c_str());
  Serial.printf ("│  Event      : %s\n", event.c_str());
  Serial.println("└────────────────────────────────────────────────────┘");
  File f = LittleFS.open("/logs.csv", FILE_APPEND);
  if (f) {
    f.printf("%lu,\"%s\",\"%s\",\"%s\",\"%s\"\n",
             t, name.c_str(), ip.c_str(), device.c_str(), event.c_str());
    f.close();
  }
}

bool serveFile(const char* path, const char* ct) {
  if (!LittleFS.exists(path)) return false;
  File f = LittleFS.open(path,"r");
  if (!f) return false;
  server.streamFile(f, ct); f.close(); return true;
}

String parseDevice(const String &ua) {
  if (ua.indexOf("iPhone")>=0)    return "iPhone";
  if (ua.indexOf("iPad")>=0)      return "iPad";
  if (ua.indexOf("Android")>=0)   return "Android";
  if (ua.indexOf("Windows")>=0)   return "Windows PC";
  if (ua.indexOf("Macintosh")>=0) return "Mac";
  if (ua.indexOf("Linux")>=0)     return "Linux";
  if (ua.length()==0)             return "Unknown";
  return ua.substring(0, min((int)ua.length(), 48));
}

int countLogs() {
  if (!LittleFS.exists("/logs.csv")) return 0;
  File f = LittleFS.open("/logs.csv","r"); if (!f) return 0;
  int c=-1;
  while (f.available()) { String l=f.readStringUntil('\n'); l.trim(); if(l.length()) c++; }
  f.close(); return max(0,c);
}

// ─── Captive portal check ─────────────────────────────────────────────────────
void redirectHome() {
  server.sendHeader("Location","http://192.168.4.1/",true);
  server.send(302,"text/plain","Redirecting…");
}

void captiveCheck() {
  String clientIP = server.client().remoteIP().toString();
  String uri = server.uri();
  
  if (isIPAuthed(clientIP)) {
    if (uri.indexOf("generate_204") >= 0 || uri.indexOf("gen_204") >= 0) {
      server.send(204, "text/plain", "");
    }
    else if (uri == "/hotspot-detect.html") {
      server.send(200, "text/html",
        "<!DOCTYPE html><html><head>"
        "<meta charset='UTF-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Success</title>"
        "<style>"
        "*{box-sizing:border-box;margin:0;padding:0}"
        "body{background:#0a0f1e;display:flex;align-items:center;justify-content:center;"
        "min-height:100vh;font-family:-apple-system,sans-serif}"
        ".card{background:#1e293b;border-radius:1.5rem;padding:2.5rem 1.5rem;"
        "text-align:center;max-width:340px;width:95%}"
        "h2{color:#f1f5f9;margin:.75rem 0 .5rem;font-size:1.4rem}"
        "p{color:#64748b;font-size:.9rem;margin-top:.4rem}"
        ".ico{font-size:3.5rem}"
        ".pill{display:inline-block;margin-top:1.5rem;background:rgba(16,185,129,.15);"
        "border:1px solid rgba(16,185,129,.3);color:#34d399;border-radius:2rem;"
        "padding:.4rem 1.2rem;font-size:.85rem;font-weight:600}"
        ".alert{margin-top:1.5rem;background:rgba(239,68,68,.1);border:1px solid rgba(239,68,68,.25);"
        "border-radius:1rem;padding:1rem;text-align:left}"
        ".alert-tit{color:#f87171;font-size:.85rem;font-weight:700;margin-bottom:.3rem;display:flex;align-items:center;gap:.4rem}"
        ".alert-txt{color:#cbd5e1;font-size:.8rem;line-height:1.45}"
        "</style>"
        "</head>"
        "<body><div style='display:none;'>Success</div>" 
        "<div class='card'>"
        "<div class='ico'>✅</div>"
        "<h2>Connected!</h2>"
        "<p>You have been validated on the network.</p>"
        "<div class='alert'>"
        "<div class='alert-tit'>⚠️ Important step</div>"
        "<div class='alert-txt'>Your device may warn you that the network has no internet. Select <b>\"Use without internet\"</b> or <b>\"Keep connection\"</b> in the prompt to stabilize the WiFi network.</div>"
        "</div>"
        "<div class='pill'>You can close this window</div>"
        "</div>"
        "</body></html>");
    }
    else if (uri == "/library/test/success.html" || uri == "/success.txt") {
      server.send(200, "text/html", "<HTML><HEAD><TITLE>Success</TITLE></HEAD><BODY>Success</BODY></HTML>");
    }
    else {
      server.send(204, "text/plain", "");
    }
  } else {
    redirectHome();
  }
}

// ─── Handler: root ────────────────────────────────────────────────────────────
void handleRoot() {
  String clientIP = server.client().remoteIP().toString();
  if (isIPAuthed(clientIP)) {
    server.send(200,"text/html",
      "<html><head><meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
      "<style>body{background:#0a0f1e;color:#f1f5f9;font-family:-apple-system,sans-serif;display:flex;align-items:center;justify-content:center;min-height:100vh;margin:0}"
      ".card{background:#1e293b;border-radius:1.5rem;padding:2rem;text-align:center;max-width:340px;width:90%}"
      "h2{margin-bottom:.5rem}p{color:#64748b;font-size:.9rem}</style></head>"
      "<body><div class='card'><div style='font-size:3rem'>✅</div><h2>You are connected</h2>"
      "<p>Your device now has access to the local network.</p></div></body></html>");
    return;
  }
  if (!serveFile("/index.html","text/html"))
    server.send(500,"text/plain","index.html not found");
}

// ─── Handler: login ───────────────────────────────────────────────────────────
void handleLogin() {
  String clientIP = server.client().remoteIP().toString();
  String ua       = server.hasHeader("User-Agent") ? server.header("User-Agent") : "";
  String device   = parseDevice(ua);

  if (!server.hasArg("name")) { redirectHome(); return; }

  String userName = server.arg("name");
  userName.trim();
  if (userName.length() == 0) {
    appendLog("(empty)", clientIP, device, "LOGIN_FAIL: empty name");
    server.sendHeader("Location","/"); server.send(302,"text/plain","Empty name"); return;
  }

  addAuthedIP(clientIP, userName);
  appendLog(userName, clientIP, device, "LOGIN_SUCCESS");
  
  server.send(200, "text/html",
    "<html><head>"
    "<meta charset='UTF-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<style>"
    "*{box-sizing:border-box}"
    "body{background:#0a0f1e;display:flex;align-items:center;"
    "justify-content:center;min-height:100vh;margin:0;font-family:-apple-system,sans-serif}"
    ".card{background:#1e293b;border-radius:1.5rem;padding:2rem;text-align:center;max-width:340px;width:90%}"
    "h2{color:#f1f5f9;margin:.75rem 0 .5rem}p{color:#64748b;font-size:.9rem}"
    ".dot{display:inline-block;width:8px;height:8px;background:#34d399;border-radius:50%;margin:0 3px;"
    "animation:blink 1s infinite alternate}@keyframes blink{to{opacity:.2}}"
    "</style>"
    "<script>setTimeout(function(){"
    "window.location.replace('http://captive.apple.com/hotspot-detect.html');"
    "},1500);</script>"
    "</head>"
    "<body><div class='card'>"
    "<div style='font-size:3rem'>🔓</div>"
    "<h2>Welcome, " + userName + "!</h2>"
    "<p><span class='dot'></span><span class='dot' style='animation-delay:.2s'></span>"
    "<span class='dot' style='animation-delay:.4s'></span> Connecting…</p>"
    "</div></body></html>");
}

// ─── Handler: admin panel ─────────────────────────────────────────────────────
void handleAdminPanel() {
  bool isPost = (server.method() == HTTP_POST);
  if (isPost) {
    String pass = server.hasArg("pass") ? server.arg("pass") : "";
    if (pass == ADMIN_PASS) {
      adminToken = genToken();
      adminExpiry = millis() + ADMIN_SESSION_MS;
      server.sendHeader("Set-Cookie","adm="+adminToken+"; Path=/; Max-Age=900");
      server.sendHeader("Location", String(ADMIN_URL));
      server.send(302,"text/plain","OK"); return;
    }
    appendLog("ADMIN", server.client().remoteIP().toString(), "-", "ADMIN_LOGIN_FAIL");
  }

  const char* ADMIN_CSS =
    "*{box-sizing:border-box;margin:0;padding:0}"
    "body{background:#0a0f1e;color:#cbd5e1;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',sans-serif;padding:0}"
    ".topbar{background:#1e293b;border-bottom:1px solid #334155;padding:.75rem 1.5rem;display:flex;align-items:center;justify-content:space-between}"
    ".topbar h1{font-size:1rem;font-weight:700;color:#f1f5f9}"
    ".topbar .actions a{font-size:.8rem;color:#3b82f6;text-decoration:none;margin-left:1rem}"
    ".topbar .actions a.danger{color:#f87171}"
    ".container{padding:1.5rem;max-width:1100px;margin:0 auto}"
    ".stats{display:flex;gap:1rem;margin-bottom:1.5rem;flex-wrap:wrap}"
    ".stat{background:#1e293b;border:1px solid #334155;border-radius:.75rem;padding:1rem 1.25rem;flex:1;min-width:140px}"
    ".stat .val{font-size:1.6rem;font-weight:700;color:#f1f5f9}"
    ".stat .lbl{font-size:.75rem;color:#64748b;margin-top:.2rem}"
    "table{width:100%;border-collapse:collapse;font-size:.82rem;background:#1e293b;border-radius:.75rem;overflow:hidden;border:1px solid #334155}"
    "th{background:#0f172a;color:#94a3b8;padding:.65rem .9rem;text-align:left;font-weight:600;font-size:.75rem;text-transform:uppercase;letter-spacing:.05em}"
    "td{padding:.6rem .9rem;border-top:1px solid #1e293b;color:#cbd5e1;vertical-align:top;word-break:break-all}"
    "tr:hover td{background:rgba(255,255,255,.02)}"
    ".badge{display:inline-block;padding:.15em .55em;border-radius:.35rem;font-size:.7rem;font-weight:700}"
    ".ok{background:rgba(16,185,129,.15);color:#34d399;border:1px solid rgba(16,185,129,.3)}"
    ".fail{background:rgba(239,68,68,.15);color:#f87171;border:1px solid rgba(239,68,68,.3)}"
    ".sys{background:rgba(59,130,246,.15);color:#60a5fa;border:1px solid rgba(59,130,246,.3)}"
    ".out{background:rgba(100,116,139,.15);color:#94a3b8;border:1px solid rgba(100,116,139,.3)}"
    ".empty{text-align:center;padding:3rem;color:#475569}";
    
  if (checkAdminSession()) {
    int totalLogs = countLogs();
    int connectedNow = 0;
    for (int i=0;i<MAX_AUTHED;i++)
      if (authedIPs[i].expiryMs>0 && millis()<authedIPs[i].expiryMs) connectedNow++;

    String html;
    html.reserve(8192);
    html  = "<!DOCTYPE html><html lang='en'><head>";
    html += "<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>";
    html += "<title>Admin · Captive Portal</title>";
    html += "<style>";
    html += ADMIN_CSS;
    html += "</style>";
    html += "</head><body>";
    html += "<div class='topbar'><h1>🛡️ Admin Panel · Captive Portal v" + String(FW_VERSION) + "</h1>";
    html += "<div class='actions'>";
    html += "<a href='/logs.csv'>⬇ CSV</a>";
    html += "<a href='" + String(ADMIN_URL) + "'>↺ Refresh</a>";
    html += "<a href='" + String(ADMIN_URL) + "/reset' class='danger' onclick=\"return confirm('Clear all logs?')\">🗑 Clear</a>";
    html += "<a href='" + String(ADMIN_URL) + "/logout' class='danger'>Logout</a>";
    html += "</div></div>";
    html += "<div class='container'>";
    html += "<div class='stats'>";
    html += "<div class='stat'><div class='val'>" + String(totalLogs) + "</div><div class='lbl'>Total records</div></div>";
    html += "<div class='stat'><div class='val'>" + String(connectedNow) + "</div><div class='lbl'>Active devices</div></div>";
    html += "<div class='stat'><div class='val'>" + String(millis()/60000) + " min</div><div class='lbl'>Uptime</div></div>";
    html += "</div>";
    
    if (LittleFS.exists("/logs.csv")) {
      File f = LittleFS.open("/logs.csv","r");
      if (f) {
        html += "<table><thead><tr><th>Time(s)</th><th>Name</th><th>IP</th><th>Device</th><th>Event</th></tr></thead><tbody>";
        bool isHeader=true;
        while (f.available()) {
          String line=f.readStringUntil('\n'); line.trim();
          if (line.length()==0) continue;
          if (isHeader) { isHeader=false; continue; }
          String cells[5];
          int pos=0;
          for (int fi=0;fi<5;fi++) {
            if (pos>=(int)line.length()) { cells[fi]=""; continue; }
            if (line[pos]=='"') {
              int end=line.indexOf('"',pos+1);
              if(end<0)end=line.length();
              cells[fi]=line.substring(pos+1,end); pos=end+2;
            } else {
              int end=line.indexOf(',',pos);
              if(end<0)end=line.length();
              cells[fi]=line.substring(pos,end); pos=end+1;
            }
          }
          String ev=cells[4];
          String badge;
          if (ev.startsWith("LOGIN_SUCCESS")) badge="<span class='badge ok'>ACCESS</span> ";
          else if (ev.startsWith("LOGIN_FAIL")) badge="<span class='badge fail'>FAIL</span> ";
          else if (ev.startsWith("LOGOUT"))     badge="<span class='badge out'>LOGOUT</span> ";
          else if (ev.startsWith("ADMIN"))      badge="<span class='badge fail'>ADMIN</span> ";
          else                                  badge="<span class='badge sys'>SYS</span> ";
          html += "<tr><td>"+cells[0]+"</td><td>"+cells[1]+"</td><td>"+cells[2]+"</td><td>"+cells[3]+"</td><td>"+badge+ev+"</td></tr>";
        }
        html += "</tbody></table>";
        f.close();
      }
    } else {
      html += "<div class='empty'>📭 No records yet</div>";
    }
    html += "</div></body></html>";
    server.send(200,"text/html",html);
    return;
  }

  String error = (isPost) ? "Incorrect password" : "";
  String html;
  html  = "<!DOCTYPE html><html lang='en'><head>";
  html += "<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1,maximum-scale=1'>";
  html += "<title>Admin · Login</title><style>";
  html += "*{box-sizing:border-box;margin:0;padding:0}";
  html += "body{min-height:100vh;background:#0a0f1e;display:flex;align-items:center;justify-content:center;font-family:-apple-system,sans-serif;padding:1.5rem}";
  html += ".card{background:#1e293b;border:1px solid rgba(255,255,255,.08);border-radius:1.5rem;padding:2rem 1.75rem;width:100%;max-width:340px}";
  html += "h1{color:#f1f5f9;font-size:1.2rem;font-weight:700;text-align:center;margin-bottom:1.75rem}";
  html += "label{display:block;color:#94a3b8;font-size:.8rem;font-weight:600;letter-spacing:.05em;text-transform:uppercase;margin-bottom:.6rem}";
  html += "input[type=password]{width:100%;background:#0f172a;border:1.5px solid #1e293b;color:#f1f5f9;font-size:1rem;padding:.85rem 1rem;border-radius:.75rem;outline:none;-webkit-appearance:none}";
  html += "input[type=password]:focus{border-color:#3b82f6}";
  html += "button{margin-top:1rem;width:100%;background:#3b82f6;color:#fff;border:none;padding:.9rem;font-size:.95rem;font-weight:700;border-radius:.75rem;cursor:pointer;-webkit-appearance:none}";
  html += ".err{color:#f87171;text-align:center;font-size:.82rem;margin-top:.75rem}";
  html += "</style></head><body><div class='card'>";
  html += "<h1>🔐 Admin Access</h1>";
  html += "<form action='" + String(ADMIN_URL) + "' method='POST'>";
  html += "<label>Password</label>";
  html += "<input type='password' name='pass' placeholder='••••••••' required autofocus>";
  html += "<button type='submit'>Login →</button>";
  html += "</form>";
  if (error.length()) html += "<p class='err'>⚠ " + error + "</p>";
  html += "</div></body></html>";
  server.send(200,"text/html",html);
}

void handleAdminLogout() {
  adminToken="";
  adminExpiry=0;
  server.sendHeader("Set-Cookie","adm=; Path=/; Max-Age=0");
  server.sendHeader("Location", String(ADMIN_URL));
  server.send(302,"text/plain","Admin session closed");
}

void handleAdminReset() {
  if (!checkAdminSession()) { server.sendHeader("Location",String(ADMIN_URL)); server.send(302,"text/plain","No auth"); return; }
  LittleFS.remove("/logs.csv");
  File f=LittleFS.open("/logs.csv","w");
  if (f) { f.println("Time(s),Name,IP,Device,Event"); f.close(); }
  appendLog("ADMIN", server.client().remoteIP().toString(), "-", "ADMIN_RESET: logs cleared");
  server.sendHeader("Location", String(ADMIN_URL));
  server.send(302,"text/plain","Logs cleared");
}

void handleInfo()  { if (!serveFile("/info.html","text/html")) server.send(500,"text/plain","not found"); }
void handleTerms() { if (!serveFile("/terms.html","text/html")) server.send(500,"text/plain","not found"); }

void handleLogsCSV() {
  if (!checkAdminSession()) { server.sendHeader("Location",String(ADMIN_URL)); server.send(302,"text/plain","No auth"); return; }
  if (!LittleFS.exists("/logs.csv")) { server.send(200,"text/plain","No logs"); return; }
  File f=LittleFS.open("/logs.csv","r"); if (!f) { server.send(500,"text/plain","Error"); return; }
  server.sendHeader("Content-Disposition","attachment; filename=\"logs_portal.csv\"");
  server.streamFile(f,"text/csv"); f.close();
}

// ─── Setup / Loop ─────────────────────────────────────────────────────────────

void setup() {
  Serial.begin(115200);
  delay(500);
  randomSeed(analogRead(0));
  memset(authedIPs, 0, sizeof(authedIPs));

  Serial.println("\n╔══════════════════════════════════════╗");
  Serial.printf ("║  Captive Portal v%s - ESP32-S3       ║\n", FW_VERSION);
  Serial.printf ("║  Admin URL : 192.168.4.1%s\n║\n", ADMIN_URL);
  Serial.println("╚══════════════════════════════════════╝");

  if (!LittleFS.begin(true)) Serial.println("[FS] ERROR");
  else Serial.println("[FS] OK");

  writeFile("/index.html",  DEFAULT_INDEX);
  writeFile("/info.html",   DEFAULT_INFO);
  writeFile("/terms.html",  DEFAULT_TERMS);

  if (!LittleFS.exists("/logs.csv")) {
    File f=LittleFS.open("/logs.csv","w");
    if (f) { f.println("Time(s),Name,IP,Device,Event"); f.close(); }
    Serial.println("[LOG] logs.csv created");
  } else {
    migrateLogsCSV();
  }

  WiFi.setSleep(false);
  IPAddress apIP(192,168,4,1);
  WiFi.softAPConfig(apIP,apIP,IPAddress(255,255,255,0));
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID);
  Serial.println("[WiFi] AP: " + String(AP_SSID) + " · IP: " + WiFi.softAPIP().toString());

  dnsServer.start(DNS_PORT,"*",apIP);
  Serial.println("[DNS] Wildcard active");
  
  const char* hdrs[] = {"User-Agent","Cookie"};
  server.collectHeaders(hdrs, 2);

  // Routes
  server.on("/",         HTTP_GET,  handleRoot);
  server.on("/login",    HTTP_POST, handleLogin);
  server.on("/login",    HTTP_GET,  [](){
    if (server.hasArg("name")) handleLogin(); else handleRoot();
  });
  server.on("/info",     HTTP_GET,  handleInfo);
  server.on("/terms",    HTTP_GET,  handleTerms);
  server.on("/logs.csv", HTTP_GET,  handleLogsCSV);
  
  // Admin panel
  server.on(ADMIN_URL,                         HTTP_GET,  handleAdminPanel);
  server.on(ADMIN_URL,                         HTTP_POST, handleAdminPanel);
  server.on((String(ADMIN_URL)+"/logout").c_str(), HTTP_GET, handleAdminLogout);
  server.on((String(ADMIN_URL)+"/reset").c_str(),  HTTP_GET, handleAdminReset);

  // Captive portal detection (all OS)
  server.on("/generate_204",              HTTP_GET, captiveCheck);
  server.on("/gen_204",                   HTTP_GET, captiveCheck);
  server.on("/hotspot-detect.html",       HTTP_GET, captiveCheck);
  server.on("/library/test/success.html", HTTP_GET, captiveCheck);
  server.on("/success.txt",               HTTP_GET, captiveCheck);
  server.on("/ncsi.txt",                  HTTP_GET, captiveCheck);
  server.on("/connecttest.txt",           HTTP_GET, captiveCheck);
  server.on("/fwlink",                    HTTP_GET, captiveCheck);
  server.onNotFound(captiveCheck);

  server.begin();
  Serial.println("[HTTP] Server started on port 80\n");
  appendLog("SYSTEM","-","-","Boot v"+String(FW_VERSION)+" SSID="+String(AP_SSID));
}

void loop() {
  dnsServer.processNextRequest();
  server.handleClient();
  
  for (int i=0; i<MAX_AUTHED; i++) {
    if (authedIPs[i].expiryMs>0 && millis()>=authedIPs[i].expiryMs) {
      if (authedIPs[i].ip.length()) {
        appendLog(authedIPs[i].name, authedIPs[i].ip, "-", "SESSION_EXPIRED");
        authedIPs[i].expiryMs=0; authedIPs[i].ip=""; authedIPs[i].name="";
      }
    }
  }
}