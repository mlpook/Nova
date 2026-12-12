// Windhawk 控制台 —— 模块列表 / 详情（详情·设置·高级·更新日志·源码）/ 商城 / MCP。
// 所有数据都来自内置 windhawk-cli.exe，页面只负责呈现，不猜测任何状态。
import { escapeHTML as h } from "./dom.js";
import { t } from "./localization.js";
import { renderMarkdown } from "./notes-markdown.js";

// ---- 小工具 --------------------------------------------------------------

const num = (value) => {
  const n = Number(value);
  if (!Number.isFinite(n) || n < 0) return "—";
  if (n >= 10000) return `${(n / 1000).toFixed(n >= 100000 ? 0 : 1)}k`;
  return String(n);
};

const day = (ms) => {
  const stamp = Number(ms);
  if (!Number.isFinite(stamp) || stamp <= 0) return "—";
  const date = new Date(stamp);
  if (Number.isNaN(date.getTime())) return "—";
  return `${date.getFullYear()}-${String(date.getMonth() + 1).padStart(2, "0")}-${String(date.getDate()).padStart(2, "0")}`;
};

// 官方评分是 0-10 的一位数，展示成 5 星。
const stars = (rating) => {
  const value = Math.max(0, Math.min(10, Number(rating) || 0)) / 2;
  const full = Math.floor(value);
  const half = value - full >= 0.5;
  return "★".repeat(full) + (half ? "⯪" : "") + "☆".repeat(Math.max(0, 5 - full - (half ? 1 : 0)));
};

const chip = (label, tone = "") =>
  `<span class="WhChip${tone ? ` is-${tone}` : ""}">${h(label)}</span>`;

// 从文件装过的模块在 Windhawk 里 id 带 local@ 前缀，和仓库里的是同一个模块；
// 「正在安装哪个模块」这类比较一律用去掉前缀的基础 id，否则更新路径永远对不上。
const baseId = (id) => String(id || "").replace(/^local@/, "");

// 详情可能从首页内嵌商城、独立商城或已安装列表进入；返回时回到原处。
export function windhawkDetailOrigin(view, page) {
  if (view === "home") return "home";
  if (page === "store") return "store";
  return "list";
}

export function windhawkReturnPage(origin) {
  return origin === "store" ? "store" : "list";
}

// 三种返回语义：回到上级视图（桌面美化）、回到模块列表、从详情回到列表。
const backButton = (label, target = "view") => {
  const attr = target === "list" ? 'data-wh-tab-page="list"'
    : target === "detail" ? 'data-wh-back="1"' : 'data-action="back"';
  return `<button type="button" class="WhBack" ${attr}><span aria-hidden="true">‹</span>${h(label)}</button>`;
};

const shell = (inner) =>
  `<div class="ExperienceRoot"><div class="MarketShell"><section class="WhShell">${inner}</section></div></div>`;

// ---- 设置声明解析 --------------------------------------------------------
// 源文件里的 ==WindhawkModSettings== 是 YAML 风格：
//   - key: 默认值
//     $name: 标签
//     $options:
//     - value: 显示名
//   - 分组或数组:
//     - ""
// 缩进决定层级，`- ` 占两列，因此指令行的缩进等于所属条目的内容列。
const blockOf = (source, name) => {
  const text = String(source || "");
  const begin = text.indexOf(`==${name}==`);
  if (begin < 0) return "";
  const from = begin + name.length + 4;
  const end = text.indexOf(`==/${name}==`, from);
  const body = end < 0 ? text.slice(from) : text.slice(from, end);
  return body.replace(/^\s*\/\*/, "").replace(/\*\/\s*$/, "");
};

const unquote = (value) => {
  const text = String(value || "").trim();
  if (text.length >= 2 && text.startsWith('"') && text.endsWith('"')) {
    try { return JSON.parse(text); } catch { return text.slice(1, -1); }
  }
  return text;
};

// 选项可能是 `value: Label`、`"value": Label`，值里还可能带 `|`，只切第一个冒号。
const splitPair = (line) => {
  const text = line.replace(/^-\s*/, "").trim();
  if (text.startsWith('"')) {
    const close = text.indexOf('"', 1);
    if (close > 0) {
      const key = unquote(text.slice(0, close + 1));
      const rest = text.slice(close + 1).replace(/^\s*:/, "").trim();
      return { key, value: unquote(rest) };
    }
  }
  const colon = text.indexOf(":");
  if (colon < 0) return { key: null, value: unquote(text) };
  return { key: unquote(text.slice(0, colon)), value: unquote(text.slice(colon + 1)) };
};

export function parseSettingsSchema(source) {
  const body = blockOf(source, "WindhawkModSettings");
  if (!body.trim()) return [];
  const roots = [];
  const stack = [];            // {contentIndent, node}
  let last = null;

  for (const raw of body.split(/\r?\n/)) {
    if (!raw.trim()) continue;
    const indent = raw.length - raw.replace(/^[ \t]*/, "").length;
    const text = raw.trim();

    const directive = text.match(/^\$([A-Za-z]+)(?::([A-Za-z-]+))?:\s*(.*)$/);
    if (directive) {
      const [, name, lang, value] = directive;
      const owner = [...stack].reverse().find(entry => entry.contentIndent === indent)?.node;
      if (!owner) continue;
      owner.meta = owner.meta || {};
      if (name === "name") (owner.meta.name ||= {})[lang || "base"] = value;
      else if (name === "description") (owner.meta.description ||= {})[lang || "base"] = value;
      else if (name === "options") owner.wantsOptions = true;
      continue;
    }

    if (!text.startsWith("- ")) continue;
    const content = text.slice(2).trim();

    while (stack.length && stack[stack.length - 1].contentIndent >= indent + 2) stack.pop();
    const parent = stack.length ? stack[stack.length - 1].node.children : roots;
    const node = { ...splitPair(content), children: [] };
    parent.push(node);
    stack.push({ contentIndent: indent + 2, node });
    last = node;
  }

  const finalize = (node) => {
    const meta = node.meta || {};
    const pick = (field) => {
      const entry = meta[field];
      if (!entry) return "";
      return entry["zh-CN"] || entry.zh || entry.base || "";
    };
    node.label = pick("name");
    node.description = pick("description");

    if (node.wantsOptions) {
      node.options = node.children.map(child => ({
        value: child.key ?? String(child.value ?? ""),
        label: child.label || child.value || child.key || ""
      })).filter(option => option.value !== "" || option.label !== "");
      node.children = [];
      node.kind = "select";
      node.value = node.value ?? node.options[0]?.value ?? "";
      return node;
    }

    const scalarChildren = node.children.length > 0 && node.children.every(child => child.key === null);
    const hasValue = node.key !== null;
    if (scalarChildren) {
      node.kind = "array";
      node.children = [];
      return node;
    }
    if (node.children.length) {
      node.children = node.children.map(finalize);
      node.kind = "group";
      return node;
    }
    const value = String(node.value ?? "");
    if (value === "true" || value === "false") node.kind = "boolean";
    else if (/^-?\d+$/.test(value)) node.kind = "number";
    else node.kind = "text";
    node.kindState = hasValue ? node.kind : "text";
    node.kind = node.kindState;
    return node;
  };

  return roots.map(finalize).filter(node => node.kind !== "group" || node.children.length);
}

