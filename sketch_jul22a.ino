#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <time.h>
#include <Preferences.h>

// =====================================================
// WIFI
// =====================================================
const char* ssid = "TIM-45376729";
const char* password = "france2022";

// =====================================================
// SERVER WEB
// =====================================================
WebServer server(80);

// =====================================================
// DHT22
// =====================================================
#define DHTPIN 4
#define DHTTYPE DHT22

DHT dht(DHTPIN, DHTTYPE);

// =====================================================
// LCD
// =====================================================
LiquidCrystal_I2C lcd(0x27, 20, 4);

// =====================================================
// MEMORIA MIN/MAX
// =====================================================
Preferences memoria;
Preferences memoriaStorico;

// =====================================================
// ORA ITALIANA
// =====================================================
const char* ntpServer = "pool.ntp.org";
const char* timezone =
  "CET-1CEST,M3.5.0,M10.5.0/3";

// =====================================================
// DATI METEO
// =====================================================
float temperatura = 0;
float umidita = 0;

bool statoDHT = false;
char ultimaLetturaDHT[9] = "--:--:--";

float tempMin = 100;
float tempMax = -100;

float umidMin = 100;
float umidMax = 0;

// =====================================================
// STORICO 24 ORE
// 288 campioni x 5 minuti
// =====================================================
#define NUM_CAMPIONI 288

float storicoTemp[NUM_CAMPIONI];
float storicoUmid[NUM_CAMPIONI];

int storicoOra[NUM_CAMPIONI];
int storicoMinuto[NUM_CAMPIONI];

int indiceStorico = 0;
int numeroCampioni = 0;

unsigned long ultimoStorico = 0;

// 5 minuti
const unsigned long intervalloStorico = 300000;

// =====================================================
// TIMER
// =====================================================
unsigned long ultimoDHT = 0;
unsigned long ultimoCambio = 0;
unsigned long ultimoOrologio = 0;
unsigned long ultimoSalvataggio = 0;

const unsigned long intervalloSalvataggio = 300000;

bool paginaMinMax = false;
bool datiDaSalvare = false;

int giornoPrecedente = -1;

float ultimaTempLCD = -999;
float ultimaUmidLCD = -999;


// =====================================================
// DATA NUMERICA
// =====================================================
int dataNumerica(struct tm &t) {

  return
    (t.tm_year + 1900) * 10000 +
    (t.tm_mon + 1) * 100 +
    t.tm_mday;
}


// =====================================================
// PULISCE RIGA LCD
// =====================================================
void pulisciRiga(byte riga) {

  lcd.setCursor(0, riga);
  lcd.print("                    ");
}


// =====================================================
// SALVA MIN/MAX
// =====================================================
void salvaMinMax(int dataOggi) {

  memoria.begin("meteo", false);

  memoria.putInt("data", dataOggi);

  memoria.putFloat("tMin", tempMin);
  memoria.putFloat("tMax", tempMax);

  memoria.putFloat("hMin", umidMin);
  memoria.putFloat("hMax", umidMax);

  memoria.end();

  datiDaSalvare = false;

  Serial.println("MIN/MAX salvati in memoria");
}


// =====================================================
// CARICA MIN/MAX
// =====================================================
bool caricaMinMax(int dataOggi) {

  memoria.begin("meteo", true);

  int dataSalvata =
    memoria.getInt("data", 0);

  if (dataSalvata == dataOggi) {

    tempMin =
      memoria.getFloat("tMin", temperatura);

    tempMax =
      memoria.getFloat("tMax", temperatura);

    umidMin =
      memoria.getFloat("hMin", umidita);

    umidMax =
      memoria.getFloat("hMax", umidita);

    memoria.end();

    Serial.println(
      "MIN/MAX recuperati dalla memoria"
    );

    return true;
  }

  memoria.end();

  return false;
}


