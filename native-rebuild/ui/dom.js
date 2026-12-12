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
/* Same stroke arrow as .NavigationBackButton: the title-bar back control used a
   FontAwesome solid glyph, which sits about twice as heavy next to the round one
   the rest of the app uses. Two back buttons in one window should not disagree. */
export const titlebarBackIcon =
  '<svg viewBox="0 0 24 24" aria-hidden="true"><path d="M19 12H5m7-7-7 7 7 7" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/></svg>';
export const back = (label = t("返回", "Back")) =>
  `<button class="NavigationBackButton" data-action="back" aria-label="${label}" title="${label}">${arrow}</button>`;
export const toggle = (enabled, label, action, disabled = false, compact = false, descriptionId = "") =>
  `<button role="switch" aria-checked="${enabled}" aria-label="${escapeHTML(label)}"${descriptionId ? ` aria-describedby="${escapeHTML(descriptionId)}"` : ""} class="switch${compact ? " switch--compact" : ""}${enabled ? " checked" : ""}" data-action="${action}" ${disabled ? "disabled" : ""}><span></span></button>`;
