import { whTranslate } from "./windhawk-localize.js";
import { createBridge } from "./bridge.js";
import { prepareInitialView } from "./startup.js";
import {mountSettingsSelect} from './settings-frame.js';
import {mountSettingsChoice} from './settings-choice.js';
import {mountSettingsRanges} from './settings-range.js';
import {mountInteractionMotion} from './interaction-motion.js';
import {
  initialState,
  reduce,
  createVisibilityTimer,
  createClockPreviewTimer,
  createVisibilityCleanup,
} from "./state.js";
import { mountTitlebar } from "./titlebar.js";
import {
  home,
  catalog,
  syncMusicDesktopControls,
  library,
  search,
  wallpaperDetail,
  syncWallpaperControls,
  updateWallpaperPreviewButton,
  updateWallpaperDetailLayout,
  updateWallpaperDownloadControls,
  unavailablePage,
  updateHomeCarousel,
  rememberedHomeSlide,
} from "./pages.js";
import {
  windhawkStore as windhawkStoreSection,
  windhawkPage,
  windhawkDetailPage,
  windhawkMcp,
  windhawkAi,
  windhawkDetailOrigin,
  windhawkReturnPage,
  aiTranslateMessages,
  aiTranslationsFromReply,
  parseSettingsSchema,
} from "./windhawk.js";
import {updateClockPreview} from './clock.js';
import {mountRadialShortcut} from './radial.js';
import {mountDockSummonShortcut,syncDockControls} from './dock.js';
import {islandStatus,syncIslandControls,validIslandHoverDelay,previewIslandHoverDelay} from './dynamic-island.js';
import {createComponentSettingsController} from './component-settings.js';
import {createComponentSettingsCommands} from './component-settings-commands.js';
import {mountOrganizerTitleEditor} from './organizer.js';
import {islandStyleWidgets} from './island-styles.js';
import {mountExpandedWidgetPicker} from './expanded-widgets.js';
import {mountTodoBoards} from './todo-board.js';
import {mountIslandNotifications,syncIslandNotifications} from './island-notifications.js';
import {mountIslandTools} from './island-tools.js';
import {mountGlassSettings} from './glass-settings.js';
import {
  selectedWallpaper,
  selectedWallpaperEngagement,
  canLikeWallpaper,
  wallpaperHomeItems,
  wallpaperHeroImageUrl,
  wallpaperAssetCandidates,
  wallpaperAssetPreferredUrl,
  rememberWallpaperAssetFailure,
  rememberWallpaperAssetSuccess,
  wallpaperPreloadTargets,
  wallpaperHomePreloadTargets,
  createWallpaperPreviewController,
  wallpaperNotice,
  wallpaperEngagementError,
} from "./wallpapers.js";
import { modules, widgets, localizedItem } from "./catalog.js";
import { isWindowDragTarget } from "./window-interaction.js";
import {mountWallpaperImages} from "./wallpaper-images.js";
import {createWallpaperPreloader} from './wallpaper-preloader.js';
import { mountWallpaperDrop } from "./wallpaper-drop.js";
import { mountMusicDrop } from "./music-drop.js";
import { createWallpaperScrollMemory } from "./wallpaper-navigation.js";
import { mountApplicationSettings } from "./application-settings.js";
import { createNoticeController } from "./notice.js";
import { createLumeModalController } from "./lume-modal.js";
import { createDailyUpdateReminder } from "./daily-update-reminder.js";
import { setLanguage, t } from "./localization.js";
import { initialMusicState, normalizeMusicState, applyMusicLyrics, applyMusicScore } from "./music-runtime-state.js";
import { DIAGNOSTICS_ENABLED, createDiagnosticsRecorder, buildDiagnosticReport, diagnosticReportText } from "./diagnostics.js";
const bridge = createBridge();
const diagnosticsRecorder = createDiagnosticsRecorder({enabled:DIAGNOSTICS_ENABLED});
const announcedDiagnosticMismatches=new Set();
const announcedDiagnosticFaults=new Set();
const diagnostics = {
  ...diagnosticsRecorder,
  clear() {
    announcedDiagnosticMismatches.clear();
    announcedDiagnosticFaults.clear();
    diagnosticsRecorder.clear();
  },
  buildReport: options => buildDiagnosticReport({
    ...options,
    version: "1.1.6",
    events: diagnosticsRecorder.list(),
    health: diagnosticsRecorder.health(),
    native: diagnosticsRecorder.native(),
    mismatches: diagnosticsRecorder.mismatches(),
  }),
  text: diagnosticReportText,
};
let state = initialState(),
  musicState = initialMusicState(),
  musicLyricsRequestKey = "",
  musicNativeVisible = null,
  musicViewState = null,
  musicDesktopState = {enabled:false,pending:false},
  musicDesktopPromise = null,
  musicDesktopController = null,
  musicRuntime = null,
  musicRuntimePromise = null,
  musicOpenGeneration = 0,
  unavailableTitle = "",
  tab = "settings",
  activeDropZone = "",
  applicationSettingsSection = "general",
  initialized = false;
const content = document.querySelector("#content"),
  app = document.querySelector("#app"),
  notice = document.querySelector("#notice");
const interactionMotion=mountInteractionMotion(app);
const notices = createNoticeController(notice);
function exitMusicFullscreen() {
  if(!state.fullscreen)return false;
  bridge.send('window','maximize');
  return true;
}
let wallpaperPreviewLease=null,wallpaperPreviewIntent=null,wallpaperPendingRemove=null;
let wallpaperStatsId="";
const wallpaperPreloader=createWallpaperPreloader({onSuccess:rememberWallpaperAssetSuccess,onFailure:rememberWallpaperAssetFailure});
let rememberedHomeView=null;
const wallpaperScroll=createWallpaperScrollMemory();
const unmountWallpaperImages=mountWallpaperImages(content);
const unmountWallpaperDrop=mountWallpaperDrop(document,{
  isEnabled:()=>state.view==="wallpaperLocal" && state.wallpaper.status!=="busy" &&
    ["idle","error"].includes(state.wallpaperStatus),
  onError:text=>showNotice(text==="一次最多导入 32 个壁纸文件"
    ? t("一次最多导入 32 个壁纸文件","You can import up to 32 wallpaper files at a time.") : text),
  onFiles:files=>{
    if (bridge.dropFiles(files)) {
      notices.dismiss();
      dispatch({type:"request",scope:"wallpaper",key:"import"});
    } else showNotice(t("无法接收拖入的文件，请使用添加壁纸或更新 WebView2 Runtime","Could not receive dropped files. Use Add wallpaper or update WebView2 Runtime."));
  },
});
const unmountMusicDrop=mountMusicDrop(document,{
  isEnabled:()=>state.view==="music",
  onError:text=>showNotice(text==="一次最多导入 32 个音乐文件"
    ? t("一次最多导入 32 个音乐文件","You can import up to 32 music files at a time.") : text),
  onFiles:files=>{
    if (bridge.musicDropFiles(files)) notices.dismiss();
    else showNotice(t("无法接收拖入的音乐文件，请使用导入本地音乐或更新 WebView2 Runtime","Could not receive music files. Use Import local music or update WebView2 Runtime."));
  },
});
const wallpaperPreview=createWallpaperPreviewController({
  getVideo:()=>content.querySelector(".wallpaper-preview-video"),
  getImage:()=>content.querySelector(".wallpaper-detail-poster"),
  onChange:playing=>updateWallpaperPreviewButton(content,playing),
  onError:failWallpaperPreview,
});
const visibilityCleanup=createVisibilityCleanup(
  releaseHiddenPageResources,
  generation=>bridge.lifecycle("cleanup",generation),
);
const glass=mountGlassSettings(content,{send:(action,fields)=>bridge.glassSettings(action,fields),
  isLiquid:component=>state[component]?.material==='liquid-glass',
  isFrosted:component=>state[component]?.material==='frosted-glass'});
const componentCommands=createComponentSettingsCommands({getState:()=>state,request,
  send:(...command)=>bridge.send(...command),showNotice,resetGlass:component=>glass.reset(component)});
const unmountOrganizerTitleEditor=mountOrganizerTitleEditor(content,{getState:()=>state,
  save:(collectionId,title)=>request('organizer','rename',collectionId,title)});
const unmountSelect=mountSettingsSelect(content,(id,value)=>componentCommands.select(id,value));
const unmountChoice=mountSettingsChoice(content);
const radialShortcut=mountRadialShortcut(content,{
  getState:()=>state,onShortcut:code=>request('radial','shortcut',code),
  onCaptureChange:active=>bridge.send('radial','capture',active),
});
const dockSummonShortcut=mountDockSummonShortcut(content,{
  getState:()=>state,onShortcut:code=>request('dock','summonShortcut',code),
  onCaptureChange:active=>bridge.send('dock','summonCapture',active),
});
const componentSettings=createComponentSettingsController({
  root:content,showNotice,
  afterSync:(scope,nextState)=>{
    if(scope==='radial'||scope==='all')radialShortcut.sync();
    if(scope==='dock'||scope==='all')dockSummonShortcut.sync();
    if(scope==='all')syncWallpaperControls(content,nextState,wallpaperPreview.playing);
    unmountChoice.refresh();
  },
});
// A per-style key such as "pulse.barWidth" becomes v1|spectrum|pulse|barWidth|N.
const unmountRanges=mountSettingsRanges(content,(scope,key,value)=>request(scope,...key.split('.'),value));
const todoBoards=mountTodoBoards(content,{bridge});
let islandNotificationTimeout=null;
function sendIslandNotificationCommand(command){
  const {action,...fields}=command;
  delete fields.version;delete fields.scope;
  if(action!=='snapshot'&&['loading','saving','unavailable'].includes(state.islandNotificationsStatus))return false;
  if(action==='snapshot'&&state.islandNotificationsStatus==='saving')return false;
  clearTimeout(islandNotificationTimeout);
  dispatch({type:'request',scope:'island-notifications',key:action});
  const sent=bridge.islandNotifications(action,fields);
  if(!sent){dispatch({type:'unavailable',scope:'island-notifications'});return false;}
  if(['loading','saving'].includes(state.islandNotificationsStatus))islandNotificationTimeout=setTimeout(()=>{
    islandNotificationTimeout=null;dispatch({type:'unavailable',scope:'island-notifications'});
  },5000);
  return true;
}
const unmountIslandNotifications=mountIslandNotifications(content,{getState:()=>state,send:sendIslandNotificationCommand});
const islandTools=mountIslandTools(content,{send:({version,scope,action,...fields})=>bridge.islandTools(action,fields)});
const unmountExpandedWidgets=mountExpandedWidgetPicker(content,{
  getState:()=>state,
  onChange:code=>request('dynamicIsland','expandedLayout',code),
});
function notify(title) {
  showNotice(t(`${title}暂未接入`,`${title} is not yet available`));
}
function showNotice(text, options) {
  notices.show(text, options);
}
const titlebar = mountTitlebar(
  document.querySelector("#titlebar"),
  bridge,
  notify,
  { onSettings: showApplicationSettings, onMusic: () => {
    if(state.view!=="music"&&musicViewState?.screen==="desktop")musicViewState={...musicViewState,screen:"home"};
    dispatch(state.view==="music"?{type:"music-leave"}:{type:"navigate",view:"music"});
  }, onLogout: () => applicationSettings.logout() },
);
const modal = createLumeModalController(document, {
  onLogin: () => showApplicationSettings("user"),
  onUpdateDownload: () => {
    const accepted = applicationSettings.downloadUpdate();
    if (!accepted)
      showNotice(t("暂时无法开始更新，请稍后重试","Could not start the update. Please try again."));
    return accepted;
  },
  onUpdateInstall: () => {
    const accepted = applicationSettings.installUpdate();
    if (!accepted)
      showNotice(t("暂时无法安装更新，请稍后重试","Could not install the update. Please try again."));
    return accepted;
  },
});
const dailyUpdateReminder = createDailyUpdateReminder(update =>
  state.visible && modal.showPageUpdateReminder(update));
