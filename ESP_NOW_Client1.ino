#include <ESP8266WiFi.h>
#include <espnow.h>
#include <DHT.h>
#include <LiquidCrystal_I2C.h>

// --- Konfigurasi ---
#define DHTTYPE DHT22
#define NUM_SENSORS 4
const int MAX_RETRIES = 2;          
const int MAX_SEND_RETRIES = 3;     
LiquidCrystal_I2C lcd(0x27, 16, 2);

// MAC ADDRESS MASTER
uint8_t broadcastAddress[] = {0xC4, 0xD8, 0xD5, 0x3C, 0xB7, 0x3B};

uint8_t dhtPins[NUM_SENSORS] = {D4, D5, D6, D7};
DHT* dhtSensors[NUM_SENSORS];

typedef struct struct_message {
  float avg_temperature;
  float avg_humidity;
  float temp[NUM_SENSORS];
  float hum[NUM_SENSORS];
} struct_message;

struct_message sensorData;

// --- Variabel Flag Status Pengiriman & Pengukuran Delay ---
volatile bool deliveryStatusReceived = false;
volatile bool deliverySuccess = false;
volatile unsigned long rttMicros = 0; // Menyimpan selisih waktu dari callback

// Variabel Stopwatch Utama
unsigned long waktuMulaiKirim = 0; 

// ==========================================
// VARIBEL WATCHDOG TIMER (WDT)
// ==========================================
unsigned long lastSuccessfulSend = 0;
const unsigned long WDT_TIMEOUT = 60000; // 60 detik

// Fungsi Umpan Balik (Callback) saat balasan dari Master tiba di lapisan fisik
void OnDataSent(uint8_t *mac_addr, uint8_t sendStatus) {
  // Langsung hentikan stopwatch saat balasan tiba (sangat presisi)
  unsigned long waktuBalasanTiba = micros(); 
  rttMicros = waktuBalasanTiba - waktuMulaiKirim; // Hitung RTT dalam mikrodetik
  
  deliverySuccess = (sendStatus == 0);
  deliveryStatusReceived = true;
}

void setup() {
  Serial.begin(115200);
  Serial.println("\n[Client 1] Memulai...");
  
  WiFi.mode(WIFI_STA);
  Serial.print("[Client 1] MAC Address: ");
  Serial.println(WiFi.macAddress());
  
  for (int i = 0; i < NUM_SENSORS; i++) {
    dhtSensors[i] = new DHT(dhtPins[i], DHTTYPE);
    dhtSensors[i]->begin();
  }

  int channel = 7; 
  wifi_set_channel(channel); 
  
  if (esp_now_init() != 0) { 
    Serial.println("❌ ESP-NOW Gagal Init!");
    return; 
  }
  
  esp_now_set_self_role(ESP_NOW_ROLE_CONTROLLER);
  esp_now_register_send_cb(OnDataSent);
  esp_now_add_peer(broadcastAddress, ESP_NOW_ROLE_SLAVE, channel, NULL, 0);
  
  Serial.println("✅ [Client 1] Siap kirim data via ESP-NOW");
  lcd.init();
  lcd.backlight();
  lcd.setCursor(0, 0);
  lcd.print("Client 1 - ");
  lcd.setCursor(0, 1);
  lcd.print("Search sensor...");
  delay(1500);
  lcd.clear();

  // Memulai perhitungan Watchdog
  lastSuccessfulSend = millis(); 
}

unsigned long previousMillis = 0;
const unsigned long interval = 10000;

