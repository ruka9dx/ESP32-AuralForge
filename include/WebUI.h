#pragma once

#include <Arduino.h>

// AuralForge Web UI: 単一HTMLで完結するコントロールページ。
// 外部リソースを一切使わないので、APモード (インターネットなし) でも動作する。
const char WEB_UI_HTML[] PROGMEM = R"AFWEB(<!DOCTYPE html>
<html lang="ja">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<meta name="theme-color" content="#101418">
<meta name="apple-mobile-web-app-capable" content="yes">
<title>AuralForge</title>
<style>
  :root { color-scheme: dark; }
  * { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
  body { margin: 0; font-family: system-ui, -apple-system, "Hiragino Sans", sans-serif;
         background: #101418; color: #e8edf2; padding: 14px 14px 40px; }
  .wrap { max-width: 560px; margin: 0 auto; }
  header { display: flex; align-items: baseline; gap: 10px; margin: 4px 0 2px; }
  h1 { font-size: 22px; margin: 0; letter-spacing: .04em; }
  .ver { color: #8b98a5; font-size: 12px; }
  .status { color: #8b98a5; font-size: 13px; margin: 6px 0 14px; line-height: 1.5; }
  .status b { color: #e8edf2; font-weight: 600; }
  .dot { display: inline-block; width: 8px; height: 8px; border-radius: 50%;
         background: #5b6771; vertical-align: 1px; margin-right: 5px; }
  .dot.on { background: #3ddc84; }
  section { background: #171d23; border: 1px solid #232c34; border-radius: 14px;
            padding: 14px; margin-bottom: 12px; }
  h2 { font-size: 13px; margin: 0 0 10px; color: #9fb0bf; letter-spacing: .08em; }
  .row { display: flex; align-items: center; gap: 10px; }
  .grow { flex: 1; }
  button { background: #232c34; color: #e8edf2; border: 1px solid #303c46;
           border-radius: 10px; padding: 9px 12px; font-size: 14px; cursor: pointer; }
  button:active { background: #2e3944; }
  button.primary { background: #0f6cbd; border-color: #0f6cbd; }
  button.danger { color: #ff9d94; }
  button:disabled { opacity: .4; }
  .transport { display: flex; gap: 10px; justify-content: center; }
  .transport button { font-size: 18px; padding: 10px 20px; border-radius: 999px; }
  input[type=range] { width: 100%; accent-color: #2f9e6e; height: 32px; }
  .val { font-variant-numeric: tabular-nums; color: #3ddc84; font-size: 14px;
         min-width: 58px; text-align: right; }
  .chips { display: flex; flex-wrap: wrap; gap: 8px; }
  .chip { border-radius: 999px; padding: 8px 13px; font-size: 13px; }
  .chip.sel { background: #0f6cbd; border-color: #0f6cbd; color: #fff; }
  .seg { display: flex; background: #101418; border: 1px solid #303c46; border-radius: 999px; padding: 3px; }
  .seg button { border: none; background: transparent; border-radius: 999px; padding: 7px 16px; }
  .seg button.sel { background: #0f6cbd; color: #fff; }
  .fxrow { padding: 9px 0; border-bottom: 1px solid #20272e; }
  .fxrow:last-child { border-bottom: none; }
  .fxrow .name { font-size: 14px; display: flex; justify-content: space-between; }
  .fxrow .name .tag { color: #8b98a5; font-size: 11px; }
  .fxrow.sel .name { color: #3ddc84; }
  .preset { display: flex; align-items: center; gap: 8px; padding: 7px 0;
            border-bottom: 1px solid #20272e; }
  .preset:last-child { border-bottom: none; }
  .preset .label { flex: 1; font-size: 14px; }
  .preset .label.empty { color: #5b6771; }
  .preset button { padding: 6px 10px; font-size: 12px; }
  .note { color: #8b98a5; font-size: 12px; line-height: 1.6; }
  .hidden { display: none; }
</style>
</head>
<body>
<div class="wrap">
  <header><h1>AuralForge</h1><span class="ver">Web Control</span></header>
  <div class="status" id="status">接続中…</div>

  <section>
    <h2>TRANSPORT</h2>
    <div class="transport">
      <button id="btnPrev" title="前の曲">⏮</button>
      <button id="btnPlay" class="primary" title="再生 / 一時停止">▶</button>
      <button id="btnNext" title="次の曲">⏭</button>
    </div>
    <div class="row" style="margin-top:10px">
      <span style="font-size:13px">音量</span>
      <input type="range" id="volume" min="0" max="127" step="1" class="grow">
      <span class="val" id="volumeVal"></span>
    </div>
  </section>

  <section>
    <div class="row">
      <h2 class="grow" style="margin:0">EFFECT MODE</h2>
      <div class="seg">
        <button id="segSingle">Single</button>
        <button id="segMulti">Multi</button>
      </div>
    </div>

    <div id="singlePane">
      <div class="chips" id="chips" style="margin-top:12px"></div>
      <div id="singleSliders" style="margin-top:8px"></div>
      <div class="row" style="margin-top:6px">
        <button id="btnResetCurrent">現在の設定をリセット</button>
      </div>
    </div>

    <div id="multiPane" class="hidden">
      <div id="multiRows"></div>
      <div class="row" style="margin-top:10px">
        <button id="btnResetAll" class="danger">全エフェクトをリセット</button>
      </div>
      <p class="note">行の名前をタップすると、本体エンコーダの調整対象もそのエフェクトに切り替わります。</p>
    </div>
  </section>

  <section>
    <h2>PRESETS</h2>
    <div id="presets"></div>
    <p class="note">プリセットは本体の不揮発メモリに保存されます（単体／マルチ両方の設定を含む）。</p>
  </section>

  <p class="note" id="wifiInfo"></p>
</div>

<script>
"use strict";
const FX = ["OFF","Reverb","Chorus","Metallic","Filter","Echo","Flanger","Tremolo","Bass","Lo-Fi","Karaoke"];
const FX_REVERB = 1, FX_FILTER = 4;
let S = null;              // 最新の状態
let dragging = null;       // ドラッグ中のスライダーID
const sendTimers = {};

const $ = id => document.getElementById(id);
const pct = v => (v / 10).toFixed(1) + "%";

async function api(path) {
  const r = await fetch(path, { method: "POST" });
  if (r.ok) { S = await r.json(); render(); }
}
async function poll() {
  try {
    const r = await fetch("/api/state", { cache: "no-store" });
    if (r.ok) { S = await r.json(); render(); }
  } catch (e) { /* 次のポーリングで再試行 */ }
}
function sendLater(key, path) {
  if (sendTimers[key]) return;
  sendTimers[key] = setTimeout(() => { delete sendTimers[key]; api(path); }, 70);
}
function slider(id, min, max, value, oninput) {
  const el = document.createElement("input");
  el.type = "range"; el.min = min; el.max = max; el.step = 1; el.value = value; el.id = id;
  el.addEventListener("pointerdown", () => dragging = id);
  el.addEventListener("pointerup", () => { dragging = null; poll(); });
  el.addEventListener("input", () => oninput(parseInt(el.value, 10), el));
  return el;
}
function sliderRow(label, id, value, oninput, max = 1000) {
  const row = document.createElement("div");
  const head = document.createElement("div"); head.className = "row";
  const name = document.createElement("span"); name.textContent = label; name.style.fontSize = "13px";
  const val = document.createElement("span"); val.className = "val"; val.id = id + "Val";
  val.textContent = pct(value);
  head.append(name, val);
  const s = slider(id, 0, max, value, (v) => { val.textContent = pct(v); oninput(v); });
  row.append(head, s);
  return row;
}

function render() {
  if (!S) return;
  // --- ステータス ---
  const st = $("status");
  const title = S.title ? "「" + S.title + "」" : "曲名なし";
  st.innerHTML = '<span class="dot' + (S.bt ? " on" : "") + '"></span>' +
    (S.bt ? "<b>Bluetooth接続中</b> " + title + (S.playing ? "（再生中）" : "（停止中）")
          : "Bluetooth未接続");
  $("wifiInfo").textContent = "Wi-Fi: " + S.wifiMode + " / " + S.ip +
    "（http://" + location.hostname + " でもアクセスできます）";
  $("btnPlay").textContent = S.playing ? "⏸" : "▶";

  // --- 音量 ---
  if (dragging !== "volume") $("volume").value = S.volume;
  $("volumeVal").textContent = Math.round(S.volume / 127 * 100) + "%";

  // --- モード切替 ---
  $("segSingle").classList.toggle("sel", !S.multi);
  $("segMulti").classList.toggle("sel", S.multi);
  $("singlePane").classList.toggle("hidden", S.multi);
  $("multiPane").classList.toggle("hidden", !S.multi);
  if (!S.multiAvailable) $("segMulti").disabled = true;

  if (!S.multi) renderSingle(); else renderMulti();
  renderPresets();
}

function renderSingle() {
  const chips = $("chips");
  chips.innerHTML = "";
  FX.forEach((name, i) => {
    const b = document.createElement("button");
    b.className = "chip" + (S.mode === i ? " sel" : "");
    b.textContent = name;
    b.onclick = () => api("/api/mode?m=" + i);
    chips.appendChild(b);
  });

  const pane = $("singleSliders");
  pane.innerHTML = "";
  if (S.mode === 0) {
    pane.innerHTML = '<p class="note">エフェクトはOFFです。上のチップから選んでください。</p>';
    return;
  }
  if (S.mode === FX_REVERB) {
    pane.appendChild(sliderRow("Reverb MIX", "sRevMix", S.revMix,
      v => sendLater("revmix", "/api/set?target=revmix&v=" + v)));
    pane.appendChild(sliderRow("Reverb DECAY", "sRevDecay", S.revDecay,
      v => sendLater("revdecay", "/api/set?target=revdecay&v=" + v)));
    const note = document.createElement("p"); note.className = "note";
    note.textContent = "本体エンコーダの調整対象は現在 " + (S.revDecaySel ? "DECAY" : "MIX") +
      " です（本体のエンコーダ長押しで切替）。";
    pane.appendChild(note);
    return;
  }
  if (S.mode === FX_FILTER) {
    const row = sliderRow("Filter（中央=素通し）", "sFilter", S.filter,
      v => sendLater("filter", "/api/set?target=filter&v=" + v));
    pane.appendChild(row);
    return;
  }
  pane.appendChild(sliderRow(FX[S.mode], "sStd", S.std,
    v => sendLater("std", "/api/set?target=std&v=" + v)));
}

function renderMulti() {
  const pane = $("multiRows");
  pane.innerHTML = "";
  for (let m = 1; m < FX.length; m++) {
    const row = document.createElement("div");
    row.className = "fxrow" + (S.selected === m ? " sel" : "");
    const head = document.createElement("div"); head.className = "name";
    const nm = document.createElement("span"); nm.textContent = FX[m];
    nm.style.cursor = "pointer";
    nm.onclick = () => api("/api/mode?m=" + m);
    const tag = document.createElement("span"); tag.className = "tag";
    tag.textContent = S.selected === m ? "調整対象" : "";
    head.append(nm, tag);
    row.appendChild(head);
    const val = document.createElement("span");
    const s = slider("mAmt" + m, 0, 1000, S.multiAmounts[m], (v, el) => {
      el.nextSibling.textContent = pct(v);
      sendLater("multi" + m, "/api/set?target=multi&m=" + m + "&v=" + v);
    });
    val.className = "val"; val.textContent = pct(S.multiAmounts[m]);
    const line = document.createElement("div"); line.className = "row";
    line.append(s, val);
    row.appendChild(line);
    pane.appendChild(row);
  }
  // Reverb DECAY はマルチでも共通パラメーター
  const d = sliderRow("Reverb DECAY（共通）", "mRevDecay", S.revDecay,
    v => sendLater("revdecay", "/api/set?target=revdecay&v=" + v));
  pane.appendChild(d);
}

function renderPresets() {
  const pane = $("presets");
  pane.innerHTML = "";
  S.presets.forEach((used, i) => {
    const row = document.createElement("div"); row.className = "preset";
    const label = document.createElement("span");
    label.className = "label" + (used ? "" : " empty");
    label.textContent = "Preset " + (i + 1) + (used ? "" : "（空）");
    const load = document.createElement("button"); load.textContent = "読込";
    load.disabled = !used;
    load.onclick = () => api("/api/preset/load?slot=" + i);
    const save = document.createElement("button"); save.textContent = "保存";
    save.onclick = () => api("/api/preset/save?slot=" + i);
    const del = document.createElement("button"); del.textContent = "削除";
    del.className = "danger"; del.disabled = !used;
    del.onclick = () => api("/api/preset/delete?slot=" + i);
    row.append(label, load, save, del);
    pane.appendChild(row);
  });
}

// --- 固定コントロールの配線 ---
$("volume").addEventListener("pointerdown", () => dragging = "volume");
$("volume").addEventListener("pointerup", () => { dragging = null; poll(); });
$("volume").addEventListener("input", e => {
  const v = parseInt(e.target.value, 10);
  $("volumeVal").textContent = Math.round(v / 127 * 100) + "%";
  sendLater("volume", "/api/volume?v=" + v);
});
$("btnPlay").onclick = () => api("/api/transport?cmd=playpause");
$("btnNext").onclick = () => api("/api/transport?cmd=next");
$("btnPrev").onclick = () => api("/api/transport?cmd=prev");
$("segSingle").onclick = () => api("/api/multi?on=0");
$("segMulti").onclick = () => api("/api/multi?on=1");
$("btnResetCurrent").onclick = () => api("/api/reset?scope=current");
$("btnResetAll").onclick = () => api("/api/reset?scope=all");

poll();
setInterval(poll, 1000);
</script>
</body>
</html>
)AFWEB";
