// The website's icon: the home page's red sun behind its pen line of mountains (fouronthefjord.org, which has a copy of both files).
// icon.png is for a browser's tab, where only a thick plain line survives 16 px; icon-phone.png, for a home screen, has the wobble and the
// hatching, and square corners because the phone rounds them. Committed, so nothing here runs in a normal build. Needs Playwright:
//     node web/tools/make_icon.mjs
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
const { chromium } = createRequire(import.meta.url)('playwright');

const PAPER = '#f3f6f6', INK = '#1d2a3a', SUN = '#e5533a';
const icon = ({ corner, sun, line, width, hatch }) => `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" style="display:block;width:100vw">
<clipPath id="c"><rect width="64" height="64" rx="${corner}"/></clipPath><g clip-path="url(#c)" fill="none" stroke-linecap="round" stroke-linejoin="round">
<rect width="64" height="64" fill="${PAPER}"/><circle cx="${sun[0]}" cy="${sun[1]}" r="${sun[2]}" fill="${SUN}"/>
<path d="${line}V70H-6Z" fill="${PAPER}"/><path d="${hatch}" stroke="${INK}" stroke-width="1.2"/><path d="${line}" stroke="${INK}" stroke-width="${width}"/></g></svg>`;

const ICONS = [
  { file: 'icon.png', side: 96, corner: 10, sun: [24, 23, 18], width: 6, hatch: '', line: 'M-6 60L17 39L35 57L53 20L70 56' },
  { file: 'icon-phone.png', side: 192, corner: 0, sun: [23, 22, 16], width: 4.2,
    line: 'M-6 60Q-1 54 3 51Q6 46 9 44Q13 38 16.5 38Q20 40 23 44Q27 47 30 51Q34 57 36 56Q39 54 40 48Q44 41 45 36Q48 30 49 25Q51 19 53 19.5Q55 23 58 26Q59 32 62 35Q64 41 70 46',
    hatch: 'M20.5 45L15 57M25 49L19.5 60M29.5 53.5L25 62M54 27L47.5 41M57.5 31L49.5 48M60 37L52 54M63 42L55 59' },
];

const browser = await chromium.launch();
for (const i of ICONS) {
  const page = await browser.newPage({ viewport: { width: i.side, height: i.side } });
  await page.setContent(`<body style="margin:0">${icon(i)}`);
  await page.screenshot({ path: fileURLToPath(new URL(`../www/img/${i.file}`, import.meta.url)), omitBackground: true });
}
await browser.close();
