const { chromium } = require('/opt/npm-tools/node_modules/playwright');
(async () => {
  const out = process.argv[2];
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox'] });
  const ctx = await b.newContext({ viewport: { width: 1280, height: 950 }, permissions: ['clipboard-read', 'clipboard-write'] });
  const p = await ctx.newPage(); const errs = [];
  p.on('pageerror', e => errs.push('pageerror ' + e.message)); p.on('console', m => { if (m.type() == 'error') errs.push('console ' + m.text()); });
  await p.goto('http://localhost:8790/'); await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForTimeout(600);
  await p.click('#presets .chip:nth-child(4)'); await p.fill('#stack', '40'); await p.click('#runFor .chip:nth-child(1)'); await p.fill('#threads', '1'); await p.click('#detail .chip:nth-child(1)'); await p.waitForTimeout(400);
  await p.click('#go'); await p.waitForTimeout(15000); await p.click('#viewBtn'); await p.waitForTimeout(800);
  console.log('seats:', await p.textContent('#seats')); console.log('acts:', await p.textContent('#acts'));
  await p.click('#sum [data-copy="2"]'); await p.waitForTimeout(300); const clip = await p.evaluate(() => navigator.clipboard.readText()); console.log('copied:', clip.slice(0, 120), '... length', clip.length);
  // uneven stacks: open the box, type one seat
  await p.click('.tab[data-tab="setup"]'); await p.click('#stacksBox summary'); await p.fill('#stacks input[data-seat="1"]', '12'); await p.click('#detail .chip:nth-child(1)'); await p.waitForTimeout(300);
  page_cfg = await p.evaluate(() => JSON.stringify(config())); console.log('config stacks:', JSON.parse(page_cfg).stacks, 'stack', JSON.parse(page_cfg).stack);
  await p.click('.tab[data-tab="solve"]'); await p.click('#stopBtn'); await p.waitForTimeout(2500);
  console.log('errors:', JSON.stringify(errs)); await b.close();
})();
