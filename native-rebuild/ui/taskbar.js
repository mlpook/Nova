import {toggle} from './dom.js';
import {settingsFrame,settingsGroup,settingsSelect,syncSettingsSelect,syncSettingsControlBusy,settingsReset} from './settings-frame.js';
import {taskbarDisplayedPreferences} from './state.js';
import {t} from './localization.js';

const errors=()=>({
  load:t('任务栏配置读取失败，尚未应用设置','Could not load taskbar settings. Settings have not been applied.'),
  save:t('任务栏设置保存失败，尚未确认应用结果','Could not save taskbar settings. Application is not confirmed.'),
  busy:t('任务栏服务正在处理其他请求，请稍后重试','The taskbar service is busy. Please try again later.'),
  unsupported:t('当前系统不支持此任务栏效果或位置','This system does not support this taskbar effect or position.'),
  'missing-payload':t('任务栏透明组件缺失，请检查安装文件','The taskbar transparency component is missing. Check the installation files.'),
  'payload-integrity':t('任务栏透明组件校验失败，请修复安装文件','Taskbar component verification failed. Repair the installation files.'),
  conflict:t('其他任务栏工具正在占用任务栏，请关闭冲突工具后重试','Another tool is controlling the taskbar. Close it and try again.'),
  discover:t('尚未找到 Windows 任务栏，正在等待桌面就绪','Windows taskbar not found. Waiting for the desktop.'),
  'read-appearance':t('无法读取任务栏原始外观，尚未应用透明效果','Could not read the original taskbar appearance. Transparency has not been applied.'),
  'apply-appearance':t('任务栏透明效果应用失败，请重试','Could not apply taskbar transparency. Please try again.'),
  'read-auto-hide':t('无法读取任务栏自动隐藏状态，请重试','Could not read the taskbar auto-hide state. Please try again.'),
  'apply-auto-hide':t('任务栏自动隐藏设置应用失败，请重试','Could not apply taskbar auto-hide. Please try again.'),
  'read-location':t('无法读取任务栏位置，请重试','Could not read the taskbar position. Please try again.'),
  'apply-location':t('任务栏位置应用失败，请重试','Could not apply the taskbar position. Please try again.'),
  'read-visibility':t('无法读取任务栏原始显示状态，尚未完全隐藏','Could not read the original taskbar visibility. Complete hiding has not been applied.'),
  'apply-visibility':t('任务栏完全隐藏失败，请重试','Could not completely hide the taskbar. Please try again.'),
  'core-start':t('任务栏透明服务启动失败，请检查安装文件','Could not start the taskbar transparency service. Check the installation files.'),
  'framework-install':t('任务栏所需的 Windows 框架安装失败，请重新启用功能；若仍失败，请导出问题反馈报告','Could not install the Windows frameworks required by the taskbar. Enable the feature again; if it still fails, export a diagnostic report.'),
  'core-exited':t('任务栏透明服务意外退出，效果尚未恢复','The taskbar transparency service exited unexpectedly. Appearance has not been restored.'),
  'core-access-denied':t('任务栏透明服务接入系统任务栏时被拒绝访问（0x80070005），已停止自动重试，请导出问题反馈报告','The taskbar transparency service was denied access to the Windows taskbar (0x80070005). Automatic retries have stopped. Export a diagnostic report.'),
  'core-restart-required':t('任务栏接入模块需要重新加载，已停止自动重试。请保存工作后重启 Windows，再启动当前版本的 Nova','The taskbar integration module must be reloaded. Automatic retries have stopped. Save your work and restart Windows, then start the current Nova version.'),
  'core-attach-timeout':t('任务栏接入系统 XAML 超时（0x80070102），已停止自动重试，请导出问题反馈报告','Connecting to the Windows taskbar XAML timed out (0x80070102). Automatic retries have stopped. Export a diagnostic report.'),
  'core-failure':t('任务栏透明服务运行失败，已停止自动重试；请重新启用功能后再试','The taskbar transparency service failed. Automatic retries have stopped; enable the feature again to retry.'),
  'core-effect-unconfirmed':t('任务栏服务正在运行，但尚未确认背景透明效果，请导出问题反馈报告','The taskbar service is running, but background transparency is not confirmed. Export a diagnostic report.'),
  'core-stop':t('任务栏透明服务尚未停止，请再次关闭功能重试','The taskbar transparency service has not stopped. Try disabling it again.'),
  cancelled:t('任务栏操作已取消，尚未确认应用结果','Taskbar operation cancelled. Application is not confirmed.'),
  recovery:t('原任务栏设置尚未完全恢复，请再次关闭功能重试','Original taskbar settings are not fully restored. Try disabling the feature again.'),
  watch:t('任务栏状态监听失败，请重新启用功能','Could not monitor taskbar state. Enable the feature again.'),
  'system-effects-disabled':t('当前运行模式未允许修改系统任务栏','The current mode does not allow changes to the system taskbar.'),
  runtime:t('任务栏服务启动失败，请重新启用功能','Could not start the taskbar service. Enable the feature again.'),
});
export function taskbarStatus(state) {
  if(state.taskbarStatus==='loading')return t('正在读取任务栏设置...','Loading taskbar settings...');
  if(state.taskbarStatus==='unavailable')return t('桌面宿主未连接，任务栏设置未应用','Desktop host disconnected. Taskbar settings have not been applied.');
  if(state.taskbarStatus==='saving')return '';
  const messages=errors();
  let message=messages[state.taskbarError] || '';
  const hiding=(state.taskbar.enabled && state.taskbar.autoHideTaskbar) || state.taskbar.autoHideDemand;
  const hideApplied=hiding && state.taskbar.hideApplied && state.taskbar.effectiveAutoHide;
  const hideMessage=state.taskbar.fullyHidden?t('任务栏完全隐藏已应用','Complete taskbar hiding is applied'):
    state.taskbar.autoHideDemand && !state.taskbar.autoHideTaskbar?t('Dock 请求的任务栏自动隐藏已应用','Taskbar auto-hide requested by Dock is applied'):
      t('任务栏自动隐藏已应用','Taskbar auto-hide is applied');
  if(!message && state.taskbarLoadStatus==='failed')message=messages.load;
  // "Not fully restored" only applies when the feature is off. While it is on,
  // show the actual apply failure, including failures awaiting explicit retry.
  if(state.taskbar.pendingRecovery && !state.taskbar.enabled) {
    const recovery=messages.recovery;
    return message && message!==recovery ? `${message}${t('；','; ')}${recovery}` : recovery;
  }
  if(message)return hideApplied?`${message}${t('；','; ')}${hideMessage}`:message;
  if(state.taskbar.enabled && !state.taskbar.running)return t('任务栏服务未运行，尚未应用设置，请重新启用','The taskbar service is not running. Settings have not been applied. Enable it again.');
  if(!state.taskbar.enabled && state.taskbar.running && !state.taskbar.autoHideDemand)return t('任务栏服务尚未停止，请再次关闭功能重试','The taskbar service has not stopped. Try disabling it again.');
  if(state.taskbar.enabled && state.taskbar.transparentTaskbar && state.taskbar.effectStatus!=='applied') {
    const transparent=state.taskbar.effectStatus==='failed'?t('任务栏背景透明效果应用失败，请导出问题反馈报告','Taskbar background transparency failed. Export a diagnostic report.'):
      t('任务栏服务正在运行，正在等待背景透明效果确认','The taskbar service is running. Waiting for background transparency confirmation.');
    return hideApplied?`${transparent}${t('；','; ')}${hideMessage}`:transparent;
  }
  // Windows cannot auto-hide a taskbar that sits on another edge, and the host
  // skips the request instead of failing it, so waiting for confirmation here
  // would never end. Say why instead of spinning forever.
  if(hiding && state.taskbar.enabled && state.taskbar.customLocation && state.taskbar.location!=='bottom')
    return t('当前位置 Windows 不支持自动隐藏，任务栏会一直显示','Windows cannot auto-hide a taskbar on this edge, so it stays visible.');
  if(hiding && !hideApplied)return t('正在等待任务栏隐藏效果确认','Waiting for taskbar hiding confirmation.');
  if(hideApplied && !state.taskbar.enabled)return hideMessage;
  if(state.taskbar.enabled && state.taskbar.customLocation && !state.taskbar.locationApplied)
    return t('正在等待任务栏位置生效确认','Waiting for the taskbar position to be confirmed.');
  if(state.taskbarStatus==='applied')return state.taskbar.enabled?t('任务栏设置已应用','Taskbar settings applied'):t('已关闭功能，原任务栏设置已恢复','Feature disabled. Original taskbar settings restored.');
  return '';
}
export function taskbarNotice(state,{previousStatus,hasInlineStatus=false}={}) {
  if(hasInlineStatus)return null;
  if(['error','unavailable'].includes(state.taskbarStatus))return taskbarStatus(state);
  if(state.taskbarStatus==='applied' && previousStatus==='saving')return taskbarStatus(state);
  return null;
}
export function taskbarPage(state,tab='settings') {
  const p=taskbarDisplayedPreferences(state),busy=['saving','loading'].includes(state.taskbarStatus);
  const row=(label,action,value)=>`<div class="setting-row"><label>${label}</label>${toggle(value,label,`taskbar-${action}`,busy)}</div>`;
  const body=tab==='settings'?
    settingsGroup(row(t('任务栏透明化','Taskbar transparency'),'transparent',p.transparentTaskbar))+
    settingsGroup(row(t('自动隐藏任务栏','Automatically hide taskbar'),'autoHide',p.autoHideTaskbar)+
      `<div class="setting-row" data-taskbar-hide-behavior ${p.autoHideTaskbar?'':'hidden'}><label>${t('隐藏行为','Hiding behavior')}</label>${settingsSelect('taskbar-hide-behavior',t('隐藏行为','Hiding behavior'),p.hideBehavior,hideBehaviorOptions(),busy || !p.autoHideTaskbar)}</div>`+
      row(t('自定义位置','Custom position'),'locationCustom',p.customLocation)+
      `<div class="setting-row" data-taskbar-location-row ${p.customLocation?'':'hidden'}><span class="setting-row__label" id="taskbar-location-label">${t('任务栏位置','Taskbar position')}</span><div class="island-appearance__segments" role="group" aria-labelledby="taskbar-location-label">${locationOptions().map(([value,label])=>
        `<button type="button" data-taskbar-location="${value}" aria-pressed="${p.location===value}" ${busy?'disabled':''}>${label}</button>`).join('')}</div></div>`+
      `<p data-taskbar-location-hint ${p.customLocation&&p.location!=='bottom'&&p.autoHideTaskbar?'':'hidden'}>${t('Windows 只在任务栏位于底部时提供自动隐藏，当前位置下任务栏会一直显示。','Windows only auto-hides a taskbar on the bottom edge, so it stays visible at this position.')}</p>`+
      `<p data-taskbar-location-idle-hint ${p.customLocation&&!p.enabled?'':'hidden'}>${t('「任务栏美化」总开关关闭时任务栏不会移动。这里的选择会记下来，打开总开关后立即生效。','The taskbar does not move while the main switch is off. Your choice is remembered and applied as soon as it is turned on.')}</p>`)+
    `${settingsReset('taskbar-reset',busy)}`:
    `<p>${t('自动隐藏：鼠标移到任务栏所在的屏幕边缘时显示。完全隐藏：鼠标移到边缘也不显示任务栏。','Auto-hide reveals the taskbar when the pointer reaches its screen edge. Completely hidden keeps it hidden at the edge as well.')}</p><p>${t('自定义位置：把任务栏移到屏幕的顶部、左侧或右侧，切换后立即生效，并在开启期间由 Nova 保持该位置。关闭此项或退出 Nova 时会恢复原来的位置。','Custom position moves the taskbar to the top, left or right edge, takes effect immediately, and Nova keeps that edge while the switch is on. Turning it off, or exiting Nova, restores the original edge.')}</p><p>${t('关闭此功能或退出 Nova 时，会恢复此功能修改前的任务栏设置；若恢复未完成，页面会显示实际错误。','Disabling the feature or exiting Nova restores the previous taskbar settings. Incomplete recovery is reported on this page.')}</p><p>${t('恢复默认会开启任务栏透明化、关闭自动隐藏与自定义位置，隐藏行为恢复为自动隐藏，并保留当前功能启用状态。','Restoring defaults turns transparency on and auto-hide and custom position off, resets hiding behavior to auto-hide, and keeps the current feature enable state.')}</p>`;
  return settingsFrame({title:t('任务栏美化','Taskbar appearance'),description:t('让 Windows 10 和 Windows 11 的任务栏保持透明。','Keep the Windows 10 and Windows 11 taskbar transparent.'),
    tab,body,scope:'taskbar',status:taskbarStatus(state),error:state.taskbarStatus==='error',backLabel:t('返回桌面美化','Back to desktop styles')});
}
const hideBehaviorOptions=()=>[['fully-hidden',t('完全隐藏','Completely hidden')],['auto-hide',t('自动隐藏','Auto-hide')]];
const locationOptions=()=>[['top',t('顶部','Top')],['left',t('左侧','Left')],['right',t('右侧','Right')],['bottom',t('底部','Bottom')]];
export function syncTaskbarControls(root,state) {
  const busy=['saving','loading'].includes(state.taskbarStatus),p=taskbarDisplayedPreferences(state);
  for(const [action,value] of [['toggle',p.enabled],['transparent',p.transparentTaskbar],['autoHide',p.autoHideTaskbar],['locationCustom',p.customLocation]]) {
    root.querySelectorAll(`[data-action="taskbar-${action}"]`).forEach(button=>{
      button.classList.toggle('checked',value);button.setAttribute('aria-checked',String(value));
      button.setAttribute('aria-busy',String(state.taskbarStatus==='saving'));
      syncSettingsControlBusy(button,busy);
    });
  }
  const behaviorRow=root.querySelector('[data-taskbar-hide-behavior]');
  if(behaviorRow) {
    behaviorRow.hidden=!p.autoHideTaskbar;
    syncSettingsSelect(root,'taskbar-hide-behavior',p.hideBehavior,hideBehaviorOptions(),busy || !p.autoHideTaskbar,true);
  }
  const locationRow=root.querySelector('[data-taskbar-location-row]');
  if(locationRow) {
    locationRow.hidden=!p.customLocation;
    root.querySelectorAll('[data-taskbar-location]').forEach(button=>{
      button.setAttribute('aria-pressed',String(button.dataset.taskbarLocation===p.location));
      syncSettingsControlBusy(button,busy||!p.customLocation);
    });
  }
  const locationHint=root.querySelector('[data-taskbar-location-hint]');
  if(locationHint) locationHint.hidden=!(p.customLocation&&p.location!=='bottom'&&p.autoHideTaskbar);
  const locationIdleHint=root.querySelector('[data-taskbar-location-idle-hint]');
  if(locationIdleHint) locationIdleHint.hidden=!(p.customLocation&&!p.enabled);
  const reset=root.querySelector('[data-action="taskbar-reset"]');if(reset)syncSettingsControlBusy(reset,busy);
  const status=root.querySelector('[data-settings-scope="taskbar"] .status');
  if(status) {
    status.textContent=taskbarStatus(state);status.hidden=!status.textContent;
    status.setAttribute('role',state.taskbarStatus==='error'?'alert':'status');
    status.classList.toggle('error',state.taskbarStatus==='error');
  }
}
