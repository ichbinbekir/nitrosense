# Acer Nitro 16 (AN16-51) Linux Sürücü ve NitroSense Kontrol Merkezi

![Acer NitroSense Linux Control Center](screenshot.png)

Bu proje, **Acer Nitro 16 (AN16-51)** model dizüstü bilgisayarlar için özel olarak tersine mühendislikle geliştirilmiş, hafif, kalıcı ve tam bağımsız bir Linux çekirdek modülü (DKMS) ve NitroSense kontrol servisidir.

---

## ⚡ Temel Özellikler

1. **Güç ve Fan Profilleri:** 
   - 🍃 `Quiet` (Sessiz)
   - ⚖️ `Balanced` (Dengeli)
   - ⚡ `Performance` (Performans)
   - 🔥 `Turbo` (Maksimum Fan & Güç)
   - *Fiziksel klavye Turbo tuşuna her basıldığında bu 4 mod sırayla eksiksiz döner.*

2. **Canlı Sensör Telemetrisi:** 
   - Linux `hwmon` sensörleri üzerinden anlık CPU Fan RPM, GPU Fan RPM, CPU Sıcaklığı ve GPU Sıcaklığı takibi.

3. **4-Bölge RGB Klavye Aydınlatması:** 
   - Statik 4 bölge bağımsız renk seçimi (WASD/Sol, Orta-Sol, Orta-Sağ, Numpad).
   - Animasyon modları: `Wave` (Gökkuşağı Dalgası), `Neon` (Renk Döngüsü), `Breathing` (Nefes Alma), `Shifting` (Kayma), `Zoom`.

4. **Kalıcı Yapılandırma (Boot Persistence):**
   - Bilgisayarı her açtığınızda veya yeniden başlattığınızda son seçtiğiniz RGB rengi, parlaklığı ve güç modu otomatik olarak donanıma geri yüklenir (`/etc/nitrosense/config.json`).

5. **Sistem Servisi (systemd daemon):**
   - Arka planda `%0.00 CPU` yüküyle çalışan `nitrosense.service`.
   - KRunner ve Uygulama Menüsü (`nitrosense.desktop`) ile tam entegre.

---

## 🗺️ Gelecek Yol Haritası (Genişletmeler)

Sürücü ve şartnamemize teknik detayları kaydedilen ve ileride eklenebilecek ek donanım özellikleri:
- **Klavye Zaman Aşımı (Backlight Sleep):** 30 saniye sonra klavye ışıklarını kapatma / sürekli açık bırakma.
- **3ms LCD Overdrive:** Oyunlarda panel hareket bulanıklığını (ghosting) önleme.
- **Windows Tuşu Kilidi (Gaming Lock):** Oyun oynarken Win tuşunu devre dışı bırakma.
- **Özel / Manuel Fan Hızı:** Fan devirlerini manuel bir yüzdeye sabitleme.
- **Bilgisayar Kapalıyken USB Şarjı:** Laptop kapalıyken Type-A portundan telefon şarj etme.

---

## 📦 Kurulum (Fedora, Arch Linux, Ubuntu, Debian vb.)

Projeyi klonlayıp veya indirip sadece tek bir komut çalıştırmanız yeterlidir:

```bash
sudo ./install.sh
```

### Kurulum Neler Yapar?
- Dağıtımınızı (`dnf`, `pacman`, `apt`) otomatik algılar ve gerekli çekirdek araçlarını (`dkms`, `kernel-headers`, `gcc`) kurar.
- Çekirdek modülünü derleyip DKMS'e kaydeder *(Çekirdek güncellense bile sistem açılışında otomatik derlenir)*.
- Uygulama dosyalarını `/opt/nitrosense/` altına, komutları `/usr/local/bin/` altına kopyalar.
- KRunner / Menü kısayolunu `/usr/share/applications/` altına ekler.
- `nitrosense.service` arka plan servisini başlatır ve açılışa ekler.
- **Kurulum tamamlandıktan sonra indirdiğiniz bu kaynak klasörünü güvenle silebilirsiniz!**

---

## 🚀 Kullanım

### 1. Grafiksel Kullanıcı Arayüzü (GUI)
- **KRunner / Uygulama Menüsü:** `Alt + Space` veya `Super` tuşuna basıp **NitroSense** yazmanız yeterlidir.
- **Terminalden:**
  ```bash
  nitrosense ui
  # veya
  nitrosense-gui
  ```

### 2. Terminal (CLI) Komutları

```bash
# Sistem ve sensör durumunu canlı gör:
nitrosense status

# Sensörleri canlı izle (Watch Mode):
nitrosense watch

# Güç ve Fan Modu Değiştir:
nitrosense quiet          # Sessiz Mod
nitrosense balanced       # Dengeli Mod
nitrosense performance    # Performans Modu
nitrosense turbo          # Turbo (Maksimum Fan & Güç)

# Klavye RGB Kontrolü:
nitrosense rgb wave       # Gökkuşağı dalga animasyonu
nitrosense rgb neon       # Neon renk döngüsü
nitrosense rgb breath     # Nefes alma efekti
nitrosense rgb cyber      # Cyberpunk neon teması
nitrosense rgb red        # Tüm klavyeyi kırmızı yap
nitrosense rgb cyan       # Tüm klavyeyi turkuaz yap
nitrosense rgb zone 3 FF0000 # Bölge 3'ü (Orta Sağ) kırmızı yap
nitrosense rgb brightness 80 # Parlaklığı %80 yap
```

---

## 🗑️ Kaldırma (Sıfır Kalıntı)

Sistemi tertemiz eski haline döndürmek için:

```bash
sudo ./uninstall.sh
```
*(Bu komut servisi durdurur, DKMS modülünü, config dosyalarını, kısayolları ve tüm ikili dosyaları arkasında en ufak bir artık bırakmadan tamamen temizler.)*