// ---- 设置值的读写 --------------------------------------------------------
const readAt = (root, path) => path.reduce((node, key) =>
  (node && typeof node === "object" ? node[key] : undefined), root);

const writeAt = (root, path, value) => {
  if (!path.length) return root;
  let node = root;
  for (let i = 0; i < path.length - 1; i++) {
    const key = path[i];
    const next = node[key];
    if (!next || typeof next !== "object") node[key] = /^\d+$/.test(String(path[i + 1])) ? [] : {};
    node = node[key];
  }
  node[path[path.length - 1]] = value;
  return root;
};

const clone = (value) => {
  try { return value == null ? value : JSON.parse(JSON.stringify(value)); } catch { return value; }
};

const sameValue = (a, b) => {
  try { return JSON.stringify(a ?? null) === JSON.stringify(b ?? null); } catch { return false; }
};

// ---- 控件 ----------------------------------------------------------------

function controlFor(node, path, draft, defaults) {
  const key = path.join(".");
  const current = readAt(draft, path);
  const fallback = readAt(defaults, path);
  const nonDefault = !sameValue(current, fallback);
  const mark = nonDefault && fallback !== undefined
    ? `<button type="button" class="WhReset" data-wh-reset="${h(key)}" title="${h(t("恢复默认值", "Reset to default"))}">↺</button>`
    : "";

  if (node.kind === "boolean") {
    // Windhawk stores booleans as 1/0 in the settings file, true/false in source.
    const on = current === true || current === "true" || current === 1 || current === "1";
    return `<div class="WhField is-bool" data-wh-field="${h(key)}">
      <div class="WhFieldText"><span class="WhFieldLabel">${h(node.label || node.key)}</span>${node.description ? `<span class="WhFieldHint">${h(node.description)}</span>` : ""}</div>
      <button type="button" class="WhSwitch${on ? " is-on" : ""}" data-wh-bool="${h(key)}" aria-pressed="${on ? "true" : "false"}" aria-label="${h(node.label || node.key)}"><span></span></button>
      ${mark}
    </div>`;
  }

  if (node.kind === "select") {
    const options = node.options || [];
    const value = current ?? "";
    return `<label class="WhField" data-wh-field="${h(key)}">
      <div class="WhFieldText"><span class="WhFieldLabel">${h(node.label || node.key)}</span>${node.description ? `<span class="WhFieldHint">${h(node.description)}</span>` : ""}</div>
      <div class="WhFieldControl">
        <select class="WhSelect" data-wh-input="${h(key)}" data-wh-type="select">
          ${options.map(option => `<option value="${h(option.value)}"${String(option.value) === String(value) ? " selected" : ""}>${h(option.label || option.value)}</option>`).join("")}
        </select>${mark}
      </div>
    </label>`;
  }

  if (node.kind === "number") {
    return `<label class="WhField" data-wh-field="${h(key)}">
      <div class="WhFieldText"><span class="WhFieldLabel">${h(node.label || node.key)}</span>${node.description ? `<span class="WhFieldHint">${h(node.description)}</span>` : ""}</div>
      <div class="WhFieldControl">
        <input class="WhInput is-number" type="number" step="any" value="${h(current ?? "")}" data-wh-input="${h(key)}" data-wh-type="number">
        ${mark}
      </div>
    </label>`;
  }

  if (node.kind === "array") {
    const items = Array.isArray(current) ? current : [];
    const rows = items.map((item, index) => `<div class="WhArrayRow">
      <input class="WhInput" type="text" value="${h(item ?? "")}" data-wh-input="${h(`${key}.${index}`)}" data-wh-type="text" aria-label="${h(`${node.label || node.key} ${index + 1}`)}">
      <button type="button" class="WhArrayRemove" data-wh-array-remove="${h(key)}" data-wh-array-index="${index}" title="${h(t("删除此项", "Remove this item"))}">×</button>
    </div>`).join("");
    return `<div class="WhField is-array" data-wh-field="${h(key)}">
      <div class="WhFieldText"><span class="WhFieldLabel">${h(node.label || node.key)}</span>${node.description ? `<span class="WhFieldHint">${h(node.description)}</span>` : ""}</div>
      <div class="WhArray">
        ${rows || `<p class="WhFieldHint">${h(t("暂无条目", "No items yet"))}</p>`}
        <button type="button" class="WhArrayAdd" data-wh-array-add="${h(key)}">+ ${h(t("添加条目", "Add item"))}</button>
      </div>${mark}
    </div>`;
  }

  return `<label class="WhField" data-wh-field="${h(key)}">
    <div class="WhFieldText"><span class="WhFieldLabel">${h(node.label || node.key)}</span>${node.description ? `<span class="WhFieldHint">${h(node.description)}</span>` : ""}</div>
    <div class="WhFieldControl">
      <input class="WhInput" type="text" value="${h(current ?? "")}" data-wh-input="${h(key)}" data-wh-type="text">
      ${mark}
    </div>
  </label>`;
}

function renderSettingsNodes(nodes, basePath, draft, defaults) {
  return nodes.map(node => {
    if (node.kind === "group") {
      const label = node.label || node.key || "";
      return `<fieldset class="WhGroup"><legend>${h(label)}</legend>
        ${node.description ? `<p class="WhGroupHint">${h(node.description)}</p>` : ""}
        ${renderSettingsNodes(node.children, [...basePath, node.key], draft, defaults)}</fieldset>`;
    }
    return controlFor(node, [...basePath, node.key], draft, defaults);
  }).join("");
}

const countSettings = (nodes) => nodes.reduce((total, node) =>
  total + (node.kind === "group" ? countSettings(node.children) : 1), 0);

// ---- 列表页 --------------------------------------------------------------

const matches = (mod, needle) =>
  !needle || `${mod.name || ""} ${mod.description || ""} ${mod.id || ""}`.toLowerCase().includes(needle);

// 服务不在跑的时候，模块 DLL 根本没被注入，界面看起来「和没装一样」。
function serviceBanner(state) {
  const service = state?.service || {};
  if (service.status !== "ready" || service.running !== false) return "";
  return `<div class="WhWarn" role="status">
    <strong>${h(t("内核服务没有运行", "The engine service is not running"))}</strong>
    <span>${h(t("模块现在全部不生效。开机时服务会自动启动，系统也会在 5 分钟内自动把它拉起来；急用可以手动启动模块引擎服务后刷新本页。",
      "No mod is applied right now. The service starts on boot and is restarted automatically within five minutes; start the module engine service manually to fix it immediately."))}</span>
  </div>`;
}