// =====================================================
// SALVA STORICO 24 ORE IN MEMORIA
// =====================================================
void salvaStorico() {

  memoriaStorico.begin("storico", false);

  memoriaStorico.putInt("indice", indiceStorico);
  memoriaStorico.putInt("numero", numeroCampioni);

  memoriaStorico.putBytes(
    "temp",
    storicoTemp,
    sizeof(storicoTemp)
  );

  memoriaStorico.putBytes(
    "umid",
    storicoUmid,
    sizeof(storicoUmid)
  );

  memoriaStorico.putBytes(
    "ora",
    storicoOra,
    sizeof(storicoOra)
  );

  memoriaStorico.putBytes(
    "minuto",
    storicoMinuto,
    sizeof(storicoMinuto)
  );

  memoriaStorico.end();

  Serial.println("Storico 24 ore salvato in memoria");
}


// =====================================================
// CARICA STORICO 24 ORE DALLA MEMORIA
// =====================================================
bool caricaStorico() {

  memoriaStorico.begin("storico", true);

  int numeroSalvato =
    memoriaStorico.getInt("numero", 0);

  int indiceSalvato =
    memoriaStorico.getInt("indice", 0);

  size_t lenTemp =
    memoriaStorico.getBytesLength("temp");

  size_t lenUmid =
    memoriaStorico.getBytesLength("umid");

  size_t lenOra =
    memoriaStorico.getBytesLength("ora");

  size_t lenMinuto =
    memoriaStorico.getBytesLength("minuto");

  bool valido =
    numeroSalvato > 0 &&
    numeroSalvato <= NUM_CAMPIONI &&
    indiceSalvato >= 0 &&
    indiceSalvato < NUM_CAMPIONI &&
    lenTemp == sizeof(storicoTemp) &&
    lenUmid == sizeof(storicoUmid) &&
    lenOra == sizeof(storicoOra) &&
    lenMinuto == sizeof(storicoMinuto);

  if (valido) {

    memoriaStorico.getBytes(
      "temp",
      storicoTemp,
      sizeof(storicoTemp)
    );

    memoriaStorico.getBytes(
      "umid",
      storicoUmid,
      sizeof(storicoUmid)
    );

    memoriaStorico.getBytes(
      "ora",
      storicoOra,
      sizeof(storicoOra)
    );

    memoriaStorico.getBytes(
      "minuto",
      storicoMinuto,
      sizeof(storicoMinuto)
    );

    indiceStorico = indiceSalvato;
    numeroCampioni = numeroSalvato;
  }

  memoriaStorico.end();

  if (valido) {

    Serial.print("Storico recuperato: ");
    Serial.print(numeroCampioni);
    Serial.println(" campioni");

    return true;
  }

  Serial.println("Nessuno storico valido in memoria");

  return false;
}


// =====================================================
// REGISTRA UN CAMPIONE NELLO STORICO
// =====================================================
void registraStorico() {

  struct tm timeinfo;

  if (!getLocalTime(&timeinfo, 10))
    return;

  storicoTemp[indiceStorico] = temperatura;
  storicoUmid[indiceStorico] = umidita;

  storicoOra[indiceStorico] =
    timeinfo.tm_hour;

  storicoMinuto[indiceStorico] =
    timeinfo.tm_min;

  indiceStorico++;

  if (indiceStorico >= NUM_CAMPIONI)
    indiceStorico = 0;

  if (numeroCampioni < NUM_CAMPIONI)
    numeroCampioni++;

  Serial.print("Campione storico registrato: ");

  Serial.print(temperatura, 1);
  Serial.print(" C - ");

  Serial.print(umidita, 1);
  Serial.println(" %");

  // Salva lo storico dopo ogni nuovo campione (ogni 5 minuti)
  salvaStorico();
}


// =====================================================
// PAGINA PRINCIPALE LCD
// =====================================================
void disegnaPrincipale() {

  lcd.clear();

  lcd.setCursor(3, 0);
  lcd.print("STAZIONE METEO");

  lcd.setCursor(0, 1);
  lcd.print("Temp:");

  lcd.setCursor(0, 2);
  lcd.print("Umid:");

  ultimaTempLCD = -999;
  ultimaUmidLCD = -999;
}


