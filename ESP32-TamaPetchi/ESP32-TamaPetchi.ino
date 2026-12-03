#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <SPIFFS.h>
#include <WiFiManager.h>

// WiFi is set up on the device: on first start it opens the "TamaPetchi-Setup" network (see setup()).

// Web server
WebServer server(80);

// Pet variables
unsigned long lastUpdateTime = 0;
const unsigned long updateInterval = 60000;  // Update pet stats every minute

// Add this global variable to track wake-up message display
bool showWakeMessage = false;
unsigned long wakeMessageStartTime = 0;
String previousState = "";

// Pet stats (0-100)
struct {
  int hunger = 50;
  int happiness = 50;
  int health = 80;
  int energy = 100;
  int cleanliness = 80;
  int age = 0;  // Age in minutes
  bool isAlive = true;
  String state = "normal";  // normal, eating, playing, sleeping, sick, dead
  unsigned long stateChangeTime = 0;
  unsigned long lastInteractionTime = 0;
} pet;

// Forward declarations for functions
void loadPetData();
void savePetData();
void handleRoot();
void handleGetPet();
void handleFeed();
void handlePlay();
void handleClean();
void handleSleep();
void handleHeal();
void handleReset();
void handleUpdate();
void feedPet();
void sendJsonResponse(bool success, String message);
void displaySetup();
void displayLoop();
void displayWifiSetup(const char* ap);

void setup() {
  Serial.begin(115200);
  displaySetup();

  // Initialize SPIFFS (for storing pet data)
  if (!SPIFFS.begin(true)) {
    Serial.println("SPIFFS initialization failed!");
    return;
  }

  // Connect to saved WiFi, or open a setup network to choose one (saved for next boot).
  WiFiManager wm;
  wm.setAPCallback([](WiFiManager*) { displayWifiSetup("TamaPetchi-Setup"); });
  while (!wm.autoConnect("TamaPetchi-Setup")) delay(1000);

  Serial.println("");
  Serial.print("Connected to WiFi. IP address: ");
  Serial.println(WiFi.localIP());

  // Try to load pet data from SPIFFS
  loadPetData();
  
  // Store initial state
  previousState = pet.state;

  // Define web server routes
  server.on("/", handleRoot);
  server.on("/pet", HTTP_GET, handleGetPet);
  server.on("/feed", HTTP_POST, handleFeed);
  server.on("/play", HTTP_POST, handlePlay);
  server.on("/clean", HTTP_POST, handleClean);
  server.on("/sleep", HTTP_POST, handleSleep);
  server.on("/heal", HTTP_POST, handleHeal);
  server.on("/reset", HTTP_POST, handleReset);
  server.on("/update", HTTP_GET, handleUpdate);  // For AJAX updates

  // Start server
  server.begin();
}

void loop() {
  server.handleClient();
  displayLoop();

  // Update pet stats every minute
  unsigned long currentMillis = millis();
  if (currentMillis - lastUpdateTime >= updateInterval) {
    lastUpdateTime = currentMillis;
    updatePet();
    savePetData();
  }
}

void updatePet() {
  // Store previous state before any updates
  previousState = pet.state;
  
  if (!pet.isAlive) return;

  // Handle different stat decreases based on sleep state
  if (pet.state == "sleeping") {
    // When sleeping:
    // - Hunger decreases at half rate
    // - Happiness decreases at half rate
    // - Energy increases
    pet.hunger = max(0, pet.hunger - 2);      // Reduced from 5 to 2
    pet.happiness = max(0, pet.happiness - 1); // Reduced from 3 to 1
    pet.energy = min(100, pet.energy + 10);    // Increase energy when sleeping
    pet.cleanliness = max(0, pet.cleanliness - 2); // Reduced from 4 to 2
    
    // Auto wake-up condition: when energy is full
    if (pet.energy >= 100) {
      pet.state = "normal";
      pet.stateChangeTime = millis();
      // Set flag to show wake message
      showWakeMessage = true;
      wakeMessageStartTime = millis();
      Serial.println("Pet woke up automatically after full rest");
    }
  } else {
    // When not sleeping, normal stat decreases
    pet.hunger = max(0, pet.hunger - 5);
    pet.happiness = max(0, pet.happiness - 3);
    pet.energy = max(0, pet.energy - 2);
    pet.cleanliness = max(0, pet.cleanliness - 4);
  }

  // Health decreases if other stats are too low
  if (pet.hunger < 20 || pet.cleanliness < 20) {
    pet.health = max(0, pet.health - 5);
  }

  // Check if pet is sick
  if (pet.health < 30 && pet.state != "sick" && pet.state != "dead" && pet.state != "sleeping") {
    pet.state = "sick";
    pet.stateChangeTime = millis();
  }

  // Check if pet is hungry
  else if (pet.hunger < 20 && pet.state != "sick" && pet.state != "dead" && pet.state != "sleeping") {
    pet.state = "hungry";
    pet.stateChangeTime = millis();
  }

  // Return to normal state after some time
  else if ((pet.state == "eating" || pet.state == "playing") && millis() - pet.stateChangeTime > 5000) {
    pet.state = "normal";
  }

  // Check if pet died
  if (pet.health <= 0) {
    pet.isAlive = false;
    pet.state = "dead";
  }

  // Increase age
  pet.age++;
}

