#pragma once

// Salin file ini menjadi "secrets.h" lalu sesuaikan dengan Wi-Fi & lokasi Anda
const char* WIFI_SSID = "NAMA_WIFI";
const char* WIFI_PASS = "PASSWORD_WIFI";

// Lokasi cuaca default BMKG (kode ADM4 kelurahan/desa, format XX.XX.XX.XXXX)
#define DEFAULT_ADM4     "31.71.03.1001"
#define DEFAULT_LOC_NAME "KEMAYORAN"

// Password update firmware via Wi-Fi (ArduinoOTA)
const char* OTA_PASS = "GANTI_PASSWORD_OTA";