void loop() {
  // ==========================================
  // LOGIKA PENGECEKAN WATCHDOG (SELF-HEALING)
  // ==========================================
  if (millis() - lastSuccessfulSend >= WDT_TIMEOUT) {
    Serial.println("\n☠️ [Watchdog] Gagal terhubung ke Master selama 1 menit!");
    Serial.println("🔄 Me-restart sistem untuk memulihkan koneksi ESP-NOW...");
    
    lcd.clear();
    lcd.setCursor(0, 0);
    lcd.print("Koneksi Putus!");
    lcd.setCursor(0, 1);
    lcd.print("Restarting...");
    delay(2000); 
    
    ESP.restart(); 
  }
  // ==========================================

  if (millis() - previousMillis >= interval) {
    previousMillis = millis();
    
    float total_temp = 0, total_hum = 0;
    int valid_sensor_count = 0;

    Serial.println("[Client 1] Membaca sensor...");
    for (int i = 0; i < NUM_SENSORS; i++) {
      float temp = dhtSensors[i]->readTemperature();
      float hum = dhtSensors[i]->readHumidity();
      
      if (isnan(temp) || isnan(hum)) {
        for (int r = 0; r < MAX_RETRIES; r++) {
          delay(250);
          temp = dhtSensors[i]->readTemperature();
          hum = dhtSensors[i]->readHumidity();
          if (!isnan(temp) && !isnan(hum)) break;
        }
      }

      if (!isnan(temp) && !isnan(hum)) {
        total_temp += temp;
        total_hum += hum;
        valid_sensor_count++;
        sensorData.temp[i] = temp;
        sensorData.hum[i] = hum;
        Serial.printf("  - Sensor %d: Suhu %.2f°C, Lembab %.2f%%\n", i+1, temp, hum);
      } else {
        sensorData.temp[i] = 0.0;
        sensorData.hum[i] = 0.0;
        Serial.printf("  - Sensor %d: Gagal dibaca\n", i+1);
      }
    }

    if (valid_sensor_count > 0) {
      sensorData.avg_temperature = total_temp / valid_sensor_count;
      sensorData.avg_humidity = total_hum / valid_sensor_count;
      Serial.printf("[Client 1] Rata-rata: Suhu %.2f°C, Lembab %.2f%%\n", sensorData.avg_temperature, sensorData.avg_humidity);
      
      lcd.clear();
      lcd.setCursor(0, 0);
      lcd.print("Temp: "); lcd.print(sensorData.avg_temperature, 1); lcd.print(" C");
      lcd.setCursor(0, 1);
      lcd.print("Hum:  "); lcd.print(sensorData.avg_humidity, 0); lcd.print(" %");
      
      int sendAttempts = 0;
      bool isSent = false;

      while (sendAttempts < MAX_SEND_RETRIES && !isSent) {
        deliveryStatusReceived = false;
        deliverySuccess = false;
        rttMicros = 0; // Reset nilai delay
        
        Serial.printf("  -> [ESP-NOW] Menembak data... (Percobaan %d/%d)\n", sendAttempts + 1, MAX_SEND_RETRIES);
        
        // --- [START STOPWATCH (Mikrosekon)] ---
        waktuMulaiKirim = micros();
        
        // Mengirim data ke Master
        esp_now_send(broadcastAddress, (uint8_t *) &sensorData, sizeof(sensorData));
        
        unsigned long waitStart = millis();
        // Menunggu callback (hingga flag berubah) dengan timeout 500ms
        while (!deliveryStatusReceived && (millis() - waitStart < 500)) {
          delay(1); 
        }

        if (deliveryStatusReceived && deliverySuccess) {
          // Konversi dari Mikrodetik ke Milidetik (dibagi 1000)
          float rttMillis = rttMicros / 1000.0;
          float delaySatuArah = rttMillis / 2.0;

          Serial.println("  ✅ [ESP-NOW Sukses] Master membalas ACK!");
          Serial.printf("     - Total Waktu (RTT) : %.2f ms\n", rttMillis);
          Serial.printf("     - DELAY PENGIRIMAN  : %.2f ms\n", delaySatuArah);
          
          isSent = true; 
          lastSuccessfulSend = millis(); 
          
        } else {
          sendAttempts++;
          Serial.printf("  ❌ [ESP-NOW Gagal] Master tidak merespons (Timeout/Packet Loss).\n");
          
          if (sendAttempts < MAX_SEND_RETRIES) {
            delay(2000); 
          }
        }
      }
      
      if (!isSent) {
        Serial.println("⚠️ [Client 1] Menyerah. Paket gagal terkirim setelah 3 percobaan (Koneksi Terputus).");
      }

    } else {
      Serial.println("[Client 1] Semua sensor gagal, tidak mengirim data.");
      lcd.clear();
      lcd.setCursor(0, 0); lcd.print("!! ERROR !!");
      lcd.setCursor(0, 1); lcd.print("Cek Sensor");
    }
    Serial.println("---------------------------------");
  }
}