void handleRoot() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>TamaPetchi</title>
<style>
  :root { --bg:#111214; --card:#1a1b1f; --line:#2a2c31; --text:#ececee; --dim:#8b8d94; --berry:#ff1a4d; }
  * { box-sizing:border-box; margin:0; }
  body { background:var(--bg); color:var(--text); font:15px/1.4 -apple-system, system-ui, "Segoe UI", Roboto, sans-serif;
         min-height:100vh; display:flex; justify-content:center; padding:24px 16px; }
  main { width:100%; max-width:380px; }
  header { display:flex; justify-content:space-between; align-items:baseline; margin-bottom:16px; }
  h1 { font-size:17px; font-weight:600; letter-spacing:.2px; }
  #state { color:var(--dim); font-size:13px; }
  #state b { color:var(--text); font-weight:500; }
  .stage { position:relative; background:var(--card); border:1px solid var(--line); border-radius:16px;
           height:260px; overflow:hidden; }
  #pet { position:absolute; left:50%; top:50%; width:190px; height:190px; margin:-100px 0 0 -95px; }
  #pet svg { width:100%; height:100%; overflow:visible; }
  #fx { position:absolute; inset:0; pointer-events:none; }
  #say { position:absolute; top:14px; width:100%; text-align:center; font-weight:600; font-size:18px; opacity:0; transition:opacity .3s; }
  .stats { margin:18px 2px; display:grid; gap:10px; }
  .stat { display:grid; grid-template-columns:78px 1fr 32px; align-items:center; gap:10px; font-size:13px; }
  .stat span:first-child { color:var(--dim); }
  .stat span:last-child { text-align:right; font-variant-numeric:tabular-nums; }
  .bar { height:6px; background:var(--line); border-radius:3px; overflow:hidden; }
  .bar i { display:block; height:100%; width:0; border-radius:3px; transition:width .6s, background .3s; }
  .actions { display:grid; grid-template-columns:repeat(5,1fr); gap:8px; }
  button { font:inherit; font-size:13px; color:var(--text); background:var(--card); border:1px solid var(--line);
           border-radius:10px; padding:12px 0; cursor:pointer; transition:background .15s, transform .1s; }
  button:hover:not(:disabled) { background:#24262b; }
  button:active:not(:disabled) { transform:scale(.96); }
  button:disabled { opacity:.35; cursor:default; }
  footer { display:flex; justify-content:space-between; margin-top:14px; color:var(--dim); font-size:12px; }
  #reset { background:none; border:0; padding:0; color:var(--dim); font-size:12px; text-decoration:underline; }
  #msg { min-height:18px; margin-top:10px; text-align:center; color:#ffb347; font-size:13px; }
  .blink { animation:blink 4s infinite; transform-box:fill-box; transform-origin:center; }
  @keyframes blink { 0%,94%,100% { transform:scaleY(1) } 97% { transform:scaleY(.1) } }
  .p { position:absolute; will-change:transform, opacity; }
  @keyframes rise { from { transform:translateY(0); opacity:1 } to { transform:translateY(-200px); opacity:0 } }
  @keyframes fly  { 0% { transform:translate(140px,-120px) } 100% { transform:translate(0,0) } }
  @keyframes bite { 0% { transform:scale(1) } 100% { transform:scale(0) } }
  @keyframes hop  { 0%,100% { transform:translateY(0) } 50% { transform:translateY(-110px) } }
  @keyframes ring { from { transform:scale(.4); opacity:.9 } to { transform:scale(1.6); opacity:0 } }
  @media (prefers-reduced-motion: reduce) { .p, .blink { animation:none !important } }
</style>
</head>
<body>
<main>
  <header><h1>TamaPetchi</h1><div id="state">— · age —</div></header>
  <div class="stage"><div id="say"></div><div id="pet"></div><div id="fx"></div></div>
  <div class="stats" id="stats"></div>
  <div class="actions">
    <button data-a="feed">Feed</button><button data-a="play">Play</button><button data-a="clean">Clean</button>
    <button data-a="sleep">Sleep</button><button data-a="heal">Heal</button>
  </div>
  <div id="msg"></div>
  <footer><span id="ip"></span><button id="reset">Reset pet</button></footer>
</main>
<script>
// Berry avatar: same shape and eye styles as github.com/CyberXcyborg/berry-bot-avatars (fruit-avatar.js).
const PATH = "M50 88 C30 80 14 62 16 42 C18 30 30 24 40 26 L36 14 L46 22 L50 10 L54 22 L64 14 L60 26 C70 24 82 30 84 42 C86 62 70 80 50 88 Z";
const EYE = {
  oval: s => `<ellipse rx="${2.2*s}" ry="${5*s}" fill="currentColor"/>`,
  dot: s => `<circle r="${2.8*s}" fill="currentColor"/>`,
  happy: s => `<path d="M${-4*s} ${2*s} Q0 ${-5*s} ${4*s} ${2*s}" fill="none" stroke="currentColor" stroke-width="${2.2*s}" stroke-linecap="round"/>`,
  sleepy: s => `<path d="M${-4*s} 0 Q0 ${4*s} ${4*s} 0" fill="none" stroke="currentColor" stroke-width="${2.2*s}" stroke-linecap="round"/>`,
  sparkle: s => `<ellipse rx="${3*s}" ry="${4.4*s}" fill="currentColor"/><circle cx="${-s}" cy="${-1.8*s}" r="${1.1*s}" fill="#fff"/>`,
  wide: s => `<circle r="${4.4*s}" fill="#fff"/><circle r="${2.2*s}" fill="currentColor"/>`,
  x: s => `<path d="M${-3*s} ${-3*s}L${3*s} ${3*s}M${-3*s} ${3*s}L${3*s} ${-3*s}" stroke="currentColor" stroke-width="${2.2*s}" stroke-linecap="round"/>`,
};
const STATS = [["hunger","Hunger","#ff9f43"],["happiness","Happy","#e056fd"],["health","Health","#2ecc71"],["energy","Energy","#22d3ee"],["cleanliness","Clean","#4f8cff"]];
let pet = null, prev = null, shownEyes = "", anim = null;

document.getElementById("stats").innerHTML = STATS.map(([k, l]) =>
  `<div class="stat"><span>${l}</span><div class="bar"><i id="b-${k}"></i></div><span id="v-${k}">–</span></div>`).join("");
document.getElementById("ip").textContent = location.host;

function eyesFor(p) {  // same mood -> eyes mapping as the CYD screen
  const s = p.state;
  if (!p.isAlive) return "x";
  if (anim === "feed" || anim === "play" || anim === "clean") return "happy";
  if (anim === "heal") return "sparkle";
  return s == "sleeping" ? "sleepy" : (s == "eating" || s == "playing") ? "happy" : s == "sick" ? "wide" :
    (s == "hungry" || p.happiness < 30) ? "dot" : p.happiness > 70 ? "sparkle" : "oval";
}

function drawBerry() {
  const style = eyesFor(pet), key = style + pet.isAlive;
  if (key === shownEyes) return;
  shownEyes = key;
  const c = pet.isAlive ? "#ff1a4d" : "#7a7a7a";
  const blink = ["oval","dot","sparkle","wide"].includes(style) ? "blink" : "";
  const eye = dx => `<g transform="translate(${50+dx} 48)"><g class="${blink}">${EYE[style](0.9)}</g></g>`;
  document.getElementById("pet").innerHTML = `<svg viewBox="0 0 100 100">
<defs><clipPath id="c"><path d="${PATH}"/></clipPath>
<linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset=".55" stop-opacity="0"/><stop offset="1" stop-opacity=".25"/></linearGradient>
<radialGradient id="r" cx=".35" cy=".3" r=".85"><stop offset="0" stop-color="#fff" stop-opacity=".35"/><stop offset=".45" stop-color="#fff" stop-opacity="0"/><stop offset=".75" stop-opacity=".12"/><stop offset="1" stop-opacity=".4"/></radialGradient>
<filter id="s" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="1.6"/></filter>
<filter id="b" x="-10%" y="-10%" width="120%" height="120%"><feGaussianBlur stdDeviation="1.2"/></filter></defs>
<ellipse id="shadow" cx="50" cy="94" rx="26" ry="3.5" opacity=".5" filter="url(#s)"/>
<g id="body"><path d="${PATH}" fill="${c}"/>
<g clip-path="url(#c)"><g filter="url(#b)"><path d="${PATH}" fill="#fff" opacity=".6"/><path d="${PATH}" fill="${c}" transform="translate(3.5 3.5)"/></g>
<rect width="100" height="100" fill="url(#r)"/><rect width="100" height="100" fill="url(#g)"/></g>
<g style="color:#151515">${eye(-7)}${eye(7)}</g></g></svg>`;
}

// Idle motion like mountFruit(): bob, sway and squash; speed depends on mood.
function tick(t) {
  requestAnimationFrame(tick);
  const body = document.getElementById("body"), sh = document.getElementById("shadow");
  if (!body || !pet) return;
  const s = pet.state, dead = !pet.isAlive;
  const speed = dead ? 0 : anim === "play" ? 2.6 : s == "playing" ? 2 : s == "sleeping" ? .4 : .9;
  const a = t / 650 * speed;
  let bob = Math.sin(a) * 3, tilt = Math.sin(a * .5) * 4, x = 0;
  if (anim === "play") bob = -Math.abs(Math.sin(a * 1.2)) * 16;
  if (anim === "clean") tilt = Math.sin(t / 60) * 7;
  if (s == "sick" && !anim) x = Math.sin(t / 45) * .8;
  const sq = 1 + Math.min(0, Math.sin(a)) * -.04;
  body.setAttribute("transform", `translate(${x} ${bob}) rotate(${tilt} 50 90) translate(50 90) scale(${sq} ${2 - sq}) translate(-50 -90)`);
  const lift = Math.max(0, Math.min(1, (bob + 3) / 6));
  sh.setAttribute("transform", `translate(50 94) scale(${.75 + lift * .25} 1) translate(-50 -94)`);
}
requestAnimationFrame(tick);

// One-off effects when a stat goes up (same triggers as the CYD).
function particle(html, css, anim, ms) {
  const fx = document.getElementById("fx"), el = document.createElement("div");
  el.className = "p"; el.innerHTML = html; el.style.cssText = css + `;animation:${anim}`;
  fx.appendChild(el); setTimeout(() => el.remove(), ms);
}
function say(text, color) {
  const s = document.getElementById("say");
  s.textContent = text; s.style.color = color; s.style.opacity = 1;
  setTimeout(() => s.style.opacity = 0, 1800);
}
function play(kind) {
  anim = kind; drawBerry();
  setTimeout(() => { anim = null; drawBerry(); }, 2500);
  const cx = "left:calc(50% - 12px);top:150px";
  if (kind === "feed") {
    const apple = `<svg width="24" height="28" viewBox="0 0 24 28"><path d="M12 6 Q13 1 17 0" stroke="#7a4a1a" stroke-width="2" fill="none"/><ellipse cx="17" cy="3" rx="4" ry="2" fill="#2ecc71"/><circle cx="12" cy="17" r="11" fill="#e8303a"/></svg>`;
    particle(apple, cx, "fly .7s ease-in forwards, bite .5s ease-in .9s forwards", 1500);
    setTimeout(() => say("Yum!", "#ffd166"), 1300);
  } else if (kind === "play") {
    const ball = `<svg width="26" height="26"><circle cx="13" cy="13" r="12" fill="#fff" stroke="#e8303a" stroke-width="2"/><circle cx="13" cy="13" r="4" fill="#e8303a"/></svg>`;
    particle(ball, "left:calc(50% + 70px);top:200px", "hop .8s ease-in-out 3", 2500);
    say("Wheee!", "#ffd166");
  } else if (kind === "clean") {
    for (let i = 0; i < 12; i++) particle(`<svg width="18" height="18"><circle cx="9" cy="9" r="${4 + i % 4}" fill="none" stroke="#7dd3fc" stroke-width="1.5"/></svg>`,
      `left:${8 + (i * 53) % 84}%;top:240px`, `rise ${1.4 + (i % 3) * .3}s ease-out ${i * .1}s both`, 2600);
    setTimeout(() => say("Fresh!", "#7dd3fc"), 1200);
  } else if (kind === "heal") {
    particle(`<div style="width:190px;height:190px;border:2px solid #2ecc71;border-radius:50%"></div>`, "left:calc(50% - 95px);top:35px", "ring 1.2s ease-out 2", 2500);
    for (let i = 0; i < 6; i++) particle(`<svg width="14" height="14"><path d="M5 0h4v5h5v4H9v5H5V9H0V5h5z" fill="#2ecc71"/></svg>`,
      `left:${12 + i * 14}%;top:230px`, `rise 1.6s ease-out ${i * .15}s both`, 2600);
    setTimeout(() => say("Healed!", "#2ecc71"), 900);
  }
}

function render() {
  STATS.forEach(([k, , col]) => {
    const v = pet[k];
    document.getElementById("b-" + k).style.width = v + "%";
    document.getElementById("b-" + k).style.background = v < 20 ? "#ff4d4d" : col;
    document.getElementById("v-" + k).textContent = v;
  });
  const h = Math.floor(pet.age / 60), m = pet.age % 60;
  document.getElementById("state").innerHTML = `<b>${pet.isAlive ? pet.state : "gone"}</b> · age ${h ? h + "h " : ""}${m}m`;
  document.querySelectorAll(".actions button").forEach(b => b.disabled = !pet.isAlive);
  if (prev && pet.isAlive) {
    if (pet.cleanliness > prev.cleanliness) play("clean");
    else if (pet.hunger > prev.hunger) play("feed");
    else if (pet.happiness > prev.happiness) play("play");
    else if (pet.health > prev.health) play("heal");
  }
  prev = pet;
  drawBerry();
}

const load = () => fetch("/pet").then(r => r.json()).then(p => { pet = p; render(); })
  .catch(() => document.getElementById("msg").textContent = "Can't reach TamaPetchi");
const act = a => fetch("/" + a, { method: "POST" }).then(r => r.json()).then(r => {
  document.getElementById("msg").textContent = r.success ? "" : (r.message || "Didn't work");
  load();
});
document.querySelectorAll(".actions button").forEach(b => b.onclick = () => act(b.dataset.a));
document.getElementById("reset").onclick = () => confirm("Start over with a new pet?") && act("reset");
load(); setInterval(load, 3000);
</script>
</body>
</html>
)rawliteral";

  server.send(200, "text/html", html);
}

