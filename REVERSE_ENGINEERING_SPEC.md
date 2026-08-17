# Acer Nitro 16 (AN16-51) ACPI/WMI & Embedded Controller Reverse Engineering Specification

Bu belge, **Acer Nitro 16 (AN16-51)** model dizüstü bilgisayarın donanım denetimi (Güç Modları, Fan Hızları, Sensörler, Fiziksel Tuşlar ve 4-Bölge Klavye RGB Aydınlatması) için ACPI DSDT/SSDT tabloları ve WMI metodlarından tersine mühendislikle elde edilen tüm teknik detayları ve protokol haritasını içerir.

Gelecekte herhangi bir yapay zekanın veya geliştiricinin sıfırdan sürücü yazabilmesi için gereken tüm bayt dizilimleri, GUID'ler, metod numaraları ve parametre yapıları aşağıda belgelenmiştir.

---

## 1. Donanım ve ACPI/WMI Cihaz Bilgisi

- **Hedef Cihaz:** Acer Nitro 16 (Model: AN16-51)
- **ACPI Cihazı:** `\_SB.PC00.WMID` (veya `\_SB.WMID`)
- **ACPI Tabloları:** `DSDT.dsl` (Embedded Controller `EC0`), `SSDT10.dsl` (`WMID` ve `WMBH` metodları).
- **Embedded Controller:** `\_SB.PC00.LPCB.EC0` (EC Register Offsetleri: `CPUF @ 0x5C`, `GPUF @ 0x6A`, `CTMP @ 0x58`, `GTMP @ 0x59`).

---

## 2. WMI GUID Haritası

| GUID | ACPI Metodu | Açıklama |
| :--- | :--- | :--- |
| `7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56` | `WMBH` | **Acer Gaming WMI Ana Arabirimi** (Güç modları, Fan sensörleri, RGB kontrolleri). |
| `676AA15E-6A47-4D9F-A2CC-1E6D18D14026` | `_WED` | **Standart Hotkey ACPI Event GUID** (Notify olayları). |
| `A9D77EF6-55E0-4706-B139-96ACE13F2269` | `_WED` | **Gaming Hotkey Event GUID** (Fiziksel Turbo/Mode tuşu bildirimi). |

---

## 3. Güç Profilleri ve Fan Modları (`WMBH` Method ID: `0x16`)

Güç ve fan modunu ayarlamak için `7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56` GUID'i üzerinden **Method ID `0x16` (22)** çağrılır.

### Girdi Paketi Formatı (4 Bytes Buffer):
```c
u8 in_buf[4] = { 0x0B, mode_id, 0x00, 0x00 };
```

### Mod Değerleri Tablosu:
| Mod Adı | `mode_id` Değeri (Hex) | `platform_profile` Karşılığı | Fan & Güç Davranışı |
| :--- | :--- | :--- | :--- |
| **Quiet** | `0x00` | `PLATFORM_PROFILE_QUIET` | Düşük fan devri, sessiz çalışma, düşük TDP. |
| **Balanced** | `0x01` | `PLATFORM_PROFILE_BALANCED` | Standart dinamik fan ve güç dengesi. |
| **Performance** | `0x04` | `PLATFORM_PROFILE_PERFORMANCE` | Yüksek CPU/GPU güç limiti, hızlandırılmış fanlar. |
| **Turbo** | `0x05` (veya `0x06`) | `PLATFORM_PROFILE_MAX_POWER` | Maksimum fan devri (Max RPM) ve tam güç. |

---

## 4. Canlı Sensör Telemetrisi (`WMBH` Method ID: `0x05` / `GGSI`)

Fan hızlarını (RPM) ve sıcaklıkları (°C) okumak için **Method ID `0x05`** kullanılır.

### Girdi Paketi Formatı (4 Bytes Buffer):
```c
u8 in_buf[4] = { 0x01, sensor_type, 0x00, 0x00 };
```

