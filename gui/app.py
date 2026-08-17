#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""
Acer Nitro 16 (AN16-51) NitroSense & RGB System Daemon & Web Server
Handles persistent settings, boot restore, and local HTTP REST API.
"""

import os
import sys
import json
import time
from http.server import HTTPServer, SimpleHTTPRequestHandler
from urllib.parse import urlparse

SYSFS_DIR = "/sys/devices/platform/acer_nitro16_wmi"
CONFIG_DIR = "/etc/nitrosense"
CONFIG_FILE = os.path.join(CONFIG_DIR, "config.json")
PORT = 8616
HOST = "127.0.0.1"

DEFAULT_CONFIG = {
    "gaming_mode": "balanced",
    "rgb_mode": "static",
    "rgb_brightness": 100,
    "rgb_speed": 3,
    "zone1": "FF0055",
    "zone2": "00FFFF",
    "zone3": "8800FF",
    "zone4": "FFE600"
}

def ensure_config():
    os.makedirs(CONFIG_DIR, exist_ok=True)
    if not os.path.exists(CONFIG_FILE):
        save_config(DEFAULT_CONFIG)
        return DEFAULT_CONFIG
    try:
        with open(CONFIG_FILE, "r") as f:
            return json.load(f)
    except Exception:
        return DEFAULT_CONFIG

def save_config(cfg):
    try:
        os.makedirs(CONFIG_DIR, exist_ok=True)
        with open(CONFIG_FILE, "w") as f:
            json.dump(cfg, f, indent=4)
    except Exception as e:
        print(f"Config kaydetme hatası: {e}")

def read_sysfs(node, default="N/A"):
    path = os.path.join(SYSFS_DIR, node)
    try:
        with open(path, "r") as f:
            return f.read().strip()
    except Exception:
        return default

def write_sysfs(node, value):
    path = os.path.join(SYSFS_DIR, node)
    try:
        with open(path, "w") as f:
            f.write(str(value).strip())
        return True, "OK"
    except Exception as e:
        return False, str(e)

def apply_config_to_hardware(cfg):
    """Restore saved profile & RGB settings to hardware on boot"""
    if not os.path.isdir(SYSFS_DIR):
        print(f"Bekleniyor: {SYSFS_DIR} hazır değil...")
        return

    print("Kayıtlı ayarlar donanıma uygulanıyor...")
    
    # 1. Power Profile
    mode = cfg.get("gaming_mode", "balanced")
    write_sysfs("gaming_mode", mode)

    # 2. RGB Mode, Speed, Brightness
    rgb_mode = cfg.get("rgb_mode", "static")
    brightness = cfg.get("rgb_brightness", 100)
    speed = cfg.get("rgb_speed", 3)

    write_sysfs("rgb_mode", rgb_mode)
    write_sysfs("rgb_brightness", brightness)
    write_sysfs("rgb_speed", speed)

    # 3. Zone Colors
    if rgb_mode == "static":
        write_sysfs("rgb_zone1", cfg.get("zone1", "FF0055"))
        write_sysfs("rgb_zone2", cfg.get("zone2", "00FFFF"))
        write_sysfs("rgb_zone3", cfg.get("zone3", "8800FF"))
        write_sysfs("rgb_zone4", cfg.get("zone4", "FFE600"))

    print("Donanım ayarları başarıyla yüklendi.")

def get_system_status():
    return {
        "cpu_fan_rpm": int(read_sysfs("cpu_fan_rpm", 0)),
        "gpu_fan_rpm": int(read_sysfs("gpu_fan_rpm", 0)),
        "cpu_temp": int(read_sysfs("cpu_temp", 0)),
        "gpu_temp": int(read_sysfs("gpu_temp", 0)),
        "gaming_mode": read_sysfs("gaming_mode", "balanced"),
        "turbo_mode": int(read_sysfs("turbo_mode", 0)),
        "rgb_mode": read_sysfs("rgb_mode", "static"),
        "rgb_brightness": int(read_sysfs("rgb_brightness", 100)),
        "rgb_speed": int(read_sysfs("rgb_speed", 3)),
        "zone1": read_sysfs("rgb_zone1", "FF0055"),
        "zone2": read_sysfs("rgb_zone2", "00FFFF"),
        "zone3": read_sysfs("rgb_zone3", "8800FF"),
        "zone4": read_sysfs("rgb_zone4", "FFE600"),
    }

class NitroHTTPHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        directory = os.path.join(os.path.dirname(os.path.abspath(__file__)), "web")
        super().__init__(*args, directory=directory, **kwargs)

    def log_message(self, format, *args):
        # Suppress routine GET logging for cleaner systemd journal
        if "/api/status" in args[0]:
            return
        super().log_message(format, *args)

    def do_GET(self):
        parsed = urlparse(self.path)
        if parsed.path == "/api/status":
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            status = get_system_status()
            self.wfile.write(json.dumps(status).encode("utf-8"))
            return
        
        return super().do_GET()

    def do_POST(self):
        parsed = urlparse(self.path)
        content_len = int(self.headers.get("Content-Length", 0))
        post_data = self.rfile.read(content_len)
        try:
            payload = json.loads(post_data.decode("utf-8"))
        except Exception:
            payload = {}

        cfg = ensure_config()

        if parsed.path == "/api/power":
            mode = payload.get("mode", "balanced")
            success, msg = write_sysfs("gaming_mode", mode)
            if success:
                cfg["gaming_mode"] = mode
                save_config(cfg)

            self.send_response(200 if success else 400)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(json.dumps({"success": success, "message": msg, "status": get_system_status()}).encode("utf-8"))
            return

        elif parsed.path == "/api/rgb":
            zone = payload.get("zone")
            color = payload.get("color")
            mode = payload.get("mode")
            brightness = payload.get("brightness")
            speed = payload.get("speed")
            
            if color:
                if color.startswith("#"):
                    color = color[1:]
                if zone == "all":
                    write_sysfs("rgb_all", color)
                    cfg["zone1"] = color
                    cfg["zone2"] = color
                    cfg["zone3"] = color
                    cfg["zone4"] = color
                elif zone in [1, 2, 3, 4, "1", "2", "3", "4"]:
                    write_sysfs(f"rgb_zone{zone}", color)
                    cfg[f"zone{zone}"] = color
            
            if mode:
                write_sysfs("rgb_mode", mode)
                cfg["rgb_mode"] = mode
            if brightness is not None:
                write_sysfs("rgb_brightness", brightness)
                cfg["rgb_brightness"] = brightness
            if speed is not None:
                write_sysfs("rgb_speed", speed)
                cfg["rgb_speed"] = speed

            save_config(cfg)

            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.end_headers()
            self.wfile.write(json.dumps({"success": True, "status": get_system_status()}).encode("utf-8"))
            return

        self.send_response(404)
        self.end_headers()

def main():
    # Wait for sysfs if boot up
    for _ in range(10):
        if os.path.isdir(SYSFS_DIR):
            break
        time.sleep(0.5)

    cfg = ensure_config()
    apply_config_to_hardware(cfg)

    server = HTTPServer((HOST, PORT), NitroHTTPHandler)
    url = f"http://{HOST}:{PORT}/"
    print(f"==================================================")
    print(f"  Acer NitroSense Servisi Çalışıyor")
    print(f"  Web Portu: {url}")
    print(f"==================================================")

    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nServis durduruldu.")
        server.server_close()

if __name__ == "__main__":
    main()
