'use strict';

const fs = require('node:fs');
const path = require('node:path');
const {createHash} = require('node:crypto');

const MODELS = ['AKM', 'M4A1'];
const EXPOSURE = new Map([['Daylight', 14], ['Shade', 12], ['Interior', 9]]);
const GRAPHICS_FIELDS = ['resolutionPercent', 'antiAliasing', 'globalIllumination', 'reflections', 'shadows',
  'postProcessing', 'textures'];
const CAMERA_FIELDS = ['xCm', 'yCm', 'zCm', 'pitch', 'yaw', 'roll'];
const PNG_SIGNATURE = Buffer.from('89504e470d0a1a0a', 'hex');
const PNG_END = Buffer.from('0000000049454e44ae426082', 'hex');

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
      || (sourceSha !== null && (typeof sourceSha !== 'string' || !/^[a-f\d]{40}$/i.test(sourceSha)))) {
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
  return {model, station, exposureEV, image, width, height, horizontalFovDegrees, engineVersion, sourceSha,
    scalability, camera, sha256: createHash('sha256').update(png).digest('hex')};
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
    const [a, b] = pair;
    if (CAMERA_FIELDS.some((field, index) => {
      if (index < 3) return Math.abs(a.camera[field] - b.camera[field]) > 0.5;
      const delta = (a.camera[field] % 360) - (b.camera[field] % 360);
      return Math.abs(delta - 360 * Math.round(delta / 360)) > 0.15;
    })) throw new Error(`${station} captures use different camera positions or headings`);
    ordered.push(...pair);
  }
  const {engineVersion, sourceSha, scalability} = ordered[0];
  const expectedQuality = JSON.stringify(scalability);
  const mismatch = ordered.find(frame => frame.engineVersion !== engineVersion || frame.sourceSha !== sourceSha
    || JSON.stringify(frame.scalability) !== expectedQuality);
  if (mismatch) throw new Error(`${mismatch.image} uses a different build or scalability setting`);
  return {schema: 'veilpoint-equipment-review-set-v1', engineVersion, sourceSha, scalability,
    frames: ordered.map(({engineVersion: engine, sourceSha: sha, scalability: quality, ...frame}) => frame)};
}

if (require.main === module) {
  try {
    if (process.argv.length !== 3) throw new Error('Usage: node scripts/verify-native-equipment-review.cjs <capture-folder>');
    process.stdout.write(`${JSON.stringify(verifyEquipmentReview(process.argv[2]), null, 2)}\n`);
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}

module.exports = {verifyEquipmentReview};
