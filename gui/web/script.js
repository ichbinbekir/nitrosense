// NitroSense Linux Frontend Controller

let activeZone = 1;
let currentZoneColors = {
    1: "#FF0000",
    2: "#00FFFF",
    3: "#FF00FF",
    4: "#FFFF00"
};

const MAX_FAN_RPM = 6000;
const GAUGE_CIRCUMFERENCE = 408; // 2 * PI * 65

document.addEventListener("DOMContentLoaded", () => {
    initModeButtons();
    initZoneSelectors();
    initColorControls();
    initThemes();
    initSliders();

    // Start live polling
    fetchStatus();
    setInterval(fetchStatus, 1000);
});

// Update Live Status from Backend
async function fetchStatus() {
    try {
        const res = await fetch("/api/status");
        if (!res.ok) throw new Error("API Error");
        const data = await res.json();
        updateUI(data);
    } catch (err) {
        document.getElementById("connection-status").textContent = "SİSTEM ÇEVRİMDIŞI";
        document.getElementById("connection-status").style.color = "#ff1744";
    }
}

function updateUI(data) {
    document.getElementById("connection-status").textContent = "SİSTEM ÇEVRİMİÇİ";
    document.getElementById("connection-status").style.color = "#00ff66";

    // Fan RPM & Temp
    const cpuRpm = data.cpu_fan_rpm || 0;
    const gpuRpm = data.gpu_fan_rpm || 0;
    const cpuTemp = data.cpu_temp || 0;
    const gpuTemp = data.gpu_temp || 0;

    document.getElementById("cpu-fan-val").textContent = cpuRpm;
    document.getElementById("gpu-fan-val").textContent = gpuRpm;
    document.getElementById("cpu-temp-val").textContent = cpuTemp;
    document.getElementById("gpu-temp-val").textContent = gpuTemp;

    // Update SVG Circles
    updateGauge("cpu-fan-circle", cpuRpm);
    updateGauge("gpu-fan-circle", gpuRpm);

    // Update Mode Highlight
    const mode = (data.gaming_mode || "balanced").toLowerCase();
    document.getElementById("current-mode-tag").textContent = mode.toUpperCase() + (data.turbo_mode ? " [TURBO]" : "");

    document.querySelectorAll(".mode-btn").forEach(btn => {
        if (btn.dataset.mode === mode || (mode === "max-power" && btn.dataset.mode === "turbo")) {
            btn.classList.add("active");
        } else {
            btn.classList.remove("active");
        }
    });

    // Update RGB Visualizer Colors
    if (data.zone1) currentZoneColors[1] = formatHex(data.zone1);
    if (data.zone2) currentZoneColors[2] = formatHex(data.zone2);
    if (data.zone3) currentZoneColors[3] = formatHex(data.zone3);
    if (data.zone4) currentZoneColors[4] = formatHex(data.zone4);

    updateKeyboardVisualizer();
}

function updateGauge(circleId, rpm) {
    const circle = document.getElementById(circleId);
    if (!circle) return;
    const fraction = Math.min(Math.max(rpm / MAX_FAN_RPM, 0), 1);
    const offset = GAUGE_CIRCUMFERENCE - (fraction * GAUGE_CIRCUMFERENCE);
    circle.style.strokeDashoffset = offset;
}

function formatHex(hexStr) {
    if (!hexStr) return "#000000";
    if (hexStr.startsWith("#")) return hexStr;
    return "#" + hexStr;
}

function updateKeyboardVisualizer() {
    for (let z = 1; z <= 4; z++) {
        const color = currentZoneColors[z];
        const preview = document.getElementById(`preview-z${z}`);
        const zoneElem = document.getElementById(`kb-zone-${z}`);
        const glow = zoneElem.querySelector(".zone-glow");

        if (preview) {
            preview.style.backgroundColor = color;
            preview.style.color = color;
        }
        if (glow) {
            glow.style.background = `radial-gradient(circle, ${color} 0%, rgba(0,0,0,0) 80%)`;
        }
    }
}

// Mode Buttons Handling
function initModeButtons() {
    document.querySelectorAll(".mode-btn").forEach(btn => {
        btn.addEventListener("click", async () => {
            const mode = btn.dataset.mode;
            document.querySelectorAll(".mode-btn").forEach(b => b.classList.remove("active"));
            btn.classList.add("active");
            try {
                await fetch("/api/power", {
                    method: "POST",
                    headers: { "Content-Type": "application/json" },
                    body: JSON.stringify({ mode })
                });
                fetchStatus();
            } catch (err) {
                console.error("Failed to set power mode", err);
            }
        });
    });
}

// Zone Selection Handling
function initZoneSelectors() {
    document.querySelectorAll(".kb-zone").forEach(elem => {
        elem.addEventListener("click", () => {
            document.querySelectorAll(".kb-zone").forEach(z => z.classList.remove("active"));
            elem.classList.add("active");
            activeZone = parseInt(elem.dataset.zone);
            document.getElementById("active-zone-text").textContent = `BÖLGE ${activeZone}`;
            
            const color = currentZoneColors[activeZone];
            document.getElementById("zone-color-picker").value = color;
            document.getElementById("zone-hex-input").value = color;
        });
    });
}

