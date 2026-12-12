export const defaults=()=>({clipboardEnabled:true,stashEnabled:true,clipboardLimit:20});
export const defaultIslandToolsPreferences=defaults;
const exact=(value,keys)=>!!value&&typeof value==='object'&&!Array.isArray(value)&&Object.keys(value).length===keys.length&&keys.every(key=>Object.hasOwn(value,key));
const id=value=>typeof value==='string'&&/^[1-9]\d{0,19}$/.test(value)&&BigInt(value)<=18446744073709551615n;
export const validIslandToolsValue=(key,value)=>['clipboardEnabled','stashEnabled'].includes(key)?typeof value==='boolean':key==='clipboardLimit'&&Number.isInteger(value)&&value>=1&&value<=1000;
export const validPreview=value=>typeof value==='string'&&value.length<=4*1024*1024&&/^data:image\/(?:png|jpeg|webp|gif);base64,[A-Za-z0-9+/]+={0,2}$/.test(value);
export function validCommand(action,fields={}) {
  if(action==='snapshot')return exact(fields,[]);
  if(action==='watch')return exact(fields,['value'])&&typeof fields.value==='boolean';
  if(action==='set')return exact(fields,['key','value'])&&validIslandToolsValue(fields.key,fields.value);
  return ['copy','remove'].includes(action)&&exact(fields,['id'])&&id(fields.id);
}
export function validState(message) {
  if(!exact(message,['version','type','preferences','revision','items','stashCount','result','saved','error'])||
    message.version!==1||message.type!=='island-tools-state'||
    !exact(message.preferences,Object.keys(defaults()))||!Object.entries(message.preferences).every(([key,value])=>validIslandToolsValue(key,value))||
    !Number.isSafeInteger(message.revision)||message.revision<0||!Number.isSafeInteger(message.stashCount)||message.stashCount<0||
    !['snapshot','applied','copied','removed'].includes(message.result)||typeof message.saved!=='boolean'||
    !['','load','save','invalid','missing','clipboard'].includes(message.error)||message.saved&&!!message.error||
    !Array.isArray(message.items)||message.items.length>1000)return false;
  const ids=new Set();
  return message.items.every(item=>{
    const keys=['id','kind','label','text','detail'];
    if(!exact(item,item?.previewDataUrl===undefined?keys:[...keys,'previewDataUrl'])||!id(item.id)||ids.has(item.id)||
      !['text','files','image'].includes(item.kind)||!['label','text','detail'].every(key=>typeof item[key]==='string')||
      item.previewDataUrl!==undefined&&!validPreview(item.previewDataUrl))return false;
    ids.add(item.id);return true;
  });
}
export const validIslandToolsCommand=validCommand;
export const validIslandToolsState=validState;