void handleGetPet() {
  DynamicJsonDocument jsonDoc(1024);

  jsonDoc["hunger"] = pet.hunger;
  jsonDoc["happiness"] = pet.happiness;
  jsonDoc["health"] = pet.health;
  jsonDoc["energy"] = pet.energy;
  jsonDoc["cleanliness"] = pet.cleanliness;
  jsonDoc["age"] = pet.age;
  jsonDoc["isAlive"] = pet.isAlive;
  jsonDoc["state"] = pet.state;

  String response;
  serializeJson(jsonDoc, response);

  server.send(200, "application/json", response);
}

void feedPet() {
  if (!pet.isAlive) {
    sendJsonResponse(false, "Pet is not alive");
    return;
  }

  pet.hunger = min(100, pet.hunger + 20);
  pet.energy = max(0, pet.energy - 5);
  pet.state = "eating";
  pet.stateChangeTime = millis();
  pet.lastInteractionTime = millis();

  // If very hungry, improve health too
  if (pet.hunger < 20) {
    pet.health = min(100, pet.health + 5);
  }

  savePetData();
  sendJsonResponse(true, "");
}

void handleFeed() {
  feedPet();
}

void handlePlay() {
  if (!pet.isAlive) {
    sendJsonResponse(false, "Pet is not alive");
    return;
  }

  if (pet.energy < 10) {
    sendJsonResponse(false, "Pet is too tired to play");
    return;
  }

  pet.happiness = min(100, pet.happiness + 15);
  pet.energy = max(0, pet.energy - 15);
  pet.hunger = max(0, pet.hunger - 10);
  pet.state = "playing";
  pet.stateChangeTime = millis();
  pet.lastInteractionTime = millis();

  savePetData();
  sendJsonResponse(true, "");
}

