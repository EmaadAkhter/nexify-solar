const { chromium } = require('playwright'); const fs = require('fs');
(async () => {
  const b = await chromium.launch({ args: ['--use-angle=swiftshader','--enable-unsafe-swiftshader'] });
  const pg = await b.newPage(); pg.on('pageerror', e => console.log('err', e.message));
  await pg.goto('http://localhost:3200/index.html'); await pg.waitForFunction(() => window.ready, null, { timeout: 60000 });
  const S = ['panel','frame','refplate','cell_twin','cell_clean','dock_base','dock_cover'], C = ['carriage_cover','carriage_drive','brush'];
  const info = await pg.evaluate(([d]) => window.setup(d, 2400), [[1,0.9,1.6]]);
  const save = async (k, v) => { const url = await pg.evaluate((v) => window.renderSet(v), v); fs.writeFileSync(`/tmp/rig/${k}.png`, Buffer.from(url.split(',')[1], 'base64')); };
  await save('base0', S.filter(x => x !== 'dock_cover')); await save('basefull', S); await save('carriage', C); await save('all', [...S, ...C]);
  const pts = await pg.evaluate(() => ({ a: window.project([-0.26, 0, 0]), park: window.project([0.65, 0, 0]), end: window.project([-0.74, 0, 0]), o: window.project([0,0,0]) }));
  fs.writeFileSync('/tmp/rig/info.json', JSON.stringify({ ...info, pts }));
  const s = Math.sin(18*Math.PI/180), c = Math.cos(18*Math.PI/180);
  const inf2 = await pg.evaluate(([d]) => window.setup(d, 1200, ['refplate','cell_twin','cell_clean']), [[0, c, s]]);
  await save('inset', ['refplate','cell_twin','cell_clean']);
  console.log(JSON.stringify(info), JSON.stringify(pts), JSON.stringify(inf2));
  await b.close();
})();
