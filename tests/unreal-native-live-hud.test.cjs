'use strict';
// Unreal HUD source-contract test: game data is server-owned and replicated.
// This does NOT assert real UE5 or Win64 rendering/compilation success.
const {test}=require('node:test');
const assert=require('node:assert/strict');
const {spawnSync}=require('node:child_process');
const {createHash}=require('node:crypto');
const fs=require('node:fs');
const os=require('node:os');
const path=require('node:path');
const {inflateSync}=require('node:zlib');
const dir=path.resolve(__dirname,'..','Unreal','Veilpoint','Source','Veilpoint');
const read=name=>fs.readFileSync(path.join(dir,name),'utf8');
const header=read('VPHUD.h');
const hud=read('VPHUD.cpp');
const character=read('VPCharacter.cpp');
const zoneHeader=read('VPZone.h');
const zone=read('VPZone.cpp');
const gameMode=read('VPGameMode.cpp');

test('UE5 Win64 HUD displays existing finite resources from the replicated pawn',()=>{
 assert.match(character,/DOREPLIFETIME\(AVPCharacter, Charges\)/);
 assert.match(hud,/Pawn->Charges/);
 assert.match(hud,/SUPPLIES  %d \/ %d[\s\S]*?Pawn->GetWeaponProfile\(\)\.AmmunitionLimit/);
 assert.match(hud,/FMath::Clamp\(Pawn->Charges, 0, Pawn->GetWeaponProfile\(\)\.AmmunitionLimit\)/);
 assert.match(hud,/Pawn->GetStaminaRatio\(\)/);
 assert.match(hud,/Pawn->Health/);
 assert.match(gameMode,/HUDClass=AVPHUD::StaticClass\(\)/);
 assert.doesNotMatch(hud,/localStorage|WebBrowser|ClientEstimatedAmmo/);
});

test('named native weapons share the owner-only model from server selection through HUD and visuals',()=>{
 const model=read('VPWeaponModel.h'), view=read('VPCharacterWeaponView.cpp'), controller=read('VPPlayerController.h');
 assert.match(model,/M4A1 = 0,\s*AKM = 1/);
 assert.match(character,/DOREPLIFETIME_CONDITION\(AVPCharacter, WeaponModel, COND_OwnerOnly\)/);
 assert.match(controller,/UFUNCTION\(Server, Reliable\)\s*void ServerSetRoundLoadout\(EVPWeaponModel Model\)/);
 assert.match(gameMode,/Controller->IsRoundReady\(\) \|\| !VPWeaponModels::IsSupported\(Model\)\) return;/);
 assert.match(hud,/Pawn->WeaponLabel\(\)/);
 assert.match(view,/bShow && !View\.Root\) CreateWeaponPresentation\(View, WeaponModel\)/);
 assert.match(view,/if \(Hidden\.Root && Hidden\.Root->IsVisible\(\)\) Hidden\.Root->SetVisibility\(false, true\)/);
 assert.match(view,/SetCollisionEnabled\(ECollisionEnabled::NoCollision\)[\s\S]*?SetOnlyOwnerSee\(true\)/);
});

