import assert from 'node:assert/strict';
import {execFile} from 'node:child_process';
import {createHash} from 'node:crypto';
import fs from 'node:fs/promises';
import os from 'node:os';
import path from 'node:path';
import {test} from 'node:test';
import {fileURLToPath} from 'node:url';
import {promisify} from 'node:util';
import sharp from 'sharp';
import {writeEquipmentVisualReport} from './equipment-visual-report.mjs';

const width = 1280;
const height = 720;
const raw = {width, height, channels: 3};
const totalPixels = width * height;
const input = Buffer.alloc(totalPixels * raw.channels, 20);
const baselinePng = await sharp(input, {raw}).png().toBuffer();
const source = {baseline: 'a'.repeat(40), candidate: 'b'.repeat(40)};

async function writeSet(folder, sourceSha, images = new Map()) {
  await fs.mkdir(folder);
  for (const [station, exposureEV] of [['Daylight', 14], ['Shade', 12], ['Interior', 9]]) {
    for (const model of ['AKM', 'M4A1']) {
      const name = `Equipment-${model}-${station}`;
      const png = images.get(name) ?? baselinePng;
      const receipt = {schema: 'veilpoint-equipment-capture-v1', model, station, exposureEV, width, height,
        image: `${name}.png`, imageSha1: createHash('sha1').update(png).digest('hex'), horizontalFovDegrees: 92,
        engineVersion: '5.8.4', sourceSha, camera: {xCm: exposureEV * 100, yCm: 0, zCm: 150, pitch: 0, yaw: 0, roll: 0},
        scalability: {resolutionPercent: 100, viewDistance: 3, antiAliasing: 3, globalIllumination: 3, reflections: 3,
          shadows: 3, postProcessing: 3, textures: 3, effects: 3, foliage: 3, shading: 3, landscape: 3}};
      await Promise.all([
        fs.writeFile(path.join(folder, receipt.image), png),
        fs.writeFile(path.join(folder, `${name}.json`), JSON.stringify(receipt)),
      ]);
    }
  }
}

async function reviewFixture(t, images) {
  const dir = await fs.mkdtemp(path.join(os.tmpdir(), 'vp-equipment-visual-report-'));
  t.after(() => fs.rm(dir, {recursive: true, force: true}));
  const baseline = path.join(dir, 'baseline');
  const candidate = path.join(dir, 'candidate');
  await Promise.all([writeSet(baseline, source.baseline), writeSet(candidate, source.candidate, images)]);
  return {dir, baseline, candidate, output: path.join(dir, 'review.html')};
}

test('equipment report counts decoded pixels and renders only the verified pairs', async t => {
  const revised = Buffer.from(input);
  revised[0] = 30;
  revised[1] = 19;
  const pixelChange = await sharp(revised, {raw}).png().toBuffer();
  const encodingOnly = await sharp(input, {raw}).png({compressionLevel: 0}).toBuffer();
  const fixture = await reviewFixture(t, new Map([
    ['Equipment-AKM-Daylight', pixelChange], ['Equipment-M4A1-Shade', encodingOnly],
  ]));
  const report = await writeEquipmentVisualReport(fixture.candidate, fixture.baseline, fixture.output);
  assert.equal(report.candidateSourceSha, source.candidate);
  assert.equal(report.baselineSourceSha, source.baseline);
  assert.equal(report.pairs.length, 6);
  assert.deepEqual(report.pairs[0].metrics, {totalPixels, changedPixels: 1, pixelsAtOrAboveThreshold: 1,
    meanAbsoluteChannelDelta: 11 / (totalPixels * 3), largestChannelDelta: 10});
  const reencoded = report.pairs.find(pair => pair.model === 'M4A1' && pair.station === 'Shade');
  assert.equal(reencoded.samePngBytes, false);
  assert.equal(reencoded.metrics.changedPixels, 0);
  assert.notEqual(reencoded.baselineSha256, reencoded.candidateSha256);

  const document = await fs.readFile(fixture.output, 'utf8');
  const pictures = [...document.matchAll(/src="data:image\/png;base64,([\w+/=]+)"/g)];
  assert.equal(pictures.length, 18);
  assert.match(document, /Content-Security-Policy/);
  const difference = await sharp(Buffer.from(pictures[2][1], 'base64')).raw().toBuffer();
  assert.equal(difference[0], 40);
  assert.equal(difference.at(-1), 0);
});

test('equipment report refuses corrupt raster data and leaves the last output intact', async t => {
  const corrupt = Buffer.from(baselinePng);
  const idat = corrupt.indexOf('IDAT');
  assert.ok(idat > 0);
  corrupt[idat + 4] ^= 0xff;
  const fixture = await reviewFixture(t, new Map([['Equipment-AKM-Interior', corrupt]]));
  await fs.writeFile(fixture.output, 'Previous visual report');
  await assert.rejects(writeEquipmentVisualReport(fixture.candidate, fixture.baseline, fixture.output), /png|vips/i);
  assert.equal(await fs.readFile(fixture.output, 'utf8'), 'Previous visual report');
});

test('equipment report verifies both package receipts before generating its output', async t => {
  const fixture = await reviewFixture(t);
  const candidatePackage = path.join(fixture.dir, 'candidate-build.json');
  const baselinePackage = path.join(fixture.dir, 'baseline-build.json');
  const receipt = {schema: 'veilpoint-packaged-build-v1', engine: '5.8'};
  const saveReceipt = (file, sourceSha) => fs.writeFile(file, `\uFEFF${JSON.stringify({...receipt, sourceSha})}`);
  await Promise.all([saveReceipt(candidatePackage, source.candidate), saveReceipt(baselinePackage, source.candidate)]);
  const options = {candidatePackage, baselinePackage};
  await assert.rejects(writeEquipmentVisualReport(fixture.candidate, fixture.baseline, fixture.output, options), /Captures must use package b{40}.*Found a{40}/);
  await assert.rejects(fs.stat(fixture.output), {code: 'ENOENT'});
  await saveReceipt(baselinePackage, source.baseline);
  const report = await writeEquipmentVisualReport(fixture.candidate, fixture.baseline, fixture.output, options);
  assert.ok(report.pairs.every(pair => pair.samePngBytes && pair.metrics.changedPixels === 0));
});

test('equipment report command writes a self-contained report and returns the metrics as JSON', async t => {
  const fixture = await reviewFixture(t);
  const script = fileURLToPath(new URL('./equipment-visual-report.mjs', import.meta.url));
  const output = path.join(fixture.dir, 'equipment reports', 'visual comparison.html');
  const {stdout} = await promisify(execFile)(process.execPath,
    [script, fixture.candidate, fixture.baseline, '--output', output], {timeout: 15000});
  assert.equal(JSON.parse(stdout).pairs.length, 6);
  assert.match(await fs.readFile(output, 'utf8'), /<title>VEILPOINT equipment capture comparison<\/title>/);
});
