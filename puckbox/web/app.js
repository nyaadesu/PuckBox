// The other end of config/config_service.cpp. The byte layout is described in translate/settings_wire.hpp.
const SERVICE = "7b1d0001-5a0e-4c8f-9d52-2f6c1e9b4a70";
const VALUE = "7b1d0002-5a0e-4c8f-9d52-2f6c1e9b4a70";
const VERSION = 1;

// Controller buttons, in the order of common/gamepad.hpp.
const INPUTS = ["A", "B", "X", "Y", "L bumper", "R bumper", "Left trigger", "Right trigger", "View (−)",
  "Menu (+)", "Steam / Home", "Quick access (…)", "Left stick click", "Right stick click", "D-pad up",
  "D-pad down", "D-pad left", "D-pad right", "L4 (back)", "R4 (back)", "L5 (back)", "R5 (back)"];
// Switch buttons, in the order of Target in translate/settings.hpp.
const TARGETS = ["Nothing", "A", "B", "X", "Y", "L", "R", "ZL", "ZR", "−", "+", "Home", "Capture",
  "Left stick click", "Right stick click", "D-pad up", "D-pad down", "D-pad left", "D-pad right", "GL", "GR", "C"];

const $ = (id) => document.getElementById(id);
let value = null;   // the characteristic, while connected
let count = 0;      // how many buttons this PuckBox knows
let queued = null;  // the next thing to write
let writing = false;

const say = (text) => { $("status").textContent = text; };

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
      await value.writeValueWithResponse(bytes);
      if (reload) show(await value.readValue());
      say("Saved. Try it on the console.");
    }
  } catch (error) {
    say(`Not saved: ${error.message}`);
  }
  writing = false;
}

function disconnected() {
  value = queued = null;
  $("settings").hidden = true;
  $("intro").hidden = false;
  say("Disconnected. Press the button three times to open settings again.");
}

$("connect").onclick = async () => {
  if (!navigator.bluetooth) {
    say("This browser can't use Bluetooth. Use Chrome on Android or on a computer.");
    return;
  }
  let device;
  try {
    device = await navigator.bluetooth.requestDevice({ filters: [{ services: [SERVICE] }] });
    say("Connecting…");
    device.addEventListener("gattserverdisconnected", disconnected);
    const server = await device.gatt.connect();
    value = await (await server.getPrimaryService(SERVICE)).getCharacteristic(VALUE);
    show(await value.readValue());
    $("intro").hidden = true;
    $("settings").hidden = false;
    say("Connected. Changes save as you make them.");
  } catch (error) {
    device?.removeEventListener("gattserverdisconnected", disconnected);
    device?.gatt.disconnect();
    value = null;
    say(error.name === "NotFoundError" ? "" : error.message);
  }
};

$("settings").oninput = outputs;
$("settings").onchange = () => send(encode());
$("settings").onsubmit = (e) => e.preventDefault();
$("reset").onclick = () => {
  if (confirm("Put all settings back to the defaults?")) send(Uint8Array.of(0), true);
};

navigator.serviceWorker?.register("sw.js");
