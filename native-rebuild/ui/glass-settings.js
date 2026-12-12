// The glass controls of one component's settings page: those of liquid glass,
// or the three of 磨砂玻璃. Every component
// keeps its own values; the shell stores them and hands them to the material
// engine (apps/shell/glass_settings_session.cpp).
import {escapeHTML as h,toggle} from './dom.js';
import {t} from './localization.js';
import {glassComponents,glassRanges,glassDefaults,glassValue,cornerComponents} from './glass-settings-protocol.js';

// Shared by every page of this window: what the shell last reported.
const store={
  values:Object.fromEntries(glassComponents.map(component=>[component,glassDefaults()])),
  tab:'material',  // The group on show, kept across pages.
  saved:true,
};
const groups=()=>[
  ['material',t('玻璃材质','Glass material'),[
    ['refThickness',t('折射厚度','Thickness')],['refDistance',t('背景距离','Backdrop gap')],
    ['refFactor',t('折射系数','Refractive index')],['refDispersion',t('色散增益','Dispersion')],
    ['tint',t('色调','Tint')],['tintAlpha',t('色调浓度','Tint strength')],
    ['blurRadius',t('模糊半径','Blur radius')],['blurEdge',t('模糊边缘','Blur edges')]]],
  ['lighting',t('光照','Lighting'),[
    ['glareAngle',t('光照角度','Light angle')],['glareFactor',t('高光强度','Highlight intensity')],
    ['glareRange',t('高光范围','Highlight range')],['glareHardness',t('高光硬度','Highlight hardness')],
    ['glareConvergence',t('高光聚拢度','Highlight concentration')],
    ['glareOppositeFactor',t('高光对侧强度','Opposite side highlight')]]],
  ['reflection',t('反射','Reflection'),[
    ['fresnelFactor',t('菲涅尔强度','Fresnel intensity')],['fresnelRange',t('菲涅尔范围','Fresnel range')],
    ['fresnelHardness',t('菲涅尔硬度','Fresnel hardness')]]],
  ['darkEdge',t('暗边','Dark edge'),[
    ['darkEdgeFactor',t('强度 (%)','Intensity (%)')],['darkEdgeWidth',t('宽度 (px)','Width (px)')],
    ['darkEdgeRange',t('截止范围 (%)','Coverage (%)')],['darkEdgeFade',t('渐隐比例 (%)','Fade (%)')],
    ['darkEdgeSoftness',t('边宽柔化 (px)','Softness (px)')],['darkEdgeLighting',t('受光权重 (%)','Light mix (%)')]]],
  ['shadow',t('阴影','Shadow'),[
    ['shadowFactor',t('阴影强度','Shadow intensity')],['shadowExpand',t('阴影扩散','Shadow spread')],
    ['shadowX',t('阴影位置 X','Shadow offset X')],['shadowY',t('阴影位置 Y','Shadow offset Y')]]],
];
const frostRows=()=>[['frostTint',t('取色强度','Colour pick-up')],['frostBlur',t('模糊','Blur')],['frostBrightness',t('亮度','Brightness')]];
const progress=(key,value)=>{const [min,max]=glassRanges[key];return (value-min)/(max-min)*100;};
const hex=values=>'#'+['tintRed','tintGreen','tintBlue'].map(key=>Math.round(values[key]).toString(16).padStart(2,'0')).join('');

function row(component,key,label,values) {
  const id=`glass-${component}-${key}`;
  if(key==='blurEdge')
    return `<div class="glass-settings__row"><span class="glass-settings__label">${h(label)}</span>${toggle(values.blurEdge,label,'blurEdge',false,true).replace('data-action=','data-glass-toggle=')}</div>`;
  if(key==='tint')
    return `<div class="glass-settings__row"><label class="glass-settings__label" for="${id}">${h(label)}</label><input class="glass-settings__color" id="${id}" type="color" data-glass-color value="${hex(values)}"></div>`;
  const [min,max,step]=glassRanges[key],value=values[key];
  // One cell of the grid: name and value on a line, the slider under them.
  // .setting-range only lends the slider its look; the shared slider
  // controller (whole numbers only) is not attached to these inputs.
  return `<div class="setting-range glass-settings__row"><label class="glass-settings__label" for="${id}">${h(label)}</label><input class="setting-number glass-settings__number" type="number" data-glass-number="${key}" min="${min}" max="${max}" step="${step}" value="${value}" aria-label="${h(label)}"><input id="${id}" type="range" data-glass-key="${key}" min="${min}" max="${max}" step="${step}" value="${value}" aria-label="${h(label)}" style="--range-progress:${progress(key,value)}%"></div>`;
}

