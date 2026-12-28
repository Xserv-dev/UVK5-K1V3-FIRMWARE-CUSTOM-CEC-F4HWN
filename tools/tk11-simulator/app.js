"use strict";

const elements = {
  status: document.querySelector("#status"),
  file: document.querySelector("#firmwareFile"),
  dropZone: document.querySelector("#dropZone"),
  fileName: document.querySelector("#fileName"),
  fileSize: document.querySelector("#fileSize"),
  flash: document.querySelector("#flashButton"),
  boot: document.querySelector("#bootButton"),
  powerCycle: document.querySelector("#powerCycleButton"),
  message: document.querySelector("#message"),
  canvas: document.querySelector("#deviceDisplay"),
  displayState: document.querySelector("#displayState"),
  frequencyA: document.querySelector("#frequencyA"),
  frequencyB: document.querySelector("#frequencyB"),
  backlight: document.querySelector("#backlightIndicator"),
  rx: document.querySelector("#rxIndicator"),
  torch: document.querySelector("#torchIndicator"),
  cpu: document.querySelector("#cpuState"),
};

const context = elements.canvas.getContext("2d", { alpha: false });
let selectedFile = null;
let machineState = null;
let lastFrame = "";
let reportingServerError = false;
const openedFromDisk = window.location.protocol === "file:";

context.imageSmoothingEnabled = false;
drawFrame("", false, false);

function setMessage(text, isError = false) {
  elements.message.textContent = text;
  elements.message.classList.toggle("error", isError);
}

function setStatus(text, kind = "") {
  elements.status.textContent = text;
  elements.status.classList.toggle("active", kind === "active");
  elements.status.classList.toggle("error", kind === "error");
}

function formatSize(bytes) {
  return `${bytes.toLocaleString()} bytes`;
}

function formatFrequency(hz) {
  if (!hz) return "—";
  return `${(hz / 1_000_000).toFixed(6)} MHz`;
}

async function request(path, options = {}) {
  const response = await fetch(path, options);
  let payload;
  try {
    payload = JSON.parse(await response.text());
  } catch {
    throw new Error(
      `The emulator returned a non-JSON response (${response.status}). Start it with "py -3 emulator.py" from tools\\tk11-simulator, then open http://127.0.0.1:8765.`,
    );
  }
  if (!response.ok) {
    throw new Error(payload.error || `Emulator request failed (${response.status}).`);
  }
  return payload;
}

function drawFrame(encodedFrame, displayOn, inverted) {
  const image = context.createImageData(128, 64);
  const frame = encodedFrame ? Uint8Array.from(atob(encodedFrame), (char) => char.charCodeAt(0)) : new Uint8Array(1024);
  const background = displayOn ? [150, 171, 126] : [42, 51, 43];
  const foreground = displayOn ? [35, 46, 34] : background;

  for (let y = 0; y < 64; y += 1) {
    for (let x = 0; x < 128; x += 1) {
      const byte = frame[Math.floor(y / 8) * 128 + x] || 0;
      const pixelOn = Boolean((byte >> (y % 8)) & 1) !== inverted && displayOn;
      const color = pixelOn ? foreground : background;
      const offset = (y * 128 + x) * 4;
      image.data[offset] = color[0];
      image.data[offset + 1] = color[1];
      image.data[offset + 2] = color[2];
      image.data[offset + 3] = 255;
    }
  }
  context.putImageData(image, 0, 0);
}

function setIndicator(indicator, enabled) {
  indicator.classList.toggle("on", Boolean(enabled));
}

function renderState(state) {
  machineState = state;
  elements.fileName.textContent = state.loaded ? state.name : "No image loaded";
  elements.fileSize.textContent = state.loaded ? formatSize(state.size) : "—";
  elements.boot.disabled = !state.loaded || state.running;
  elements.powerCycle.disabled = !state.loaded;

  elements.displayState.textContent = state.displayOn ? "LCD ON" : "LCD OFF";
  elements.displayState.classList.toggle("lit", Boolean(state.displayOn));
  elements.frequencyA.textContent = formatFrequency(state.frequencies[0]);
  elements.frequencyB.textContent = formatFrequency(state.frequencies[1]);
  setIndicator(elements.backlight, state.backlight);
  setIndicator(elements.rx, state.rxLed);
  setIndicator(elements.torch, state.torch);
  elements.cpu.textContent = state.fault ? "CPU FAULT" : state.running ? "CPU RUNNING" : "CPU HALTED";
  elements.cpu.classList.toggle("fault", Boolean(state.fault));

  if (state.display !== lastFrame || state.displayOn !== lastDisplayOn || state.inverted !== lastInverted) {
    drawFrame(state.display, state.displayOn, state.inverted);
    lastFrame = state.display;
    lastDisplayOn = state.displayOn;
    lastInverted = state.inverted;
  }

  if (state.fault) {
    setStatus("CPU FAULT", "error");
    setMessage(state.fault, true);
  } else if (state.running) {
    setStatus("FIRMWARE RUNNING", "active");
  } else if (state.loaded) {
    setStatus(state.booted ? "CPU HALTED" : "FIRMWARE FLASHED", state.booted ? "error" : "active");
  } else {
    setStatus("POWER OFF");
  }
}

