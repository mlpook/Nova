import {createRequire} from 'node:module';
import {fileURLToPath} from 'node:url';
import path from 'node:path';

// LUME_SHARP_MODULE can point to an installed or bundled sharp module.
const sharp=createRequire(import.meta.url)(process.env.LUME_SHARP_MODULE||'sharp');
const assets=fileURLToPath(new URL('../platform/windows/dynamic_island/assets/',import.meta.url));
await sharp(path.join(assets,'lume-mark-white.svg'),{density:768})
  .resize(256,256,{fit:'contain',background:'#00000000'}).png()
  .toFile(path.join(assets,'lume-mark-white.png'));
for(const name of ['tool-clipboard','tool-files']){
  const input=await sharp(path.join(assets,name+'.svg'),{density:768}).resize(128,128).png().toBuffer();
  await sharp(input).toFile(path.join(assets,name+'.png'));
  // Retain real alpha so both variants work over the island's glass material.
  await sharp(input).ensureAlpha().linear([1,1,1,.48],[0,0,0,0]).png()
    .toFile(path.join(assets,name+'-inactive.png'));
}
console.log('Rendered the tightly framed Lume mark, two transparent tool icons and their inactive variants.');
