'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');
const {parseArgs} = require('node:util');

const MODELS = ['AKM', 'M4A1'];
const EXPOSURE = new Map([['Daylight', 14], ['Shade', 12], ['Interior', 9]]);
const GRAPHICS_FIELDS = ['resolutionPercent', 'viewDistance', 'antiAliasing', 'globalIllumination', 'reflections',
  'shadows', 'postProcessing', 'textures', 'effects', 'foliage', 'shading', 'landscape'];
const CAMERA_FIELDS = ['xCm', 'yCm', 'zCm', 'pitch', 'yaw', 'roll'];
const PNG_SIGNATURE = Buffer.from('89504e470d0a1a0a', 'hex');
const PNG_END = Buffer.from('0000000049454e44ae426082', 'hex');
const SOURCE_SHA = /^[a-f\d]{40}$/i;

function numericFields(source, fields, label) {
  const result = {};
  for (const field of fields) {
    if (!Number.isFinite(source?.[field])) throw new Error(`${label} missing numeric ${field}`);
    result[field] = source[field];
  }
  return result;
}

function readFrame(directory, receiptName) {
  const receipt = JSON.parse(fs.readFileSync(path.join(directory, receiptName), 'utf8'));
  if (receipt?.schema !== 'veilpoint-equipment-capture-v1') throw new Error(`${receiptName} has an unknown capture schema`);
  const {model, station, exposureEV, horizontalFovDegrees, engineVersion, sourceSha = null} = receipt;
  if (!MODELS.includes(model) || !EXPOSURE.has(station) || exposureEV !== EXPOSURE.get(station)) {
    throw new Error(`${receiptName} has an unexpected model, station or exposure`);
  }
  if (!Number.isFinite(horizontalFovDegrees) || Math.abs(horizontalFovDegrees - 92) > 0.1001) {
    throw new Error(`${receiptName} requires the 92 degree resting view`);
  }
  if (typeof engineVersion !== 'string' || !/^5\.8\./.test(engineVersion)
      || (sourceSha !== null && (typeof sourceSha !== 'string' || !SOURCE_SHA.test(sourceSha)))) {
    throw new Error(`${receiptName} has invalid UE 5.8 build information`);
  }
  const camera = numericFields(receipt.camera, CAMERA_FIELDS, receiptName);
  const scalability = numericFields(receipt.scalability, GRAPHICS_FIELDS, receiptName);
  const image = `${path.parse(receiptName).name}.png`;
  if (receipt.image !== image) throw new Error(`${receiptName} must refer to its adjacent PNG`);
  const png = fs.readFileSync(path.join(directory, image));
  if (png.length < 45 || !png.subarray(0, 8).equals(PNG_SIGNATURE) || png.toString('ascii', 12, 16) !== 'IHDR'
      || !png.subarray(-12).equals(PNG_END)) throw new Error(`${image} is missing a complete PNG header or end`);
  const width = png.readUInt32BE(16);
  const height = png.readUInt32BE(20);
  if (width !== 1280 || height !== 720 || width !== receipt.width || height !== receipt.height) {
    throw new Error(`${image} does not match its required 1280 x 720 receipt`);
  }
  if (createHash('sha1').update(png).digest('hex') !== receipt.imageSha1) {
    throw new Error(`${image} bytes do not match its capture receipt`);
  }
  return {model, station, exposureEV, image, width, height, horizontalFovDegrees, engineVersion,
    sourceSha: sourceSha?.toLowerCase() ?? null,
    scalability, camera, sha256: createHash('sha256').update(png).digest('hex')};
}

function sameView(a, b) {
  return Math.abs(a.horizontalFovDegrees - b.horizontalFovDegrees) <= 0.1001 && CAMERA_FIELDS.every((field, index) => {
    if (index < 3) return Math.abs(a.camera[field] - b.camera[field]) <= 0.5;
    const delta = (a.camera[field] % 360) - (b.camera[field] % 360);
    return Math.abs(delta - 360 * Math.round(delta / 360)) <= 0.15;
  });
}

function sameGraphics(a, b) {
  return a.engineVersion === b.engineVersion && GRAPHICS_FIELDS.every(field => a.scalability[field] === b.scalability[field]);
}

