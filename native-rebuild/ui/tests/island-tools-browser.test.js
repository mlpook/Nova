import test from 'node:test';
import assert from 'node:assert/strict';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import {createBrowserHarness} from './component-settings-browser.mjs';
import {defaults} from '../island-tools-protocol.js';

const message=(revision,fields={})=>({version:1,type:'island-tools-state',preferences:defaults(),revision,
  items:[{id:'1',kind:'text',label:'会议安排',text:'下午三点讨论设计',detail:'9 个字符'},{id:'2',kind:'files',label:'设计稿.png',text:'',detail:'1 个文件 · PNG'},{id:'3',kind:'image',label:'图片',text:'',detail:'640 × 480'}],
  stashCount:4,result:'snapshot',saved:false,error:'',...fields});

test('tools controller subscribes only while visible, preserves history, validates edits and confirms copy/delete',{
  skip:process.env.LUME_UI_BROWSER_TESTS!=='1',timeout:60000,
},async()=>{
  const output=process.env.LUME_TOOLS_BROWSER_OUTPUT||fileURLToPath(new URL('../../../build-artifacts/island-tools-20261128/',import.meta.url));
  const harness=await createBrowserHarness(output),context=await harness.browser.newContext({viewport:{width:1280,height:900},serviceWorkers:'block'});
  try {
    const page=await context.newPage();
    await page.route('**/island-tools-fixture.html',route=>route.fulfill({contentType:'text/html',body:'<!doctype html><html><head>'+['reference.css','titlebar.css','app.css','settings-frame.css','dynamic-island.css','island-tools.css','interaction-motion.css','theme.css'].map(name=>'<link rel="stylesheet" href="/'+name+'">').join('')+'</head><body><main id="app"></main></body></html>'}));
    await page.goto(harness.origin+'/island-tools-fixture.html');
    await page.evaluate(async()=>{
      const tools=await import('/island-tools.js'),{settingsFrame}=await import('/settings-frame.js'),root=document.querySelector('#app');
      root.innerHTML=settingsFrame({title:'灵动岛',tab:'tools',variant:'island',scope:'dynamicIsland',navigationPages:[['tools','工具','settings']],body:tools.islandToolsPage()});
      const commands=[];let fail=false;
      window.toolsFixture={commands,controller:tools.mountIslandTools(root,{send:command=>{commands.push(command);return !fail;}}),setFail:value=>fail=value};
    });
    assert.deepEqual(await page.evaluate(()=>toolsFixture.commands),[],'mount does not subscribe in the background');
    await page.evaluate(()=>toolsFixture.controller.setVisible(true));
    assert.deepEqual(await page.evaluate(()=>toolsFixture.commands.at(-1)),{version:1,scope:'island-tools',action:'watch',value:true});
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(1));
    const switchControl=page.locator('[data-island-tool-key="clipboardEnabled"]'),number=page.locator('#island-tools-limit');
    await switchControl.click();
    assert.equal(await switchControl.getAttribute('aria-checked'),'false','switch immediately slides to requested state');
    assert.equal(await page.locator('[data-island-tool-item]').count(),3,'disabling never erases displayed history');
    const commandCount=await page.evaluate(()=>toolsFixture.commands.length);
    await switchControl.evaluate(button=>button.click());
    assert.equal(await page.evaluate(()=>toolsFixture.commands.length),commandCount,'pending blocks duplicate commands');
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(2,{result:'applied',error:'save'}));
    assert.equal(await switchControl.getAttribute('aria-checked'),'true','failed save restores confirmed setting');
    await switchControl.click();
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(3,{preferences:{...defaults(),clipboardEnabled:false},result:'applied',saved:true}));
    assert.equal(await page.locator('[data-island-tool-item]').count(),3);
    await number.fill('1001');await number.blur();
    assert.equal(await number.inputValue(),'20');assert.match(await page.locator('[data-island-tool-status]').textContent(),/1 到 1000/);
    await number.fill('1000');await number.blur();
    assert.deepEqual(await page.evaluate(()=>toolsFixture.commands.at(-1)),{version:1,scope:'island-tools',action:'set',key:'clipboardLimit',value:1000});
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(4,{preferences:{...defaults(),clipboardEnabled:false,clipboardLimit:1000},result:'applied',saved:true}));
    await page.locator('[data-island-tool-action="copy"][data-island-tool-id="2"]').click();
    assert.deepEqual(await page.evaluate(()=>toolsFixture.commands.at(-1)),{version:1,scope:'island-tools',action:'copy',id:'2'});
    assert.doesNotMatch(await page.locator('[data-island-tool-status]').textContent(),/已拷贝/);
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(5,{result:'copied'}));
    assert.equal(await page.locator('[data-island-tool-status]').textContent(),'已拷贝');
    await page.locator('[data-island-tool-action="remove"][data-island-tool-id="1"]').click();
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(6,{result:'removed',items:message(1).items.slice(1)}));
    assert.equal(await page.locator('[data-island-tool-item]').count(),2);
    await page.mouse.move(1100,850);await page.waitForTimeout(400);
    for(const theme of ['dark-violet','light-blue']) {
      await page.evaluate(theme=>document.documentElement.dataset.uiTheme=theme,theme);
      await page.waitForTimeout(220);
      await page.screenshot({path:path.join(output,theme+'-tools.png')});
      const sample=await page.locator('.island-tools').evaluate(element=>({overflow:element.scrollWidth>element.clientWidth+1,color:getComputedStyle(element).color,switchWidth:element.querySelector('[role="switch"]').getBoundingClientRect().width,switchHeight:element.querySelector('[role="switch"]').getBoundingClientRect().height,rowDirection:getComputedStyle(element.querySelector('.setting-row')).flexDirection}));
      assert.equal(sample.overflow,false);assert.equal(sample.switchWidth,34);assert.equal(sample.switchHeight,20);assert.equal(sample.rowDirection,'row');
      if(theme==='light-blue')assert.equal(sample.color,'rgb(29, 29, 31)');
    }
    await page.setViewportSize({width:680,height:900});
    await page.screenshot({path:path.join(output,'680-light-tools.png')});
    assert.equal(await page.locator('.island-tools').evaluate(element=>element.scrollWidth>element.clientWidth+1),false);
    await page.evaluate(()=>toolsFixture.controller.setVisible(false));
    assert.equal(await page.evaluate(()=>toolsFixture.commands.at(-1).value),false);
    const hiddenCount=await page.evaluate(()=>toolsFixture.commands.length);await page.waitForTimeout(200);
    assert.equal(await page.evaluate(()=>toolsFixture.commands.length),hiddenCount,'no hidden polling');
    await page.evaluate(()=>toolsFixture.setFail(true));await page.evaluate(()=>toolsFixture.controller.setVisible(true));
    assert.match(await page.locator('[data-island-tool-status]').textContent(),/宿主暂不可用/);
    await page.evaluate(()=>toolsFixture.setFail(false));await page.locator('[data-island-tool-action="snapshot"]').click();
    await page.evaluate(value=>toolsFixture.controller.receive(value),message(7));
    assert.equal(await page.locator('[data-island-tool-item]').count(),3);
    await page.evaluate(()=>toolsFixture.controller.dispose());
  } finally {await context.close();await harness.close();}
});
