"""Add missing forest cells in a dedicated editor, or verify a saved Big Hole map."""
import json
import os
import sys
from pathlib import Path

import unreal as ue

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
from import_highlands import MAP, ROOT, HISM, MAT, component, digest, require
from forest_material import FOREST, create_material, props, summer_materials

OUT = ROOT/"Forest"
PREFIX = "Woodland_"
WP = ue.WorldPartitionBlueprintLibrary
TOOLS = ue.HuntForestEditorLibrary


def prepare(world,descs,config,verify):
    WP.load_actors([d.guid for d in descs if not str(d.label).startswith(PREFIX)])
    wp = world.get_world_settings().get_editor_property("world_partition")
    rt = next(ue.find_object(wp,s) for s in ("WorldPartitionRuntimeHashSet_0","WorldPartitionRuntimeHashSet")
              if ue.find_object(wp,s))
    grids = {str(p.get_editor_property("name")):p.get_editor_property("main_layer")
             for p in rt.get_editor_property("runtime_partitions")}
    if "Forest" not in grids:
        require(not verify and not any(str(d.label).startswith(PREFIX) for d in descs),"Missing forest partition")
        land = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem).get_landscapes()[0]
        require(land.get_editor_property("landscape_material")==ue.load_asset(MAT),"Expected Big Hole highlands")
        mat = create_material(OUT/"T_BigHoleBiomes.png",config)
        world.get_world_settings().modify()
        grid = TOOLS.add_forest_grid(rt)
        require(grid,"Partition creation failed")
        props(grid,cell_size=100000,loading_range=195000)
        land.modify()
        props(land,landscape_material=mat)
        ue.log("FOREST: New partition and grass material")
    else:
        grid = grids["Forest"]
        require(grid.get_editor_property("cell_size")==100000 and
                grid.get_editor_property("loading_range")==195000,"Forest grid changed")
        land = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem).get_landscapes()[0]
        require(land.get_editor_property("landscape_material")==ue.load_asset(FOREST),"Missing grass material")
    if TOOLS.check_grass_maps(world,False)<200:
        require(not verify,"Saved ground cover missing")
        # Wait for render proxies, invalidate the old material's empty grass maps,
        # then allow asynchronous GPU readbacks before the blocking build.
        for _ in range(6):
            yield
        ue.SystemLibrary.execute_console_command(world,"grass.FlushCache")
        for _ in range(5):
            for _ in range(8):
                yield
            if TOOLS.check_grass_maps(world,True)>=200:
                break
        else:
            raise RuntimeError("Incomplete ground cover")
        actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
        for actor in actors.get_all_level_actors():
            if isinstance(actor,ue.LandscapeStreamingProxy):
                actor.modify()


def plant(actors,key,meshes,overrides,stamp):
    y,x = map(int,key.split("_"))
    center = ue.Vector((x-15.5)*100000,(y-15.5)*100000,100000)
    actor = actors.spawn_actor_from_class(ue.Actor,center)
    actor.set_actor_label(PREFIX+key)
    if not actor.root_component:
        component(actor,ue.SceneComponent)
    actor.set_actor_location(center,False,True)
    actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
    props(actor,runtime_grid="Forest",enable_auto_lod_generation=False)
    parts = []
    for name,mesh in meshes.items():
        c = component(actor,HISM)
        c.set_mobility(ue.ComponentMobility.STATIC)
        c.set_static_mesh(mesh)
        if overrides[name]:
            props(c,override_materials=overrides[name])
        c.set_collision_profile_name("BlockAll")
        props(c,component_tags=[name],generate_overlap_events=False,visible_in_ray_tracing=False,
              affect_distance_field_lighting=False,world_position_offset_disable_distance=4800)
        if name=="broadleaf":
            props(c,override_min_lod=True,min_lod=1)
        far = 122000 if name in ("spruce","fir") else 65000
        c.set_cull_distances(int(.83*far),far)
        parts.append(c)
    kept = TOOLS.bake_forest_cell((OUT/(key+".bin")).as_posix(),parts)
    require(kept>0 and kept==sum(c.get_instance_count() for c in parts),key+" bake failed")
    props(actor,tags=[stamp,str(kept)])
    return kept