// =====================================================
// AGGIORNA LCD
// =====================================================
void aggiornaPrincipale() {

  if (
    round(temperatura * 10) !=
    round(ultimaTempLCD * 10)
  ) {

    lcd.setCursor(0, 1);
    lcd.print("Temp: ");

    lcd.setCursor(6, 1);

    char tempTesto[10];

    snprintf(
      tempTesto,
      sizeof(tempTesto),
      "%5.1f",
      temperatura
    );

    lcd.print(tempTesto);
    lcd.print((char)223);
    lcd.print("C ");

    ultimaTempLCD = temperatura;
  }


  if (
    round(umidita * 10) !=
    round(ultimaUmidLCD * 10)
  ) {

    lcd.setCursor(0, 2);
    lcd.print("Umid: ");

    lcd.setCursor(6, 2);

    char umidTesto[10];

    snprintf(
      umidTesto,
      sizeof(umidTesto),
      "%5.1f",
      umidita
    );

    lcd.print(umidTesto);
    lcd.print("% ");

    ultimaUmidLCD = umidita;
  }
}


// =====================================================
// PAGINA MIN/MAX LCD
// =====================================================
void disegnaMinMax() {

  lcd.clear();

  lcd.setCursor(7, 0);
  lcd.print("MIN/MAX");

  lcd.setCursor(0, 1);

  lcd.print("Temp ");
  lcd.print(tempMin, 1);
  lcd.print((char)223);

  lcd.print(" / ");

  lcd.print(tempMax, 1);
  lcd.print((char)223);


  lcd.setCursor(0, 2);

  lcd.print("Umid ");
  lcd.print(umidMin, 1);
  lcd.print("% / ");

  lcd.print(umidMax, 1);
  lcd.print("%");


  lcd.setCursor(3, 3);
  lcd.print("VALORI DI OGGI");
}


// =====================================================
// CREA DATI JAVASCRIPT PER I GRAFICI
// =====================================================
String creaDatiGrafico() {

  String dati;

  dati.reserve(12000);

  dati += "const labels=[";
  
  for (int i = 0; i < numeroCampioni; i++) {

    int posizione;

    if (numeroCampioni < NUM_CAMPIONI) {
      posizione = i;
    } else {
      posizione =
        (indiceStorico + i) % NUM_CAMPIONI;
    }

    char ora[6];

    snprintf(
      ora,
      sizeof(ora),
      "%02d:%02d",
      storicoOra[posizione],
      storicoMinuto[posizione]
    );

    dati += "'";
    dati += ora;
    dati += "'";

    if (i < numeroCampioni - 1)
      dati += ",";
  }

  dati += "];";


  // TEMPERATURE
  dati += "const temperature=[";

  for (int i = 0; i < numeroCampioni; i++) {

    int posizione;

    if (numeroCampioni < NUM_CAMPIONI)
      posizione = i;
    else
      posizione =
        (indiceStorico + i) % NUM_CAMPIONI;

    dati += String(
      storicoTemp[posizione], 1
    );

    if (i < numeroCampioni - 1)
      dati += ",";
  }

  dati += "];";


  // UMIDITA
  dati += "const umiditaGrafico=[";

  for (int i = 0; i < numeroCampioni; i++) {

    int posizione;

    if (numeroCampioni < NUM_CAMPIONI)
      posizione = i;
    else
      posizione =
        (indiceStorico + i) % NUM_CAMPIONI;

    dati += String(
      storicoUmid[posizione], 1
    );

    if (i < numeroCampioni - 1)
      dati += ",";
  }

  dati += "];";

  return dati;
}