const applicationSettings = mountApplicationSettings(content, {
  bridge,
  diagnostics,
  getDiagnosticsContext: () => ({
    language: document.documentElement.lang || "zh-CN",
    view: state.view,
  }),
  onUpdateChange: (update, busy, updateReminders) => {
    modal.syncUpdate(update, busy, false);
    dailyUpdateReminder.observe(update, busy, updateReminders);
  },
  onAccountBusyChange: (busy) => titlebar.setAccountBusy(busy),
  onBack: () => dispatch({ type: "back" }),
  onLanguage: (language) => {
    setLanguage(language);
    document.documentElement.lang = language;
    titlebar.setLanguage(language);
    modal.setLanguage(language);
    if (initialized && state.view !== "applicationSettings") render();
  },
});
function showApplicationSettings(section = "general") {
  applicationSettingsSection = ["general", "user", "diagnostics", "support", "about"].includes(section) ? section : "general";
  if (state.view === "applicationSettings") applicationSettings.show(applicationSettingsSection);
  else dispatch({ type: "navigate", view: "applicationSettings" });
}
function syncMusicDesktopState(value) {
  musicDesktopState = {...value,pending:false};
  syncMusicDesktopControls(content,musicDesktopState);
}
function ensureMusicDesktopController() {
  if (musicDesktopController) return Promise.resolve(musicDesktopController);
  if (!musicDesktopPromise) {
    musicDesktopPromise = import('./music-desktop.js').then(({createMusicDesktop}) => {
      const controller=createMusicDesktop({
        send:(action,fields)=>bridge.musicDesktop(action,fields),
        onChange:value=>syncMusicDesktopState(value),
        onError:error=>showNotice(error==='smtc'
          ? '系统媒体控制暂不可用，应用内播放不受影响' : '桌面音乐组件操作失败，请重试'),
      });
      if (musicDesktopState.type === 'music-desktop-state') controller.receive(musicDesktopState);
      musicDesktopController=controller;
      return controller;
    });
  }
  return musicDesktopPromise;
}
// Music immersive mode tucks the window bar away like fullscreen does, only on the music page.
let musicImmersive=false;
function syncTitlebarImmersive() {titlebar.setImmersive(state.view==="music"&&musicImmersive);}
function loadMusicRuntime() {
  if (musicRuntime) return Promise.resolve(musicRuntime);
  if (!musicRuntimePromise) {
    musicRuntimePromise = import('./music-entry.js').then(({createMusicRuntime}) => {
      const runtime=createMusicRuntime({
        bridge,content,showNotice,translate:t,
        syncDesktopControls:syncMusicDesktopState,onExitFullscreen:exitMusicFullscreen,
        onImmersiveChange:value=>{musicImmersive=value;syncTitlebarImmersive();},
        initialDesktopState:musicDesktopState,initialViewState:musicViewState,
      });
      runtime.setCloseAndNavigate(()=>dispatch({type:'music-leave'}));
      return runtime;
    });
  }
  return musicRuntimePromise;
}
function openMusicDesktopSettings() {
  musicViewState={...musicViewState,screen:'desktop'};
  musicRuntime?.setViewState(musicViewState);
  dispatch({type:'navigate',view:'music'});
}
function openMusicPage() {
  if (musicRuntime) {
    musicRuntime.render(musicState);
    updateVisibility();
    return Promise.resolve(true);
  }
  const generation=++musicOpenGeneration;
  return loadMusicRuntime().then(runtime=>{
    if(generation!==musicOpenGeneration || state.view!=='music') {
      runtime.dispose();
      return false;
    }
    musicRuntime=runtime;
    runtime.render(musicState);
    updateVisibility();
    return true;
  }).catch(error=>{
    if(generation===musicOpenGeneration) showNotice(t('音乐模块加载失败，请重试','Could not load the music module. Please try again.'));
    return false;
  });
}
function closeMusicPage() {
  ++musicOpenGeneration;
  if (musicRuntime) {
    musicViewState=musicRuntime.close(musicState) || musicViewState;
    musicRuntime.dispose();
    musicRuntime=null;
  }
  musicRuntimePromise=null;
  musicState = {...musicState,lyrics:[]};
  musicLyricsRequestKey = "";
  musicNativeVisible = null;
}
function requestMusicLyrics() {
  const track=musicState.current;
  if(!musicRuntime || state.view!=="music" || !musicState.pageVisible || !state.visible || document.hidden || !track) return;
  const key=`${musicState.session}:${track.id}:${track.source}`;
  if(key===musicLyricsRequestKey) return;
  if(bridge.music("loadLyrics",{session:musicState.session,id:track.id})) musicLyricsRequestKey=key;
}
function dispatch(event) {
  if (event.type==="wallpaper-filter" || event.type==="wallpaper-page") wallpaperScroll.reset();
  const previousState=state;
  const previousWallpaper=state.wallpaper;
  state = reduce(state, event);
  glass.sync();  // The glass controls follow the component's material.
  if((event.type==='host'&&event.message.type==='island-notifications-state')||
     (['request','unavailable'].includes(event.type)&&event.scope==='island-notifications')){
    if(event.type==='host'&&state.islandNotificationsStatus!=='saving'){clearTimeout(islandNotificationTimeout);islandNotificationTimeout=null;}
    syncIslandNotifications(content,state);unmountChoice.refresh();return;
  }
  if(event.type==='host'&&event.message.type==='wallpaper-state'&&!previousWallpaper.catalog.length&&state.wallpaper.catalog.length)
    state={...state,slide:rememberedHomeSlide(state)};
  if((event.type==='host'&&event.message.type==='dynamicIsland-state') ||
     (['request','unavailable'].includes(event.type)&&event.scope==='dynamicIsland')) {
    syncIslandControls(content,state);
    if(['error','unavailable','recovered'].includes(state.dynamicIslandStatus) &&
      !content.querySelector('[data-settings-scope="dynamicIsland"]'))showNotice(islandStatus(state));
    return;
  }
  if ((event.type==="host" && ["wallpaper-engagement-state","account-state"].includes(event.message.type)) ||
    event.type==="wallpaper-like-request") {
    syncWallpaperControls(content,state,wallpaperPreview.playing);
    return;
  }
  if(event.type==='host' && event.message.type==='music-desktop-state') {
    musicDesktopState=event.message;
    musicDesktopController?.receive(event.message);
    syncMusicDesktopControls(content,musicDesktopState);
    musicRuntime?.receive(event.message);
    return;
  }
  if(event.type==='host' && musicRuntime?.receive(event.message)) return;
  if (event.type === "host" && event.message.type === "music-state") {
    const previousKey=musicState.current ? `${musicState.session}:${musicState.current.id}:${musicState.current.source}` : "";
    musicState = normalizeMusicState(event.message, musicState);
    musicRuntime?.updateMusicState(musicState);
    if(previousKey!==`${musicState.session}:${musicState.current?.id || ""}:${musicState.current?.source || ""}`) musicLyricsRequestKey="";
    requestMusicLyrics();
    return;
  }
  if (event.type === "host" && event.message.type === "resource-snapshot") {
    return;
  }
  if (event.type === "host" && event.message.type === "music-score") {
    if(musicRuntime) {
      musicState=applyMusicScore(musicState,event.message);
      musicRuntime.updateMusicState(musicState);
    }
    return;
  }
  if (event.type === "host" && event.message.type === "music-lyrics") {
    if(musicRuntime) {
      musicState=applyMusicLyrics(musicState,event.message);
      musicRuntime.updateMusicState(musicState);
    }
    return;
  }
  if (event.type==="host" && event.message.type==="wallpaper-state" && wallpaperPendingRemove &&
    state.wallpaper.revision>wallpaperPendingRemove.revision) {
    if (event.message.error) wallpaperPendingRemove=null;
    else if (Object.hasOwn(event.message,"library") &&
      !state.wallpaper.library.some(item=>item.id===wallpaperPendingRemove.id)) {
      const selection=wallpaperPendingRemove.selection;
      wallpaperPendingRemove=null;
      if (state.view==="wallpaperDetail" && state.wallpaperSelection?.id===selection.id &&
        state.wallpaperSelection?.source===selection.source) {
        state=reduce(state,{type:"back"});
        render();
      } else syncWallpaperControls(content,state,wallpaperPreview.playing);
      showNotice(t("壁纸已从我的壁纸移除","Wallpaper removed from My wallpapers."));
      return;
    }
  }
  if (event.type==="host" && event.message.type==="wallpaper-progress") {
    if (previousWallpaper.download!==state.wallpaper.download)
      updateWallpaperDownloadControls(content,state);
  } else if ((event.type==="host" && event.message.type==="wallpaper-state") ||
    (["request","unavailable"].includes(event.type) && event.scope==="wallpaper") ||
    ["wallpaper-display","wallpaper-panel","wallpaper-apply-target"].includes(event.type)) {
    if (event.type==="host" && event.message.type==="wallpaper-state" &&
        state.wallpaper.download?.error==="WALLPAPER_DOWNLOAD_QUOTA" &&
        previousWallpaper.download?.error!=="WALLPAPER_DOWNLOAD_QUOTA") {
      notices.dismiss();modal.showQuota(state.wallpaperAccount.status==="signed-in");
    }
    syncWallpaperStats();
    if (state.view==="dynamicIsland") syncIslandControls(content,state);
    if ((state.view==="search" || state.view==="home") &&
      (previousWallpaper.catalog!==state.wallpaper.catalog ||
       previousWallpaper.library!==state.wallpaper.library)) render();
    else syncWallpaperControls(content,state,wallpaperPreview.playing);
    const feedback=wallpaperNotice(state);
    if (feedback && !["wallpaperLocal","wallpaperOfficial","wallpaperDetail"].includes(state.view)) showNotice(feedback);
    updateVisibility();
    if (event.type==="host" && event.message.type==="wallpaper-state") continueWallpaperPreview();
    ensureWallpaperCatalog();
  } else if (event.type === "carousel" && state.view === "home") {
    updateHomeCarousel(content, state);
    carouselTimer.dispose();
    updateVisibility();
  } else if (componentSettings.receive(event,previousState,state)) {
    return;
  } else if (event.type === "host" && event.message.type === "window") {
    app.classList.toggle("fullscreen", state.fullscreen);
    titlebar.update(state.fullscreen);
  } else if(state!==previousState) render();
}
function syncNotesControls() {
  syncMusicDesktopControls(content, state.notes, "notes-toggle");
}
// The notes window is native; the card shows whether it or the desktop note is open.
function receiveNotes(message) {
  state = {...state, notes:{enabled:message.enabled || message.windowOpen, pending:false}};
  syncNotesControls();
}
// 宿主偶尔会丢掉一条状态回执（校验不过、进程忙）。若页面因此一直停在
// saving/loading，所有按钮都会带上 disabled 变得永远点不动，所以进入这两个
// 状态时挂一个自校验定时器，久等无果就回退到上一次确认值。
const featureStatusSince=new Map();
function watchFeatureStatus(){
  const now=Date.now();
  for(const scope of ['taskbar','minimize','icons']){
    const status=state[`${scope}Status`],revision=state[`${scope}Revision`];
    if(status!=='saving'&&status!=='loading'){featureStatusSince.delete(scope);continue;}
    const held=featureStatusSince.get(scope);
    if(held&&held.status===status&&held.revision===revision){
      if(now-held.at>=5000){
        featureStatusSince.delete(scope);
        setTimeout(()=>dispatch({type:'stalled',scope}),0);
      }
      continue;
    }
    featureStatusSince.set(scope,{status,revision,at:now});
    setTimeout(()=>{
      if(state[`${scope}Status`]===status&&state[`${scope}Revision`]===revision)dispatch({type:'stalled',scope});
    },5200);
  }
}
function render() {
  watchFeatureStatus();
  interactionMotion.capture();
  radialShortcut.cancel();
  dockSummonShortcut.cancel();
  syncWallpaperStats();
  wallpaperScroll.capture(content);
  // 商城/模块列表每次 render 都是全新的滚动容器，按 view:page 分别记住位置，
  // 首页/商城进详情再返回时不会跳回顶部。
  const whKey = `${state.view}:${windhawkState.page}`;
  const whHost = content.querySelector('.WhEmbed, .WhShell');
  if (whHost && whRenderedKey) whScrollPositions.set(whRenderedKey, whHost.scrollTop);
  // 顶部的「首页 / 桌面美化」导航每次切页都跟着 content 一起重建，高亮块的滑动
  // 动画因此每切一次就要从一个刚出生、没有上一帧位置的节点重新开始，看起来
  // 是"跳"过去而不是滑过去。把这一小块节点留下来接着用。
  const keptToolbar = content.querySelector('.ModuleToolbar');
  if (state.view !== "music") closeMusicPage();
  if (state.view !== "applicationSettings") applicationSettings.hide();
  stopWallpaperPreview();
  const previewItem=state.view==="wallpaperDetail" ? selectedWallpaper(state) : null;
  wallpaperPreviewIntent=previewItem && ["video","image"].includes(previewItem.kind)
    ? {selectionId:previewItem.id,wantsPlay:true,failed:false} : null;
  app.classList.toggle("fullscreen", state.fullscreen);
  titlebar.update(state.fullscreen);
  const homeRoot=content.querySelector('.HomeRoot:has(> .HomeHero)');
  if(homeRoot)rememberedHomeView={root:homeRoot,key:homeRoot.dataset.homeKey};
  switch (state.view) {
    case "applicationSettings":
      applicationSettings.show(applicationSettingsSection);
      break;
    case "home":
      {
        const template=document.createElement('template');template.innerHTML=home(state,windhawkState);
        content.replaceChildren(template.content);
        if(windhawkState.store.status==='idle')requestWindhawk('repo');
        // 首页商城也要知道哪些已经装了，否则每行都显示「安装」。
        if(windhawkState.modsStatus==='idle')requestWindhawk('list');
      }
      break;
    case "desktopBeauty":
      content.innerHTML = catalog(state, false);
      break;
    case "widgets":
      content.innerHTML = catalog({...state,musicDesktop:musicDesktopState}, true);
      break;
    case "windhawk":
      content.innerHTML = windhawkState.page === 'ai' ? windhawkAi(windhawkState)
        : windhawkState.page === 'mcp' ? windhawkMcp(windhawkState)
        : windhawkState.page === 'store' ? windhawkStoreSection(windhawkState)
        : windhawkState.page === 'detail' ? windhawkDetailPage(windhawkState)
        : windhawkPage(windhawkState);
      if(windhawkState.modsStatus==='idle')requestWindhawk('list');
      // 服务挂了模块就静默失效，每次进页面都重新问一次状态。
      if(windhawkState.page!=='detail')requestWindhawk('serviceState');
      if(windhawkState.page==='store'&&windhawkState.store.status==='idle')requestWindhawk('repo');
      if(windhawkState.page==='mcp'&&windhawkState.mcp.status==='idle')requestWindhawk('mcpProbe');
      if(windhawkState.page==='ai')syncAiPending();
      if(windhawkState.page==='detail'&&windhawkState.detailStatus==='idle')
        requestWindhawk('show',windhawkState.current);
      break;
    case "dynamicIsland":
      content.innerHTML = componentSettings.render(state.view,{...state,...islandTools.getState()},tab);
      break;
    case "music":
      openMusicPage();
      break;
    case "wallpaperLocal":
    case "wallpaperOfficial":
      content.innerHTML = library(state);
      break;
    case "search":
      content.innerHTML = search({...state,musicDesktop:musicDesktopState});
      break;
    case "wallpaperDetail":
      content.innerHTML = wallpaperDetail(state);
      updateWallpaperDetailLayout(content);
      break;
    default: {
      const page=componentSettings.render(state.view,state,tab);
      if(page!==undefined){content.innerHTML=page;break;}
      const item = [...modules, ...widgets].find(item => item.title === unavailableTitle);
      content.innerHTML = unavailablePage(item ? localizedItem(item).title
        : unavailableTitle === "此功能" ? t("此功能","This feature") : unavailableTitle);
    }
  }
  wallpaperScroll.restore(content,state);
  {
    const freshToolbar = content.querySelector('.ModuleToolbar');
    const keptNav = keptToolbar && keptToolbar.querySelector('.HomeModuleTabs');
    const freshNav = freshToolbar && freshToolbar.querySelector('.HomeModuleTabs');
    if (keptNav && freshNav) {
      // 选中态以新生成的节点为准，把它抄到留下来的导航上，再把新节点换掉。
      const tabs = [...freshNav.querySelectorAll('.module-tab')];
      [...keptNav.querySelectorAll('.module-tab')].forEach((button, index) => {
        const next = tabs[index];
        if (!next) return;
        button.classList.toggle('active', next.classList.contains('active'));
        if (next.hasAttribute('aria-current')) button.setAttribute('aria-current', 'page');
        else button.removeAttribute('aria-current');
      });
      // 没有交互动效模块接手时，高亮块只能靠这句 transform 定位。
      const highlight = keptNav.querySelector('.HomeModuleHighlight');
      if (highlight) highlight.style.transform =
        `translateX(${Math.max(0, tabs.findIndex(tab => tab.classList.contains('active'))) * 100}%)`;
      freshNav.replaceWith(keptNav);
    }
  }
  const whNext = content.querySelector('.WhEmbed, .WhShell');
  if (whNext) {
    whNext.scrollTop = whScrollPositions.get(whKey) || 0;
    whRenderedKey = whKey;
  } else {
    whRenderedKey = '';
  }
  componentSettings.syncScopes(['radial','dock','dynamicIsland'],state);
  glass.sync();
  unmountChoice.refresh();
  titlebar.setSurface(state.view==="music"?"music":"panel");
  syncTitlebarImmersive();
  syncDropZone();
  updateVisibility();
  ensureWallpaperCatalog();
}
function syncDropZone() {
  const next=state.view==="wallpaperLocal"?"local":state.view==="music"?"music":"none";
  if (next === activeDropZone) return;
  const action=next==="local"?"dropzone-local":next==="music"?"dropzone-music":"dropzone-none";
  if (bridge.send("window",action)) activeDropZone=next;
}
function updateClock() {
  updateClockPreview(
    content.querySelector(".clock-preview"),
    state.clock.style,
    new Date(),
    state.clock,
  );
}
// Timers exist only while their surface is visible; no polling while minimized.
const clockTimer = createClockPreviewTimer(updateClock);
const carouselTimer = createVisibilityTimer(
  () => dispatch({ type: "carousel", delta: 1, count: wallpaperHomeItems(state).length }),
  10000,
);
function preloadWallpaperAssets() {
  wallpaperPreloader.warm([...wallpaperPreloadTargets(state),...wallpaperHomePreloadTargets(state)]);
}
function updateVisibility() {
  islandTools.setVisible(state.view==='dynamicIsland'&&tab==='tools'&&state.visible&&!document.hidden);
  const visible = document.visibilityState === "visible" && state.visible;
  unmountWallpaperImages.setVisible(visible);
  wallpaperPreloader.setVisible(visible);
  if(!visible)radialShortcut.cancel();
  musicRuntime?.setVisible(visible,musicState);
  if(musicRuntime && musicNativeVisible!==visible) {
    musicNativeVisible=visible;
    if(!visible)musicLyricsRequestKey="";
    if(visible)requestMusicLyrics();
  }
  const previewItem=selectedWallpaper(state);
  const canPreview=visible && state.view==="wallpaperDetail" && ["video","image"].includes(previewItem?.kind) &&
    !previewItem.missing && state.wallpaperStatus!=="unavailable";
  clockTimer.update({
    nativeVisible: state.visible,
    documentVisible: document.visibilityState === "visible",
    view: state.view,
    tab,
    previewOpen: !!content.querySelector(".clock-preview-disclosure")?.open,
  });
  carouselTimer.update(
    visible,
    state.view === "home" &&
      wallpaperHomeItems(state).length > 1 &&
      !matchMedia("(prefers-reduced-motion: reduce)").matches,
  );
  app.classList.toggle("suspended", !visible);
  wallpaperPreview.update({
    nativeVisible:state.visible,documentVisible:document.visibilityState==="visible",
    view:state.view,id:previewItem && !previewItem.missing ? previewItem.id : "",
  });
  if (wallpaperPreviewLease && (!canPreview ||
    previewItem?.id!==wallpaperPreviewLease.selectionId)) stopWallpaperPreview();
  if (canPreview && wallpaperPreviewIntent?.wantsPlay && !wallpaperPreviewIntent.failed &&
    wallpaperPreviewIntent.selectionId===previewItem.id && !wallpaperPreviewLease) beginWallpaperPreview(previewItem);
  if (visible) preloadWallpaperAssets();
}
function releaseHiddenPageResources() {
  // Hidden manager pages do not need decoded hero images. Browser disk cache
  // keeps the next restore fast while releasing the JS-owned Image references.
  wallpaperPreloader.setVisible(false);
  if(rememberedHomeView&&!content.contains(rememberedHomeView.root))rememberedHomeView=null;
}
function stopWallpaperPreview() {
  const leased=wallpaperPreviewLease!==null;
  wallpaperPreviewLease=null;
  wallpaperPreview.stop();
  if (leased) bridge.wallpaper("endPreview");
}
function failWallpaperPreview(text) {
  if (wallpaperPreviewIntent) wallpaperPreviewIntent.failed=true;
  stopWallpaperPreview();
  showNotice(text);
}
function beginWallpaperPreview(item) {
  wallpaperPreviewLease={selectionId:item.id,revision:state.wallpaper.revision,started:false,
    retryAttempted:false,failedUrls:new Set(),assetSource:"",mediaUrl:""};
  if (!bridge.wallpaper("preview",{id:item.libraryItem?.id || item.id}))
    failWallpaperPreview(t("宿主未连接，无法播放预览","Host disconnected. Preview playback is unavailable."));
}
function wallpaperPreviewSurface() {
  return {
    nativeVisible:state.visible,
    documentVisible:document.visibilityState==="visible",
    view:state.view,
    id:selectedWallpaper(state)?.id || "",
  };
}
function handleWallpaperPreviewFailure(lease,media,source,failedUrl) {
  if (wallpaperPreviewLease!==lease) return;
  const failed=failedUrl || lease.mediaUrl;
  if (failed && !lease.failedUrls.has(failed)) {
    lease.failedUrls.add(failed);
    rememberWallpaperAssetFailure(source,failed);
  }
  const retry=wallpaperAssetPreferredUrl(source);
  if (!lease.retryAttempted && retry && retry!==failed) {
    lease.retryAttempted=true;
    lease.mediaUrl=retry;
    void playWallpaperPreviewAttempt(lease,media,source,retry);
    return;
  }
  failWallpaperPreview(t("预览播放失败，请检查网络或媒体文件","Preview playback failed. Check the network or media file."));
}
function playWallpaperPreviewAttempt(lease,media,source,url) {
  if (wallpaperPreviewLease!==lease) return;
  lease.assetSource=source;
  lease.mediaUrl=url;
  void wallpaperPreview.play({...media,url,assetSource:source},wallpaperPreviewSurface(),
    {reportError:false}).then(playing=>{
      if (wallpaperPreviewLease!==lease || lease.mediaUrl!==url) return;
      if (playing) rememberWallpaperAssetSuccess(source,url);
      else handleWallpaperPreviewFailure(lease,media,source,url);
    });
}
function continueWallpaperPreview() {
  const lease=wallpaperPreviewLease;
  if (!lease || state.wallpaper.revision<=lease.revision) return;
  const item=selectedWallpaper(state);
  if (!item || item.missing) {stopWallpaperPreview();return;}
  if(lease.started){
    // A refreshed catalog can replace an old full-size URL with a short clip;
    // a finished download can replace it with local media. Keep playback intent.
    const source=item.libraryItem&&!item.libraryItem.missing?item.libraryItem.url:item.url;
    if(source&&source!==lease.assetSource){
      stopWallpaperPreview();beginWallpaperPreview(item);
    }
    return;
  }
  if (state.wallpaper.error) {
    failWallpaperPreview(wallpaperNotice(state) || t("壁纸预览暂时不可用，请重试","Wallpaper preview is temporarily unavailable. Please try again."));
    return;
  }
  const media=item.libraryItem && !item.libraryItem.missing ? {...item,url:item.libraryItem.url} : item;
  if (!media.url) return;
  const source=media.url,candidate=wallpaperAssetPreferredUrl(source);
  if (!candidate) {
    failWallpaperPreview(t("预览播放失败，请检查网络或媒体文件","Preview playback failed. Check the network or media file."));
    return;
  }
  lease.started=true;
  playWallpaperPreviewAttempt(lease,media,source,candidate);
}
function ensureWallpaperCatalog() {
  if (!["home","wallpaperOfficial","wallpaperDetail","search","music"].includes(state.view) || state.wallpaperCatalogRequested ||
    ["loading","saving","unavailable"].includes(state.wallpaperStatus) || state.wallpaper.catalogStatus==="loading") return;
  state=reduce(state,{type:"wallpaper-catalog-requested"});
  if (state.wallpaper.catalogStatus==="idle" || state.wallpaper.catalogStatus==="failed") requestWallpaper("refresh");
  else if (state.wallpaper.catalogError==="WALLPAPER_CATALOG_CACHED") requestWallpaper("refreshVideos");
}
function syncWallpaperStats() {
  const id=state.view==="wallpaperDetail" ? selectedWallpaper(state)?.officialId || "" : "";
  if(id===wallpaperStatsId)return;
  wallpaperStatsId=id;
  state=reduce(state,{type:"wallpaper-engagement-reset"});
  bridge.wallpaper(id ? "stats" : "endStats",id ? {id} : {});
}
function requestWallpaper(action,fields={}) {
  if (state.wallpaperStatus==="saving" && !["cancel","stopAll"].includes(action)) return false;
  if (bridge.wallpaper(action,fields)) {
    dispatch({type:"request",scope:"wallpaper",key:action});
    return true;
  }
  dispatch({type:"unavailable",scope:"wallpaper"});
  return false;
}
function setWallpaperPanel(panel,{restoreFocus=false}={}) {
  const previous=state.wallpaperPanel;
  dispatch({type:"wallpaper-panel",panel});
  if (panel) {
    const overlay=content.querySelector(`[data-wallpaper-overlay="${panel}"]`);
    (panel==="targets" ? overlay?.querySelector("button:not(:disabled)") : overlay)?.focus({preventScroll:true});
  } else if (restoreFocus && previous) {
    content.querySelector(`[data-wallpaper-panel="${previous}"]`)?.focus({preventScroll:true});
  }
}
function closeWallpaperSelectMenus() {
  content.querySelectorAll(".wallpaper-select-menu:not([hidden])").forEach(menu => {
    menu.hidden = true;
    menu.closest(".wallpaper-select")?.querySelector(".wallpaper-select-trigger")?.setAttribute("aria-expanded","false");
  });
}
function wallpaperAction(button) {
  const action=button.dataset.wallpaperAction;
  if (action==="preview") {
    if (wallpaperPreview.playing || wallpaperPreviewLease) {
      if (wallpaperPreviewIntent) wallpaperPreviewIntent.wantsPlay=false;
      stopWallpaperPreview();
    }
    else {
      const item=selectedWallpaper(state);
      if (!item) return;
      wallpaperPreviewIntent={selectionId:item.id,wantsPlay:true,failed:false};
      updateVisibility();
    }
  } else if (action==="remove") {
    if (wallpaperPreviewIntent) wallpaperPreviewIntent.wantsPlay=false;
    stopWallpaperPreview();
    wallpaperPendingRemove={id:button.dataset.wallpaperId,revision:state.wallpaper.revision,
      selection:{...state.wallpaperSelection}};
    if (!requestWallpaper("remove",{id:button.dataset.wallpaperId})) wallpaperPendingRemove=null;
  } else if (action==="download") requestWallpaper(action,{id:button.dataset.wallpaperId});
  else if (action==="like") {
    const item=selectedWallpaper(state);
    if (!canLikeWallpaper(state,item) || button.dataset.wallpaperId!==item.officialId)return;
    if (bridge.wallpaper("like",{id:item.officialId,value:!selectedWallpaperEngagement(state,item).liked}))
      dispatch({type:"wallpaper-like-request",id:item.officialId});
    else dispatch({type:"unavailable",scope:"wallpaper"});
  }
  else if (action==="apply" || action==="applyAll") {
    state=reduce(state,{type:"wallpaper-apply-target",target:action==="applyAll"?"all":"display"});
    if (action==="apply") state=reduce(state,{type:"wallpaper-display",display:button.dataset.wallpaperDisplay});
    setWallpaperPanel(null,{restoreFocus:true});
    requestWallpaper(action,{id:button.dataset.wallpaperId,
      ...(action==="apply"?{display:state.wallpaperDisplay}:{})});
  }
  else if (["pause","resume","stop"].includes(action)) {
    setWallpaperPanel(null,{restoreFocus:true});
    requestWallpaper(action,{display:button.dataset.wallpaperDisplay || state.wallpaperDisplay});
  }
  else if (action==="pauseFullscreen") requestWallpaper(action,{value:!state.wallpaper.pauseFullscreen});
  else if (["refresh","import","stopAll","cancel"].includes(action)) requestWallpaper(action);
}
function request(scope, key, ...values) {
  if ((scope === 'clock' ? state.status : state[`${scope}Status`]) === 'saving') return;
  if (['taskbar','minimize','radial','dock','dynamicIsland'].includes(scope) && state[`${scope}Status`]==='loading') return;
  if (bridge.send(scope, key, ...values))
    dispatch({ type: "request", scope, key, value:values[0] });
  else dispatch({ type: "unavailable", scope });
}
content.addEventListener("click", (event) => {
  const button = event.target.closest("button");
  if (!button || button.disabled) return;
  if (button.getAttribute('aria-disabled')==='true') {
    // 被 aria-disabled 的模块安装按钮点不动是因为已有安装在进行；
    // 直接 return 会让提示形同虚设，用户不知道为什么不响应。
    if (button.dataset.whInstall !== undefined && windhawkState.installTarget) {
      showNotice(t('请等待当前模块安装完成', 'Another install is still running'));
    }
    return;
  }
  notices.dismiss();
  if (button.closest("[data-music-root]")) return;
  if (button.dataset.wallpaperSelectTrigger) {
    const selectRoot=button.closest("[data-wallpaper-select]");
    const menu=selectRoot?.querySelector(".wallpaper-select-menu");
    const open=!!menu && !menu.hidden;
    closeWallpaperSelectMenus();
    if (menu) {
      menu.hidden=open;
      button.setAttribute("aria-expanded",String(!open));
    }
  } else if (button.dataset.wallpaperOption) {
    const selectRoot=button.closest("[data-wallpaper-select]");
    const select=selectRoot?.querySelector(".wallpaper-select-native");
    if (select && !select.disabled) {
      select.value=button.dataset.value;
      select.dispatchEvent(new Event("change",{bubbles:true}));
    }
    closeWallpaperSelectMenus();
  } else if (button.dataset.wallpaperPanel) {
    setWallpaperPanel(state.wallpaperPanel===button.dataset.wallpaperPanel?null:button.dataset.wallpaperPanel,
      {restoreFocus:true});
  } else if (button.dataset.wallpaperAction) {
    wallpaperAction(button);
  } else if (button.dataset.wallpaperPage !== undefined) {
    dispatch({type:"wallpaper-page",page:Number(button.dataset.wallpaperPage)});
  } else if (button.dataset.wallpaperId && button.dataset.wallpaperSource) {
    state=reduce(state,{type:"wallpaper-select",source:button.dataset.wallpaperSource,id:button.dataset.wallpaperId});
    dispatch({type:"navigate",view:"wallpaperDetail"});
  } else if (button.dataset.view) {
    tab = button.dataset.view === "todayTodo" ? "todo" : button.dataset.view === "dock" ? "dock" : "settings";
    dispatch({ type: "navigate", view: button.dataset.view });
  } else if (button.dataset.action === "back") {
    tab = "settings";
    dispatch({ type: "back" });
  } else if (button.dataset.slide)
    dispatch({
      type: "carousel",
      delta: Number(button.dataset.slide),
      count: wallpaperHomeItems(state).length,
    });
  else if (button.dataset.dot !== undefined)
    dispatch({
      type: "carousel",
      delta: Number(button.dataset.dot) - state.slide,
      count: wallpaperHomeItems(state).length,
    });
  else if (button.dataset.whToggle !== undefined) {
    const id = button.dataset.whToggle;
    const next = button.dataset.enabled !== '1';
    windhawkToggleLocal(id, next);
    requestWindhawk('toggle', id, {enabled: next});
    setTimeout(() => requestWindhawk('list'), 700);
  }
  else if (button.dataset.whOpen !== undefined) windhawkOpen(button.dataset.whOpen);
  else if (button.dataset.whBack !== undefined) windhawkBack();
  else if (button.dataset.whFilter !== undefined) {
    windhawkState.filter = button.dataset.whFilter; render();
  }
  else if (button.dataset.whTabPage !== undefined) {
    windhawkState.page = button.dataset.whTabPage;
    if(windhawkState.page==='store'&&windhawkState.store.status==='idle')requestWindhawk('repo');
    render();
  }
  else if (button.dataset.whTab !== undefined) {
    windhawkState.tab = button.dataset.whTab;
    if(button.dataset.whTab==='changelog'&&windhawkState.versionsStatus==='idle'){
      windhawkState.versionsStatus='loading';requestWindhawk('versions',windhawkState.current);
    }
    if(button.dataset.whTab==='code'&&windhawkState.sourceStatus==='idle'){
      windhawkState.sourceStatus='loading';requestWindhawk('source',windhawkState.current);
    }
    render();
  }
  else if (button.dataset.whRetry !== undefined) {
    const id = windhawkState.current;
    if (id) {
      windhawkState.detail = null;
      windhawkState.detailStatus = 'idle';
      windhawkState.detailError = '';
      render();  // render() 会发起一次 show；这里不再重复请求。
    }
  }
  else if (button.dataset.whInstall !== undefined) {
    // 同一时刻只允许一个安装/更新在跑，否则进度会写到别人的行上。
    if (windhawkState.installTarget) {
      showNotice(t('请等待当前模块安装完成', 'Another install is still running'));
      return;
    }
    const raw = button.dataset.whInstall;
    windhawkState.installTarget = whBaseId(raw);
    windhawkState.installPhase = 'download';
    windhawkState.installPercent = -1;
    whAnnouncedStep = -1;
    whArmInstallTimeout(windhawkState.installTarget);
    requestWindhawk('install', raw);
    render();
  }
  else if (button.dataset.whUpdate !== undefined) {
    if (windhawkState.installTarget) {
      showNotice(t('请等待当前模块安装完成', 'Another install is still running'));
      return;
    }
    windhawkState.installTarget = whBaseId(button.dataset.whUpdate);
    windhawkState.installPhase = 'download';
    windhawkState.installPercent = -1;
    whAnnouncedStep = -1;
    whArmInstallTimeout(windhawkState.installTarget);
    requestWindhawk('update', button.dataset.whUpdate);
    render();
  }
  else if (button.dataset.whMoreBtn !== undefined) {
    // 键盘/点击「加载更多」，和滚到底走同一套 limit 逻辑；首页只重画商城块，别丢焦点。
    const shown = Number(button.dataset.shown || 0);
    if (shown > 0) {
      windhawkState.store.limit = Math.max(shown, windhawkState.store.limit || shown) + 30;
      if (state.view === 'home') filterHomeStore(windhawkState.store.query || '');
      else render();
    }
  }
  else if (button.dataset.whStoreFilter !== undefined) {
    windhawkState.store.filter = button.dataset.whStoreFilter;
    windhawkState.store.limit = 24;
    render();
  }
  else if (button.dataset.whSave !== undefined) windhawkSaveSettings();
  else if (button.dataset.whSaveJson !== undefined) windhawkSaveJson();
  else if (button.dataset.whSaveAdvanced !== undefined) windhawkSaveAdvanced();
  else if (button.dataset.whMode !== undefined) {
    windhawkState.settingsMode = button.dataset.whMode; windhawkState.saveError=''; render();
  }
  else if (button.dataset.whResetAll !== undefined) windhawkResetAll();
  else if (button.dataset.whReset !== undefined) windhawkResetField(button.dataset.whReset);
  else if (button.dataset.whArrayAdd !== undefined) windhawkArrayAdd(button.dataset.whArrayAdd);
  else if (button.dataset.whArrayRemove !== undefined)
    windhawkArrayRemove(button.dataset.whArrayRemove, Number(button.dataset.whArrayIndex));
  else if (button.dataset.whBool !== undefined) windhawkToggleField(button.dataset.whBool);
  else if (button.dataset.whAdvancedBool !== undefined)
    windhawkToggleAdvanced(button.dataset.whAdvancedBool);
  else if (button.dataset.whMcpProbe !== undefined) {
    windhawkState.mcp = {...windhawkState.mcp, status:'probing'};
    requestWindhawk('mcpProbe'); render();
  }
  else if (button.dataset.whCopyMcp !== undefined)
    requestWindhawk('copy', '', {text: windhawkMcpConfigText()});
  else if (button.dataset.whCopy !== undefined) {
    button.textContent = t('正在读取…','Reading…');
    requestWindhawk('source', windhawkState.current);
  }
  else if (button.dataset.aiBase) {
    // 预设只填地址和模型，Key 仍然要用户自己贴，不覆盖已填的。
    windhawkState.ai.base = button.dataset.aiBase;
    windhawkState.ai.model = button.dataset.aiModel || '';
    windhawkState.ai.status = 'idle';
    windhawkState.ai.detail = '';
    render();
  }
  else if (button.dataset.aiSave !== undefined) {
    saveAiConfig();
    windhawkState.ai.notice = t('已保存', 'Saved');
    render();
  }
  else if (button.dataset.aiTest !== undefined) aiTestConnection();
  else if (button.dataset.aiBatch !== undefined) aiBatchLocalize();
  else if (button.dataset.whLocalize !== undefined)
    windhawkLocalize(button.dataset.whLocalize);
  else if (button.dataset.whCard !== undefined && !button.closest('.WhCardActions'))
    windhawkOpen(button.dataset.whCard);
  else if (button.dataset.open) {
    const id = button.dataset.open;
    if(id==="music")openMusicDesktopSettings();
    else if(id==="notes"){if(!bridge.notes("openWindow"))showNotice(t("便签暂不可用","Notes are unavailable"));}
    else if (["widgets", "windhawk", "clock", "calendar", "performance", "pomodoro", "countdown", "moments", "spectrum", "almanac", "todayTodo", "weather","organizer","icons","taskbar","minimize","radial","dock","dynamicIsland"].includes(id)) {
      if(id==="dynamicIsland")tab="home";
      else if(id==="todayTodo")tab="todo";
      else if(id==="dock")tab="dock";
      else tab="settings";
      dispatch({ type: "navigate", view: id });
    }
    else {
      unavailableTitle =
        [...modules, ...widgets].find((i) => i.id === id)?.title || "此功能";
      dispatch({ type: "navigate", view: "unavailable" });
    }
  } else if (button.dataset.action === "notes-toggle") {
    if (!state.notes.pending && bridge.notes("setActive", {value:!state.notes.enabled})) {
      state = {...state, notes:{...state.notes, pending:true}};
      syncNotesControls();
    }
  } else if(button.dataset.islandStyleWidget){
    if(islandStyleWidgets.includes(button.dataset.islandStyleWidget)){
      state={...state,islandStyleWidget:button.dataset.islandStyleWidget};syncIslandControls(content,state);
    }
  } else if(button.dataset.islandClockStyle){
    const style=button.dataset.islandClockStyle;
    if(['simple','progress','digital','date','flip','pixel'].includes(style)&&style!==(state.dynamicIsland.clockStyle??'simple'))request('dynamicIsland','clockStyle',style);
  } else if(button.dataset.islandCalendarStyle){
    const style=button.dataset.islandCalendarStyle;
    if(['default','chinese-almanac'].includes(style)&&style!==(state.dynamicIsland.calendarStyle??'default'))request('dynamicIsland','calendarStyle',style);
  } else if(button.dataset.islandCountdownStyle){
    const style=button.dataset.islandCountdownStyle;
    if(['standard','violet'].includes(style)&&style!==(state.dynamicIsland.countdownStyle??'standard'))request('dynamicIsland','countdownStyle',style);
  } else if (button.dataset.islandPreference) {
    const key=button.dataset.islandPreference;
    if(['material','size','animationSpeed','bounce'].includes(key)&&state.dynamicIsland[key]!==button.dataset.value)request('dynamicIsland',key,button.dataset.value);
  } else if (button.dataset.islandScreen!==undefined) {
    const screen=Number(button.dataset.islandScreen);
    if(Number.isInteger(screen)&&screen>=0&&screen<=64&&screen!==state.dynamicIsland.screen)request('dynamicIsland','screen',screen);
  } else if (button.dataset.islandExpansion) {
    const mode=button.dataset.islandExpansion;
    if(['click','hover'].includes(mode)&&state.dynamicIsland.hover!==(mode==='hover'))request('dynamicIsland','hover',mode==='hover');
  } else if (button.matches('button[data-island-shape]')) {
    if(button.dataset.islandShape!==state.dynamicIsland.shape)request('dynamicIsland','shape',button.dataset.islandShape);
  } else if (button.dataset.dockScreen!==undefined) {
    const screen=Number(button.dataset.dockScreen);
    if(Number.isInteger(screen)&&screen>=0&&screen<=state.dock.screenCount&&screen!==state.dock.screen)request('dock','screen',screen);
  } else if (button.dataset.dockRunningPreview!==undefined) {
    const preview=button.dataset.dockRunningPreview==='true';
    if(state.dock.showRunning&&preview!==state.dock.runningPreview)request('dock','runningPreview',preview);
  } else if (button.dataset.dockSummonMode) {
    const mode=button.dataset.dockSummonMode;
    if(state.dock.summonEnabled&&mode!==state.dock.summonMode)request('dock','summonMode',mode);
  } else if (button.dataset.dockMaterial) {
    if(button.dataset.dockMaterial!==state.dock.material)request('dock','material',button.dataset.dockMaterial);
  } else if (button.dataset.dockPosition) {
    if(button.dataset.dockPosition!==state.dock.positionMode)request('dock','positionMode',button.dataset.dockPosition);
  } else if (button.dataset.taskbarLocation) {
    const location=button.dataset.taskbarLocation;
    if(['top','left','right','bottom'].includes(location)&&location!==(state.taskbar?.location??'bottom'))request('taskbar','location',location);
  } else if (componentCommands.action(button.dataset.action)) return;
  else if (button.dataset.action === "music-toggle")
    ensureMusicDesktopController().then(controller=>{
      controller.setEnabled(!musicDesktopState.enabled);
    });
  else if (button.dataset.action === "clear") {
    const input = button.closest("form").querySelector("input");
    input.value = "";
    input.focus();
    button.hidden = true;
    // 只清 DOM 不清 state 的话，下一次 render 会拿旧关键词把输入框和过滤结果一起复活。
    if (state.view === "home") filterHomeStore("");
    if (["wallpaperLocal","wallpaperOfficial"].includes(state.view)) {
      dispatch({type:"wallpaper-filter",query:""});
      content.querySelector(".SearchInput")?.focus();
    }
  } else if (button.dataset.tab) {
    tab = button.dataset.tab;
    render();
    if(state.view==='dynamicIsland'&&tab==='notifications')sendIslandNotificationCommand({version:1,scope:'island-notifications',action:'snapshot'});
  }
});
content.addEventListener("pointerdown", (event) => {
  if (event.button !== 0 || !isWindowDragTarget(event.target)) return;
  if (bridge.send("window", "drag")) event.preventDefault();
}, true);
document.addEventListener("click",event=>{
  if (!event.target.closest("[data-wallpaper-select]")) closeWallpaperSelectMenus();
});
document.addEventListener("click",event=>{
  const panel=state.wallpaperPanel;
  if (!panel || state.view!=="wallpaperDetail" ||
    event.target.closest("[data-wallpaper-panel], [data-wallpaper-overlay]")) return;
  setWallpaperPanel(null,{restoreFocus:true});
});
document.addEventListener("keydown",event=>{
  if(state.view==='music'&&event.key==='Escape'&&!event.defaultPrevented&&!event.repeat&&
    !document.querySelector('dialog[open]')&&exitMusicFullscreen()){
    event.preventDefault();
    return;
  }
  if (state.view!=="wallpaperDetail" || !state.wallpaperPanel) return;
  if (event.key==="Escape") {
    event.preventDefault();
    setWallpaperPanel(null,{restoreFocus:true});
  } else if (state.wallpaperPanel==="targets" && ["ArrowDown","ArrowUp","Home","End"].includes(event.key)) {
    const buttons=[...content.querySelectorAll("#wallpaper-target-menu button:not(:disabled)")];
    if (!buttons.length) return;
    event.preventDefault();
    const current=buttons.indexOf(document.activeElement);
    const index=event.key==="Home"?0:event.key==="End"?buttons.length-1:
      (current+(event.key==="ArrowDown"?1:-1)+buttons.length)%buttons.length;
    buttons[index].focus();
  }
});
content.addEventListener("input", (event) => {
  if (state.view === 'home' && event.target.matches('.ModuleSearch input')) {
    // 这条路径只重画商城块，清空按钮的显隐得自己跟上（通用分支不会走到）。
    const clearBtn = event.target.closest('form')?.querySelector('.SearchClear');
    if (clearBtn) clearBtn.hidden = !event.target.value;
    scheduleHomeFilter(event.target.value);
    return;
  }
  if (event.target.closest?.('[data-wh-search]')) {
    windhawkState.query = event.target.value;
    whRerender('[data-wh-search] input', event.target.selectionStart);
    return;
  }
  if (event.target.closest?.('[data-wh-store-search]')) {
    windhawkState.store.query = event.target.value;
    whRerender('[data-wh-store-search] input', event.target.selectionStart);
    return;
  }
  if (event.target.dataset?.whInput !== undefined) {
    if (!windhawkState.draft) return;
    const type = event.target.dataset.whType;
    const raw = event.target.value;
    const value = type === 'number' ? (raw === '' ? 0 : Number(raw)) : raw;
    whWrite(windhawkState.draft, event.target.dataset.whInput, value);
    windhawkMarkDirty();
    return;
  }
  if (event.target.dataset?.whJson !== undefined) {
    try {
      const parsed = JSON.parse(event.target.value);
      if (parsed && typeof parsed === 'object' && !Array.isArray(parsed)) {
        windhawkState.draft = parsed;
        windhawkState.saveError = '';
        windhawkMarkDirty();
      }
    } catch { /* 用户还在输入，等保存时报错 */ }
    return;
  }
  if (event.target.dataset?.whAdvanced !== undefined) return;
  if (event.target.dataset?.aiField !== undefined) {
    windhawkState.ai[event.target.dataset.aiField] = event.target.value;
    return;
  }

  if(event.target.matches('[data-island-hover-delay]')){
    if(event.target.disabled||event.target.getAttribute('aria-disabled')==='true')syncIslandControls(content,state);
    else previewIslandHoverDelay(event.target,event.target.valueAsNumber);
    return;
  }
  if(componentCommands.input(event.target))return;
  if (event.target.matches(".SearchInput"))
    event.target.closest("form").querySelector(".SearchClear").hidden =
      !event.target.value;
});
content.addEventListener("submit", (event) => {
  if (!event.target.matches(".ModuleSearch")) return;
  event.preventDefault();
  const query = event.target.querySelector("input").value.trim();
  // 首页的搜索框直接筛下面的商城列表，不再跳到全局搜索页。
  if (state.view === "home") { filterHomeStore(event.target.querySelector("input").value); return; }
  if (["wallpaperLocal","wallpaperOfficial"].includes(state.view)) dispatch({type:"wallpaper-filter",query});
  else if (query) dispatch({ type: "navigate", view: "search", query });
});
content.addEventListener("change", (event) => {
  if (event.target.dataset?.whStoreSort !== undefined) {
    windhawkState.store.sort = event.target.value;
    windhawkState.store.limit = 24;
    render();
    return;
  }
  if(event.target.id==='dock-edge'){
    const edge=event.target.value;
    if(event.target.disabled||!['top','bottom','left','right'].includes(edge)){syncDockControls(content,state);return;}
    if(edge!==(state.dock.edge??'bottom'))request('dock','edge',edge);
    return;
  }
  if(event.target.matches('[data-island-hover-delay]')){
    const slider=event.target,value=slider.valueAsNumber;
    if(slider.disabled||slider.getAttribute('aria-disabled')==='true'||!validIslandHoverDelay(value)){syncIslandControls(content,state);return;}
    if(value!==(state.dynamicIsland.hoverDelayMs??300)){
      slider.dataset.submitted=String(value);request('dynamicIsland','hoverDelayMs',value);
    }
    return;
  }
  if(componentCommands.change(event.target))return;
  if (event.target.id === "wallpaper-kind") {
    dispatch({type:"wallpaper-filter",kind:event.target.value});
  }
  if (event.target.id==="wallpaper-page-jump") {
    const value=event.target.valueAsNumber;
    if (Number.isInteger(value)) dispatch({type:"wallpaper-page",page:Math.min(Number(event.target.max),Math.max(1,value))});
  }
});
content.addEventListener("error",event=>{
  if (event.target.matches?.(".wallpaper-preview-video")) {
    const lease=wallpaperPreviewLease,item=selectedWallpaper(state);
    if (lease && item) {
      const media=item.libraryItem && !item.libraryItem.missing ? {...item,url:item.libraryItem.url} : item;
      handleWallpaperPreviewFailure(lease,media,lease.assetSource || media.url,
        lease.mediaUrl || event.target.currentSrc || event.target.src);
    } else failWallpaperPreview(t("预览播放失败，请检查网络或媒体文件","Preview playback failed. Check the network or media file."));
  }
},true);
// Scroll events do not bubble, so the store pager listens in capture phase.
content.addEventListener("scroll", storeGrow, true);
// Native <details> toggle events do not bubble; capture also covers new pages.
content.addEventListener(
  "toggle",
  (event) => {
    if (event.target.matches(".clock-preview-disclosure")) updateVisibility();
  },
  true,
);
document.addEventListener("visibilitychange", updateVisibility);
window.addEventListener("focus", dailyUpdateReminder.tryShow);

