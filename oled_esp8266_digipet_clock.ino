/*
 * ============================================================================
 * DIGIPET CLOCK (ESP8266 NodeMCU Amica) — Siklus 1 Tahun + 3 Halaman OLED
 * Jam Meja Pintar + V-Pet Evolusi Bercabang (19 Bentuk) + Cuaca Minimalis
 * NodeMCU v2 ESP8266 Amica (CP2102) + OLED 0.96" I2C (Kuning-Biru 128x64)
 * ============================================================================
 * 3 Halaman Utama (ganti lewat tombol FLASH di NodeMCU atau Web HP):
 * - Halaman 0: Jam Digital NTP (WIB) bersih + Bar Sinyal Wi-Fi di pojok kanan
 *              atas + Detik sejajar + Progress Bar 60 detik
 * - Halaman 1: DigiPet 1 Tahun (19 bentuk pixel-art, 3 jalur Vaccine/Data/Virus
 *              + bentuk rahasia OmegaCrown, Reinkarnasi Digitama di hari ke-365)
 * - Halaman 2: Cuaca BMKG Minimalis & Lega (Nama Daerah + Tetes Kelembapan %
 *              di atas; Ikon Cuaca Besar + Suhu Besar °C + Kondisi Singkat)
 *
 * Fitur Dashboard Web HP (http://deskpet.local):
 * - Lokasi cuaca berbasis kode wilayah ADM4 BMKG (default diatur di
 *   secrets.h), nama desa terdeteksi otomatis via browser & bisa diedit
 *   manual (disimpan permanen di LittleFS)
 * - Digi-Dex 19 monster + Lencana Pencapaian + Preview 8 detik di OLED
 * - Mode Cryo-Stasis (pause liburan), Fase Sakit 24 jam, & Backup Kode DP3
 *
 * Kontrol Tombol Fisik FLASH (GPIO 0 / D3) di Board NodeMCU Amica:
 * - Tekan singkat (< 0.8s) : Pindah halaman OLED (0 -> 1 -> 2)
 * - Tahan 1 detik          : Kasih makan / Obati langsung
 * - Tahan 3 detik (mati)   : Tetaskan Digitama baru
 *
 * Wiring NodeMCU ESP8266 Amica -> OLED 0.96" I2C (VCC - GND - SCL - SDA):
 * - VCC -> 3V3
 * - GND -> GND
 * - SCL -> D1 (GPIO 5)
 * - SDA -> D2 (GPIO 4)
 * Buzzer Aktif (opsional):
 * - (+) -> D7 (GPIO 13)
 * - (-) -> GND
 *
 * Pengaturan Arduino IDE:
 * - Board      : NodeMCU 1.0 (ESP-12E Module)
 * - Flash Size : 4MB (FS:2MB OTA:~1019KB) atau sesuai default partisi agar data tidak bergeser
 * - Erase Flash: Only Sketch (agar data Pet & Digi-Dex tidak terhapus saat update)
 * ============================================================================
 */

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WiFiClientSecureBearSSL.h>
#include <ESP8266HTTPClient.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <ArduinoOTA.h>
#include <LittleFS.h>
#include <time.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

// ===================== KREDENSIAL & LOKASI DEFAULT (secrets.h) =====================
// Salin secrets.example.h -> secrets.h sebelum compile di Arduino IDE
#include "secrets.h"

// Hotspot cadangan bila Wi-Fi rumah belum tersambung dalam 12 detik
const char* AP_SSID   = "DigiPet-8266";
const char* AP_PASS   = "12345678";
// ===================================================================================

#define SCREEN_WIDTH   128
#define SCREEN_HEIGHT  64
#define OLED_RESET     -1
#define SCREEN_ADDRESS 0x3C

// Pinout NodeMCU ESP8266 Amica
#define OLED_SDA            4    // D2 (GPIO 4)
#define OLED_SCL            5    // D1 (GPIO 5)
#define FLASH_BTN           0    // D3 (GPIO 0 / tombol FLASH di board)
#define BUZZER_PIN          13   // D7 (GPIO 13) -> positif (+) buzzer aktif
#define BUZZER_ACTIVE_LEVEL HIGH // Ubah ke LOW bila memakai modul active-low

// Aturan Siklus Hidup 1 Tahun (365 Hari)
#define HUNGER_DECAY_PER_SEC   (100.0f / 86400.0f)  // 100% -> 0% dalam ~24 jam (terjaga)
#define MOOD_DECAY_PER_SEC     (100.0f / 129600.0f) // 100% -> 0% dalam ~36 jam
#define SICK_DEATH_SEC         86400UL              // 24 jam dalam kondisi SAKIT (0% lapar) -> mati
#define EGG_HATCH_SEC          120UL                // Menetas setelah 2 menit
#define TWILIGHT_START_SEC     (358UL * 86400UL)    // 7 hari terakhir (H358-H365): fase Senja
#define MAX_LIFE_SEC           (365UL * 86400UL)    // Genap 365 hari -> Reinkarnasi Digitama!

// Interval jaringan ramah single-core ESP8266
#define RSSI_INTERVAL_MS       5000UL               // Baca kekuatan sinyal Wi-Fi lokal tiap 5 detik
#define WEATHER_INTERVAL_MS    900000UL             // Update cuaca tiap 15 menit

// Jumlah Halaman, Monster & Pencapaian
#define NUM_PAGES              3
#define NUM_FORMS              19
#define NUM_ACHIEVEMENTS       8
#define HOF_MAX                6

// Jalur Evolusi
#define PATH_BASE              0
#define PATH_VACCINE           1
#define PATH_DATA              2
#define PATH_VIRUS             3
#define PATH_ROYAL             4

// Bitmask Lencana Pencapaian
#define ACH_HATCH              (1UL << 0) // Tetas Pertama
#define ACH_WEEK               (1UL << 1) // 7 Hari (Champion)
#define ACH_MONTH              (1UL << 2) // 30 Hari (Ultimate)
#define ACH_QUARTER            (1UL << 3) // 90 Hari (Mega)
#define ACH_HALFYEAR           (1UL << 4) // 180 Hari
#define ACH_YEAR               (1UL << 5) // 365 Hari (Reinkarnasi)
#define ACH_PERFECT            (1UL << 6) // Ultimate+ dengan 0 Mistake
#define ACH_COLLECTOR          (1UL << 7) // Koleksi >= 6 bentuk Digi-Dex

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
ESP8266WebServer server(80);

// ===================== KATALOG 19 MONSTER (FLASH / PROGMEM) =====================
struct FormInfo {
  const char* name;
  uint8_t stage;     // 0=Egg,1=Baby,2=Rookie,3=Champ,4=Ult,5=Mega,6=Ultra
  uint8_t path;      // 0=Base,1=Vaccine,2=Data,3=Virus,4=Royal
  const char* hint;  // Syarat buka untuk Digi-Dex Web
};

const FormInfo FORMS[NUM_FORMS] = {
  { "Digitama",   0, PATH_BASE,    "Telur awal Gen 1 (0-2m)" },
  { "RoyalEgg",   0, PATH_ROYAL,   "Reinkarnasi 365h (Gen 2+)" },
  { "Bitmon",     1, PATH_BASE,    "Menetas dari Digitama (H0)" },
  { "Drakomon",   2, PATH_VACCINE, "H1 · Vaccine (<=1 mistake)" },
  { "Lupimon",    2, PATH_DATA,    "H1 · Data (rawat seimbang)" },
  { "Impymon",    2, PATH_VIRUS,   "H1 · Virus (>=3 mistake)" },
  { "Rexmon",     3, PATH_VACCINE, "H7 · Vaccine (disiplin)" },
  { "Garumon",    3, PATH_DATA,    "H7 · Data (rawat santai)" },
  { "DevimonX",   3, PATH_VIRUS,   "H7 · Virus (liar/lapar)" },
  { "MetalRex",   4, PATH_VACCINE, "H30 · Vaccine (disiplin)" },
  { "WereGaru",   4, PATH_DATA,    "H30 · Data (seimbang)" },
  { "SkullLord",  4, PATH_VIRUS,   "H30 · Virus (banyak mistake)" },
  { "WarDrako",   5, PATH_VACCINE, "H90 · Vaccine (disiplin)" },
  { "MechaGaru",  5, PATH_DATA,    "H90 · Data (seimbang)" },
  { "PhantomX",   5, PATH_VIRUS,   "H90 · Virus (liar)" },
  { "SolPaladin", 6, PATH_VACCINE, "H210 · Ultra Vaccine" },
  { "AegisPrime", 6, PATH_DATA,    "H210 · Ultra Data" },
  { "ChaosRex",   6, PATH_VIRUS,   "H210 · Ultra Virus" },
  { "OmegaCrown", 6, PATH_ROYAL,   "Rahasia Gen 2+ · H210 · 0 mistake" }
};

const char* const STAGE_LABELS[7] = {
  "DIGITAMA", "BABY", "ROOKIE", "CHAMPION", "ULTIMATE", "MEGA", "ULTRA"
};

const char* const PATH_LABELS[5] = {
  "BASE", "VACCINE", "DATA", "VIRUS", "ROYAL"
};

const char* const ACH_NAMES[NUM_ACHIEVEMENTS] = {
  "Tetas Pertama",
  "Pekan Pertama (7h)",
  "Pilar 1 Bulan (30h)",
  "Penjaga 3 Bulan (90h)",
  "Tembus 6 Bulan (180h)",
  "Legenda 1 Tahun (365h)",
  "Rawat Sempurna (0 Mistake)",
  "Kolektor Digi-Dex (6+)"
};

