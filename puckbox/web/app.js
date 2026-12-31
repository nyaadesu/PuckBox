// The other end of config/config_service.cpp. The byte layouts are described in translate/settings_wire.hpp,
// config/event_stream.hpp and config/config_service.cpp.
const SERVICE = "7b1d0001-5a0e-4c8f-9d52-2f6c1e9b4a70";
const VALUE = "7b1d0002-5a0e-4c8f-9d52-2f6c1e9b4a70";
const EVENTS = "7b1d0003-5a0e-4c8f-9d52-2f6c1e9b4a70"; // older firmware has neither of these two
const UPDATE = "7b1d0004-5a0e-4c8f-9d52-2f6c1e9b4a70";
const CONTROLLERS = "7b1d0005-5a0e-4c8f-9d52-2f6c1e9b4a70"; // and may not have this one
const MOUSE = "7b1d0006-5a0e-4c8f-9d52-2f6c1e9b4a70"; // only firmware with the mouse test
const MODE = "7b1d0007-5a0e-4c8f-9d52-2f6c1e9b4a70"; // only firmware that can be other controllers
const VERSION = 1;
const CHUNK = 243; // with the command byte, fills one packet
// Where .github/workflows/firmware.yml puts the newest signed update of each channel.
const PUBLISHED = "https://raw.githubusercontent.com/nyaadesu/PuckBox/updates/";
const CHANNELS = {
  stable: { info: "latest.json", image: "puckbox.update" },
  beta: { info: "beta.json", image: "beta.update" },
};

// Controller buttons, in the order of common/gamepad.hpp.
// The controllers PuckBox can be over USB, in the order of UsbMode in console/usb_mode.hpp.
const MODES = [
  { name: "Switch 2 Pro Controller", on: "Switch 2.", not: "Switch 1.",
    does: "Everything: all buttons, motion, vibration, waking the console." },
  { name: "Switch Pro Controller", on: "Switch 1 and Switch 2.", not: "PlayStation and Xbox.",
    does: "No C, GL or GR, and it cannot wake the console." },
  { name: "PC controller (XInput)", on: "Windows, Linux and Steam Deck.", not: "Xbox, PlayStation and Switch.",
    does: "Analog triggers and vibration. No motion." },
  { name: "PS5 controller, for PC", on: "PCs and others that take a wired PS5 controller.",
    not: "PS5 consoles (they check for a genuine controller) and Switch.",
    does: "Analog triggers, motion and vibration. “…” clicks the touchpad, R5 mutes, and the trackpads are the " +
      "touchpad when they are not moving the sticks. No adaptive triggers or controller audio." },
];
const INPUTS = ["A", "B", "X", "Y", "L bumper", "R bumper", "Left trigger", "Right trigger", "View (−)",
  "Menu (+)", "Steam / Home", "Quick access (…)", "Left stick click", "Right stick click", "D-pad up",
  "D-pad down", "D-pad left", "D-pad right", "L4 (back)", "R4 (back)", "L5 (back)", "R5 (back)"];
// Switch buttons, in the order of Target in translate/settings.hpp.
const TARGETS = ["Nothing", "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "−", "+", "Home", "Capture",
  "Left stick click", "Right stick click", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "GL", "GR", "C"];

const $ = (id) => document.getElementById(id);
let value = null;   // the settings characteristic, while connected
let events = null;  // what the board says
let update = null;  // where firmware goes
let mouse = null;   // the mouse test, if this firmware has it
let mode = null;    // the controller type, if this firmware has a choice
let count = 0;      // how many buttons this PuckBox knows
let queued = null;  // the next thing to write
let writing = false;

const say = (text) => { $("status").textContent = text; };

// Web Bluetooth allows one operation at a time.
let chain = Promise.resolve();
function queue(operation) {
  const result = chain.then(operation);
  chain = result.catch(() => {});
  return result;
}

const selects = INPUTS.map((name) => {
  const label = document.createElement("label");
  const select = document.createElement("select");
  TARGETS.forEach((target, i) => select.add(new Option(target, i)));
  label.append(name, select);
  $("buttons").append(label);
  return select;
});

function show(data) {
  if (data.byteLength < 5 || data.getUint8(0) !== VERSION || data.byteLength !== 5 + data.getUint8(4))
    throw new Error("This page and your PuckBox are different versions.");
  count = data.getUint8(4);
  $("trackpads").checked = data.getUint8(1) === 1;
  $("trigger").value = data.getUint8(2);
  $("rumble").value = data.getUint8(3);
  selects.forEach((select, i) => {
    select.parentElement.hidden = i >= count;
    if (i < count) select.value = data.getUint8(5 + i);
  });
  outputs();
}