// =====================================================
// CREA PAGINA WEB
// =====================================================
String creaPaginaWeb() {

  struct tm timeinfo;

  String dataOra =
    "--/--/---- --:--:--";

  if (getLocalTime(&timeinfo, 10)) {

    char buffer[30];

    snprintf(
      buffer,
      sizeof(buffer),
      "%02d/%02d/%04d - %02d:%02d:%02d",
      timeinfo.tm_mday,
      timeinfo.tm_mon + 1,
      timeinfo.tm_year + 1900,
      timeinfo.tm_hour,
      timeinfo.tm_min,
      timeinfo.tm_sec
    );

    dataOra = buffer;
  }


  String pagina;

  pagina.reserve(25000);

  pagina +=
    "<!DOCTYPE html>"
    "<html lang='it'>"
    "<head>"

    "<meta name='viewport' "
    "content='width=device-width,initial-scale=1'>"

    "<meta http-equiv='refresh' content='20'>"

    "<title>Stazione Meteo</title>"

    "<script src='https://cdn.jsdelivr.net/npm/chart.js'></script>"

    "<style>"

    "body{"
    "font-family:Arial,sans-serif;"
    "background:#eef2f5;"
    "margin:0;"
    "padding:18px;"
    "text-align:center;"
    "}"

    ".contenitore{"
    "max-width:750px;"
    "margin:auto;"
    "}"

    "h1{"
    "font-size:28px;"
    "margin-bottom:5px;"
    "}"

    ".scheda{"
    "background:white;"
    "border-radius:15px;"
    "padding:20px;"
    "margin-top:18px;"
    "box-shadow:0 3px 12px rgba(0,0,0,.12);"
    "}"

    ".valore{"
    "font-size:42px;"
    "font-weight:bold;"
    "margin:8px;"
    "}"

    ".titolo{"
    "font-size:17px;"
    "color:#555;"
    "font-weight:bold;"
    "}"

    ".minmax{"
    "font-size:18px;"
    "line-height:1.8;"
    "}"

    ".ora{"
    "font-size:15px;"
    "color:#666;"
    "margin-top:10px;"
    "}"

    ".grafico{"
    "position:relative;"
    "height:300px;"
    "}"

    "</style>"

    "</head>"

    "<body>"

    "<div class='contenitore'>"

    "<h1>STAZIONE METEO</h1>";


  pagina +=
    "<div class='ora'>" +
    dataOra +
    "</div>";


  // ===================================================
  // TEMPERATURA
  // ===================================================

  pagina +=
    "<div class='scheda'>"
    "<div class='titolo'>TEMPERATURA</div>"

    "<div class='valore'>" +
    String(temperatura, 1) +
    " &deg;C</div>"

    "</div>";


  // ===================================================
  // UMIDITA
  // ===================================================

  pagina +=
    "<div class='scheda'>"
    "<div class='titolo'>UMIDITA'</div>"

    "<div class='valore'>" +
    String(umidita, 1) +
    " %</div>"

    "</div>";


  // ===================================================
  // STATO DHT22 / ULTIMA LETTURA
  // ===================================================

  pagina +=
    "<div class='scheda'>"
    "<div class='titolo'>SENSORE DHT22</div>"
    "<div class='minmax'>";

  pagina +=
    "Ultima lettura: <b>" +
    String(ultimaLetturaDHT) +
    "</b><br>";

  pagina +=
    "Stato DHT22: <b>" +
    String(statoDHT ? "OK" : "ERRORE") +
    "</b>";

  pagina +=
    "</div>"
    "</div>";


  // ===================================================
  // MIN/MAX
  // ===================================================

  pagina +=
    "<div class='scheda'>"

    "<div class='titolo'>"
    "VALORI DI OGGI"
    "</div>"

    "<div class='minmax'>";


  pagina +=
    "Temperatura MIN: <b>" +
    String(tempMin, 1) +
    " &deg;C</b><br>";


  pagina +=
    "Temperatura MAX: <b>" +
    String(tempMax, 1) +
    " &deg;C</b><br><br>";


  pagina +=
    "Umidita' MIN: <b>" +
    String(umidMin, 1) +
    " %</b><br>";


  pagina +=
    "Umidita' MAX: <b>" +
    String(umidMax, 1) +
    " %</b>";


  pagina +=
    "</div>"
    "</div>";


  // ===================================================
  // GRAFICO TEMPERATURA
  // ===================================================

  pagina +=
    "<div class='scheda'>"

    "<div class='titolo'>"
    "TEMPERATURA - ULTIME 24 ORE"
    "</div>"

    "<div class='grafico'>"
    "<canvas id='graficoTemp'></canvas>"
    "</div>"

    "</div>";


  // ===================================================
  // GRAFICO UMIDITA
  // ===================================================

  pagina +=
    "<div class='scheda'>"

    "<div class='titolo'>"
    "UMIDITA' - ULTIME 24 ORE"
    "</div>"

    "<div class='grafico'>"
    "<canvas id='graficoUmid'></canvas>"
    "</div>"

    "</div>";


  pagina +=
    "<div class='ora'>Campioni memorizzati: " +
    String(numeroCampioni) +
    " / 288</div>";


  pagina +=
    "<div class='ora'>"
    "Un campione ogni 5 minuti"
    "</div>";


  // ===================================================
  // JAVASCRIPT
  // ===================================================

  pagina += "<script>";

  pagina += creaDatiGrafico();


  // GRAFICO TEMPERATURA
  pagina +=
    "new Chart("
    "document.getElementById('graficoTemp'),"
    "{"
      "type:'line',"
      "data:{"
        "labels:labels,"
        "datasets:[{"
         "label:'Temperatura (C)',"
          "data:temperature,"
          "borderWidth:2,"
          "pointRadius:1,"
          "tension:0.25"
        "}]"
      "},"
      "options:{"
        "responsive:true,"
        "maintainAspectRatio:false,"
        "animation:false,"
        "plugins:{"
          "tooltip:{"
            "callbacks:{"
              "label:function(context){"
                "return 'Temperatura: '+context.parsed.y.toFixed(1).replace('.',',')+' °C';"
              "}"
            "}"
          "}"
        "},"
        "scales:{"
          "x:{"
            "ticks:{"
              "maxTicksLimit:12"
            "}"
          "},"
          "y:{"
            "ticks:{"
              "callback:function(value){"
                "return Number(value).toFixed(1).replace('.',',');"
              "}"
            "}"
          "}"
        "}"
      "}"
    "}"
    ");";


  // GRAFICO UMIDITA
  pagina +=
    "new Chart("
    "document.getElementById('graficoUmid'),"
    "{"
      "type:'line',"
      "data:{"
        "labels:labels,"
        "datasets:[{"
          "label:'Umidita %',"
          "data:umiditaGrafico,"
          "borderWidth:2,"
          "pointRadius:1,"
          "tension:0.25"
        "}]"
      "},"
      "options:{"
        "responsive:true,"
        "maintainAspectRatio:false,"
        "animation:false,"
        "plugins:{"
          "tooltip:{"
            "callbacks:{"
              "label:function(context){"
                "return 'Umidita: '+context.parsed.y.toFixed(1).replace('.',',')+' %';"
              "}"
            "}"
          "}"
        "},"
        "scales:{"
          "x:{"
            "ticks:{"
              "maxTicksLimit:12"
            "}"
          "},"
          "y:{"
            "min:0,"
            "max:100,"
            "ticks:{"
              "callback:function(value){"
                "return Number(value).toFixed(1).replace('.',',');"
              "}"
            "}"
          "}"
        "}"
      "}"
    "}"
    ");";


  pagina += "</script>";

  pagina +=
    "</div>"
    "</body>"
    "</html>";

  return pagina;
}


