import {createHash, randomUUID} from 'node:crypto';
import {mkdir, readFile, rename, rm, writeFile} from 'node:fs/promises';
import path from 'node:path';
import {pathToFileURL} from 'node:url';
import {parseArgs} from 'node:util';
import sharp from 'sharp';
import verifier from '../../scripts/verify-native-equipment-review.cjs';

const {compareEquipmentReviews, verifyPackagedSource} = verifier;
const REPORT_CONTRAST = 4;
const PIXEL_DELTA_THRESHOLD = 8;

async function readRgbFrame(directory, frame) {
  const input = await readFile(path.join(directory, frame.image));
  if (createHash('sha256').update(input).digest('hex') !== frame.sha256) {
    throw new Error(`${frame.image} changed after its capture was verified`);
  }
  const image = sharp(input, {limitInputPixels: frame.width * frame.height, failOn: 'warning'});
  const metadata = await image.metadata();
  if (metadata.format !== 'png' || (metadata.pages ?? 1) !== 1) {
    throw new Error(`${frame.image} must be a single PNG frame`);
  }
  const {data, info} = await image.toColourspace('srgb').removeAlpha().raw().toBuffer({resolveWithObject: true});
  if (info.width !== frame.width || info.height !== frame.height || info.channels !== 3) {
    throw new Error(`${frame.image} could not be decoded at its verified resolution`);
  }
  return data;
}

function measureDifference(baseline, candidate) {
  const totalPixels = baseline.length / 3;
  const difference = Buffer.alloc(totalPixels);
  let changedPixels = 0;
  let pixelsAtOrAboveThreshold = 0;
  let channelDeltaSum = 0;
  let largestChannelDelta = 0;
  for (let index = 0; index < totalPixels; index++) {
    const offset = 3 * index;
    const red = Math.abs(candidate[offset] - baseline[offset]);
    const green = Math.abs(candidate[offset + 1] - baseline[offset + 1]);
    const blue = Math.abs(candidate[offset + 2] - baseline[offset + 2]);
    const delta = Math.max(red, green, blue);
    difference[index] = Math.min(255, delta * REPORT_CONTRAST);
    changedPixels += Number(delta > 0);
    pixelsAtOrAboveThreshold += Number(delta >= PIXEL_DELTA_THRESHOLD);
    channelDeltaSum += red + green + blue;
    largestChannelDelta = Math.max(largestChannelDelta, delta);
  }
  return {
    difference,
    metrics: {
      totalPixels,
      changedPixels,
      pixelsAtOrAboveThreshold,
      meanAbsoluteChannelDelta: channelDeltaSum / baseline.length,
      largestChannelDelta,
    },
  };
}

function pngDataUrl(data) {
  return `data:image/png;base64,${data.toString('base64')}`;
}

function pngImage(data, {width, height}, channels) {
  return sharp(data, {raw: {width, height, channels}}).png().toBuffer();
}

function renderPair({model, station, metrics}, pictures, frame) {
  const figure = (data, label) => `<figure><img width="${frame.width}" height="${frame.height}" loading="lazy"
    src="${pngDataUrl(data)}" alt="${model} ${station.toLowerCase()} ${label.toLowerCase()}"><figcaption>${label}</figcaption></figure>`;
  const percent = (100 * metrics.pixelsAtOrAboveThreshold / metrics.totalPixels).toFixed(2);
  return `<section><h2>${model} · ${station}</h2><p>${percent}% of pixels changed by at least ${PIXEL_DELTA_THRESHOLD}/255 in one channel ·
    Mean absolute RGB change ${metrics.meanAbsoluteChannelDelta.toFixed(3)}/255</p>
    <div class="frames">${figure(pictures[0], 'Baseline')}${figure(pictures[1], 'Candidate')}${figure(pictures[2], 'Difference')}</div></section>`;
}