// ---- Windhawk engine (bundled windhawk-cli.exe) ---------------------------
// Every module page is rendered from CLI output; the page never guesses state.
// `installed` and `storeMods` are lookup maps so the detail page can join local
// state with repository metadata (rating, downloads, latest version).
// 商城/模块列表的滚动位置：按 view:page 分开保存，详情返回时还原来源页位置。
const whScrollPositions = new Map();
let whRenderedKey = '';
// 无障碍播报只在阶段切换/25% 整数档触发，避免每 1% 都念一次。
let whAnnouncedStep = -1;

// 安装超时兜底：后端（CLI）崩溃或被结束时不会发 `installed`，UI 会永久卡在
// 忙碌态且所有安装按钮失效，只能重开页面。这里 60 秒无果就复位。
const WH_INSTALL_TIMEOUT_MS = 60000;
let whInstallTimer = null;
function whArmInstallTimeout(targetId) {
  if (whInstallTimer) clearTimeout(whInstallTimer);
  whInstallTimer = setTimeout(() => {
    whInstallTimer = null;
    // 必须再校验一次：期间用户可能已经完成了这一步并发起了另一次安装。
    if (!windhawkState.installTarget || windhawkState.installTarget !== targetId) return;
    windhawkState.installTarget = null;
    windhawkState.installPhase = '';
    windhawkState.installPercent = -1;
    whAnnouncedStep = -1;
    showNotice(t('安装超时，请重试', 'Install timed out, please retry'));
    render();
  }, WH_INSTALL_TIMEOUT_MS);
}
function whClearInstallTimeout() {
  if (whInstallTimer) { clearTimeout(whInstallTimer); whInstallTimer = null; }
}