// Color Controls
function initColorControls() {
    const picker = document.getElementById("zone-color-picker");
    const hexInput = document.getElementById("zone-hex-input");
    const applyAllBtn = document.getElementById("apply-all-btn");

    picker.addEventListener("input", (e) => {
        const color = e.target.value;
        hexInput.value = color.toUpperCase();
        applyZoneColor(activeZone, color);
    });

    hexInput.addEventListener("change", (e) => {
        let color = e.target.value.trim();
        if (!color.startsWith("#")) color = "#" + color;
        if (/^#[0-9A-Fa-f]{6}$/.test(color)) {
            picker.value = color;
            applyZoneColor(activeZone, color);
        }
    });

    applyAllBtn.addEventListener("click", () => {
        const color = picker.value;
        applyAllColors(color);
    });

    // Swatches
    document.querySelectorAll(".color-swatch").forEach(swatch => {
        swatch.addEventListener("click", () => {
            const color = swatch.dataset.color;
            picker.value = color;
            hexInput.value = color;
            applyZoneColor(activeZone, color);
        });
    });
}

async function applyZoneColor(zone, color) {
    currentZoneColors[zone] = color;
    updateKeyboardVisualizer();
    try {
        await fetch("/api/rgb", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ zone, color })
        });
    } catch (err) {
        console.error("Failed to send RGB command", err);
    }
}

async function applyAllColors(color) {
    for (let z = 1; z <= 4; z++) currentZoneColors[z] = color;
    updateKeyboardVisualizer();
    try {
        await fetch("/api/rgb", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ zone: "all", color })
        });
    } catch (err) {
        console.error("Failed to send RGB command", err);
    }
}

// Presets & Themes
function initThemes() {
    document.getElementById("theme-rainbow").addEventListener("click", async () => {
        currentZoneColors[1] = "#FF0000";
        currentZoneColors[2] = "#00FF00";
        currentZoneColors[3] = "#0000FF";
        currentZoneColors[4] = "#FF00FF";
        updateKeyboardVisualizer();
        document.getElementById("rgb-mode-select").value = "wave";
        try {
            await fetch("/api/rgb", {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({ mode: "wave", speed: 4, brightness: 100 })
            });
        } catch (err) {}
    });

    document.getElementById("theme-cyber").addEventListener("click", async () => {
        currentZoneColors[1] = "#FF0055";
        currentZoneColors[2] = "#00FFFF";
        currentZoneColors[3] = "#8800FF";
        currentZoneColors[4] = "#FFE600";
        updateKeyboardVisualizer();
        document.getElementById("rgb-mode-select").value = "static";
        await applyAllPresetColors();
    });

    document.getElementById("theme-lava").addEventListener("click", async () => {
        currentZoneColors[1] = "#FF1744";
        currentZoneColors[2] = "#FF5252";
        currentZoneColors[3] = "#FF7043";
        currentZoneColors[4] = "#FF9100";
        updateKeyboardVisualizer();
        document.getElementById("rgb-mode-select").value = "static";
        await applyAllPresetColors();
    });

    document.getElementById("theme-ocean").addEventListener("click", async () => {
        currentZoneColors[1] = "#00F0FF";
        currentZoneColors[2] = "#00B0FF";
        currentZoneColors[3] = "#2979FF";
        currentZoneColors[4] = "#651FFF";
        updateKeyboardVisualizer();
        document.getElementById("rgb-mode-select").value = "static";
        await applyAllPresetColors();
    });
}

async function applyAllPresetColors() {
    try {
        await fetch("/api/rgb", {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ mode: "static" })
        });
        for (let z = 1; z <= 4; z++) {
            await applyZoneColor(z, currentZoneColors[z]);
        }
    } catch (err) {}
}

// Sliders and Mode Select
function initSliders() {
    const modeSelect = document.getElementById("rgb-mode-select");
    const brightnessSlider = document.getElementById("brightness-slider");
    const speedSlider = document.getElementById("speed-slider");

    modeSelect.addEventListener("change", async (e) => {
        const mode = e.target.value;
        try {
            await fetch("/api/rgb", {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({ mode })
            });
        } catch (err) {}
    });

    brightnessSlider.addEventListener("input", (e) => {
        document.getElementById("brightness-val").textContent = `%${e.target.value}`;
    });

    brightnessSlider.addEventListener("change", async (e) => {
        const brightness = parseInt(e.target.value);
        try {
            await fetch("/api/rgb", {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({ brightness })
            });
        } catch (err) {}
    });

    speedSlider.addEventListener("input", (e) => {
        document.getElementById("speed-val").textContent = `Kademe ${e.target.value}`;
    });

    speedSlider.addEventListener("change", async (e) => {
        const speed = parseInt(e.target.value);
        try {
            await fetch("/api/rgb", {
                method: "POST",
                headers: { "Content-Type": "application/json" },
                body: JSON.stringify({ speed })
            });
        } catch (err) {}
    });
}
