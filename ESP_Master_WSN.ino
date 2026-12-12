#include <ESP8266WiFi.h>
#include <espnow.h>
#include <ESP8266WebServer.h>
#include <FirebaseESP8266.h>

// =========================================================
// KONFIGURASI DAN STRUKTUR DATA
// =========================================================
#define NUM_SENSORS 4
typedef struct struct_message {
  float avg_temperature;
  float avg_humidity;
  float temp[NUM_SENSORS];
  float hum[NUM_SENSORS];
} struct_message;
// =========================================================
// DEKLARASI VARIABEL GLOBAL
// =========================================================
// Firebase
FirebaseData firebaseData;
FirebaseConfig config;
FirebaseAuth auth;
const char* FIREBASE_HOST = "monitoring-suhu-wsn-default-rtdb.asia-southeast1.firebasedatabase.app";
const char* FIREBASE_AUTH = "jUDjsX17kvr8Fits242O4TpJ5Usf17g0d3Xm5yYD";
// WiFi Credentials
const char* ssid = "UNTIRTA";
const char* password = "untirtajawara";
// Server & ESP-NOW
ESP8266WebServer server(80);
uint8_t slaveAddress[] = {0xCC, 0x7B, 0x5C, 0x4F, 0x97, 0x82}; // MAC Address Client 1
bool sudahReinit = false;
// Status & Data Transmisi
struct_message incomingData;
bool clientConnected = false;
unsigned long lastReceiveTime = 0;
const unsigned long timeout = 120000; // Timeout ESP-NOW (2 Menit)
volatile bool newDataFromClient = false;
String dataSource = "";

// Global Watchdog Timer Master (2 Menit)
unsigned long lastAnyDataTime = 0;
const unsigned long MASTER_WATCHDOG_TIMEOUT = 120000;
// =========================================================
// DEKLARASI FUNGSI (FORWARD DECLARATIONS)
// =========================================================
void connectToWiFi();
void sendDataToDatabase(const struct_message& data, const char* source);
void OnDataRecv(uint8_t *mac, uint8_t *incomingDataRaw, uint8_t len);
void handleClient2Data();

