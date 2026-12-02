// TunerGitarDigitalMax4466 — Tuner gitar digital dengan mikrofon
// MAX4466 + OLED SSD1306 (ESP32)
// ---------------------------------------------------------------------------
// Gitar yang distem pakai telinga sering meleset beberapa sen — telinga
// pemula sulit membedakan senar yang meleset 5 sen (sekitar 0,3 persen
// frekuensi). Alat ini mendengar senar gitar lewat mikrofon MAX4466,
// mengukur frekuensi fundamentalnya dengan autokorelasi, memetakannya ke
// nada terdekat dari enam senar standar, lalu menampilkan nama nada,
// frekuensi terukur, dan deviasi dalam sen di OLED — lengkap dengan
// petunjuk KENCANGKAN / KENDORKAN sampai layar menulis PAS.
//
// Cara kerja: tiap 200 milidetik ESP32 mengambil 1024 sampel suara dari
// ADC (laju 8000 Hz, 128 milidetik per tangkapan), membuang komponen DC
// (bias keluaran MAX4466), lalu menghitung autokorelasi pada lag 20-140
// sampel (mencakup 57-400 Hz, jadi keenam senar 82-330 Hz tercakup).
// Lag dengan korelasi tertinggi adalah periode nada; interpolasi parabola
// di sekitar puncak membuat frekuensi lebih halus daripada sekadar
// 8000/lag. Deviasi dihitung dalam sen: sen = 1200 x log2(f_ukur/f_target).
//
// Stem gitar standar 6 senar (A440):
//   E2 82,41 Hz | A2 110,00 Hz | D3 146,83 Hz
//   G3 196,00 Hz | B3 246,94 Hz | E4 329,63 Hz
//
// Status di OLED:
//   PETIK SENAR  tidak ada bunyi yang cukup keras (RMS di bawah ambang)
//   PAS          deviasi mutlak 5 sen atau kurang
//   KENCANGKAN   nada terukur di bawah target (putar tuning peg menaikkan)
//   KENDORKAN    nada terukur di atas target (putar tuning peg menurunkan)
//
// Wiring (lihat schematic.png):
//   Modul MAX4466  OUT -> GPIO34 (ADC1), VCC -> 3V3, GND -> GND
//   OLED SSD1306 128x64 I2C (0x3C)  SDA -> GPIO21, SCL -> GPIO22,
//                  VCC -> 3V3, GND -> GND
//   ESP32 dicatu USB 5V.
//   PERHATIAN: GPIO34 hanya input (ADC1) — jangan dipakai sebagai output.
//   MAX4466 dicatu 3V3 supaya keluarannya (bias ~1,65 V) tetap di dalam
//   jangkauan ADC dengan atenuasi 11 dB.
//
// Library yang dipakai:
//   Adafruit SSD1306 2.5.18 (lihat folder libraries/)
//   Adafruit GFX Library 2.0.0 (lihat folder libraries/)
//   Adafruit BusIO 1.17.4 (lihat folder libraries/)
// ---------------------------------------------------------------------------

#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Wire.h>
#include <math.h>

// ------------------------- Konfigurasi -------------------------------------
// Pin ADC untuk keluaran analog mikrofon MAX4466 (ADC1, input-only).
constexpr uint8_t PIN_MIC = 34;

// Pin I2C OLED (pin default Wire ESP32).
constexpr uint8_t PIN_OLED_SDA = 21;
constexpr uint8_t PIN_OLED_SCL = 22;

// OLED SSD1306 128x64, alamat I2C 0x3C.
constexpr uint8_t OLED_ALAMAT = 0x3C;
constexpr uint8_t OLED_LEBAR   = 128;
constexpr uint8_t OLED_TINGGI  = 64;
constexpr int8_t  OLED_RESET   = -1;  // reset berbagi dengan pin RST ESP32

// Pengambilan sampel suara.
constexpr uint16_t LAJU_SAMPEL_HZ = 8000;   // sampel per detik
constexpr uint16_t JUMLAH_SAMPEL   = 1024;  // sampel per tangkapan (128 ms)
constexpr uint32_t PERIODE_SAMPEL_US = 1000000UL / LAJU_SAMPEL_HZ;  // 125 us

// Rentang lag autokorelasi: 8000/20 = 400 Hz sampai 8000/140 = 57,1 Hz,
// mencakup keenam senar gitar (82,41-329,63 Hz).
constexpr uint8_t LAG_MIN  = 20;
constexpr uint8_t LAG_MAKS = 140;

// ADC ESP32 12-bit (0-4095) dengan atenuasi 11 dB (jangkauan ~0-3,3 V).
constexpr uint8_t ADC_BIT = 12;

// Ambang sinyal: RMS di bawah ini dianggap sunyi (tidak ada senar dipetik).
constexpr float AMBANG_RMS_ADC = 30.0f;

