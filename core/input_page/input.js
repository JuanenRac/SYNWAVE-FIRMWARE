// SYNWAVE-FIRMWARE - the local page of an input module. Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
// The key of the pairing lives only in this page: it is not stored in the browser.
"use strict";

const TEXTS = {
"en": {"title":"Input module","simulated":"Simulated module","key":"Access key","show":"Show or hide","connect":"Connect","pair":"Pair (press the button of the module first)","status":"Status","stream":"Stream","input":"Input","firmware":"Firmware","enabled":"On","destination":"Destination address","port":"Port","test_tone":"Test tone","gain_db":"Gain (dB)","termination":"Line termination","save":"Save","saved":"Saved","paired":"Paired. Keep this key: it is shown only once.","file":"Signed image","send":"Send image","confirm":"Keep the new image","sent":"Image accepted; the module restarts","failed":"Refused","state":"State","locked":"Locked","signal":"Signal","peak":"Peak","packets":"Packets","clipped_packets":"Clipped packets","publication_number":"Key list number","pending_confirmation":"Waiting to be confirmed","yes":"Yes","no":"No"},
"es": {"title":"Módulo de entrada","simulated":"Módulo simulado","key":"Llave de acceso","show":"Mostrar u ocultar","connect":"Conectar","pair":"Emparejar (antes pulse el botón del módulo)","status":"Estado","stream":"Emisión","input":"Entrada","firmware":"Firmware","enabled":"Activado","destination":"Dirección de destino","port":"Puerto","test_tone":"Tono de prueba","gain_db":"Ganancia (dB)","termination":"Terminación de línea","save":"Guardar","saved":"Guardado","paired":"Emparejado. Guarde esta llave: solo se muestra una vez.","file":"Imagen firmada","send":"Enviar imagen","confirm":"Conservar la imagen nueva","sent":"Imagen aceptada; el módulo se reinicia","failed":"Rechazado","state":"Situación","locked":"Enganchado","signal":"Señal","peak":"Pico","packets":"Paquetes","clipped_packets":"Paquetes saturados","publication_number":"Número de la lista de claves","pending_confirmation":"A la espera de confirmar","yes":"Sí","no":"No"},
"de": {"title":"Eingangsmodul","simulated":"Simuliertes Modul","key":"Zugangsschlüssel","show":"Anzeigen oder verbergen","connect":"Verbinden","pair":"Koppeln (zuerst die Taste am Modul drücken)","status":"Status","stream":"Datenstrom","input":"Eingang","firmware":"Firmware","enabled":"Ein","destination":"Zieladresse","port":"Port","test_tone":"Testton","gain_db":"Verstärkung (dB)","termination":"Leitungsabschluss","save":"Speichern","saved":"Gespeichert","paired":"Gekoppelt. Bewahren Sie diesen Schlüssel auf: er wird nur einmal angezeigt.","file":"Signiertes Abbild","send":"Abbild senden","confirm":"Neues Abbild behalten","sent":"Abbild angenommen; das Modul startet neu","failed":"Abgelehnt","state":"Zustand","locked":"Synchronisiert","signal":"Signal","peak":"Spitze","packets":"Pakete","clipped_packets":"Übersteuerte Pakete","publication_number":"Nummer der Schlüsselliste","pending_confirmation":"Wartet auf Bestätigung","yes":"Ja","no":"Nein"},
"fr": {"title":"Module d'entrée","simulated":"Module simulé","key":"Clé d'accès","show":"Afficher ou masquer","connect":"Se connecter","pair":"Appairer (appuyez d'abord sur le bouton du module)","status":"État","stream":"Flux","input":"Entrée","firmware":"Micrologiciel","enabled":"Activé","destination":"Adresse de destination","port":"Port","test_tone":"Signal d'essai","gain_db":"Gain (dB)","termination":"Terminaison de ligne","save":"Enregistrer","saved":"Enregistré","paired":"Appairé. Conservez cette clé : elle n'est affichée qu'une fois.","file":"Image signée","send":"Envoyer l'image","confirm":"Garder la nouvelle image","sent":"Image acceptée ; le module redémarre","failed":"Refusé","state":"Situation","locked":"Verrouillé","signal":"Signal","peak":"Crête","packets":"Paquets","clipped_packets":"Paquets saturés","publication_number":"Numéro de la liste de clés","pending_confirmation":"En attente de confirmation","yes":"Oui","no":"Non"},
"it": {"title":"Modulo di ingresso","simulated":"Modulo simulato","key":"Chiave di accesso","show":"Mostra o nascondi","connect":"Collega","pair":"Associa (premere prima il pulsante del modulo)","status":"Stato","stream":"Flusso","input":"Ingresso","firmware":"Firmware","enabled":"Attivo","destination":"Indirizzo di destinazione","port":"Porta","test_tone":"Tono di prova","gain_db":"Guadagno (dB)","termination":"Terminazione di linea","save":"Salva","saved":"Salvato","paired":"Associato. Conservare questa chiave: viene mostrata una sola volta.","file":"Immagine firmata","send":"Invia immagine","confirm":"Mantieni la nuova immagine","sent":"Immagine accettata; il modulo si riavvia","failed":"Rifiutato","state":"Situazione","locked":"Agganciato","signal":"Segnale","peak":"Picco","packets":"Pacchetti","clipped_packets":"Pacchetti saturati","publication_number":"Numero della lista di chiavi","pending_confirmation":"In attesa di conferma","yes":"Sì","no":"No"},
"ja": {"title":"入力モジュール","simulated":"シミュレーションのモジュール","key":"アクセスキー","show":"表示または非表示","connect":"接続","pair":"ペアリング（先にモジュールのボタンを押す）","status":"状態","stream":"ストリーム","input":"入力","firmware":"ファームウェア","enabled":"オン","destination":"送信先アドレス","port":"ポート","test_tone":"テストトーン","gain_db":"ゲイン (dB)","termination":"回線終端","save":"保存","saved":"保存しました","paired":"ペアリングしました。このキーは一度だけ表示されるので保管してください。","file":"署名付きイメージ","send":"イメージを送信","confirm":"新しいイメージを保持","sent":"イメージを受け付けました。モジュールは再起動します","failed":"拒否されました","state":"動作状況","locked":"ロック","signal":"信号","peak":"ピーク","packets":"パケット","clipped_packets":"クリップしたパケット","publication_number":"鍵リストの番号","pending_confirmation":"確認待ち","yes":"はい","no":"いいえ"},
"zh": {"title":"输入模块","simulated":"模拟模块","key":"访问密钥","show":"显示或隐藏","connect":"连接","pair":"配对（请先按模块上的按钮）","status":"状态","stream":"数据流","input":"输入","firmware":"固件","enabled":"开启","destination":"目标地址","port":"端口","test_tone":"测试音","gain_db":"增益 (dB)","termination":"线路端接","save":"保存","saved":"已保存","paired":"配对成功。请保存此密钥：它只显示一次。","file":"已签名的镜像","send":"发送镜像","confirm":"保留新镜像","sent":"镜像已接受；模块正在重启","failed":"已拒绝","state":"工作情况","locked":"已锁定","signal":"信号","peak":"峰值","packets":"数据包","clipped_packets":"削波数据包","publication_number":"密钥列表编号","pending_confirmation":"等待确认","yes":"是","no":"否"},
"pt": {"title":"Módulo de entrada","simulated":"Módulo simulado","key":"Chave de acesso","show":"Mostrar ou ocultar","connect":"Ligar","pair":"Emparelhar (prima primeiro o botão do módulo)","status":"Estado","stream":"Emissão","input":"Entrada","firmware":"Firmware","enabled":"Ativo","destination":"Endereço de destino","port":"Porta","test_tone":"Tom de teste","gain_db":"Ganho (dB)","termination":"Terminação de linha","save":"Guardar","saved":"Guardado","paired":"Emparelhado. Guarde esta chave: só é mostrada uma vez.","file":"Imagem assinada","send":"Enviar imagem","confirm":"Manter a imagem nova","sent":"Imagem aceite; o módulo reinicia","failed":"Recusado","state":"Situação","locked":"Sincronizado","signal":"Sinal","peak":"Pico","packets":"Pacotes","clipped_packets":"Pacotes saturados","publication_number":"Número da lista de chaves","pending_confirmation":"A aguardar confirmação","yes":"Sim","no":"Não"}
};