### Sensör Türleri (`sensor_type`):
| Sensör Türü | `sensor_type` Değeri | Açıklama |
| :--- | :--- | :--- |
| **CPU Sıcaklığı** | `0x01` | Çekirdek sıcaklığı (°C cinsinden tam sayı). |
| **CPU Fan RPM** | `0x02` | CPU Fan devir hızı (RPM cinsinden 16-bit tamsayı). |
| **GPU Fan RPM** | `0x06` | GPU Fan devir hızı (RPM cinsinden 16-bit tamsayı). |
| **GPU Sıcaklığı** | `0x0A` | GPU Sıcaklığı (°C cinsinden tam sayı). |

### Çıktı Paketi Okuma:
Dönen buffer'dan değer şu şekilde hesaplanır:
```c
u16 val = (u16)out_buf[1] | ((u16)out_buf[2] << 8);
```

---

## 5. 4-Bölge Klavye RGB Aydınlatma Protokolü

Acer Nitro 16 klavyesinde 4 donanımsal bölge bulunur:
- **Bölge 1:** Sol / WASD
- **Bölge 2:** Orta Sol
- **Bölge 3:** Orta Sağ
- **Bölge 4:** Numpad / Sağ

### A. Bölge Etkinleştirme (`WMBH` Method ID: `0x02`)
Tüm bölgeleri donanımsal olarak aktif etmek için çağrılır:
```c
u64 enable_val = 8ULL | (15ULL << 40);
wmi_evaluate_method(ACER_GAMING_WMI_GUID, 0, 2, &in_enable, NULL);
```

### B. Statik Bölge Renkleri (`WMBH` Method ID: `0x06`)
Her bölgeye bağımsız renk vermek için 4 baytlık paket gönderilir.

**ÖNEMLİ KRİTİK BİLGİ (Zone Bitmask):**
Bölge numarası düz 1, 2, 3, 4 DEĞİLDİR; **Bitmask (`1 << (zone - 1)`)** formatındadır!

```c
struct led_zone_set_param {
    u8 zone_bitmask; // 0x01 (Zone 1), 0x02 (Zone 2), 0x04 (Zone 3), 0x08 (Zone 4)
    u8 red;          // 0 - 255
    u8 green;        // 0 - 255
    u8 blue;         // 0 - 255
} __packed;
```

Static renk yazıldıktan sonra modun static'te kalması için Method 20 üzerinden `payload[0]=0, payload[2]=brightness, payload[9]=1` gönderilir.

### C. Dinamik Animasyon Efektleri (`WMBH` Method ID: `20` / `0x14`)
Animasyonlar 16-byte'lık bir yapı ile Method 20'ye gönderilir:

```c
u8 payload[16] = { 0 };
payload[0] = mode;        // 0=Static, 1=Breathing, 2=Neon, 3=Wave, 4=Shifting, 5=Zoom
payload[1] = speed;       // 1 - 9 (Standart: 3-5)
payload[2] = brightness;  // 0 - 100
payload[3] = (mode == 3) ? 8 : 0; // Wave modu için mutlaka 8 olmalıdır!
payload[4] = direction;   // 1 = Sağdan Sola, 2 = Soldan Sağa
payload[5] = red;         // Temel Renk Kırmızı (0-255)
payload[6] = green;       // Temel Renk Yeşil (0-255)
payload[7] = blue;        // Temel Renk Mavi (0-255)
payload[9] = 1;           // Donanım Enable Bayrağı (Mutlaka 1 olmalıdır!)
```

---

## 6. Gelecekte Eklenebilecek Genişletmeler ve Donanım Haritası

Sürücünün modüler yapısı sayesinde aşağıdaki resmi NitroSense özellikleri ileride ihtiyaç duyulduğunda kolayca eklenebilir:

