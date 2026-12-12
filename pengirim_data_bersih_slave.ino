#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>

// --- Konfigurasi Jaringan Wi-Fi ---
const char* ssid = "LAB PV";          // Sesuaikan dengan SSID Wi-Fi router / Untirta
const char* password = "semestertua"; // Sesuaikan password Wi-Fi

// Masukkan alamat IP Master yang muncul di Serial Monitor Master sebelumnya
const char* masterIpAddress = "192.168.0.101"; 

void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[Slave] Menghubungkan ke Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\n✅ [Slave] Terhubung ke Jaringan Wi-Fi!");
  Serial.print("[Slave] IP Address: ");
  Serial.println(WiFi.localIP());
}

unsigned long previousMillis = 0;
const long interval = 3000; // Kirim data uji setiap 3 detik

void loop() {
  // Pastikan koneksi Wi-Fi terjaga
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    delay(1000);
    return;
  }

  if (millis() - previousMillis >= interval) {
    previousMillis = millis();

    // --- PENGUKURAN LINK WI-FI INFRASTRUKTUR ---
    long rssi = WiFi.RSSI();            // Mengambil kekuatan sinyal aktual dari router
    long noiseFloor = -95;              // Konstanta kalibrasi derau dasar
    long snr = rssi - noiseFloor;       // Perhitungan SNR

    WiFiClient client;
    HTTPClient http;

    // Format URL pengiriman parameter ke Master
    char url[128];
    snprintf(url, sizeof(url), "http://%s/snr?rssi=%ld&noise=%ld&snr=%ld", 
             masterIpAddress, rssi, noiseFloor, snr);

    http.setTimeout(4000);
    http.begin(client, url);

    unsigned long waktuMulai = millis();
    int httpCode = http.GET();
    unsigned long waktuSelesai = millis();
    unsigned long rtt = waktuSelesai - waktuMulai;

    Serial.println("--------------------------------------------");
    if (httpCode == 200) {
      Serial.println("[HTTP Transmisi Sukses]");
      Serial.printf("  - RSSI (Sinyal Wi-Fi) : %ld dBm\n", rssi);
      Serial.printf("  - Noise Floor         : %ld dBm\n", noiseFloor);
      Serial.printf("  - Rasio SNR           : %ld dB\n", snr);
      Serial.printf("  - Latensi (RTT)       : %lu ms\n", rtt);
    } else {
      Serial.printf("❌ [HTTP Gagal] Kode Respon: %d (Indikasi Packet Loss / Gangguan Jaringan)\n", httpCode);
      Serial.printf("  - RSSI Saat Gagal     : %ld dBm\n", rssi);
    }
    http.end();
    Serial.println("--------------------------------------------\n");
  }
}