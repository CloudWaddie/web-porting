const assert = require('node:assert/strict');
const { chromium } = require(process.env.TOOLKIT_PLAYWRIGHT || 'playwright');

async function main() {
  const root = process.env.TOOLKIT_URL || 'http://localhost:3000/';
  const browser = await chromium.launch({
    executablePath: process.env.TOOLKIT_CHROMIUM,
    headless: true
  });
  try {
    const page = await browser.newPage({ viewport: { width: 1100, height: 850 } });
    const errors = [];
    page.on('pageerror', error => errors.push(error.message));
    await page.goto(root);

    await page.getByRole('button', { name: 'Play Cave Story' }).click();
    const runtime = page.frameLocator('iframe[title="Cave Story"]');
    await runtime.locator('#canvas').waitFor();
    const game = page.frames().find(frame => frame.url().endsWith('/runtime/'));
    assert.ok(game);
    await game.waitForFunction(() => window.runtimeStats?.frames > 30, null, { timeout: 120_000 });
    await runtime.locator('#canvas').click({ force: true });
    const audioDeadline = Date.now() + 120_000;
    while (Date.now() < audioDeadline && await game.evaluate(() => runtimeStats.audioPeak <= 0.001)) {
      await page.waitForTimeout(2000);
      await runtime.locator('#canvas').click({ force: true });
      await page.keyboard.down('z');
      await page.waitForTimeout(160);
      await page.keyboard.up('z');
    }
    assert.ok(await game.evaluate(() => runtimeStats.audioPeak > 0.001), 'Cave Story audio was silent');
    console.log('Cave Story rendered and played non-silent browser audio.');
    await page.getByRole('button', { name: 'Stop' }).click();
    assert.equal(await page.locator('iframe').count(), 0);

    for (const name of ['Mindustry', 'OpenTTD']) {
      await page.getByRole('button', { name, exact: true }).click();
      const canvas = page.frameLocator('iframe[title="' + name + '"]').locator('canvas').first();
      await canvas.waitFor({ timeout: 90_000 });
      assert.ok((await canvas.boundingBox()).width > 0);
      await page.getByRole('button', { name: 'Stop' }).click();
      assert.equal(await page.locator('iframe').count(), 0);
      console.log(name + ' loaded through its profile.');
    }
    assert.deepEqual(errors, []);
  } finally {
    await browser.close();
  }
}

main().catch(error => { console.error(error); process.exitCode = 1; });