// =====================================================
// PAGINA WEB
// =====================================================
void paginaPrincipaleWeb() {

  server.send(
    200,
    "text/html",
    creaPaginaWeb()
  );
}


// =====================================================
// SETUP
// =====================================================
void setup() {

  Serial.begin(115200);

  Wire.begin(21, 22);

  lcd.init();
  lcd.backlight();

  dht.begin();


  // ===================================================
  // SCHERMATA AVVIO
  // ===================================================

  lcd.clear();

  lcd.setCursor(3, 0);
  lcd.print("STAZIONE METEO");

  lcd.setCursor(2, 2);
  lcd.print("Connessione WiFi");


  // ===================================================
  // WIFI
  // ===================================================

  WiFi.begin(ssid, password);

  int tentativi = 0;

  while (
    WiFi.status() != WL_CONNECTED &&
    tentativi < 30
  ) {

    delay(500);
    tentativi++;
  }


  if (WiFi.status() == WL_CONNECTED) {

    pulisciRiga(2);

    lcd.setCursor(3, 2);
    lcd.print("WiFi connesso");

    Serial.println();
    Serial.println("WiFi connesso");

    Serial.print("Indirizzo IP: ");
    Serial.println(WiFi.localIP());


    // ORA NTP
    configTzTime(timezone, ntpServer);

    pulisciRiga(3);

    lcd.setCursor(2, 3);
    lcd.print("Sincronizzo ora");


    struct tm timeinfo;

    int tentativiOra = 0;

    while (
      !getLocalTime(&timeinfo, 500) &&
      tentativiOra < 20
    ) {

      tentativiOra++;
    }


    // SERVER WEB
    server.on("/", paginaPrincipaleWeb);

    server.begin();

    Serial.println("Server web avviato");
  }

  else {

    pulisciRiga(2);

    lcd.setCursor(0, 2);
    lcd.print("WiFi non connesso");

    delay(3000);
  }


  // ===================================================
  // PRIMA LETTURA DHT
  // ===================================================

  delay(2000);

  statoDHT = false;

  float t = dht.readTemperature();
  float h = dht.readHumidity();

  if (!isnan(t) && !isnan(h)) {

    statoDHT = true;

    struct tm letturaTime;
    if (getLocalTime(&letturaTime, 10)) {
      snprintf(
        ultimaLetturaDHT,
        sizeof(ultimaLetturaDHT),
        "%02d:%02d:%02d",
        letturaTime.tm_hour,
        letturaTime.tm_min,
        letturaTime.tm_sec
      );
    }

    temperatura = t;
    umidita = h;

    tempMin = temperatura;
    tempMax = temperatura;

    umidMin = umidita;
    umidMax = umidita;
  }


  // ===================================================
  // RECUPERO MIN/MAX
  // ===================================================

  struct tm timeinfo;

  if (getLocalTime(&timeinfo, 1000)) {

    int oggi = dataNumerica(timeinfo);

    giornoPrecedente =
      timeinfo.tm_mday;


    if (caricaMinMax(oggi)) {

      if (temperatura < tempMin)
        tempMin = temperatura;

      if (temperatura > tempMax)
        tempMax = temperatura;

      if (umidita < umidMin)
        umidMin = umidita;

      if (umidita > umidMax)
        umidMax = umidita;
    }

    else {

      tempMin = temperatura;
      tempMax = temperatura;

      umidMin = umidita;
      umidMax = umidita;

      salvaMinMax(oggi);
    }
  }


  // ===================================================
  // RECUPERO STORICO 24 ORE
  // ===================================================

  if (!caricaStorico()) {

    // Se non esiste ancora uno storico valido,
    // registra il primo campione.
    registraStorico();
  }

  ultimoStorico = millis();


  // ===================================================
  // LCD
  // ===================================================

  disegnaPrincipale();
  aggiornaPrincipale();

  ultimoCambio = millis();
  ultimoDHT = millis();
  ultimoSalvataggio = millis();
}