const windhawkState = {
  page: 'list',                 // list | detail | store | mcp
  tab: 'about',
  modsStatus: 'idle',
  mods: [],
  query: '',
  filter: 'all',
  current: null,
  detail: null,
  detailOrigin: '',
  detailStatus: 'idle',
  detailError: '',
  config: null,
  schema: [],
  values: null,
  defaults: null,
  draft: null,
  dirty: false,
  saveState: 'idle',
  saveError: '',
  settingsMode: 'form',
  versions: [],
  versionsStatus: 'idle',
  source: '',
  sourceStatus: 'idle',
  pending: 0,
  localizeState: 'idle',
  installed: new Map(),
  storeMods: new Map(),
  store: {status:'idle', mods:[], query:'', sort:'default', filter:'all', limit:24},
  mcp: {status:'idle', tools:[], error:''},
  ai: {base:'', key:'', model:'', status:'idle', error:'', detail:'', notice:''},
  aiPending: 0,
  aiBatch: '',
  cliPath: '',
  installTarget: null,
  installPhase: '',
  installPercent: -1,
  service: {status:'idle', running:true},
  localizeOnInstall: false
};

function requestWindhawk(action, id = '', payload = null) {
  if (bridge.windhawk(action, id, payload)) return;
  if (action === 'list') windhawkState.modsStatus = 'unavailable';
  if (action === 'repo') windhawkState.store = {...windhawkState.store, status:'unavailable'};
  if (action === 'show') windhawkState.detailStatus = 'unavailable';
  render();
}

