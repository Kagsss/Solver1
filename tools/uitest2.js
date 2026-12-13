const { chromium } = require('/opt/npm-tools/node_modules/playwright');
(async () => {
  const out = process.argv[2];
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox'] });
  const p = await b.newPage({ viewport: { width: 1280, height: 950 } }); const errs = [];
  p.on('pageerror', e => errs.push('pageerror ' + e.message)); p.on('console', m => { if (m.type() == 'error') errs.push('console ' + m.text()); });
  p.on('dialog', d => d.accept('1'));
  await p.goto('http://localhost:8790/'); await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForTimeout(600);
  // 3-handed ante game with a squid, typed stack then a chip click straight after (the lost-click case)
  await p.click('#players .chip:nth-child(2)'); await p.click('#anteType .chip:nth-child(3)'); await p.fill('#stack', '40'); await p.click('#limp .chip:nth-child(3)'); await p.waitForTimeout(400);
  await p.click('#squidBox summary'); await p.fill('#squid', '5'); await p.click('#squidHave .chip:nth-child(2)'); await p.waitForTimeout(300);
  await p.fill('#threads', '1'); await p.click('#runFor .chip:nth-child(1)'); await p.waitForTimeout(500);
  console.log('est:', await p.textContent('#est'), '| limp on:', await p.textContent('#limp .chip.on'), '| run:', await p.textContent('#runFor .chip.on'), '| name:', await p.getAttribute('#name', 'placeholder'));
  await p.screenshot({ path: out + '/ui2_setup.png', fullPage: true });
  await p.click('#go'); await p.waitForTimeout(20000); console.log('solve:', await p.textContent('#solveMsg'), '|', (await p.textContent('#stats')).slice(0, 160));
  await p.screenshot({ path: out + '/ui2_solve.png', fullPage: true });
  await p.click('#viewBtn'); await p.waitForTimeout(800); await p.hover('.cell[data-n="K7o"]'); console.log('root:', await p.textContent('#sumTitle'), '|', await p.textContent('#acts'));
  await p.click('#acts .act:nth-child(2)'); await p.waitForTimeout(500); console.log('after limp:', await p.textContent('#sumTitle'), '|', await p.textContent('#acts'), '| seats:', (await p.textContent('#seats')).slice(0, 200));
  await p.click('#modes .chip:nth-child(2)'); await p.waitForTimeout(300); await p.screenshot({ path: out + '/ui2_res.png', fullPage: true });
  await p.click('#crumbs .crumb:first-child'); await p.waitForTimeout(400); console.log('back at start:', await p.textContent('#sumTitle'));
  await p.click('.tab[data-tab="solve"]'); await p.click('#stopBtn'); await p.waitForTimeout(3000); console.log('stopped:', await p.textContent('#solveMsg'));
  await p.click('#moreBtn'); await p.waitForTimeout(6000); console.log('resumed:', await p.textContent('#solveMsg'), '|', (await p.textContent('#stats')).slice(0, 80));
  await p.click('#stopBtn'); await p.waitForTimeout(3000); console.log('stopped again:', await p.textContent('#solveMsg'));
  await p.click('.tab[data-tab="lib"]'); await p.waitForTimeout(500); console.log('lib:', await p.textContent('#libList'));
  console.log('errors:', JSON.stringify(errs)); await b.close();
})();
