# Tuner Gitar Digital — ESP32 + Mikrofon MAX4466 + OLED SSD1306

Gitar yang distem pakai telinga sering meleset beberapa sen — telinga
pemula sulit membedakan senar yang meleset 5 sen (sekitar 0,3 persen
frekuensi). Tuner kecil ini mendengar senar gitar lewat mikrofon
MAX4466, mengukur frekuensi fundamentalnya dengan autokorelasi,
memetakannya ke nada terdekat dari enam senar standar, lalu menampilkan
nama nada, frekuensi terukur, dan deviasi dalam sen di OLED — lengkap
dengan petunjuk KENCANGKAN / KENDORKAN sampai layar menulis PAS.

> 🎥 **Video demo (YouTube Shorts):** https://www.youtube.com/shorts/B_25yIVbJKA

## Angka yang dipakai alat ini

Stem gitar standar 6 senar (A440): **E2 82,41 Hz, A2 110,00 Hz,
D3 146,83 Hz, G3 196,00 Hz, B3 246,94 Hz, E4 329,63 Hz**.

Satu semitone sama dengan 100 sen (cents); deviasi dihitung
`sen = 1200 × log2(f_ukur / f_target)`. Alat ini menulis **PAS** bila
deviasi mutlak 5 sen atau kurang (sekitar 0,3 persen frekuensi).
Nada terlalu rendah → layar menulis **KENCANGKAN** (putar tuning peg
menaikkan nada); nada terlalu tinggi → **KENDORKAN**.

Pengambilan sampel 8000 Hz, buffer 1024 sampel (128 milidetik per
tangkapan); rentang lag autokorelasi 20–140 sampel mencakup 57–400 Hz,
jadi keenam senar (82–330 Hz) tercakup. Periode senar E2 sekitar
97 sampel, senar E4 sekitar 24 sampel. Interpolasi parabola di sekitar
puncak autokorelasi membuat frekuensi lebih halus daripada sekadar
8000/lag. Bila tidak ada bunyi yang cukup keras (RMS di bawah ambang),
OLED menampilkan **PETIK SENAR**.

## Cara kerja

Tiap 200 milidetik ESP32 mengambil 1024 sampel suara dari ADC
(GPIO34, 12-bit), membuang komponen DC (bias keluaran MAX4466 di
sekitar setengah catu), lalu menghitung autokorelasi pada lag 20–140.
Lag dengan korelasi tertinggi adalah periode nada; frekuensi sama
dengan 8000 dibagi lag itu (dengan interpolasi parabola). Frekuensi
terukur dibandingkan dengan keenam senar standar lewat jarak dalam
sen, senar terdekat yang dipilih, dan hasilnya tampil di OLED:
nama nada besar, frekuensi terukur + target, deviasi sen, jarum
deviasi −50 sampai +50 sen, dan status PAS / KENCANGKAN / KENDORKAN.
Semua pengaturan dan ambang ada di bagian atas sketch, tanpa magic
number.

## Wiring

| Komponen | Pin modul | ESP32 / lain |
|---|---|---|
| Modul MAX4466 | OUT | GPIO34 (ADC1) |
| Modul MAX4466 | VCC | 3V3 |
| Modul MAX4466 | GND | GND |
| OLED SSD1306 128x64 I2C (0x3C) | SDA | GPIO21 |
| OLED SSD1306 128x64 I2C (0x3C) | SCL | GPIO22 |
| OLED SSD1306 128x64 I2C (0x3C) | VCC | 3V3 |
| OLED SSD1306 128x64 I2C (0x3C) | GND | GND |
| ESP32 | USB | Adaptor USB 5V |

**Perhatian:** GPIO34 hanya input (ADC1) — jangan dipakai sebagai
output. MAX4466 dicatu 3V3 supaya keluarannya (bias sekitar 1,65 V)
tetap di dalam jangkauan ADC dengan atenuasi 11 dB.

Skema lengkap: [`schematic.png`](schematic.png)

## Konfigurasi

Semua pengaturan ada di bagian atas sketch
[`TunerGitarDigitalMax4466/TunerGitarDigitalMax4466.ino`](TunerGitarDigitalMax4466/TunerGitarDigitalMax4466.ino):

- `PIN_MIC = 34` — keluaran analog MAX4466 (ADC1, input-only)
- `PIN_OLED_SDA = 21`, `PIN_OLED_SCL = 22` — I2C OLED (pin default)
- `OLED_ALAMAT = 0x3C`, `OLED_LEBAR = 128`, `OLED_TINGGI = 64`
- `LAJU_SAMPEL_HZ = 8000`, `JUMLAH_SAMPEL = 1024` — 128 ms per tangkapan
- `LAG_MIN = 20`, `LAG_MAKS = 140` — mencakup 57–400 Hz
- `AMBANG_RMS_ADC = 30,0` — di bawah ini dianggap sunyi (PETIK SENAR)
- `BATAS_PAS_SEN = 5,0` — deviasi mutlak 5 sen atau kurang = PAS
- `JARUM_MAKS_SEN = 50,0` — batas tampil jarum deviasi di OLED
- `INTERVAL_TAMPIL_MS = 200` — interval tampil ulang di OLED

## Verifikasi compile

Sketch terverifikasi compile dengan Arduino CLI 1.6.0, ESP32 core 4.0.0:

- Sketch memakai **338.073 byte (25%)** dari program storage
- Variabel global memakai **26.912 byte (8%)** dari dynamic memory
- Library: Adafruit SSD1306 2.5.18, Adafruit GFX Library 2.0.0,
  Adafruit BusIO 1.17.4 (lihat folder `libraries/`)

## Library yang dipakai

- Adafruit SSD1306 2.5.18 — lihat `libraries/Adafruit_SSD1306.zip`
- Adafruit GFX Library 2.0.0 — lihat `libraries/Adafruit_GFX_Library.zip`
- Adafruit BusIO 1.17.4 — lihat `libraries/Adafruit_BusIO.zip`
