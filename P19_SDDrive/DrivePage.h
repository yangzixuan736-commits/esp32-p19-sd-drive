#pragma once
#include <Arduino.h>

// 页面资源全部来自开发板，不加载外部字体、脚本或样式表。
static const char PAGE_TOP[] PROGMEM = R"PAGE(<!doctype html>
<html lang="zh-CN"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>掌上文件盘</title>
<style>
*{box-sizing:border-box}body{margin:0;background:#edf2f0;color:#183733;font:16px/1.6 system-ui,sans-serif}
main{max-width:720px;margin:5vh auto;padding:0 18px}
header{display:flex;justify-content:space-between;align-items:center}
h1{font-size:1.65rem}h2{font-size:1.1rem;margin:0 0 .7em}
section{background:white;padding:20px;border-radius:16px;margin:12px 0}
p{margin:6px 0 14px;color:#46625d;font-size:.9rem}
input{width:100%;font:inherit}
button{font:inherit;color:white;background:#086654;border:0;padding:.55em 1.2em;border-radius:9px;cursor:pointer}
button:disabled{opacity:.5}progress{width:100%;height:10px;accent-color:#086654}
output{display:block;min-height:1.6em;margin:6px 0;color:#924224}
a{color:#086654;overflow-wrap:anywhere}
ul{padding:0;margin:0}li{display:flex;justify-content:space-between;gap:14px;border-top:1px solid #dbe5e3;padding:.65em 0}
small{flex:none;color:#46625d;font-variant-numeric:tabular-nums}
</style></head><body><main>
<header><h1>掌上文件盘</h1><small>ESP32 · 离线</small></header>
<section><h2>上传到 /SHARE</h2>
<p>一次一个文件，最多 8 MiB。名称限 1～63 个英文字母、数字、点、短横线或下划线，不能以点开头或结尾，不能含连续两点。重名文件不会覆盖。</p>
<form id="send"><input aria-label="选择文件" id="pick" type="file" required>
<progress id="bar" max="100" value="0"></progress><output id="notice" role="status"></output>
<button id="save">上传并校验</button></form>
<noscript>上传需要启用 JavaScript。</noscript>
</section><section><h2>共享文件</h2><p>点击文件名下载。传输期间保持连接和供电。</p><ul>
)PAGE";

static const char PAGE_BOTTOM[] PROGMEM = R"PAGE(
<script>
const form = document.getElementById('send');
const info = document.getElementById('notice');
const save = document.getElementById('save');
const bar = document.getElementById('bar');
function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) {
    crc ^= byte;
    for (let i = 0; i < 8; ++i) crc = (crc >>> 1) ^ ((crc & 1) ? 0xedb88320 : 0);
  }
  return ((~crc) >>> 0).toString(16).padStart(8, '0');
}
form.addEventListener('submit', async event => {
  event.preventDefault();
  const file = document.getElementById('pick').files[0];
  if (!file || save.disabled) return;
  if (file.size > 8388608) { info.value = '文件超过 8 MiB。'; return; }
  if (!/^[A-Za-z0-9_-][A-Za-z0-9._-]{0,62}$/.test(file.name) ||
      file.name.includes('..') || file.name.endsWith('.')) {
    info.value = '请按上方规则改名后重试。'; return;
  }
  save.disabled = true;
  bar.value = 0;
  info.value = '正在计算校验值…';
  try {
    const crc = crc32(new Uint8Array(await file.arrayBuffer()));
    const data = new FormData();
    data.append('file', file);
    const xhr = new XMLHttpRequest();
    xhr.open('POST', '/upload');
    xhr.setRequestHeader('X-Drive', document.getElementById('token').value);
    xhr.setRequestHeader('X-Bytes', String(file.size));
    xhr.setRequestHeader('X-CRC32', crc);
    xhr.upload.onprogress = e => {
      if (e.lengthComputable) bar.value = 100 * e.loaded / e.total;
      info.value = bar.value === 100 ? '正在读回校验，暂勿断电…' : '上传中…';
    };
    xhr.onload = () => {
      if (xhr.status === 201) {
        info.value = '已通过校验，正在刷新…';
        setTimeout(() => location.reload(), 600);
      } else {
        info.value = xhr.responseText || '上传失败，请刷新页面后重试。';
        save.disabled = false;
      }
    };
    xhr.onerror = () => {
      info.value = '连接中断。请重连热点并刷新列表，确认文件是否已保存。';
      save.disabled = false;
    };
    xhr.send(data);
  } catch (e) {
    info.value = '读取文件失败，请用新版浏览器重新选择。';
    save.disabled = false;
  }
});
</script></main></body></html>)PAGE";
