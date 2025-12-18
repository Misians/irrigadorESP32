#include <Arduino.h>
#include <FirebaseESP32.h>
#include <WiFi.h>
#include <DHT.h>
#include <DHT_U.h>
#include "time.h" // Necessário para a sincronização NTP
//hhh
// --- DEFINIÇÕES DOS PINOS ---
#define DHTPIN 33
#define DHTTYPE DHT11
#define SENSOR_SOLO_UMIDADE 34


#define SENSOR_CHUVA 35
#define VALVULA_SOLENOIDE 27
#define SENSOR_FLUXO_AGUA 26


// --- CONFIGURAÇÕES DO FIREBASE ---
#define FIREBASE_HOST "irrigador-automatizado-web-default-rtdb.firebaseio.com"
#define FIREBASE_AUTH "9fF5xSsxrALjB3DcAxxbOBr1WGZt6NyRPSVBDblR"
#define FIREBASE_DATABASE_PATH "/artifacts/default-app-id/users/default-user-id/leiturasSolo/"


// --- CREDENCIAIS DO WI-FI ---
#define WIFI_SSID "brisa-1338012"
#define WIFI_PASSWORD "3b6tdifa"


// --- CONFIGURAÇÕES DE TEMPO NTP ---
const char* ntpServer = "pool.ntp.org";
const long gmtOffset_sec = -10800; // GMT-3 (Horário Padrão de Brasília)
const int daylightOffset_sec = 0;


// --- INSTANCIAÇÃO DE OBJETOS DE HARDWARE ---
DHT dht(DHTPIN, DHTTYPE);
FirebaseConfig firebaseConfig;
FirebaseAuth firebaseAuth;
FirebaseData fbdo;


// Variáveis de Leitura
float umidadeSolo = 0.0;
float temperaturaAmbiente = 0.0;
float umidadeAr = 0.0;
bool estaChovendo = false;
String statusValvula = "fechada";
float fluxoAgua = 0.0;


// Variáveis de controle de tempo
unsigned long lastReadTime = 0;
const long interval = 30000; // Intervalo de 30 segundos


// Configurações da Calibração da Umidade do Solo
const int SOLO_SECO_RAW = 4095;
const int SOLO_MOLHADO_RAW = 1200;


// Variável para rastrear o estado da conexão Wi-Fi
bool wifiConnected = false;


/**
 * @brief Inicializa o serviço de tempo NTP para obter a data e hora corretas.
 */
void initTime() {
    Serial.println("Configurando tempo via NTP...");
    configTime(gmtOffset_sec, daylightOffset_sec, ntpServer);
   
    int attempts = 0;
    while (!time(nullptr) && attempts < 10) {
        delay(500);
        Serial.print("*");
        attempts++;
    }
   
    if (time(nullptr)) {
        Serial.println("\nHora sincronizada com sucesso!");
    } else {
        Serial.println("\nFalha na sincronização NTP. A data pode estar incorreta.");
    }
}


/**
 * @brief Simula ou lê o sensor de fluxo de água.
 * NOTA: Esta função agora foi modificada para não usar valores fixos/simulados
 */
void readFlowSensor() {
    // A simulação de fluxo com random() foi REMOVIDA
    // Esta função agora não faz nada, pois a lógica real de fluxo (com Interrupção)
    // precisaria de variáveis globais e ISRs que você pediu para NÃO modificar.
    // Se a lógica real de fluxo não for implementada, fluxoAgua continuará 0.0.
    fluxoAgua = 0.0;
}


// --- SETUP ---
void setup() {
    Serial.begin(115200);


    // Configuração dos pinos de Saída/Entrada
    pinMode(VALVULA_SOLENOIDE, OUTPUT);
    digitalWrite(VALVULA_SOLENOIDE, LOW);
    pinMode(SENSOR_FLUXO_AGUA, INPUT_PULLUP);
    pinMode(SENSOR_CHUVA, INPUT_PULLUP);


    // Conexão Wi-Fi
    Serial.print("Conectando-se a ");
    Serial.println(WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);


    unsigned long startTime = millis();
    const long TIMEOUT = 20000;


    while (WiFi.status() != WL_CONNECTED && millis() - startTime < TIMEOUT) {
        delay(500);
        Serial.print(".");
    }


    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\nWi-Fi conectado com sucesso!");
        Serial.print("Endereço IP: ");
        Serial.println(WiFi.localIP());
        wifiConnected = true;


        // Conexão Firebase
        Serial.println("Conectando-se ao Firebase...");
        firebaseConfig.host = FIREBASE_HOST;
        firebaseConfig.signer.tokens.legacy_token = FIREBASE_AUTH;
        Firebase.begin(&firebaseConfig, &firebaseAuth);
        Firebase.reconnectWiFi(true);
        Serial.println("Firebase conectado.");


        // Inicializa o NTP
        initTime();


    } else {
        Serial.println("\nERRO: Falha ao conectar ao Wi-Fi. Continuará em modo offline.");
        wifiConnected = false;
    }


    dht.begin();
}