export function windhawkPage(state) {
  const status = state?.modsStatus || "idle";
  if (status === "unavailable")
    return shell(`<div class="WhHead">${backButton(t("返回桌面美化", "Back to desktop styles"), "view")}
      <p class="WhEmpty">${h(t("未找到内置内核 windhawk-cli.exe", "Bundled windhawk-cli.exe not found"))}</p></div>`);

  const all = state?.mods || [];
  const needle = (state?.query || "").trim().toLowerCase();
  const filter = state?.filter || "all";
  const shown = all.filter(mod =>
    matches(mod, needle) && (filter === "all" || (filter === "on" ? mod.enabled : filter === "off" ? !mod.enabled : mod.updateAvailable)));

  const on = all.filter(mod => mod.enabled).length;
  const updates = all.filter(mod => mod.updateAvailable).length;
  const filters = [
    ["all", t("全部", "All"), all.length],
    ["on", t("已启用", "Enabled"), on],
    ["off", t("已停用", "Disabled"), all.length - on],
    ["update", t("有更新", "Updates"), updates]
  ];

  const cards = shown.map(mod => `<article class="WhCard" data-wh-card="${h(mod.id)}">
    <div class="WhCardMain">
      <div class="WhCardTitle">
        <span class="WhDot${mod.enabled ? " is-on" : ""}" aria-hidden="true"></span>
        <h3>${h(mod.name || mod.id)}</h3>
        ${mod.version ? chip(`v${mod.version}`) : ""}
        ${mod.updateAvailable ? chip(t("有更新", "Update"), "accent") : ""}
        ${mod.userRating ? `<span class="WhStars" title="${h(`${mod.userRating}/10`)}">${stars(mod.userRating)}</span>` : ""}
      </div>
      <p class="WhCardDesc">${h(mod.description || mod.id)}</p>
    </div>
    <div class="WhCardActions">
      <button type="button" class="WhSwitch${mod.enabled ? " is-on" : ""}" data-wh-toggle="${h(mod.id)}" data-enabled="${mod.enabled ? "1" : "0"}" aria-pressed="${mod.enabled ? "true" : "false"}" aria-label="${h(t("启用或停用", "Enable or disable"))}"><span></span></button>
      <button type="button" class="WhGhost" data-wh-open="${h(mod.id)}">${h(t("详情", "Details"))}</button>
    </div>
  </article>`).join("");

  return shell(`${serviceBanner(state)}<div class="WhHead">
    ${backButton(t("返回桌面美化", "Back to desktop styles"), "view")}
    <div class="WhHeadRow">
      <div>
        <h2 class="WhTitle">${h(t("美化模块", "Beauty modules"))}</h2>
        <p class="WhSub">${status === "ready"
          ? h(t(`已安装 ${all.length} 个 · ${on} 个已启用${updates ? ` · ${updates} 个可更新` : ""}`, `${all.length} installed · ${on} enabled${updates ? ` · ${updates} updatable` : ""}`))
          : h(t("正在读取内核…", "Reading the engine…"))}</p>
      </div>
      <div class="WhHeadActions">
        <button type="button" class="WhGhost" data-wh-tab-page="store">${h(t("模块商城", "Mod store"))}</button>
        <button type="button" class="WhGhost" data-wh-tab-page="mcp">MCP</button>
        <button type="button" class="WhGhost" data-wh-tab-page="ai">${h(t("AI 汉化", "AI localization"))}</button>
      </div>
    </div>
    <div class="WhFilters">
      <form class="WhSearch" data-wh-search><input class="WhInput" name="q" autocomplete="off" spellcheck="false" placeholder="${h(t("搜索模块名称、描述或标识", "Search name, description, or id"))}" value="${h(state?.query || "")}"></form>
      ${filters.map(([id, label, count]) => `<button type="button" class="WhFilter${filter === id ? " is-active" : ""}" data-wh-filter="${id}">${h(label)}<span>${count}</span></button>`).join("")}
    </div>
  </div>
  <div class="WhList">${cards || `<p class="WhEmpty">${status === "ready" ? h(t("没有匹配的模块", "No matching mod")) : ""}</p>`}</div>`);
}

// ---- 详情页 --------------------------------------------------------------

const TABS = [
  ["about", t("详情", "Details")],
  ["settings", t("设置", "Settings")],
  ["advanced", t("高级", "Advanced")],
  ["changelog", t("更新日志", "Changelog")],
  ["code", t("源码", "Source")]
];

function detailHeader(state, mod) {
  const meta = mod.metadata || {};
  const info = state.storeMods?.get?.(mod.id)?.details || {};
  const installed = state.installed?.get?.(mod.id);
  const version = meta.version || installed?.version || "";
  const latest = info.version || "";
  const updatable = installed && latest && String(latest) !== String(installed.version);
  const targets = Array.isArray(meta.include) ? meta.include : [];
  // 详情页也要反映安装/更新进度，否则点完「更新到最新」整个过程零反馈。
  const busyId = baseId(state?.installTarget || "");
  const busy = !!busyId && busyId === baseId(mod.id);
  const percent = state?.installPercent;
  const indet = busy && (state?.installPhase === "compile" || typeof percent !== "number" || percent < 0);
  const busyLabel = state?.installPhase === "compile"
    ? t("编译中…", "Compiling…")
    : (typeof percent === "number" && percent >= 0
        ? t(`下载中 ${percent}%`, `Downloading ${percent}%`)
        : t("下载中…", "Downloading…"));
  // 已经是中文的模块不显示「N 项待译」，那是离线词表翻不动 README 造成的噪声。
  const alreadyChinese = /[\u4e00-\u9fff]/.test(meta.name || installed?.name || "");
  const localizeLabel = !alreadyChinese && state.pending > 0
    ? t(`汉化（${state.pending} 项待译）`, `Localize (${state.pending} left)`)
    : t("汉化", "Localize");

  return `<div class="WhHero">
    <div class="WhHeroTop">
      ${installed ? `<button type="button" class="WhSwitch${installed.enabled ? " is-on" : ""}" data-wh-toggle="${h(mod.id)}" data-enabled="${installed.enabled ? "1" : "0"}" aria-pressed="${installed.enabled ? "true" : "false"}" aria-label="${h(t("启用或停用", "Enable or disable"))}"><span></span></button>` : ""}
      <div class="WhHeroText">
        <h2>${h(meta.name || installed?.name || mod.id)}</h2>
        <p>${h(meta.description || installed?.description || "")}</p>
      </div>
      <div class="WhHeroActions">
        ${!installed
          ? `<button type="button" class="WhGhost is-accent${busy ? " is-busy" : ""}" data-wh-install="${h(mod.id)}">${h(busy ? busyLabel : t("安装", "Install"))}</button>`
          : state.localizeState === "running"
            ? `<span class="WhGhost is-busy">${h(t("汉化中…", "Localizing…"))}</span>`
            : `<button type="button" class="WhGhost" data-wh-localize="${h(mod.id)}">${h(localizeLabel)}</button>`}
        ${updatable ? `<button type="button" class="WhGhost is-accent${busy ? " is-busy" : ""}" data-wh-update="${h(mod.id)}">${h(busy ? busyLabel : t("更新到最新", "Update"))}</button>` : ""}
      </div>
    </div>
    <div class="WhMeta">
      ${chip(`${t("标识", "ID")} ${mod.id}`)}
      ${version ? chip(`v${version}`) : ""}
      ${updatable ? chip(`${t("最新 v", "latest v")}${latest}`, "accent") : ""}
      ${meta.author ? chip(meta.author) : ""}
      ${info.rating ? `<span class="WhStars" title="${h(`${(Number(info.rating) / 2).toFixed(1)} / 5`)}">${stars(info.rating)}<b>${(Number(info.rating) / 2).toFixed(1)}</b></span>` : ""}
      ${info.users ? chip(t(`${num(info.users)} 次下载`, `${num(info.users)} installs`)) : ""}
      ${info.updated ? chip(t(`更新于 ${day(info.updated)}`, `Updated ${day(info.updated)}`)) : ""}
    </div>
    ${targets.length ? `<div class="WhTargets"><span>${h(t("注入目标", "Targets"))}</span>${targets.slice(0, 8).map(item => `<code>${h(item)}</code>`).join("")}${targets.length > 8 ? `<code>+${targets.length - 8}</code>` : ""}</div>` : ""}
    ${busy ? `<div class="WhProg WhProgInline${indet ? " is-indeterminate" : ""}" role="progressbar" aria-valuemin="0" aria-valuemax="100"${indet ? "" : ` aria-valuenow="${Math.round(Number(percent) || 0)}"`} aria-valuetext="${h(busyLabel)}" aria-label="${h(t("安装进度", "install progress"))}"><span style="width:${indet ? 35 : Math.round(Number(percent) || 0)}%"></span></div>` : ""}
  </div>`;
}