test('native equipment finish assets are authored and eligible for cook at the runtime load paths',()=>{
 const root=path.resolve(dir,'../../../..');
 const recipe=fs.readFileSync(path.join(root,'scripts','ue5-author-equipment-finishes.py'),'utf8');
 const author=fs.readFileSync(path.join(root,'scripts','ue5-author-ch01-map.py'),'utf8');
 const config=fs.readFileSync(path.join(root,'Unreal','Veilpoint','Config','DefaultGame.ini'),'utf8');
 const view=read('VPCharacterWeaponView.cpp');
 const directory='/Game/Materials/Equipment';
 assert.ok(recipe.includes(`DIRECTORY = "${directory}"`));
 assert.ok(config.includes(`+DirectoriesToAlwaysCook=(Path="${directory}")`));
 assert.match(author,/ue5-author-equipment-finishes\.py"\), run_name="__main__"/);
 for (const finish of ['Metal','Polymer','Laminate']) {
  const name=`M_VPEquipment${finish}`;
  assert.ok(recipe.includes(`"${name}":`));
  assert.ok(view.includes(`${directory}/${name}.${name}`));
 }
 assert.match(view,/SetCustomPrimitiveDataVector3\(0, Mesh->GetComponentScale\(\).GetAbs\(\)\)/);
 assert.match(view,/HasEquipmentTexture\(\*Active\.Receiver->GetMaterial\(0\), TEXT\("EquipmentSurface"\), EquipmentSurface\)/);
 assert.ok(view.includes(`${directory}/T_VPEquipmentSurface.T_VPEquipmentSurface`));
});

test('equipment surface art generates three distinct repeating linear masks', t=>{
 const root=path.resolve(dir,'../../../..');
 const temp=fs.mkdtempSync(path.join(os.tmpdir(),'vp-equipment-surface-'));
 t.after(()=>fs.rmSync(temp,{recursive:true,force:true}));
 const python=process.platform==='win32'?'python':'python3';
 const recipe=path.join(root,'scripts','build-equipment-surface.py');
 const code='import runpy,sys; from pathlib import Path; runpy.run_path(sys.argv[1])["create"](Path(sys.argv[2]))';
 const build=output=>{
  const run=spawnSync(python,['-c',code,recipe,output],{encoding:'utf8',timeout:12000});
  assert.equal(run.status,0,run.error?.message||run.stderr);
  return fs.readFileSync(path.join(output,'T_VPEquipmentSurface.png'));
 };
 const png=build(temp);
 assert.deepEqual(build(path.join(temp,'repeat')),png);
 assert.deepEqual([png.readUInt32BE(16),png.readUInt32BE(20),png[24],png[25]],[256,256,8,2]);
 const data=inflateSync(png.subarray(41,41+png.readUInt32BE(33)));
 const stride=1+256*3;
 assert.equal(data.length,256*stride);
 const sample=(x,y,channel)=>data[y*stride+1+x*3+channel];
 for(let channel=0;channel<3;channel++){
  const shades=new Set();
  let wrapX=0,wrapY=0,neighborX=0,neighborY=0;
  for(let i=0;i<256;i++){
   assert.equal(data[i*stride],0);
   wrapX+=Math.abs(sample(255,i,channel)-sample(0,i,channel));
   wrapY+=Math.abs(sample(i,255,channel)-sample(i,0,channel));
   neighborX+=Math.abs(sample(0,i,channel)-sample(1,i,channel));
   neighborY+=Math.abs(sample(i,0,channel)-sample(i,1,channel));
   for(let j=0;j<256;j++) shades.add(sample(j,i,channel));
  }
  assert.ok(shades.size>90 && shades.has(128));
  assert.ok(wrapX<=neighborX*2+256 && wrapY<=neighborY*2+256);
 }
 for(const [a,b] of [[0,1],[0,2],[1,2]]){
  let distinctPixels=0;
  for(let y=0;y<256;y++) for(let x=0;x<256;x++) distinctPixels+=sample(x,y,a)!==sample(x,y,b);
  assert.ok(distinctPixels>60000);
 }
});

test('AKM presentation consumes the cooked laminate exported by the Blender artwork',()=>{
 const root=path.resolve(dir,'../../../..');
 const source=path.join(root,'Unreal','Veilpoint','ContentSource','EquipmentLaminate');
 const manifest=JSON.parse(fs.readFileSync(path.join(source,'unreal-source.json'),'utf8'));
 const author=fs.readFileSync(path.join(root,'scripts','ue5-author-ch01-map.py'),'utf8');
 const recipe=fs.readFileSync(path.join(root,'scripts','ue5-author-equipment-meshes.py'),'utf8');
 const config=fs.readFileSync(path.join(root,'Unreal','Veilpoint','Config','DefaultGame.ini'),'utf8');
 const view=read('VPCharacterWeaponView.cpp');
 const directory='/Game/Equipment/FirstPerson';
 assert.equal(manifest.schema,'veilpoint-equipment-unreal-source-v3');
 assert.equal(manifest.normalConvention,'tangent-positive-y');
 assert.match(author,/ue5-author-equipment-meshes\.py"\), run_name="__main__"/);
 assert.ok(recipe.includes(`DIRECTORY = "${directory}"`));
 assert.ok(config.includes(`+DirectoriesToAlwaysCook=(Path="${directory}")`));
 for (const file of ['SM_VPAKMLaminate.fbx','T_VPAKMLaminateBaseColor.png','T_VPAKMLaminateRoughness.png','T_VPAKMLaminateNormal.png']) {
  const name=path.parse(file).name;
  const data=fs.readFileSync(path.join(source,file));
  assert.deepEqual(manifest.files[file],{bytes:data.length,sha256:createHash('sha256').update(data).digest('hex')});
  assert.ok(recipe.includes(`"${name}"`));
  assert.ok(view.includes(`${directory}/${name}.${name}`));
  if (path.extname(file)==='.png') {
   assert.deepEqual([data.readUInt32BE(16),data.readUInt32BE(20)],manifest.textureSize);
  }
 }
 assert.match(view,/View\.Stock = AddMesh\(Furniture, View\.Root\.Get\(\), FTransform::Identity, nullptr\)/);
 for (const input of ['LaminateBaseColor','LaminateRoughness','LaminateNormal']) {
  assert.ok(view.includes(`HasEquipmentTexture(*Finish, TEXT("${input}"), ${input})`));
 }
 assert.match(recipe,/set_editor_property\("convert_scene", True\)/);
 assert.match(recipe,/configure_texture\(roughness, srgb=False,\s+compression=unreal\.TextureCompressionSettings\.TC_GRAYSCALE\)/);
 assert.match(recipe,/configure_texture\(normal, srgb=False,\s+compression=unreal\.TextureCompressionSettings\.TC_NORMALMAP, flip_green=True\)/);
});

test('shot feedback originates after authoritative ammunition admission and cover blocks player damage',()=>{
 const character=read('VPCharacter.cpp'), header=read('VPCharacter.h');
 const shot=character.slice(character.indexOf('void AVPCharacter::ServerTryTag_Implementation'),
  character.indexOf('void AVPCharacter::TryInteract'));
 assert.match(header,/UFUNCTION\(Client, Unreliable\)\s*void ClientShotCue\(EVPShotCue Cue\)/);
 assert.match(shot,/if \(!CanShoot[\s\S]*?return;[\s\S]*?--MagazineRounds;[\s\S]*?ClientShotCue\(Cue\)/);
 assert.match(shot,/Params\.AddIgnoredActor\(Target\);[\s\S]*?!GetWorld\(\)->LineTraceTestByChannel\(Origin, Hit\.ImpactPoint, ECC_Visibility, Params\)[\s\S]*?ApplyDamage\(Target/);
 assert.match(hud,/DrawShotCue\(\*Pawn, Scale\)/);
});

test('UE5 replicated zone is a client-readable local actor, not a magic HUD prediction',()=>{
 for(const name of ['Radius','Phase','ZoneCenter','Remaining']){
  assert.match(zoneHeader,new RegExp('UPROPERTY\\(Replicated, BlueprintReadOnly, Category="Safe Zone"\\)[\\s\\S]*?\\b'+name+'\\b'));
  assert.match(zone,new RegExp('DOREPLIFETIME\\(AVPZone,\\s*'+name+'\\)'));
 }
 assert.match(hud,/#include "VPZone.h"/);
 assert.match(hud,/AVPZone\* Zone = CachedZone\.Get\(\)/);
 assert.match(hud,/if \(!Zone\) return/);
 assert.match(hud,/Zone->Radius/);
 assert.match(hud,/Zone->Remaining/);
 assert.match(hud,/Zone->Phase/);
 assert.match(hud,/Zone->ZoneCenter/);
 assert.doesNotMatch(hud,/Server,|Reliable|GetAllActorsOfClass/);
});

test('UE5 HUD caches the safe-zone actor instead of walking every actor at each 165Hz render',()=>{
 assert.match(header,/TWeakObjectPtr<AVPZone> CachedZone/);
 assert.match(hud,/if \(!Zone && GetWorld\(\)\)\s*\{[\s\S]*?TActorIterator<AVPZone> It\(GetWorld\(\)\)/);
 assert.match(hud,/CachedZone=Zone/);
 assert.match(hud,/if \(!Zone\) return/);
 const found=[...hud.matchAll(/TActorIterator<AVPZone>/g)];
 assert.equal(found.length,1,'zone discovery must not be repeated in multiple HUD paths');
});

test('UE5 HUD keeps zone distance comparison in centimetres and visible radius in metres',()=>{
 assert.match(hud,/const float RadiusCm = FMath::Max\(0\.f, Zone->Radius\)/);
 assert.match(hud,/RadiusCm \/ 100\.f/);
 assert.match(hud,/const float Remaining = FMath::Max\(0\.f, Zone->Remaining\)/);
 assert.match(hud,/FMath::CeilToInt\(Remaining\)/);
 assert.match(hud,/const FVector2D PlayerPosition\(Location\.X,Location\.Y\)/);
 assert.match(hud,/FVector2D::Distance\(PlayerPosition,Zone->ZoneCenter\)>RadiusCm/);
 assert.match(hud,/OUTSIDE THE SAFE AREA/);
 assert.match(hud,/FMath::Clamp\(Zone->Phase \+ 1,1,6\)/);
});

test('UE5 completed native round shows outcome and does not display stale live zone prompts',()=>{
 const ended=hud.indexOf('if (!Pawn->IsAlive())');
 const zoneLookup=hud.indexOf('AVPZone* Zone = CachedZone.Get()');
 assert.ok(ended>0 && zoneLookup>ended,'finished pawn must exit HUD before zone discovery');
 const endBlock=hud.slice(ended,zoneLookup);
 assert.match(endBlock,/ROUND ENDED - MOVEMENT DISABLED/);
 assert.match(endBlock,/\breturn;/);
 assert.match(zoneHeader,/bAlwaysRelevant|UPROPERTY\(Replicated/);
});
