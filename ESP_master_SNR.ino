#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

// --- Konfigurasi Jaringan Wi-Fi Master ---
const char* ssid = "LAB PV";          // Sesuaikan dengan SSID Wi-Fi router / Untirta
const char* password = "semestertua"; // Sesuaikan password Wi-Fi

ESP8266WebServer server(80);

void handleSNR() {
  // Membaca parameter query string dari HTTP GET request yang dikirim Slave
  if (server.hasArg("rssi") && server.hasArg("noise") && server.hasArg("snr")) {
    int rssi = server.arg("rssi").toInt();
    int noise = server.arg("noise").toInt();
    int snr = server.arg("snr").toInt();

    // Cetak ke Serial Monitor Master secara terstruktur untuk data logging (Ekstraksi ke TXT/Excel)
    Serial.println("--------------------------------------------");
    Serial.println("[Paket Jaringan Wi-Fi Terditeksi via HTTP]");
    Serial.printf("Kekuatan Sinyal (RSSI) : %d dBm\n", rssi);
    Serial.printf("Kekuatan Derau (Noise) : %d dBm (Kalibrasi Dasar)\n", noise);
    Serial.printf("Rasio SNR (RSSI-Noise) : %d dB\n", snr);
    Serial.println("--------------------------------------------\n");

    // Kirim balasan sukses ke Slave
    server.send(200, "text/plain", "OK");
  } else {
    server.send(400, "text/plain", "Bad Request - Missing Parameters");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[Master] Menghubungkan ke Wi-Fi");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\n✅ [Master] Terhubung ke Jaringan Wi-Fi!");
  Serial.print("[Master] IP Address Lokal: ");
  Serial.println(WiFi.localIP()); // Catat IP ini untuk dimasukkan ke kode Slave!

  // Daftarkan endpoint URL untuk menerima data SNR
  server.on("/snr", HTTP_GET, handleSNR);
  server.begin();
  Serial.println("[Master] Web Server HTTP Aktif - Menunggu Paket Jaringan...");
}

void loop() {
  server.handleClient();
}