// 详情页有三种状态，别再一律当成「还在读」：还在读就转圈，读不出来要明说并给重试，
// 只有读到了才渲染内容。
function detailLoading() {
  return `<p class="WhEmpty">${h(t("正在读取模块信息…", "Loading mod…"))}</p>`;
}

function detailFailed(state) {
  const reason = state?.detailError || "";
  return `<div class="WhFailed">
    <strong>${h(t("读不出来这个模块的详细信息", "Could not read this mod"))}</strong>
    <span>${h(t("引擎没有返回这个模块的记录。常见原因是模块已从磁盘删除、保存的设置值无法解析，或内核服务没在运行。",
      "The engine returned no record for this mod. Usually the mod is gone from disk, its stored settings failed to parse, or the engine service is not running."))}</span>
    ${reason ? `<code>${h(reason)}</code>` : ""}
    <div class="WhFailedActions">
      <button type="button" class="WhPrimary" data-wh-retry="1">${h(t("重试", "Retry"))}</button>
    </div>
  </div>`;
}

// 只读到列表条目时（引擎的完整记录拿不到），明确告诉用户这一页是概要，别让人以为
// 空白设置项是模块真的没有设置。
function degradedBanner(state) {
  if (!state?.detail?.degraded) return "";
  const reason = state.detail.degradedReason || "";
  const installed = state.installed?.get?.(state.detail.id);
  const message = installed
    ? t("引擎无法返回完整记录，下面显示的是已安装列表里的内容；设置值和注入范围可能为空，改动不会生效。",
      "The engine could not return the full record, so this page shows what the installed list knows. Setting values and injection scope may be empty, and changes will not apply.")
    : t("这个模块尚未安装，下面显示仓库中的说明和元数据；安装后才能读取并调整设置。",
      "This mod is not installed yet. The repository description and metadata are shown below; settings become available after installation.");
  return `<div class="WhWarn">
    <strong>${h(t("这个模块只能读到概要信息", "Only a summary is available for this mod"))}</strong>
    <span>${h(message)}</span>
    ${reason ? `<code>${h(reason)}</code>` : ""}
  </div>`;
}

function settingsTab(state) {
  if (state.detailStatus === "unavailable") return detailFailed(state);
  if (state.detailStatus !== "ready") return detailLoading();
  const schema = state.schema || [];
  const degraded = !!state.detail?.degraded;
  const banner = degradedBanner(state);
  const saveBar = (inner) => degraded ? "" : inner;
  if (!schema.length) return `${banner}<p class="WhEmpty">${h(degraded
    ? t("读不到这个模块的设置声明，无法显示设置项。", "The settings declaration could not be read, so there is nothing to show.")
    : t("该模块没有可调整的设置。", "This mod declares no settings."))}</p>`;
  if (state.settingsMode === "json") {
    const text = JSON.stringify(state.draft ?? {}, null, 2);
    return `${banner}<div class="WhSettingsBar">
        <span class="WhHint">${h(t("JSON 模式：直接编辑设置对象，保存后整体写入。", "JSON mode: edit the object directly; saving writes it as a whole."))}</span>
        <button type="button" class="WhGhost" data-wh-mode="form">${h(t("表单模式", "Form mode"))}</button>
      </div>
      <textarea class="WhCode WhJson" data-wh-json spellcheck="false" aria-label="${h(t("设置 JSON", "Settings JSON"))}">${h(text)}</textarea>
      ${state.saveError ? `<p class="WhError">${h(state.saveError)}</p>` : ""}
      ${saveBar(`<div class="WhSaveBar">
        <button type="button" class="WhPrimary" data-wh-save-json="1">${h(t("保存并重启模块", "Save and restart mod"))}</button>
        <button type="button" class="WhGhost" data-wh-reset-all="1">${h(t("全部恢复默认", "Reset all"))}</button>
      </div>`)}`;
  }
  return `${banner}<div class="WhSettingsBar">
      <span class="WhHint">${h(t(`共 ${countSettings(schema)} 项设置`, `${countSettings(schema)} settings`))}</span>
      <button type="button" class="WhGhost" data-wh-mode="json">${h(t("JSON 模式", "JSON mode"))}</button>
    </div>
    <form class="WhSettings" data-wh-form onsubmit="return false">
      ${renderSettingsNodes(schema, [], state.draft ?? {}, state.defaults ?? {})}
    </form>
    ${state.saveError ? `<p class="WhError">${h(state.saveError)}</p>` : ""}
    ${saveBar(`<div class="WhSaveBar">
      <button type="button" class="WhPrimary" data-wh-save="1"${state.dirty ? "" : " disabled"}>${h(state.saveState === "saving" ? t("正在保存…", "Saving…") : t("保存", "Save"))}</button>
      <button type="button" class="WhGhost" data-wh-reset-all="1">${h(t("全部恢复默认", "Reset all"))}</button>
      ${state.saveState === "saved" ? `<span class="WhSaved">${h(t("已保存", "Saved"))}</span>` : ""}
    </div>`)}`;
}

