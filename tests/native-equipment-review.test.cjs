'use strict';

const assert = require('node:assert/strict');
const {spawnSync} = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {createHash} = require('node:crypto');
const {test} = require('node:test');
const {deflateSync} = require('node:zlib');
const {crc32} = require('../scripts/package-offline-demo.cjs');
const {verifyEquipmentReview, compareEquipmentReviews} = require('../scripts/verify-native-equipment-review.cjs');

function pngChunk(name, data) {
  const body = Buffer.concat([Buffer.from(name), data]);
  const chunk = Buffer.alloc(body.length + 8);
  chunk.writeUInt32BE(data.length, 0);
  body.copy(chunk, 4);
  chunk.writeUInt32BE(crc32(body), chunk.length - 4);
  return chunk;
}

function png(width, height, shade = 0) {
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header[8] = 8;
  const data = Buffer.alloc((width + 1) * height, shade);
  for (let row = 0; row < height; row++) data[row * (width + 1)] = 0;
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), pngChunk('IHDR', header),
    pngChunk('IDAT', deflateSync(data)), pngChunk('IEND', Buffer.alloc(0))]);
}

const REVIEW_PNG = png(1280, 720);
const REVIEW_SHA1 = createHash('sha1').update(REVIEW_PNG).digest('hex');

function captures(t, update = () => {}) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'veilpoint-equipment-review-'));
  t.after(() => {
    for (const name of fs.readdirSync(dir)) fs.unlinkSync(path.join(dir, name));
    fs.rmdirSync(dir);
  });
  const files = [];
  for (const [station, exposureEV] of [['Daylight', 14], ['Shade', 12], ['Interior', 9]]) {
    for (const model of ['AKM', 'M4A1']) {
      const name = `Equipment-${model}-${station}-EV${exposureEV}00000`;
      const receipt = {schema: 'veilpoint-equipment-capture-v1', model, station, exposureEV,
        image: `${name}.png`, imageSha1: REVIEW_SHA1, horizontalFovDegrees: 92,
        engineVersion: '5.8.4-58902052', sourceSha: 'a'.repeat(40),
        width: 1280, height: 720, camera: {xCm: exposureEV, yCm: 1, zCm: 150, pitch: -3, yaw: 0, roll: 0},
        scalability: {resolutionPercent: 100, viewDistance: 3, antiAliasing: 3, globalIllumination: 3, reflections: 3,
          shadows: 3, postProcessing: 3, textures: 3, effects: 3, foliage: 3, shading: 3, landscape: 3}};
      update(receipt);
      const meta = path.join(dir, `${name}.json`);
      const image = path.join(dir, `${name}.png`);
      fs.writeFileSync(meta, JSON.stringify(receipt));
      fs.writeFileSync(image, REVIEW_PNG);
      files.push({meta,image});
    }
  }
  return {dir, files};
}

test('equipment review verifies all six receipts and hashes their adjacent images', t => {
  const {dir} = captures(t, receipt => {
    if (receipt.model === 'M4A1') receipt.camera.yaw = 360;
  });
  const result = verifyEquipmentReview(dir);
  assert.equal(result.sourceSha, 'a'.repeat(40));
  assert.deepEqual(result.frames.map(({model,station}) => `${model}/${station}`),
    ['AKM/Daylight', 'M4A1/Daylight', 'AKM/Shade', 'M4A1/Shade', 'AKM/Interior', 'M4A1/Interior']);
  assert.ok(result.frames.every(frame => /^[a-f\d]{64}$/.test(frame.sha256)));
});

test('equipment review rejects incomplete or ambiguous station sets', t => {
  const {dir, files} = captures(t);
  fs.unlinkSync(files[0].meta);
  assert.throws(() => verifyEquipmentReview(dir), /Missing capture for AKM\/Daylight/);
  const duplicate = JSON.parse(fs.readFileSync(files[1].meta, 'utf8'));
  duplicate.image = 'Equipment-duplicate.png';
  fs.writeFileSync(path.join(dir, 'Equipment-duplicate.json'), JSON.stringify(duplicate));
  fs.writeFileSync(path.join(dir, duplicate.image), REVIEW_PNG);
  assert.throws(() => verifyEquipmentReview(dir), /Multiple captures for M4A1\/Daylight/);
});

