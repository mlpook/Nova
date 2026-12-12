// Windhawk 模块汉化 —— 离线优先。
//
// `mod localize` 会把译文写回模块源码的 @name / @description / README /
// `$name`，然后重新编译。译文从哪来由这里决定：
//
//   1. 术语表（下面这张表）覆盖 Windhawk 模块里高频出现的设置项与短语；
//   2. 只有整段文本的实词全部命中术语表时才输出译文，否则原样返回 null。
//      —— 宁可不翻，也不产出半中半英的乱码。
//   3. 长文本（README）不做机翻：术语表对段落无能为力，硬翻只会更难读。
//
// 想接在线翻译时，把 translateOnline 接到 whTranslateText 前面即可，其余流程不变。

const PHRASES = new Map(Object.entries({
  // 设置项里最常出现的单词
  "enabled": "启用", "enable": "启用", "disable": "禁用", "disabled": "已禁用",
  "show": "显示", "hide": "隐藏", "visible": "可见", "always": "始终",
  "width": "宽度", "height": "高度", "size": "尺寸", "length": "长度",
  "opacity": "不透明度", "transparency": "透明度", "transparent": "透明",
  "color": "颜色", "colour": "颜色", "background": "背景", "foreground": "前景",
  "border": "边框", "radius": "圆角", "corner": "圆角", "shadow": "阴影",
  "margin": "外边距", "padding": "内边距", "spacing": "间距", "offset": "偏移",
  "position": "位置", "alignment": "对齐", "align": "对齐", "center": "居中",
  "left": "左", "right": "右", "top": "上", "bottom": "下", "middle": "中间",
  "font": "字体", "text": "文本", "label": "标签", "icon": "图标", "image": "图片",
  "mode": "模式", "style": "样式", "theme": "主题", "color scheme": "配色方案",
  "animation": "动画", "duration": "时长", "delay": "延迟", "speed": "速度",
  "timeout": "超时", "interval": "间隔", "level": "级别", "amount": "数量",
  "number": "数量", "count": "数量", "limit": "上限", "maximum": "最大值",
  "minimum": "最小值", "default": "默认", "custom": "自定义", "auto": "自动",
  "automatic": "自动", "manual": "手动", "none": "无", "all": "全部",
  "applies to": "适用于", "apply": "应用", "reset": "重置", "restore": "恢复",
  "save": "保存", "load": "加载", "export": "导出", "import": "导入",
  "language": "语言", "hotkey": "快捷键", "shortcut": "快捷键", "key": "按键",
  "button": "按钮", "menu": "菜单", "context menu": "右键菜单", "taskbar": "任务栏",
  "window": "窗口", "windows": "窗口", "title bar": "标题栏", "icon": "图标",
  "explorer": "资源管理器", "desktop": "桌面", "start menu": "开始菜单",
  "system tray": "系统托盘", "notification": "通知", "volume": "音量",
  "blur": "模糊", "acrylic": "亚克力", "mica": "云母", "glass": "玻璃",
  "rounded": "圆角", "fluent": "Fluent", "light": "浅色", "dark": "深色",
  "hover": "悬停", "selected": "选中", "active": "活动", "inactive": "非活动",
  "scroll": "滚动", "scrollbar": "滚动条", "progress": "进度", "bar": "条",
  "tooltip": "工具提示", "cursor": "光标", "drag": "拖动", "click": "点击",
  "double click": "双击", "mouse": "鼠标", "wheel": "滚轮", "keyboard": "键盘",
  "process": "进程", "processes": "进程", "program": "程序", "application": "应用",
  "file": "文件", "folder": "文件夹", "path": "路径", "name": "名称",
  "version": "版本", "author": "作者", "description": "说明", "note": "注意",
  "warning": "警告", "error": "错误", "debug": "调试", "log": "日志",
  "logging": "日志", "settings": "设置", "options": "选项", "option": "选项",
  "advanced": "高级", "general": "通用", "behavior": "行为", "appearance": "外观",
  "performance": "性能", "quality": "质量", "effect": "效果", "effects": "效果",
  "glow": "光晕", "reflection": "反射", "gradient": "渐变", "solid": "纯色",
  "stroke": "描边", "fill": "填充", "line": "线条", "line height": "行高",
  "weight": "粗细", "bold": "粗体", "italic": "斜体", "underline": "下划线",
  "format": "格式", "date": "日期", "time": "时间", "clock": "时钟",
  "calendar": "日历", "weather": "天气", "battery": "电池", "network": "网络",
  "search": "搜索", "filter": "筛选", "sort": "排序", "list": "列表",
  "view": "视图", "layout": "布局", "grid": "网格", "column": "列", "row": "行",
  "page": "页面", "panel": "面板", "widget": "小组件", "tray": "托盘",
  "second": "秒", "seconds": "秒", "minute": "分钟", "millisecond": "毫秒",
  "pixel": "像素", "pixels": "像素", "percent": "百分比", "percentage": "百分比",
  "horizontal": "水平", "vertical": "垂直", "both": "两者", "direction": "方向",
  "apply to all": "应用到全部", "per monitor": "按显示器", "monitor": "显示器",
  "display": "显示", "screen": "屏幕", "resolution": "分辨率", "scale": "缩放",
  "scaling": "缩放", "dpi": "DPI", "task view": "任务视图", "alt tab": "Alt+Tab",
  "power": "电源", "shutdown": "关机", "restart": "重启", "sleep": "睡眠",
  "volume control": "音量控制", "media": "媒体", "player": "播放器"
}));

