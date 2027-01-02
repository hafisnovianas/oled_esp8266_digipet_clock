# DigiPet Clock (ESP8266 + OLED 0.96")

Jam meja pintar berbasis **NodeMCU ESP8266** dengan layar **OLED 0.96" I2C (128×64)** yang menggabungkan jam digital NTP (WIB), virtual pet evolusi bercabang siklus 1 tahun, dan prakiraan cuaca publik **BMKG** — lengkap dengan dashboard web lokal untuk kontrol dari HP.

## Fitur Utama

- **3 Halaman OLED**
  - **Halaman 0 (Jam):** Waktu NTP WIB, tanggal, bar sinyal Wi-Fi, detik sejajar, dan progress bar 60 detik.
  - **Halaman 1 (DigiPet):** 19 bentuk pixel-art, 3 jalur evolusi (`Vaccine`, `Data`, `Virus`) + bentuk rahasia `OmegaCrown`, siklus 365 hari dengan reinkarnasi `RoyalEgg`, mode `Cryo-Stasis`, fase sakit 24 jam, dan animasi cuaca (hujan/panas).
  - **Halaman 2 (Cuaca BMKG):** Nama daerah, kelembapan (%), ikon cuaca besar, suhu (°C), dan teks kondisi singkat (`CERAH`, `BERAWAN`, `HUJAN RGN`, dll.) dari endpoint publik `https://www.bmkg.go.id/publik/cuaca/{adm4}` (auto-update tiap 15 menit) menggunakan *streaming parser* hemat RAM.
- **Buzzer Aktif & Chime Per Jam (Opsional):** Bip non-blocking pada pin `D7` (GPIO 13) untuk tombol, aksi/status pet, dan chime tiap jam `:00` (otomatis hening jam `22:00–06:00`).
- **Update Firmware OTA (`ArduinoOTA`):** Update sketch lewat Wi-Fi (hostname `deskpet`) dengan proteksi password `OTA_PASS` dari `secrets.h`.
- **Dashboard Web Lokal (`http://deskpet.local`)**
  - Kontrol pet: kasih makan/obati, latih/main, dan `Cryo-Stasis` (pause).
  - **Digi-Dex** 19 bentuk, 8 lencana pencapaian, Hall of Fame, dan preview 8 detik ke layar OLED.
  - Pengaturan OLED & suara: pindah halaman, auto-slide, dim malam, kontras, `SUARA`, `CHIME`, dan `TES`.
  - Pengaturan lokasi cuaca berbasis kode wilayah **ADM4 BMKG** (deteksi nama desa otomatis via browser atau edit manual).
  - Backup & restore progres dengan kode `DP3-...` (tersimpan permanen di `LittleFS`).
- **Hotspot Cadangan (AP Mode):** Jika Wi-Fi rumah tidak tersambung dalam 12 detik, board membuka AP `DigiPet-8266` (password default `12345678`).

## Wiring

NodeMCU ESP8266 Amica → OLED 0.96" I2C (`0x3C`):

| OLED / Buzzer | NodeMCU |
|---|---|
| `VCC` (OLED) | `3V3` |
| `GND` (OLED) | `GND` |
| `SCL` (OLED) | `D1` (GPIO 5) |
| `SDA` (OLED) | `D2` (GPIO 4) |
| `+` (Buzzer aktif, opsional) | `D7` (GPIO 13) |
| `-` (Buzzer aktif, opsional) | `GND` |

*(Jika memakai modul buzzer active-low, ubah `BUZZER_ACTIVE_LEVEL` di `.ino` menjadi `LOW`.)*

## Library & Pengaturan Arduino IDE

- **Board Package:** ESP8266 (sudah termasuk `ESP8266WiFi`, `WiFiClientSecureBearSSL`, `ESP8266HTTPClient`, `ESP8266WebServer`, `ESP8266mDNS`, `ArduinoOTA`, `LittleFS`, `Wire`).
- **Library Manager:**
  - `Adafruit GFX Library`
  - `Adafruit SSD1306`
- **Pengaturan Board:**
  - Board: `NodeMCU 1.0 (ESP-12E Module)`
  - Flash Size: `4MB (FS:2MB OTA:~1019KB)` (default partisi `4M2M` agar data `LittleFS` tidak bergeser)
  - Erase Flash: `Only Sketch` (agar progres pet & Digi-Dex tidak terhapus saat update)

## Instalasi & Konfigurasi

1. Salin `secrets.example.h` menjadi `secrets.h` di folder yang sama dengan `oled_esp8266_digipet_clock.ino`.
2. Edit `secrets.h` dengan Wi-Fi, kode wilayah **ADM4** BMKG, dan password OTA Anda:
   ```cpp
   const char* WIFI_SSID = "NAMA_WIFI";
   const char* WIFI_PASS = "PASSWORD_WIFI";

   #define DEFAULT_ADM4     "31.71.03.1001" // Contoh: Kel. Kemayoran
   #define DEFAULT_LOC_NAME "KEMAYORAN"

   const char* OTA_PASS = "GANTI_PASSWORD_OTA";
   ```
   *(Kode `adm4` format `XX.XX.XX.XXXX` mengacu pada kode kelurahan/desa Kemendagri — dapat dicari di situs direktori kode wilayah seperti `kodewilayah.web.id`.)*
3. Buka `oled_esp8266_digipet_clock.ino` di Arduino IDE, lalu **Compile & Upload** (pertama kali via USB, selanjutnya bisa lewat **Network Port `deskpet`** dengan password `OTA_PASS`).
4. Lihat alamat IP di splash OLED (atau buka `http://deskpet.local`) dari HP/laptop di jaringan Wi-Fi yang sama.

## Kontrol Tombol Fisik (`FLASH` / GPIO 0 / D3)

| Aksi | Fungsi |
|---|---|
| Tekan singkat (`< 0.8s`) | Pindah halaman OLED (`0 → 1 → 2`) |
| Tahan `1` detik | Kasih makan / obati langsung |
| Tahan `3` detik (saat pet mati) | Tetaskan Digitama baru |

## Catatan Keamanan

- `secrets.h` dan `*.bkp` sudah diabaikan lewat `.gitignore` — jangan pernah meng-commit kredensial Wi-Fi atau lokasi pribadi.
- Koneksi HTTPS ke BMKG memakai `setInsecure()` (umum pada ESP8266 karena keterbatasan RAM/pembaruan sertifikat root CA).
- Dashboard web lokal tidak memakai login; gunakan hanya di jaringan Wi-Fi lokal rumah (jangan di-port-forward ke internet).
