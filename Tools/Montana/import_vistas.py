"""Apply once to the forested Big Hole level in a dedicated UE process."""
import json
import os
import sys
from pathlib import Path
import unreal as ue

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
from import_highlands import MAP, ROOT, HISM, LAYER, component, digest, outcrop, require
from import_water import FIELD, configure, material, mesh
from forest_material import FOLDER, LIB, ASSETS, props, summer_materials
from falls import foam_shader, sheet_normal

OUT = ROOT/"Vistas"
TOOLS = ue.HuntForestEditorLibrary
ATLAS = FOLDER+"/T_BigHoleBiomes"
SPRING = FOLDER+"/Water/M_BigHoleSpring"


def whitewater():
    if ASSETS.does_asset_exist(SPRING):
        return ue.load_asset(SPRING)
    m = ASSETS.duplicate_asset(material().get_path_name(),SPRING)
    require(m,"Spring material")
    def node(cls,x,y,**kw):
        return props(LIB.create_material_expression(m,cls,x,y),**kw)
    sources = dict(P=node(ue.MaterialExpressionWorldPosition,-1840,-1180),
                   Clock=node(ue.MaterialExpressionTime,-1840,-960),
                   Velocity=node(ue.MaterialExpressionTextureCoordinate,-1840,-780,coordinate_index=1),
                   Waves=node(ue.MaterialExpressionTextureObject,-1840,-580,
                              texture=ue.load_asset("/Water/Textures/Normals/T_Water_TilingNormal_Waves_02"),
                              sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_NORMAL))
    # The two stepped runs face east. Project onto the falling sheet and soften the
    # transition into the pools with the velocity already carried in UV1.
    foam = node(ue.MaterialExpressionCustom,-1260,-1020,description="Aerated current",
                inputs=[props(ue.CustomInput(),input_name=k) for k in sources],
                output_type=ue.CustomMaterialOutputType.CMOT_FLOAT1,code=foam_shader())
    for key,src in sources.items():
        require(LIB.connect_material_expressions(src,"",foam,key),key)
    mp = ue.MaterialProperty
    normal = LIB.get_material_property_input_node(m,mp.MP_NORMAL)
    props(normal,code=sheet_normal(normal.get_editor_property("code")))
    for prop,value,y in [(mp.MP_BASE_COLOR,.74,-1510),(mp.MP_OPACITY,1.,-1220),(mp.MP_ROUGHNESS,.47,-930)]:
        mix = node(ue.MaterialExpressionLinearInterpolate,-200,y,const_b=value)
        require(LIB.connect_material_expressions(LIB.get_material_property_input_node(m,prop),"",mix,"A")
                and LIB.connect_material_expressions(foam,"",mix,"Alpha")
                and LIB.connect_material_property(mix,"",prop),"Foam blend")
    require(not LIB.recompile_material(m) and ASSETS.save_loaded_asset(m),"Foam material")
    return m


def detail(rocks,water,groups):
    cfg = json.loads((HERE/"forest.json").read_text())
    water.modify()
    water.set_material(0,whitewater())
    rocks.modify()
    for kind,rows in groups.items():
        shrub = kind.startswith("Bush")
        path = "/Game/Frostscape/Meshes/SM_"+kind if shrub else cfg["trees"][kind]
        asset = ue.load_asset(path)
        require(asset,path)
        c = component(rocks,HISM)
        c.set_mobility(ue.ComponentMobility.STATIC)
        c.set_static_mesh(asset)
        props(c,component_tags=[kind],generate_overlap_events=False,cast_shadow=not shrub,
              world_position_offset_disable_distance=4800,visible_in_ray_tracing=False)
        overrides = summer_materials(asset)
        if overrides:
            props(c,override_materials=overrides)
        c.set_collision_profile_name("NoCollision" if shrub else "BlockAll")
        far = 14600 if shrub else 65000
        c.set_cull_distances(int(.83*far),far)
        c.add_instances([ue.Transform(location=ue.Vector(x,y,z),rotation=ue.Rotator(yaw=yaw),
                                      scale=ue.Vector(s,s,s)) for x,y,z,yaw,s in rows],False,True,False)