let lastDisplayOn = false;
let lastInverted = false;

async function refreshState() {
  try {
    const state = await request("/api/state");
    renderState(state);
    reportingServerError = false;
  } catch (error) {
    setStatus("SERVER OFFLINE", "error");
    if (!reportingServerError) setMessage(error.message, true);
    reportingServerError = true;
  }
}

async function flashSelectedFile() {
  if (!selectedFile) return;
  elements.flash.disabled = true;
  setMessage("Validating the image and writing it to virtual flash…");
  try {
    const state = await request("/api/load", {
      method: "POST",
      headers: {
        "Content-Type": "application/octet-stream",
        "X-Firmware-Name": encodeURIComponent(selectedFile.name),
      },
      body: await selectedFile.arrayBuffer(),
    });
    renderState(state);
    setMessage(`${state.name} loaded into virtual application flash.`);
  } catch (error) {
    setMessage(error.message, true);
  } finally {
    elements.flash.disabled = !selectedFile;
  }
}

async function bootFirmware() {
  elements.boot.disabled = true;
  try {
    await request("/api/boot", { method: "POST" });
    setMessage("Firmware is executing on the virtual Cortex-M3.");
    await refreshState();
  } catch (error) {
    setMessage(error.message, true);
  }
}

async function powerCycle() {
  elements.powerCycle.disabled = true;
  try {
    await request("/api/power-cycle", { method: "POST" });
    setMessage("Virtual device power-cycled. Boot the loaded image to run it again.");
    await refreshState();
  } catch (error) {
    setMessage(error.message, true);
  }
}

async function setKey(key, pressed) {
  try {
    await request("/api/key", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ key, pressed }),
    });
  } catch (error) {
    setMessage(error.message, true);
  }
}

function selectFile(file) {
  if (!file) return;
  if (!file.name.toLowerCase().endsWith(".bin")) {
    selectedFile = null;
    elements.file.value = "";
    elements.fileName.textContent = "No image loaded";
    elements.fileSize.textContent = "—";
    elements.flash.disabled = true;
    setMessage("Choose a firmware file with a .bin extension.", true);
    return;
  }
  selectedFile = file;
  elements.fileName.textContent = file.name;
  elements.fileSize.textContent = formatSize(file.size);
  elements.flash.disabled = false;
  setMessage("Ready to load the selected image into virtual flash.");
}

elements.file.addEventListener("change", () => selectFile(elements.file.files[0]));
elements.flash.addEventListener("click", flashSelectedFile);
elements.boot.addEventListener("click", bootFirmware);
elements.powerCycle.addEventListener("click", powerCycle);

for (const eventName of ["dragenter", "dragover"]) {
  elements.dropZone.addEventListener(eventName, (event) => {
    event.preventDefault();
    elements.dropZone.classList.add("dragging");
  });
}
for (const eventName of ["dragleave", "drop"]) {
  elements.dropZone.addEventListener(eventName, (event) => {
    event.preventDefault();
    elements.dropZone.classList.remove("dragging");
  });
}
elements.dropZone.addEventListener("drop", (event) => selectFile(event.dataTransfer.files[0]));

for (const button of document.querySelectorAll("[data-key]:not(:disabled)")) {
  let pressed = false;
  const release = () => {
    if (!pressed) return;
    pressed = false;
    button.classList.remove("pressed");
    void setKey(button.dataset.key, false);
  };
  button.addEventListener("pointerdown", (event) => {
    if (pressed || !machineState?.running) return;
    event.preventDefault();
    pressed = true;
    button.classList.add("pressed");
    button.setPointerCapture(event.pointerId);
    void setKey(button.dataset.key, true);
  });
  button.addEventListener("pointerup", release);
  button.addEventListener("pointercancel", release);
  button.addEventListener("lostpointercapture", release);
}

if (openedFromDisk) {
  elements.file.disabled = true;
  elements.dropZone.classList.add("disabled");
  setStatus("SERVER REQUIRED", "error");
  setMessage(
    'This page was opened directly from disk. Start "py -3 emulator.py" in tools\\tk11-simulator, then open http://127.0.0.1:8765.',
    true,
  );
} else {
  void refreshState();
  window.setInterval(() => void refreshState(), 500);
}
