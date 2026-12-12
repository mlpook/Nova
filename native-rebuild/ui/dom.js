import { t } from "./localization.js";

export const escapeHTML = (value) =>
  String(value).replace(
    /[&<>"']/g,
    (c) =>
      ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" })[
        c
      ],
  );
export const arrow =
  '<svg width="18" height="18" viewBox="0 0 24 24" aria-hidden="true"><path d="M19 12H5m7-7-7 7 7 7" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"/></svg>';
export const titlebarBackIcon = '<svg class="svg-inline--fa" viewBox="0 0 512 512" aria-hidden="true"><path fill="currentColor" d="M220 64c-10-10-26-10-36 0L16 232c-13 13-13 35 0 48l168 168c10 10 26 10 36 0s10-26 0-36L96 288h384c18 0 32-14 32-32s-14-32-32-32H96L220 100c10-10 10-26 0-36Z"/></svg>';
export const back = (label = t("返回", "Back")) =>
  `<button class="NavigationBackButton" data-action="back" aria-label="${label}" title="${label}">${arrow}</button>`;
export const toggle = (enabled, label, action, disabled = false, compact = false, descriptionId = "") =>
  `<button role="switch" aria-checked="${enabled}" aria-label="${escapeHTML(label)}"${descriptionId ? ` aria-describedby="${escapeHTML(descriptionId)}"` : ""} class="switch${compact ? " switch--compact" : ""}${enabled ? " checked" : ""}" data-action="${action}" ${disabled ? "disabled" : ""}><span></span></button>`;
