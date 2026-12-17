// Squid screen: dollars entry, limps switched on, a set of vanilla states run one after another, pause and carry on, a progressive solve.
// usage: start the app with --no-browser --port 8790 in an empty folder, then: node tools/uitest4.js <folder for screenshots>
const { chromium } = require('/opt/npm-tools/node_modules/playwright');
(async () => {
  const out = process.argv[2];
  const b = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox', '--no-proxy-server'] });
  const p = await b.newPage({ viewport: { width: 1280, height: 1100 } }); const errs = [];
  p.on('pageerror', e => errs.push('pageerror ' + e.message)); p.on('console', m => { if (m.type() == 'error') errs.push('console ' + m.text()); });
  p.on('dialog', d => d.accept('1'));
  await p.goto('http://localhost:8790/'); await p.evaluate(() => localStorage.clear()); await p.reload(); await p.waitForTimeout(600);
  await p.click('#players .chip:nth-child(2)'); await p.fill('#stack', '15'); await p.check('#pushFold'); await p.fill('#rakePct', '0'); await p.fill('#threads', '2');
  console.log('limp before:', await p.textContent('#limp .chip.on'));
  await p.click('#squidBox summary'); await p.fill('#squidUsd', '500'); await p.fill('#bbUsd', '100'); await p.click('#squidHave .chip:nth-child(2)'); await p.waitForTimeout(400);
  console.log('penalty bb:', await p.inputValue('#squid'), '| limp after:', await p.textContent('#limp .chip.on'), '| holders on:', await p.textContent('#squidHave .chip.on'), '| name:', await p.getAttribute('#name', 'placeholder'));
  console.log('info:', await p.textContent('#squidInfo'), '| open size now:', await p.inputValue('#opens'), '| chop box:', await p.isChecked('#squidChop'));
  console.log('single config:', await p.evaluate(() => { const c = config(); return JSON.stringify({ squidGame: c.squidGame, jamBelow: c.jamBelow, limpMode: c.limpMode }); }));
  await p.click('#squidHave .chip:nth-child(2)'); await p.click('#squidSet .chip:nth-child(1)'); await p.click('#squidSet .chip:nth-child(2)'); await p.waitForTimeout(300);
  console.log('set:', await p.textContent('#squidSet'), '|', await p.textContent('#setEst'));
  await p.screenshot({ path: out + '/ui4_setup.png', fullPage: true });
  await p.evaluate(() => { ST.runFor = 5; }); await p.click('#setGo'); await p.waitForTimeout(3000);
  console.log('t+3s:', await p.textContent('#solveTitle'), '|', await p.textContent('#queueBox'));
  await p.screenshot({ path: out + '/ui4_set.png', fullPage: true });
  await p.waitForTimeout(6000); console.log('t+9s:', await p.textContent('#solveTitle'), '|', await p.textContent('#queueBox'));
  await p.click('#stopBtn'); await p.waitForTimeout(4000); console.log('stopped:', await p.textContent('#solveMsg'), '|', await p.textContent('#queueBox'));
  await p.waitForTimeout(4000); console.log('still paused:', await p.textContent('#solveTitle'), '|', await p.textContent('#queueBox'));
  await p.click('#qGo'); await p.waitForTimeout(16000); console.log('after carry on:', await p.textContent('#solveTitle'), '|', await p.textContent('#solveMsg'), '| queue box shown:', await p.isVisible('#queueBox'));
  const lib = await p.evaluate(async () => (await (await fetch('/list')).json()).map(x => x.name + ' ' + JSON.stringify(x.config.squidGame.have) + ' ' + x.deals));
  console.log('saved:', JSON.stringify(lib, null, 1));
  // progressive
  await p.click('.tab[data-tab="setup"]'); await p.click('#squidType .chip:nth-child(2)'); await p.waitForTimeout(300); await p.fill('#squidTotal', '4'); await p.fill('#squidCounts input[data-sq="0"]', '2'); await p.click('#squidRising .chip:nth-child(2)'); await p.waitForTimeout(400);
  console.log('progressive info:', await p.textContent('#squidInfo'), '| set box shown:', await p.isVisible('#squidSetBox'), '| name:', await p.getAttribute('#name', 'placeholder'));
  console.log('progressive config:', await p.evaluate(() => JSON.stringify(config().squidGame)));
  await p.screenshot({ path: out + '/ui4_prog.png', fullPage: true });
  await p.click('#go'); await p.waitForTimeout(7000); await p.click('#viewBtn'); await p.waitForTimeout(800); console.log('progressive root:', await p.textContent('#sumTitle'), '|', await p.textContent('#acts'));
  await p.reload(); await p.waitForTimeout(800); console.log('after reload, counts:', await p.inputValue('#squidCounts input[data-sq="0"]'), '| type:', await p.textContent('#squidType .chip.on'));
  // charts tab on the loaded solve
  await p.click('.tab[data-tab="charts"]'); await p.waitForTimeout(2500); console.log('charts:', (await p.textContent('#chartsBox')).replace(/\s+/g, ' ').slice(0, 170), '| cells:', await p.$$eval('#chartsBox .cc', a => a.length));
  await p.screenshot({ path: out + '/ui4_charts.png', fullPage: true });
  console.log('errors:', JSON.stringify(errs)); await b.close();
})();