function outputs() {
  for (const id of ["trigger", "rumble"])
    document.querySelector(`output[for=${id}]`).textContent = `${$(id).value}%`;
}

function encode() {
  return Uint8Array.of(VERSION, $("trackpads").checked ? 1 : 0, +$("trigger").value, +$("rumble").value, count,
    ...selects.slice(0, count).map((s) => +s.value));
}

// One write at a time; while one is under way only the newest change is kept.
async function send(bytes, reload = false) {
  queued = { bytes, reload };
  if (writing) return;
  writing = true;
  try {
    while (queued && value) {
      const { bytes, reload } = queued;
      queued = null;
      say("Saving…");
      const target = value;
      await queue(() => target.writeValueWithResponse(bytes));
      if (reload) show(await queue(() => target.readValue()));
      say("Saved. Try it on the console.");
    }
  } catch (error) {
    say(`Not saved: ${error.message}`);
  }
  writing = false;
}

// ---- what the board says ----

let partial = "";     // a line not all here yet
let closedBy = null;  // why the board is about to disconnect
let installed = false;
let failure = null;   // why the board gave up on an update
let waiting = null;   // resolves when an update is installed or refused
let logLines = [];
let crashLines = [];
let liveLines = [];
const decoder = new TextDecoder();

function heard(event) {
  partial += decoder.decode(event.target.value, { stream: true });
  const lines = partial.split("\n");
  partial = lines.pop();
  lines.forEach(handle);
}

async function handle(line) {
  const kind = line[0];
  const text = line.slice(1);
  if (kind === "X") closedBy = text;
  if (kind === "V") { $("version").textContent = running = text; updateControls(); }
  if (kind === "I") { installed = true; waiting?.(); }
  if (kind === "E") { failure = text; waiting?.(); }
  if (kind === "R" && value) {
    const target = value;
    show(await queue(() => target.readValue()));
    if (mode) await queue(showMode);
    if (mouse) await queue(showMouse);
    say("The defaults were put back with the button.");
  }
  if (kind === "K") refresh();
  if (kind === "S") {
    liveLines = text.split("\t");
    $("live").replaceChildren(...liveLines.map((l) => Object.assign(document.createElement("div"), { textContent: l })));
  }
  if (kind === "C") {
    crashLines.push(text);
    $("crash").textContent = crashLines.join(" · ");
  }
  if (kind === "L") addLog(text);
}

let drawing = false;
function addLog(text) {
  logLines.push(text);
  if (logLines.length > 5000) logLines.shift();
  if (drawing) return;
  drawing = true;
  requestAnimationFrame(() => {
    const log = $("log");
    const atEnd = log.scrollHeight - log.scrollTop - log.clientHeight < 40;
    log.textContent = logLines.join("\n");
    if (atEnd) log.scrollTop = log.scrollHeight;
    drawing = false;
  });
}

$("debugging").onchange = async () => {
  const on = $("debugging").checked;
  localStorage.setItem("debug", on ? "1" : "");
  $("panel").hidden = !on;
  if (on) {
    logLines = [];
    crashLines = [];
    liveLines = [];
    $("log").textContent = "";
    $("live").textContent = $("crash").textContent = "Waiting…";
  }
  const target = events;
  if (!target) return;
  try {
    await queue(() => target.writeValueWithResponse(Uint8Array.of(on ? 1 : 0)));
  } catch (error) {
    say(`Debug mode: ${error.message}`);
  }
};

$("save").onclick = () => {
  const text = [`PuckBox ${$("version").textContent}, saved ${new Date().toISOString()}`, "", ...liveLines, "",
    ...crashLines, "", ...logLines, ""].join("\n");
  const link = document.createElement("a");
  link.href = URL.createObjectURL(new Blob([text], { type: "text/plain" }));
  link.download = `puckbox-log-${new Date().toISOString().slice(0, 16).replace(/[-:]/g, "")}.txt`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 1000);
};

// ---- updates ----

let image = null;     // the chosen file
let updating = false;
let cancelled = false;
let running = null;   // the version on the board, once it has said
let newest = null;    // the newest published one: { version, date }
let checked = "Checking for updates…";

async function checkPublished() {
  const channel = $("channel").value;
  newest = null;
  checked = "Checking for updates…";
  updateControls();
  try {
    const answer = await fetch(`${PUBLISHED}${CHANNELS[channel].info}`, { cache: "no-cache" });
    const found = answer.ok ? await answer.json() : null;
    if (channel !== $("channel").value) return; // picked the other one meanwhile
    newest = found;
    if (!found) checked = answer.status !== 404 ? "Could not check for updates."
      : channel === "beta" ? "No beta has been published yet." : "No update has been published yet.";
  } catch {
    if (channel !== $("channel").value) return;
    checked = "Could not check for updates. Is the phone online?";
  }
  updateControls();
}