// The CLI wraps every payload as {schemaVersion,success,data:{...}}, so unwrap once.
function windhawkPayload(message) {
  const raw = message?.data;
  if (!raw || typeof raw !== 'object') return null;
  return raw.data && typeof raw.data === 'object' ? raw.data : raw;
}

const whClone = (value) => {
  try { return value == null ? value : JSON.parse(JSON.stringify(value)); } catch { return value; }
};
const whPath = (text) => String(text || '').split('.').filter(part => part !== '');
const whRead = (root, path) => whPath(path).reduce((node, key) =>
  (node && typeof node === 'object' ? node[key] : undefined), root);
function whWrite(root, path, value) {
  const keys = whPath(path);
  if (!keys.length) return root;
  let node = root;
  for (let i = 0; i < keys.length - 1; i++) {
    const key = keys[i];
    if (!node[key] || typeof node[key] !== 'object') node[key] = /^\d+$/.test(keys[i + 1]) ? [] : {};
    node = node[key];
  }
  node[keys[keys.length - 1]] = value;
  return root;
}

// Re-render without dropping the caret: the same field keeps focus and offset.
function whRerender(focusSelector, caret) {
  const active = document.activeElement;
  const selector = focusSelector || (active?.dataset?.whInput ? `[data-wh-input="${active.dataset.whInput}"]` : null);
  const offset = caret ?? (active?.selectionStart ?? null);
  render();
  if (!selector) return;
  const next = content.querySelector(selector);
  if (!next) return;
  next.focus();
  if (offset != null && typeof next.setSelectionRange === 'function') {
    try { next.setSelectionRange(offset, offset); } catch { /* not a text field */ }
  }
}