test('equipment review refuses mismatched camera, graphics and image evidence', async t => {
  await t.test('shifted camera', sub => {
    const {dir} = captures(sub, receipt => {
      if (receipt.model === 'M4A1') receipt.camera.xCm += 2;
    });
    assert.throws(() => verifyEquipmentReview(dir), /different camera positions/);
  });
  await t.test('mixed render settings', sub => {
    const {dir} = captures(sub, receipt => {
      if (receipt.model === 'M4A1') receipt.scalability.reflections = 2;
    });
    assert.throws(() => verifyEquipmentReview(dir), /different build or scalability setting/);
  });
  await t.test('incorrect PNG dimensions', sub => {
    const {dir, files} = captures(sub);
    fs.writeFileSync(files[0].image, png(640, 360));
    assert.throws(() => verifyEquipmentReview(dir), /1280 x 720/);
  });
  await t.test('replaced PNG with the same name and resolution', sub => {
    const {dir, files} = captures(sub);
    fs.writeFileSync(files[0].image, png(1280, 720, 32));
    assert.throws(() => verifyEquipmentReview(dir), /bytes do not match its capture receipt/);
  });
  await t.test('non-adjacent screenshot', sub => {
    const {dir} = captures(sub, receipt => { receipt.image = `../${receipt.image}`; });
    assert.throws(() => verifyEquipmentReview(dir), /adjacent PNG/);
  });
});

test('equipment review compares aligned screenshots across source revisions', t => {
  const baseline = captures(t);
  const candidate = captures(t, receipt => { receipt.sourceSha = 'b'.repeat(40); });
  const updated = candidate.files[0];
  const newImage = png(1280, 720, 64);
  const receipt = JSON.parse(fs.readFileSync(updated.meta, 'utf8'));
  receipt.imageSha1 = createHash('sha1').update(newImage).digest('hex');
  fs.writeFileSync(updated.image, newImage);
  fs.writeFileSync(updated.meta, JSON.stringify(receipt));

  const report = compareEquipmentReviews(candidate.dir, baseline.dir);
  assert.equal(report.sourceSha, 'b'.repeat(40));
  assert.equal(report.baseline.sourceSha, 'a'.repeat(40));
  const changed = report.baseline.pairs.filter(pair => !pair.samePngBytes);
  assert.deepEqual(changed.map(({model,station}) => `${model}/${station}`), ['AKM/Daylight']);
});

test('equipment review refuses a baseline with a different station view or shading quality', t => {
  const baseline = captures(t);
  const moved = captures(t, receipt => {
    if (receipt.station === 'Shade') receipt.camera.xCm += 10;
  });
  assert.throws(() => compareEquipmentReviews(moved.dir, baseline.dir), /does not match the baseline camera/);

  const quality = captures(t, receipt => { receipt.scalability.shading = 2; });
  assert.throws(() => compareEquipmentReviews(quality.dir, baseline.dir), /different engines or scalability settings/);
});

test('equipment review rejects different lighting labels that reuse the same viewpoint', t => {
  const {dir} = captures(t, receipt => {
    if (receipt.station === 'Shade') receipt.camera.xCm = 14;
  });
  assert.throws(() => verifyEquipmentReview(dir), /Shade repeats the Daylight camera/);
});

test('packaged equipment review verifies the exact source revision of the candidate captures', t => {
  const candidate = captures(t);
  const editor = captures(t, receipt => { delete receipt.sourceSha; });
  const script = path.join(__dirname, '../scripts/verify-native-equipment-review.cjs');
  const buildInfo = path.join(candidate.dir, 'BUILD_INFO.json');
  const verify = folder => spawnSync(process.execPath, [script, folder, '--package', buildInfo], {encoding:'utf8'});
  const receipt = {schema:'veilpoint-packaged-build-v1', engine:'5.8', sourceSha:'A'.repeat(40)};
  fs.writeFileSync(buildInfo, `\uFEFF${JSON.stringify(receipt)}`);
  const matched = verify(candidate.dir);
  assert.equal(matched.status, 0, matched.stderr);
  assert.equal(JSON.parse(matched.stdout).sourceSha, 'a'.repeat(40));
  assert.match(verify(editor.dir).stderr, /Found no package SHA/);

  fs.writeFileSync(buildInfo, JSON.stringify({...receipt, sourceSha:'b'.repeat(40)}));
  const stale = verify(candidate.dir);
  assert.equal(stale.status, 1);
  assert.match(stale.stderr, /Captures must use package b{40}/);

  fs.writeFileSync(buildInfo, JSON.stringify({...receipt, sourceSha:'a'.repeat(12)}));
  assert.match(verify(candidate.dir).stderr, /full source SHA/);
});