// The section a page puts below its material choice. sync() hides it while
// the component uses another material.
export function glassSettingsSection(component) {
  const values=store.values[component],reset=t('恢复玻璃默认值','Restore glass defaults');
  // The corner radius applies to every material, so its block is always shown.
  const shape=cornerComponents.includes(component)?`<section class="glass-settings" data-glass-settings="${component}" data-glass-shape><div class="glass-settings__head"><h2>${t('外形','Shape')}</h2></div><div class="glass-settings__panel"><div class="glass-settings__grid">${row(component,'cornerRadius',t('圆角 (px)','Corner radius (px)'),values)}</div></div></section>`:'';
  return shape+`<section class="glass-settings" data-glass-settings="${component}" hidden><div class="glass-settings__head"><h2 data-glass-title>${t('液态玻璃','Liquid glass')}</h2><button type="button" class="reset settings-reset-button" data-glass-reset aria-label="${h(reset)}" title="${h(reset)}"><span class="settings-reset-button__text">${t('恢复默认','Restore defaults')}</span></button></div>`+
    `<p class="glass-settings__note glass-settings__note--error" data-glass-status role="status"${store.saved?' hidden':''}>${t('未能保存，当前调整只在本次运行期间有效。','Could not save; the changes last only until Lume closes.')}</p>`+
    // One panel: the groups are tabs along its top, and the group on show
    // lays its controls out in two columns.
    `<div class="glass-settings__panel" data-glass-groups><div class="glass-settings__tabs" role="tablist">${groups().map(([id,label])=>
      `<button type="button" role="tab" data-glass-tab="${id}" aria-selected="${store.tab===id}">${h(label)}</button>`).join('')}</div>${groups().map(([id,label,rows])=>
      `<div class="glass-settings__grid" role="tabpanel" aria-label="${h(label)}" data-glass-group="${id}"${store.tab===id?'':' hidden'}>${rows.map(([key,text])=>row(component,key,text,values)).join('')}</div>`).join('')}</div>`+
    `<div class="glass-settings__panel" data-glass-frost hidden><div class="glass-settings__grid">${frostRows().map(([key,text])=>row(component,key,text,values)).join('')}</div></div></section>`;
}