let language = (navigator.language || "en").slice(0, 2);
if (!(language in TEXTS)) language = "en";
let key = "";

const t = (name) => TEXTS[language][name];

function make(tag, text, parent) {
  const element = document.createElement(tag);
  if (text !== undefined) element.textContent = text;
  if (parent) parent.appendChild(element);
  return element;
}

function say(text) {
  document.getElementById("message").textContent = text;
}

// The button that shows and hides what a secret field holds.
function eye(label, input) {
  const button = make("button", "\u{1F441}", label);
  button.type = "button";
  button.title = t("show");
  button.setAttribute("aria-label", t("show"));
  button.setAttribute("aria-pressed", "false");
  button.onclick = () => {
    const hidden = input.type === "password";
    input.type = hidden ? "text" : "password";
    button.setAttribute("aria-pressed", String(hidden));
  };
}

function field(parent, name, type, value) {
  const label = make("label", undefined, parent);
  make("span", t(name), label);
  const input = make("input", undefined, label);
  input.type = type;
  input.id = name;
  if (type === "checkbox") input.checked = Boolean(value);
  else if (value !== undefined) input.value = value;
  if (type === "password") eye(label, input);
  return input;
}

function button(parent, name, action) {
  const element = make("button", t(name), parent);
  element.type = "button";
  element.onclick = action;
  return element;
}

