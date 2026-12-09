// Renders the poster stills from the live 3D scenes (dev server, /render)
// and writes AVIF + WebP sizes to public/media. Run: node scripts/posters.mjs [baseUrl]
import { createRequire } from "node:module";
const { chromium } = createRequire(import.meta.url)("playwright");
import sharp from "sharp";
import { mkdirSync } from "node:fs";

const base = process.argv[2] ?? "http://localhost:3100";
const out = new URL("../public/media/", import.meta.url).pathname;
mkdirSync(out, { recursive: true });

const shots = [
  { name: "hero-wide", url: "/render?v=hero&p=0.56", w: 1280, h: 711, sizes: [1280, 1920, 2560] },
  { name: "hero-narrow", url: "/render?v=hero&p=0.56", w: 640, h: 480, sizes: [640, 960, 1280] },
  { name: "roof-still", url: "/render?v=roof&p=0.64", w: 800, h: 500, sizes: [960, 1600] },
  { name: "dock-whole", url: "/render?v=product", w: 700, h: 525, sizes: [800, 1400] },
  { name: "dock-parts", url: "/render?v=product&explode=1", w: 700, h: 525, sizes: [800, 1400] },
  { name: "og", url: "/render?v=hero&p=0.56", w: 600, h: 315, sizes: [] },
];

const browser = await chromium.launch({ args: ["--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"] });
const only = process.argv[3]?.split(",");
for (const s of shots.filter((x) => !only || only.includes(x.name))) {
  const page = await browser.newPage({ viewport: { width: s.w, height: s.h }, deviceScaleFactor: 2 });
  page.on("pageerror", (e) => console.error(s.name, e.message));
  await page.goto(base + s.url, { waitUntil: "networkidle" });
  await page.waitForSelector("canvas", { timeout: 60000 });
  await page.waitForTimeout(4000);
  const png = await page.screenshot({ type: "png" });
  await page.close();
  if (s.name === "og") {
    await sharp(png).resize(1200, 630).jpeg({ quality: 82, mozjpeg: true }).toFile(out + "og.jpg");
    console.log("og.jpg");
    continue;
  }
  for (const w of s.sizes) {
    const img = sharp(png).resize({ width: w });
    await img.clone().avif({ quality: 52, effort: 6 }).toFile(`${out}${s.name}-${w}.avif`);
    await img.clone().webp({ quality: 76 }).toFile(`${out}${s.name}-${w}.webp`);
    console.log(`${s.name}-${w}`);
  }
}
await browser.close();
