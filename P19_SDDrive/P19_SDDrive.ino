#include <WiFi.h>
#include <WebServer.h>
#include <SPI.h>
#include <SD.h>
#include <esp_random.h>
#include "DrivePage.h"
#include "Transfer.h"

constexpr uint8_t CARD_CS = 5;
WebServer server(80);
Transfer transfer;
char hotspot[24], wifiKey[17], webKey[17], token[17];
bool ready = false;

void randomKey(char *output) {
  const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (int i = 0; i < 16; ++i) output[i] = alphabet[esp_random() & 31];
  output[16] = 0;
}

void showAccess() {
  Serial.printf("\nWi-Fi: %s\nWi-Fi password: %s\n", hotspot, wifiKey);
  Serial.printf("Open http://%s/\nLogin: owner\nWeb password: %s\n",
                WiFi.softAPIP().toString().c_str(), webKey);
  Serial.println("Send ? here to repeat. Reset changes both passwords.");
}

bool signedIn() {
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.sendHeader("X-Frame-Options", "DENY");
  if (server.authenticate("owner", webKey)) return true;
  server.requestAuthentication(BASIC_AUTH, "SDDrive", "Login required");
  return false;
}

void listFiles() {
  if (!signedIn()) return;
  File root = SD.open("/SHARE");
  if (!root || !root.isDirectory()) {
    server.send(503, "text/plain; charset=utf-8", "无法读取共享目录，请检查卡。");
    return;
  }
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html; charset=utf-8", "");
  server.sendContent_P(PAGE_TOP);
  unsigned count = 0;
  for (File entry = root.openNextFile(); entry; entry = root.openNextFile()) {
    String name = entry.name();
    // 白名单同时排除了 HTML 标记、引号、URL 参数分隔符及目录分隔符。
    if (!entry.isDirectory() && checks::safeName(name.c_str(), name.length())) {
      char row[256];
      snprintf(row, sizeof(row), "<li><a download href=\"/get?name=%s\">%s</a><small>%lu B</small></li>",
               name.c_str(), name.c_str(), (unsigned long)entry.size());
      server.sendContent(row);
      ++count;
    }
    entry.close();
    delay(1);
  }
  root.close();
  if (!count) server.sendContent("<li>暂无可下载文件</li>");
  server.sendContent("</ul></section><input type=\"hidden\" id=\"token\" value=\"");
  server.sendContent(token);
  server.sendContent("\">");
  server.sendContent_P(PAGE_BOTTOM);
  server.sendContent("");
}

void downloadFile() {
  if (!signedIn()) return;
  String name = server.arg("name");
  if (!checks::safeName(name.c_str(), name.length())) {
    server.send(400, "text/plain", "Invalid name");
    return;
  }
  char path[80];
  snprintf(path, sizeof(path), "/SHARE/%s", name.c_str());
  File file = SD.open(path, FILE_READ);
  if (!file || file.isDirectory()) {
    server.send(404, "text/plain", "File not found");
    return;
  }
  server.sendHeader("Content-Disposition", String("attachment; filename=\"") + name + "\"");
  size_t bytes = server.streamFile(file, "application/octet-stream");
  if (bytes != file.size()) Serial.println("Download interrupted");
  file.close();
}

void uploadPart() {
  if (!server.header("Content-Type").startsWith("multipart/form-data")) return;
  bool start = server.upload().status == UPLOAD_FILE_START;
  bool authorized = start && server.header("X-Drive") == token && server.authenticate("owner", webKey);
  transfer.receive(server, authorized);
}

void afterUpload() {
  if (!signedIn()) return;
  if (server.header("X-Drive") != token) {
    server.send(403, "text/plain; charset=utf-8", "请刷新页面后重试。");
    return;
  }
  transfer.finish(server);
}

void setup() {
  Serial.begin(115200);
  SPI.begin(18, 19, 23, CARD_CS);
  if (!SD.begin(CARD_CS, SPI, 4000000, "/sd", 5, false) || SD.cardType() == CARD_NONE) {
    Serial.println("SD mount failed. Check FAT32 card, power and SPI. No formatting performed.");
    return;
  }
  if (!SD.exists("/SHARE") && !SD.mkdir("/SHARE")) {
    Serial.println("Cannot create /SHARE. Check SD card.");
    return;
  }
  File folder = SD.open("/SHARE");
  if (!folder || !folder.isDirectory()) {
    Serial.println("/SHARE must be a directory.");
    return;
  }
  folder.close();

  WiFi.persistent(false);
  if (!WiFi.mode(WIFI_AP)) {
    Serial.println("Wi-Fi initialization failed.");
    return;
  }
  // 射频启用后获取硬件随机数。两个密码相互独立，重启后更换。
  snprintf(hotspot, sizeof(hotspot), "ESP32-SD-%04X", unsigned(ESP.getEfuseMac() & 0xFFFF));
  randomKey(wifiKey);
  randomKey(webKey);
  randomKey(token);
  if (!WiFi.softAP(hotspot, wifiKey, 6, false, 1)) {
    Serial.println("Access point failed.");
    return;
  }
  const char *headers[] = {"Content-Type", "X-Drive", "X-Bytes", "X-CRC32"};
  server.collectHeaders(headers, 4);
  server.on("/", HTTP_GET, listFiles);
  server.on("/get", HTTP_GET, downloadFile);
  server.on("/upload", HTTP_POST, afterUpload, uploadPart);
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
  ready = true;
  showAccess();
}

void loop() {
  if (!ready) {
    delay(500);
    return;
  }
  if (Serial.available() && Serial.read() == '?') showAccess();
  server.handleClient();
  // WebServer 在一次 handleClient 内同步处理完整请求或中止。
  transfer.reset();
  delay(2);
}