// Ambang "PAS": deviasi mutlak 5 sen atau kurang (sekitar 0,3 persen).
constexpr float BATAS_PAS_SEN = 5.0f;

// Batas tampil jarum deviasi (sen) — di luar ini jarum mentok di ujung.
constexpr float JARUM_MAKS_SEN = 50.0f;

// Interval tampil ulang di OLED.
constexpr uint16_t INTERVAL_TAMPIL_MS = 200;

// ------------------------- Daftar senar ------------------------------------
// Stem standar gitar 6 senar (A440). Urutan dari senar 6 (paling tebal)
// ke senar 1 (paling tipis).
struct Senar {
  const char* nama;
  float frekuensiHz;
};

constexpr Senar DAFTAR_SENAR[] = {
  {"E2",  82.41f},
  {"A2", 110.00f},
  {"D3", 146.83f},
  {"G3", 196.00f},
  {"B3", 246.94f},
  {"E4", 329.63f},
};
constexpr uint8_t JUMLAH_SENAR = sizeof(DAFTAR_SENAR) / sizeof(DAFTAR_SENAR[0]);

// ------------------------- State -------------------------------------------
Adafruit_SSD1306 oled(OLED_LEBAR, OLED_TINGGI, &Wire, OLED_RESET);
uint16_t sampel[JUMLAH_SAMPEL];  // buffer tangkapan suara (mentah ADC)

// ------------------------- Pengambilan sampel ------------------------------
// Mengisi buffer dengan JUMLAH_SAMPEL bacaan ADC, tepat satu bacaan tiap
// PERIODE_SAMPEL_US mikrodetik supaya laju sampel benar 8000 Hz.
void ambilSampel() {
  uint32_t waktuBerikut = micros();
  for (uint16_t i = 0; i < JUMLAH_SAMPEL; i++) {
    sampel[i] = analogRead(PIN_MIC);
    waktuBerikut += PERIODE_SAMPEL_US;
    // Tunggu sampai waktunya sampel berikutnya (tahan bila tertinggal).
    while ((int32_t)(waktuBerikut - micros()) > 0) {
      // Sibuk menunggu — jeda hanya 125 mikrodetik per sampel.
    }
  }
}

// ------------------------- Deteksi frekuensi -------------------------------
// Menghitung frekuensi fundamental dengan autokorelasi:
//  1. Buang komponen DC (rata-rata) supaya korelasi tidak didominasi bias.
//  2. Hitung RMS; bila di bawah ambang, kembalikan -1 (tidak ada bunyi).
//  3. Cari lag dengan korelasi tertinggi pada LAG_MIN..LAG_MAKS.
//  4. Interpolasi parabola di sekitar puncak untuk lag yang lebih halus.
// Mengembalikan frekuensi dalam Hz, atau -1 bila tidak ada sinyal.
float deteksiFrekuensi() {
  // Rata-rata (komponen DC = bias keluaran MAX4466 ~setengah catu).
  float jumlah = 0.0f;
  for (uint16_t i = 0; i < JUMLAH_SAMPEL; i++) {
    jumlah += sampel[i];
  }
  const float rataRata = jumlah / JUMLAH_SAMPEL;

  // RMS setelah DC dibuang.
  float jumlahKuadrat = 0.0f;
  for (uint16_t i = 0; i < JUMLAH_SAMPEL; i++) {
    const float selisih = (float)sampel[i] - rataRata;
    jumlahKuadrat += selisih * selisih;
  }
  const float rms = sqrtf(jumlahKuadrat / JUMLAH_SAMPEL);
  if (rms < AMBANG_RMS_ADC) {
    return -1.0f;  // sunyi — tidak ada senar yang dipetik
  }

  // Autokorelasi: cari lag dengan korelasi tertinggi.
  float korelasiTerbaik = 0.0f;
  uint8_t lagTerbaik = LAG_MIN;
  for (uint8_t lag = LAG_MIN; lag <= LAG_MAKS; lag++) {
    float korelasi = 0.0f;
    for (uint16_t i = 0; i < JUMLAH_SAMPEL - lag; i++) {
      korelasi += ((float)sampel[i] - rataRata)
                * ((float)sampel[i + lag] - rataRata);
    }
    if (korelasi > korelasiTerbaik) {
      korelasiTerbaik = korelasi;
      lagTerbaik = lag;
    }
  }

  // Interpolasi parabola di sekitar puncak (tiga titik lag-1, lag, lag+1).
  float lagHalus = (float)lagTerbaik;
  if (lagTerbaik > LAG_MIN && lagTerbaik < LAG_MAKS) {
    float korelasiSebelumnya = 0.0f;
    float korelasiSesudahnya = 0.0f;
    for (uint16_t i = 0; i < JUMLAH_SAMPEL - (lagTerbaik - 1); i++) {
      korelasiSebelumnya += ((float)sampel[i] - rataRata)
                          * ((float)sampel[i + lagTerbaik - 1] - rataRata);
    }
    for (uint16_t i = 0; i < JUMLAH_SAMPEL - (lagTerbaik + 1); i++) {
      korelasiSesudahnya += ((float)sampel[i] - rataRata)
                          * ((float)sampel[i + lagTerbaik + 1] - rataRata);
    }
    const float penyebut = korelasiSebelumnya
                         - 2.0f * korelasiTerbaik + korelasiSesudahnya;
    if (penyebut != 0.0f) {
      const float geser = 0.5f * (korelasiSebelumnya - korelasiSesudahnya)
                        / penyebut;
      lagHalus = (float)lagTerbaik + geser;
    }
  }

  return (float)LAJU_SAMPEL_HZ / lagHalus;
}

