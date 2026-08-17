#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Acer Nitro 16 (AN16-51) Linux Uninstaller
#

set -e

MODULE_NAME="acer-nitro16-wmi"
MODULE_VER="1.0.0"
DKMS_DIR="/usr/src/${MODULE_NAME}-${MODULE_VER}"
INSTALL_DIR="/opt/nitrosense"

if [[ $EUID -ne 0 ]]; then
    echo "HATA: Bu işlemi sudo ile çalıştırmalısınız!"
    exit 1
fi

echo "Acer Nitro 16 modülü ve NitroSense kaldırılıyor..."

# Stop and remove service
systemctl disable --now nitrosense.service 2>/dev/null || true
rm -f /etc/systemd/system/nitrosense.service
rm -f /etc/systemd/system/*.target.wants/nitrosense.service 2>/dev/null || true
systemctl daemon-reload

modprobe -r acer_nitro16_wmi 2>/dev/null || true
dkms remove -m "${MODULE_NAME}" -v "${MODULE_VER}" --all 2>/dev/null || true
rm -rf "${DKMS_DIR}"
rm -rf "${INSTALL_DIR}"
rm -rf /etc/nitrosense
rm -f /etc/modules-load.d/acer-nitro16-wmi.conf
rm -f /etc/modules-load.d/i2c-dev.conf
rm -f /usr/local/bin/nitrosense
rm -f /usr/local/bin/nitrosense-gui
rm -f /usr/share/applications/nitrosense.desktop
rm -f /home/*/.local/share/applications/nitrosense.desktop 2>/dev/null || true

echo "Kaldırma işlemi başarıyla ve sıfır kalıntıyla tamamlandı."