function updateControls() {
  const newer = newest && running && newest.version !== running;
  $("newest").textContent = !newest ? checked : !running ? "Checking for updates…"
    : newer ? `Newest: ${newest.version}, published ${newest.date}` : "Up to date.";
  $("latest").hidden = !newer || updating || !update;
  if (newest) $("latest").textContent = `Update to ${newest.version}`;
  $("install").hidden = !image || updating || !update;
  $("cancel").hidden = !updating;
  $("channel").disabled = updating;
  for (const control of $("list").querySelectorAll("input, button")) control.disabled = updating;
  $("file").disabled = updating || !update;
  $("fields").disabled = updating;
}

// ---- paired controllers ----

let pads = null;     // the characteristic
let paired = [];     // [{ id, connected, name }]
let wanted = null;   // the one picked here; null follows the connected one
let chosen = null;   // the one the board is showing us
let refreshing = Promise.resolve();

const label = (pad) => `${pad.name || "Controller"} (${pad.id.slice(8).match(/../g).reverse().join("").toUpperCase()})`;
const command = (kind, id) => Uint8Array.of(kind, ...id.match(/../g).map((h) => parseInt(h, 16)));

function parsePaired(data) {
  const found = [];
  let at = 1;
  for (let i = 0; i < data.getUint8(0); i++) {
    const bytes = new Uint8Array(data.buffer, data.byteOffset + at, 8 + data.getUint8(at + 7));
    found.push({ id: [...bytes.slice(0, 6)].map((b) => b.toString(16).padStart(2, "0")).join(""),
      connected: bytes[6] === 1, name: decoder.decode(bytes.slice(8)) });
    at += bytes.length;
  }
  return found;
}

function listControllers() {
  $("controllers").hidden = !pads || !paired.length;
  $("list").replaceChildren(...paired.map((pad) => {
    const row = document.createElement("div");
    const choice = document.createElement("label");
    const radio = document.createElement("input");
    const unpair = document.createElement("button");
    row.className = "pad";
    radio.type = "radio";
    radio.name = "pad";
    radio.checked = pad.id === chosen;
    radio.disabled = unpair.disabled = updating;
    radio.onchange = () => { wanted = pad.id; refresh(); };
    choice.append(radio, label(pad) + (pad.connected ? ", connected" : ""));
    unpair.type = "button";
    unpair.textContent = "Unpair";
    unpair.onclick = () => forget(pad);
    row.append(choice, unpair);
    return row;
  }));
}

// Reads the list, and moves to the controller that should be shown.
function refresh() {
  return refreshing = refreshing.then(async () => {
    const target = pads;
    if (!target) return;
    try {
      paired = parsePaired(await queue(() => target.readValue()));
      if (!paired.some((p) => p.id === wanted)) wanted = null;
      const want = (wanted ?? (paired.find((p) => p.connected) ?? paired.find((p) => p.id === chosen) ?? paired[0])?.id) ?? null;
      if (want && want !== chosen) {
        $("fields").disabled = true; // nothing must be saved to the wrong one meanwhile
        while (writing) await new Promise((resolve) => setTimeout(resolve, 20));
        await queue(() => target.writeValueWithResponse(command(1, want)));
      }
      chosen = want;
      if (value) show(await queue(() => value.readValue()));
      listControllers();
    } catch (error) {
      if (pads === target) say(`Controllers: ${error.message}`);
    }
    $("fields").disabled = updating;
  });
}

async function forget(pad) {
  if (!confirm(`Unpair ${label(pad)}? Its settings are deleted too.`)) return;
  const target = pads;
  try {
    while (writing) await new Promise((resolve) => setTimeout(resolve, 20));
    await queue(() => target.writeValueWithResponse(command(2, pad.id)));
    if (chosen === pad.id) chosen = null;
    say(`Unpaired ${label(pad)}.`);
    setTimeout(refresh, 1000); // the board takes a moment to switch it off
  } catch (error) {
    say(`Not unpaired: ${error.message}`);
  }
}

// 64 bytes of signature follow the firmware, which starts with 0xE9.
const looksRight = (bytes) => bytes.length > 64 && bytes[0] === 0xe9;

$("file").onchange = async () => {
  const file = $("file").files[0];
  image = file ? new Uint8Array(await file.arrayBuffer()) : null;
  if (image && !looksRight(image)) {
    image = null;
    say("That is not a PuckBox update file.");
  }
  updateControls();
};