### A. ⏱️ Klavye Işık Zaman Aşımı (Backlight Timeout / Auto-Sleep)
- **Açıklama:** Klavyeye 30 saniye dokunulmadığında ışıkları kapatma veya sürekli açık tutma seçeneği.
- **WMI / EC Metodu:** `WMBH` Method ID `0x16` sub-command `0x05` (0x01 = 30sn sonra kapat, 0x00 = Sürekli açık).
- **Sysfs Önerisi:** `/sys/devices/platform/acer_nitro16_wmi/rgb_timeout`

### B. ⚡ LCD Overdrive (3ms Panel Tepki Süresi)
- **Açıklama:** Oyunlarda ghosting'i azaltan 3ms LCD Overdrive modu.
- **WMI Metodu:** `WMBH` Method ID `0x16` sub-command `0x08` (`1` = Açık, `0` = Kapalı).
- **Sysfs Önerisi:** `/sys/devices/platform/acer_nitro16_wmi/lcd_overdrive`

### C. 🔒 Windows (Super) Tuşu Kilidi (Win-Key Gaming Lock)
- **Açıklama:** Oyun oynarken yanlışlıkla menü açılmasını önlemek için Windows tuşunu donanımsal olarak kilitleme.
- **WMI / EC Metodu:** `WMBH` Method ID `0x16` sub-command `0x03` veya `\_SB.PC00.LPCB.EC0.WMSK` (`1` = Kilitli, `0` = Normal).
- **Sysfs Önerisi:** `/sys/devices/platform/acer_nitro16_wmi/win_key_lock`

### D. 🎛️ Özel / Manuel Fan Hızı Kontrolü (Custom Fan Speed)
- **Açıklama:** Fan devirlerini Auto veya Max dışında manuel bir yüzdeye (%0-%100) sabitleme.
- **WMI Metodu:** `WMBH` Method ID `0x0E` (14 decimal: `SET_GAMING_FAN_BEHAVIOR`).
- **EC Register:** `\_SB.PC00.LPCB.EC0` altında `CPUF @ 0x5C` ve `GPUF @ 0x6A`.
- **Sysfs Önerisi:** `/sys/devices/platform/acer_nitro16_wmi/fan_speed_manual`

### E. 🔌 Bilgisayar Kapalıyken USB'den Şarj Etme (Power-off USB Charging)
- **Açıklama:** Laptop tamamen kapalıyken USB portundan telefon şarj etme yeteneği.
- **EC Register:** `\_SB.PC00.LPCB.EC0.UPCE` (`1` = Açık, `0` = Kapalı).
- **Sysfs Önerisi:** `/sys/devices/platform/acer_nitro16_wmi/usb_poweroff_charging`

### F. 🔋 %80 Pil Sağlığı / Şarj Limiti (Battery Charge Limit / Care Mode)
- **Açıklama:** Pili %80'de durdurarak batarya kimyasal ömrünü uzatan donanımsal şarj kontrolcüsü.
- **WMI / EC Metodu:** `\_SB.PC00.LPCB.EC0.CHGL` / `BCLM` register'ı veya `WMBH Method 0x16` sub-command `0x07`.
- **Sysfs Önerisi:** `/sys/class/power_supply/BAT0/charge_control_limit_max`

---

## 8. Linux Kernel API Entegrasyon Kuralları

- **Kernel 6.13+ / 7.x:** `platform_profile_register(dev, name, drvdata, ops)` 4 parametreli yeni API kullanılır.
- **HWMON:** `hwmon_device_register_with_info` ile Fan 1/2 RPM ve Temp 1/2 bağlanır.
- **Input Hotkey:** `wmi_install_notify_handler` ile fiziksel tuş `KEY_PROG1` olarak input alt sistemine aktarılır.
- **4-Mod Tuş Döngüsü:** Çekirdeğin varsayılan `platform_profile_cycle()` fonksiyonu Turbo (`max-power`) modunu atladığı için, sürücü kendi içinde `Quiet` -> `Balanced` -> `Performance` -> `Turbo` -> `Quiet` sıralamasını doğrudan yönetir.