function verifyEquipmentReview(directory) {
  const names = fs.readdirSync(directory, {withFileTypes:true})
    .filter(entry => entry.isFile() && /^Equipment-.*\.json$/.test(entry.name)).map(entry => entry.name).sort();
  const frames = new Map();
  for (const name of names) {
    const frame = readFrame(directory, name);
    const key = `${frame.model}/${frame.station}`;
    if (frames.has(key)) throw new Error(`Multiple captures for ${key}`);
    frames.set(key, frame);
  }
  const ordered = [];
  for (const station of EXPOSURE.keys()) {
    const pair = MODELS.map(model => {
      const frame = frames.get(`${model}/${station}`);
      if (!frame) throw new Error(`Missing capture for ${model}/${station}`);
      return frame;
    });
    if (!sameView(...pair)) throw new Error(`${station} captures use different camera positions, headings or field of view`);
    ordered.push(...pair);
  }
  const {engineVersion, sourceSha, scalability} = ordered[0];
  const mismatch = ordered.find(frame => frame.sourceSha !== sourceSha || !sameGraphics(frame, ordered[0]));
  if (mismatch) throw new Error(`${mismatch.image} uses a different build or scalability setting`);
  const stationViews = ordered.filter(frame => frame.model === MODELS[0]);
  for (const [index, frame] of stationViews.entries()) {
    const repeated = stationViews.slice(0, index).find(other => sameView(frame, other));
    if (repeated) throw new Error(`${frame.station} repeats the ${repeated.station} camera`);
  }
  return {schema: 'veilpoint-equipment-review-set-v1', engineVersion, sourceSha, scalability,
    frames: ordered.map(({engineVersion: engine, sourceSha: sha, scalability: quality, ...frame}) => frame)};
}

function compareEquipmentReviews(candidateDirectory, baselineDirectory) {
  const candidate = verifyEquipmentReview(candidateDirectory);
  const baseline = verifyEquipmentReview(baselineDirectory);
  if (!sameGraphics(candidate, baseline)) throw new Error('The candidate and baseline use different engines or scalability settings');
  const pairs = candidate.frames.map((frame, index) => {
    const reference = baseline.frames[index];
    if (!sameView(frame, reference)) throw new Error(`${frame.model}/${frame.station} does not match the baseline camera`);
    return {model: frame.model, station: frame.station, baselineImage: reference.image, candidateImage: frame.image,
      baselineSha256: reference.sha256, candidateSha256: frame.sha256,
      samePngBytes: frame.sha256 === reference.sha256};
  });
  return {...candidate, baseline: {sourceSha: baseline.sourceSha, pairs}};
}

function verifyPackagedSource(report, buildInfoPath) {
  // Windows PowerShell writes a UTF-8 BOM in packaged build receipts.
  const info = JSON.parse(fs.readFileSync(buildInfoPath, 'utf8').replace(/^\uFEFF/, ''));
  if (info?.schema !== 'veilpoint-packaged-build-v1' || info.engine !== '5.8'
      || typeof info.sourceSha !== 'string' || !SOURCE_SHA.test(info.sourceSha)) {
    throw new Error('Expected a UE 5.8 packaged BUILD_INFO.json with a full source SHA');
  }
  const expected = info.sourceSha.toLowerCase();
  if (report.sourceSha !== expected) {
    throw new Error(`Captures must use package ${expected}. Found ${report.sourceSha ?? 'no package SHA'}`);
  }
}

if (require.main === module) {
  try {
    const {positionals, values} = parseArgs({allowPositionals: true, options: {package: {type: 'string'}}});
    const [directory, baseline] = positionals;
    if (!directory || positionals.length > 2) {
      throw new Error('Usage: node scripts/verify-native-equipment-review.cjs <capture-folder> [baseline-folder] [--package <BUILD_INFO.json>]');
    }
    const report = baseline ? compareEquipmentReviews(directory, baseline) : verifyEquipmentReview(directory);
    if (values.package !== undefined) verifyPackagedSource(report, values.package);
    process.stdout.write(`${JSON.stringify(report, null, 2)}\n`);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}

module.exports = {verifyEquipmentReview, compareEquipmentReviews, verifyPackagedSource};