// send(action,fields) posts one "glass-settings" command; isLiquid(component)
// tells whether that component currently shows liquid glass, isFrosted(component)
// whether it shows 磨砂玻璃.
export function mountGlassSettings(root,{send,isLiquid=()=>true,isFrosted=()=>false}) {
  const queued=new Map();  // Values still being dragged, newest per control.
  let frame=0,active='',asked=false;
  const sectionOf=target=>target.closest?.('[data-glass-settings]');
  const flush=()=>{
    frame=0;
    for(const [id,value] of queued){const [component,key]=id.split(':');send('set',{component,key,value,final:false});}
    queued.clear();
  };
  const post=(component,key,value,final)=>{
    store.values[component][key]=value;
    if(final){queued.delete(`${component}:${key}`);send('set',{component,key,value,final:true});return;}
    queued.set(`${component}:${key}`,value);
    frame||=requestAnimationFrame(flush);
  };
  const show=(section,key,value,except)=>{
    const slider=section.querySelector(`[data-glass-key="${key}"]`),number=section.querySelector(`[data-glass-number="${key}"]`);
    if(slider&&slider!==except){slider.value=String(value);}
    if(slider)slider.style.setProperty('--range-progress',`${progress(key,value)}%`);
    if(number&&number!==except)number.value=String(value);
  };
  const paint=section=>{
    const component=section.dataset.glassSettings,values=store.values[component],liquid=!!isLiquid(component),frosted=!liquid&&!!isFrosted(component);
    if(section.hasAttribute('data-glass-shape')){if(active!==`${component}:cornerRadius`)show(section,'cornerRadius',values.cornerRadius);return;}
    // Another material: the whole block, heading included, stays off the page.
    (section.closest('[data-glass-wrap]')||section).hidden=!liquid&&!frosted;
    section.querySelector('[data-glass-groups]').hidden=!liquid;
    section.querySelector('[data-glass-frost]').hidden=!frosted;
    section.querySelector('[data-glass-title]').textContent=frosted?t('磨砂玻璃','Frosted glass'):t('液态玻璃','Liquid glass');
    section.querySelector('[data-glass-status]').hidden=store.saved||!(liquid||frosted);
    for(const tab of section.querySelectorAll('[data-glass-tab]'))tab.setAttribute('aria-selected',String(tab.dataset.glassTab===store.tab));
    for(const group of section.querySelectorAll('[data-glass-group]'))group.hidden=group.dataset.glassGroup!==store.tab;
    for(const key of Object.keys(glassRanges))if(active!==`${component}:${key}`)show(section,key,values[key]);
    const color=section.querySelector('[data-glass-color]');
    if(color&&active!==`${component}:tint`)color.value=hex(values);
    const edge=section.querySelector('[data-glass-toggle]');
    if(edge){edge.classList.toggle('checked',values.blurEdge);edge.setAttribute('aria-checked',String(values.blurEdge));}
  };
  const sync=()=>{
    const sections=root.querySelectorAll('[data-glass-settings]');
    for(const section of sections)paint(section);
    // The shell reports the state when the page loads; ask once if a page
    // with these controls is on screen before any report arrived.
    if(sections.length&&!asked){asked=true;send('snapshot',{});}
  };
  const color=(target,final)=>{
    const section=sectionOf(target),match=/^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(target.value);
    if(!section||!match)return;
    const component=section.dataset.glassSettings;
    ['tintRed','tintGreen','tintBlue'].forEach((key,index)=>post(component,key,parseInt(match[index+1],16),final&&index===2));
    if(final)flush();
  };
  const input=event=>{
    const target=event.target,section=sectionOf(target);if(!section)return;
    const component=section.dataset.glassSettings;
    if(target.matches('[data-glass-color]')){active=`${component}:tint`;color(target,false);return;}
    const key=target.dataset.glassKey||target.dataset.glassNumber;if(!key)return;
    const raw=target.valueAsNumber;
    if(!Number.isFinite(raw)||raw<glassRanges[key][0]||raw>glassRanges[key][1])return;  // Still being typed.
    active=`${component}:${key}`;
    const value=glassValue(key,raw);show(section,key,value,target);post(component,key,value,false);
  };
  const change=event=>{
    const target=event.target,section=sectionOf(target);if(!section)return;
    const component=section.dataset.glassSettings;
    if(target.matches('[data-glass-color]')){color(target,true);active='';return;}
    const key=target.dataset.glassKey||target.dataset.glassNumber;if(!key)return;
    active='';
    const raw=target.valueAsNumber;
    if(!Number.isFinite(raw)){show(section,key,store.values[component][key]);return;}
    const value=glassValue(key,raw);show(section,key,value);post(component,key,value,true);
  };
  const reset=component=>{
    if(!glassComponents.includes(component))return false;
    for(const id of [...queued.keys()])if(id.startsWith(`${component}:`))queued.delete(id);
    if(active.startsWith(`${component}:`))active='';
    store.values[component]=glassDefaults();sync();
    return send('reset',{component});
  };
  const click=event=>{
    const section=sectionOf(event.target);if(!section)return;
    const component=section.dataset.glassSettings;
    if(event.target.closest('[data-glass-reset]')){reset(component);return;}
    const tab=event.target.closest('[data-glass-tab]');
    if(tab){store.tab=tab.dataset.glassTab;sync();return;}
    if(event.target.closest('[data-glass-toggle]')){post(component,'blurEdge',!store.values[component].blurEdge,true);paint(section);}
  };
  const key=event=>{
    if(event.key==='Enter'&&event.target.matches?.('[data-glass-number]')){event.preventDefault();event.target.blur();}
  };
  root.addEventListener('input',input);root.addEventListener('change',change);root.addEventListener('click',click);
  root.addEventListener('keydown',key);
  return {
    receive(message) {
      asked=true;store.saved=message.saved;
      for(const component of glassComponents) {
        const next={...message.components[component]};
        // A control still in the hand keeps its newer value.
        for(const id of queued.keys())if(id.startsWith(`${component}:`)){const name=id.slice(component.length+1);next[name]=store.values[component][name];}
        if(active.startsWith(`${component}:`)) {
          const name=active.slice(component.length+1);
          for(const kept of name==='tint'?['tintRed','tintGreen','tintBlue']:[name])next[kept]=store.values[component][kept];
        }
        store.values[component]=next;
      }
      sync();
    },
    sync,reset,
    dispose() {
      if(frame)cancelAnimationFrame(frame);frame=0;queued.clear();
      root.removeEventListener('input',input);root.removeEventListener('change',change);root.removeEventListener('click',click);
      root.removeEventListener('keydown',key);
    },
  };
}
// The values shown for a component; tests and pages read, never write.
export const glassSettingsValues=component=>({...store.values[component]});