// 只在不改变语义的前提下拼接的连接词。
const GLUE = new Set(["the", "a", "an", "of", "in", "on", "to", "for", "and", "or",
  "with", "by", "at", "from", "as", "is", "are", "be", "this", "that", "it", "its",
  "when", "if", "then", "than", "into", "over", "per", "via", "use", "used", "using",
  "will", "can", "may", "should", "not", "no", "yes", "also", "only", "same"]);

const GLUE_ZH = new Map(Object.entries({
  "the": "", "a": "", "an": "", "of": "的", "in": "在", "on": "在", "to": "到",
  "for": "", "and": "和", "or": "或", "with": "，带", "by": "由", "at": "在",
  "from": "来自", "as": "作为", "is": "", "are": "", "be": "", "this": "此",
  "that": "该", "it": "", "its": "其", "when": "当", "if": "如果", "then": "则",
  "than": "比", "into": "进入", "over": "在…之上", "per": "每", "via": "通过",
  "use": "使用", "used": "使用", "using": "使用", "will": "将", "can": "可以",
  "may": "可能", "should": "应", "not": "不", "no": "无", "yes": "是",
  "also": "同时", "only": "仅", "same": "相同"
}));

const hasCJK = (text) => /[\u4e00-\u9fff]/.test(text);
const words = (text) => String(text || "").toLowerCase().match(/[a-z][a-z'-]*/g) || [];

// 把一段英文按最长匹配切成词块，逐块查表；只要有一块查不到就放弃整段。
function translatePhrase(text) {
  const raw = String(text || "").trim();
  if (!raw || hasCJK(raw)) return null;
  const lower = raw.toLowerCase().replace(/\s+/g, " ");
  if (PHRASES.has(lower)) return PHRASES.get(lower);

  const tokens = lower.split(/([^a-z'-]+)/).filter(token => token !== "");
  const out = [];
  let matched = 0;
  for (let i = 0; i < tokens.length; i++) {
    const token = tokens[i];
    if (!/^[a-z]/.test(token)) { out.push(token); continue; }
    // 两词短语优先，例如 "context menu"、"title bar"。
    const pair = i + 2 < tokens.length ? `${token} ${tokens[i + 2]}` : null;
    if (pair && PHRASES.has(pair)) {
      out.push(PHRASES.get(pair));
      i += 2;
      matched++;
      continue;
    }
    if (PHRASES.has(token)) { out.push(PHRASES.get(token)); matched++; continue; }
    if (GLUE.has(token)) { out.push(GLUE_ZH.get(token) ?? ""); continue; }
    return null;                       // 有实词没覆盖，整段放弃
  }
  if (!matched) return null;
  const joined = out.join("").replace(/\s+/g, "").replace(/，+/g, "，").replace(/^[，、]/, "");
  if (!hasCJK(joined)) return null;
  return joined;
}

// 供 future 的在线翻译接入：留一个稳定出口，UI 不必关心来源。
export function whTranslateText(text) {
  return translatePhrase(text);
}

// 组装 `mod localize --translations` 需要的对象；没有可译内容时返回 null。
// options.automatic 为真时不翻译 README（长文机翻只会更糟）。
export function whTranslate(detail, options = {}) {
  if (!detail || typeof detail !== "object") return null;
  const pending = Array.isArray(detail.pending) ? detail.pending : [];
  const translateAll = pending.length === 0;
  const metadata = detail.metadata || {};
  const translations = {};
  let translated = 0;

  const want = (field) => translateAll || pending.includes(field);
  if (want("name")) {
    const value = translatePhrase(metadata.name);
    if (value) { translations.name = value; translated++; }
  }
  if (want("description")) {
    const value = translatePhrase(metadata.description);
    if (value) { translations.description = value; translated++; }
  }

  const settings = {};
  for (const entry of Array.isArray(detail.initialSettings) ? detail.initialSettings : []) {
    if (!entry || typeof entry.name !== "string") continue;
    const value = translatePhrase(entry.name);
    if (value && value !== entry.name) settings[entry.name] = value;
  }
  // 设置项的父级也可能带说明文字，一并尝试。
  for (const entry of Array.isArray(detail.initialSettings) ? detail.initialSettings : []) {
    if (!entry || typeof entry.description !== "string") continue;
    const value = translatePhrase(entry.description);
    if (value && value !== entry.description) settings[entry.description] = value;
  }
  if (Object.keys(settings).length) { translations.settings = settings; translated++; }

  return translated ? translations : null;
}
