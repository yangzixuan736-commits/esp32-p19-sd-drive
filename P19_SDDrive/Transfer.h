#pragma once
#include <WebServer.h>
#include <SD.h>
#include <esp_system.h>
#include <fcntl.h>
#include <unistd.h>
#include "Checks.h"

// 同步 WebServer 一次只处理一个请求。上传期间正式文件名始终不被写入。
class Transfer {
  static constexpr size_t LIMIT = 8 * 1024 * 1024;
  int fd = -1;
  char temporary[16] = {};
  char finalPath[80] = {};
  bool seen = false, complete = false, ownsTemporary = false;
  uint32_t expectedCrc = 0;
  size_t expectedSize = 0, received = 0;
  int status = 0;
  const char *message = "";

  void discard() {
    if (fd >= 0) {
      ::close(fd);
      fd = -1;
    }
    if (ownsTemporary) {
      if (!SD.remove(temporary)) Serial.printf("Temporary file left: %s\n", temporary);
      ownsTemporary = false;
    }
  }

  void fail(int code, const char *reason) {
    if (!status) {
      status = code;
      message = reason;
    }
    discard();
  }

  void start(WebServer &server, const String &name) {
    if (seen) return fail(400, "每次只能上传一个文件。");
    seen = true;
    if (!checks::safeName(name.c_str(), name.length())) return fail(400, "文件名不符合规则。");
    snprintf(finalPath, sizeof(finalPath), "/SHARE/%s", name.c_str());
    if (SD.exists(finalPath)) return fail(409, "文件已存在，请改名后重试。");
    String bytes = server.header("X-Bytes");
    String crc = server.header("X-CRC32");
    if (!bytes.length() || bytes.length() > 8 || strspn(bytes.c_str(), "0123456789") != bytes.length() ||
        crc.length() != 8 || strspn(crc.c_str(), "0123456789ABCDEFabcdef") != 8)
      return fail(400, "缺少文件大小或校验值。");
    expectedSize = strtoul(bytes.c_str(), nullptr, 10);
    expectedCrc = strtoul(crc.c_str(), nullptr, 16);
    if (expectedSize > LIMIT) return fail(413, "超过 8 MiB 限制。");

    // SD.begin 挂载到 /sd。用排他创建防止截断卡上已有的同名文件。
    char vfsPath[24];
    snprintf(temporary, sizeof(temporary), "/U%07lX.TMP", (unsigned long)(esp_random() & 0x0FFFFFFF));
    snprintf(vfsPath, sizeof(vfsPath), "/sd%s", temporary);
    fd = ::open(vfsPath, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return fail(507, "无法新建临时文件，请检查卡或重试。");
    ownsTemporary = true;
    Serial.printf("Receiving %u bytes via %s\n", unsigned(expectedSize), temporary);
  }

  bool verify() {
    File f = SD.open(temporary, FILE_READ);
    if (!f || f.isDirectory() || f.size() != expectedSize) return false;
    uint8_t block[1024];
    size_t remaining = expectedSize;
    uint32_t crc = 0xffffffffU;
    while (remaining > 0) {
      const size_t n = remaining > sizeof(block) ? sizeof(block) : remaining;
      if (f.read(block, n) != n) return false;
      crc = checks::crcUpdate(crc, block, n);
      remaining -= n;
      if ((remaining & 0xffffU) < sizeof(block)) delay(1);
    }
    f.close();
    return (~crc) == expectedCrc;
  }

public:
  // 调用入口已核对 multipart 类型。仅在鉴权通过后允许创建临时文件。
  void receive(WebServer &server, bool authorized) {
    HTTPUpload &part = server.upload();
    if (part.status == UPLOAD_FILE_ABORTED) return fail(400, "传输中断。");
    if (status) return;
    if (part.status == UPLOAD_FILE_START) {
      if (!authorized) return fail(403, "请重新登录并刷新页面。");
      if (part.name != "file") return fail(400, "表单字段错误。");
      return start(server, part.filename);
    }
    if (fd < 0) return fail(400, "上传顺序无效。");
    if (part.status == UPLOAD_FILE_WRITE) {
      size_t n = part.currentSize;
      if (n > expectedSize - received) return fail(413, "收到的数据超过声明大小。");
      if (n && ::write(fd, part.buf, n) != (ssize_t)n) return fail(507, "写卡失败，请检查剩余空间。");
      received += n;
    } else if (part.status == UPLOAD_FILE_END) {
      if (part.totalSize != expectedSize || received != expectedSize) return fail(400, "文件长度不符。");
      int synced = ::fsync(fd);
      int closed = ::close(fd);
      fd = -1;
      if (synced || closed) return fail(507, "保存失败，请检查卡。");
      complete = true;
    }
  }

  // 整个请求成功解析后才允许提交。先重新打开读回校验，再检查一次重名。
  void finish(WebServer &server) {
    if (!status && !complete) fail(400, "未收到完整文件。");
    if (!status && !verify()) fail(422, "读回校验失败，文件未发布。");
    if (!status && SD.exists(finalPath)) fail(409, "已有同名文件。");
    if (!status && !SD.rename(temporary, finalPath)) fail(507, "无法保存文件。");
    if (status) {
      server.send(status, "text/plain; charset=utf-8", message);
      return;
    }
    ownsTemporary = false;
    Serial.printf("Saved %s (%u bytes)\n", finalPath, unsigned(received));
    server.send(201, "text/plain; charset=utf-8", "保存成功。");
  }

  void reset() {
    if (seen || status) {
      discard();
      *this = Transfer();
    }
  }
};
