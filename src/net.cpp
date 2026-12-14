#include "net.h"
#include "config.h"
#include "secrets.h"

#include <WiFi.h>
#include <WiFiMulti.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <HTTPUpdate.h>
#include <Preferences.h>
#include <sys/time.h>
#include <esp_sntp.h>
#include <strings.h>

#define T(x)       "mascota/" MQTT_ID "/" x
#define T_CMD      T("cmd")
#define T_STATUS   T("estado")
#define T_EVENT       T("ev")
#define T_ONLINE   T("online")

NetworkState networkState;

struct NetworkEvent { char topic[64]; char msg[48]; };

static QueueHandle_t incomingQueue, outgoingQueue;
static WiFiClientSecure *sec;
static PubSubClient *mqttClient;
static volatile bool otaRequested;
static volatile bool ntpSync;
static WebServer *portal;
static DNSServer dnsPortal;
static bool portalActive;
static bool portalConfigured;
static volatile bool restartAfterProvisioning;

static String escapeHtml(const String &inputText) {
  String escaped;
  escaped.reserve(inputText.length());
  for (size_t i = 0; i < inputText.length(); i++) {
    switch (inputText[i]) {
      case '&': escaped += F("&amp;"); break;
      case '<': escaped += F("&lt;"); break;
      case '>': escaped += F("&gt;"); break;
      case '"': escaped += F("&quot;"); break;
      case '\'': escaped += F("&#39;"); break;
      default: escaped += inputText[i]; break;
    }
  }
  return escaped;
}

static void portalPage() {
  String html = F(
    "<!doctype html><html lang='es'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<meta charset='utf-8'><title>Configurar mascota</title>"
    "<style>body{font:17px sans-serif;max-width:440px;margin:2em auto;padding:0 1em}"
    "input,select,button{box-sizing:border-box;width:100%;padding:12px;margin:8px 0}"
    "button{background:#356f91;color:white;border:0;border-radius:6px}</style>"
    "<h2>Conectar a Wi-Fi</h2><p>Elige la red de esta casa e introduce su contraseña.</p>"
    "<form method='post' action='/guardar'><label>Red Wi-Fi</label><select name='ssid'>");
  int networks = WiFi.scanNetworks();
  for (int i = 0; i < networks; i++) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length()) continue;
    html += F("<option value='");
    html += escapeHtml(ssid);
    html += F("'>");
    html += escapeHtml(ssid);
    html += F(" (");
    html += String(WiFi.RSSI(i));
    html += F(" dBm)</option>");
  }
  WiFi.scanDelete();
  html += F(
    "</select><p>Si la red no aparece, escribe el nombre manualmente.</p>"
    "<input name='ssid_manual' maxlength='32' placeholder='Nombre de red manual'>"
    "<label>Contraseña Wi-Fi</label><input name='password' type='password' maxlength='63' "
    "autocomplete='new-password' placeholder='Contraseña (vacía si la red es abierta)'>"
    "<button type='submit'>Guardar y conectar</button></form></html>");
  portal->send(200, "text/html; charset=utf-8", html);
}

static void savePortalWifi() {
  String ssid = portal->arg("ssid_manual");
  if (!ssid.length()) ssid = portal->arg("ssid");
  String pass = portal->arg("password");
  if (!ssid.length() || ssid.length() > 32 || pass.length() > 63 ||
      (pass.length() > 0 && pass.length() < 8)) {
    portal->send(400, "text/html; charset=utf-8",
                 "<meta charset='utf-8'><p>Nombre o contraseña no válidos.</p><a href='/'>Volver</a>");
    return;
  }

  Preferences p;
  if (!p.begin("mascota", false)) {
    portal->send(500, "text/plain; charset=utf-8", "No se pudo guardar la configuración.");
    return;
  }
  size_t savedSsidLength = p.putString("wifiSsid", ssid);
  size_t savedPasswordLength = p.putString("wifiPass", pass);
  p.end();
  if (savedSsidLength != ssid.length() || savedPasswordLength != pass.length()) {
    portal->send(500, "text/plain; charset=utf-8", "No se pudo guardar la configuración.");
    return;
  }
  portal->send(200, "text/html; charset=utf-8",
               "<meta charset='utf-8'><h2>Guardado</h2><p>La mascota se reiniciará y probará la red.</p>");
  restartAfterProvisioning = true;
}

static void startPortal() {
  uint64_t mac = ESP.getEfuseMac();
  char name[24];
  unsigned code = (unsigned)(mac & 0xFFFF);
  char password[16];
  snprintf(name, sizeof name, "Mascota-%04X", code);
  snprintf(password, sizeof password, "Mascota%04X", code);
  WiFi.mode(WIFI_AP_STA);
  if (!WiFi.softAP(name, password)) {
    Serial.println("No se pudo iniciar el punto de acceso de configuración");
    return;
  }

  if (!portal) portal = new WebServer(80);
  if (!portalConfigured) {
    portal->on("/", HTTP_GET, portalPage);
    portal->on("/guardar", HTTP_POST, savePortalWifi);
    portal->onNotFound([]() {
      portal->sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
      portal->send(302, "text/plain", "");
    });
    portalConfigured = true;
  }
  portal->begin();
  dnsPortal.start(53, "*", WiFi.softAPIP());
  portalActive = true;
}