def replace_mask():
    task = props(ue.AssetImportTask(),filename=(OUT/"T_BigHoleBiomes.png").as_posix(),
                 destination_path=FOLDER,automated=True,replace_existing=True,save=False)
    ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = ue.load_asset(ATLAS)
    require(tex in task.get_objects(),"Habitat reimport failed")
    props(tex,srgb=False,never_stream=True,compression_settings=ue.TextureCompressionSettings.TC_MASKS,
          mip_gen_settings=ue.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    return tex


def trees(actor,key,hashes,verify):
    stamp = list(map(str,actor.get_editor_property("tags")))
    parts = {str(c.get_editor_property("component_tags")[0]):c for c in actor.get_components_by_class(HISM)}
    order = [parts[k] for k in json.loads((HERE/"forest.json").read_text())["trees"]]
    require(stamp[0]==hashes[int(verify)] and int(stamp[1])==sum(c.get_instance_count() for c in parts.values()),
            "Changed woodland "+key)
    path = OUT/(key+".bin")
    require(digest(path)==hashes[1],"Invalid tree data "+key)
    if not verify:
        require(len(parts)==len(order),"Apply vistas before timber")
        actor.modify()
        for c in order:
            c.modify()
            c.clear_instances()
        kept = TOOLS.bake_forest_cell(path.as_posix(),order)
        require(kept>0 and kept==sum(c.get_instance_count() for c in order),key)
        props(actor,tags=[hashes[1],str(kept)])
    return sum(c.get_instance_count() for c in parts.values())


def run():
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require("-ExecutePythonScript=" in ue.SystemLibrary.get_command_line() and
            world.get_path_name().split(".")[0]==MAP,"Dedicated editor required")
    data = json.loads((OUT/"vistas.json").read_text())
    verify = os.getenv("HUNT_VISTAS_VERIFY")=="1"
    wp = ue.WorldPartitionBlueprintLibrary
    wp.load_actors([d.guid for d in wp.get_actor_descs() if not str(d.label).startswith("Woodland_")
                    or str(d.label)[9:] in data["trees"]])
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    old = {a.get_actor_label():a for a in actors.get_all_level_actors()}
    proxy = old["LandscapeStreamingProxy_9_7_0"]
    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    land = ls.get_landscapes()[0]
    def check(layer,path):
        dst = OUT/"check.r16"
        ls.export_heightmap_to_file(land,layer,dst.as_posix(),True)
        require(digest(dst)==digest(path),"Unexpected heights "+str(path))

    source = OUT if verify else ROOT/"Highlands"
    check(LAYER,source/"uplift.r16")
    check("",source/"merged.r16")
    tile = data["tile"]
    name = tile["name"]
    ledges = "Outcrop_Spring"
    require((name in old)==verify and (ledges in old)==verify,"Unexpected spring actors")
    require(data["field"]==digest(OUT/"field.bin") and data["mesh"]==digest(OUT/(name+".bin")),"Water data")
    field = old[FIELD]
    woods = [old["Woodland_"+key] for key in data["trees"]]
    count = sum(trees(a,k,data["trees"][k],verify) for a,k in zip(woods,data["trees"]))
    ue.log(f"VISTA local forest {count}")
    if verify:
        require(field.get_water_body_type()==ue.HuntWaterBodyType.RIVER_GRID,"Grid missing")
        a = old[name]
        p = a.get_actor_location()
        c = a.get_component_by_class(ue.StaticMeshComponent)
        require([p.x,p.y,p.z]==tile["origin"] and c.get_editor_property("static_mesh").get_name()=="SM_"+name
                and c.get_collision_enabled()==ue.CollisionEnabled.NO_COLLISION,"Spring surface")
        require(c.get_material(0)==ue.load_asset(SPRING),"Missing whitewater")
        counts = {str(c.get_editor_property("component_tags")[0]):c.get_instance_count()
                  for c in old[ledges].get_components_by_class(HISM)}
        require(counts=={k:len(v) for k,v in (data["rocks"]|data["banks"]).items()},"Missing shoreline details")
        require(TOOLS.check_grass_maps(world,False)>=200,"Missing grass")
    else:
        ue.log("VISTA height import")
        ls.import_heightmap_from_file(land,LAYER,(OUT/"uplift.r16").as_posix(),False,False)
        land.force_layers_full_update()
        tex = replace_mask()
        for _ in range(14):
            yield
        check(LAYER,OUT/"uplift.r16")
        check("",OUT/"merged.r16")
        ue.SystemLibrary.execute_console_command(world,"grass.FlushCache")
        for _ in range(6):
            for _ in range(10):
                yield
            if TOOLS.check_grass_maps(world,True)>=200:
                break
        else:
            raise RuntimeError("Grass rebuild failed")
        require(field.import_river_grid((OUT/"field.bin").as_posix(),data["n"],data["step_cm"]),"Grid failed")
        asset = mesh(tile,data,material(),OUT)
        a = actors.spawn_actor_from_class(ue.StaticMeshActor,ue.Vector(*tile["origin"]))
        a.set_actor_label(name)
        a.get_component_by_class(ue.StaticMeshComponent).set_static_mesh(asset)
        configure(a)
        rocks = outcrop(actors,ledges,"3_4",data["rocks"])
        detail(rocks,a.get_component_by_class(ue.StaticMeshComponent),data["banks"])
        # The editor writes the whole height array to memory. Only one proxy differs on disk.
        packages = [obj.get_package() for obj in [proxy,field,tex,a,rocks,*woods]]
        require(len(set(packages))==9 and all(p.get_name().startswith("/Game/__ExternalActors__/Maps/Montana/L_BigHole_32km/")
                or p.get_name()==ATLAS for p in packages),"Unexpected save set")
        require(ue.EditorLoadingAndSavingUtils.save_packages(packages,False),"Save failed")
    ue.log("VISTA SUCCESS")


def execute():
    job = run()
    def tick(_):
        try:
            next(job)
            return
        except StopIteration:
            pass
        except Exception:
            import traceback
            ue.log_error(traceback.format_exc())
        ue.unregister_slate_post_tick_callback(handle)
        ue.EditorPythonScripting.set_keep_python_script_alive(False)

    ue.EditorPythonScripting.set_keep_python_script_alive(True)
    handle = ue.register_slate_post_tick_callback(tick)


if __name__=="__main__":
    execute()
