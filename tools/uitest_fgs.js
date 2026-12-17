// Screen check for "Look one hand ahead". usage: node tools/uitest_fgs.js <folder for pictures>   (app on port 8790)
const { chromium } = require('/opt/npm-tools/node_modules/playwright');
(async () => {
  const out = process.argv[2];
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox', '--no-proxy-server'] });
  const p = await b.newPage({ viewport: { width: 1440, height: 1000 } }); const errs = [];
  p.on('pageerror', e => errs.push('pageerror ' + e.message)); p.on('console', m => { if (m.type() == 'error') errs.push('console ' + m.text()); });
  await p.goto('http://localhost:8790/'); await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForTimeout(700);
  console.log('version:', await p.textContent('#ver'));
  await p.click('#mode button[data-m="mtt"]'); await p.waitForTimeout(500); await p.click('#presets .chip:nth-child(4)'); await p.waitForTimeout(600);
  await p.check('#fgs'); await p.waitForTimeout(900); console.log('raise tree with flops:', await p.textContent('#fgsNote'));
  await p.check('#pushFold'); await p.fill('#threads', '2'); await p.dispatchEvent('#threads', 'change'); await p.click('#runFor .chip:nth-child(1)'); await p.waitForTimeout(900);
  console.log('push or fold:', await p.textContent('#fgsNote'), '| name', await p.getAttribute('#name', 'placeholder'));
  await p.screenshot({ path: out + '/fgs_setup.png', fullPage: true });
  await p.click('#go'); await p.waitForTimeout(12000); console.log('early:', await p.textContent('#solveMsg'));
  await p.screenshot({ path: out + '/fgs_wait.png', fullPage: true });
  for (let k = 0; k < 30; k++) { await p.waitForTimeout(5000); if (!/future tables solved/.test(await p.textContent('#solveMsg'))) break; }
  await p.waitForTimeout(15000); console.log('later:', await p.textContent('#solveMsg'), '|', (await p.textContent('#stats')).slice(0, 120));
  await p.click('#viewBtn'); await p.waitForTimeout(1200); console.log('root:', await p.textContent('#sumTitle'), '|', await p.textContent('#acts'));
  await p.click('.tab[data-tab="solve"]'); await p.click('#stopBtn'); await p.waitForTimeout(3000); console.log('stopped:', await p.textContent('#solveMsg'));
  await p.click('.tab[data-tab="setup"]'); await p.uncheck('#fgs'); await p.waitForTimeout(600); console.log('off: note empty', (await p.textContent('#fgsNote')) == '', '| name', await p.getAttribute('#name', 'placeholder'));
  await p.click('#presets .chip:nth-child(5)'); await p.check('#fgs'); await p.waitForTimeout(1500); console.log('6 players push or fold:', await p.textContent('#fgsNote'));
  await p.click('#presets .chip:nth-child(1)'); await p.check('#pushFold'); await p.check('#fgs'); await p.waitForTimeout(4000); console.log('9 players push or fold:', await p.textContent('#fgsNote'));
  console.log('errors:', JSON.stringify(errs)); await b.close();
})();