// 从文件装的模块在 Windhawk 里 id 会多一个 local@ 前缀，但它和仓库里的是同一个
// 模块。对外比一律用去掉前缀的基础 id，否则商城永远显示「安装」。
function whBaseId(id) {
  return String(id || '').replace(/^local@/, '');
}

function windhawkIndexMods(mods) {
  const map = new Map();
  // 仓库 id 优先占位，local@ 只在没有同名条目时补位。
  for (const mod of mods) if (!String(mod.id).startsWith('local@')) map.set(mod.id, mod);
  for (const mod of mods) {
    map.set(mod.id, mod);
    if (!map.has(whBaseId(mod.id))) map.set(whBaseId(mod.id), mod);
  }
  windhawkState.installed = map;
}

function receiveWindhawk(message) {
  const payload = windhawkPayload(message);
  const onPage = state.view === 'windhawk';

  if (message.kind === 'mods') {
    if (message.status === 'ready' && Array.isArray(payload?.mods)) {
      windhawkState.modsStatus = 'ready';
      const mapped = payload.mods.map(mod => ({
        id: mod.id, name: mod.name, description: mod.description,
        enabled: !!mod.enabled, version: mod.version || mod.config?.version || '',
        updateAvailable: !!mod.updateAvailable, userRating: mod.userRating || 0,
        libraryFileName: mod.config?.libraryFileName || ''
      }));
      // 同一个模块可能同时存在仓库 id 和 local@ id，列表里只留一张卡。
      const byBase = new Map();
      for (const mod of mapped) {
        const base = whBaseId(mod.id);
        const prev = byBase.get(base);
        if (!prev) { byBase.set(base, mod); continue; }
        if (String(prev.id).startsWith('local@') && !String(mod.id).startsWith('local@'))
          byBase.set(base, mod);
      }
      windhawkState.mods = [...byBase.values()];
      windhawkIndexMods(mapped);
      // 安装完成的唯一信号是 kind==='installed'；更新场景目标本来就在已装列表里，
      // 拿「出现在已装列表」当完成信号会让进度条开场即消失。
    } else if (message.status === 'unavailable') {
      windhawkState.modsStatus = 'unavailable';
    }
    if (onPage || state.view === 'home') render();
    return;
  }

  if (message.kind === 'show') {
    if (message.id !== windhawkState.current) return;
    if (message.status !== 'ready' || !payload) {
      windhawkState.detail = null;
      windhawkState.detailStatus = 'unavailable';
      windhawkState.detailError = String(payload?.error || '');
      windhawkState.schema = [];
      windhawkState.config = {};
      windhawkState.draft = null;
      windhawkState.values = null;
      windhawkState.defaults = null;
      if (onPage) render();
      return;
    }
    windhawkState.detail = payload;
    windhawkState.detailStatus = 'ready';
    windhawkState.detailError = '';
    windhawkState.values = whClone(payload.settings || {});
    windhawkState.defaults = whClone(payload.defaults || {});
    windhawkState.draft = whClone(payload.settings || {});
    windhawkState.config = whClone(payload.config || {});
    windhawkState.schema = parseSettingsSchema(payload.settingsBlock || '');
    windhawkState.pending = Array.isArray(payload.pending) ? payload.pending.length : 0;
    windhawkState.dirty = false;
    windhawkState.saveState = 'idle';
    windhawkState.saveError = '';
    if (onPage) render();
    return;
  }

  if (message.kind === 'settingsSaved') {
    if (message.status === 'ready') {
      const stored = payload?.settings;
      if (stored && typeof stored === 'object') {
        windhawkState.draft = whClone(stored);
        windhawkState.values = whClone(stored);
      } else {
        windhawkState.values = whClone(windhawkState.draft);
      }
      windhawkState.dirty = false;
      windhawkState.saveState = 'saved';
      windhawkState.saveError = '';
    } else {
      windhawkState.saveState = 'idle';
      windhawkState.saveError = t('保存失败：设置值未通过模块校验。', 'Save failed: the values did not validate.');
    }
    if (onPage) render();
    return;
  }

  if (message.kind === 'advancedSaved') {
    if (message.status === 'ready') {
      windhawkState.saveState = 'saved';
      windhawkState.saveError = '';
      requestWindhawk('show', windhawkState.current);
    } else {
      windhawkState.saveError = t(`保存失败：字段 ${payload?.field || ''}`, `Save failed: ${payload?.field || ''}`);
      windhawkState.saveState = 'idle';
    }
    if (onPage) render();
    return;
  }

  if (message.kind === 'versions') {
    windhawkState.versionsStatus = message.status === 'ready' ? 'ready' : 'unavailable';
    windhawkState.versions = Array.isArray(payload?.versions) ? payload.versions.slice().reverse() : [];
    if (onPage) render();
    return;
  }

  if (message.kind === 'source') {
    windhawkState.sourceStatus = message.status === 'ready' ? 'ready' : 'unavailable';
    windhawkState.source = payload?.text || '';
    if (onPage) render();
    return;
  }

  if (message.kind === 'mcp') {
    windhawkState.mcp = {
      status: message.status === 'ready' ? 'ready' : message.status === 'probing' ? 'probing' : 'error',
      tools: Array.isArray(payload?.tools) ? payload.tools : [],
      error: payload?.error || ''
    };
    if (typeof payload?.cli === 'string' && payload.cli) windhawkState.cliPath = payload.cli;
    if (onPage) render();
    return;
  }

  if (message.kind === 'localized') {
    windhawkState.localizeState = message.status === 'ready' ? 'done' : 'idle';
    if (message.status === 'toolarge') {
      showNotice(t('该模块说明过长，已跳过自动汉化。', 'Readme too long for auto localization.'));
    }
    requestWindhawk('list');
    if (windhawkState.current) requestWindhawk('show', windhawkState.current);
    return;
  }

  if (message.kind === 'service') {
    const running = payload?.running !== false;
    const changed = windhawkState.service.status !== 'ready' || windhawkState.service.running !== running;
    windhawkState.service = {status: 'ready', running};
    if (changed && (onPage || state.view === 'home')) render();
    return;
  }

  if (message.kind === 'installed' || message.kind === 'removed') {
    if (message.kind === 'removed' && message.id === windhawkState.current) windhawkBack();
    if (message.kind === 'installed') {
      const failure = message.status === 'error'
        ? (payload?.message || t('未知错误', 'Unknown error')) : '';
      const finishedId = whBaseId(message.id || windhawkState.installTarget || '');
      whClearInstallTimeout();
      windhawkState.installTarget = null;
      windhawkState.installPhase = '';
      windhawkState.installPercent = -1;
      whAnnouncedStep = -1;
      if (failure) showNotice(t('安装失败：', 'Install failed: ') + failure);
      else if (finishedId && windhawkState.localizeOnInstall) windhawkLocalize(finishedId, true);
    }
    const refreshDetail = message.kind === 'installed' && !failure &&
      windhawkState.page === 'detail' && finishedId &&
      whBaseId(windhawkState.current) === finishedId;
    if (refreshDetail) {
      windhawkState.detail = null;
      windhawkState.detailStatus = 'loading';
    }
    requestWindhawk('list');
    if (refreshDetail) requestWindhawk('show', finishedId);
    render();
    return;
  }

  if (message.kind === 'working') {
    const phase = payload?.phase;
    if (phase === 'download' && typeof payload?.percent === 'number') {
      // 阶段是单调的：编译开始后再来的 download 进度不能把编译态打回去。
      if (windhawkState.installPhase === 'compile' || !windhawkState.installTarget) return;
      // 进度直接改样式，不整页重渲染，否则每 5% 闪一下。
      windhawkState.installPercent = payload.percent;
      const percent = payload.percent;
      const text = percent >= 0 ? t(`下载中 ${percent}%`, `Downloading ${percent}%`) : t('下载中…', 'Downloading…');
      const bar = content.querySelector('.WhProg > span');
      if (bar) {
        bar.style.width = (percent >= 0 ? percent : 35) + '%';
        const track = bar.parentElement;
        track.classList.toggle('is-indeterminate', percent < 0);
        track.setAttribute('aria-valuetext', text);
        if (percent >= 0) track.setAttribute('aria-valuenow', String(Math.round(percent)));
        else track.removeAttribute('aria-valuenow');
      }
      const label = content.querySelector('.WhPrimary.is-busy');
      if (label && percent >= 0) label.textContent = text;
      // 详情页的「更新到最新」是 WhGhost，同一份文案也要跟上进度。
      const heroBtn = content.querySelector('[data-wh-update].is-busy');
      if (heroBtn && percent >= 0) heroBtn.textContent = text;
      // 只按 25% 整数档播报，避免屏幕阅读器被每 1% 的更新刷屏。
      const step = percent >= 0 ? Math.floor(percent / 25) : -1;
      if (step !== whAnnouncedStep) {
        whAnnouncedStep = step;
        const live = content.querySelector('[data-wh-live]');
        if (live) live.textContent = text;
      }
      return;
    }
    if (phase === 'download' || phase === 'compile') {
      const late = phase === 'download' && windhawkState.installPhase === 'compile';
      if (late) return;
      windhawkState.installPhase = phase;
      windhawkState.installPercent = -1;
      whAnnouncedStep = -1;
      render();
    }
    return;
  }

  if (message.kind === 'llm') {
    if (message.status === 'working') return;
    const waiter = llmWaiter;
    if (!waiter) return;
    if (message.status === 'ready' && typeof payload?.content === 'string') waiter.resolve(payload.content);
    else waiter.reject(new Error(payload?.error || 'failed'));
    return;
  }

  if (message.kind === 'copied') {
    if (message.status === 'ready') showNotice(t('已复制到剪贴板', 'Copied to clipboard'));
    return;
  }

  if (message.kind === 'repo') {
    if (message.status === 'ready' && Array.isArray(payload?.mods)) {
      const index = new Map();
      for (const item of payload.mods) index.set(item.id, item);
      windhawkState.storeMods = index;
      windhawkState.store = {...windhawkState.store, status:'ready', mods: payload.mods};
    } else if (message.status === 'loading') {
      windhawkState.store = {...windhawkState.store, status:'loading'};
      setTimeout(() => {
        if (windhawkState.store.status === 'loading') requestWindhawk('repo');
      }, 5000);
    } else {
      windhawkState.store = {...windhawkState.store, status:'unavailable'};
    }
    if (onPage || state.view === 'home') render();
  }
}