function advancedTab(state) {
  const banner = degradedBanner(state);
  // 概要模式下拿不到模块的注入范围，写回会把作者的声明清空，所以只读展示。
  if (state?.detail?.degraded) return `${banner}<p class="WhEmpty">${h(t("引擎没有返回这个模块的注入范围，暂时不能在这里修改。", "The engine returned no injection scope for this mod, so it cannot be edited here."))}</p>`;
  const config = state.config || {};
  const declared = Array.isArray(config.include) ? config.include : [];
  const excluded = Array.isArray(config.exclude) ? config.exclude : [];
  const includeCustom = (Array.isArray(config.includeCustom) ? config.includeCustom : []).join("\n");
  const excludeCustom = (Array.isArray(config.excludeCustom) ? config.excludeCustom : []).join("\n");
  const line = (value) => h(t(value, value));

  return `<div class="WhAdvanced">
    <section class="WhBlock">
      <h4>${h(t("注入范围", "Injection scope"))}</h4>
      <p class="WhHint">${h(t("下面是模块作者声明的目标进程；自定义列表只影响本机。", "Targets declared by the author; the custom lists only affect this machine."))}</p>
      <div class="WhReadonly"><span>${h(t("声明的包含", "Declared include"))}</span><code>${h(declared.join(", ") || "*")}</code></div>
      ${excluded.length ? `<div class="WhReadonly"><span>${h(t("声明的排除", "Declared exclude"))}</span><code>${h(excluded.join(", "))}</code></div>` : ""}
      <label class="WhField is-array">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("自定义包含进程", "Custom include"))}</span><span class="WhFieldHint">${h(t("每行一个，支持通配符，例如 explorer.exe 或 chrome*.exe", "One per line; wildcards allowed, e.g. explorer.exe or chrome*.exe"))}</span></div>
        <textarea class="WhCode is-small" data-wh-advanced="includeCustom" spellcheck="false">${h(includeCustom)}</textarea>
      </label>
      <label class="WhField is-array">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("自定义排除进程", "Custom exclude"))}</span><span class="WhFieldHint">${h(t("每行一个；排除优先于包含", "One per line; exclude wins over include"))}</span></div>
        <textarea class="WhCode is-small" data-wh-advanced="excludeCustom" spellcheck="false">${h(excludeCustom)}</textarea>
      </label>
      <div class="WhField is-bool">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("只使用自定义列表", "Use custom lists only"))}</span><span class="WhFieldHint">${h(t("忽略模块声明的目标进程，只按上面的自定义列表注入", "Ignore the declared targets and inject only into the custom lists"))}</span></div>
        <button type="button" class="WhSwitch${config.includeExcludeCustomOnly ? " is-on" : ""}" data-wh-advanced-bool="includeExcludeCustomOnly" aria-pressed="${config.includeExcludeCustomOnly ? "true" : "false"}"><span></span></button>
      </div>
      <div class="WhField is-bool">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("匹配关键系统进程", "Match critical system processes"))}</span><span class="WhFieldHint">${h(t("允许向 csrss.exe、wininit.exe 等进程注入，风险较高", "Allow injection into csrss.exe, wininit.exe and similar; higher risk"))}</span></div>
        <button type="button" class="WhSwitch${config.patternsMatchCriticalSystemProcesses ? " is-on" : ""}" data-wh-advanced-bool="patternsMatchCriticalSystemProcesses" aria-pressed="${config.patternsMatchCriticalSystemProcesses ? "true" : "false"}"><span></span></button>
      </div>
    </section>

    <section class="WhBlock">
      <h4>${h(t("调试日志", "Debug logging"))}</h4>
      <div class="WhField is-bool">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("记录日志", "Write logs"))}</span><span class="WhFieldHint">${h(t("模块调用 Wh_Log 时写入日志文件", "Write to the log file when the mod calls Wh_Log"))}</span></div>
        <button type="button" class="WhSwitch${config.loggingEnabled ? " is-on" : ""}" data-wh-advanced-bool="loggingEnabled" aria-pressed="${config.loggingEnabled ? "true" : "false"}"><span></span></button>
      </div>
      <div class="WhField is-bool">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("详细日志", "Detailed logs"))}</span><span class="WhFieldHint">${h(t("包含内部调试信息，日志量明显变大", "Include internal debug detail; much larger output"))}</span></div>
        <button type="button" class="WhSwitch${config.debugLoggingEnabled ? " is-on" : ""}" data-wh-advanced-bool="debugLoggingEnabled" aria-pressed="${config.debugLoggingEnabled ? "true" : "false"}"><span></span></button>
      </div>
    </section>

    ${state.saveError ? `<p class="WhError">${h(state.saveError)}</p>` : ""}
    <div class="WhSaveBar">
      <button type="button" class="WhPrimary" data-wh-save-advanced="1">${h(t("保存高级设置", "Save advanced"))}</button>
      ${state.saveState === "saved" ? `<span class="WhSaved">${h(t("已保存", "Saved"))}</span>` : ""}
    </div>
    <p class="WhHint">${line("修改注入范围后需要停用再启用模块才会重新加载。")}</p>
  </div>`;
}

function changelogTab(state) {
  if (state.versionsStatus === "loading") return `<p class="WhEmpty">${h(t("正在读取版本历史…", "Loading version history…"))}</p>`;
  const versions = state.versions || [];
  if (!versions.length) return `<p class="WhEmpty">${h(t("暂无版本记录（本地模块不在官方仓库中）。", "No version history: this mod is not in the repository."))}</p>`;
  return `<ol class="WhVersions">${versions.map(item => `<li>
    <span class="WhVersionTag">v${h(item.version)}</span>
    <span class="WhVersionDate">${h(day(Number(item.timestamp) * 1000))}</span>
    ${item.isPreRelease ? chip(t("预发布", "Pre-release"), "warn") : ""}
  </li>`).join("")}</ol>`;
}

const CODE_LINES = 1600;

function codeTab(state) {
  const source = state.source || "";
  if (!source) return `<p class="WhEmpty">${h(t("没有读到模块源码。", "No source available."))}</p>`;
  const lines = source.split(/\r?\n/);
  // 一份 10 万字符的源码全部塞进 <pre> 会把渲染线程拖住，只显示前若干行。
  const shown = lines.length > CODE_LINES ? lines.slice(0, CODE_LINES).join("\n") : source;
  return `<div class="WhCodeBar">
      <span class="WhHint">${h(t(`共 ${lines.length} 行${lines.length > CODE_LINES ? `，显示前 ${CODE_LINES} 行` : ""}`,
        `${lines.length} lines${lines.length > CODE_LINES ? `, first ${CODE_LINES} shown` : ""}`))}</span>
      <button type="button" class="WhGhost" data-wh-copy="${h(state.current || "")}">${h(t("复制源码", "Copy source"))}</button>
    </div>
    <pre class="WhCode">${h(shown)}</pre>`;
}

