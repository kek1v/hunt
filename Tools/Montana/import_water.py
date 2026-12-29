"""Run in a dedicated UE 5.9 editor process on L_BigHole_32km."""
import hashlib
import json
import os
from pathlib import Path
import struct
import unreal as ue

OUT = Path(__file__).resolve().parents[2]/"Saved/Montana/Valley/Water"
MAP = "/Game/Maps/Montana/L_BigHole_32km"
FOLDER = "/Game/Environment/Montana/Water"
FIELD = "BigHole_Current"
LIB = ue.MaterialEditingLibrary
ASSETS = ue.EditorAssetLibrary


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def material():
    name = "M_BigHoleRiver"
    path = FOLDER + "/" + name
    if ASSETS.does_asset_exist(path):
        return ue.load_asset(path)
    else:
        m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, ue.Material, ue.MaterialFactoryNew())
    m.set_editor_property("tangent_space_normal", False)

    def node(kind, x, y, **props):
        expr = LIB.create_material_expression(m, kind, x, y)
        for k,v in props.items():
            expr.set_editor_property(k,v)
        return expr

    def color(x,y,r,g,b):
        return node(ue.MaterialExpressionConstant3Vector,x,y,constant=ue.LinearColor(r,g,b,1))

    def scalar(x,y,v):
        return node(ue.MaterialExpressionConstant,x,y,r=v)

    def wire(a,b,pin):
        require(LIB.connect_material_expressions(a,"",b,pin), f"Invalid input {pin}")

    def output(a, prop):
        require(LIB.connect_material_property(a,"",prop), str(prop))

    water = node(ue.MaterialExpressionSingleLayerWaterMaterialOutput,-180,840)
    m.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    pins = list(LIB.get_material_expression_input_names(water))
    ue.log(f"[Rivers] SLW pins {pins}")
    require(len(pins)==4, "Expected four single layer water inputs")
    wire(color(-600,810,.00046,.00074,.00063),water,pins[0])
    wire(color(-600,1000,.0061,.0044,.0052),water,pins[1])
    wire(scalar(-600,1190,.26),water,pins[2])
    wire(color(-600,1320,.95,.98,.97),water,pins[3])
    output(color(-430,-540,.016,.032,.027),ue.MaterialProperty.MP_BASE_COLOR)
    output(scalar(-430,-340,.27),ue.MaterialProperty.MP_SPECULAR)
    output(scalar(-430,-200,.125),ue.MaterialProperty.MP_ROUGHNESS)
    output(scalar(-430,-60,.075),ue.MaterialProperty.MP_OPACITY)
    tex = ue.load_asset("/Water/Textures/Normals/T_Water_TilingNormal_Waves_02")
    require(tex,"Missing wave normal")
    sources = {
        "RiverPos":node(ue.MaterialExpressionWorldPosition,-1440,160),
        "RiverTime":node(ue.MaterialExpressionTime,-1440,375),
        "CurrentXY":node(ue.MaterialExpressionTextureCoordinate,-1440,530,coordinate_index=1),
        "Ripples":node(ue.MaterialExpressionTextureObject,-1440,720,texture=tex,
                       sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    }
    inputs = []
    for key in sources:
        arg = ue.CustomInput()
        arg.set_editor_property("input_name", key)
        inputs.append(arg)
    # Two offset clocks crossfade through each other's resets. No local mesh UV phase.
    code = """
float2 p = RiverPos.xy * 0.01;
float2 warp = Texture2DSample(Ripples,RipplesSampler,p/36.5).rg - 0.5;
p += warp * 1.25;
float t = RiverTime * 0.4;
float a = frac(t), b = frac(t+0.5);
float w = abs(2*a-1);
w = w*w*(3-2*w);
float2 f = CurrentXY.xy * 2.5;
float2 q = p - f * (a-0.5);
float2 r = p - f * (b-0.5);
float2 big = lerp(Texture2DSample(Ripples,RipplesSampler,q/6.7).rg,
                  Texture2DSample(Ripples,RipplesSampler,r/6.7).rg,w)*2-1;
float2x2 rot = float2x2(0.8,0.6,-0.6,0.8);
float2 small = lerp(Texture2DSample(Ripples,RipplesSampler,mul(rot,q)/2.13).rg,
                    Texture2DSample(Ripples,RipplesSampler,mul(rot,r)/2.13).rg,w)*2-1;
float strength = 0.105+0.19*saturate(length(CurrentXY.xy)*0.72);
return normalize(float3((big+mul(small,rot)*0.68+warp*0.32)*strength,1.0));
"""
    custom = node(ue.MaterialExpressionCustom,-860,210,inputs=inputs,code=code,
                  output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3,description="World flow, metres per second")
    for key,a in sources.items():
        wire(a,custom,key)
    output(custom,ue.MaterialProperty.MP_NORMAL)
    require(not LIB.recompile_material(m),"Material compile failed")
    require(ASSETS.save_loaded_asset(m),"Material save failed")
    return m

def mesh(tile, report, mat, folder=OUT):
    name = "SM_"+tile["name"]
    path = FOLDER+"/"+name
    if ASSETS.does_asset_exist(path):
        result = ue.load_asset(path)
        require(result.get_material(0)==mat, "Stale water tile")
        return result
    data = (folder/(tile["name"]+".bin")).read_bytes()
    boundary = tile["vertices"]*16
    ox,oy,_ = tile["origin"]
    step,n = report["step_cm"],report["n"]
    positions,coords,flow = [],[],[]
    for key,z,depth,vx,vy in struct.iter_unpack("<Iffhh",data[:boundary]):
        j,i = divmod(key,n)
        positions.append(ue.Vector((i-n//2)*step-ox,(j-n//2)*step-oy,z))
        coords.append(ue.Vector2D(i/128,j/128))
        flow.append(ue.Vector2D(vx*.01,vy*.01))
    faces = [ue.IntVector(*f) for f in struct.iter_unpack("<iii",data[boundary:])]
    require(len(faces)==tile["faces"],"Bad index buffer")
    buffers = ue.GeometryScriptSimpleMeshBuffers()
    for k,v in dict(vertices=positions,triangles=faces,uv0=coords,uv1=flow).items():
        buffers.set_editor_property(k,v)
    dm = ue.DynamicMesh()
    dm.append_buffers_to_mesh(buffers)
    require(dm.get_triangle_count()==len(faces),"Non-manifold river mesh")
    opts = ue.GeometryScriptCreateNewStaticMeshAssetOptions()
    opts.set_editor_property("enable_recompute_normals",True)
    opts.set_editor_property("enable_recompute_tangents",True)
    opts.set_editor_property("enable_collision",False)
    asset,status = ue.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm,path,opts)
    require(asset, str(status))
    asset.set_material(0,mat)
    require(ASSETS.save_loaded_asset(asset),"Failed saving "+path)
    return asset


def configure(a):
    a.modify()
    c = a.get_component_by_class(ue.StaticMeshComponent)
    c.modify()
    c.set_collision_profile_name("NoCollision")
    c.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
    c.set_editor_property("generate_overlap_events",False)
    c.set_editor_property("cast_shadow",False)
    a.set_actor_enable_collision(False)


def run():
    ed = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
    world = ed.get_editor_world()
    require(world.get_path_name().split('.')[0]==MAP and "-ExecutePythonScript=" in ue.SystemLibrary.get_command_line(),
            "Use a dedicated Big Hole editor")
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    report = json.loads((OUT/"water.json").read_text())
    source = OUT/"field.bin"
    require(hashlib.sha256(source.read_bytes()).hexdigest()==report["field_hash"],"Invalid current grid")
    wp = ue.WorldPartitionBlueprintLibrary
    desc = wp.get_actor_descs()
    wp.load_actors([d.guid for d in desc if not str(d.label).startswith("Woodland_")])
    old = {a.get_actor_label():a for a in actors.get_all_level_actors()}
    verify = os.environ.get("HUNT_WATER_VERIFY")=="1"
    if verify:
        require(old[FIELD].get_water_body_type()==ue.HuntWaterBodyType.RIVER_GRID, "Missing grid")
        center = old[FIELD].get_actor_location()
        require(center.x==center.y==center.z==0, "Displaced current field")
        static = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
        for tile in report["tiles"]:
            a = old[tile["name"]]
            p = a.get_actor_location()
            require([p.x,p.y,p.z]==tile["origin"], f"Offset {tile['name']} at {p}")
            c = a.get_component_by_class(ue.StaticMeshComponent)
            asset = c.get_editor_property("static_mesh")
            require(asset.get_name()=="SM_"+tile["name"] and c.get_material(0).get_name()=="M_BigHoleRiver",
                    "Invalid mesh or material")
            require(c.get_collision_enabled()==ue.CollisionEnabled.NO_COLLISION,"Blocking water")
            require(static.get_num_uv_channels(asset,0)>=2, "Missing flow UV")
            settings = static.get_lod_build_settings(asset,0)
            require(not settings.get_editor_property("bGenerateLightmapUVs") or
                    settings.get_editor_property("DstLightmapIndex")!=1, "Flow UV overwritten")
        ue.log("[Rivers] SUCCESS reloaded grid and all meshes")
        return
    require(FIELD not in old and all(t["name"] not in old for t in report["tiles"]), "Existing river network")
    field = actors.spawn_actor_from_class(ue.HuntWaterBody,ue.Vector(0,0,0))
    field.set_actor_label(FIELD)
    field.set_editor_property("is_spatially_loaded",False)
    require(field.import_river_grid(source.as_posix(),report["n"],report["step_cm"]),"Grid import failed")
    mat = material()
    for tile in report["tiles"]:
        asset = mesh(tile,report,mat)
        a = actors.spawn_actor_from_class(ue.StaticMeshActor,ue.Vector(*tile["origin"]))
        a.set_actor_label(tile["name"])
        c = a.get_component_by_class(ue.StaticMeshComponent)
        c.set_static_mesh(asset)
        configure(a)
        ue.log("[Rivers] Created "+tile["name"])
    save_actors(len(report["tiles"])+1)


def save_actors(expected):
    io = ue.EditorLoadingAndSavingUtils
    prefix = MAP.replace("/Game/","/Game/__ExternalActors__/")+"/"
    packages = [p for p in list(io.get_dirty_content_packages())+list(io.get_dirty_map_packages())
                if p.get_name().startswith(prefix) or p.get_name()==MAP]
    require(len(packages)>=expected,"Missing packages")
    require(io.save_packages(packages,True),"Map save failed")
    ue.log(f"[Rivers] SUCCESS saved {len(packages)} packages")


if __name__ == "__main__":
    run()
