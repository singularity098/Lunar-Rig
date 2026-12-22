#!/usr/bin/env node
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098
//
// Renders resources/logo/lunar-rig*.svg to PNGs beside them, on a transparent background, HEIGHT px high (a browser
// draws SVG faithfully). lunar-rig.svg is also rendered in layers for the plugin (tools/embed_logo.py embeds them), all
// the same size so they line up: lunar-rig-mark.png, the open ring alone in white (the UI tints it with the theme's
// highlight colour), lunar-rig-mark-iris.png, the ring in its own gradient (the Iris theme shows it as it is), and
// lunar-rig-wordmark.png, the letters alone. The others are for the README and elsewhere.
//
// Needs Node and Playwright with Chromium. Run from the repository root: node tools/render_logo.js
const fs = require('fs');
const path = require('path');
const { chromium } = require('playwright');

const DIR = path.join(__dirname, '..', 'resources', 'logo');
const HEIGHT = 320; // the top bar draws it ~70 logical px high, so this covers 4x scaling

(async () => {
    const browser = await chromium.launch();
    const jobs = [];
    for (const name of fs.readdirSync(DIR).filter((f) => /^lunar-rig.*\.svg$/.test(f))) {
        const svg = fs.readFileSync(path.join(DIR, name), 'utf8');
        jobs.push([name.replace(/\.svg$/, '.png'), svg]);
        if (name === 'lunar-rig.svg') {
            const mark = svg.replace(/<g id="wordmark"[\s\S]*?<\/g>/, '');
            jobs.push(['lunar-rig-mark.png', mark.replace(/stop-color="[^"]*"/g, 'stop-color="#ffffff"')]);
            jobs.push(['lunar-rig-mark-iris.png', mark]);
            jobs.push(['lunar-rig-wordmark.png', svg.replace(/<g id="mark"[\s\S]*?<\/g>/, '')]);
        }
    }
    for (const [png, svg] of jobs) {
        const [, , vw, vh] = svg.match(/viewBox="([^"]+)"/)[1].split(/\s+/).map(Number);
        const width = Math.round(HEIGHT * vw / vh);
        const page = await browser.newPage({ viewport: { width, height: HEIGHT } });
        await page.setContent(`<html><body style="margin:0;background:transparent">${
            svg.replace('<svg ', `<svg width="${width}" height="${HEIGHT}" `)}</body></html>`);
        const out = path.join(DIR, png);
        await page.screenshot({ path: out, omitBackground: true });
        console.log(`${path.relative(process.cwd(), out)}: ${width}x${HEIGHT}`);
        await page.close();
    }
    await browser.close();
})();
