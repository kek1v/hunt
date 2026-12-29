"""Editor-only Big Hole relief import. Apply once, verify after reopening."""
import hashlib
import json
import os
from pathlib import Path

import unreal as ue

MAP = "/Game/Maps/Montana/L_BigHole_32km"
ROOT = Path(__file__).resolve().parents[2]/"Saved/Montana/Valley"
OUT = ROOT/"Highlands"
LAYER = "Valley_Ridges"
MAT = "/Game/Environment/Montana/M_BigHoleHighlands"
HISM = ue.HierarchicalInstancedStaticMeshComponent


def require(value, why):
    if not value:
        raise RuntimeError(why)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def highland_material():
    if ue.EditorAssetLibrary.does_asset_exist(MAT):
        return ue.load_asset(MAT)
    folder,name = MAT.rsplit("/",1)
    m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name,folder,ue.Material,ue.MaterialFactoryNew())
    lib = ue.MaterialEditingLibrary

    def node(kind,x,y,**properties):
        a = lib.create_material_expression(m,kind,x,y)
        for k,v in properties.items():
            a.set_editor_property(k,v)
        return a

    def texture(path,y,normal=False):
        asset = ue.load_asset(path)
        require(asset,path)
        mode = ue.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else ue.MaterialSamplerType.SAMPLERTYPE_COLOR
        return node(ue.MaterialExpressionTextureObject,-1460,y,texture=asset,sampler_type=mode)

    def shader(label,y,args,code,pin):
        inputs = []
        for key in args:
            a = ue.CustomInput()
            a.set_editor_property("input_name",key)
            inputs.append(a)
        expr = node(ue.MaterialExpressionCustom,-700,y,inputs=inputs,code=code,description=label,
                    output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3)
        for key,source in args.items():
            require(lib.connect_material_expressions(source,"",expr,key),key)
        require(lib.connect_material_property(expr,"",pin),label)

    pos = node(ue.MaterialExpressionWorldPosition,-1460,-620)
    slope = node(ue.MaterialExpressionPixelNormalWS,-1460,-420)
    tex = "/Game/Frostscape/Textures/T_Ground"
    shader("Highland ground",-270,dict(PosWS=pos,Surf=slope,Meadow=texture(tex+"Grass_Basecolor",-210),
           Earth=texture(tex+"_Basecolor",30),Stone=texture("/Game/Environment/Textures/T_HuntRockGround_D",270)),
           """
float3 p = PosWS.xyz * .01;
float2 q = p.xy;
float2 uneven = Texture2DSample(Earth,EarthSampler,q/117.0).rg;
float2 bent = q + 1.1*uneven + .52*sin(q.yx*.37+q.xy*.16);
float cloud = .5 + .20*sin(dot(q,float2(.009,.012))+sin(q.x*.023))
                 + .16*sin(dot(q,float2(.021,-.008))+sin(q.y*.037))
                 + .09*sin(dot(q,float2(.061,.052)));
float2 oblique = float2(bent.x*.8+bent.y*.6,bent.y*.8-bent.x*.6);
float3 grass = lerp(Texture2DSample(Meadow,MeadowSampler,bent/4.3).rgb,
                    Texture2DSample(Meadow,MeadowSampler,oblique/13.7).rgb,.42);
float3 soil = Texture2DSample(Earth,EarthSampler,oblique/6.3).rgb;
float3 weathering = Texture2DSample(Earth,EarthSampler,bent.yx/52.1).rgb;
float3 w = pow(abs(Surf.xyz),4);
w /= max(.001,w.x+w.y+w.z);
float3 stone = w.x*Texture2DSample(Stone,StoneSampler,(p.yz+uneven)/6.4).rgb
             + w.y*Texture2DSample(Stone,StoneSampler,(p.xz+uneven)/6.4).rgb
             + w.z*Texture2DSample(Stone,StoneSampler,bent/6.4).rgb;
stone = lerp(stone,weathering*1.24,.34);
float rock = smoothstep(.06,.24,1-abs(Surf.z)+(cloud-.5)*.085+.00014*max(p.z-1070,0));
float dry = smoothstep(.32,.95,cloud+.001*(p.z-900)+.45*(weathering.r-.15));
float3 turf = lerp(grass*float3(.75,.99,.72),soil*float3(1.02,.98,.8),dry*.69);
return lerp(turf,stone*.82,rock)*(.71+.34*cloud)*clamp(.80+1.5*weathering.g,.87,1.36);
""",ue.MaterialProperty.MP_BASE_COLOR)
    shader("Fine ground",490,dict(PosWS=pos,Detail=texture(tex+"Grass_Normal",530,True)),
           """
float2 p = PosWS.xy*.01;
float2 n = Texture2DSample(Detail,DetailSampler,(p+.55*sin(p.yx*.35))/4.3).rg*2-1;
return normalize(float3(n*.23,1));
""",ue.MaterialProperty.MP_NORMAL)
    lib.connect_material_property(node(ue.MaterialExpressionConstant,-300,215,r=.86),"",ue.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(node(ue.MaterialExpressionConstant,-300,50,r=.19),"",ue.MaterialProperty.MP_SPECULAR)
    require(not lib.recompile_material(m),"Material errors")
    require(ue.EditorAssetLibrary.save_loaded_asset(m),"Material save failed")
    return m


def component(actor,kind):
    subs = ue.get_engine_subsystem(ue.SubobjectDataSubsystem)
    params = ue.AddNewSubobjectParams()
    params.set_editor_property("parent_handle",subs.k2_gather_subobject_data_for_instance(actor)[0])
    params.set_editor_property("new_class",kind)
    known = list(actor.get_components_by_class(kind))
    _,reason = subs.add_new_subobject(params)
    added = [v for v in actor.get_components_by_class(kind) if v not in known]
    require(len(added)==1,str(reason))
    return added[0]


def populate(c,kind,rows):
    c.modify()
    c.clear_instances()
    # Use closed volumes for the ledges so the uphill faces are also visible.
    mesh = ue.load_asset("/Game/Frostscape/Meshes/SM_"+kind.removeprefix("Ledge_"))
    require(mesh,"Missing "+kind)
    c.set_static_mesh(mesh)
    c.set_editor_property("component_tags",[kind])
    c.set_collision_profile_name("BlockAll")
    c.set_editor_property("generate_overlap_events",False)
    far = 550000 if kind.startswith("Ledge") else 155000
    c.set_cull_distances(int(.84*far),far)
    transforms = [ue.Transform(location=ue.Vector(*r[:3]),rotation=ue.Rotator(yaw=r[3],pitch=r[4],roll=r[5]),
                               scale=ue.Vector(*r[6:])) for r in rows]
    c.add_instances(transforms,False,True,False)


def outcrop(actors,label,key,groups):
    y,x = [int(v) for v in key.split("_")]
    center = ue.Vector((x-3.5)*400000,(y-3.5)*400000,0)
    actor = actors.spawn_actor_from_class(ue.Actor,center)
    actor.set_actor_label(label)
    if not actor.root_component:
        component(actor,ue.SceneComponent)
    require(actor.root_component,"Missing root")
    actor.set_actor_location(center,False,True)
    actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
    for kind,rows in groups.items():
        c = component(actor,HISM)
        c.set_mobility(ue.ComponentMobility.STATIC)
        populate(c,kind,rows)
    return actor

def run():
    ed = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
    require("-ExecutePythonScript=" in ue.SystemLibrary.get_command_line() and
            ed.get_editor_world().get_path_name().split(".")[0]==MAP,"Dedicated Big Hole editor required")
    verify = os.environ.get("HUNT_VERIFY_HIGHLANDS")=="1"
    data = json.loads((OUT/"relief.json").read_text())
    stats = data["results"]
    require(digest(ROOT/"Water/field.bin")==stats["water_hash"],"Water changed")
    wp = ue.WorldPartitionBlueprintLibrary
    wp.load_actors([d.guid for d in wp.get_actor_descs() if not str(d.label).startswith("Woodland_")])
    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    land = ls.get_landscapes()[0]
    loaded = actors.get_all_level_actors()
    old = {a.get_actor_label():a for a in loaded}
    require("BigHole_Current" in old,"Water grid missing")
    require(len([a for a in loaded if isinstance(a,ue.LandscapeStreamingProxy)])==256,"Not all proxies loaded")
    layers = [str(v.get_layer_name()) for v in land.get_edit_layers()]
    require(layers==(["USGS_3DEP",LAYER] if verify else ["USGS_3DEP"]),f"Unexpected layers {layers}")
    def export(layer,name):
        path = OUT/(name+".r16")
        ls.export_heightmap_to_file(land,layer,path.as_posix(),True)
        return digest(path)
    require(export("USGS_3DEP","original")==stats["base_hash"],"Different terrain")
    if not verify:
        require(not any(a.startswith("Outcrop_") for a in old),"Outcrops already placed")
        ue.log("[Relief] Creating Landscape edit layer")
        layer = land.create_edit_layer(LAYER)
        ls.import_heightmap_from_file(land,LAYER,(OUT/"uplift.r16").as_posix(),False,False)
        layer.set_visible(True)
        land.force_layers_full_update()
    heights = ROOT/"Vistas" if "BigHole_Spring" in old else OUT
    require(export(LAYER,"stored")==digest(heights/"uplift.r16"),"Layer height mismatch")
    if not verify:
        land.modify()
        land.set_editor_property("landscape_material",highland_material())
    valid = ["M_BigHoleHighlands","M_BigHoleForest"] if verify else ["M_BigHoleHighlands"]
    require(land.get_editor_property("landscape_material").get_name() in valid,"Landscape material")
    count = 0
    for key,groups in data["blocks"].items():
        label = "Outcrop_"+key
        actor = old[label] if verify else outcrop(actors,label,key,groups)
        parts = actor.get_components_by_class(HISM)
        require(len(parts)==len(groups),label)
        for c in parts:
            kind = str(c.get_editor_property("component_tags")[0])
            rows = groups[kind]
            require(c.get_editor_property("static_mesh").get_name()=="SM_"+kind.removeprefix("Ledge_"),kind)
            require(c.get_instance_count()==len(rows),label+" count")
            p = c.get_instance_transform(0,True).translation
            require(max(abs(v-u) for v,u in zip([p.x,p.y,p.z],rows[0][:3]))<1,label+" placement")
            require(c.get_collision_enabled()!=ue.CollisionEnabled.NO_COLLISION,label+" collision")
            count += len(rows)
    require(count==stats["instances"],"Instance count")
    if not verify:
        io = ue.EditorLoadingAndSavingUtils
        prefix = MAP.replace("/Game/","/Game/__ExternalActors__/")+"/"
        packages = [p for p in list(io.get_dirty_content_packages())+list(io.get_dirty_map_packages())
                    if p.get_name().startswith(prefix) or p.get_name()==MAP]
        ue.log(f"[Relief] Saving {len(packages)} packages")
        require(len(packages)>=257+len(data["blocks"]),"Incomplete landscape save")
        require(io.save_packages(packages,True),"Save failed")
    else:
        require(export("","reload")==digest(heights/"merged.r16"),"Merged heights differ")
    ue.log(f"[Relief] SUCCESS {count} instances, {len(data['blocks'])} groups")


if __name__ == "__main__":
    run()