def check(actors,existing,meshes,meta):
    counts = dict.fromkeys(meshes,0)
    keys = sorted(existing)
    for start in range(0,len(keys),40):
        batch = keys[start:start+40]
        ids = [existing[k].guid for k in batch]
        WP.load_actors(ids)
        loaded = {a.get_actor_label():a for a in actors.get_all_level_actors()}
        for key in batch:
            a = loaded[PREFIX+key]
            tags = list(map(str,a.get_editor_property("tags")))
            require(tags[0]==meta["tiles"][key][1],"Tile source changed "+key)
            parts = a.get_components_by_class(HISM)
            require(len(parts)==len(meshes) and sum(c.get_instance_count() for c in parts)==int(tags[1]),key)
            for c in parts:
                name = str(c.get_editor_property("component_tags")[0])
                require(c.get_editor_property("static_mesh")==meshes[name] and
                        c.get_collision_enabled()!=ue.CollisionEnabled.NO_COLLISION,key+" "+name)
                counts[name] += c.get_instance_count()
                if c.get_instance_count():
                    p = c.get_instance_transform(0,True).translation
                    y,x = map(int,key.split("_"))
                    require(int(p.x//100000)+16==x and int(p.y//100000)+16==y and 75000<p.z<151000,key)
        WP.unload_actors(ids)
        ue.SystemLibrary.collect_garbage()
    ue.log(f"FOREST: {counts} total {sum(counts.values())}")


def run():
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require("-ExecutePythonScript=" in ue.SystemLibrary.get_command_line() and
            world.get_path_name().split(".")[0]==MAP,"Dedicated Big Hole editor required")
    verify = os.getenv("HUNT_FOREST_VERIFY")=="1"
    cfg = HERE/"forest.json"
    config = json.loads(cfg.read_text())
    meta = json.loads((OUT/"forest.json").read_text())
    for key,path in dict(config=cfg,height=ROOT/"Highlands/merged.r16",rocks=ROOT/"Highlands/relief.json",
                         mask=OUT/"T_BigHoleBiomes.png").items():
        require(digest(path)==meta[key],key+" changed")
    meshes = {k:ue.load_asset(path) for k,path in config["trees"].items()}
    require(all(meshes.values()),"Tree mesh missing")
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    descs = WP.get_actor_descs()
    trees = [d for d in descs if str(d.label).startswith(PREFIX)]
    existing = {str(d.label)[len(PREFIX):]:d for d in trees}
    require(len(existing)==len(trees) and all(str(d.runtime_grid)=="Forest" and d.is_spatially_loaded
            for d in trees),"Duplicate or non-streaming forest")
    yield from prepare(world,descs,config,verify)
    tiles = meta["tiles"]
    require(existing.keys()<=tiles.keys(),"Foreign forest cells")
    if verify:
        require(existing.keys()==tiles.keys(),f"Only {len(existing)} cells")
        if any(str(d.label)=="BigHole_Spring" for d in descs):
            vistas = json.loads((ROOT/"Vistas/vistas.json").read_text())
            for key,(before,after) in vistas["trees"].items():
                require(tiles[key][1]==before,key+" changed before vistas")
                tiles[key][1] = after
        check(actors,existing,meshes,meta)
    else:
        todo = sorted(tiles.keys()-existing.keys())
        if not todo:
            raise RuntimeError("Already planted. Use VerifyForest.")
        # A fresh process per batch releases editor transactions, physics and PCG data.
        batch_size = 144
        more = len(todo)>batch_size
        todo = todo[:batch_size]
        total = 0
        overrides = {k:summer_materials(m) for k,m in meshes.items()}
        for index,key in enumerate(todo,1):
            _,stamp = tiles[key]
            require(digest(OUT/(key+".bin"))==stamp,key)
            total += plant(actors,key,meshes,overrides,stamp)
            if index%25==0:
                ue.log(f"FOREST: {index}/{len(todo)}, {total} instances")
        io = ue.EditorLoadingAndSavingUtils
        prefix = MAP.replace("/Game/","/Game/__ExternalActors__/")+"/"
        packages = [p for p in list(io.get_dirty_content_packages())+list(io.get_dirty_map_packages())
                    if p.get_name().startswith(prefix) or p.get_name()==MAP]
        ue.log(f"FOREST: Saving {len(packages)} packages with {total} new trees")
        require(len(packages)>=len(todo) and io.save_packages(packages,True),"Forest save failed")
        if more:
            ue.log("FOREST: MORE")
    ue.log("FOREST: SUCCESS")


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


execute()