// ===================== SPRITE PIXEL-ART 16x16 (2 FRAME, PROGMEM) =====================
// Menghadap KANAN secara default (di-flip otomatis saat berjalan ke kiri)
const uint16_t SPRITES[NUM_FORMS][2][16] PROGMEM = {
  // 0: Digitama (Telur Data)
  {
    {
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000001111000000,
      0b0000011001100000,
      0b0000110000110000,
      0b0001101100011000,
      0b0001001100001000,
      0b0001000001101000,
      0b0001010001101000,
      0b0001011000001000,
      0b0001100010011000,
      0b0000110000110000,
      0b0000011111100000,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b0000000000000000,
      0b0000000000000000,
      0b0000000111100000,
      0b0000001100110000,
      0b0000011000011000,
      0b0000110110001100,
      0b0000100110000100,
      0b0000100000110100,
      0b0000101000110100,
      0b0000101100000100,
      0b0000110001001100,
      0b0000011000011000,
      0b0000001111110000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 1: RoyalEgg (Telur Bercahaya Gen 2+)
  {
    {
      0b0000000110000000,
      0b0000010110100000,
      0b0000001111000000,
      0b0000011001100000,
      0b0000110000110000,
      0b0101100110011010,
      0b1111001001001111,
      0b0111010110101110,
      0b0011001001001100,
      0b0001000110001000,
      0b0001100000011000,
      0b0000110110110000,
      0b0000011111100000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b0100000110000010,
      0b0000010110100000,
      0b0000001111000000,
      0b0110011001100110,
      0b1110110000110111,
      0b0111100110011110,
      0b0001001111001000,
      0b0001011001101000,
      0b0001001111001000,
      0b0001000110001000,
      0b0001100000011000,
      0b0000110110110000,
      0b0000011111100000,
      0b0010000000000100,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 2: Bitmon (Baby - Slime berantena)
  {
    {
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000110000110000,
      0b0000011001100000,
      0b0000011111100000,
      0b0000111111110000,
      0b0001111111111000,
      0b0001110111011000,
      0b0001110111011000,
      0b0001111111111000,
      0b0001111001111000,
      0b0000111111110000,
      0b0000011111100000,
      0b0000000000000000
    },
    {
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0001100000011000,
      0b0000111111110000,
      0b0001111111111000,
      0b0011111111111100,
      0b0011110111011100,
      0b0011110111011100,
      0b0011111111111100,
      0b0011111001111100,
      0b0001111111111000,
      0b0000111111110000,
      0b0000000000000000
    }
  },
  // 3: Drakomon (Rookie Vaccine - Mini Dino)
  {
    {
      0b0000000000000000,
      0b0000000111100000,
      0b0000001111110000,
      0b0000011110111000,
      0b0000011111111100,
      0b0000011111111100,
      0b0000001111000000,
      0b0000011111100000,
      0b0010111111110000,
      0b0111111111011000,
      0b0111111111000000,
      0b0011111110000000,
      0b0000110110000000,
      0b0000110110000000,
      0b0000111011100000,
      0b0000000000000000
    },
    {
      0b0000000111100000,
      0b0000001111110000,
      0b0000011110111100,
      0b0000011111111100,
      0b0000011111000000,
      0b0000001111111000,
      0b0000011111100000,
      0b0100111111111000,
      0b1111111111001000,
      0b0111111111000000,
      0b0011111110000000,
      0b0001100011000000,
      0b0001100011000000,
      0b0011100011100000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 4: Lupimon (Rookie Data - Rubah/Serigala Bertanduk)
  {
    {
      0b0000000010000000,
      0b0000010111000000,
      0b0000011111100000,
      0b0000011110110000,
      0b0000011111111000,
      0b0000111111110000,
      0b0001110111100000,
      0b0101111111110000,
      0b1111111111011000,
      0b1101111111000000,
      0b0111111110000000,
      0b0001111100000000,
      0b0000110110000000,
      0b0000110110000000,
      0b0000111011100000,
      0b0000000000000000
    },
    {
      0b0000000010000000,
      0b0000010111000000,
      0b0000011111100000,
      0b0000011110111000,
      0b0000011111111000,
      0b0000111111100000,
      0b0101110111111000,
      0b1111111111001000,
      0b1111111111000000,
      0b0111111110000000,
      0b0001111100000000,
      0b0001100110000000,
      0b0011000011000000,
      0b0011100011100000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 5: Impymon (Rookie Virus - Imp Bersayap Nakal)
  {
    {
      0b0000000000000000,
      0b0000100000100000,
      0b0000110001100000,
      0b0000111111100000,
      0b0000110110100000,
      0b0000111111100000,
      0b0110011011001100,
      0b1111111111111110,
      0b1101111111110110,
      0b0000111111100000,
      0b0001011111000000,
      0b0010001110000000,
      0b0110011011000000,
      0b0000011011000000,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b0000100000100000,
      0b0000110001100000,
      0b0100111111100100,
      0b1110110110101110,
      0b1111111111111110,
      0b0111011011011100,
      0b0000111111100000,
      0b0000111111100000,
      0b0001011111000000,
      0b0010011111000000,
      0b0110011011000000,
      0b0000010001000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 6: Rexmon (Champion Vaccine - Naga Bertanduk)
  {
    {
      0b0000010001000000,
      0b0000011011100000,
      0b0000011111110000,
      0b0000111101111100,
      0b0000111111111110,
      0b0000011111010100,
      0b0000111111111100,
      0b0001111111110000,
      0b0101111111111100,
      0b1111111111100100,
      0b1111111111000000,
      0b0111111110000000,
      0b0001110111000000,
      0b0001100011000000,
      0b0001110011100000,
      0b0000000000000000
    },
    {
      0b0000010010000000,
      0b0000011111000000,
      0b0000111101111000,
      0b0000111111111110,
      0b0000111111000000,
      0b0000011111111000,
      0b0001111111111100,
      0b1001111111110100,
      0b1111111111100000,
      0b0111111111000000,
      0b0011111110000000,
      0b0011100011100000,
      0b0011000001100000,
      0b0111000001110000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 7: Garumon (Champion Data - Serigala Tempur)
  {
    {
      0b0000000000000000,
      0b0000000000101000,
      0b0000000001111000,
      0b0000000011101100,
      0b0100010111111110,
      0b1100111111111110,
      0b1111111111111000,
      0b0111111111110000,
      0b0011111111110000,
      0b0001111111110000,
      0b0001110001110000,
      0b0001100000110000,
      0b0001100000110000,
      0b0001110000111000,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b0000000000101000,
      0b0000000001111000,
      0b0000000011101110,
      0b1000010111111110,
      0b1110111111111000,
      0b0111111111111100,
      0b0011111111110000,
      0b0001111111110000,
      0b0001111111110000,
      0b0011100000111000,
      0b0110000000011000,
      0b0110000000011100,
      0b0111000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 8: DevimonX (Champion Virus - Iblis Bersayap)
  {
    {
      0b0000010000100000,
      0b0000011001100000,
      0b0000001111000000,
      0b0110001010000110,
      0b1111001111001111,
      0b1111111111111111,
      0b1101111111111011,
      0b1000111111110001,
      0b0000011111100000,
      0b0000111111110000,
      0b0001101111011000,
      0b0001001111001000,
      0b0000011001100000,
      0b0000011001100000,
      0b0000110000110000,
      0b0000000000000000
    },
    {
      0b1100010000100011,
      0b1110011001100111,
      0b1111001111001111,
      0b1111101010011111,
      0b0111111111111110,
      0b0010111111110100,
      0b0000011111100000,
      0b0001111111111100,
      0b0011011111100110,
      0b0010001111000010,
      0b0000001111000000,
      0b0000011001100000,
      0b0000110000110000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 9: MetalRex (Ultimate Vaccine - Cyber Dragon)
  {
    {
      0b0010001001000000,
      0b0110001111100000,
      0b1111011101111000,
      0b1111111111111110,
      0b0111111111011110,
      0b0011111111111100,
      0b0111111011110000,
      0b1111111111111100,
      0b1111111111110110,
      0b0111111111100010,
      0b0011111111000000,
      0b0001110111000000,
      0b0001100011000000,
      0b0001110011100000,
      0b0001110011110000,
      0b0000000000000000
    },
    {
      0b1100001001000000,
      0b1110001111100000,
      0b1111111101111100,
      0b0111111111111110,
      0b0011111111000000,
      0b0111111111111100,
      0b1111111011111111,
      0b1111111111110011,
      0b0111111111100000,
      0b0011111111000000,
      0b0011100011100000,
      0b0011000001100000,
      0b0111000001110000,
      0b0111000001111000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 10: WereGaru (Ultimate Data - Serigala Petarung Bipedal)
  {
    {
      0b0000010101000000,
      0b0000011111100000,
      0b0000111101110000,
      0b0000111111111000,
      0b0001111111100000,
      0b0011111111111000,
      0b0111101111011100,
      0b0110001111001100,
      0b0100011111100000,
      0b1110111111100000,
      0b0111111011100000,
      0b0001110001100000,
      0b0001100001100000,
      0b0011100001110000,
      0b0011100001111000,
      0b0000000000000000
    },
    {
      0b0000010101000000,
      0b0000011111100000,
      0b0000111101111000,
      0b0000111111111000,
      0b0001111111111100,
      0b0011111111111110,
      0b0110001111000110,
      0b0000011111100000,
      0b1100111111110000,
      0b1111111001111000,
      0b0111100000111100,
      0b0011000000011000,
      0b0111000000000000,
      0b0111000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 11: SkullLord (Ultimate Virus - Ksatria Tengkorak Berjubah)
  {
    {
      0b0001000000100000,
      0b0011001111011000,
      0b0011111111111000,
      0b0000110110110000,
      0b0000111111110000,
      0b0000010101000010,
      0b0001111111110110,
      0b0011110110111100,
      0b0111111111111000,
      0b0111010110101000,
      0b1110011111100000,
      0b1100011001100000,
      0b1000011001100000,
      0b0000111001110000,
      0b0000111001110000,
      0b0000000000000000
    },
    {
      0b0001000000100111,
      0b0011001111011010,
      0b0011111111111010,
      0b0000110110110010,
      0b0000111111110010,
      0b0000010101000110,
      0b0011111111111100,
      0b0111110110111000,
      0b1111111111110000,
      0b1110010110100000,
      0b1100011111100000,
      0b1000110000110000,
      0b0000110000110000,
      0b0001110000111000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 12: WarDrako (Mega Vaccine - Ksatria Naga Cakar Kembar)
  {
    {
      0b0000100110010000,
      0b0000111111110000,
      0b0000011001100000,
      0b0011011111101100,
      0b0111111111111110,
      0b1111110110111111,
      0b1101111111111011,
      0b1100111111110011,
      0b1110011111100111,
      0b1010011111100101,
      0b0000011001100000,
      0b0000111001110000,
      0b0000110000110000,
      0b0001110000111000,
      0b0001110000111000,
      0b0000000000000000
    },
    {
      0b0100100110010010,
      0b1110111111110111,
      0b1111011001101111,
      0b0111111111111110,
      0b0011111111111100,
      0b0001110110111000,
      0b0011111111111100,
      0b0110011111100110,
      0b0000011111100000,
      0b0000111001110000,
      0b0001110000111000,
      0b0001100000011000,
      0b0011100000011100,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 13: MechaGaru (Mega Data - Mecha Wolf Jet)
  {
    {
      0b0110000000101000,
      0b1111000001111100,
      0b0111100011101110,
      0b0011111111111111,
      0b0001111111111110,
      0b1111110111111000,
      0b0111111111111100,
      0b0011111111111000,
      0b0001111111110000,
      0b0001110001110000,
      0b0001100000110000,
      0b0011100000111000,
      0b0011000000011000,
      0b0011100000011100,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b1110000000101000,
      0b1111100001111100,
      0b0111110011101111,
      0b1001111111111111,
      0b1111111111111100,
      0b0111110111111110,
      0b0011111111111000,
      0b0001111111110000,
      0b0011100000111000,
      0b0110000000011100,
      0b0110000000001100,
      0b0111000000001110,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 14: PhantomX (Mega Virus - Raja Iblis Sayap Ganda)
  {
    {
      0b1000010000100001,
      0b1100011001100011,
      0b1110001111000111,
      0b1111001010001111,
      0b0111101111011110,
      0b0011111111111100,
      0b1111011111101111,
      0b1110011001100111,
      0b1100011111100011,
      0b0000111111110000,
      0b0001101111011000,
      0b0011001111001100,
      0b0000011001100000,
      0b0000110000110000,
      0b0001100000011000,
      0b0000000000000000
    },
    {
      0b1110010000100111,
      0b1111011001101111,
      0b0111101111011110,
      0b0011111010111100,
      0b1111111111111111,
      0b1110011111100111,
      0b1100011111100011,
      0b0001111001111100,
      0b0011011111100110,
      0b0110001111000011,
      0b0000011001100000,
      0b0000110000110000,
      0b0000100000010000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 15: SolPaladin (Ultra Vaccine - Paladin Cahaya Bersayap)
  {
    {
      0b0000001111000000,
      0b0010010110100100,
      0b0111001111001110,
      0b1111101001011111,
      0b1111111111111111,
      0b0111111111111110,
      0b0011110110111100,
      0b0111011111101110,
      0b1110011111100111,
      0b1100001111000011,
      0b0000011111100000,
      0b0000111001110000,
      0b0000110000110000,
      0b0001110000111000,
      0b0001100000011000,
      0b0000000000000000
    },
    {
      0b0100001111000010,
      0b1110010110100111,
      0b1111001111001111,
      0b1111111001111111,
      0b0111111111111110,
      0b0011111111111100,
      0b1111010110101111,
      0b1110011111100111,
      0b0100011111100010,
      0b0000011111100000,
      0b0000111001110000,
      0b0001110000111000,
      0b0001100000011000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 16: AegisPrime (Ultra Data - Penjaga Cyber Kuno)
  {
    {
      0b0010000110000100,
      0b0110001111000110,
      0b1110011001100111,
      0b1100011111100011,
      0b1101111111111011,
      0b0111110110111110,
      0b0011111001111100,
      0b0111011111101110,
      0b1110011111100111,
      0b1100011001100011,
      0b1000011001100001,
      0b0000111001110000,
      0b0001110000111000,
      0b0001100000011000,
      0b0000000000000000,
      0b0000000000000000
    },
    {
      0b1100000110000011,
      0b1110001111000111,
      0b0111011001101110,
      0b0011111111111100,
      0b1101110110111011,
      0b1111111111111111,
      0b0111011001101110,
      0b0010011111100100,
      0b1100011111100011,
      0b1110011001100111,
      0b0100111001110010,
      0b0001110000111000,
      0b0001100000011000,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 17: ChaosRex (Ultra Virus - Kaisar Naga Chaos)
  {
    {
      0b1000101001010001,
      0b1100111111110011,
      0b1110011001100111,
      0b1111011111101111,
      0b1111111111111111,
      0b0111110110111110,
      0b1111111111111111,
      0b1110111111110111,
      0b1100111001110011,
      0b1000011111100001,
      0b0000111111110000,
      0b0001110000111000,
      0b0001100000011000,
      0b0011100000011100,
      0b0011000000001100,
      0b0000000000000000
    },
    {
      0b1100101001010011,
      0b1110111111110111,
      0b1111011001101111,
      0b0111111111111110,
      0b1111110110111111,
      0b1111111111111111,
      0b1110111111110111,
      0b1100111001110011,
      0b0001111111111000,
      0b0011111001111100,
      0b0011000000001100,
      0b0111000000001110,
      0b0110000000000110,
      0b0000000000000000,
      0b0000000000000000,
      0b0000000000000000
    }
  },
  // 18: OmegaCrown (Secret Royal Gen 2+ - Ksatria Pedang & Meriam)
  {
    {
      0b0000010110100000,
      0b0000011111100000,
      0b0000001001000010,
      0b0011001111000110,
      0b0111111111111110,
      0b1111110110111100,
      0b1101111111111000,
      0b1001111111111111,
      0b1001011111100111,
      0b1001001111000000,
      0b1000011111100000,
      0b1100011001100000,
      0b0100111001110000,
      0b0000110000110000,
      0b0001110000111000,
      0b0000000000000000
    },
    {
      0b0000010110100001,
      0b0000011111100011,
      0b0000001001000110,
      0b0111001111001100,
      0b1111111111111000,
      0b1111110110111111,
      0b1101111111111111,
      0b1100011111100000,
      0b1100011111100000,
      0b1110011111100000,
      0b1110111001110000,
      0b0110110000110000,
      0b0011110000111000,
      0b0001100000011000,
      0b0000000000000000,
      0b0000000000000000
    }
  }
};

// ===================== HALAMAN WEB DASHBOARD + DIGI-DEX PENCAPAIAN =====================
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1">
<title>DigiPet Clock</title>
<style>
*{box-sizing:border-box;margin:0;padding:0;-webkit-tap-highlight-color:transparent}
body{background:#101216;color:#e8e9ee;font-family:ui-monospace,SFMono-Regular,Consolas,monospace;padding:10px;max-width:500px;margin:0 auto;padding-bottom:28px}
header{display:flex;justify-content:space-between;align-items:baseline;border-bottom:1px solid #282b34;padding-bottom:8px;margin-bottom:10px}
h1{font-size:14px;letter-spacing:.08em;color:#f2c94c}
.sub{font-size:10px;color:#8c91a0}
.tabs{display:grid;grid-template-columns:repeat(3,1fr);gap:6px;margin-bottom:10px}
.tabs button{padding:8px 4px;font-size:10px}
.pane{display:none}.pane.act{display:block}
.card{background:#161920;border:1px solid #272b36;padding:10px;margin-bottom:10px}
.lbl{font-size:10px;color:#8c91a0;letter-spacing:.07em;margin-bottom:8px;display:flex;justify-content:space-between;align-items:center;gap:6px}
.lbl b{color:#f2c94c}
.hero{display:flex;gap:10px;align-items:center;margin-bottom:10px}
.oledbox{background:#04080e;border:2px solid #2d3342;width:96px;height:96px;flex:0 0 96px;display:flex;flex-direction:column;align-items:center;justify-content:center;position:relative}
.oledbox canvas{image-rendering:pixelated;width:80px;height:80px}
.tag{display:inline-block;font-size:9px;padding:2px 5px;border:1px solid #353b4a;color:#cfd4e0;margin-right:4px;margin-bottom:4px}
.tag.vac{border-color:#4da6ff;color:#7cc0ff}.tag.dat{border-color:#4cd98c;color:#7be8ad}
.tag.vir{border-color:#ff6b6b;color:#ff9494}.tag.roy{border-color:#f2c94c;color:#ffe07d}
.pettitle{font-size:15px;font-weight:700;color:#fff;margin-bottom:4px}
.evobar{font-size:9px;color:#9aa0b0;margin-top:4px}
.barwrap{margin-bottom:8px}
.barrow{display:flex;justify-content:space-between;font-size:10px;margin-bottom:3px;color:#b8bcc7}
.track{height:7px;background:#22252f;border:1px solid #343846}
.fill{height:100%;transition:width .25s ease}
.fill.fd{background:#f2c94c}.fill.md{background:#4da6ff}.fill.ev{background:#4cd98c}
.stats{display:grid;grid-template-columns:repeat(4,1fr);gap:5px;margin-bottom:8px}
.stbox{background:#101217;border:1px solid #252833;padding:5px 6px}
.stbox .k{font-size:8px;color:#828796}.stbox .v{font-size:12px;font-weight:700;margin-top:2px}
.v.y{color:#f2c94c}.v.b{color:#4da6ff}.v.r{color:#ff6b6b}.v.g{color:#4cd98c}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:6px}
.grid3{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}
button{background:#1f222c;color:#eceef2;border:1px solid #363a48;padding:9px 7px;font-family:inherit;font-size:10px;font-weight:700;letter-spacing:.04em;cursor:pointer}
button:active{transform:scale(.98)}
button.on{background:#f2c94c;color:#111215;border-color:#f2c94c}
button.pri{background:#20364c;border-color:#4da6ff;color:#dff0ff}
button.warn{background:#3e2124;border-color:#c94e4e;color:#ffdada}
button.cryo{background:#1c333b;border-color:#56d8e8;color:#d6fbff}
button.sm{padding:4px 6px;font-size:9px}
.row{display:flex;align-items:center;gap:6px;margin-top:6px}
input[type=range]{flex:1;accent-color:#f2c94c}
input[type=text]{width:100%;background:#101217;border:1px solid #353844;color:#ececf0;padding:7px 8px;font-family:inherit;font-size:11px}
.val{font-size:11px;min-width:32px;text-align:right;color:#f2c94c}
.note{font-size:10px;color:#828796;line-height:1.45;margin-top:6px}
.dexgrid{display:grid;grid-template-columns:repeat(3,1fr);gap:6px}
.dexcard{background:#101217;border:1px solid #262a35;padding:6px 5px;text-align:center;cursor:pointer;position:relative}
.dexcard.unlk{border-color:#3a4459}.dexcard.cur{border-color:#f2c94c}
.dexcard canvas{image-rendering:pixelated;width:48px;height:48px;background:#04080e;border:1px solid #1e2430;display:block;margin:0 auto 4px}
.dexcard .dn{font-size:9px;font-weight:700;color:#e6e8ef;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.dexcard .ds{font-size:8px;color:#7e8596;margin-top:2px}
.dexcard.lck .dn{color:#676d7d}
.achlist{display:grid;grid-template-columns:1fr 1fr;gap:5px}
.ach{background:#101217;border:1px solid #242833;padding:6px;font-size:9px;color:#686e7e}
.ach.ok{border-color:#4cd98c;color:#d6ffe8}
.ach b{display:block;font-size:9px;margin-bottom:2px}
.hofrow{display:flex;justify-content:space-between;font-size:10px;padding:5px 0;border-bottom:1px solid #222631;color:#c2c7d4}
.hofrow:last-child{border-bottom:none}
.modal{background:#12151d;border:1px solid #4da6ff;padding:8px;margin-bottom:8px;display:none}
.modal.show{display:flex;gap:8px;align-items:center}
.modal canvas{image-rendering:pixelated;width:56px;height:56px;background:#04080e;border:1px solid #2c3548;flex:0 0 56px}
</style>
</head>
<body>
<header>
  <h1>DIGIPET CLOCK</h1>
  <span class="sub" id="clkTxt">--:-- · GEN 1</span>
</header>

<div class="tabs">
  <button class="on" data-t="pet" type="button">STATUS PET</button>
  <button data-t="dex" type="button">DIGI-DEX</button>
  <button data-t="sys" type="button">OLED &amp; SYS</button>
</div>

<div class="pane act" id="p-pet">
  <div class="card">
    <div class="hero">
      <div class="oledbox"><canvas id="heroCv" width="16" height="16"></canvas></div>
      <div style="flex:1;min-width:0">
        <div class="pettitle" id="petName">Digitama</div>
        <div>
          <span class="tag" id="petStg">DIGITAMA</span>
          <span class="tag" id="petPath">BASE</span>
          <span class="tag" id="petGen">GEN 1</span>
        </div>
        <div class="evobar" id="evoTxt">Menetas dalam 2m</div>
        <div class="track" style="margin-top:4px;height:5px"><div class="fill ev" id="evoBar" style="width:0%"></div></div>
      </div>
    </div>

    <div class="stats">
      <div class="stbox"><div class="k">UMUR</div><div class="v y" id="petAge">0m</div></div>
      <div class="stbox"><div class="k">REKOR</div><div class="v" id="petBest">0m</div></div>
      <div class="stbox"><div class="k">MISTAKE</div><div class="v" id="petMis">0</div></div>
      <div class="stbox"><div class="k">KONDISI</div><div class="v b" id="petCond">SEHAT</div></div>
    </div>

    <div class="barwrap">
      <div class="barrow"><span>LAPAR (FOOD)</span><span id="fdTxt">100%</span></div>
      <div class="track"><div class="fill fd" id="fdBar" style="width:100%"></div></div>
    </div>
    <div class="barwrap">
      <div class="barrow"><span>MOOD (AVG <span id="avgMd">85</span>%)</span><span id="mdTxt">100%</span></div>
      <div class="track"><div class="fill md" id="mdBar" style="width:100%"></div></div>
    </div>

    <div class="grid2" id="aliveBtns">
      <button class="on" id="bFeed" type="button">KASIH MAKAN</button>
      <button class="pri" id="bPlay" type="button">LATIH / MAIN</button>
    </div>
    <div style="margin-top:6px" id="cryoWrap">
      <button class="cryo" id="bCryo" type="button" style="width:100%">CRYO-STASIS (PAUSE LIBURAN): OFF</button>
    </div>
    <div style="margin-top:6px">
      <button class="warn" id="bHatch" type="button" style="width:100%;display:none">TETASKAN DIGITAMA BARU</button>
    </div>
    <div class="note" id="petNote">Siklus hidup 365 hari. Rawat baik untuk jalur Vaccine, santai untuk Data, sering telat untuk Virus.</div>
  </div>
</div>

<div class="pane" id="p-dex">
  <div class="card">
    <div class="lbl">
      <span>DIGI-DEX (<b id="dexCnt">0/19</b>)</span>
      <button class="sm" id="bPeek" type="button">INTIP SEMUA: OFF</button>
    </div>
    <div class="modal" id="dexMod">
      <canvas id="modCv" width="16" height="16"></canvas>
      <div style="flex:1;min-width:0">
        <div style="font-size:12px;font-weight:700;color:#fff" id="modName">-</div>
        <div style="font-size:9px;color:#9aa2b4;margin:2px 0 6px" id="modHint">-</div>
        <button class="pri sm" id="bOledPrv" type="button">PREVIEW DI OLED (8 DETIK)</button>
      </div>
    </div>
    <div class="dexgrid" id="dexGrid"></div>
    <div class="note">Klik kartu monster untuk melihat syarat evolusi atau menampilkan preview 8 detik langsung di layar OLED tanpa mengubah progres asli.</div>
  </div>

  <div class="card">
    <div class="lbl"><span>LENCANA PENCAPAIAN</span><b id="achCnt">0/8</b></div>
    <div class="achlist" id="achList"></div>
  </div>

  <div class="card">
    <div class="lbl"><span>HALL OF FAME (RIWAYAT GENERASI)</span><b id="bonusTxt">BONUS 0%</b></div>
    <div id="hofList"><div class="note">Belum ada generasi yang selesai. Tuntaskan 365 hari untuk reinkarnasi Royal Egg!</div></div>
  </div>
</div>

<div class="pane" id="p-sys">
  <div class="card">
    <div class="lbl"><span>HALAMAN OLED</span><span id="netTxt">WI-FI --</span></div>
    <div class="grid3" id="pgBox" style="margin-bottom:6px">
      <button data-p="0" type="button">JAM</button>
      <button data-p="1" type="button">PET</button>
      <button data-p="2" type="button">CUACA</button>
    </div>
    <div class="grid2">
      <button id="bAuto" type="button">AUTO-SLIDE: ON</button>
      <button id="bDim" type="button">DIM MALAM: ON</button>
    </div>
    <div class="grid3" style="margin-top:6px">
      <button id="bSnd" type="button">SUARA: ON</button>
      <button id="bChm" type="button">CHIME: ON</button>
      <button id="bBeep" type="button">TES</button>
    </div>
    <div class="row">
      <span style="font-size:10px;color:#9a9ea9">KONTRAS</span>
      <input id="slCon" type="range" min="15" max="255" value="120">
      <span class="val" id="vCon">120</span>
    </div>
    <div class="note">Suara &amp; chime otomatis hening jam 22:00–06:00.</div>
  </div>

  <div class="card">
    <div class="lbl"><span>CUACA &amp; LOKASI</span><b id="wxTxt">--°C</b></div>
    <div style="margin-bottom:6px">
      <input id="inAdm4" type="text" maxlength="15" placeholder="Kode ADM4 BMKG (contoh: 31.71.03.1001)">
    </div>
    <div class="row" style="margin-top:0;margin-bottom:6px">
      <input id="inLoc" type="text" maxlength="15" placeholder="Nama Daerah (otomatis / manual)">
      <button class="pri sm" id="bDetLoc" type="button" style="white-space:nowrap;padding:7px 8px">DETEKSI</button>
    </div>
    <div class="grid2">
      <button class="on" id="bSaveLoc" type="button">SIMPAN LOKASI</button>
      <button id="bRefWx" type="button">UPDATE CUACA</button>
    </div>
    <div class="note" id="locMsg">Isi kode wilayah ADM4 (kelurahan/desa) BMKG, lalu tekan SIMPAN LOKASI. Nama desa otomatis dicari via browser (bisa diedit manual, maks 15 huruf).</div>
  </div>

  <div class="card">
    <div class="lbl"><span>BACKUP &amp; RESTORE PROGRES</span><span id="bkMsg">AMAN</span></div>
    <input id="inBk" type="text" placeholder="Kode backup DP3-..." style="margin-bottom:6px">
    <div class="grid2">
      <button class="pri" id="bGetBk" type="button">AMBIL KODE</button>
      <button class="warn" id="bSetBk" type="button">RESTORE KODE</button>
    </div>
    <div class="note">Simpan kode DP3-... di catatan HP sebagai cadangan progres 1 tahun bila suatu saat ganti NodeMCU.</div>
  </div>
</div>

<script>
(function(){
  var dexData=null, dexLoading=false, curState=null, peekAll=false, animFrame=0, selForm=-1;
  var pathCls=['','vac','dat','vir','roy'];

  function api(u){ return fetch(u,{cache:'no-store'}).then(poll).catch(function(){}); }

  document.querySelectorAll('.tabs button').forEach(function(b){
    b.onclick=function(){
      document.querySelectorAll('.tabs button').forEach(function(x){x.classList.remove('on');});
      document.querySelectorAll('.pane').forEach(function(p){p.classList.remove('act');});
      b.classList.add('on');
      document.getElementById('p-'+b.dataset.t).classList.add('act');
      if(b.dataset.t==='dex' && !dexData) loadDex();
    };
  });

  document.getElementById('bFeed').onclick=function(){ api('/feed'); };
  document.getElementById('bPlay').onclick=function(){ api('/play'); };
  document.getElementById('bCryo').onclick=function(){ api('/cryo'); };
  document.getElementById('bHatch').onclick=function(){ api('/revive'); };
  document.getElementById('bAuto').onclick=function(){ api('/set?auto=toggle'); };
  document.getElementById('bDim').onclick=function(){ api('/set?dim=toggle'); };
  document.getElementById('bSnd').onclick=function(){ api('/set?snd=toggle'); };
  document.getElementById('bChm').onclick=function(){ api('/set?chm=toggle'); };
  document.getElementById('bBeep').onclick=function(){ fetch('/beep',{cache:'no-store'}).catch(function(){}); };
  document.getElementById('bRefWx').onclick=function(){ api('/wx'); };
  document.getElementById('bPeek').onclick=function(){
    peekAll=!peekAll;
    this.textContent='INTIP SEMUA: '+(peekAll?'ON':'OFF');
    this.classList.toggle('on', peekAll);
    renderDexGrid();
    if(selForm>=0) selectCard(selForm);
  };
  document.getElementById('bOledPrv').onclick=function(){
    if(selForm<0) return;
    api('/preview?id='+selForm+(peekAll?'&peek=1':''));
  };

  document.querySelectorAll('#pgBox button').forEach(function(b){
    b.onclick=function(){ api('/set?page='+b.dataset.p); };
  });

  var slCon=document.getElementById('slCon'), vCon=document.getElementById('vCon'), ct=0;
  slCon.oninput=function(){
    vCon.textContent=slCon.value;
    clearTimeout(ct);
    ct=setTimeout(function(){ api('/set?con='+slCon.value); },120);
  };

  // Lokasi kode ADM4 BMKG + deteksi nama desa via browser
  var locLoaded=false, savedAdm4='', locEdited=false;
  var inAdm4=document.getElementById('inAdm4'),
      inLoc=document.getElementById('inLoc'), locMsg=document.getElementById('locMsg');

  inAdm4.oninput=function(){ locEdited=false; };
  inLoc.oninput=function(){ locEdited=true; };

  function cleanAreaName(raw){
    return String(raw||'').replace(/[^A-Za-z0-9 \-\.]/g,' ').replace(/\s+/g,' ').trim().toUpperCase().substr(0,15);
  }

  function lookupAreaName(adm4){
    locMsg.textContent='Mencari nama desa dari BMKG...';
    return fetch('https://www.bmkg.go.id/publik/cuaca/'+encodeURIComponent(adm4)).then(function(r){
      if(!r.ok) throw new Error('HTTP '+r.status);
      return r.json();
    }).then(function(d){
      var nm=(d && d.lokasi && (d.lokasi.desa || d.lokasi.kecamatan || d.lokasi.kotkab)) || '';
      nm=cleanAreaName(nm);
      if(nm){
        inLoc.value=nm;
        locMsg.textContent='Ditemukan: '+nm;
      } else {
        locMsg.textContent='Desa tidak terbaca, bisa diisi manual.';
      }
      return nm;
    }).catch(function(){
      locMsg.textContent='Gagal cek BMKG online, cek kode ADM4 atau isi nama manual.';
      return '';
    });
  }

  document.getElementById('bDetLoc').onclick=function(){
    var code=inAdm4.value.trim();
    if(!code){ locMsg.textContent='Isi kode ADM4 terlebih dahulu.'; return; }
    lookupAreaName(code).then(function(){ locEdited=true; });
  };

  document.getElementById('bSaveLoc').onclick=function(){
    var code=inAdm4.value.trim();
    if(!code){ locMsg.textContent='Kode ADM4 tidak boleh kosong.'; return; }
    var codeChanged=(code!==savedAdm4);
    var needLookup=(!inLoc.value.trim() || (codeChanged && !locEdited));

    var p=needLookup ? lookupAreaName(code) : Promise.resolve(cleanAreaName(inLoc.value));
    p.then(function(nm){
      var finalLoc=cleanAreaName(nm || inLoc.value || 'LOKASI');
      inLoc.value=finalLoc;
      return fetch('/set?adm4='+encodeURIComponent(code)+'&loc='+encodeURIComponent(finalLoc),{cache:'no-store'});
    }).then(function(r){
      if(r.ok){
        savedAdm4=code; locEdited=false;
        locMsg.textContent='ADM4 ('+code+') & nama ('+inLoc.value+') tersimpan!';
        poll();
      } else {
        locMsg.textContent='Kode ADM4 tidak valid (format: XX.XX.XX.XXXX).';
      }
    }).catch(function(){ locMsg.textContent='Gagal menyimpan ke ESP8266.'; });
  };

  document.getElementById('bGetBk').onclick=function(){
    var inp=document.getElementById('inBk'), msg=document.getElementById('bkMsg');
    function fallbackCopy(t){
      inp.focus(); inp.select();
      try{ inp.setSelectionRange(0, t.length); }catch(e){}
      var ok=false;
      try{ ok=document.execCommand('copy'); }catch(e){}
      msg.textContent=ok?'TERSALIN':'TEKS DIPILIH';
    }
    fetch('/backup',{cache:'no-store'}).then(function(r){return r.text();}).then(function(t){
      inp.value=t;
      if(navigator.clipboard && window.isSecureContext){
        navigator.clipboard.writeText(t).then(function(){
          msg.textContent='TERSALIN';
        }).catch(function(){ fallbackCopy(t); });
      } else {
        fallbackCopy(t);
      }
    }).catch(function(){ msg.textContent='GAGAL AMBIL'; });
  };
  document.getElementById('bSetBk').onclick=function(){
    var code=document.getElementById('inBk').value.trim();
    if(!code) return;
    fetch('/restore?code='+encodeURIComponent(code),{cache:'no-store'}).then(function(r){
      return r.text().then(function(t){ return {ok:r.ok, txt:t}; });
    }).then(function(res){
      document.getElementById('bkMsg').textContent=res.ok?'DIPULIHKAN!':res.txt;
      if(res.ok){ loadDex(); poll(); }
    }).catch(function(){});
  };

  function drawSprite(cv, hex, col){
    if(!cv || !hex) return;
    var ctx=cv.getContext('2d');
    ctx.fillStyle='#04080e';
    ctx.fillRect(0,0,16,16);
    ctx.fillStyle=col||'#4dc4ff';
    for(var r=0;r<16;r++){
      var w=parseInt(hex.substr(r*4,4),16);
      for(var c=0;c<16;c++){
        if(w & (0x8000>>c)) ctx.fillRect(c,r,1,1);
      }
    }
  }

  function loadDex(){
    if(dexLoading) return;
    dexLoading=true;
    fetch('/dex',{cache:'no-store'}).then(function(r){return r.json();}).then(function(d){
      dexData=d;
      dexLoading=false;
      renderDexGrid();
      renderMeta();
      drawHero();
    }).catch(function(){ dexLoading=false; });
  }

  function selectCard(id){
    if(!dexData) return;
    selForm=id;
    var f=dexData.forms[id];
    var unlk=((dexData.dex>>>id)&1)===1;
    var vis=unlk||peekAll;
    var mod=document.getElementById('dexMod');
    mod.classList.add('show');
    document.getElementById('modName').textContent=vis ? (f.n+' ('+f.s+' · '+f.p+')') : ('??? ('+f.s+')');
    document.getElementById('modHint').textContent='Syarat: '+f.h+(unlk?' · TERBUKA':' · TERKUNCI');
    var btn=document.getElementById('bOledPrv');
    btn.style.display=vis?'inline-block':'none';
    drawSprite(document.getElementById('modCv'), f.f[animFrame], vis?'#4dc4ff':'#222c3c');
  }

  function renderDexGrid(){
    if(!dexData) return;
    var g=document.getElementById('dexGrid');
    g.innerHTML='';
    var cnt=0;
    dexData.forms.forEach(function(f,id){
      var unlk=((dexData.dex>>>id)&1)===1;
      if(unlk) cnt++;
      var vis=unlk||peekAll;
      var d=document.createElement('div');
      d.className='dexcard '+(unlk?'unlk':'lck')+(curState && curState.fid===id?' cur':'');
      d.onclick=function(){ selectCard(id); };
      var cv=document.createElement('canvas');
      cv.width=16; cv.height=16; cv.id='dc'+id;
      d.appendChild(cv);
      var nm=document.createElement('div');
      nm.className='dn'; nm.textContent=vis?f.n:'???';
      d.appendChild(nm);
      var st=document.createElement('div');
      st.className='ds'; st.textContent=f.s.substr(0,4)+(unlk?' ★':'');
      d.appendChild(st);
      g.appendChild(d);
      drawSprite(cv, f.f[0], unlk?'#4dc4ff':(peekAll?'#f2c94c':'#1f2838'));
    });
    document.getElementById('dexCnt').textContent=cnt+'/'+dexData.forms.length;
  }

  function renderMeta(){
    if(!dexData) return;
    var al=document.getElementById('achList');
    al.innerHTML='';
    var ac=0;
    dexData.achs.forEach(function(nm,i){
      var ok=((dexData.ach>>>i)&1)===1;
      if(ok) ac++;
      var d=document.createElement('div');
      d.className='ach'+(ok?' ok':'');
      d.innerHTML='<b>'+(ok?'★ ':'○ ')+nm+'</b>'+(ok?'TERCAPAI':'BELUM');
      al.appendChild(d);
    });
    document.getElementById('achCnt').textContent=ac+'/'+dexData.achs.length;
    document.getElementById('bonusTxt').textContent='BONUS -'+dexData.bonus+'% LAPAR';

    var hl=document.getElementById('hofList');
    if(!dexData.hof || !dexData.hof.length){
      hl.innerHTML='<div class="note">Belum ada generasi selesai. Tuntaskan 365 hari untuk reinkarnasi Royal Egg!</div>';
    } else {
      hl.innerHTML='';
      dexData.hof.forEach(function(h){
        var r=document.createElement('div');
        r.className='hofrow';
        r.innerHTML='<span>GEN '+h.g+' · <b>'+h.n+'</b></span><span>'+h.d+'h · '+(h.r===1?'REINKARNASI':'MATI')+'</span>';
        hl.appendChild(r);
      });
    }
  }

  function drawHero(){
    if(!dexData || !curState) return;
    var f=dexData.forms[curState.fid];
    if(!f) return;
    var col=!curState.alive?'#ff6b6b':(curState.frz?'#56d8e8':(curState.sck?'#ff9494':'#4dc4ff'));
    drawSprite(document.getElementById('heroCv'), f.f[animFrame], col);
  }

  var lastDexMask=-1, lastAchMask=-1;
  function poll(){
    fetch('/state',{cache:'no-store'}).then(function(r){return r.json();}).then(function(s){
      curState=s;
      document.getElementById('clkTxt').textContent=s.clk+' · GEN '+s.gen;
      document.getElementById('petName').textContent=s.fn;
      document.getElementById('petStg').textContent=s.stg;
      var pEl=document.getElementById('petPath');
      pEl.textContent=s.pth; pEl.className='tag '+(pathCls[s.pi]||'');
      document.getElementById('petGen').textContent='GEN '+s.gen;
      document.getElementById('evoTxt').textContent=s.evo;
      document.getElementById('evoBar').style.width=s.ep+'%';

      document.getElementById('petAge').textContent=s.age;
      document.getElementById('petBest').textContent=s.best;
      document.getElementById('petMis').textContent=s.mis;
      var cond=document.getElementById('petCond');
      cond.textContent=s.cond;
      cond.className='v '+(s.alive?(s.sck||s.fd<25?'r':(s.frz?'g':'b')):'r');

      document.getElementById('fdTxt').textContent=s.fd+'%';
      document.getElementById('mdTxt').textContent=s.md+'%';
      document.getElementById('avgMd').textContent=s.amd;
      document.getElementById('fdBar').style.width=s.fd+'%';
      document.getElementById('mdBar').style.width=s.md+'%';

      document.getElementById('aliveBtns').style.display=(s.alive&&!s.frz)?'grid':'none';
      document.getElementById('bFeed').textContent=s.sck?'OBATI & MAKAN':'KASIH MAKAN';
      document.getElementById('cryoWrap').style.display=s.alive?'block':'none';
      var bC=document.getElementById('bCryo');
      bC.textContent='CRYO-STASIS (PAUSE LIBURAN): '+(s.frz?'AKTIF':'OFF');
      bC.classList.toggle('on',s.frz===1);
      document.getElementById('bHatch').style.display=s.alive?'none':'block';

      document.getElementById('petNote').textContent=!s.alive
        ? 'Monster mati karena sakit berkepanjangan. Digi-Dex tetap aman — tetaskan Digitama baru.'
        : (s.frz ? 'Mode Cryo aktif: umur & lapar dijeda aman selama kamu pergi.'
          : (s.sck ? 'SAKIT! Segera tekan OBATI & MAKAN sebelum 24 jam!'
            : 'Siklus 365 hari -> Reinkarnasi Royal Egg. Tahan tombol FLASH 1d di NodeMCU untuk makan cepat.'));

      document.querySelectorAll('#pgBox button').forEach(function(b){
        b.classList.toggle('on', Number(b.dataset.p)===s.pg);
      });
      var bA=document.getElementById('bAuto');
      bA.textContent='AUTO-SLIDE: '+(s.au?'ON':'OFF'); bA.classList.toggle('on',s.au===1);
      var bD=document.getElementById('bDim');
      bD.textContent='DIM MALAM: '+(s.dm?'ON':'OFF'); bD.classList.toggle('on',s.dm===1);
      var bS=document.getElementById('bSnd');
      bS.textContent='SUARA: '+(s.snd?'ON':'OFF'); bS.classList.toggle('on',s.snd===1);
      var bH=document.getElementById('bChm');
      bH.textContent='CHIME: '+(s.chm?'ON':'OFF'); bH.classList.toggle('on',s.chm===1);
      if(document.activeElement!==slCon){ slCon.value=s.con; vCon.textContent=s.con; }

      document.getElementById('netTxt').textContent=s.wifi ? (s.ip+' · '+s.rssi+'dBm') : (s.ap ? 'AP · '+s.ip : 'WI-FI OFF');
      document.getElementById('wxTxt').textContent=s.loc+' · '+s.wx;
      if(!locLoaded){
        inAdm4.value=s.adm4; inLoc.value=s.loc;
        savedAdm4=s.adm4;
        locLoaded=true;
      }

      if(!dexData || s.dex!==lastDexMask || s.ach!==lastAchMask){
        lastDexMask=s.dex; lastAchMask=s.ach;
        loadDex();
      } else {
        drawHero();
      }
    }).catch(function(){});
  }

  setInterval(function(){
    animFrame^=1;
    drawHero();
    if(dexData){
      dexData.forms.forEach(function(f,id){
        var unlk=((dexData.dex>>>id)&1)===1;
        if(unlk||peekAll){
          drawSprite(document.getElementById('dc'+id), f.f[animFrame], unlk?'#4dc4ff':'#f2c94c');
        }
      });
      if(selForm>=0){
        var unlk=((dexData.dex>>>selForm)&1)===1;
        drawSprite(document.getElementById('modCv'), dexData.forms[selForm].f[animFrame], (unlk||peekAll)?'#4dc4ff':'#222c3c');
      }
    }
  }, 550);

  setInterval(poll, 1400);
  poll();
})();
</script>
</body>
</html>
)rawliteral";

// ===================== DATA PET, META & KONFIGURASI (LITTLEFS) =====================
#define PET_MAGIC     0x44475033UL  // "DGP3" (tetap agar data Pet tidak reset)
#define META_MAGIC    0x44474D33UL  // "DGM3" (tetap agar Digi-Dex tidak reset)
#define CFG_MAGIC_OLD 0x44474335UL  // "DGC5" (migrasi tanpa reset lokasi)
#define CFG_MAGIC     0x44474336UL  // "DGC6" (konfigurasi lokasi + suara buzzer)

struct PetData {
  uint32_t magic;
  bool alive;
  bool frozen;          // Mode Cryo-Stasis (pause liburan)
  bool sick;            // Fase sakit saat hunger == 0 (24 jam sebelum mati)
  bool isTraited;       // Lahir dari Royal Egg (hasil reinkarnasi 365 hari)
  bool hungerFlag;      // Hysteresis catat mistake < 15%
  bool sickFlag;        // Hysteresis catat mistake sakit
  uint8_t formId;       // 0..18
  uint8_t path;         // PATH_BASE..PATH_ROYAL
  uint16_t careMistakes;
  float hunger;         // 0..100
  float mood;           // 0..100
  float avgMood;        // Rata-rata mood jangka panjang
  uint32_t ageSec;      // Umur dalam detik (0..31536000)
  uint32_t starveSec;   // Lama sakit di hunger == 0
  uint32_t lastEpoch;   // Timestamp NTP terakhir tersimpan
};

struct HofEntry {
  uint16_t gen;
  uint8_t formId;
  uint8_t reason;       // 1=Reinkarnasi 365h, 2=Kelaparan
  uint16_t days;
};

struct MetaData {
  uint32_t magic;
  uint16_t gen;          // Generasi aktif (mulai 1)
  uint8_t traitedLevel;  // Jumlah reinkarnasi 365h sukses (0..5 -> bonus -5%..25% lapar)
  uint32_t bestSec;      // Rekor hidup terlama (detik)
  uint32_t dexMask;      // Bitmask 19 bentuk monster terbuka
  uint32_t achMask;      // Bitmask 8 lencana pencapaian
  uint8_t hofCount;
  HofEntry hof[HOF_MAX];
};

struct ConfigDataOld {
  uint32_t magic;
  uint8_t page;
  bool autoSlide;
  bool autoDimNight;
  uint8_t dayContrast;
  char adm4[16];
  char locName[16];
};

struct ConfigData {
  uint32_t magic;
  uint8_t page;
  bool autoSlide;
  bool autoDimNight;
  uint8_t dayContrast;
  char adm4[16];
  char locName[16];
  bool soundEnabled;
  bool hourlyChime;
};

PetData pet;
MetaData meta;
bool fsReady = false;
bool offlineTimeApplied = false;

// Aksi singkat pada Pet & Preview OLED dari Web
unsigned long petActionUntilMs = 0;
uint8_t petActionType = 0; // 0=none, 1=eating, 2=training/playing, 3=evolving, 4=reborn

int8_t previewFormId = -1;
unsigned long previewUntilMs = 0;

// Gerakan patroli monster di layar OLED
float petPosX = 48.0f;
int8_t petDir = 1; // 1=kanan, -1=kiri

// ===================== DATA CUACA (BMKG PUBLIK) =====================
struct WeatherData {
  bool valid;
  float tempC;
  int humidity;
  float windKmh;
  int code;
  int isDay;
  char desc[24];
};
WeatherData wx = { false, 29.0f, 75, 5.0f, 3, 1, "Berawan" };
char locAdm4[16] = DEFAULT_ADM4;
char locName[16] = DEFAULT_LOC_NAME;
unsigned long lastWeatherMs = 0;
bool reqWeatherNow = false;

// ===================== STATUS WI-FI (NON-BLOCKING) =====================
int32_t lastRssi = -99;
bool netOnline = false;
unsigned long lastRssiCheckMs = 0;
unsigned long lastWifiCheckMs = 0;

bool isAPMode = false;
char localIpStr[20] = "0.0.0.0";

// ===================== STATE TAMPILAN & PENGATURAN =====================
uint8_t currentPage = 0; // 0=Jam, 1=DigiPet, 2=Cuaca
bool autoSlide = true;
bool autoDimNight = true;
uint8_t dayContrast = 120;
uint8_t appliedContrast = 255;

bool showSplash = true;
unsigned long splashStartMs = 0;

unsigned long lastSlideMs = 0;
unsigned long lastSimTickMs = 0;
unsigned long lastFsSaveMs = 0;
unsigned long lastRenderMs = 0;
unsigned long lastShiftMs = 0;
int8_t burnShiftX = 0, burnShiftY = 0;

// State tombol fisik FLASH (GPIO 0 / D3)
bool btnPrev = false;
unsigned long btnDownMs = 0;
bool btnHoldFired = false;
bool btnReviveFired = false;

// State Buzzer Aktif (non-blocking, D7 / GPIO 13)
bool soundEnabled = true;
bool hourlyChime = true;
bool bootComplete = false;
bool lowHungerBeepSent = false;
bool sickBeepSent = false;
int8_t lastChimeHour = -1;

struct BuzStep { uint16_t onMs; uint16_t offMs; };
static const uint8_t BUZ_MAX_STEPS = 6;
BuzStep buzQueue[BUZ_MAX_STEPS];
uint8_t buzLen = 0, buzIdx = 0;
bool buzIsOn = false;
unsigned long buzStepStartMs = 0;

// ===================== HELPER WAKTU, VALIDASI & FORMAT =====================
const char* DAYS_ID[7]   = { "MIN", "SEN", "SEL", "RAB", "KAM", "JUM", "SAB" };
const char* MONTHS_ID[12]= { "JAN","FEB","MAR","APR","MEI","JUN","JUL","AGU","SEP","OKT","NOV","DES" };

bool getLocalClock(struct tm &ti) {
  time_t now = time(nullptr);
  if (now < 1700000000L) return false;
  localtime_r(&now, &ti);
  return true;
}

bool isNightSleepTime() {
  struct tm ti;
  if (!getLocalClock(ti)) return false;
  return (ti.tm_hour >= 23 || ti.tm_hour < 6);
}

bool isNightDimTime() {
  struct tm ti;
  if (!getLocalClock(ti)) return false;
  return (ti.tm_hour >= 22 || ti.tm_hour < 6);
}

// ===================== ENGINE BUZZER AKTIF (NON-BLOCKING) =====================
void buzStop() {
  digitalWrite(BUZZER_PIN, !BUZZER_ACTIVE_LEVEL);
  buzLen = 0;
  buzIdx = 0;
  buzIsOn = false;
}

void buzPlayPattern(const BuzStep *steps, uint8_t count, bool force = false) {
  if (!soundEnabled || count == 0 || count > BUZ_MAX_STEPS) return;
  if (!force && isNightDimTime()) return;
  for (uint8_t i = 0; i < count; i++) buzQueue[i] = steps[i];
  buzLen = count;
  buzIdx = 0;
  buzIsOn = true;
  buzStepStartMs = millis();
  digitalWrite(BUZZER_PIN, BUZZER_ACTIVE_LEVEL);
}

void updateBuzzer(unsigned long now) {
  if (buzLen == 0) return;
  uint16_t dur = buzIsOn ? buzQueue[buzIdx].onMs : buzQueue[buzIdx].offMs;
  if (now - buzStepStartMs < dur) return;

  if (buzIsOn) {
    digitalWrite(BUZZER_PIN, !BUZZER_ACTIVE_LEVEL);
    buzIsOn = false;
    buzStepStartMs = now;
    if (buzQueue[buzIdx].offMs == 0) {
      buzIdx++;
      if (buzIdx >= buzLen) { buzLen = 0; buzIdx = 0; }
      else {
        buzIsOn = true;
        digitalWrite(BUZZER_PIN, BUZZER_ACTIVE_LEVEL);
      }
    }
  } else {
    buzIdx++;
    if (buzIdx >= buzLen) { buzLen = 0; buzIdx = 0; }
    else {
      buzIsOn = true;
      buzStepStartMs = now;
      digitalWrite(BUZZER_PIN, BUZZER_ACTIVE_LEVEL);
    }
  }
}

void buzClick()          { const BuzStep p[] = { {30, 0} }; buzPlayPattern(p, 1); }
void buzFeed()           { const BuzStep p[] = { {45, 55}, {45, 0} }; buzPlayPattern(p, 2); }
void buzPlay()           { const BuzStep p[] = { {35, 45}, {75, 0} }; buzPlayPattern(p, 2); }
void buzCryo(bool on)    {
  if (on) { const BuzStep p[] = { {110, 0} }; buzPlayPattern(p, 1); }
  else    { const BuzStep p[] = { {35, 45}, {35, 0} }; buzPlayPattern(p, 2); }
}
void buzEvolve()         { const BuzStep p[] = { {60, 50}, {60, 50}, {60, 50}, {180, 0} }; buzPlayPattern(p, 4); }
void buzAlert()          { const BuzStep p[] = { {55, 80}, {55, 0} }; buzPlayPattern(p, 2); }
void buzChime()          { const BuzStep p[] = { {45, 90}, {45, 0} }; buzPlayPattern(p, 2); }
void buzDead()           { const BuzStep p[] = { {160, 100}, {240, 0} }; buzPlayPattern(p, 2); }
void buzTest()           { const BuzStep p[] = { {50, 60}, {100, 0} }; buzPlayPattern(p, 2, true); }

void checkHourlyChime() {
  if (!bootComplete) return;
  struct tm ti;
  if (!getLocalClock(ti)) return;
  if (lastChimeHour < 0) {
    lastChimeHour = (int8_t)ti.tm_hour;
    return;
  }
  if (ti.tm_hour != lastChimeHour) {
    lastChimeHour = (int8_t)ti.tm_hour;
    if (hourlyChime && ti.tm_min == 0 && ti.tm_sec < 10) {
      buzChime();
    }
  }
}

bool sanitizeAdm4(const String &raw, char *out, size_t outLen) {
  String s = raw;
  s.trim();
  // Format resmi Kemendagri/BMKG: XX.XX.XX.XXXX (13 karakter)
  if (s.length() != 13 || outLen < 14) return false;
  for (size_t i = 0; i < 13; i++) {
    char c = s[i];
    if (i == 2 || i == 5 || i == 8) {
      if (c != '.') return false;
    } else if (c < '0' || c > '9') {
      return false;
    }
  }
  strncpy(out, s.c_str(), outLen - 1);
  out[outLen - 1] = '\0';
  return true;
}

void sanitizeLocName(const String &raw, char *out, size_t outLen) {
  size_t w = 0;
  bool prevSpace = true;
  for (size_t i = 0; i < raw.length() && w + 1 < outLen; i++) {
    char c = raw[i];
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    bool ok = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
    if (ok) {
      out[w++] = c;
      prevSpace = false;
    } else if (c == ' ' && !prevSpace) {
      out[w++] = ' ';
      prevSpace = true;
    }
  }
  while (w > 0 && out[w - 1] == ' ') w--;
  out[w] = '\0';
  if (w == 0) strncpy(out, "LOKASI", outLen - 1);
  out[outLen - 1] = '\0';
}

void formatAgeShort(uint32_t sec, char* out, size_t len) {
  if (sec < 3600UL) snprintf(out, len, "%um", (unsigned)(sec / 60UL));
  else if (sec < 86400UL) snprintf(out, len, "%uj", (unsigned)(sec / 3600UL));
  else snprintf(out, len, "%uh", (unsigned)(sec / 86400UL));
}

uint8_t countBits32(uint32_t v) {
  uint8_t c = 0;
  while (v) { c += (v & 1UL); v >>= 1; }
  return c;
}

float getHungerEnduranceMul() {
  uint8_t lv = (meta.traitedLevel > 5) ? 5 : meta.traitedLevel;
  return 1.0f - (lv * 0.05f); // 1.00 .. 0.75 (hingga 25% lebih awet)
}

void updateWifiStatus() {
  lastRssiCheckMs = millis();
  if (!isAPMode && WiFi.status() == WL_CONNECTED) {
    netOnline = true;
    lastRssi = WiFi.RSSI();
  } else {
    netOnline = false;
    lastRssi = -99;
  }
}

// ===================== PENYIMPANAN LITTLEFS =====================
void savePetToFS() {
  time_t now = time(nullptr);
  if (offlineTimeApplied && now > 1700000000L) {
    pet.lastEpoch = (uint32_t)now;
  }
  pet.magic = PET_MAGIC;
  lastFsSaveMs = millis();

  if (!fsReady) return;
  File f = LittleFS.open("/pet2.bin", "w");
  if (f) {
    f.write((const uint8_t*)&pet, sizeof(PetData));
    f.close();
  }
}

void saveMetaToFS() {
  meta.magic = META_MAGIC;
  if (!fsReady) return;
  File f = LittleFS.open("/meta2.bin", "w");
  if (f) {
    f.write((const uint8_t*)&meta, sizeof(MetaData));
    f.close();
  }
}

void saveSettingsToFS() {
  if (!fsReady) return;
  ConfigData cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic = CFG_MAGIC;
  cfg.page = currentPage;
  cfg.autoSlide = autoSlide;
  cfg.autoDimNight = autoDimNight;
  cfg.dayContrast = dayContrast;
  strncpy(cfg.adm4, locAdm4, sizeof(cfg.adm4) - 1);
  strncpy(cfg.locName, locName, sizeof(cfg.locName) - 1);
  cfg.soundEnabled = soundEnabled;
  cfg.hourlyChime = hourlyChime;

  File f = LittleFS.open("/cfg2.bin", "w");
  if (f) {
    f.write((const uint8_t*)&cfg, sizeof(ConfigData));
    f.close();
  }
}

void recordHof(uint16_t gen, uint8_t formId, uint8_t reason, uint32_t ageSec) {
  for (int i = HOF_MAX - 1; i > 0; i--) {
    meta.hof[i] = meta.hof[i - 1];
  }
  meta.hof[0].gen = gen;
  meta.hof[0].formId = formId;
  meta.hof[0].reason = reason;
  meta.hof[0].days = (uint16_t)(ageSec / 86400UL);
  if (meta.hofCount < HOF_MAX) meta.hofCount++;
}

void updateAchievementsAndDex() {
  uint32_t prevDex = meta.dexMask;
  uint32_t prevAch = meta.achMask;

  if (pet.formId < NUM_FORMS) {
    meta.dexMask |= (1UL << pet.formId);
  }
  if (pet.ageSec >= EGG_HATCH_SEC) meta.achMask |= ACH_HATCH;
  uint32_t days = pet.ageSec / 86400UL;
  if (days >= 7)   meta.achMask |= ACH_WEEK;
  if (days >= 30)  meta.achMask |= ACH_MONTH;
  if (days >= 90)  meta.achMask |= ACH_QUARTER;
  if (days >= 180) meta.achMask |= ACH_HALFYEAR;
  if (days >= 30 && pet.careMistakes == 0) meta.achMask |= ACH_PERFECT;
  if (countBits32(meta.dexMask) >= 6) meta.achMask |= ACH_COLLECTOR;

  if (meta.dexMask != prevDex || meta.achMask != prevAch) {
    saveMetaToFS();
  }
}

void spawnEgg(bool traited) {
  memset(&pet, 0, sizeof(pet));
  pet.magic = PET_MAGIC;
  pet.alive = true;
  pet.frozen = false;
  pet.sick = false;
  pet.isTraited = traited;
  pet.formId = traited ? 1 : 0;
  pet.path = traited ? PATH_ROYAL : PATH_BASE;
  pet.careMistakes = 0;
  pet.hunger = 92.0f;
  pet.mood = 92.0f;
  pet.avgMood = 85.0f;
  pet.ageSec = 0;
  pet.starveSec = 0;

  time_t now = time(nullptr);
  pet.lastEpoch = (now > 1700000000L) ? (uint32_t)now : 0;
  offlineTimeApplied = true;

  petActionType = traited ? 4 : 2;
  petActionUntilMs = millis() + 3000UL;
  lowHungerBeepSent = false;
  sickBeepSent = false;
  if (bootComplete) buzEvolve();
  updateAchievementsAndDex();
  savePetToFS();
}

// ===================== LOGIKA EVOLUSI BERCABANG & REINKARNASI =====================
uint8_t getTargetStage(uint32_t ageSec) {
  if (ageSec < EGG_HATCH_SEC) return 0; // Digitama
  uint32_t d = ageSec / 86400UL;
  if (d < 1)   return 1; // Baby (H0-H1)
  if (d < 7)   return 2; // Rookie (H1-H7)
  if (d < 30)  return 3; // Champion (H7-H30)
  if (d < 90)  return 4; // Ultimate (H30-H90)
  if (d < 210) return 5; // Mega (H90-H210)
  return 6;              // Ultra (H210-H365)
}

uint8_t pickBranchForStage(uint8_t stage) {
  if (stage == 6 && meta.gen >= 2 && pet.careMistakes == 0 && pet.avgMood >= 75.0f) {
    return PATH_ROYAL;
  }
  uint16_t vacMax = 1, virMin = 3;
  float vacMood = 65.0f;
  switch (stage) {
    case 2: vacMax = 1;  virMin = 3;  vacMood = 65.0f; break;
    case 3: vacMax = 2;  virMin = 6;  vacMood = 65.0f; break;
    case 4: vacMax = 4;  virMin = 10; vacMood = 60.0f; break;
    case 5: vacMax = 7;  virMin = 16; vacMood = 60.0f; break;
    case 6: vacMax = 10; virMin = 22; vacMood = 60.0f; break;
  }
  if (pet.careMistakes <= vacMax && pet.avgMood >= vacMood) return PATH_VACCINE;
  if (pet.careMistakes >= virMin || pet.avgMood < 35.0f)    return PATH_VIRUS;
  return PATH_DATA;
}

uint8_t formForStageAndPath(uint8_t stage, uint8_t path) {
  if (stage == 0) return pet.isTraited ? 1 : 0;
  if (stage == 1) return 2; // Bitmon
  if (stage == 6 && path == PATH_ROYAL) return 18; // OmegaCrown
  uint8_t offset = (path == PATH_VACCINE) ? 0 : ((path == PATH_DATA) ? 1 : 2);
  return (uint8_t)(3 + (stage - 2) * 3 + offset);
}

void handleReincarnation365() {
  recordHof(meta.gen, pet.formId, 1, MAX_LIFE_SEC);
  if (MAX_LIFE_SEC > meta.bestSec) meta.bestSec = MAX_LIFE_SEC;
  meta.achMask |= ACH_YEAR;
  meta.gen++;
  if (meta.traitedLevel < 5) meta.traitedLevel++;
  saveMetaToFS();

  spawnEgg(true);
  currentPage = 1;
  lastSlideMs = millis();
}

void checkEvolution(bool allowAnim) {
  if (!pet.alive) return;

  if (pet.ageSec >= MAX_LIFE_SEC) {
    handleReincarnation365();
    return;
  }

  uint8_t curStage = FORMS[pet.formId].stage;
  uint8_t tgtStage = getTargetStage(pet.ageSec);
  if (tgtStage > curStage) {
    uint8_t newPath = (tgtStage >= 2) ? pickBranchForStage(tgtStage) : PATH_BASE;
    uint8_t newForm = formForStageAndPath(tgtStage, newPath);
    pet.path = newPath;
    pet.formId = newForm;
    updateAchievementsAndDex();
    if (allowAnim) {
      petActionType = 3;
      petActionUntilMs = millis() + 4000UL;
      currentPage = 1;
      lastSlideMs = millis();
      buzEvolve();
    }
    savePetToFS();
  } else {
    updateAchievementsAndDex();
  }
}

void loadFromFS() {
  fsReady = LittleFS.begin();

  // 1. Konfigurasi (DGC6, kompatibel migrasi dari DGC5)
  if (fsReady && LittleFS.exists("/cfg2.bin")) {
    File f = LittleFS.open("/cfg2.bin", "r");
    if (f && f.size() == sizeof(ConfigData)) {
      ConfigData cfg;
      if (f.read((uint8_t*)&cfg, sizeof(ConfigData)) == sizeof(ConfigData) && cfg.magic == CFG_MAGIC) {
        currentPage  = (cfg.page < NUM_PAGES) ? cfg.page : 0;
        autoSlide    = cfg.autoSlide;
        autoDimNight = cfg.autoDimNight;
        dayContrast  = (cfg.dayContrast >= 15) ? cfg.dayContrast : 120;
        soundEnabled = cfg.soundEnabled;
        hourlyChime  = cfg.hourlyChime;
        cfg.adm4[sizeof(cfg.adm4) - 1] = '\0';
        cfg.locName[sizeof(cfg.locName) - 1] = '\0';
        char vAdm4[16];
        if (sanitizeAdm4(String(cfg.adm4), vAdm4, sizeof(vAdm4))) strncpy(locAdm4, vAdm4, sizeof(locAdm4));
        if (cfg.locName[0] != '\0') sanitizeLocName(String(cfg.locName), locName, sizeof(locName));
      }
    } else if (f && f.size() == sizeof(ConfigDataOld)) {
      ConfigDataOld cfg;
      if (f.read((uint8_t*)&cfg, sizeof(ConfigDataOld)) == sizeof(ConfigDataOld) && cfg.magic == CFG_MAGIC_OLD) {
        currentPage  = (cfg.page < NUM_PAGES) ? cfg.page : 0;
        autoSlide    = cfg.autoSlide;
        autoDimNight = cfg.autoDimNight;
        dayContrast  = (cfg.dayContrast >= 15) ? cfg.dayContrast : 120;
        soundEnabled = true;
        hourlyChime  = true;
        cfg.adm4[sizeof(cfg.adm4) - 1] = '\0';
        cfg.locName[sizeof(cfg.locName) - 1] = '\0';
        char vAdm4[16];
        if (sanitizeAdm4(String(cfg.adm4), vAdm4, sizeof(vAdm4))) strncpy(locAdm4, vAdm4, sizeof(locAdm4));
        if (cfg.locName[0] != '\0') sanitizeLocName(String(cfg.locName), locName, sizeof(locName));
      }
    }
    if (f) f.close();
  }

  // 2. Meta (Digi-Dex, Pencapaian, Hall of Fame, Generasi)
  bool loadedMeta = false;
  if (fsReady && LittleFS.exists("/meta2.bin")) {
    File f = LittleFS.open("/meta2.bin", "r");
    if (f && f.size() == sizeof(MetaData)) {
      MetaData tmp;
      if (f.read((uint8_t*)&tmp, sizeof(MetaData)) == sizeof(MetaData) && tmp.magic == META_MAGIC) {
        meta = tmp;
        if (meta.gen == 0) meta.gen = 1;
        if (meta.hofCount > HOF_MAX) meta.hofCount = HOF_MAX;
        loadedMeta = true;
      }
    }
    if (f) f.close();
  }
  if (!loadedMeta) {
    memset(&meta, 0, sizeof(meta));
    meta.magic = META_MAGIC;
    meta.gen = 1;
    saveMetaToFS();
  }

  // 3. Data Pet aktif
  bool loadedPet = false;
  if (fsReady && LittleFS.exists("/pet2.bin")) {
    File f = LittleFS.open("/pet2.bin", "r");
    if (f && f.size() == sizeof(PetData)) {
      PetData tmp;
      if (f.read((uint8_t*)&tmp, sizeof(PetData)) == sizeof(PetData) && tmp.magic == PET_MAGIC) {
        pet = tmp;
        if (pet.formId >= NUM_FORMS) pet.formId = 0;
        loadedPet = true;
      }
    }
    if (f) f.close();
  }
  if (!loadedPet) {
    spawnEgg(false);
  } else {
    updateAchievementsAndDex();
  }
}

void applyOfflineElapsedTime() {
  if (offlineTimeApplied) return;

  time_t now = time(nullptr);
  if (now < 1700000000L) return;

  offlineTimeApplied = true;
  if (!pet.alive || pet.frozen) {
    pet.lastEpoch = (uint32_t)now;
    savePetToFS();
    return;
  }

  if (pet.lastEpoch < 1700000000L) {
    pet.lastEpoch = (uint32_t)now;
    savePetToFS();
    return;
  }
  if ((uint32_t)now <= pet.lastEpoch) return;

  uint32_t delta = (uint32_t)now - pet.lastEpoch;
  if (delta > 172800UL) delta = 172800UL;
  if (delta < 30UL) return;

  uint32_t decayDelta = delta;
  if (pet.ageSec < EGG_HATCH_SEC) {
    uint32_t eggRem = EGG_HATCH_SEC - pet.ageSec;
    if (delta <= eggRem) {
      pet.ageSec += delta;
      decayDelta = 0;
    } else {
      pet.ageSec += eggRem;
      decayDelta = delta - eggRem;
    }
  }

  if (decayDelta > 0) {
    float hRate = HUNGER_DECAY_PER_SEC * 0.65f * getHungerEnduranceMul();
    float mRate = MOOD_DECAY_PER_SEC * 0.65f;
    float hDrop = decayDelta * hRate;
    float mDrop = decayDelta * mRate;

    if (pet.hunger >= hDrop) {
      pet.hunger -= hDrop;
      pet.ageSec += decayDelta;
      if (pet.hunger < 15.0f && !pet.hungerFlag) {
        pet.hungerFlag = true;
        pet.careMistakes++;
      }
    } else {
      uint32_t secUntilZero = (hRate > 0.0f) ? (uint32_t)(pet.hunger / hRate) : 0;
      if (secUntilZero > decayDelta) secUntilZero = decayDelta;
      uint32_t rem = decayDelta - secUntilZero;
      pet.hunger = 0.0f;
      if (!pet.hungerFlag) { pet.hungerFlag = true; pet.careMistakes++; }
      if (!pet.sick) {
        pet.sick = true;
        if (!pet.sickFlag) { pet.sickFlag = true; pet.careMistakes++; }
      }

      uint32_t starveRemToDie = (pet.starveSec < SICK_DEATH_SEC) ? (SICK_DEATH_SEC - pet.starveSec) : 0;
      if (rem >= starveRemToDie) {
        pet.ageSec += secUntilZero + starveRemToDie;
        pet.starveSec = SICK_DEATH_SEC;
        pet.alive = false;
        recordHof(meta.gen, pet.formId, 2, pet.ageSec);
        saveMetaToFS();
      } else {
        pet.ageSec += decayDelta;
        pet.starveSec += rem;
      }
    }
    pet.mood = fmaxf(0.0f, pet.mood - mDrop);
  }

  if (pet.ageSec > meta.bestSec) { meta.bestSec = pet.ageSec; saveMetaToFS(); }
  pet.lastEpoch = (uint32_t)now;
  checkEvolution(false);
  savePetToFS();
}

// ===================== BACKUP & RESTORE KODE (DP3-HEX-CRC) =====================
uint16_t calcCrc16(const uint8_t *data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; b++) {
      if (crc & 1) crc = (crc >> 1) ^ 0xA001;
      else         crc >>= 1;
    }
  }
  return crc;
}

void writeU16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; }
void writeU32(uint8_t *p, uint32_t v) {
  p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = (v >> 24) & 0xFF;
}
uint16_t readU16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
uint32_t readU32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

String makeBackupCode() {
  uint8_t b[34];
  b[0] = 3;
  b[1] = (pet.alive ? 1 : 0) | (pet.frozen ? 2 : 0) | (pet.sick ? 4 : 0) | (pet.isTraited ? 8 : 0);
  b[2] = pet.formId;
  b[3] = pet.path;
  b[4] = (uint8_t)roundf(pet.hunger);
  b[5] = (uint8_t)roundf(pet.mood);
  b[6] = (uint8_t)roundf(pet.avgMood);
  b[7] = meta.traitedLevel;
  writeU16(b + 8,  meta.gen);
  writeU16(b + 10, pet.careMistakes);
  writeU32(b + 12, pet.ageSec);
  writeU32(b + 16, pet.starveSec);
  writeU32(b + 20, meta.bestSec);
  writeU32(b + 24, meta.dexMask);
  writeU32(b + 28, meta.achMask);
  uint16_t crc = calcCrc16(b, 32);
  writeU16(b + 32, crc);

  String out = "DP3-";
  out.reserve(74);
  const char hex[] = "0123456789ABCDEF";
  for (int i = 0; i < 34; i++) {
    out += hex[(b[i] >> 4) & 0x0F];
    out += hex[b[i] & 0x0F];
  }
  return out;
}

int hexNibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  return -1;
}

bool restoreBackupCode(String code) {
  code.trim();
  if (!code.startsWith("DP3-") || code.length() != 72) return false;
  uint8_t b[34];
  for (int i = 0; i < 34; i++) {
    int hi = hexNibble(code[4 + i * 2]);
    int lo = hexNibble(code[4 + i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    b[i] = (uint8_t)((hi << 4) | lo);
  }
  if (b[0] != 3) return false;
  if (calcCrc16(b, 32) != readU16(b + 32)) return false;
  if (b[2] >= NUM_FORMS || b[3] > PATH_ROYAL) return false;

  pet.alive        = (b[1] & 1) != 0;
  pet.frozen       = (b[1] & 2) != 0;
  pet.sick         = (b[1] & 4) != 0;
  pet.isTraited    = (b[1] & 8) != 0;
  pet.formId       = b[2];
  pet.path         = b[3];
  pet.hunger       = (b[4] > 100) ? 100.0f : (float)b[4];
  pet.mood         = (b[5] > 100) ? 100.0f : (float)b[5];
  pet.avgMood      = (b[6] > 100) ? 100.0f : (float)b[6];
  pet.hungerFlag   = (pet.hunger < 15.0f);
  pet.sickFlag     = pet.sick;
  meta.traitedLevel= (b[7] > 5) ? 5 : b[7];
  meta.gen         = readU16(b + 8);
  if (meta.gen == 0) meta.gen = 1;
  pet.careMistakes = readU16(b + 10);
  pet.ageSec       = readU32(b + 12);
  pet.starveSec    = readU32(b + 16);
  meta.bestSec     = readU32(b + 20);
  meta.dexMask     = readU32(b + 24) | (1UL << pet.formId);
  meta.achMask     = readU32(b + 28);

  time_t now = time(nullptr);
  pet.lastEpoch = (now > 1700000000L) ? (uint32_t)now : 0;
  offlineTimeApplied = true;
  savePetToFS();
  saveMetaToFS();
  return true;
}

// ===================== STREAMING PARSER JSON BMKG (HEMAT RAM) =====================
long long daysFromCivil(int y, int m, int d) {
  y -= (m <= 2);
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return (long long)era * 146097LL + (long long)doe - 719468LL;
}

const char* weatherShortLabel(int code) {
  if (code == 0) return "CERAH";
  if (code == 1 || code == 2) return "CERAH BRWN";
  if (code == 3) return "BERAWAN";
  if (code == 4) return "MENDUNG";
  if (code == 5 || code == 10) return "KABUR";
  if (code == 45) return "KABUT";
  if (code >= 51 && code <= 55) return "GERIMIS";
  if (code == 60 || code == 61 || code == 80) return "HUJAN RGN";
  if (code == 63 || code == 81) return "HUJAN SDG";
  if (code == 65 || code == 67 || code == 82) return "HUJAN LEBAT";
  if (code >= 95) return "HUJAN PETIR";
  return "BERAWAN";
}

bool findJsonFloatC(const char *obj, const char *keyWithColon, float &out) {
  const char *p = strstr(obj, keyWithColon);
  if (!p) return false;
  p += strlen(keyWithColon);
  while (*p == ' ' || *p == '\t') p++;
  if (!((*p >= '0' && *p <= '9') || *p == '-' || *p == '+')) return false;
  char *endPtr = nullptr;
  float val = strtof(p, &endPtr);
  if (endPtr == p || !isfinite(val)) return false;
  out = val;
  return true;
}

bool findJsonIntC(const char *obj, const char *keyWithColon, int &out) {
  float v = 0;
  if (!findJsonFloatC(obj, keyWithColon, v)) return false;
  out = (int)roundf(v);
  return true;
}

bool findJsonStringC(const char *obj, const char *keyWithColon, char *out, size_t outLen) {
  const char *p = strstr(obj, keyWithColon);
  if (!p || outLen < 2) return false;
  p += strlen(keyWithColon);
  while (*p == ' ' || *p == '\t') p++;
  if (*p != '"') return false;
  p++;
  size_t w = 0;
  while (*p && *p != '"' && w + 1 < outLen) {
    if (*p == '\\' && *(p + 1) != '\0') p++;
    out[w++] = *p++;
  }
  out[w] = '\0';
  return (w > 0);
}

void processBmkgLeaf(const char *obj, long long nowUtcMin, bool hasUtc,
                     long long &bestDiff, WeatherData &cand, bool &found) {
  char dtBuf[24];
  if (!findJsonStringC(obj, "\"utc_datetime\":", dtBuf, sizeof(dtBuf))) return;

  float t = 0.0f, ws = 0.0f;
  int hu = 0, wc = 3;
  if (!findJsonFloatC(obj, "\"t\":", t)) return;
  findJsonIntC(obj, "\"hu\":", hu);
  findJsonFloatC(obj, "\"ws\":", ws);
  findJsonIntC(obj, "\"weather\":", wc);

  bool pick = false;
  long long diff = 0;
  if (!hasUtc) {
    if (!found) pick = true;
  } else {
    int y = 0, mo = 0, d = 0, hh = 0, mm = 0;
    if (sscanf(dtBuf, "%d-%d-%d %d:%d", &y, &mo, &d, &hh, &mm) == 5) {
      long long slotMin = daysFromCivil(y, mo, d) * 1440LL + hh * 60LL + mm;
      diff = slotMin - nowUtcMin;
      if (diff < 0) diff = -diff;
      if (!found || diff < bestDiff) pick = true;
    } else if (!found) {
      pick = true;
    }
  }

  if (pick) {
    cand.tempC = t;
    cand.humidity = hu;
    cand.windKmh = ws;
    cand.code = wc;
    if (!findJsonStringC(obj, "\"weather_desc\":", cand.desc, sizeof(cand.desc))) {
      strncpy(cand.desc, weatherShortLabel(wc), sizeof(cand.desc) - 1);
      cand.desc[sizeof(cand.desc) - 1] = '\0';
    }
    cand.valid = true;
    bestDiff = diff;
    found = true;
  }
}

void fetchWeather() {
  lastWeatherMs = millis();
  if (WiFi.status() != WL_CONNECTED) return;

  String url = String("https://www.bmkg.go.id/publik/cuaca/") + locAdm4;

  BearSSL::WiFiClientSecure sclient;
  sclient.setInsecure();
  sclient.setTimeout(5000);

  HTTPClient http;
  http.useHTTP10(true);
  http.setTimeout(6000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

  if (!http.begin(sclient, url)) {
    Serial.println(F("[BMKG] http.begin gagal"));
    return;
  }

  int httpCode = http.GET();
  if (httpCode != HTTP_CODE_OK) {
    Serial.printf("[BMKG] HTTP error: %d\n", httpCode);
    http.end();
    return;
  }

  time_t nowEpoch = time(nullptr);
  bool hasUtc = (nowEpoch >= 1700000000L);
  long long nowUtcMin = (long long)(nowEpoch / 60);

  WeatherData cand;
  memset(&cand, 0, sizeof(cand));
  long long bestDiff = 0;
  bool found = false;

  static char objBuf[640];
  size_t objLen = 0;
  bool inObj = false, overflow = false, inStr = false, esc = false;

  WiFiClient *stream = http.getStreamPtr();
  int remaining = http.getSize();
  uint8_t chunk[128];
  unsigned long startMs = millis();

  while ((http.connected() || stream->available() > 0) &&
         (remaining != 0) &&
         (millis() - startMs < 8000UL)) {
    int avail = stream->available();
    if (avail > 0) {
      int toRead = (avail > (int)sizeof(chunk)) ? (int)sizeof(chunk) : avail;
      if (remaining > 0 && toRead > remaining) toRead = remaining;
      int n = stream->readBytes(chunk, toRead);
      if (remaining > 0) remaining -= n;
      for (int i = 0; i < n; i++) {
        char c = (char)chunk[i];
        if (inStr) {
          if (esc) esc = false;
          else if (c == '\\') esc = true;
          else if (c == '"') inStr = false;
          if (inObj && !overflow && objLen < sizeof(objBuf) - 1) objBuf[objLen++] = c;
          continue;
        }
        if (c == '"') {
          inStr = true;
          if (inObj && !overflow && objLen < sizeof(objBuf) - 1) objBuf[objLen++] = c;
          continue;
        }
        if (c == '{') {
          inObj = true;
          overflow = false;
          objLen = 0;
          continue;
        }
        if (c == '}' && inObj) {
          if (!overflow && objLen > 0) {
            objBuf[objLen] = '\0';
            processBmkgLeaf(objBuf, nowUtcMin, hasUtc, bestDiff, cand, found);
          }
          inObj = false;
          objLen = 0;
          continue;
        }
        if (inObj && !overflow) {
          if (objLen < sizeof(objBuf) - 1) objBuf[objLen++] = c;
          else overflow = true;
        }
      }
      yield();
    } else {
      delay(2);
      yield();
    }
  }
  http.end();

  if (found) {
    struct tm ti;
    cand.isDay = getLocalClock(ti) ? ((ti.tm_hour >= 6 && ti.tm_hour < 18) ? 1 : 0) : 1;
    wx = cand;
    Serial.printf("[BMKG] OK: %.1fC %d%% %s (code %d)\n", wx.tempC, wx.humidity, wx.desc, wx.code);
  } else {
    Serial.println(F("[BMKG] Gagal parsing data cuaca"));
  }
}

// ===================== AKSI & SIMULASI PET =====================
void feedPet() {
  if (!pet.alive || pet.frozen) return;
  pet.hunger = fminf(100.0f, pet.hunger + 42.0f);
  pet.mood   = fminf(100.0f, pet.mood + 10.0f);
  pet.sick = false;
  pet.sickFlag = false;
  sickBeepSent = false;
  if (pet.hunger >= 40.0f) { pet.hungerFlag = false; lowHungerBeepSent = false; }
  pet.starveSec = 0;

  previewFormId = -1;
  petActionType = 1;
  petActionUntilMs = millis() + 3600UL;
  currentPage = 1;
  lastSlideMs = millis();
  showSplash = false;
  buzFeed();
  savePetToFS();
}

void playPet() {
  if (!pet.alive || pet.frozen) return;
  pet.mood = fminf(100.0f, pet.mood + 30.0f);
  previewFormId = -1;
  petActionType = 2;
  petActionUntilMs = millis() + 3400UL;
  currentPage = 1;
  lastSlideMs = millis();
  showSplash = false;
  buzPlay();
  savePetToFS();
}

void toggleCryo() {
  if (!pet.alive) return;
  pet.frozen = !pet.frozen;
  previewFormId = -1;
  currentPage = 1;
  lastSlideMs = millis();
  showSplash = false;
  buzCryo(pet.frozen);
  savePetToFS();
}

void updatePetSimulation(float dtSec) {
  if (!pet.alive || pet.frozen) return;

  static float secAcc = 0.0f;
  static uint8_t minTick = 0;
  secAcc += dtSec;
  while (secAcc >= 1.0f) {
    secAcc -= 1.0f;
    pet.ageSec++;
    if (pet.ageSec > meta.bestSec) meta.bestSec = pet.ageSec;

    minTick++;
    if (minTick >= 60) {
      minTick = 0;
      pet.avgMood = pet.avgMood * 0.995f + pet.mood * 0.005f;
    }

    if (pet.hunger <= 0.01f && pet.ageSec >= EGG_HATCH_SEC) {
      if (!pet.sick) {
        pet.sick = true;
        if (!pet.sickFlag) {
          pet.sickFlag = true;
          pet.careMistakes++;
        }
        if (!sickBeepSent) {
          sickBeepSent = true;
          buzAlert();
        }
        savePetToFS();
      }
      pet.starveSec++;
      if (pet.starveSec >= SICK_DEATH_SEC) {
        pet.alive = false;
        buzDead();
        recordHof(meta.gen, pet.formId, 2, pet.ageSec);
        saveMetaToFS();
        savePetToFS();
        return;
      }
    } else {
      pet.starveSec = 0;
    }

    checkEvolution(true);
    if (!pet.alive) return;
  }

  if (pet.ageSec < EGG_HATCH_SEC) return;

  float sleepMul = isNightSleepTime() ? 0.33f : 1.0f;
  pet.hunger = fmaxf(0.0f, pet.hunger - dtSec * HUNGER_DECAY_PER_SEC * sleepMul * getHungerEnduranceMul());
  pet.mood   = fmaxf(0.0f, pet.mood   - dtSec * MOOD_DECAY_PER_SEC   * sleepMul);

  if (pet.hunger < 25.0f && !lowHungerBeepSent) {
    lowHungerBeepSent = true;
    buzAlert();
  }
  if (pet.hunger < 15.0f && !pet.hungerFlag) {
    pet.hungerFlag = true;
    pet.careMistakes++;
    savePetToFS();
  }
}

// ===================== KONTRAS & HELPER GRAFIS OLED =====================
void updateDisplayContrast() {
  uint8_t target = (autoDimNight && isNightDimTime()) ? 14 : dayContrast;
  if (target != appliedContrast) {
    display.ssd1306_command(SSD1306_SETCONTRAST);
    display.ssd1306_command(target);
    appliedContrast = target;
  }
}

void drawPageDots(uint8_t activePage) {
  // 3 indikator halaman di bawah tengah (y=62)
  const int16_t xs[NUM_PAGES] = { 56, 64, 72 };
  for (uint8_t i = 0; i < NUM_PAGES; i++) {
    if (i == activePage) display.fillRect(xs[i] - 1, 62, 4, 2, SSD1306_WHITE);
    else                 display.drawPixel(xs[i], 62, SSD1306_WHITE);
  }
}

void drawWifiSignal(int16_t x) {
  if (netOnline) {
    int bars = 1;
    if (lastRssi > -55) bars = 4;
    else if (lastRssi > -67) bars = 3;
    else if (lastRssi > -78) bars = 2;

    for (int i = 0; i < 4; i++) {
      int h = 3 + i * 2;
      int bx = x + i * 5;
      int by = 13 - h;
      if (i < bars) display.fillRect(bx, by, 3, h, SSD1306_WHITE);
      else          display.drawRect(bx, by, 3, h, SSD1306_WHITE);
    }
  } else {
    display.setTextSize(1);
    display.setCursor(x + 1, 4);
    display.print(isAPMode ? F("AP") : F("OFF"));
  }
}

void drawDropletIcon(int16_t x, int16_t y) {
  // Ikon tetes air mini 5x7 px untuk indikator kelembapan udara
  display.drawPixel(x + 2, y, SSD1306_WHITE);
  display.drawFastHLine(x + 1, y + 1, 3, SSD1306_WHITE);
  display.drawFastHLine(x + 1, y + 2, 3, SSD1306_WHITE);
  display.drawFastHLine(x,     y + 3, 5, SSD1306_WHITE);
  display.drawFastHLine(x,     y + 4, 5, SSD1306_WHITE);
  display.drawFastHLine(x,     y + 5, 5, SSD1306_WHITE);
  display.drawFastHLine(x + 1, y + 6, 3, SSD1306_WHITE);
  display.drawPixel(x + 1, y + 4, SSD1306_BLACK); // kilau mini
}

void drawSprite2x(uint8_t formId, uint8_t frame, int16_t x, int16_t y, bool flipX) {
  if (formId >= NUM_FORMS) formId = 0;
  frame &= 1;
  for (uint8_t r = 0; r < 16; r++) {
    uint16_t bits = pgm_read_word(&SPRITES[formId][frame][r]);
    if (!bits) continue;
    int16_t py = y + r * 2;
    if (py < 16 || py > 62) continue;
    for (uint8_t c = 0; c < 16; c++) {
      if (bits & (0x8000 >> c)) {
        uint8_t dc = flipX ? (15 - c) : c;
        display.fillRect(x + dc * 2, py, 2, 2, SSD1306_WHITE);
      }
    }
  }
}

void drawWeatherIconLarge(int16_t cx, int16_t cy, unsigned long tMs) {
  int c = wx.valid ? wx.code : 1;
  bool isRain  = (c >= 51 && c <= 67) || (c >= 80 && c <= 82);
  bool isStorm = (c >= 95);
  bool isCloud = (c >= 2 && c <= 48) || isRain || isStorm;

  if (!isCloud) {
    if (wx.isDay) {
      // Matahari besar berputar halus
      display.fillCircle(cx, cy, 6, SSD1306_WHITE);
      float baseA = (tMs / 650.0f);
      for (int i = 0; i < 8; i++) {
        float a = baseA + i * 0.7854f;
        display.drawLine(cx + cosf(a) * 9, cy + sinf(a) * 9, cx + cosf(a) * 12, cy + sinf(a) * 12, SSD1306_WHITE);
      }
    } else {
      // Bulan sabit besar + bintang kecil berkelip
      display.fillCircle(cx, cy, 8, SSD1306_WHITE);
      display.fillCircle(cx + 4, cy - 3, 7, SSD1306_BLACK);
      if ((tMs / 500) & 1) display.drawPixel(cx + 9, cy - 8, SSD1306_WHITE);
      else                 display.drawPixel(cx - 10, cy + 7, SSD1306_WHITE);
    }
  } else {
    // Awan besar proporsional di sisi kiri zona biru
    int16_t ay = (isRain || isStorm) ? (cy - 4) : cy;
    display.fillCircle(cx - 7, ay + 1, 5, SSD1306_WHITE);
    display.fillCircle(cx,     ay - 3, 7, SSD1306_WHITE);
    display.fillCircle(cx + 8, ay + 1, 5, SSD1306_WHITE);
    display.fillRect(cx - 8, ay + 1, 17, 6, SSD1306_WHITE);

    if (isRain || isStorm) {
      int step = (tMs / 150) % 5;
      for (int i = 0; i < 4; i++) {
        int16_t rx = cx - 8 + i * 5;
        int16_t ry = ay + 9 + ((step + i) % 5) * 2;
        if (ry <= 54) display.drawLine(rx, ry, rx - 1, ry + 3, SSD1306_WHITE);
      }
    }
    if (isStorm && ((tMs / 250) % 4 == 0)) {
      display.drawLine(cx + 1, ay + 7, cx - 3, ay + 13, SSD1306_WHITE);
      display.drawLine(cx - 3, ay + 13, cx + 2, ay + 13, SSD1306_WHITE);
      display.drawLine(cx + 2, ay + 13, cx - 2, ay + 19, SSD1306_WHITE);
    }
  }
}

// ===================== HALAMAN 0: JAM DIGITAL + SINYAL WI-FI =====================
void drawPageClock(unsigned long tMs, int8_t ox, int8_t oy) {
  struct tm ti;
  bool hasTime = getLocalClock(ti);

  // --- AREA KUNING (y = 0..15): Tanggal + Alert Pet + Bar Sinyal Wi-Fi ---
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(1, 4);
  if (hasTime) {
    char dBuf[20];
    snprintf(dBuf, sizeof(dBuf), "%s %02d %s %04d",
             DAYS_ID[ti.tm_wday], ti.tm_mday, MONTHS_ID[ti.tm_mon], ti.tm_year + 1900);
    display.print(dBuf);
  } else {
    display.print(F("SYNC NTP..."));
  }

  bool showAlert = (!pet.alive || pet.sick || (!pet.frozen && pet.hunger < 25.0f));
  if (showAlert && ((tMs / 350) & 1)) {
    display.fillRect(96, 3, 7, 9, SSD1306_WHITE);
    display.setTextColor(SSD1306_BLACK);
    display.setCursor(97, 4);
    display.print(!pet.alive ? 'X' : (pet.sick ? '+' : '!'));
    display.setTextColor(SSD1306_WHITE);
  }

  drawWifiSignal(109);

  // --- AREA BIRU (y = 16..63): Jam besar + Detik sejajar + Bar 60 detik ---
  if (hasTime) {
    char hh[4], mm[4], ss[4];
    snprintf(hh, sizeof(hh), "%02d", ti.tm_hour);
    snprintf(mm, sizeof(mm), "%02d", ti.tm_min);
    snprintf(ss, sizeof(ss), "%02d", ti.tm_sec);

    int16_t baseX = 7 + ox;
    int16_t baseY = 22 + oy;

    // Jam (HH) ukuran 3
    display.setTextSize(3);
    display.setCursor(baseX, baseY);
    display.print(hh);

    // Titik dua ringkas (berkedip tiap 0.5 detik)
    if (!((tMs / 500) & 1)) {
      display.fillRect(baseX + 39, baseY + 5,  3, 3, SSD1306_WHITE);
      display.fillRect(baseX + 39, baseY + 14, 3, 3, SSD1306_WHITE);
    }

    // Menit (MM) ukuran 3
    display.setCursor(baseX + 46, baseY);
    display.print(mm);

    // Detik (SS) ukuran 2 rata bawah sejajar dengan HH:MM
    display.setTextSize(2);
    display.setCursor(baseX + 88, baseY + 7);
    display.print(ss);

    // Garis progress 60 detik tepat di bawah blok jam
    display.drawRect(baseX, 49 + oy, 112, 5, SSD1306_WHITE);
    int16_t pw = (int16_t)((ti.tm_sec * 108) / 59);
    if (pw > 0) display.fillRect(baseX + 2, 50 + oy, pw, 3, SSD1306_WHITE);
  } else {
    display.setTextSize(2);
    display.setCursor(24, 31);
    display.print(F("--:--:--"));
  }

  drawPageDots(0);
}

// ===================== HALAMAN 1: DIGIPET =====================
void drawPagePet(unsigned long tMs, int8_t ox, int8_t oy) {
  bool inPreview = (previewFormId >= 0 && tMs < previewUntilMs);
  if (!inPreview) previewFormId = -1;

  // --- AREA KUNING (y = 0..15) ---
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);

  if (inPreview) {
    display.setCursor(0, 4);
    display.print(F("PRV:"));
    display.print(FORMS[previewFormId].name);
    const char* pTag = PATH_LABELS[FORMS[previewFormId].path];
    char shortP[4] = { pTag[0], pTag[1], pTag[2], '\0' };
    display.setCursor(SCREEN_WIDTH - 18, 4);
    display.print(shortP);
  } else {
    display.setCursor(0, 4); display.print('F');
    display.drawRect(7, 4, 34, 7, SSD1306_WHITE);
    int16_t fw = (int16_t)((pet.hunger / 100.0f) * 30.0f);
    if (fw > 0) display.fillRect(9, 6, fw, 3, SSD1306_WHITE);

    display.setCursor(45, 4); display.print('M');
    display.drawRect(52, 4, 34, 7, SSD1306_WHITE);
    int16_t mw = (int16_t)((pet.mood / 100.0f) * 30.0f);
    if (mw > 0) display.fillRect(54, 6, mw, 3, SSD1306_WHITE);

    char aBuf[10];
    if (!pet.alive) strcpy(aBuf, "R.I.P");
    else if (pet.frozen) strcpy(aBuf, "CRYO");
    else if (pet.sick) strcpy(aBuf, "SAKIT");
    else if (FORMS[pet.formId].stage == 0) strcpy(aBuf, "EGG");
    else {
      char tmp[6];
      formatAgeShort(pet.ageSec, tmp, sizeof(tmp));
      snprintf(aBuf, sizeof(aBuf), "U:%s", tmp);
    }
    display.setCursor(SCREEN_WIDTH - (int16_t)strlen(aBuf) * 6, 4);
    display.print(aBuf);
  }

  // --- AREA BIRU (y = 16..63) ---
  display.drawFastHLine(12, 59, 104, SSD1306_WHITE);

  if (inPreview) {
    uint8_t frm = (tMs / 420) & 1;
    int8_t bob = (int8_t)(sinf(tMs * 0.008f) * 1.5f);
    int16_t sx = 48 + ox;
    int16_t sy = 26 + oy + bob;
    drawSprite2x((uint8_t)previewFormId, frm, sx, sy, false);
    if (FORMS[previewFormId].stage == 6) {
      float a = tMs * 0.004f;
      display.drawPixel(sx + 16 + (int16_t)(cosf(a) * 20), sy + 14 + (int16_t)(sinf(a) * 12), SSD1306_WHITE);
      display.drawPixel(sx + 16 + (int16_t)(cosf(a + 3.14f) * 20), sy + 14 + (int16_t)(sinf(a + 3.14f) * 12), SSD1306_WHITE);
    }
    display.setCursor(2, 19);
    display.print(STAGE_LABELS[FORMS[previewFormId].stage]);
    drawPageDots(1);
    return;
  }

  if (!pet.alive) {
    int16_t cx = 64 + ox;
    display.drawRoundRect(cx - 12, 33, 24, 26, 8, SSD1306_WHITE);
    display.fillRect(cx - 12, 53, 24, 6, SSD1306_BLACK);
    display.drawFastVLine(cx - 12, 45, 14, SSD1306_WHITE);
    display.drawFastVLine(cx + 11, 45, 14, SSD1306_WHITE);
    display.setCursor(cx - 8, 43);
    display.print(F("RIP"));

    int16_t gx = cx + 26;
    int16_t gy = 30 + (int16_t)(sinf(tMs * 0.005f) * 4.0f);
    display.fillCircle(gx, gy, 5, SSD1306_WHITE);
    display.fillRect(gx - 5, gy, 11, 5, SSD1306_WHITE);
    display.drawPixel(gx - 2, gy - 1, SSD1306_BLACK);
    display.drawPixel(gx + 2, gy - 1, SSD1306_BLACK);

    char bStr[14], bTmp[6];
    formatAgeShort(meta.bestSec, bTmp, sizeof(bTmp));
    snprintf(bStr, sizeof(bStr), "BEST:%s", bTmp);
    display.setCursor(2, 19);
    display.print(bStr);

    drawPageDots(1);
    return;
  }

  uint8_t stg = FORMS[pet.formId].stage;
  bool activeAction = (tMs < petActionUntilMs);
  bool sleeping = !pet.frozen && !pet.sick && isNightSleepTime() && !activeAction;
  bool twilight = (pet.ageSec >= TWILIGHT_START_SEC);
  bool rainyWx  = wx.valid && ((wx.code >= 51 && wx.code <= 67) || (wx.code >= 80));
  bool hotWx    = wx.valid && wx.isDay && wx.tempC >= 33.0f;

  if (!pet.frozen && !sleeping && !pet.sick && !activeAction && stg > 0) {
    petPosX += petDir * 0.25f;
    if (petPosX > 66.0f) { petPosX = 66.0f; petDir = -1; }
    if (petPosX < 30.0f) { petPosX = 30.0f; petDir = 1; }
  } else if (pet.frozen || stg == 0 || activeAction) {
    petPosX = 48.0f;
    petDir = 1;
  }

  uint8_t frm = pet.frozen ? 0 : (sleeping ? 0 : ((tMs / (activeAction ? 200 : 480)) & 1));
  int8_t bobY = (pet.frozen || sleeping || stg == 0) ? 0
                : (int8_t)(sinf(tMs * (activeAction ? 0.018f : 0.006f)) * (activeAction ? 3.0f : 1.0f));
  int16_t sx = (int16_t)petPosX + ox;
  int16_t sy = 26 + oy + bobY;
  bool flipX = (petDir < 0);

  drawSprite2x(pet.formId, frm, sx, sy, flipX);

  if ((stg == 6 || twilight) && !pet.frozen) {
    float a = tMs * 0.0045f;
    for (int i = 0; i < 3; i++) {
      float ang = a + i * 2.094f;
      int16_t px = sx + 16 + (int16_t)(cosf(ang) * 21.0f);
      int16_t py = sy + 14 + (int16_t)(sinf(ang) * 11.0f);
      if (py >= 17 && py <= 57) display.drawPixel(px, py, SSD1306_WHITE);
    }
  }

  if (pet.frozen) {
    display.drawRoundRect(sx - 5, 19, 42, 40, 8, SSD1306_WHITE);
    display.drawFastHLine(sx - 5, 24, 42, SSD1306_WHITE);
    display.drawFastHLine(sx - 5, 54, 42, SSD1306_WHITE);
    display.setCursor(2, 19); display.print(F("PAUSE"));
  }
  else if (activeAction && petActionType == 1) {
    unsigned long rem = petActionUntilMs - tMs;
    int16_t mx = sx + 36, my = 44;
    if (rem > 2400UL) {
      display.fillCircle(mx, my, 5, SSD1306_WHITE);
      display.drawFastHLine(mx + 4, my, 4, SSD1306_WHITE);
      display.drawPixel(mx + 8, my - 1, SSD1306_WHITE);
      display.drawPixel(mx + 8, my + 1, SSD1306_WHITE);
    } else if (rem > 1200UL) {
      display.fillCircle(mx + 1, my, 3, SSD1306_WHITE);
      display.drawFastHLine(mx + 4, my, 4, SSD1306_WHITE);
    } else {
      display.drawFastHLine(mx + 3, my, 5, SSD1306_WHITE);
    }
    display.setCursor(2, 19); display.print(F("NYAM!"));
  }
  else if (activeAction && petActionType == 2) {
    int16_t wxPos = sx + 34 + (int16_t)((tMs / 40) % 28);
    if (wxPos < 122) {
      display.drawLine(wxPos, 36, wxPos + 4, 40, SSD1306_WHITE);
      display.drawLine(wxPos + 4, 40, wxPos, 44, SSD1306_WHITE);
      display.drawLine(wxPos + 3, 38, wxPos + 6, 40, SSD1306_WHITE);
      display.drawLine(wxPos + 6, 40, wxPos + 3, 42, SSD1306_WHITE);
    }
    display.setCursor(2, 19); display.print(F("LATIH!"));
  }
  else if (activeAction && (petActionType == 3 || petActionType == 4)) {
    if ((tMs / 150) & 1) display.drawRect(sx - 3, sy - 2, 38, 35, SSD1306_WHITE);
    display.setCursor(2, 19);
    display.print(petActionType == 4 ? F("REBORN!") : F("EVOLUSI!"));
  }
  else if (pet.sick) {
    if ((tMs / 350) & 1) {
      int16_t kx = sx + 36, ky = 26;
      display.fillCircle(kx, ky, 4, SSD1306_WHITE);
      display.fillRect(kx - 2, ky + 3, 5, 3, SSD1306_WHITE);
      display.drawPixel(kx - 2, ky, SSD1306_BLACK);
      display.drawPixel(kx + 2, ky, SSD1306_BLACK);
    }
    display.setCursor(2, 19); display.print(F("OBATI!"));
  }
  else if (sleeping) {
    int zOff = (tMs / 450) % 3;
    display.setCursor(sx + 34, 28 - zOff * 3);
    display.print(zOff == 2 ? F("Zzz") : (zOff == 1 ? F("Zz") : F("Z")));
  }
  else if (!netOnline) {
    display.setCursor(2, 19); display.print(F("NO NET?"));
  }
  else if (pet.hunger < 25.0f) {
    if ((tMs / 400) & 1) { display.setCursor(2, 19); display.print(F("LAPAR!")); }
  }
  else if (twilight) {
    display.setCursor(2, 19); display.print(F("SENJA"));
  }
  else if (stg == 0) {
    display.setCursor(2, 19);
    display.print(pet.isTraited ? F("ROYAL") : F("TETAS.."));
  }
  else if (rainyWx) {
    int st = (tMs / 120) % 10;
    for (int i = 0; i < 4; i++) {
      int16_t rx = (i < 2) ? (8 + i * 14) : (98 + (i - 2) * 14);
      int16_t ry = 18 + ((st * 4 + i * 11) % 38);
      display.drawLine(rx, ry, rx - 1, ry + 3, SSD1306_WHITE);
    }
    display.setCursor(2, 19); display.print(F("HUJAN"));
  }
  else if (hotWx) {
    int16_t swY = 26 + ((tMs / 250) % 6);
    display.drawPixel(sx + 34, swY, SSD1306_WHITE);
    display.drawPixel(sx + 34, swY + 1, SSD1306_WHITE);
    display.setCursor(2, 19); display.print(F("PANAS"));
  }
  else {
    display.setCursor(2, 19);
    display.print(FORMS[pet.formId].name);
  }

  drawPageDots(1);
}

// ===================== HALAMAN 2: CUACA MINIMALIS & LEGA (OPSI 1) =====================
void drawPageWeather(unsigned long tMs, int8_t ox, int8_t oy) {
  // --- AREA KUNING (y = 0..15): Nama Daerah + Ikon Tetes Kelembapan % ---
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(1, 4);
  display.print(locName);

  if (wx.valid) {
    char hBuf[8];
    snprintf(hBuf, sizeof(hBuf), "%d%%", wx.humidity);
    int16_t hX = SCREEN_WIDTH - (int16_t)strlen(hBuf) * 6 - 1;
    drawDropletIcon(hX - 7, 4);
    display.setCursor(hX, 4);
    display.print(hBuf);
  }

  // --- AREA BIRU (y = 16..63): Ikon Cuaca Besar + Suhu Besar + Peluang Hujan ---
  if (!wx.valid) {
    display.setCursor(20, 34);
    display.print(F("MEMUAT CUACA..."));
    drawPageDots(2);
    return;
  }

  // Ikon cuaca besar rata tengah vertikal di sisi kiri
  drawWeatherIconLarge(25 + ox, 36 + oy, tMs);

  // Suhu bulat besar di kanan atas (ukuran 3 untuk 1-2 digit, otomatis 2 jika 3+ char)
  char tBuf[8];
  snprintf(tBuf, sizeof(tBuf), "%d", (int)roundf(wx.tempC));
  uint8_t tLen = (uint8_t)strlen(tBuf);
  int16_t rx = 54 + ox;

  if (tLen <= 2) {
    display.setTextSize(3);
    display.setCursor(rx, 20 + oy);
    display.print(tBuf);

    int16_t degX = rx + tLen * 18 + 3;
    display.drawCircle(degX, 23 + oy, 2, SSD1306_WHITE);
    display.setCursor(degX + 6, 20 + oy);
    display.print('C');
  } else {
    display.setTextSize(2);
    display.setCursor(rx, 24 + oy);
    display.print(tBuf);

    int16_t degX = rx + tLen * 12 + 3;
    display.drawCircle(degX, 26 + oy, 2, SSD1306_WHITE);
    display.setCursor(degX + 5, 24 + oy);
    display.print('C');
  }

  // 1 baris kondisi cuaca singkat di bawah suhu (BMKG)
  display.setTextSize(1);
  display.setCursor(rx, 47 + oy);
  display.print(weatherShortLabel(wx.code));

  drawPageDots(2);
}

void drawSplashIp() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(10, 4);
  display.print(isAPMode ? F("AP: DigiPet-8266") : F("DIGIPET READY"));

  display.setCursor(6, 20);
  display.print(F("Dashboard & Digi-Dex:"));
  display.setCursor(6, 33);
  display.print(F("http://"));
  display.print(localIpStr);
  display.setCursor(6, 48);
  display.print(isAPMode ? F("Pass: 12345678") : F("atau deskpet.local"));
  display.display();
}

// ===================== TOMBOL FISIK FLASH (GPIO 0 / D3) =====================
void handleFlashButton(unsigned long now) {
  bool pressed = (digitalRead(FLASH_BTN) == LOW);
  if (pressed && !btnPrev) {
    btnDownMs = now;
    btnHoldFired = false;
    btnReviveFired = false;
  } else if (pressed && btnPrev) {
    unsigned long held = now - btnDownMs;
    if (!pet.alive && held >= 3000UL && !btnReviveFired) {
      btnReviveFired = true;
      spawnEgg(false);
      currentPage = 1;
      showSplash = false;
    } else if (pet.alive && !pet.frozen && held >= 1000UL && !btnHoldFired) {
      btnHoldFired = true;
      feedPet();
    }
  } else if (!pressed && btnPrev) {
    unsigned long held = now - btnDownMs;
    if (held >= 40UL && held < 800UL && !btnHoldFired && !btnReviveFired) {
      showSplash = false;
      previewFormId = -1;
      currentPage = (currentPage + 1) % NUM_PAGES;
      lastSlideMs = now;
      buzClick();
    }
  }
  btnPrev = pressed;
}

// ===================== HELPER PROGRESS EVOLUSI UNTUK WEB =====================
void getEvoProgress(char *txt, size_t len, uint8_t &pct) {
  if (!pet.alive) {
    snprintf(txt, len, "Mati · Tetaskan telur baru");
    pct = 0;
    return;
  }
  uint32_t thresholds[7] = {
    EGG_HATCH_SEC, 86400UL, 7UL * 86400UL, 30UL * 86400UL,
    90UL * 86400UL, 210UL * 86400UL, MAX_LIFE_SEC
  };
  const char* nextNames[7] = {
    "Menetas", "Rookie", "Champion", "Ultimate", "Mega", "Ultra", "Reinkarnasi"
  };

  uint8_t stg = FORMS[pet.formId].stage;
  uint32_t startS = (stg == 0) ? 0UL : thresholds[stg - 1];
  uint32_t endS   = thresholds[stg];
  uint32_t span   = (endS > startS) ? (endS - startS) : 1UL;
  uint32_t prog   = (pet.ageSec > startS) ? (pet.ageSec - startS) : 0UL;
  if (prog > span) prog = span;
  pct = (uint8_t)((prog * 100UL) / span);

  uint32_t rem = (endS > pet.ageSec) ? (endS - pet.ageSec) : 0UL;
  char rBuf[12];
  formatAgeShort(rem, rBuf, sizeof(rBuf));
  snprintf(txt, len, "Menuju %s (%s lagi)", nextNames[stg], rBuf);
}

// ===================== WEB SERVER ROUTES =====================
void setupRoutes() {
  server.on("/", HTTP_GET, []() {
    showSplash = false;
    server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
  });

  server.on("/feed", HTTP_GET, []() { feedPet(); server.send(204, "text/plain", ""); });
  server.on("/play", HTTP_GET, []() { playPet(); server.send(204, "text/plain", ""); });
  server.on("/cryo", HTTP_GET, []() { toggleCryo(); server.send(204, "text/plain", ""); });

  server.on("/revive", HTTP_GET, []() {
    if (!pet.alive) {
      spawnEgg(false);
      currentPage = 1;
      lastSlideMs = millis();
      showSplash = false;
    }
    server.send(204, "text/plain", "");
  });

  server.on("/preview", HTTP_GET, []() {
    if (server.hasArg("id")) {
      int id = server.arg("id").toInt();
      bool allowPeek = server.hasArg("peek");
      if (id >= 0 && id < NUM_FORMS && (allowPeek || ((meta.dexMask >> id) & 1UL))) {
        previewFormId = (int8_t)id;
        previewUntilMs = millis() + 8000UL;
        currentPage = 1;
        lastSlideMs = millis();
        showSplash = false;
      }
    }
    server.send(204, "text/plain", "");
  });

  server.on("/wx", HTTP_GET, []() {
    reqWeatherNow = true;
    server.send(204, "text/plain", "");
  });

  server.on("/beep", HTTP_GET, []() {
    buzTest();
    server.send(204, "text/plain", "");
  });

  server.on("/backup", HTTP_GET, []() {
    server.send(200, "text/plain", makeBackupCode());
  });

  server.on("/restore", HTTP_GET, []() {
    if (!server.hasArg("code") || !restoreBackupCode(server.arg("code"))) {
      server.send(400, "text/plain", "KODE TIDAK VALID");
      return;
    }
    server.send(200, "text/plain", "OK");
  });

  server.on("/set", HTTP_GET, []() {
    bool saveCfg = false;
    if (server.hasArg("page")) {
      int p = server.arg("page").toInt();
      if (p >= 0 && p < NUM_PAGES) { currentPage = (uint8_t)p; lastSlideMs = millis(); showSplash = false; saveCfg = true; }
    }
    if (server.hasArg("auto")) { autoSlide = !autoSlide; lastSlideMs = millis(); saveCfg = true; }
    if (server.hasArg("dim"))  { autoDimNight = !autoDimNight; saveCfg = true; }
    if (server.hasArg("snd"))  { soundEnabled = !soundEnabled; if (!soundEnabled) buzStop(); saveCfg = true; }
    if (server.hasArg("chm"))  { hourlyChime = !hourlyChime; saveCfg = true; }
    if (server.hasArg("con")) {
      int c = server.arg("con").toInt();
      if (c < 15) c = 15;
      if (c > 255) c = 255;
      dayContrast = (uint8_t)c;
      saveCfg = true;
    }
    if (server.hasArg("adm4")) {
      char cAdm4[16];
      if (sanitizeAdm4(server.arg("adm4"), cAdm4, sizeof(cAdm4))) {
        strncpy(locAdm4, cAdm4, sizeof(locAdm4));
        saveCfg = true;
        reqWeatherNow = true;
      } else {
        server.send(400, "text/plain", "Kode ADM4 tidak valid");
        return;
      }
    }
    if (server.hasArg("loc")) {
      sanitizeLocName(server.arg("loc"), locName, sizeof(locName));
      saveCfg = true;
    }
    if (saveCfg) saveSettingsToFS();
    server.send(204, "text/plain", "");
  });

  // Endpoint Digi-Dex + Sprite Hex (chunked transfer agar hemat RAM ESP8266)
  server.on("/dex", HTTP_GET, []() {
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "application/json", "");

    char head[96];
    snprintf(head, sizeof(head), "{\"dex\":%lu,\"ach\":%lu,\"bonus\":%u,\"forms\":[",
             (unsigned long)meta.dexMask, (unsigned long)meta.achMask,
             (unsigned)(meta.traitedLevel * 5));
    server.sendContent(head);

    char item[320];
    for (uint8_t i = 0; i < NUM_FORMS; i++) {
      char h0[65], h1[65];
      for (uint8_t r = 0; r < 16; r++) {
        snprintf(h0 + r * 4, 5, "%04X", pgm_read_word(&SPRITES[i][0][r]));
        snprintf(h1 + r * 4, 5, "%04X", pgm_read_word(&SPRITES[i][1][r]));
      }
      snprintf(item, sizeof(item),
               "%s{\"n\":\"%s\",\"s\":\"%s\",\"p\":\"%s\",\"h\":\"%s\",\"f\":[\"%s\",\"%s\"]}",
               (i > 0 ? "," : ""),
               FORMS[i].name,
               STAGE_LABELS[FORMS[i].stage],
               PATH_LABELS[FORMS[i].path],
               FORMS[i].hint,
               h0, h1);
      server.sendContent(item);
    }

    server.sendContent(F("],\"achs\":["));
    for (uint8_t i = 0; i < NUM_ACHIEVEMENTS; i++) {
      snprintf(item, sizeof(item), "%s\"%s\"", (i > 0 ? "," : ""), ACH_NAMES[i]);
      server.sendContent(item);
    }

    server.sendContent(F("],\"hof\":["));
    for (uint8_t i = 0; i < meta.hofCount; i++) {
      uint8_t fid = (meta.hof[i].formId < NUM_FORMS) ? meta.hof[i].formId : 0;
      snprintf(item, sizeof(item), "%s{\"g\":%u,\"n\":\"%s\",\"d\":%u,\"r\":%u}",
               (i > 0 ? "," : ""), meta.hof[i].gen, FORMS[fid].name,
               meta.hof[i].days, meta.hof[i].reason);
      server.sendContent(item);
    }

    server.sendContent(F("]}"));
    server.sendContent("");
  });

  server.on("/state", HTTP_GET, []() {
    struct tm ti;
    char clk[8] = "--:--";
    if (getLocalClock(ti)) snprintf(clk, sizeof(clk), "%02d:%02d", ti.tm_hour, ti.tm_min);

    char ageS[10], bestS[10], wxS[64], evoTxt[48];
    uint8_t evoPct = 0;
    formatAgeShort(pet.ageSec, ageS, sizeof(ageS));
    formatAgeShort(meta.bestSec, bestS, sizeof(bestS));
    getEvoProgress(evoTxt, sizeof(evoTxt), evoPct);

    if (wx.valid) snprintf(wxS, sizeof(wxS), "%.1f°C · %s · LMB %d%% · %dkm/j", wx.tempC, wx.desc, wx.humidity, (int)roundf(wx.windKmh));
    else          strcpy(wxS, "MENUNGGU...");

    const char* cond = "SEHAT";
    if (!pet.alive) cond = "MATI";
    else if (pet.frozen) cond = "CRYO";
    else if (pet.sick) cond = "SAKIT!";
    else if (pet.hunger < 25.0f) cond = "LAPAR!";
    else if (isNightSleepTime()) cond = "TIDUR";
    else if (pet.ageSec >= TWILIGHT_START_SEC) cond = "SENJA";
    else if (pet.mood > 75.0f) cond = "SENANG";

    char buf[620];
    snprintf(buf, sizeof(buf),
      "{\"clk\":\"%s\",\"alive\":%d,\"frz\":%d,\"sck\":%d,\"fid\":%u,\"fn\":\"%s\","
      "\"stg\":\"%s\",\"pth\":\"%s\",\"pi\":%u,\"gen\":%u,\"age\":\"%s\",\"best\":\"%s\","
      "\"mis\":%u,\"amd\":%d,\"cond\":\"%s\",\"evo\":\"%s\",\"ep\":%u,"
      "\"fd\":%d,\"md\":%d,\"dex\":%lu,\"ach\":%lu,\"pg\":%u,\"au\":%d,\"dm\":%d,\"con\":%u,\"snd\":%d,\"chm\":%d,"
      "\"wifi\":%d,\"ap\":%d,\"ip\":\"%s\",\"rssi\":%ld,\"wx\":\"%s\",\"adm4\":\"%s\",\"loc\":\"%s\"}",
      clk, pet.alive ? 1 : 0, pet.frozen ? 1 : 0, pet.sick ? 1 : 0,
      pet.formId, FORMS[pet.formId].name,
      STAGE_LABELS[FORMS[pet.formId].stage], PATH_LABELS[FORMS[pet.formId].path],
      FORMS[pet.formId].path, meta.gen, ageS, bestS,
      pet.careMistakes, (int)roundf(pet.avgMood), cond, evoTxt, evoPct,
      (int)roundf(pet.hunger), (int)roundf(pet.mood),
      (unsigned long)meta.dexMask, (unsigned long)meta.achMask,
      currentPage, autoSlide ? 1 : 0, autoDimNight ? 1 : 0, dayContrast,
      soundEnabled ? 1 : 0, hourlyChime ? 1 : 0,
      netOnline ? 1 : 0, isAPMode ? 1 : 0, localIpStr, (long)lastRssi,
      wxS, locAdm4, locName);
    server.send(200, "application/json", buf);
  });
}

// ===================== KONEKSI WI-FI, NTP & OTA =====================
bool otaStarted = false;
uint8_t otaLastPct = 255;

void setupOTA() {
  if (otaStarted) return;
  otaStarted = true;
  ArduinoOTA.setHostname("deskpet");
  ArduinoOTA.setPassword(OTA_PASS);

  ArduinoOTA.onStart([]() {
    otaLastPct = 255;
    buzStop();
    savePetToFS();
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(22, 16);
    display.print(F("OTA UPDATE..."));
    display.drawRect(14, 34, 100, 8, SSD1306_WHITE);
    display.display();
  });
  ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
    uint8_t pct = (total > 0) ? (uint8_t)((progress * 100UL) / total) : 0;
    if (pct == otaLastPct) return;
    otaLastPct = pct;
    display.fillRect(16, 36, (int16_t)((pct * 96) / 100), 4, SSD1306_WHITE);
    display.fillRect(46, 46, 36, 10, SSD1306_BLACK);
    display.setCursor(50, 46);
    display.print(pct);
    display.print('%');
    display.display();
  });
  ArduinoOTA.onEnd([]() {
    display.fillRect(14, 46, 100, 12, SSD1306_BLACK);
    display.setCursor(34, 46);
    display.print(F("SELESAI!"));
    display.display();
  });
  ArduinoOTA.onError([](ota_error_t) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(26, 26);
    display.print(F("OTA GAGAL!"));
    display.display();
    delay(1500);
  });
  ArduinoOTA.begin();
}

void startStationServices() {
  String ip = WiFi.localIP().toString();
  strncpy(localIpStr, ip.c_str(), sizeof(localIpStr) - 1);
  localIpStr[sizeof(localIpStr) - 1] = '\0';

  MDNS.begin("deskpet");
  setupOTA();
  configTime(7 * 3600, 0, "pool.ntp.org", "time.google.com", "id.pool.ntp.org");
}

void connectWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  unsigned long start = millis();
  uint8_t dots = 0;
  while (WiFi.status() != WL_CONNECTED && millis() - start < 12000UL) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(10, 4);
    display.print(F("KONEKSI WI-FI..."));
    display.setCursor(10, 26);
    display.print(F("SSID: "));
    display.print(WIFI_SSID);
    display.setCursor(10, 40);
    for (uint8_t i = 0; i <= (dots % 6); i++) display.print('.');
    display.display();
    dots++;
    delay(350);
  }

  if (WiFi.status() == WL_CONNECTED) {
    isAPMode = false;
    startStationServices();
    updateWifiStatus();
    unsigned long ntpStart = millis();
    struct tm ti;
    while (!getLocalClock(ti) && millis() - ntpStart < 4000UL) {
      delay(200);
    }
    applyOfflineElapsedTime();
    fetchWeather();
  } else {
    isAPMode = true;
    netOnline = false;
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    String ip = WiFi.softAPIP().toString();
    strncpy(localIpStr, ip.c_str(), sizeof(localIpStr) - 1);
    localIpStr[sizeof(localIpStr) - 1] = '\0';
  }

  Serial.print(F("Buka DigiPet Dashboard di: http://"));
  Serial.println(localIpStr);
  splashStartMs = millis();
}

void setup() {
  Serial.begin(115200);
  pinMode(FLASH_BTN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, !BUZZER_ACTIVE_LEVEL);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
    for (;;) { delay(100); }
  }
  Wire.setClock(400000);

  loadFromFS();
  lowHungerBeepSent = (pet.hunger < 25.0f);
  sickBeepSent = pet.sick;
  updateDisplayContrast();
  connectWiFi();
  setupRoutes();
  server.begin();

  unsigned long now = millis();
  lastSimTickMs   = now;
  lastSlideMs     = now;
  lastFsSaveMs    = now;
  lastRenderMs    = now;
  lastShiftMs     = now;
  lastWifiCheckMs = now;
  lastRssiCheckMs = now;
  bootComplete    = true;
}

void loop() {
  server.handleClient();
  if (!isAPMode && WiFi.status() == WL_CONNECTED) {
    MDNS.update();
    ArduinoOTA.handle();
  }

  unsigned long now = millis();
  handleFlashButton(now);
  updateBuzzer(now);
  checkHourlyChime();

  if (!offlineTimeApplied) {
    applyOfflineElapsedTime();
  }

  // Update simulasi Pet tiap 100ms
  if (now - lastSimTickMs >= 100UL) {
    float dtSec = (now - lastSimTickMs) / 1000.0f;
    if (dtSec > 2.0f) dtSec = 2.0f;
    lastSimTickMs = now;
    updatePetSimulation(dtSec);
  }

  // Simpan progres Pet ke LittleFS tiap 10 menit
  if (now - lastFsSaveMs >= 600000UL) {
    savePetToFS();
  }

  // Baca kekuatan sinyal Wi-Fi lokal (instan, tanpa jeda jaringan)
  if (now - lastRssiCheckMs >= RSSI_INTERVAL_MS) {
    updateWifiStatus();
  }

  // Kelola koneksi Wi-Fi & update cuaca (tunda saat animasi aksi atau preview OLED)
  bool busyVisual = (now < petActionUntilMs) || (previewFormId >= 0 && now < previewUntilMs);
  if (!busyVisual) {
    if (isAPMode) {
      if (WiFi.softAPgetStationNum() == 0 && now - lastWifiCheckMs >= 120000UL) {
        lastWifiCheckMs = now;
        WiFi.mode(WIFI_AP_STA);
        WiFi.begin(WIFI_SSID, WIFI_PASS);
        unsigned long tStart = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - tStart < 6000UL) {
          server.handleClient();
          delay(100);
        }
        if (WiFi.status() == WL_CONNECTED) {
          WiFi.softAPdisconnect(true);
          WiFi.mode(WIFI_STA);
          isAPMode = false;
          startStationServices();
          updateWifiStatus();
          reqWeatherNow = true;
        } else {
          WiFi.disconnect(false);
          WiFi.mode(WIFI_AP);
        }
      }
    } else {
      if (WiFi.status() != WL_CONNECTED) {
        netOnline = false;
        if (now - lastWifiCheckMs >= 30000UL) {
          lastWifiCheckMs = now;
          WiFi.reconnect();
        }
      } else {
        String curIp = WiFi.localIP().toString();
        strncpy(localIpStr, curIp.c_str(), sizeof(localIpStr) - 1);
        localIpStr[sizeof(localIpStr) - 1] = '\0';

        if (reqWeatherNow || (now - lastWeatherMs >= WEATHER_INTERVAL_MS)) {
          reqWeatherNow = false;
          fetchWeather();
        }
      }
    }
  }

  // Anti burn-in pixel shift halus tiap 2 menit
  if (now - lastShiftMs >= 120000UL) {
    lastShiftMs = now;
    static uint8_t shIdx = 0;
    shIdx = (shIdx + 1) & 3;
    burnShiftX = (shIdx == 1) ? 1 : ((shIdx == 3) ? -1 : 0);
    burnShiftY = (shIdx == 2) ? 1 : 0;
  }

  // Auto-slide 3 halaman (Jam 14s -> Pet 12s -> Cuaca 8s)
  if (autoSlide && !showSplash && !busyVisual) {
    const unsigned long durs[NUM_PAGES] = { 14000UL, 12000UL, 8000UL };
    if (now - lastSlideMs >= durs[currentPage]) {
      currentPage = (currentPage + 1) % NUM_PAGES;
      lastSlideMs = now;
    }
  }

  updateDisplayContrast();

  // Render frame OLED (~20 FPS)
  if (now - lastRenderMs < 50UL) return;
  lastRenderMs = now;

  if (showSplash) {
    drawSplashIp();
    if (now - splashStartMs > 6000UL) {
      showSplash = false;
      lastSlideMs = now;
    }
    return;
  }

  display.clearDisplay();
  if (currentPage == 0)      drawPageClock(now, burnShiftX, burnShiftY);
  else if (currentPage == 1) drawPagePet(now, burnShiftX, burnShiftY);
  else                       drawPageWeather(now, burnShiftX, burnShiftY);
  display.display();
}
