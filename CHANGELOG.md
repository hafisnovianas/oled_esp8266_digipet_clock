# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added
- Dukungan **buzzer aktif non-blocking** pada pin `D7` (GPIO 13) dengan opsi `BUZZER_ACTIVE_LEVEL` (`HIGH` default, bisa diubah ke `LOW` untuk modul *active-low*).
- Pola *bip* V-Pet untuk klik tombol fisik `FLASH`, makan/obati (`feedPet`), main/latih (`playPet`), toggle Cryo-Stasis (`toggleCryo`), menetas/evolusi/reinkarnasi (`spawnEgg`, `checkEvolution`), peringatan 1x lapar `< 25%` & sakit (`pet.sick`), serta suara saat mati.
- **Chime per jam** (`:00`) ala jam digital yang otomatis berhenti selama jam hening malam (`22:00–06:00`).
- Kontrol Web Dashboard tab `OLED & SYS`: tombol **`SUARA: ON/OFF`**, **`CHIME: ON/OFF`**, dan **`TES`** (`/beep`), ditambah field `snd` dan `chm` pada endpoint `/state`.
- Persistensi pengaturan `soundEnabled` dan `hourlyChime` di LittleFS (`CFG_MAGIC` `DGC6`) dengan migrasi otomatis dari `DGC5` (`ConfigDataOld`) agar lokasi BMKG, nama daerah, kontras, data Pet, dan Digi-Dex tidak ikut ter-reset.
- Dukungan **OTA update via Wi-Fi (`ArduinoOTA`)** dengan hostname `deskpet` dan proteksi password `OTA_PASS` dari `secrets.h` (hanya aktif saat mode station, otomatis `buzStop()` + `savePetToFS()` sebelum flash, serta progress bar di OLED), plus placeholder `OTA_PASS` di `secrets.example.h`.

### Changed
- Interval auto-update cuaca BMKG (`WEATHER_INTERVAL_MS`) diperpendek dari `30` menit (`1800000UL`) menjadi `15` menit (`900000UL`) agar revisi data dari BMKG lebih cepat tertangkap.
- Dokumentasi `README.md` disinkronkan dengan buzzer aktif `D7`, chime per jam, kontrol web (`SUARA`/`CHIME`/`TES`), `ArduinoOTA` (`OTA_PASS`), dan partisi `4MB (FS:2MB OTA:~1019KB)`.

### Fixed
- Komentar panduan `Flash Size` di header `oled_esp8266_digipet_clock.ino` diperbaiki dari `4MB (FS:1MB OTA:~1019KB)` ke `4MB (FS:2MB OTA:~1019KB)` agar sesuai dengan default partisi `nodemcuv2` (`4M2M`) dan mencegah pergeseran alamat LittleFS saat upload.
