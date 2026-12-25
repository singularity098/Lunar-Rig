#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// Draws the Windows installer's icon (lunar-rig.ico) and the picture on its first and last page (side.bmp) from the logo.
// Needs Node, Playwright with Chromium, and ImageMagick. Run from the repository root: node installer/windows/make_art.js
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');
const { chromium } = require('playwright');

const LOGO = path.join(__dirname, '..', '..', 'resources', 'logo');
const read = (name) => fs.readFileSync(path.join(LOGO, name), 'utf8').replace(/<\?xml[^>]*\?>/, '');

(async () => {
    const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'lunar-rig-art-'));
    const browser = await chromium.launch();
    const shoot = async (file, width, height, body, style) => {
        const page = await browser.newPage({ viewport: { width, height } });
        await page.setContent(`<style>body{margin:0;width:${width}px;height:${height}px;${style}}
            svg{display:block;width:100%;height:auto}</style>${body}`);
        await page.screenshot({ path: file, omitBackground: true });
        await page.close();
    };
    // the moon alone; it's dark, so it sits on a rounded dark tile that shows on any taskbar
    const sizes = [16, 24, 32, 48, 64, 128, 256];
    for (const s of sizes)
        await shoot(path.join(tmp, `${s}.png`), s, s, read('lunar-rig-icon.svg'),
            `background:#0b0d12;border-radius:${s * 0.18}px;box-sizing:border-box;padding:${s * 0.06}px`);
    execFileSync('convert', [...sizes.map((s) => path.join(tmp, `${s}.png`)), path.join(__dirname, 'lunar-rig.ico')]);
    // 164x314 is what the installer shows at 100% scaling; twice that stays sharp on others
    await shoot(path.join(tmp, 'side.png'), 328, 628,
        `<div style="padding:150px 44px 0">${read('lunar-rig-stacked.svg')}</div>`,
        'background:radial-gradient(circle at 50% 38%, #1b2130, #07080b 75%)');
    execFileSync('convert', [path.join(tmp, 'side.png'), '-alpha', 'off', '-type', 'truecolor', `BMP3:${path.join(__dirname, 'side.bmp')}`]);
    await browser.close();
    fs.rmSync(tmp, { recursive: true });
})();