// ------------------------- Pemetaan ke senar -------------------------------
// Mencari senar standar terdekat dari frekuensi terukur (jarak dalam sen).
// Mengembalikan indeks senar dan deviasi dalam sen lewat parameter.
uint8_t cariSenarTerdekat(float frekuensiHz, float& deviasiSen) {
  uint8_t indeksTerbaik = 0;
  float jarakTerkecil = 1e9f;
  for (uint8_t i = 0; i < JUMLAH_SENAR; i++) {
    const float sen = 1200.0f
                    * log2f(frekuensiHz / DAFTAR_SENAR[i].frekuensiHz);
    if (fabsf(sen) < jarakTerkecil) {
      jarakTerkecil = fabsf(sen);
      deviasiSen = sen;
      indeksTerbaik = i;
    }
  }
  return indeksTerbaik;
}

// ------------------------- Tampilan OLED -----------------------------------
// Layar 128x64: baris atas nama nada besar, tengah frekuensi + deviasi,
// bawah jarum deviasi + status (PAS / KENCANGKAN / KENDORKAN).
void tampilkanHasil(const Senar& senar, float frekuensiHz,
                    float deviasiSen) {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);

  // Nama nada besar di kiri atas.
  oled.setTextSize(4);
  oled.setCursor(0, 0);
  oled.print(senar.nama);

  // Frekuensi terukur + target di kanan atas.
  oled.setTextSize(1);
  oled.setCursor(72, 6);
  oled.print(frekuensiHz, 1);
  oled.print(" Hz");
  oled.setCursor(72, 18);
  oled.print("target ");
  oled.print(senar.frekuensiHz, 1);

  // Deviasi dalam sen.
  oled.setCursor(72, 30);
  if (deviasiSen >= 0.0f) {
    oled.print("+");
  }
  oled.print(deviasiSen, 0);
  oled.print(" sen");

  // Jarum deviasi: garis -50..+50 sen, tengah di x=64.
  const int16_t jarumX = 64 + (int16_t)(deviasiSen / JARUM_MAKS_SEN * 56.0f);
  oled.drawLine(8, 44, 120, 44, SSD1306_WHITE);
  oled.drawLine(64, 40, 64, 48, SSD1306_WHITE);  // tanda tengah
  oled.fillTriangle(jarumX, 38, jarumX - 4, 46, jarumX + 4, 46,
                    SSD1306_WHITE);

  // Status di baris bawah.
  oled.setTextSize(2);
  oled.setCursor(0, 50);
  if (fabsf(deviasiSen) <= BATAS_PAS_SEN) {
    oled.print("PAS");
  } else if (deviasiSen < 0.0f) {
    oled.print("KENCANGKAN");
  } else {
    oled.print("KENDORKAN");
  }
  oled.display();
}

// Layar saat tidak ada bunyi yang cukup keras.
void tampilkanDiam() {
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(2);
  oled.setCursor(8, 12);
  oled.print("PETIK");
  oled.setCursor(8, 32);
  oled.print("SENAR");
  oled.display();
}

// ------------------------- Setup & loop ------------------------------------
void setup() {
  Serial.begin(115200);
  analogReadResolution(ADC_BIT);
  analogSetAttenuation(ADC_11db);

  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_ALAMAT)) {
    Serial.println("OLED tidak ditemukan di 0x3C — cek wiring I2C.");
    while (true) {
      delay(1000);
    }
  }
  tampilkanDiam();
  Serial.println("Tuner gitar siap — petik satu senar.");
}

void loop() {
  ambilSampel();
  const float frekuensiHz = deteksiFrekuensi();
  if (frekuensiHz < 0.0f) {
    tampilkanDiam();
  } else {
    float deviasiSen = 0.0f;
    const uint8_t indeks = cariSenarTerdekat(frekuensiHz, deviasiSen);
    tampilkanHasil(DAFTAR_SENAR[indeks], frekuensiHz, deviasiSen);
    Serial.print(DAFTAR_SENAR[indeks].nama);
    Serial.print(": ");
    Serial.print(frekuensiHz, 2);
    Serial.print(" Hz, ");
    Serial.print(deviasiSen, 1);
    Serial.println(" sen");
  }
  delay(INTERVAL_TAMPIL_MS);
}