// ---- Windhawk page actions ------------------------------------------------

// 首页搜索框就地过滤商城行，不重渲染，避免每敲一个字就丢焦点。
let homeFilterFrame = 0;
let homeFilterValue = '';
let homeFilterApplied = '';
// 连续输入合并到一帧里，一次渲染只做一次过滤。
function scheduleHomeFilter(raw) {
  homeFilterValue = raw;
  windhawkState.store.query = raw;
  if (homeFilterFrame) return;
  homeFilterFrame = requestAnimationFrame(() => {
    homeFilterFrame = 0;
    filterHomeStore(homeFilterValue);
  });
}
function filterHomeStore(raw, keepTop) {
  const needle = String(raw || "").trim();
  windhawkState.store.query = raw;
  // 关键词变了就从第一屏重来，否则会停在上一次滚到很深的页码上。
  if (needle !== homeFilterApplied) {
    homeFilterApplied = needle;
    windhawkState.store.limit = 24;
  }
  const host = content.querySelector('.WhEmbed');
  if (!host) return;
  const top = keepTop != null ? keepTop : host.scrollTop;
  // Re-render only the store block so the toolbar search box keeps focus and caret.
  const markup = windhawkStoreSection(windhawkState, {embedded: true});
  const holder = document.createElement('div');
  holder.innerHTML = markup;
  const next = holder.firstElementChild;
  if (!next) return;
  host.replaceWith(next);
  next.scrollTop = top;
  const rows = next.querySelectorAll('.WhStoreRow').length;
  const empty = next.querySelector('.WhEmpty');
  if (empty) empty.hidden = !needle || rows > 0;
}

// 滚到底自动追加一批。首页嵌入和商城页共用，靠 sentinel 上的 total/shown 判断还有没有。
function storeGrow(event) {
  const el = event.target;
  if (!el || el.nodeType !== 1 || !el.classList) return;
  const isEmbed = el.classList.contains('WhEmbed');
  const isStorePage = state.view === 'windhawk' && windhawkState.page === 'store'
    && el.classList.contains('WhShell');
  if (!isEmbed && !isStorePage) return;
  if (el.scrollHeight - el.scrollTop - el.clientHeight > 260) return;
  const more = el.querySelector('[data-wh-more]');
  if (!more) return;
  const total = Number(more.dataset.total || 0);
  const shown = Number(more.dataset.shown || 0);
  if (!total || shown >= total) return;
  if (windhawkState.store.growing) return;
  windhawkState.store.growing = true;
  windhawkState.store.limit = Math.max(shown, windhawkState.store.limit || shown) + 30;
  const top = el.scrollTop;
  if (isEmbed) filterHomeStore(windhawkState.store.query || '', top);
  else {
    render();
    const again = content.querySelector('.WhShell');
    if (again) again.scrollTop = top;
  }
  windhawkState.store.growing = false;
}

function windhawkToggleLocal(id, enabled) {
  const mod = windhawkState.mods.find(item => item.id === id);
  if (mod) mod.enabled = enabled;
  const installed = windhawkState.installed.get(id);
  if (installed) installed.enabled = enabled;
}

function windhawkOpen(id) {
  // 首页内嵌商城和独立商城都能打开详情，但必须先切到模块主视图；
  // 否则只改变 windhawkState.page，首页 render() 仍然绘制首页，看起来就是点不动。
  const origin = windhawkDetailOrigin(state.view, windhawkState.page);
  windhawkState.page = 'detail';
  windhawkState.current = id;
  windhawkState.detail = null;
  windhawkState.detailOrigin = origin;
  windhawkState.detailStatus = 'loading';
  windhawkState.detailError = '';
  windhawkState.config = null;
  windhawkState.tab = 'about';
  windhawkState.versions = [];
  windhawkState.versionsStatus = 'idle';
  windhawkState.source = '';
  windhawkState.sourceStatus = 'idle';
  windhawkState.saveError = '';
  windhawkState.settingsMode = 'form';
  if (origin === 'home') dispatch({type: 'navigate', view: 'windhawk'});
  else render();
  // detailStatus 已设为 loading，render() 不会重复发起 show 请求。
  requestWindhawk('show', id);
}

function windhawkBack() {
  const origin = windhawkState.detailOrigin || 'list';
  windhawkState.page = windhawkReturnPage(origin);
  windhawkState.current = null;
  windhawkState.detail = null;
  windhawkState.detailOrigin = '';
  windhawkState.detailStatus = 'idle';
  windhawkState.detailError = '';
  windhawkState.config = null;
  if (origin === 'home') dispatch({type: 'navigate', view: 'home'});
  else render();
}

function windhawkMarkDirty() {
  windhawkState.dirty = true;
  windhawkState.saveState = 'idle';
  const save = content.querySelector('[data-wh-save]');
  if (save) save.disabled = false;
}

function windhawkToggleField(path) {
  if (!windhawkState.draft) return;
  const current = whRead(windhawkState.draft, path);
  const on = current === true || current === 'true' || current === 1 || current === '1';
  whWrite(windhawkState.draft, path, on ? 0 : 1);
  windhawkMarkDirty();
  render();
}

function windhawkResetField(path) {
  if (!windhawkState.draft) return;
  const fallback = whRead(windhawkState.defaults, path);
  whWrite(windhawkState.draft, path, whClone(fallback));
  windhawkMarkDirty();
  render();
}

function windhawkResetAll() {
  if (!windhawkState.defaults) return;
  windhawkState.draft = whClone(windhawkState.defaults);
  windhawkMarkDirty();
  showNotice(t('已填入默认值，点保存后生效。', 'Defaults filled in; press Save to apply.'));
  render();
}

function windhawkArrayAdd(path) {
  if (!windhawkState.draft) return;
  const list = whRead(windhawkState.draft, path);
  const next = Array.isArray(list) ? list.slice() : [];
  next.push('');
  whWrite(windhawkState.draft, path, next);
  windhawkMarkDirty();
  render();
}

function windhawkArrayRemove(path, index) {
  if (!windhawkState.draft) return;
  const list = whRead(windhawkState.draft, path);
  if (!Array.isArray(list)) return;
  const next = list.slice();
  next.splice(index, 1);
  whWrite(windhawkState.draft, path, next);
  windhawkMarkDirty();
  render();
}

function windhawkToggleAdvanced(field) {
  const config = windhawkState.config || (windhawkState.config = {});
  config[field] = !config[field];
  render();
}

function windhawkSaveSettings() {
  if (!windhawkState.draft) return;
  windhawkState.saveState = 'saving';
  windhawkState.saveError = '';
  render();
  requestWindhawk('settingsSave', windhawkState.current, {settings: windhawkState.draft});
}

function windhawkSaveJson() {
  const area = content.querySelector('[data-wh-json]');
  if (!area) return;
  let parsed;
  try {
    parsed = JSON.parse(area.value);
  } catch (error) {
    windhawkState.saveError = t(`JSON 格式错误：${error.message}`, `Invalid JSON: ${error.message}`);
    render();
    return;
  }
  if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) {
    windhawkState.saveError = t('设置必须是一个 JSON 对象。', 'Settings must be a JSON object.');
    render();
    return;
  }
  windhawkState.draft = parsed;
  windhawkSaveSettings();
}

function windhawkSaveAdvanced() {
  const fields = {};
  content.querySelectorAll('[data-wh-advanced]').forEach(area => {
    const name = area.dataset.whAdvanced;
    fields[name] = area.value.split(/\r?\n/).map(line => line.trim()).filter(Boolean);
  });
  const config = windhawkState.config || {};
  for (const field of ['includeExcludeCustomOnly', 'patternsMatchCriticalSystemProcesses',
    'loggingEnabled', 'debugLoggingEnabled']) {
    if (field in config) fields[field] = !!config[field];
  }
  windhawkState.saveError = '';
  requestWindhawk('advancedSave', windhawkState.current, {fields});
  windhawkSaveSettingsHint();
}

function windhawkSaveSettingsHint() {
  windhawkState.saveState = 'saving';
  render();
}

function windhawkMcpConfigText() {
  const cli = windhawkState.cliPath || 'windhawk-cli.exe';
  return JSON.stringify({mcpServers: {windhawk: {command: cli, args: ['mcp', 'serve']}}}, null, 2);
}

// ---- AI 配置 --------------------------------------------------------------
// 配置只放本机 localStorage；真正的请求由宿主机转发，绕开 WebView 的 CORS。
const AI_STORAGE_KEY = 'lume.windhawk.ai';

function loadAiConfig() {
  try {
    const raw = globalThis.localStorage?.getItem(AI_STORAGE_KEY);
    if (!raw) return;
    const value = JSON.parse(raw);
    if (!value || typeof value !== 'object') return;
    for (const field of ['base', 'key', 'model']) {
      if (typeof value[field] === 'string') windhawkState.ai[field] = value[field];
    }
  } catch { /* 配置损坏就当没配 */ }
}

function saveAiConfig() {
  try {
    globalThis.localStorage?.setItem(AI_STORAGE_KEY, JSON.stringify({
      base: windhawkState.ai.base, key: windhawkState.ai.key, model: windhawkState.ai.model
    }));
  } catch { /* 无痕模式忽略 */ }
}

const aiReady = () => !!(windhawkState.ai.base && windhawkState.ai.key && windhawkState.ai.model);

// 一次只有一个在飞的请求，用完清空，避免回调串台。
let llmWaiter = null;

function llmChat(messages, timeoutMs = 120000) {
  return new Promise((resolve, reject) => {
    if (llmWaiter) { reject(new Error('busy')); return; }
    const timer = setTimeout(() => {
      if (llmWaiter) { llmWaiter = null; reject(new Error('timeout')); }
    }, timeoutMs);
    llmWaiter = {
      resolve: (value) => { clearTimeout(timer); llmWaiter = null; resolve(value); },
      reject: (error) => { clearTimeout(timer); llmWaiter = null; reject(error); }
    };
    if (!bridge.windhawk('llmChat', '', {
      base: windhawkState.ai.base, key: windhawkState.ai.key,
      model: windhawkState.ai.model, messages
    })) {
      clearTimeout(timer); llmWaiter = null; reject(new Error('unavailable'));
    }
  });
}

loadAiConfig();

function syncAiPending() {
  windhawkState.aiPending = windhawkState.mods.filter(mod =>
    !/[\u4e00-\u9fff]/.test(`${mod.name || ''}${mod.description || ''}`)).length;
}

