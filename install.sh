#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Acer Nitro 16 (AN16-51) Universal Linux Installer
# Compatible with Fedora, Arch Linux, Ubuntu, Debian, openSUSE, etc.
#

set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
MODULE_NAME="acer-nitro16-wmi"
MODULE_VER="1.0.0"
DKMS_DIR="/usr/src/${MODULE_NAME}-${MODULE_VER}"
INSTALL_DIR="/opt/nitrosense"

echo "=========================================================="
echo "  Acer Nitro 16 (AN16-51) Linux Kurulum Sihirbazı"
echo "=========================================================="

# Root check
if [[ $EUID -ne 0 ]]; then
    echo "HATA: Bu kurulumu sudo ile çalıştırmalısınız!"
    echo "Örnek: sudo ./install.sh"
    exit 1
fi

echo "[1/5] Gerekli bağımlılıklar kontrol ediliyor..."
if command -v dnf &>/dev/null; then
    echo "-> Fedora / RHEL tabanlı sistem tespit edildi."
    dnf install -y kernel-devel kernel-headers dkms make gcc python3 xdg-utils || true
elif command -v pacman &>/dev/null; then
    echo "-> Arch Linux tabanlı sistem tespit edildi."
    pacman -S --needed --noconfirm base-devel linux-headers dkms make gcc python xdg-utils || true
elif command -v apt-get &>/dev/null; then
    echo "-> Debian / Ubuntu tabanlı sistem tespit edildi."
    apt-get update -y && apt-get install -y build-essential linux-headers-$(uname -r) dkms python3 xdg-utils || true
fi

echo "[2/5] DKMS çekirdek modülü kuruluyor..."
# Remove old module if exists
dkms remove -m "${MODULE_NAME}" -v "${MODULE_VER}" --all 2>/dev/null || true
rm -rf "${DKMS_DIR}"
mkdir -p "${DKMS_DIR}"

# Copy module files
cp "${SCRIPT_DIR}/module/acer_nitro16_wmi.c" "${DKMS_DIR}/"
cp "${SCRIPT_DIR}/module/Makefile" "${DKMS_DIR}/"
cp "${SCRIPT_DIR}/module/dkms.conf" "${DKMS_DIR}/"

dkms add -m "${MODULE_NAME}" -v "${MODULE_VER}"
dkms build -m "${MODULE_NAME}" -v "${MODULE_VER}"
dkms install -m "${MODULE_NAME}" -v "${MODULE_VER}"

echo "[3/5] Modül ve Açılış Ayarları Yapılıyor..."
echo "acer_nitro16_wmi" > /etc/modules-load.d/acer-nitro16-wmi.conf
rm -f /etc/modules-load.d/i2c-dev.conf

# Reload module now
modprobe -r acer_nitro16_wmi 2>/dev/null || true
modprobe acer_nitro16_wmi

echo "[4/5] NitroSense Uygulaması ve Sistem Servisi Kuruluyor..."
rm -rf "${INSTALL_DIR}"
mkdir -p "${INSTALL_DIR}"
cp -r "${SCRIPT_DIR}/gui" "${INSTALL_DIR}/"

# Binaries
rm -f /usr/local/bin/nitrosense /usr/local/bin/nitrosense-gui
cp "${SCRIPT_DIR}/nitrosense" /usr/local/bin/nitrosense
chmod +x /usr/local/bin/nitrosense

cp "${SCRIPT_DIR}/nitrosense-gui" /usr/local/bin/nitrosense-gui
chmod +x /usr/local/bin/nitrosense-gui

# Desktop shortcut (KRunner / Application Menu)
mkdir -p /usr/share/applications
cp "${SCRIPT_DIR}/nitrosense.desktop" /usr/share/applications/
chmod 644 /usr/share/applications/nitrosense.desktop

# Systemd Service
cat << 'EOF' > /etc/systemd/system/nitrosense.service
[Unit]
Description=Acer Nitro 16 (AN16-51) NitroSense & RGB Hardware Service
After=systemd-modules-load.service local-fs.target
Before=display-manager.service sddm.service gdm.service lightdm.service
Wants=systemd-modules-load.service

[Service]
Type=simple
ExecStart=/usr/bin/python3 /opt/nitrosense/gui/app.py
Restart=always
RestartSec=3
User=root

[Install]
WantedBy=multi-user.target basic.target
EOF

echo "[5/5] NitroSense Arka Plan Servisi Başlatılıyor..."
systemctl daemon-reload
systemctl enable --now nitrosense.service

echo "=========================================================="
echo "  KURULUM BAŞARIYLA TAMAMLANDI!"
echo "=========================================================="
echo "-> Ayarlarınız sistem açılışında otomatik geri yüklenecektir."
echo "-> KRunner veya Menüden 'NitroSense' yazarak arayüze erişebilirsiniz."
echo "-> Bu kaynak klasörünü artık güvenle silebilirsiniz."
echo "=========================================================="
