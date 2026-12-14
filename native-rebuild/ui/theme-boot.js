/* The window palette follows the user's choice in Settings > General:
   "system" tracks the Windows light/dark switch, the other two pin a palette.

   This has to be a blocking classic script inside <head>, not a module: modules
   are deferred, so the first paint would already have happened with the wrong
   palette and the window would flash before correcting itself. The choice is
   cached in localStorage for the same reason -- the settings snapshot only
   arrives after the page is ready, far too late for the first frame. */
(function () {
  var root = document.documentElement;
  var meta = document.querySelector('meta[name="color-scheme"]');
  var KEY = 'nova.uiTheme';

  function apply(light) {
    root.dataset.uiTheme = light ? 'light-blue' : 'dark-violet';
    root.dataset.uiScheme = light ? 'light' : 'dark';
    if (meta) meta.setAttribute('content', light ? 'light dark' : 'dark');
  }

  function mediaLight() {
    try { return window.matchMedia('(prefers-color-scheme: light)').matches; }
    catch (error) { return false; }
  }

  // The shell injects the Windows value before the first navigation, which wins
  // because it reads the same registry Explorer uses. The media query is only
  // the fallback for a page opened outside the shell (tests, browser mockups).
  function shellLight() {
    return typeof window.__novaLight === 'boolean' ? window.__novaLight : mediaLight();
  }

  function stored() {
    try {
      var saved = localStorage.getItem(KEY);
      if (saved === 'light-blue' || saved === 'dark-violet' || saved === 'system') return saved;
    } catch (error) { /* storage blocked: fall through to the default */ }
    return 'system';
  }

  function resolve(preference) {
    if (preference === 'light-blue') return true;
    if (preference === 'dark-violet') return false;
    return shellLight();
  }

  var preference = stored();
  apply(resolve(preference));

  // Called by the settings page for the snapshot value and for every change, so
  // picking a palette in Settings applies immediately and survives a restart.
  window.__novaApplyThemePreference = function (value) {
    preference = (value === 'light-blue' || value === 'dark-violet') ? value : 'system';
    try { localStorage.setItem(KEY, preference); } catch (error) { /* cache is optional */ }
    apply(resolve(preference));
  };

  // The shell calls this after Windows broadcasts a personalization change.
  window.__novaSetSystemLight = function (light) {
    window.__novaLight = !!light;
    apply(resolve(preference));
  };
  window.__novaApplyTheme = function () { apply(resolve(preference)); };

  try {
    window.matchMedia('(prefers-color-scheme: light)').addEventListener('change', function () {
      // A pinned palette must not be overridden by the system switch.
      if (preference === 'system') apply(resolve(preference));
    });
  } catch (error) {
    /* No listener support: the value injected at launch still applies. */
  }
})();