async function aiTestConnection() {
  const ai = windhawkState.ai;
  ai.status = 'testing'; ai.error = ''; ai.detail = ''; ai.notice = '';
  if (state.view === 'windhawk') render();
  try {
    const content = await llmChat([{role: 'user', content: '回复两个字：可用'}], 45000);
    ai.status = 'ok';
    ai.notice = t(`连接成功：${String(content).trim().slice(0, 20)}`, `Connected: ${String(content).trim().slice(0, 20)}`);
  } catch (error) {
    ai.status = 'error';
    ai.error = t('连接失败', 'Connection failed');
    ai.detail = String(error?.message || error);
  }
  if (state.view === 'windhawk') render();
}

// ---- 自动汉化 ------------------------------------------------------------
// `mod localize` 报告还读起来像英文的项（pending），把译文写回源码后重编译。
// 译文来源：配了 AI 就用 AI，否则退回离线词表（windhawk-localize.js）。
async function windhawkLocalize(id, automatic = false) {
  if (!id || windhawkState.localizeState === 'running') return;
  windhawkState.localizeState = 'running';
  if (state.view === 'windhawk') render();

  const detail = windhawkState.detail;
  if (aiReady() && detail) {
    const messages = aiTranslateMessages(detail);
    if (!messages) { windhawkLocalizeDone(automatic, 'nothing'); return; }
    try {
      const content = await llmChat(messages);
      const translations = aiTranslationsFromReply(content, detail);
      if (!translations) { windhawkLocalizeDone(automatic, 'empty'); return; }
      requestWindhawk('localizeApply', id, {translations});
      return;
    } catch (error) {
      showNotice(t(`AI 翻译失败：${error?.message || error}`, `AI translation failed: ${error?.message || error}`));
      windhawkLocalizeDone(automatic, 'failed');
      return;
    }
  }

  const translations = whTranslate(detail, {automatic});
  if (!translations) { windhawkLocalizeDone(automatic, 'nothing'); return; }
  requestWindhawk('localizeApply', id, {translations});
}

function windhawkLocalizeDone(automatic, reason) {
  windhawkState.localizeState = 'idle';
  if (!automatic && reason === 'nothing') showNotice(t('没有可汉化的内容。', 'Nothing to localize.'));
  if (state.view === 'windhawk') render();
}

// 批量：只翻列表里能看到的名称与描述，不逐个拉源码，几十秒内能跑完。
async function aiBatchLocalize() {
  if (!aiReady() || windhawkState.aiBatch) return;
  const targets = windhawkState.mods.filter(mod =>
    !/[\u4e00-\u9fff]/.test(`${mod.name || ''}${mod.description || ''}`)).slice(0, 15);
  if (!targets.length) { windhawkState.aiBatch = t('没有需要汉化的模块', 'Nothing to localize'); render(); return; }
  for (let index = 0; index < targets.length; index++) {
    const mod = targets[index];
    windhawkState.aiBatch = t(`正在处理 ${index + 1}/${targets.length}：${mod.name || mod.id}`,
      `Working on ${index + 1}/${targets.length}: ${mod.name || mod.id}`);
    if (state.view === 'windhawk') render();
    const messages = aiTranslateMessages({metadata: {name: mod.name, description: mod.description}});
    if (!messages) continue;
    try {
      const content = await llmChat(messages, 90000);
      const translations = aiTranslationsFromReply(content, null);
      if (!translations) continue;
      delete translations.settings;
      bridge.windhawk('localizeApply', mod.id, {translations});
      await new Promise(resolve => setTimeout(resolve, 600));
    } catch { /* 跳过失败的，继续下一个 */ }
  }
  windhawkState.aiBatch = '';
  windhawkState.ai.status = 'ok';
  windhawkState.ai.notice = t('批量汉化完成', 'Batch finished');
  requestWindhawk('list');
  render();
}

const unsubscribe = bridge.subscribe((message) => {
  interactionMotion.capture();
  if(message.type==='island-tools-state') {
    state={...state,islandTools:message,islandToolsStatus:message.error?'error':'ready'};
    islandTools.receive(message);return;
  }
  if(message.type==='glass-settings-state'){glass.receive(message);return;}
  if(message.type==='dynamicIsland-preview')return;
  if(message.type==='todo-board-state'){todoBoards.receive(message);return;}
  if(message.type==='windhawk-state'){receiveWindhawk(message);return;}
  if (DIAGNOSTICS_ENABLED) {
  const previousEvents=new Set(diagnosticsRecorder.list().map(event=>
    `${event.type}|${event.firstAt}|${JSON.stringify(event.details)}`));
  const previousNativeEvents=new Set(diagnosticsRecorder.native().events.map(event=>
    `${event.module||''}|${event.kind}|${event.firstAt||event.at}|${event.error||''}|${event.expected||''}|${event.actual||''}`));
  diagnosticsRecorder.record(message);
  const newLocalIssue=diagnosticsRecorder.list().find(event=>{
    const key=`${event.type}|${event.firstAt}|${JSON.stringify(event.details)}`;
    return !previousEvents.has(key) &&
      (event.details?.error||event.details?.catalogError||event.details?.kind==='effect-mismatch');
  });
  const newNativeIssue=diagnosticsRecorder.native().events.find(event=>{
    if(event.kind!=='error'&&event.kind!=='effect-mismatch')return false;
    const key=`${event.module||''}|${event.kind}|${event.firstAt||event.at}|${event.error||''}|${event.expected||''}|${event.actual||''}`;
    return !previousNativeEvents.has(key);
  });
  let showedMismatchNotice=false;
  if(message.type==='diagnostics-state'||message.type?.endsWith('-state')) {
    const current=diagnosticsRecorder.mismatches();
    const currentKeys=new Set(current.map(item=>JSON.stringify([item.component,item.expected,item.actual])));
    const newlyDetected=[];
    for(const mismatch of current) {
      const key=JSON.stringify([mismatch.component,mismatch.expected,mismatch.actual]);
      if(!announcedDiagnosticMismatches.has(key)) {
        announcedDiagnosticFaults.add([mismatch.component,'effect-mismatch',mismatch.expected,mismatch.actual].join('|'));
        newlyDetected.push(mismatch);
      }
      announcedDiagnosticMismatches.add(key);
    }
    if(newlyDetected.length) {
      showedMismatchNotice=true;
      const mismatch=newlyDetected[0];
      const component=({dock:'Dock',taskbar:t('任务栏','Taskbar'),wallpaper:t('壁纸','Wallpaper')})[mismatch.component]||mismatch.component;
      showNotice(newlyDetected.length>1
        ? t(`诊断发现 ${newlyDetected.length} 个效果不一致，包括 ${component}（当前状态：${mismatch.actual}）`,
          `Diagnostics found ${newlyDetected.length} effect mismatches, including ${component} (observed: ${mismatch.actual}).`)
        : t(`诊断发现 ${component} 已启用，但当前状态与预期不符（${mismatch.actual}）`,
          `Diagnostics found ${component} enabled, but its observed state differs from the expected effect (${mismatch.actual}).`));
    }
    for(const key of [...announcedDiagnosticMismatches])if(!currentKeys.has(key))announcedDiagnosticMismatches.delete(key);
    for(const key of [...announcedDiagnosticFaults]) {
      const parts=key.split('|');
      if(parts[1]==='effect-mismatch'&&!currentKeys.has(JSON.stringify([parts[0],parts[2],parts[3]])))
        announcedDiagnosticFaults.delete(key);
    }
  }
  const issue=newLocalIssue ? {
    module:newLocalIssue.type.replace(/-state$/,''),kind:newLocalIssue.details?.kind||'error',
    expected:newLocalIssue.details?.expected||'',actual:newLocalIssue.details?.actual||'',
    error:newLocalIssue.details?.error||newLocalIssue.details?.catalogError||newLocalIssue.details?.status||'',
  } : newNativeIssue;
  const issueKey=issue?(issue.kind==='effect-mismatch'
    ? [issue.module||'',issue.kind||'',issue.expected||'',issue.actual||''].join('|')
    : [issue.module||'',issue.kind||'',issue.expected||'',issue.actual||'',issue.error||''].join('|')):'';
  if(issue&&!showedMismatchNotice&&!announcedDiagnosticFaults.has(issueKey)) {
    announcedDiagnosticFaults.add(issueKey);
    showNotice(t('Nova 发现组件运行异常，诊断记录已保存。打开“诊断与维护”查看详情。',
      'Nova detected a component fault and saved diagnostic details. Open Diagnostics & maintenance to review them.'));
  }
  if(message.type==='diagnostics-state'&&diagnosticsRecorder.native().events.length===0&&
      diagnosticsRecorder.native().mismatches.length===0)announcedDiagnosticFaults.clear();
  }
  if (message.type==="wallpaper-engagement-notice") {
    if (message.error === "WALLPAPER_DOWNLOAD_STATS_QUOTA") {
      notices.dismiss();
      modal.showQuota(state.wallpaperAccount.status === "signed-in");
    } else showNotice(wallpaperEngagementError(message.error));
    return;
  }
  if (message.type === "app-update-notice") {
    if (message.manual !== true) return;
    notices.dismiss();
    modal.showUpdateResult(message);
    return;
  }
  if (message.type==="account-state") {
    dispatch({type:"host",message});
    modal.syncAccount(state.wallpaperAccount.status === "signed-in");
  }
  if (message.type === "notes-state") {
    receiveNotes(message);
    return;
  }
  if (applicationSettings.handleMessage(message)) {
    if (message.type === "account-state") {
      titlebar.updateAccount(message);
    }
  } else if (message.type === "navigate") {
    if (message.page === "applicationSettings") {
      showApplicationSettings(message.section);
      return;
    }
    if(message.page==="music") {
      if(message.section==="desktop"){openMusicDesktopSettings();return;}
      dispatch({type:"navigate",view:"music"});
      return;
    }
    const isIsland=message.page==='dynamicIsland';
    const showIslandNotifications=isIsland&&message.section==='notifications';
    const showIslandStyle=isIsland&&message.section&&!showIslandNotifications;
    tab = isIsland ? (showIslandNotifications ? 'notifications' : 'home') : message.page==="todayTodo" ? "todo" : message.page==="dock" ? "dock" : "settings";
    if(showIslandStyle)state={...state,islandStyleWidget:message.section};
    if (state.view !== message.page) {
      state = {...state, view:message.page, history:["icons","taskbar","minimize","radial","dock","dynamicIsland"].includes(message.page)?["home","desktopBeauty"]:["home","desktopBeauty","widgets"]};
      state.musicReturn=null;
    }
    render();
    if(showIslandNotifications)sendIslandNotificationCommand({version:1,scope:'island-notifications',action:'snapshot'});
    if(showIslandStyle)content.querySelector('[data-island-styles]')?.scrollIntoView({block:'nearest'});
    if(message.page==='radial'&&message.section==='shortcut')radialShortcut.start({waitForState:true});
  } else if (message.type === "visibility") {
    state = reduce(state, { type: "host", message });
    updateVisibility();
    if (state.visible) dailyUpdateReminder.tryShow();
    if (!message.visible && state.visible === false &&
      state.visibilityGeneration === message.generation)
      visibilityCleanup.acknowledge(message.generation);
  } else dispatch({ type: "host", message });
});
window.addEventListener("beforeunload", () => {
  islandTools.dispose();glass.dispose();
  clearTimeout(islandNotificationTimeout);unmountIslandNotifications();
  interactionMotion.dispose();
  wallpaperPreloader.dispose();rememberedHomeView=null;
  unmountExpandedWidgets();
  todoBoards.dispose();
  notices.dispose();
  modal.dispose();
  wallpaperPreviewIntent=null;
  unmountWallpaperImages();
  unmountWallpaperDrop();
  unmountMusicDrop();
  closeMusicPage();
  musicDesktopController?.dispose();
  unmountSelect();
  unmountOrganizerTitleEditor();
  unmountChoice();
  unmountRanges();
  radialShortcut.dispose();
  clockTimer.dispose();
  carouselTimer.dispose();
  stopWallpaperPreview();
  if(wallpaperStatsId) {
    wallpaperStatsId="";
    bridge.wallpaper("endStats");
  }
  applicationSettings.dispose();
  titlebar.dispose();
  unsubscribe();
});
render();
initialized = true;
prepareInitialView(content).then(() => {
  if (!bridge.send("ready")) dispatch({ type: "unavailable", scope:"all" });
  else {
    dailyUpdateReminder.open();
    applicationSettings.requestSnapshot();
  }
}).catch(() => {
  // Keep the native startup deadline active; its visible error path handles
  // missing local assets instead of declaring an incomplete first page ready.
  showNotice(t("首页资源加载失败，请检查安装包内的界面资源。","Could not load home page resources. Check the UI resources in the installation package."));
});
