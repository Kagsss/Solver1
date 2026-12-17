// Screen check for tournaments: mode switch, table, prizes, several raise sizes, a short solve, results and the every-spot list.
// usage: node tools/uitest_icm.js <folder for pictures>   (app on port 8790)
const { chromium } = require('/opt/npm-tools/node_modules/playwright');
(async () => {
  const out = process.argv[2];
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox', '--no-proxy-server'] });
  const p = await b.newPage({ viewport: { width: 1440, height: 1000 } }); const errs = [];
  p.on('pageerror', e => errs.push('pageerror ' + e.message)); p.on('console', m => { if (m.type() == 'error') errs.push('console ' + m.text()); });
  p.on('dialog', d => d.accept('1'));
  await p.goto('http://localhost:8790/'); await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForTimeout(700);
  console.log('version:', await p.textContent('#ver'), '| cash start:', await p.textContent('#presets .chip.on'), '| est:', await p.textContent('#est'));
  await p.screenshot({ path: out + '/cash_setup.png', fullPage: true });
  await p.click('#mode button[data-m="mtt"]'); await p.waitForTimeout(600);
  console.log('tournament start:', await p.textContent('#presets .chip.on'), '| prizes:', await p.inputValue('#prizes'), '| opens:', await p.inputValue('#opens'), '| rake panel hidden:', !(await p.isVisible('#rakePanel')));
  await p.click('#presets .chip:nth-child(3)'); await p.waitForTimeout(600);   // Bubble, 4 left
  console.log('stacks:', await p.$$eval('#setFelt input', a => a.map(x => x.value).join(',')), '| shares:', await p.$$eval('#setFelt .sh', a => a.map(x => x.textContent).join(' | ')));
  // type a stack, then click a chip straight after (the lost-click case), then prizes by quick button
  await p.fill('#setFelt input[data-seat="1"]', '11'); await p.click('#prizeQuick .chip:nth-child(1)'); await p.waitForTimeout(500);
  await p.fill('#opens', '2, 2.3, 3'); await p.dispatchEvent('#opens', 'change'); await p.fill('#threads', '2'); await p.dispatchEvent('#threads', 'change'); await p.click('#runFor .chip:nth-child(1)'); await p.waitForTimeout(700);
  console.log('after edits: stacks', await p.$$eval('#setFelt input', a => a.map(x => x.value).join(',')), '| note:', await p.textContent('#icmNote'), '| est:', await p.textContent('#est'), '| name:', await p.getAttribute('#name', 'placeholder'));
  await p.screenshot({ path: out + '/mtt_setup.png', fullPage: true });
  await p.click('#go'); await p.waitForTimeout(45000); console.log('solve:', await p.textContent('#solveMsg'), '|', (await p.textContent('#stats')).slice(0, 230));
  await p.screenshot({ path: out + '/mtt_solve.png', fullPage: true });
  await p.click('#viewBtn'); await p.waitForTimeout(1200); await p.hover('.cell[data-n="A8o"]'); await p.waitForTimeout(200);
  console.log('root:', await p.textContent('#sumTitle'), '|', await p.textContent('#acts')); console.log('hand:', (await p.textContent('#hand')).slice(0, 260));
  console.log('spots listed:', await p.$$eval('.ov', a => a.length), '| first three:', await p.$$eval('.ov .l', a => a.slice(0, 3).map(x => x.textContent).join(' || ')));
  await p.click('#modes .chip:nth-child(2)'); await p.waitForTimeout(300); await p.hover('.cell[data-n="A8o"]'); await p.screenshot({ path: out + '/mtt_res.png', fullPage: true });
  await p.click('.ov:nth-child(3)'); await p.waitForTimeout(600); console.log('jumped to:', await p.textContent('#sumTitle'), '| line:', await p.textContent('#crumbs'), '| acts:', await p.textContent('#acts'));
  await p.screenshot({ path: out + '/mtt_res2.png', fullPage: true });
  await p.selectOption('#ovSeat', { index: 1 }); await p.waitForTimeout(300); console.log('filtered to one seat:', await p.$$eval('.ov', a => a.length), 'rows');
  await p.click('#acts .act:last-child'); await p.waitForTimeout(500); console.log('after last action:', await p.textContent('#sumTitle'), '|', (await p.textContent('#resFelt')).slice(0, 160));
  await p.click('#crumbs .crumb:first-child'); await p.waitForTimeout(400); console.log('back at start:', await p.textContent('#sumTitle'));
  await p.click('.tab[data-tab="solve"]'); await p.click('#stopBtn'); await p.waitForTimeout(3500); console.log('stopped:', await p.textContent('#solveMsg'));
  await p.click('.tab[data-tab="lib"]'); await p.waitForTimeout(500); console.log('saved:', await p.textContent('#libList'));
  await p.click('#libList [data-open]'); await p.waitForTimeout(2500); console.log('reopened:', await p.textContent('#sumTitle'));
  // push or fold tournament, then back to cash
  await p.click('.tab[data-tab="setup"]'); await p.click('#presets .chip:nth-child(5)'); await p.waitForTimeout(500); console.log('push/fold start: sizes hidden', !(await p.isVisible('#opens')), '| est:', await p.textContent('#est'));
  await p.fill('#prizes', 'fifty'); await p.dispatchEvent('#prizes', 'change'); await p.waitForTimeout(300); console.log('bad prizes:', await p.textContent('#icmNote'));
  await p.click('#mode button[data-m="cash"]'); await p.waitForTimeout(600); console.log('cash again:', await p.textContent('#presets .chip.on'), '| opens', await p.inputValue('#opens'), '| rake', await p.inputValue('#rakePct'), '| prizes hidden', !(await p.isVisible('#prizePanel')), '| est:', await p.textContent('#est'));
  await p.setViewportSize({ width: 420, height: 900 }); await p.click('#mode button[data-m="mtt"]'); await p.waitForTimeout(500); await p.screenshot({ path: out + '/mtt_setup_narrow.png', fullPage: true });
  console.log('errors:', JSON.stringify(errs)); await b.close();
})();