export function windhawkDetailPage(state) {
  const mod = state?.detail || null;
  const status = state?.detailStatus || "idle";
  const active = state?.tab || "about";
  const body = !mod
    ? (status === "unavailable" ? detailFailed(state) : detailLoading())
    : active === "settings" ? settingsTab(state)
    : active === "advanced" ? advancedTab(state)
    : active === "changelog" ? changelogTab(state)
    : active === "code" ? codeTab(state)
    : `${degradedBanner(state)}<article class="WhReadme">${renderMarkdown(mod.readme || t("这个模块没有附带说明。", "This mod ships no readme."))}</article>`;

  const backLabel = state?.detailOrigin === "home"
    ? t("返回首页", "Back to home")
    : state?.detailOrigin === "store"
      ? t("返回模块商城", "Back to store")
      : t("返回模块列表", "Back to modules");
  return shell(`<div class="WhHead">${backButton(backLabel, "detail")}</div>
    ${mod ? detailHeader(state, mod) : ""}
    <nav class="WhTabs" role="tablist">${TABS.map(([id, label]) =>
      `<button type="button" class="WhTab${active === id ? " is-active" : ""}" role="tab" aria-selected="${active === id}" data-wh-tab="${id}">${h(label)}</button>`).join("")}</nav>
    <div class="WhBody">${body}</div>`);
}

// ---- 商城 ----------------------------------------------------------------

const SORTS = [
  ["default", t("推荐", "Recommended")],
  ["users", t("下载量", "Installs")],
  ["rating", t("评分", "Rating")],
  ["updated", t("最近更新", "Recently updated")],
  ["name", t("名称", "Name")]
];

export function windhawkStore(state, options = {}) {
  const embedded = !!options.embedded;
  const store = state?.store || {};
  const status = store.status || "idle";
  const installed = state?.installed || new Map();
  const needle = (store.query || "").trim().toLowerCase();
  const filter = store.filter || "all";
  const all = Array.isArray(store.mods) ? store.mods : [];

  const decorated = all.map(mod => {
    const local = installed.get(mod.id);
    return {
      ...mod,
      name: mod.metadata?.name || mod.id,
      description: mod.metadata?.description || "",
      author: mod.metadata?.author || "",
      version: mod.metadata?.version || "",
      local,
      updatable: local && mod.metadata?.version && String(mod.metadata.version) !== String(local.version)
    };
  });

  const hits = decorated.filter(mod => {
    if (needle && !`${mod.name} ${mod.description} ${mod.author} ${mod.id}`.toLowerCase().includes(needle)) return false;
    if (filter === "installed") return !!mod.local;
    if (filter === "updatable") return mod.updatable;
    if (filter === "new") return !!mod.local;
    return true;
  });

  const sort = store.sort || "default";
  if (sort === "users") hits.sort((a, b) => (b.details?.users || 0) - (a.details?.users || 0));
  else if (sort === "rating") hits.sort((a, b) => (b.details?.rating || 0) - (a.details?.rating || 0));
  else if (sort === "updated") hits.sort((a, b) => (b.details?.updated || 0) - (a.details?.updated || 0));
  else if (sort === "name") hits.sort((a, b) => String(a.name).localeCompare(String(b.name)));
  else hits.sort((a, b) => (a.details?.trendingSorting ?? 0) - (b.details?.trendingSorting ?? 0));

  // The store is paged: scrolling to the bottom of the list raises store.limit.
  const cap = needle ? Math.max(80, store.limit || 0) : (store.limit || (embedded ? 24 : 60));
  const shown = hits.slice(0, cap);
  const busyId = baseId(state?.installTarget || "");
  const busyPercent = state?.installPercent;
  const busyLabel = state?.installPhase === "compile"
    ? t("编译中…", "Compiling…")
    : (typeof busyPercent === "number" && busyPercent >= 0
        ? t(`下载中 ${busyPercent}%`, `Downloading ${busyPercent}%`)
        : t("下载中…", "Downloading…"));
  const rows = shown.map(mod => {
    const details = mod.details || {};
    const haystack = `${mod.name} ${mod.description} ${mod.author} ${mod.id}`.toLowerCase();
    // 更新场景里按钮带的是 local@ 前缀的 id，这里必须按基础 id 比，否则忙碌态永远不出现。
    const busy = !!busyId && busyId === baseId(mod.id);
    const blocked = !!busyId && !busy;
    const indet = busy && (state?.installPhase === "compile" || typeof busyPercent !== "number" || busyPercent < 0);
    const pct = typeof busyPercent === "number" && busyPercent >= 0 ? Math.round(busyPercent) : 0;
    return `<article class="WhStoreRow${busy ? " is-busy" : ""}" data-search="${h(haystack)}" aria-busy="${busy}">
      <div class="WhStoreText">
        <div class="WhCardTitle">
          <strong>${h(mod.name)}</strong>
          ${mod.local ? chip(t("已安装", "Installed"), "accent") : ""}
          ${mod.updatable ? chip(t("可更新", "Update"), "warn") : ""}
        </div>
        <p>${h(mod.description)}</p>
        <div class="WhStoreMeta">
          ${details.rating ? `<span class="WhStars" title="${h(`${(Number(details.rating) / 2).toFixed(1)} / 5`)}">${stars(details.rating)}</span>` : ""}
          ${details.users ? `<span>${h(t(`${num(details.users)} 下载`, `${num(details.users)} installs`))}</span>` : ""}
          ${mod.author ? `<span>${h(mod.author)}</span>` : ""}
          ${details.updated ? `<span>${h(day(details.updated))}</span>` : ""}
          ${mod.version ? `<span>v${h(mod.version)}</span>` : ""}
        </div>
      </div>
      <div class="WhStoreActions">
        ${busy
          ? `<button type="button" class="WhPrimary is-busy" aria-disabled="true">${h(busyLabel)}</button>`
          : mod.local
            ? (mod.updatable
              ? `<button type="button" class="WhPrimary" data-wh-install="${h(mod.local.id || mod.id)}"${blocked ? ' aria-disabled="true"' : ""}>${h(t("更新", "Update"))}</button>`
              : `<span class="WhGhost is-flat">${h(t("已安装", "Installed"))}</span>`)
            : `<button type="button" class="WhPrimary" data-wh-install="${h(mod.id)}"${blocked ? ' aria-disabled="true"' : ""}>${h(t("安装", "Install"))}</button>`}
        <button type="button" class="WhGhost" data-wh-open="${h(mod.id)}">${h(t("详情", "Details"))}</button>
      </div>
      ${busy ? `<div class="WhProg${indet ? " is-indeterminate" : ""}" role="progressbar"
        aria-valuemin="0" aria-valuemax="100"${indet ? "" : ` aria-valuenow="${pct}"`}
        aria-valuetext="${h(busyLabel)}" aria-label="${h(mod.name)} ${h(t("安装进度", "install progress"))}"
        data-wh-prog="${h(baseId(mod.id))}"><span style="width:${indet ? 35 : pct}%"></span></div>` : ""}
      ${busy ? `<span class="WhSrOnly" role="status" aria-live="polite" data-wh-live>${h(busyLabel)}</span>` : ""}
    </article>`;
  }).join("");

  const note = status === "ready"
    ? (needle
        ? t(`匹配 ${hits.length} 个模块`, `${hits.length} matching mod`)
        : t(`商城共 ${all.length} 个模块`, `${all.length} mods in the store`))
    : status === "loading" || status === "idle"
      ? t("正在获取商城列表…（首次约需 20 秒）", "Loading the store… (about 20s the first time)")
      : t("商城暂不可用，请检查网络", "Store unavailable, check the network");

  const inner = `${serviceBanner(state)}<div class="WhHead">
    ${embedded ? "" : backButton(t("返回模块列表", "Back to modules"), "list")}
    <div class="WhHeadRow">
      <div>${embedded ? "" : `<h2 class="WhTitle">${h(t("模块商城", "Mod store"))}</h2>`}<p class="WhSub">${h(note)}</p></div>
      ${embedded ? "" : `<div class="WhHeadActions"><button type="button" class="WhGhost" data-wh-tab-page="list">${h(t("已安装模块", "Installed"))}</button></div>`}
    </div>
    <div class="WhFilters">
      ${embedded ? "" : `<form class="WhSearch" data-wh-store-search><input class="WhInput" name="q" autocomplete="off" spellcheck="false" placeholder="${h(t("搜索名称、描述或作者", "Search name, description, or author"))}" value="${h(store.query || "")}"></form>`}
      <button type="button" class="WhFilter${filter === "all" ? " is-active" : ""}" data-wh-store-filter="all">${h(t("全部", "All"))}</button>
      <button type="button" class="WhFilter${filter === "installed" ? " is-active" : ""}" data-wh-store-filter="installed">${h(t("已安装", "Installed"))}</button>
      <button type="button" class="WhFilter${filter === "updatable" ? " is-active" : ""}" data-wh-store-filter="updatable">${h(t("可更新", "Updatable"))}</button>
      <label class="WhSort"><span>${h(t("排序", "Sort"))}</span>
        <select class="WhSelect" data-wh-store-sort>${SORTS.map(([id, label]) =>
          `<option value="${id}"${sort === id ? " selected" : ""}>${h(label)}</option>`).join("")}</select>
      </label>
    </div>
  </div>
  <div class="WhStoreList">${rows || `<p class="WhEmpty">${status === "ready" ? h(t("没有匹配的模块", "No matching mod")) : ""}</p>`}</div>
  ${hits.length > shown.length
    ? `<button type="button" class="WhMore" data-wh-more="1" data-wh-more-btn="1" data-total="${hits.length}" data-shown="${shown.length}">${h(t(`继续向下滚动加载更多（还有 ${hits.length - shown.length} 个）`, `Scroll for more (${hits.length - shown.length} left)`))}</button>`
    : (hits.length ? `<div class="WhMore is-end">${h(t("已经到底了", "End of list"))}</div>` : "")}`;
  return embedded ? `<div class="WhEmbed">${inner}</div>` : shell(inner);
}