void handleClean() {
  if (!pet.isAlive) {
    sendJsonResponse(false, "Pet is not alive");
    return;
  }

  pet.cleanliness = 100;
  pet.health = min(100, pet.health + 5);
  pet.lastInteractionTime = millis();

  savePetData();
  sendJsonResponse(true, "");
}

void handleSleep() {
  if (!pet.isAlive) {
    sendJsonResponse(false, "Pet is not alive");
    return;
  }

   if (pet.state == "sleeping") {
    pet.state = "normal";
  } else {
    pet.state = "sleeping";
    pet.stateChangeTime = millis();
  }

  pet.lastInteractionTime = millis();
  savePetData();
  sendJsonResponse(true, "");
}

void handleHeal() {
  if (!pet.isAlive) {
    sendJsonResponse(false, "Pet is not alive");
    return;
  }

  pet.health = 100;
  pet.state = "normal";
  pet.lastInteractionTime = millis();

  savePetData();
  sendJsonResponse(true, "");
}

void handleReset() {
  // Reset pet to default values
  pet.hunger = 50;
  pet.happiness = 50;
  pet.health = 80;
  pet.energy = 100;
  pet.cleanliness = 80;
  pet.age = 0;
  pet.isAlive = true;
  pet.state = "normal";
  pet.stateChangeTime = millis();
  pet.lastInteractionTime = millis();

  savePetData();
  sendJsonResponse(true, "");
}