$("cancel").onclick = () => { cancelled = true; };

// Which channel this phone follows.
if (localStorage.getItem("channel") === "beta") $("channel").value = "beta";
$("channel").onchange = () => {
  localStorage.setItem("channel", $("channel").value);
  checkPublished();
};

$("latest").onclick = async () => {
  $("latest").disabled = true;
  say("Downloading the update…");
  try {
    const answer = await fetch(`${PUBLISHED}${CHANNELS[$("channel").value].image}`, { cache: "no-cache" });
    const bytes = new Uint8Array(await answer.arrayBuffer());
    if (!answer.ok || !looksRight(bytes)) throw new Error("not an update file");
    if (update) await install(bytes);
  } catch (error) {
    say(`Could not download the update: ${error.message}.`);
  }
  $("latest").disabled = false;
};

$("install").onclick = () => install(image);

async function install(image) {
  const target = update;
  const size = image.length - 64;
  const write = (bytes) => queue(() => target.writeValueWithResponse(bytes));
  updating = true;
  cancelled = installed = false;
  failure = null;
  updateControls();
  $("progress").hidden = false;
  $("progress").value = 0;
  const awake = await navigator.wakeLock?.request("screen").catch(() => null);
  try {
    const begin = new Uint8Array(69);
    begin[0] = 1;
    new DataView(begin.buffer).setUint32(1, size, true);
    begin.set(image.subarray(size), 5);
    await write(begin);
    for (let at = 0; at < size && !cancelled; at += CHUNK) {
      const part = image.subarray(at, Math.min(at + CHUNK, size));
      const bytes = new Uint8Array(part.length + 1);
      bytes[0] = 2;
      bytes.set(part, 1);
      await write(bytes);
      $("progress").value = (at + part.length) / size;
      say(`Sending the update: ${Math.round((100 * (at + part.length)) / size)}%. Keep this page open.`);
    }
    if (cancelled) {
      await write(Uint8Array.of(4));
      say("Update cancelled. The old firmware is still there.");
    } else {
      say("Checking the update…");
      const answer = new Promise((resolve) => { waiting = resolve; setTimeout(resolve, 30000); });
      await write(Uint8Array.of(3));
      await answer;
      if (installed) say("Update installed. PuckBox is restarting.");
      else say(`Not installed: ${failure ?? "PuckBox did not answer"}. The old firmware is still there.`);
    }
  } catch (error) {
    // The board says why a moment after refusing a write.
    await new Promise((resolve) => setTimeout(resolve, 700));
    if (value) say(`Not installed: ${failure ?? error.message}. The old firmware is still there.`);
  }
  awake?.release();
  waiting = null;
  updating = false;
  $("progress").hidden = true;
  updateControls();
}

// ---- the connection ----

// PuckBox keeps settings open through a restart, so after losing it the page tries again by itself.
const RETRY_MS = 5 * 60000;
let live = false;  // connected and set up
let attempt = 0;   // changes to give up on an earlier try

async function reconnect(device, why) {
  const mine = ++attempt;
  say(`${why} Reconnecting…`);
  for (const end = Date.now() + RETRY_MS; Date.now() < end && mine === attempt;) {
    await new Promise((resolve) => setTimeout(resolve, 2000));
    if (mine !== attempt) return;
    try {
      await open(device);
      say("Reconnected. Changes save as you make them.");
      return;
    } catch {
      if (mine === attempt) device.gatt.disconnect();
    }
  }
  if (mine === attempt) say(`${why} Press Connect to try again. If PuckBox is not listed, press its button three times.`);
}

function disconnected(event) {
  if (!live) return; // a try that did not get far enough
  live = false;
  const again = events && !closedBy; // not closed on purpose
  let why = "Connection lost. PuckBox may have lost power (the console went to sleep) or be out of range.";
  if (!events) why = "Disconnected. Press the button three times to open settings again.";
  if (closedBy === "button") why = "Settings were closed with the button on PuckBox.";
  if (closedBy === "time") why = "Settings closed: they had been open too long.";
  if (installed) why = "Update installed. PuckBox is restarting.";
  if (writing || queued) why += " Your last change was not saved.";
  if (updating && !installed) why += " The update did not finish; the old firmware is still there.";
  value = events = update = pads = mouse = mode = queued = null;
  $("controllers").hidden = true;
  chain = Promise.resolve();
  waiting?.();
  $("settings").hidden = $("firmware").hidden = true;
  // What has been logged stays, to be saved.
  $("debugging").disabled = true;
  $("debug").hidden = $("panel").hidden;
  $("intro").hidden = false;
  say(why);
  if (again) reconnect(event.target, why);
}