// ---- MCP -----------------------------------------------------------------

export function windhawkMcp(state) {
  const mcp = state?.mcp || {};
  const tools = Array.isArray(mcp.tools) ? mcp.tools : [];
  const config = `{
  "mcpServers": {
    "windhawk": {
      "command": "${(state?.cliPath || "windhawk-cli.exe").replace(/\\/g, "\\\\")}",
      "args": ["mcp", "serve"]
    }
  }
}`;
  const status = mcp.status || "idle";
  return shell(`<div class="WhHead">
    ${backButton(t("返回模块列表", "Back to modules"), "list")}
    <div class="WhHeadRow">
      <div>
        <h2 class="WhTitle">MCP</h2>
        <p class="WhSub">${h(t("把模块引擎的全部模块能力暴露给支持 MCP 的 AI 客户端（JSON-RPC 2.0，stdio）。",
          "Expose every module engine capability to MCP-capable AI clients over JSON-RPC 2.0 on stdio."))}</p>
      </div>
      <div class="WhHeadActions"><button type="button" class="WhGhost" data-wh-mcp-probe="1">${h(t("检测工具", "Probe tools"))}</button></div>
    </div>
  </div>
  <div class="WhBody">
    <section class="WhBlock">
      <h4>${h(t("连接信息", "Connection"))}</h4>
      <div class="WhReadonly"><span>${h(t("状态", "Status"))}</span><code>${h(status === "ready" ? t(`可用 · ${tools.length} 个工具`, `Ready · ${tools.length} tools`) : status === "probing" ? t("正在检测…", "Probing…") : status === "error" ? (mcp.error || t("不可用", "Unavailable")) : t("未检测", "Not probed"))}</code></div>
      <p class="WhHint">${h(t("把下面的片段粘贴到客户端的 MCP 配置里即可接管模块的安装、启停、设置与汉化。",
        "Paste the snippet below into your client's MCP config to drive install, toggle, settings, and localization."))}</p>
      <pre class="WhCode is-config">${h(config)}</pre>
      <div class="WhSaveBar"><button type="button" class="WhPrimary" data-wh-copy-mcp="1">${h(t("复制配置", "Copy config"))}</button></div>
    </section>
    ${tools.length ? `<section class="WhBlock">
      <h4>${h(t("可用工具", "Available tools"))}</h4>
      <div class="WhTools">${tools.map(tool => `<div class="WhTool">
        <code>${h(tool.name)}</code>
        <span>${h(tool.description || "")}</span>
      </div>`).join("")}</div>
    </section>` : ""}
  </div>`);
}

// ---- AI 汉化 -------------------------------------------------------------
// 把待译文本交给 OpenAI 兼容接口，拿回 JSON 再交给 `mod localize` 写回源码。
// 没有配置时退回离线词表（windhawk-localize.js），所以这个功能不会因为没填 key 就废掉。