// Saved time
static void onTimeSynchronized(struct timeval *tv) { ntpSync = true; }

static void saveClock() {
  time_t now = time(nullptr);
  if (now < 1700000000) return;                 // No valid time yet.
  Preferences p; p.begin("mascota", false);
  p.putULong64("t", (uint64_t)now);
  p.end();
}

static void restoreClock() {
  if (time(nullptr) > 1700000000) return;
  Preferences p; p.begin("mascota", true);
  uint64_t t = p.getULong64("t", 0);
  p.end();
  if (t > 1700000000ULL) {
    struct timeval tv = { (time_t)t, 0 };
    settimeofday(&tv, nullptr);
    networkState.approximateTime = true;                         // Used until Wi-Fi is available.
  }
}

static const char *const WIFI_NETWORKS[][2] = KNOWN_WIFI_NETWORKS;

// Time
bool getLocalTime(struct tm &t, long *usec) {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  if (tv.tv_sec < 1700000000) return false;      // Not synchronized yet.
  time_t s = tv.tv_sec;
  localtime_r(&s, &t);
  if (usec) *usec = tv.tv_usec;
  return true;
}

// Output
void publishEvent(const char *msg) {
  if (!outgoingQueue) return;
  NetworkEvent e; e.topic[0] = 0;
  strlcpy(e.msg, msg, sizeof e.msg);
  xQueueSend(outgoingQueue, &e, 0);
}

void sendToOtherPet(const char *cmd) {
  if (!outgoingQueue || strlen(OTRA_ID) == 0) return;
  NetworkEvent e;
  strlcpy(e.topic, "mascota/" OTRA_ID "/cmd", sizeof e.topic);
  strlcpy(e.msg, cmd, sizeof e.msg);
  xQueueSend(outgoingQueue, &e, 0);
}

bool pollCommand(Command &c) {
  return incomingQueue && xQueueReceive(incomingQueue, &c, 0) == pdTRUE;
}

static void publishStatus() {
  struct tm tm;
  char time[12] = "--:--:--";
  if (getLocalTime(tm)) strftime(time, sizeof time, "%H:%M:%S", &tm);
  char b[230];
  snprintf(b, sizeof b,
           "{\"v\":\"%s\",\"ip\":\"%s\",\"wifi\":\"%s\",\"rssi\":%d,\"up\":%lu,\"heap\":%u,\"hora\":\"%s\",\"aprox\":%d}",
           FW_VERSION, WiFi.localIP().toString().c_str(), WiFi.SSID().c_str(), WiFi.RSSI(),
           (unsigned long)(millis() / 1000), (unsigned)ESP.getFreeHeap(), time, networkState.approximateTime ? 1 : 0);
  mqttClient->publish(T_STATUS, b, true);
}

// Commands
static void onMessage(char *topic, byte *payload, unsigned int len) {
  char buffer[96];
  if (len >= sizeof buffer) len = sizeof buffer - 1;
  memcpy(buffer, payload, len);
  buffer[len] = 0;

  char *argument = strchr(buffer, ' ');
  if (argument) { *argument++ = 0; while (*argument == ' ') argument++; } else argument = buffer + len;

  Command c;
  strlcpy(c.argument, argument, sizeof c.argument);

  if      (!strcasecmp(buffer, "modo"))  { c.type = CMD_MODE;  xQueueSend(incomingQueue, &c, 0); }
  else if (!strcasecmp(buffer, "animo")) { c.type = CMD_MOOD; xQueueSend(incomingQueue, &c, 0); }
  else if (!strcasecmp(buffer, "noche")) { c.type = CMD_NIGHT; xQueueSend(incomingQueue, &c, 0); }
  else if (!strcasecmp(buffer, "horario")) { c.type = CMD_SCHEDULE; xQueueSend(incomingQueue, &c, 0); }
  else if (!strcasecmp(buffer, "tz") && *argument) {
    setenv("TZ", argument, 1);
    tzset();
    Preferences p; p.begin("mascota", false); p.putString("tz", argument); p.end();
    mqttClient->publish(T_EVENT, "tz ok");
  }
  else if (!strcasecmp(buffer, "update")) { otaRequested = true; }
  else if (!strcasecmp(buffer, "reboot")) { mqttClient->publish(T_EVENT, "reiniciando"); delay(200); ESP.restart(); }
  else if (!strcasecmp(buffer, "ping"))   { publishStatus(); }
  else                                  { mqttClient->publish(T_EVENT, "comando desconocido"); }
}