// =========================================================
// IMPLEMENTASI FUNGSI SISTEM
// =========================================================
void connectToWiFi() {
  WiFi.begin(ssid, password);
  Serial.print("[Master] Menghubungkan ke WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    
    if (WiFi.status() == WL_CONNECT_FAILED) {
        WiFi.disconnect();
        delay(1000);
        WiFi.begin(ssid, password);
    }
  }
  Serial.println("\n✅ [Master] WiFi terhubung!");
  Serial.print("[Master] Berada di Wi-Fi Channel: ");
  Serial.println(WiFi.channel());
}
void sendDataToDatabase(const struct_message& data, const char* source) {
  String path = "/Sensor/" + String(source);
  
  if (Firebase.ready()) { 
    FirebaseJson json;
    json.set("Suhu_Rata2", data.avg_temperature);
    json.set("Lembab_Rata2", data.avg_humidity);
    
    for(int i = 0; i < NUM_SENSORS; i++) {
        json.set("Sensor_" + String(i+1) + "/Suhu", data.temp[i]);
        json.set("Sensor_" + String(i+1) + "/Lembab", data.hum[i]);
    }
    if (Firebase.pushJSON(firebaseData, path, json)) {
        Serial.println("[Master] ✅ Data Logger: Berhasil push data ke Firebase!");
    } else {
        Serial.println("[Master] ❌ Gagal push: " + firebaseData.errorReason());
    }
  }
}
void OnDataRecv(uint8_t *mac, uint8_t *incomingDataRaw, uint8_t len) {
  if (len == sizeof(struct_message)) {
    memcpy(&incomingData, incomingDataRaw, sizeof(incomingData));
    dataSource = "ESP-NOW_Client1";
    newDataFromClient = true;

    lastReceiveTime = millis();
    clientConnected = true;
    sudahReinit = false;
  }
}
void handleClient2Data() {
  if (server.hasArg("avg_temp") && server.hasArg("avg_hum")) {
    incomingData.avg_temperature = server.arg("avg_temp").toFloat();
    incomingData.avg_humidity = server.arg("avg_hum").toFloat();
    
    for(int i=0; i < NUM_SENSORS; i++) {
        incomingData.temp[i] = server.arg("temp" + String(i+1)).toFloat();
        incomingData.hum[i] = server.arg("hum" + String(i+1)).toFloat();
    }
    server.send(200, "text/plain", "Data diterima oleh Master");
    dataSource = "HTTP_Client2";
    newDataFromClient = true;
  } else {
    server.send(400, "text/plain", "Bad Request: Parameter tidak lengkap");
  }
}
// =========================================================
// SETUP
// =========================================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n[Master] Memulai...");

  WiFi.mode(WIFI_STA);
  
  // Konfigurasi Firebase
  config.database_url = FIREBASE_HOST;
  config.signer.tokens.legacy_token = FIREBASE_AUTH;
  // Timeout & Buffer Firebase
  config.timeout.serverResponse = 10 * 1000; 
  config.timeout.socketConnection = 10 * 1000; 
  firebaseData.setBSSLBufferSize(2048, 512); 
  Firebase.begin(&config, &auth);
  Firebase.reconnectWiFi(true);
  
  connectToWiFi(); 
  int channel = WiFi.channel();
  if (esp_now_init() != 0) {
    Serial.println("❌ [Master] ESP-NOW gagal diinisialisasi");
  } else {
    Serial.println("✅ [Master] ESP-NOW siap");
    esp_now_set_self_role(ESP_NOW_ROLE_SLAVE);
    esp_now_register_recv_cb(OnDataRecv);
    if (esp_now_add_peer(slaveAddress, ESP_NOW_ROLE_CONTROLLER, channel, NULL, 0) == 0) {
      Serial.println("✅ [Master] Peer Client 1 (ESP-NOW) ditambahkan");
    } else {
      Serial.println("❌ [Master] Gagal menambah peer Client 1");
    }
  }
  server.on("/data", handleClient2Data);
  server.begin();
  Serial.println("✅ [Master] HTTP Server siap");
  Serial.println("==========================================");
  Serial.print("[Master] MAC Address: ");
  Serial.println(WiFi.macAddress());
  Serial.print("[Master] IP Address : ");
  Serial.println(WiFi.localIP());
  Serial.print("[Master] WiFi Channel: ");
  Serial.println(channel);
  Serial.println("==========================================");
  Serial.println("[Master] Siap menerima data...");

  lastAnyDataTime = millis();
}
// =========================================================
// LOOP
// =========================================================
void loop() {
  server.handleClient();

  if (newDataFromClient) {
    lastAnyDataTime = millis();

    struct_message dataToSend = incomingData;
    String sourceToSend = dataSource;
    
    newDataFromClient = false; 
    Serial.println("\n++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++");
    Serial.printf("🔔 [INFO] Master sukses mendeteksi paket masuk dari: %s\n", sourceToSend.c_str());
    Serial.println("⚙️  Menyiapkan data untuk di-push ke Firebase...");
    Serial.println("++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++");
    Serial.printf("📡 [Master] Merekam (Push) data instan dari %s ke Database...\n", sourceToSend.c_str());
    sendDataToDatabase(dataToSend, sourceToSend.c_str());
    delay(1000);
  }
  // Timeout Re-init ESP-NOW Client 1
  if (clientConnected && millis() - lastReceiveTime > timeout) {
    Serial.println("⚠️ [Master] Client 1 (ESP-NOW) timeout, mencoba re-init...");
    clientConnected = false;
    if (!sudahReinit) {
      sudahReinit = true;
      esp_now_deinit();
      if (esp_now_init() == 0) {
        Serial.println("♻️ [Master] ESP-NOW di-reinit setelah timeout");
        esp_now_set_self_role(ESP_NOW_ROLE_SLAVE);
        esp_now_register_recv_cb(OnDataRecv);
        if (esp_now_add_peer(slaveAddress, ESP_NOW_ROLE_CONTROLLER, WiFi.channel(), NULL, 0) == 0) {
          Serial.println("✅ [Master] Peer Client 1 ditambahkan ulang");
        }
      } else {
        Serial.println("❌ [Master] Gagal reinit ESP-NOW");
      }
      delay(1000);
    }
  }
  // Watchdog Timer Master (Auto-Restart 2 Menit jika tidak ada data)
  if (millis() - lastAnyDataTime >= MASTER_WATCHDOG_TIMEOUT) {
    Serial.println("\n☠️ [CRITICAL ALARM] Tidak ada data masuk sama sekali selama 2 Menit!");
    Serial.println("🔄 Melakukan Auto-Restart pada Master untuk pemulihan paksa jaringan...");
    delay(2000);
    ESP.restart();
  }
  delay(10);
}
