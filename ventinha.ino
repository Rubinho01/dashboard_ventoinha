// ===== Ventilação automática com ESP32 + broker Mosquitto =====
// O ESP32 entra no WiFi do roteador e conecta no Mosquitto.
// O painel (dashboard.html) conecta no mesmo Mosquitto por WebSocket.
//
// Caminho dos dados:
//   leitura: DHT11 -> ESP32 -> Mosquitto -> painel
//   comando: painel -> Mosquitto -> ESP32 -> relé -> ventoinha
//
// Bibliotecas (Ferramentas > Gerenciar Bibliotecas):
//   PubSubClient (Nick O'Leary), DHT sensor library (Adafruit) + Adafruit Unified Sensor
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <DHT.h>
 
 
 
// ================= VARIÁVEIS PARA AJUSTAR =================
// WiFi do roteador (o ESP32 só enxerga redes de 2,4 GHz)
const char* WIFI_SSID  = "XXXXXXXX";
const char* WIFI_SENHA = "XXXXXXXX";
 
 
 
// Broker Mosquitto
const char* MQTT_HOST    = "XXXXXXXX.XXXXXXXX.us-east-1.XXXXXXXX.com";
const int   MQTT_PORTA   = XXXXXXXX;
#define USAR_TLS 1
const char* MQTT_USUARIO = "XXXXXXXX";
const char* MQTT_SENHA   = "XXXXXXXX";
#define BASE "casa/ventoinha"
 
 
 
// Pinos e relé
#define DHTPIN  4                            // pino DATA do DHT11
#define DHTTYPE DHT11
const int PINO_RELE = 26;                    // IN1 do módulo relé
#define RELE_ON  LOW                         // módulo ativo em LOW; se a lógica ficar invertida, troque
#define RELE_OFF HIGH
 
 
 
// Controle automático (histerese)
const float TEMP_LIGA    = 30.0;             // liga a partir daqui (°C)
const float TEMP_DESLIGA = 28.0;             // desliga abaixo daqui
const unsigned long INTERVALO_MS = 5000;     // leitura e publicação a cada 5 s
// ==========================================================
 
 
 
// Tópicos
#define T_SET    BASE "/set"      // comando recebido: ON | OFF | AUTO
#define T_ESTADO BASE "/estado"   // ON | OFF
#define T_MODO   BASE "/modo"     // AUTO | MANUAL
#define T_TEMP   BASE "/temp"     // temperatura em °C
#define T_STATUS BASE "/status"   // online | offline (last will)
 
 
 
#if USAR_TLS
WiFiClientSecure rede;
#else
WiFiClient rede;
#endif
PubSubClient mqtt(rede);
DHT dht(DHTPIN, DHTTYPE);
 
 
 
enum Modo { AUTO, MANUAL };
enum Comando { NENHUM, CMD_ON, CMD_OFF, CMD_AUTO };
 
 
 
Modo modo = AUTO;
Comando comandoRecebido = NENHUM;
bool ventoinhaLigada = false;
float temperatura = NAN;
unsigned long ultimaLeitura = 0;
unsigned long ultimaTentativaMQTT = 0;
 
 
 
// ---- Relé ----
void setVentoinha(bool ligar){
  ventoinhaLigada = ligar;
  digitalWrite(PINO_RELE, ligar ? RELE_ON : RELE_OFF);
  Serial.println(ligar ? "Ventoinha LIGADA" : "Ventoinha DESLIGADA");
}
 
 
 
// ---- Publicação (retain: quem abrir o painel depois já vê o último valor) ----
void publicarTudo(){
  if(!mqtt.connected()) return;
  if(!isnan(temperatura)) mqtt.publish(T_TEMP, String(temperatura, 1).c_str(), true);
  mqtt.publish(T_ESTADO, ventoinhaLigada ? "ON" : "OFF", true);
  mqtt.publish(T_MODO, modo == AUTO ? "AUTO" : "MANUAL", true);
}
 
 
 