void handleUpdate() {
  // This endpoint is for AJAX updates of pet data
  // Just return current pet data
  handleGetPet();
}

void sendJsonResponse(bool success, String message) {
  DynamicJsonDocument jsonDoc(256);

  jsonDoc["success"] = success;
  if (message.length() > 0) {
    jsonDoc["message"] = message;
  }

  String response;
  serializeJson(jsonDoc, response);

  server.send(200, "application/json", response);
}

void savePetData() {
  // Save pet data to SPIFFS
  File file = SPIFFS.open("/pet_data.json", "w");
  if (!file) {
    Serial.println("Failed to open pet data file for writing");
    return;
  }

  DynamicJsonDocument jsonDoc(1024);

  jsonDoc["hunger"] = pet.hunger;
  jsonDoc["happiness"] = pet.happiness;
  jsonDoc["health"] = pet.health;
  jsonDoc["energy"] = pet.energy;
  jsonDoc["cleanliness"] = pet.cleanliness;
  jsonDoc["age"] = pet.age;
  jsonDoc["isAlive"] = pet.isAlive;
  jsonDoc["state"] = pet.state;

  if (serializeJson(jsonDoc, file) == 0) {
    Serial.println("Failed to write pet data to file");
  }

  file.close();
}

void loadPetData() {
  // Try to load pet data from SPIFFS
  if (!SPIFFS.exists("/pet_data.json")) {
    Serial.println("No pet data file found, using defaults");
    return;
  }

  File file = SPIFFS.open("/pet_data.json", "r");
  if (!file) {
    Serial.println("Failed to open pet data file for reading");
    return;
  }

  DynamicJsonDocument jsonDoc(1024);
  DeserializationError error = deserializeJson(jsonDoc, file);

  if (error) {
    Serial.println("Failed to parse pet data file");
  } else {
    pet.hunger = jsonDoc["hunger"] | pet.hunger;  // keep default if key missing
    pet.happiness = jsonDoc["happiness"] | pet.happiness;  // keep default if key missing
    pet.health = jsonDoc["health"] | pet.health;  // keep default if key missing
    pet.energy = jsonDoc["energy"] | pet.energy;  // keep default if key missing
    pet.cleanliness = jsonDoc["cleanliness"] | pet.cleanliness;  // keep default if key missing
    pet.age = jsonDoc["age"] | pet.age;  // keep default if key missing
    pet.isAlive = jsonDoc["isAlive"] | pet.isAlive;  // keep default if key missing
    pet.state = jsonDoc["state"] | "normal";
  }

  file.close();
}
