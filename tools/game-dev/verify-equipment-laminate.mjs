import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import {NodeIO} from '@gltf-transform/core';
import validator from 'gltf-validator';

const directory = path.resolve(process.argv[2]);
const file = path.join(directory, 'akm-laminate-visual.glb');
const validation = await validator.validateBytes(new Uint8Array(fs.readFileSync(file)), {
  uri: path.basename(file), writeTimestamp: false, maxIssues: 100,
  externalResourceFunction: () => Promise.reject(new Error('The preview GLB must embed its maps')),
});
fs.writeFileSync(path.join(directory, 'gltf-validation.json'), `${JSON.stringify(validation, null, 2)}\n`);
assert.equal(validation.issues.numErrors, 0, 'GLB errors');
assert.equal(validation.issues.numWarnings, 0, 'GLB warnings');
assert.equal(validation.info.totalTriangleCount, 396);

const root = (await new NodeIO().read(file)).getRoot();
const meshes = root.listMeshes();
assert.deepEqual(meshes.map(mesh => mesh.getName()).sort(),
  ['VP_AKM_LaminateForeEnd', 'VP_AKM_LaminateStock', 'VP_AKM_LaminateUpper']);
assert.ok(meshes.every(mesh => mesh.listPrimitives().every(primitive => primitive.getAttribute('TANGENT'))));
const materials = root.listMaterials();
assert.equal(materials.length, 1);
const material = materials[0];
assert.equal(material.getMetallicFactor(), 0);
const maps = [material.getBaseColorTexture(), material.getMetallicRoughnessTexture(), material.getNormalTexture()];
assert.equal(new Set(maps).size, 3);
assert.ok(maps.every(texture => texture && texture.getImage() && texture.getMimeType() === 'image/png'));
console.log('Verified the 396-triangle laminate GLB, three embedded PBR maps and exported tangents.');
