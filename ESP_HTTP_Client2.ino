#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <DHT.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// --- Konfigurasi Jaringan ---
const char* ssid = "UNTIRTA";
const char* password = "YOUR_WIFI_PASSWORD";
const char* masterIpAddress = "YOUR_SSID"; 

// --- Konfigurasi Sensor ---
#define DHTTYPE DHT22
#define NUM_SENSORS 4
LiquidCrystal_I2C lcd(0x27, 16, 2);

uint8_t dhtPins[NUM_SENSORS] = {D4, D5, D6, D7};
DHT* dhtSensors[NUM_SENSORS];

int failCount[NUM_SENSORS] = {0, 0, 0, 0}; 

// =========================================================
// SISTEM HOLD DATA (BUFFER MEMORI QUEUE)
// =========================================================
struct DataPacket {
  float avg_temp;
  float avg_hum;
  float temps[NUM_SENSORS];
  float hums[NUM_SENSORS];
};

#define MAX_BUFFER 10 // Kapasitas penyimpanan data tertunda (maksimal 10 siklus)
DataPacket dataBuffer[MAX_BUFFER];
int bufferCount = 0;

void pushToBuffer(DataPacket packet) {
  if (bufferCount < MAX_BUFFER) {
    dataBuffer[bufferCount] = packet;
    bufferCount++;
    Serial.printf("📥 [Buffer] Data disimpan di antrean (%d/%d)\n", bufferCount, MAX_BUFFER);
  } else {
    // Jika buffer penuh, geser data lama (FIFO - First In First Out)
    for (int i = 0; i < MAX_BUFFER - 1; i++) {
      dataBuffer[i] = dataBuffer[i + 1];
    }
    dataBuffer[MAX_BUFFER - 1] = packet;
    Serial.println("⚠️ [Buffer] Memori penuh! Data tertua ditimpa.");
  }
}

bool sendSinglePacketToMaster(DataPacket packet) {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    return false;
  }

  WiFiClient client;
  HTTPClient http;

  // Menggunakan snprintf dan C-string agar aman dari Fragmentasi Heap RAM
  char url[256];
  snprintf(url, sizeof(url), 
           "http://%s/data?avg_temp=%.2f&avg_hum=%.2f"
           "&temp1=%.2f&hum1=%.2f&temp2=%.2f&hum2=%.2f"
           "&temp3=%.2f&hum3=%.2f&temp4=%.2f&hum4=%.2f", 
           masterIpAddress, packet.avg_temp, packet.avg_hum,
           packet.temps[0], packet.hums[0], packet.temps[1], packet.hums[1],
           packet.temps[2], packet.hums[2], packet.temps[3], packet.hums[3]);

  http.setTimeout(5000); // Timeout 5 detik
  http.begin(client, url);
  int httpCode = http.GET();
  http.end();

  if (httpCode == 200) {
    return true;
  } else {
    Serial.printf("  ❌ [HTTP Fail] Kode Respon: %d\n", httpCode);
    return false;
  }
}