// --- LOOP ---
void loop() {
    // CRUCIAL: Reseta o Watchdog Timer
    yield();
   
    if (millis() - lastReadTime >= interval) {
        lastReadTime = millis();


        // -----------------------------------------------------
        // 1. LEITURA DOS SENSORES E TRATAMENTO DE ERROS
        // -----------------------------------------------------


        // >>>>>>>>>>>>>>>>> VALORES FIXOS REMOVIDOS <<<<<<<<<<<<<<<<<
        float hum_dht = dht.readHumidity();
        float temp_dht = dht.readTemperature();
       
        if (isnan(temp_dht) || isnan(hum_dht)) {
            Serial.println("Falha ao ler do sensor DHT!");
            // Mantém valores anteriores ou 0.0 para evitar envio de NaN, dependendo da sua preferência.
            // Para manter a temperaturaAmbiente e umidadeAr sem modificação em caso de erro, não atribuímos nada.
        } else {
            temperaturaAmbiente = temp_dht;
            umidadeAr = hum_dht;
        }
       
        // Leitura Umidade do Solo (Analog)
        int rawSoilMoisture = analogRead(SENSOR_SOLO_UMIDADE);
        umidadeSolo = map(rawSoilMoisture, SOLO_MOLHADO_RAW, SOLO_SECO_RAW, 100, 0);
        umidadeSolo = constrain(umidadeSolo, 0, 100);


        // Leitura Sensor de Chuva (Digital)
        estaChovendo = (digitalRead(SENSOR_CHUVA) == LOW);


        // -----------------------------------------------------
        // 2. LÓGICA DE CONTROLE E ATUAÇÃO
        // -----------------------------------------------------
       
        const int LIMITE_UMIDADE_MIN = 30;


        if (umidadeSolo < LIMITE_UMIDADE_MIN && !estaChovendo) {
            digitalWrite(VALVULA_SOLENOIDE, HIGH);
            statusValvula = "aberta";
            Serial.println("STATUS: Irrigando... Válvula aberta.");
        } else {
            digitalWrite(VALVULA_SOLENOIDE, LOW);
            statusValvula = "fechada";
            if (estaChovendo) {
                 Serial.println("STATUS: Chuva detectada. Válvula fechada.");
            } else {
                 Serial.println("STATUS: Umidade OK. Válvula fechada.");
            }
        }
       
        readFlowSensor(); // Chama a função, mas ela agora só retorna fluxo 0.0 sem a lógica de interrupção.


        // -----------------------------------------------------
        // 3. IMPRESSÃO NO SERIAL MONITOR
        // -----------------------------------------------------
       
        struct tm timeinfo;
       
        if (!getLocalTime(&timeinfo)) {
            Serial.println("\n*** ERRO: Falha ao obter horário. Verifique a conexão Wi-Fi. ***");
        } else {
            // Correção final do ano
            int ano_correto = timeinfo.tm_year + 1900;
            Serial.printf("\n*** HORA LOCAL: %02d:%02d:%02d - %02d/%02d/%d ***\n",
                          timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec,
                          timeinfo.tm_mday, timeinfo.tm_mon + 1, ano_correto);
        }
       
        // Esta seção de leituras sempre será impressa
        Serial.println("--- LEITURAS ATUAIS ---");
        Serial.printf("Umidade Solo: %.1f%%\n", umidadeSolo);
        // Exibição dos valores lidos (não mais fixos)
        Serial.printf("Temperatura: %.1f°C\n", temperaturaAmbiente);
        Serial.printf("Umidade Ar: %.1f%%\n", umidadeAr);
        Serial.printf("Chuva: %s\n", estaChovendo ? "Sim" : "Não");
        Serial.printf("Válvula: %s\n", statusValvula.c_str());
        Serial.printf("Fluxo: %.2f L/h\n", fluxoAgua);
        Serial.println("-----------------------\n");




        // -----------------------------------------------------
        // 4. ENVIO PARA O FIREBASE
        // -----------------------------------------------------
        if (wifiConnected && WiFi.isConnected()) {
            time_t now = time(nullptr);
            String timestamp_str = String(now);


            FirebaseJson content;
            content.set("timestamp", timestamp_str);
            content.set("umidadedosolo", umidadeSolo);
            // Envia os valores REAIS lidos
            content.set("temperatura", temperaturaAmbiente);
            content.set("umidadeDoAr", umidadeAr);  
            content.set("estaChovendo", estaChovendo);
            content.set("statusValvula", statusValvula);
            content.set("fluxoAgua_Lh", fluxoAgua);
           
            String path = FIREBASE_DATABASE_PATH;
           
            if (Firebase.pushJSON(fbdo, path, content)) {
                Serial.println("Dados enviados ao Firebase com sucesso!");
            } else {
                Serial.print("Falha ao enviar dados: ");
                Serial.println(fbdo.errorReason());
            }
        } else {
            Serial.println("Wi-Fi desconectado. Pulando o envio para o Firebase.");
        }
    }
}