async function open(device) {
  const server = await device.gatt.connect();
  const service = await server.getPrimaryService(SERVICE);
  value = await service.getCharacteristic(VALUE);
  events = await service.getCharacteristic(EVENTS).catch(() => null);
  update = await service.getCharacteristic(UPDATE).catch(() => null);
  pads = await service.getCharacteristic(CONTROLLERS).catch(() => null);
  chosen = null;
  mouse = await service.getCharacteristic(MOUSE).catch(() => null);
  mode = await service.getCharacteristic(MODE).catch(() => null);
  partial = "";
  closedBy = null;
  installed = false;
  $("version").textContent = "…";
  running = null;
  $("debugging").checked = false;
  $("debugging").disabled = !events;
  if (events) {
    events.addEventListener("characteristicvaluechanged", heard);
    await events.startNotifications();
  }
  show(await value.readValue());
  await refresh();
  $("moderow").hidden = !mode;
  if (mode) await showMode();
  else showMouseRow(); // the mouse row follows the mode
  if (mouse) await showMouse();
  live = true;
  $("debug").hidden = !events;
  $("firmware").hidden = !update;
  updateControls();
  if (update) checkPublished(); // not waited for: the settings work without it
  $("intro").hidden = true;
  $("settings").hidden = false;
  // Debug mode stays as it was left.
  if (events && localStorage.getItem("debug")) {
    $("debugging").checked = true;
    $("debugging").onchange();
  } else {
    $("panel").hidden = true;
  }
}

$("connect").onclick = async () => {
  if (!navigator.bluetooth) {
    say("This browser can't use Bluetooth. Use Chrome on Android or on a computer.");
    return;
  }
  attempt++; // stop trying the last one
  wanted = null;
  let device;
  try {
    device = await navigator.bluetooth.requestDevice({ filters: [{ services: [SERVICE] }] });
    say("Connecting…");
    device.addEventListener("gattserverdisconnected", disconnected);
    await open(device);
    say("Connected. Changes save as you make them.");
  } catch (error) {
    device?.gatt.disconnect();
    value = events = update = pads = mouse = mode = null;
    say(error.name === "NotFoundError" ? "" : error.message);
  }
};

// Every choice says what it works on, before it is picked.
MODES.forEach((info, i) => {
  const label = document.createElement("label");
  const radio = Object.assign(document.createElement("input"), { type: "radio", name: "mode", value: i });
  const text = document.createElement("span");
  const line = (words) => Object.assign(document.createElement("span"), { textContent: words });
  text.append(info.name, line(`Works on: ${info.on}`), line(`Not on: ${info.not}`), line(info.does));
  label.append(radio, text);
  $("modes").append(label);
});
const radios = [...$("modes").querySelectorAll("input")];
const pickedMode = () => +(radios.find((r) => r.checked)?.value ?? 0);

// The mouse test is part of the Switch 2 mode.
function showMouseRow() {
  $("mouserow").hidden = !mouse || (mode !== null && pickedMode() !== 0);
}

async function showMode() {
  const current = (await mode.readValue()).getUint8(0);
  radios.forEach((r, i) => (r.checked = i === current));
  showMouseRow();
}

$("modes").onchange = async () => {
  showMouseRow();
  const target = mode;
  if (!target) return;
  say("Saving…");
  try {
    await queue(() => target.writeValueWithResponse(Uint8Array.of(pickedMode())));
    say("Saved. PuckBox plugs itself in again, which takes a few seconds.");
  } catch (error) {
    say(`Not saved: ${error.message}`);
  }
};

async function showMouse() {
  $("mouse").value = (await mouse.readValue()).getUint8(0);
}

$("mouse").onchange = async () => {
  const target = mouse;
  if (!target) return;
  say("Saving…");
  try {
    await queue(() => target.writeValueWithResponse(Uint8Array.of(+$("mouse").value)));
    say("Saved. PuckBox plugs itself in again, which takes a few seconds.");
  } catch (error) {
    say(`Not saved: ${error.message}`);
  }
};

$("settings").oninput = outputs;
$("settings").onchange = (event) => {
  if (event.target !== $("mouse") && event.target.name !== "mode") send(encode());
};
$("settings").onsubmit = (e) => e.preventDefault();
$("reset").onclick = () => {
  if (confirm(chosen ? "Put this controller's settings back to the defaults?" : "Put all settings back to the defaults?")) send(Uint8Array.of(0), true);
};

navigator.serviceWorker?.register("sw.js");
