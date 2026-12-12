import test from 'node:test';
import assert from 'node:assert/strict';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {writeFile} from 'node:fs/promises';
import {createBrowserHarness,createFixturePage} from './component-settings-browser.mjs';
import {initialState} from '../state.js';
import {validHostMessage} from '../bridge.js';

const scopes=['clock','calendar','performance','spectrum','todayTodo','almanac','weather','organizer','icons','taskbar','minimize','radial','dock','dynamicIsland'];
const styledScopes=new Set(['clock','calendar','spectrum','minimize','organizer','dock','dynamicIsland']);
const overlaps=(a,b)=>Math.min(a.right,b.right)>Math.max(a.left,b.left)+1&&Math.min(a.bottom,b.bottom)>Math.max(a.top,b.top)+1;

async function inspect(button,appearance=false) {
  return button.evaluate((button,appearance)=>{
    const rect=element=>{const r=element.getBoundingClientRect();return {left:r.left,right:r.right,top:r.top,bottom:r.bottom,width:r.width,height:r.height};};
    const panel=button.closest('.settings-body'),head=appearance?button.closest('.island-appearance__head'):panel;
    const title=appearance?head.querySelector('h2'):panel.querySelector('.settings-component-title');
    const style=getComputedStyle(button),label=button.querySelector('span')||button,labelStyle=getComputedStyle(label);
    const titleText=title?document.createRange():null;if(titleText)titleText.selectNodeContents(title);
    return {text:button.textContent.trim(),action:button.dataset.action,disabled:button.disabled,
      label:button.getAttribute('aria-label'),tooltip:button.title,svg:button.querySelectorAll('svg').length,
      rect:rect(button),head:rect(head),title:titleText?rect(titleText):null,
      labelRect:rect(label),labelClip:labelStyle.clipPath,borderWidth:parseFloat(style.borderTopWidth),radius:parseFloat(style.borderTopLeftRadius),
      display:style.display,visibility:style.visibility,opacity:Number(style.opacity)};
  },appearance);
}

test('all shared resets and island appearance use visible compact outlined text at the upper right',{
  skip:process.env.LUME_UI_BROWSER_TESTS!=='1',timeout:90000,
},async()=>{
  const output=process.env.LUME_RESET_BROWSER_OUTPUT||fileURLToPath(new URL('../../../build-artifacts/reset-text-buttons-20261127/',import.meta.url));
  const defaults=initialState(),snapshots=[
    {version:1,type:'dock-state',...defaults.dock,materialStatus:'inactive',loadStatus:'loaded',error:'',result:'snapshot',saved:false},
    {version:1,type:'dynamicIsland-state',...defaults.dynamicIsland,loadStatus:'loaded',error:'',result:'snapshot',saved:false},
  ];
  for(const snapshot of snapshots)assert.equal(validHostMessage(snapshot),true,`${snapshot.type}: fixture uses valid loaded snapshot`);
  const harness=await createBrowserHarness(output),report=[];
  try {
    for(const width of [1536,680])for(const theme of ['dark-violet','light-blue']) {
      const fixture=await createFixturePage(harness,{width,height:1000}),{page}=fixture;
      try {
        await page.evaluate(snapshots=>snapshots.forEach(snapshot=>componentFixture.receive(snapshot)),snapshots);
        await page.emulateMedia({reducedMotion:'reduce'});
        await page.evaluate(theme=>document.documentElement.dataset.uiTheme=theme,theme);
        for(const scope of scopes) {
          await page.evaluate(scope=>componentFixture.navigate(scope),scope);
          const panel=page.locator(`[data-settings-scope="${scope}"]`);
          await panel.locator('[data-tab="settings"]').evaluate(button=>button.click());
          await panel.locator('.settings-body').evaluate(body=>{body.scrollTop=0;});
          const action=scope==='clock'?'reset':scope+'-reset',button=panel.locator(`[data-action="${action}"]`);
          const sample=await inspect(button);report.push({width,theme,scope,...sample});
          assert.equal(sample.action,action);
          assert.equal(sample.text,'恢复默认',scope+': concise visible reset label');
          assert.equal(sample.svg,0,scope+': no rotating reset icon');
          assert.ok(sample.label&&sample.tooltip,scope+': accessibility description and tooltip retained');
          const label=styledScopes.has(scope)?'恢复当前样式的默认设置':'恢复默认设置';
          assert.equal(sample.label,label);
          assert.equal(sample.tooltip,label);
          assert.ok(sample.rect.width>=65&&sample.rect.width<=120&&sample.rect.height>=24&&sample.rect.height<=34,scope+': compact control');
          assert.ok(sample.labelRect.width>20&&sample.labelRect.height>10&&sample.labelClip==='none',scope+': text is not visually hidden');
          assert.ok(sample.borderWidth>=1&&sample.radius>=sample.rect.height/2-1,scope+': outlined capsule');
          assert.ok(Math.abs(sample.head.right-sample.rect.right)<=45&&sample.rect.top-sample.head.top>=0&&sample.rect.top-sample.head.top<=40,scope+': upper-right placement');
          assert.ok(!sample.title||!overlaps(sample.rect,sample.title),scope+': title stays unobstructed');
          if(theme==='light-blue'&&scope==='dock')await page.screenshot({path:path.join(output,`${width}-light-dock.png`)});
        }
        await page.evaluate(()=>componentFixture.navigate('dynamicIsland'));
        const button=page.locator('[data-action="dynamicIsland-resetAppearance"]');
        await button.scrollIntoViewIfNeeded();
        const sample=await inspect(button,true);report.push({width,theme,scope:'island-appearance',...sample});
        assert.equal(sample.text,'恢复默认');assert.equal(sample.svg,0);
        assert.equal(sample.label,'恢复当前样式的默认外观');
        assert.ok(sample.rect.width>=65&&sample.rect.width<=120&&sample.rect.height>=24&&sample.rect.height<=34,'appearance reset is equally compact');
        assert.ok(sample.borderWidth>=1&&sample.radius>=sample.rect.height/2-1,'appearance reset shares the outlined capsule');
        assert.ok(Math.abs(sample.head.right-sample.rect.right)<=2&&Math.abs(sample.rect.top-sample.head.top)<=6,'appearance reset sits at the head right');
        assert.ok(!overlaps(sample.rect,sample.title),'appearance title stays clear');
        if(theme==='light-blue')await page.screenshot({path:path.join(output,`${width}-light-island-appearance.png`)});
        assert.deepEqual(fixture.report.errors,[]);
      } finally {await fixture.context.close();}
    }
    assert.equal(report.length,60);
  } finally {
    await writeFile(path.join(output,'reset-buttons.json'),JSON.stringify(report,null,2));
    await harness.close();
  }
});