// ---- Comando recebido do broker (só marca; quem executa é o loop) ----
void aoReceber(char* topico, byte* payload, unsigned int tamanho){
  String msg;
  for(unsigned int i = 0; i < tamanho; i++) msg += (char)payload[i];
  msg.trim();
  msg.toUpperCase();
  Serial.print("Comando MQTT recebido: ");
  Serial.println(msg);
  if(msg == "ON")        comandoRecebido = CMD_ON;
  else if(msg == "OFF")  comandoRecebido = CMD_OFF;
  else if(msg == "AUTO") comandoRecebido = CMD_AUTO;
}
 
 
 
void executarComando(){
  if(comandoRecebido == NENHUM) return;
  switch(comandoRecebido){
    case CMD_ON:   modo = MANUAL; setVentoinha(true);  break;
    case CMD_OFF:  modo = MANUAL; setVentoinha(false); break;
    case CMD_AUTO: modo = AUTO;                         break;
    default: break;
  }
  comandoRecebido = NENHUM;
  publicarTudo();                          // confirmação: o painel só muda quando recebe isto
}
 
 
 
// ---- Conexões ----
void conectarWiFi(){
  Serial.print("Conectando ao WiFi ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_SENHA);
  unsigned long inicio = millis();
  while(WiFi.status() != WL_CONNECTED && millis() - inicio < 20000){
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  if(WiFi.status() == WL_CONNECTED){
    Serial.print("WiFi conectado. IP: ");
    Serial.println(WiFi.localIP());
  }else{
    Serial.println("WiFi nao conectou ainda; o modo automatico continua funcionando e a conexao sera retomada.");
  }
}
 
 
 
void conectarMQTT(){
  char id[32];
  snprintf(id, sizeof(id), "esp32-vent-%06X", (unsigned)(ESP.getEfuseMac() & 0xFFFFFF));
 
 
 
  Serial.print("Conectando ao broker ");
  Serial.print(MQTT_HOST);
  Serial.print(" ... ");
 
 
 
  bool ok;
  if(strlen(MQTT_USUARIO) > 0)
    ok = mqtt.connect(id, MQTT_USUARIO, MQTT_SENHA, T_STATUS, 1, true, "offline");
  else
    ok = mqtt.connect(id, NULL, NULL, T_STATUS, 1, true, "offline");
 
 
 
  if(ok){
    Serial.println("conectado");
    mqtt.publish(T_STATUS, "online", true);
    mqtt.subscribe(T_SET);
    publicarTudo();
  }else{
    Serial.print("falhou, codigo ");
    Serial.println(mqtt.state());
  }
}
 
 
 
void setup(){
  Serial.begin(115200);
 
 
 
  pinMode(PINO_RELE, OUTPUT);
  digitalWrite(PINO_RELE, RELE_OFF);       // estado seguro desde o boot
 
 
 
  dht.begin();
 
 
 
#if USAR_TLS
  rede.setInsecure();                      // não valida o certificado (suficiente para a aula)
#endif
  mqtt.setServer(MQTT_HOST, MQTT_PORTA);
  mqtt.setCallback(aoReceber);
  mqtt.setKeepAlive(15);
 
 
 
  conectarWiFi();
}
 
 
 
void loop(){
  // Rede: reconecta sozinho, sem travar o controle da ventoinha
  if(WiFi.status() == WL_CONNECTED){
    if(mqtt.connected()){
      mqtt.loop();
    }else if(ultimaTentativaMQTT == 0 || millis() - ultimaTentativaMQTT > 5000){
      ultimaTentativaMQTT = millis();
      conectarMQTT();
    }
  }
 
 
 
  executarComando();
 
 
 
  if(millis() - ultimaLeitura >= INTERVALO_MS){   // DHT11: no mínimo ~1 s entre leituras
    ultimaLeitura = millis();
    float t = dht.readTemperature();
 
 
 
    if(!isnan(t)){
      temperatura = t;
      if(modo == AUTO){                           // funciona mesmo sem WiFi ou broker
        if(t >= TEMP_LIGA && !ventoinhaLigada)         setVentoinha(true);
        else if(t <= TEMP_DESLIGA && ventoinhaLigada)  setVentoinha(false);
      }
    }else{
      Serial.println("Falha na leitura do DHT11 (confira ligacao e resistor)");
    }
    publicarTudo();
  }
}
