// Loads every example twin in headless Chromium and walks all screens. Fails on any page or console error.
import { chromium } from 'playwright';
import { spawn } from 'node:child_process';
import { readdirSync } from 'node:fs';

const port = 8765;
const server = spawn('python3', ['-m', 'http.server', String(port)], { cwd: new URL('../../', import.meta.url), stdio: 'ignore' });
await new Promise((r) => setTimeout(r, 800));

const examples = readdirSync(new URL('../../contracts/examples/', import.meta.url)).filter((f) => f.endsWith('.json')).map((f) => f.replace('.json', ''));
const browser = await chromium.launch();
const page = await browser.newPage();
const errors = [];
page.on('pageerror', (e) => errors.push(e.message));
page.on('console', (m) => { if (m.type() === 'error' && !m.text().includes('Failed to load resource')) errors.push(m.text()); });
page.on('requestfailed', (r) => { if (!r.url().includes('fonts.g')) errors.push(`request failed: ${r.url()}`); });
await page.route('https://fonts.googleapis.com/**', (route) => route.abort());

await page.goto(`http://localhost:${port}/src/Cube.Simulator/`);
await page.waitForSelector('.scr');
for (const name of examples) {
  await page.selectOption('#twin', name);
  await page.waitForTimeout(200);
  await page.focus('#screen');
  for (const key of ['ArrowRight', 'ArrowRight', 'ArrowRight', 'ArrowRight', 'ArrowRight', 'ArrowDown', 'ArrowRight', 'Enter', 'Escape']) {
    await page.keyboard.press(key);
  }
  console.log(`${name}: ok`);
}
await browser.close();
server.kill();
if (errors.length) { console.error(errors.join('\n')); process.exit(1); }
