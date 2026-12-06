'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {test} = require('node:test');
const {deflateSync} = require('node:zlib');
const {crc32} = require('../scripts/package-offline-demo.cjs');
const {verifyEquipmentReview} = require('../scripts/verify-native-equipment-review.cjs');

function pngChunk(name, data) {
  const body = Buffer.concat([Buffer.from(name), data]);
  const chunk = Buffer.alloc(body.length + 8);
  chunk.writeUInt32BE(data.length, 0);
  body.copy(chunk, 4);
  chunk.writeUInt32BE(crc32(body), chunk.length - 4);
  return chunk;
}

function png(width, height) {
  const header = Buffer.alloc(13);
  header.writeUInt32BE(width, 0);
  header.writeUInt32BE(height, 4);
  header[8] = 8;
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), pngChunk('IHDR', header),
    pngChunk('IDAT', deflateSync(Buffer.alloc((width + 1) * height))), pngChunk('IEND', Buffer.alloc(0))]);
}

const REVIEW_PNG = png(1280, 720);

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
        image: `${name}.png`, horizontalFovDegrees: 92, engineVersion: '5.8.4-58902052', sourceSha: 'a'.repeat(40),
        width: 1280, height: 720, camera: {xCm: exposureEV, yCm: 1, zCm: 150, pitch: -3, yaw: 0, roll: 0},
        scalability: {resolutionPercent: 100, antiAliasing: 3, globalIllumination: 3, reflections: 3,
          shadows: 3, postProcessing: 3, textures: 3}};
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
  await t.test('non-adjacent screenshot', sub => {
    const {dir} = captures(sub, receipt => { receipt.image = `../${receipt.image}`; });
    assert.throws(() => verifyEquipmentReview(dir), /adjacent PNG/);
  });
});