// OTA update
static void performOta() {
  mqttClient->publish(T_EVENT, "ota inicio");
  mqttClient->disconnect();
  sec->stop();                                    // Free memory used by the broker TLS connection.
  networkState.mqttConnected = false;
  networkState.otaPct = 0;
  networkState.updating = true;

  WiFiClientSecure c;
  c.setInsecure();
  httpUpdate.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  httpUpdate.rebootOnUpdate(false);
  httpUpdate.onProgress([](int cur, int tot) {
    networkState.otaPct = tot > 0 ? (int)((int64_t)cur * 100 / tot) : 0;
  });

  t_httpUpdate_return r = httpUpdate.update(c, OTA_URL);
  if (r == HTTP_UPDATE_OK) {
    vTaskDelay(pdMS_TO_TICKS(500));
    ESP.restart();
  }
  NetworkEvent e; e.topic[0] = 0;
  snprintf(e.msg, sizeof e.msg, "ota fallo: %s", httpUpdate.getLastErrorString().c_str());
  xQueueSend(outgoingQueue, &e, 0);
  networkState.updating = false;
}

// MQTT
static bool connectMqtt() {
  if (!mqttClient->connect("mascota-" MQTT_ID, MQTT_USER, MQTT_PASS, T_ONLINE, 1, true, "0")) return false;
  mqttClient->publish(T_ONLINE, "1", true);
  mqttClient->subscribe(T_CMD, 1);
  publishStatus();
  return true;
}

// Task
static void networkTask(void *) {
  Preferences p; p.begin("mascota", true);
  String tz = p.getString("tz", DEFAULT_TIMEZONE);
  String wifiSsid = p.getString("wifiSsid", "");
  String wifiPassword = p.getString("wifiPass", "");
  p.end();
  restoreClock();                                 // Restore the saved time if Wi-Fi is unavailable.
  sntp_set_time_sync_notification_cb(onTimeSynchronized);
  configTzTime(tz.c_str(), "pool.ntp.org", "time.google.com", "hora.roa.es");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFiMulti wm;
  if (wifiSsid.length()) wm.addAP(wifiSsid.c_str(), wifiPassword.c_str());
  for (auto &r : WIFI_NETWORKS) wm.addAP(r[0], r[1]);

  sec = new WiFiClientSecure();
  sec->setInsecure();                              // TLS certificate verification is disabled (see notes).
  sec->setHandshakeTimeout(10);
  mqttClient = new PubSubClient(*sec);
  mqttClient->setServer(MQTT_HOST, MQTT_PORT);
  mqttClient->setCallback(onMessage);
  mqttClient->setBufferSize(512);
  mqttClient->setKeepAlive(30);

  uint32_t lastConnectionAttempt = 0, lastStatusPublish = 0, lastClockSave = 0;
  uint32_t wifiDisconnectedAt = millis();

  for (;;) {
    networkState.timeValid = time(nullptr) > 1700000000;
    if (ntpSync) { ntpSync = false; networkState.approximateTime = false; saveClock(); lastClockSave = millis(); }
    if (millis() - lastClockSave > 900000UL) { lastClockSave = millis(); saveClock(); }   // Every 15 minutes.

    if (WiFi.status() != WL_CONNECTED) {
      networkState.wifiConnected = false; networkState.mqttConnected = false;
      if (!portalActive && millis() - wifiDisconnectedAt >= 30000)
        startPortal();

      if (portalActive) {
        dnsPortal.processNextRequest();
        portal->handleClient();
        if (restartAfterProvisioning) {
          vTaskDelay(pdMS_TO_TICKS(700));
          ESP.restart();
        }
        vTaskDelay(pdMS_TO_TICKS(20));
        continue;
      }

      if (wm.run(8000) != WL_CONNECTED) vTaskDelay(pdMS_TO_TICKS(3000));
      continue;
    }
    wifiDisconnectedAt = millis();
    if (portalActive) {
      portal->stop();
      dnsPortal.stop();
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      portalActive = false;
    }
    networkState.wifiConnected = true;

    if (otaRequested && mqttClient->connected()) { otaRequested = false; performOta(); continue; }
    otaRequested = false;

    if (!mqttClient->connected()) {
      networkState.mqttConnected = false;
      if (millis() - lastConnectionAttempt > 5000) { lastConnectionAttempt = millis(); connectMqtt(); }
    } else {
      mqttClient->loop();
      networkState.mqttConnected = true;
      if (millis() - lastStatusPublish > 60000) { lastStatusPublish = millis(); publishStatus(); }

      NetworkEvent e;
      while (xQueueReceive(outgoingQueue, &e, 0) == pdTRUE)
        mqttClient->publish(e.topic[0] ? e.topic : T_EVENT, e.msg);
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void startNetwork() {
  incomingQueue = xQueueCreate(8, sizeof(Command));
  outgoingQueue  = xQueueCreate(8, sizeof(NetworkEvent));
  xTaskCreatePinnedToCore(networkTask, "red", 16384, nullptr, 1, nullptr, 0);   // Core 0: keeps networking from blocking the display.
}