export function aiTranslateMessages(detail) {
  if (!detail) return null;
  const meta = detail.metadata || {};
  const labels = [];
  const seen = new Set();
  const push = (text) => {
    if (typeof text !== "string" || !text.trim() || seen.has(text)) return;
    if (/[\u4e00-\u9fff]/.test(text)) return;      // 已经是中文的不用翻
    seen.add(text);
    labels.push(text);
  };
  push(meta.name);
  push(meta.description);
  for (const entry of Array.isArray(detail.initialSettings) ? detail.initialSettings : []) {
    push(entry?.name);
    push(entry?.description);
  }
  if (!labels.length) return null;

  const payload = {
    name: meta.name || "",
    description: meta.description || "",
    labels
  };
  return [
    { role: "system", content:
      "你是 Windows 桌面美化工具 美化模块的本地化译者。把给定的英文文本翻译成简体中文。" +
      "专有名词保留原文（如 Windows、explorer.exe、TranslucentFlyouts、DPI、Alt+Tab）。" +
      "label 是模块设置项的标签，必须简短，通常不超过 8 个汉字。" +
      "只输出一个 JSON 对象，不要解释、不要代码块围栏，格式：" +
      '{"name":"模块名","description":"一句话描述","labels":{"<原文>":"<译文>"}}' },
    { role: "user", content: JSON.stringify(payload, null, 1) }
  ];
}

// 把模型回复变成 localizeApply 需要的 translations 对象。
export function aiTranslationsFromReply(content, detail) {
  if (typeof content !== "string" || !content.trim()) return null;
  let text = content.trim();
  const fence = text.match(/```(?:json)?\s*([\s\S]*?)```/);
  if (fence) text = fence[1].trim();
  const start = text.indexOf("{");
  const end = text.lastIndexOf("}");
  if (start < 0 || end <= start) return null;
  let parsed;
  try { parsed = JSON.parse(text.slice(start, end + 1)); } catch { return null; }
  if (!parsed || typeof parsed !== "object") return null;

  const translations = {};
  if (typeof parsed.name === "string" && parsed.name.trim()) translations.name = parsed.name.trim();
  if (typeof parsed.description === "string" && parsed.description.trim())
    translations.description = parsed.description.trim();
  if (parsed.labels && typeof parsed.labels === "object") {
    const settings = {};
    for (const [key, value] of Object.entries(parsed.labels)) {
      if (typeof value === "string" && value.trim() && value !== key) settings[key] = value.trim();
    }
    if (Object.keys(settings).length) translations.settings = settings;
  }
  return Object.keys(translations).length ? translations : null;
}

// 常见 OpenAI 兼容服务商，点一下就填好 base + model，省得自己拼地址。
const AI_PRESETS = [
  ["OpenAI", "https://api.openai.com/v1", "gpt-4o-mini"],
  ["DeepSeek", "https://api.deepseek.com/v1", "deepseek-chat"],
  ["通义千问", "https://dashscope.aliyuncs.com/compatible-mode/v1", "qwen-plus"],
  ["智谱 GLM", "https://open.bigmodel.cn/api/paas/v4", "glm-4-flash"],
  ["本地 Ollama", "http://127.0.0.1:11434/v1", "qwen2.5:7b"]
];

export function windhawkAi(state) {
  const ai = state?.ai || {};
  const status = ai.status || "idle";
  const configured = !!(ai.base && ai.model && ai.key);
  const note = status === "testing"
    ? t("正在连接…", "Connecting…")
    : status === "ok" ? t("连接正常", "Connected")
    : status === "error" ? (ai.error || t("连接失败", "Connection failed"))
    : configured ? t("已配置", "Configured") : t("未配置", "Not configured");

  return shell(`<div class="WhHead">
    ${backButton(t("返回模块列表", "Back to modules"), "list")}
    <div class="WhHeadRow">
      <div>
        <h2 class="WhTitle">${h(t("AI 汉化", "AI localization"))}</h2>
        <p class="WhSub">${h(t("填一个 OpenAI 兼容接口，模块的名称、描述和设置项就能自动翻成中文。",
          "Point it at any OpenAI-compatible endpoint and mod names, descriptions and setting labels get translated."))}</p>
      </div>
      <div class="WhHeadActions"><span class="WhChip${configured ? " is-accent" : ""}">${h(note)}</span></div>
    </div>
  </div>
  <div class="WhBody">
    <section class="WhBlock">
      <h4>${h(t("接口配置", "Endpoint"))}</h4>
      <div class="WhPresets">${AI_PRESETS.map(([label, base, model]) =>
        `<button type="button" class="WhGhost" data-ai-base="${h(base)}" data-ai-model="${h(model)}">${h(label)}</button>`).join("")}</div>
      <label class="WhField">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("接口地址", "Base URL"))}</span>
          <span class="WhFieldHint">${h(t("填到 /v1 为止，例如 https://api.openai.com/v1", "Up to /v1, e.g. https://api.openai.com/v1"))}</span></div>
        <div class="WhFieldControl"><input class="WhInput" type="text" data-ai-field="base" spellcheck="false"
          placeholder="https://api.openai.com/v1" value="${h(ai.base || "")}"></div>
      </label>
      <label class="WhField">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("API Key", "API key"))}</span>
          <span class="WhFieldHint">${h(t("只存在本机，不会上传到别处", "Stored locally only"))}</span></div>
        <div class="WhFieldControl"><input class="WhInput" type="password" data-ai-field="key" spellcheck="false"
          autocomplete="off" placeholder="sk-..." value="${h(ai.key || "")}"></div>
      </label>
      <label class="WhField">
        <div class="WhFieldText"><span class="WhFieldLabel">${h(t("模型", "Model"))}</span>
          <span class="WhFieldHint">${h(t("例如 gpt-4o-mini、qwen-plus、deepseek-chat", "e.g. gpt-4o-mini, qwen-plus, deepseek-chat"))}</span></div>
        <div class="WhFieldControl"><input class="WhInput" type="text" data-ai-field="model" spellcheck="false"
          placeholder="gpt-4o-mini" value="${h(ai.model || "")}"></div>
      </label>
      <div class="WhSaveBar">
        <button type="button" class="WhGhost" data-ai-test="1">${h(t("测试连接", "Test connection"))}</button>
        <button type="button" class="WhPrimary" data-ai-save="1">${h(t("保存", "Save"))}</button>
        ${ai.notice ? `<span class="WhSaved">${h(ai.notice)}</span>` : ""}
      </div>
      ${ai.detail ? `<p class="WhError">${h(ai.detail)}</p>` : ""}
    </section>

    <section class="WhBlock">
      <h4>${h(t("批量汉化", "Batch"))}</h4>
      <p class="WhHint">${h(t("扫描已安装模块，把名字或描述仍是英文的逐个交给 AI 翻译并回写源码。README 保留原文。",
        "Scan installed mods whose name or description is still English, translate them, and write the result back into the source. README stays as-is."))}</p>
      <div class="WhReadonly"><span>${h(t("待汉化", "Pending"))}</span>
        <code>${h(String(state?.aiPending ?? 0))} ${h(t("个模块", "mods"))}</code></div>
      <div class="WhSaveBar">
        <button type="button" class="WhPrimary" data-ai-batch="1"${configured ? "" : " disabled"}>${h(t("开始批量汉化", "Localize all"))}</button>
        ${state?.aiBatch ? `<span class="WhHint">${h(state.aiBatch)}</span>` : ""}
      </div>
    </section>
  </div>`);
}