async function call(method, path, body, type) {
  const headers = {};
  if (key) headers.Authorization = "Bearer " + key;
  if (type) headers["Content-Type"] = type;
  const response = await fetch(path, { method, headers, body });
  const answer = await response.json();
  if (!response.ok) throw new Error(answer.error);
  return answer;
}

const json = (method, path, value) => call(method, path, JSON.stringify(value), "application/json");

async function attempt(action) {
  try {
    await action();
  } catch (error) {
    say(t("failed") + ": " + error.message);
  }
}

function list(parent, answer, names) {
  const table = make("dl", undefined, parent);
  for (const name of names) {
    make("dt", t(name), table);
    const value = answer[name];
    make("dd", typeof value === "boolean" ? t(value ? "yes" : "no") : String(value), table);
  }
}

function section(app, name) {
  const part = make("section", undefined, app);
  make("h2", t(name), part);
  return part;
}

async function panels(app) {
  const status = await call("GET", "/v1/status");
  const stream = await call("GET", "/v1/stream");
  const input = await call("GET", "/v1/input");
  const firmware = await call("GET", "/v1/firmware");

  list(section(app, "status"), status, ["state", "locked", "signal", "peak", "packets", "clipped_packets"]);

  const sending = section(app, "stream");
  const enabled = field(sending, "enabled", "checkbox", stream.enabled);
  const destination = field(sending, "destination", "text", stream.destination);
  const port = field(sending, "port", "number", stream.port);
  const tone = field(sending, "test_tone", "checkbox", stream.test_tone);
  button(sending, "save", () => attempt(async () => {
    await json("PUT", "/v1/stream", { enabled: enabled.checked, destination: destination.value, port: Number(port.value), test_tone: tone.checked });
    say(t("saved"));
  }));

  const signal = section(app, "input");
  const gain = field(signal, "gain_db", "number", input.gain_db);
  const termination = field(signal, "termination", "checkbox", input.termination);
  button(signal, "save", () => attempt(async () => {
    await json("PUT", "/v1/input", { gain_db: Number(gain.value), termination: termination.checked });
    say(t("saved"));
  }));

  const update = section(app, "firmware");
  list(update, firmware, ["publication_number", "pending_confirmation"]);
  const allowed = field(update, "enabled", "checkbox", firmware.enabled);
  allowed.id = "firmware_enabled";
  allowed.onchange = () => attempt(async () => {
    await json("PUT", "/v1/firmware", { enabled: allowed.checked });
    say(t("saved"));
  });
  const file = field(update, "file", "file");
  button(update, "send", () => attempt(async () => {
    if (!file.files.length) return;
    await call("POST", "/v1/firmware", file.files[0], "application/octet-stream");
    say(t("sent"));
  }));
  button(update, "confirm", () => attempt(async () => {
    await call("POST", "/v1/firmware/confirm");
    say(t("saved"));
  }));
}

async function draw() {
  document.documentElement.lang = language;
  document.title = "SYNWAVE - " + t("title");
  const app = document.getElementById("app");
  app.textContent = "";
  const access = section(app, "title");
  const identity = await call("GET", "/v1/identity");
  make("p", identity.type + " " + identity.serial + " " + identity.fw_version + " - " + t("simulated"), access);
  const secret = field(access, "key", "password", key);
  secret.autocomplete = "off";
  button(access, "connect", () => attempt(async () => {
    key = secret.value.trim();
    say("");
    await draw();
  }));
  button(access, "pair", () => attempt(async () => {
    key = (await json("POST", "/v1/pair", {})).key;
    await draw();
    say(t("paired"));
  }));
  if (key) await panels(app);
}

const choice = document.getElementById("lang");
for (const code of Object.keys(TEXTS)) {
  const option = make("option", code, choice);
  option.value = code;
}
choice.value = language;
choice.onchange = () => {
  language = choice.value;
  say("");
  attempt(draw);
};
attempt(draw);