void flushBuffer() {
  if (bufferCount == 0) return;

  Serial.printf("🚀 [Buffer] Mengirim %d paket data tertunda ke Master...\n", bufferCount);
  
  while (bufferCount > 0) {
    // Coba kirim data paling awal di antrean (index 0)
    if (sendSinglePacketToMaster(dataBuffer[0])) {
      Serial.println("✅ [Buffer] 1 Data tertunda SUKSES terkirim!");
      
      // Hapus data yang sukses dengan menggeser antrean ke kiri
      for (int i = 0; i < bufferCount - 1; i++) {
        dataBuffer[i] = dataBuffer[i + 1];
      }
      bufferCount--;
      
      // =========================================================
      // PERBAIKAN: Jeda dinaikkan dari 800 menjadi 1500 ms
      // Agar tidak berbenturan dengan delay cooldown di Master
      // =========================================================
      delay(1500); 
    } else {
      Serial.println("❌ [Buffer] Pengiriman gagal. Berhenti menguras antrean, akan dicoba lagi siklus berikutnya.");
      break; 
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.println("\n[Client 2] Memulai...");
  
  for (int i = 0; i < NUM_SENSORS; i++) {
    dhtSensors[i] = new DHT(dhtPins[i], DHTTYPE);
    dhtSensors[i]->begin();
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.print("[Client 2] Menghubungkan ke WiFi");

  int retry_count = 0;
  while (WiFi.status() != WL_CONNECTED && retry_count < 30) {
    delay(500);
    Serial.print(".");
    retry_count++;
  }

  lcd.init();
  lcd.backlight();

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n✅ [Client 2] WiFi terhubung!");
    Serial.print("[Client 2] IP Address: ");
    Serial.println(WiFi.localIP());

    lcd.setCursor(0, 0); lcd.print("Client 2 - WSN");
    lcd.setCursor(0, 1); lcd.print("Sistem Aktif...");
    delay(2000); 
    lcd.clear();
  } else {
    Serial.println("\n❌ [Client 2] Gagal terhubung ke WiFi. Me-restart...");
    lcd.setCursor(0, 0); lcd.print("WiFi Error!");
    lcd.setCursor(0, 1); lcd.print("Restarting...");
    delay(2000);
    ESP.restart();
  }
}

unsigned long previousMillis = 0;
const long interval = 13000; 

void loop() {
  yield(); 

  if (millis() - previousMillis >= interval) {
    previousMillis = millis();

    float total_temp = 0, total_hum = 0;
    bool adaError = false; 
    DataPacket newPacket;

    delay(1000); 

    Serial.println("[Client 2] Membaca sensor...");
    for (int i = 0; i < NUM_SENSORS; i++) {
      yield(); 
      delay(500); 
      
      float temp = dhtSensors[i]->readTemperature();
      float hum = dhtSensors[i]->readHumidity();

      if (isnan(temp) || isnan(hum) || (temp == 0.0 && hum == 0.0)) {
        failCount[i]++;
        adaError = true; 
        Serial.printf("  ⚠️ Sensor %d gagal (%d kali).\n", i+1, failCount[i]);

        if (failCount[i] >= 10) {
            Serial.printf("\n🚨 SENSOR %d MATI TOTAL (10X GAGAL)!\n", i+1);
            lcd.clear();
            lcd.setCursor(0, 0); lcd.print("Sensor "); lcd.print(i+1); lcd.print(" Mati!");
            lcd.setCursor(0, 1); lcd.print("Auto Rebooting..");
            delay(2000);
            ESP.restart(); 
        } 
      } else {
        failCount[i] = 0; 
        total_temp += temp;
        total_hum += hum;
        newPacket.temps[i] = temp;
        newPacket.hums[i] = hum;
        Serial.printf("  - Sensor %d: Suhu %.2f°C, Lembab %.2f%%\n", i+1, temp, hum);
      }
    }

    if (adaError) {
        Serial.println("❌ [Client 2] Ditemukan sensor bernilai 0/Error!");
        Serial.println("🛑 Pembacaan dibatalkan untuk menjaga kebersihan database.");
        
        lcd.clear();
        lcd.setCursor(0, 0); lcd.print("Sensor Error!");
        lcd.setCursor(0, 1); lcd.print("Skip Transmisi");
    } 
    else {
        newPacket.avg_temp = total_temp / NUM_SENSORS;
        newPacket.avg_hum = total_hum / NUM_SENSORS;
        Serial.printf("[Client 2] Data Siap. Rata-rata: Suhu %.2f°C, Lembab %.2f%%\n", newPacket.avg_temp, newPacket.avg_hum);

        lcd.clear();
        lcd.setCursor(0, 0); lcd.print("Temp: "); lcd.print(newPacket.avg_temp, 1); lcd.print(" C");
        lcd.setCursor(0, 1); lcd.print("Hum:  "); lcd.print(newPacket.avg_hum, 0); lcd.print(" %");

        // 1. Masukkan data terbaru ke dalam antrean (Hold Buffer)
        pushToBuffer(newPacket);

        // 2. Kuras/kirim seluruh data di dalam antrean ke Master
        flushBuffer();
    }
    Serial.println("---------------------------------");
  }
}