function renderReport(report, sections) {
  const source = sha => sha ?? 'Unstamped capture';
  return `<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:; style-src 'unsafe-inline'">
<title>VEILPOINT equipment capture comparison</title><style>
  :root { color-scheme: dark; font: 16px/1.5 system-ui, sans-serif; background: #15181e; color: #f0f2f5; }
  body { max-width: 100rem; margin: auto; padding: clamp(1rem, 3vw, 3rem); }
  header, section { padding-bottom: 1.5rem; border-bottom: 1px solid #454c58; }
  h1, h2, p { margin: .6rem 0; } p, figcaption, dt { color: #c5ccd6; }
  dl { display: grid; grid-template-columns: max-content minmax(0, 1fr); gap: .25rem 1rem; }
  dd { margin: 0; overflow-wrap: anywhere; }
  .frames { display: grid; grid-template-columns: repeat(auto-fit, minmax(min(100%, 16rem), 1fr)); gap: 1rem; }
  figure { margin: 0; } img { display: block; width: 100%; height: auto; background: #080a0d; }
  figcaption { padding-top: .35rem; }
</style></head><body><header><h1>Equipment capture comparison</h1>
<dl><dt>Baseline</dt><dd><code>${source(report.baselineSourceSha)}</code></dd>
<dt>Candidate</dt><dd><code>${source(report.candidateSourceSha)}</code></dd></dl>
<p>Aligned captures use the same camera and graphics settings. The difference view shows the largest absolute sRGB channel change at each pixel, brightened ${REPORT_CONTRAST}×. Black means identical RGB values.</p>
</header><main>${sections.join('\n')}</main></body></html>\n`;
}

export async function writeEquipmentVisualReport(candidateDirectory, baselineDirectory, output, options = {}) {
  if (path.extname(output).toLowerCase() !== '.html') throw new Error('The report output must be an HTML file');
  const checked = compareEquipmentReviews(candidateDirectory, baselineDirectory);
  if (options.candidatePackage !== undefined) verifyPackagedSource(checked, options.candidatePackage);
  if (options.baselinePackage !== undefined) verifyPackagedSource(checked.baseline, options.baselinePackage);

  const report = {candidateSourceSha: checked.sourceSha, baselineSourceSha: checked.baseline.sourceSha,
    threshold: PIXEL_DELTA_THRESHOLD, pairs: []};
  const sections = [];
  for (const [index, pair] of checked.baseline.pairs.entries()) {
    const frame = checked.frames[index];
    const [baseline, candidate] = await Promise.all([
      readRgbFrame(baselineDirectory, {...frame, image: pair.baselineImage, sha256: pair.baselineSha256}),
      readRgbFrame(candidateDirectory, frame),
    ]);
    const {difference, metrics} = measureDifference(baseline, candidate);
    const pictures = await Promise.all([pngImage(baseline, frame, 3), pngImage(candidate, frame, 3), pngImage(difference, frame, 1)]);
    const result = {...pair, metrics};
    report.pairs.push(result);
    sections.push(renderPair(result, pictures, frame));
  }
  await mkdir(path.dirname(output), {recursive: true});
  const temporary = `${output}.${randomUUID()}.tmp`;
  try {
    await writeFile(temporary, renderReport(report, sections), {encoding: 'utf8', flag: 'wx'});
    await rename(temporary, output);
  } finally {
    await rm(temporary, {force: true});
  }
  return report;
}

if (process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href) {
  try {
    const {positionals, values} = parseArgs({allowPositionals: true, options: {
      output: {type: 'string'}, package: {type: 'string'}, 'baseline-package': {type: 'string'},
    }});
    const [candidate, baseline] = positionals;
    if (positionals.length !== 2 || !values.output) {
      throw new Error('Usage: node tools/game-dev/equipment-visual-report.mjs <candidate> <baseline> --output <report.html> [--package <BUILD_INFO.json>] [--baseline-package <BUILD_INFO.json>]');
    }
    const report = await writeEquipmentVisualReport(candidate, baseline, values.output, {
      candidatePackage: values.package, baselinePackage: values['baseline-package'],
    });
    process.stdout.write(`${JSON.stringify(report, null, 2)}\n`);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
