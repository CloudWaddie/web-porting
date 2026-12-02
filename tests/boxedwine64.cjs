const assert = require('node:assert/strict');
const path = require('node:path');
const { chromium } = require(process.env.TOOLKIT_PLAYWRIGHT || 'playwright');

async function main() {
  const folder = process.env.TOOLKIT_TEST_FOLDER;
  const entry = process.env.TOOLKIT_TEST_EXE;
  assert.ok(folder && entry, 'Set TOOLKIT_TEST_FOLDER and TOOLKIT_TEST_EXE');
  const site = new URL(process.env.TOOLKIT_URL || 'http://localhost:3000/');
  const runner = new URL('engines/boxedwine64/', site);
  const browser = await chromium.launch({ executablePath: process.env.TOOLKIT_CHROMIUM });
  try {
    const context = await browser.newContext();
    const page = await context.newPage();
    const external = [];
    await context.route('**/*', route => {
      const request = route.request();
      if (new URL(request.url()).origin === runner.origin && request.method() !== 'POST') {
        return route.continue();
      }
      external.push(request.method());
      return route.abort();
    });
    await page.goto(runner.href);
    await page.waitForFunction(() => crossOriginIsolated, null, { timeout: 30_000 });
    await page.locator('#folder').setInputFiles(path.resolve(folder), { timeout: 120_000 });
    await page.locator('#entry').selectOption(entry);
    await page.getByRole('button', { name: 'Launch', exact: true }).click();
    const timeout = Number(process.env.TOOLKIT_BOOT_TIMEOUT_MS || 240_000);
    try {
      await page.waitForFunction(() => {
        const log = document.querySelector('#output').value;
        return /gl64 DRAW: first glDraw/.test(log);
      }, null, { timeout });
      assert.deepEqual(external, []);
      console.log('A locally selected Windows app reached a WebGL draw.');
    } catch (error) {
      console.error('Launcher status:', await page.locator('#status').textContent());
      const log = await page.locator('#output').inputValue();
      console.error(log.trim().split('\n').slice(-18).join('\n'));
      throw error;
    }
  } finally {
    await browser.close();
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