// =====================================================
// LOOP
// =====================================================
void loop() {

  // SERVER WEB
  server.handleClient();


  struct tm timeinfo;

  bool oraOK =
    getLocalTime(&timeinfo, 10);


  // ===================================================
  // CAMBIO GIORNO
  // ===================================================

  if (oraOK) {

    if (giornoPrecedente == -1) {

      giornoPrecedente =
        timeinfo.tm_mday;
    }

    else if (
      timeinfo.tm_mday != giornoPrecedente
    ) {

      tempMin = temperatura;
      tempMax = temperatura;

      umidMin = umidita;
      umidMax = umidita;

      giornoPrecedente =
        timeinfo.tm_mday;

      int oggi =
        dataNumerica(timeinfo);

      salvaMinMax(oggi);
    }
  }


  // ===================================================
  // DHT22 OGNI 3 SECONDI
  // ===================================================

  if (millis() - ultimoDHT >= 3000) {

    ultimoDHT = millis();

    statoDHT = false;

    float t = dht.readTemperature();
    float h = dht.readHumidity();

    if (!isnan(t) && !isnan(h)) {

      statoDHT = true;

      struct tm letturaTime;
      if (getLocalTime(&letturaTime, 10)) {
        snprintf(
          ultimaLetturaDHT,
          sizeof(ultimaLetturaDHT),
          "%02d:%02d:%02d",
          letturaTime.tm_hour,
          letturaTime.tm_min,
          letturaTime.tm_sec
        );
      }

      temperatura = t;
      umidita = h;

      bool nuovoRecord = false;


      if (temperatura < tempMin) {

        tempMin = temperatura;
        nuovoRecord = true;
      }


      if (temperatura > tempMax) {

        tempMax = temperatura;
        nuovoRecord = true;
      }


      if (umidita < umidMin) {

        umidMin = umidita;
        nuovoRecord = true;
      }


      if (umidita > umidMax) {

        umidMax = umidita;
        nuovoRecord = true;
      }


      if (nuovoRecord)
        datiDaSalvare = true;


      if (!paginaMinMax)
        aggiornaPrincipale();
    }
  }


  // ===================================================
  // REGISTRA STORICO OGNI 5 MINUTI
  // ===================================================

  if (
    millis() - ultimoStorico >=
    intervalloStorico
  ) {

    ultimoStorico = millis();

    registraStorico();
  }


  // ===================================================
  // SALVATAGGIO MIN/MAX
  // ===================================================

  if (
    datiDaSalvare &&
    oraOK &&
    millis() - ultimoSalvataggio >=
    intervalloSalvataggio
  ) {

    ultimoSalvataggio = millis();

    int oggi =
      dataNumerica(timeinfo);

    salvaMinMax(oggi);
  }


  // ===================================================
  // CAMBIO PAGINA LCD
  // ===================================================

  if (!paginaMinMax) {

    // Principale 20 secondi
    if (
      millis() - ultimoCambio >= 20000
    ) {

      paginaMinMax = true;

      ultimoCambio = millis();

      disegnaMinMax();
    }
  }

  else {

    // MIN/MAX 4 secondi
    if (
      millis() - ultimoCambio >= 4000
    ) {

      paginaMinMax = false;

      ultimoCambio = millis();

      disegnaPrincipale();
      aggiornaPrincipale();
    }
  }


  // ===================================================
  // DATA E ORA LCD
  // ===================================================

  if (
    !paginaMinMax &&
    oraOK &&
    millis() - ultimoOrologio >= 1000
  ) {

    ultimoOrologio = millis();

    char riga[21];

    snprintf(
      riga,
      sizeof(riga),
      "%02d/%02d/%04d %02d:%02d:%02d",

      timeinfo.tm_mday,
      timeinfo.tm_mon + 1,
      timeinfo.tm_year + 1900,

      timeinfo.tm_hour,
      timeinfo.tm_min,
      timeinfo.tm_sec
    );

    lcd.setCursor(0, 3);
    lcd.print(riga);
  }


  delay(20);
}