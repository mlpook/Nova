import test from 'node:test';
import assert from 'node:assert/strict';
import {glassComponents,glassDefaults,glassRanges,glassValue,validGlassSettingsCommand,validGlassSettingsState} from '../glass-settings-protocol.js';
import {validHostMessage} from '../bridge.js';

const state=()=>({version:1,type:'glass-settings-state',saved:true,
  components:Object.fromEntries(glassComponents.map(component=>[component,glassDefaults()]))});

test('every component has its own complete set of liquid glass defaults',()=>{
  assert.equal(validHostMessage(state()),true);
  const changed=state();changed.components.dock.refThickness=40;
  assert.equal(validGlassSettingsState(changed),true);
  assert.equal(changed.components.organizer.refThickness,glassRanges.refThickness[3]);
  const missing=state();delete missing.components.weather;
  assert.equal(validGlassSettingsState(missing),false);
  const outside=state();outside.components.dock.blurRadius=500;
  assert.equal(validGlassSettingsState(outside),false);
});

test('glass commands name one component and stay inside the control ranges',()=>{
  assert.equal(validGlassSettingsCommand('snapshot',{}),true);
  assert.equal(validGlassSettingsCommand('reset',{component:'dynamicIsland'}),true);
  assert.equal(validGlassSettingsCommand('reset',{component:'spectrum'}),false);
  assert.equal(validGlassSettingsCommand('set',{component:'dock',key:'refFactor',value:1.4,final:true}),true);
  assert.equal(validGlassSettingsCommand('set',{component:'dock',key:'refFactor',value:9,final:true}),false);
  assert.equal(validGlassSettingsCommand('set',{component:'dock',key:'blurEdge',value:false,final:false}),true);
  assert.equal(validGlassSettingsCommand('set',{component:'dock',key:'refFactor',value:1.4}),false);
  assert.equal(glassValue('refDistance',0.12345),0.123);
  assert.equal(glassValue('shadowExpand',0),2);
});
