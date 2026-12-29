"""UE 5.9 editor only. Run in a dedicated -ExecutePythonScript process, never in PIE."""
import hashlib
import json
import os
from pathlib import Path
import re
import time

import unreal as ue

ROOT = Path(__file__).resolve().parents[2]
REGION = os.environ.get("HUNT_REGION", "BullLake")
OUT = ROOT / "Saved/Montana" / REGION
MAP = os.environ.get("HUNT_TERRAIN_MAP", "/Game/Maps/Montana/L_BullLake_4km")
MATERIAL = "/Game/Environment/Montana/" + ("M_BigHoleSurvey" if REGION == "Valley" else "M_BullLakeSurvey")


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def survey_material(origin_z):
    """Height tint for visual QA only, with no grass output or texture dependencies."""
    if ue.EditorAssetLibrary.does_asset_exist(MATERIAL):
        return ue.load_asset(MATERIAL)
    folder, name = MATERIAL.rsplit("/", 1)
    m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, ue.Material, ue.MaterialFactoryNew())
    lib = ue.MaterialEditingLibrary

    def node(kind, x, y, **properties):
        expr = lib.create_material_expression(m, kind, x, y)
        for key, value in properties.items():
            expr.set_editor_property(key, value)
        return expr

    def wire(src, dst, pin=""):
        require(lib.connect_material_expressions(src, "", dst, pin), f"Material pin {pin}")

    pos = node(ue.MaterialExpressionWorldPosition, -1500, 100)
    z = node(ue.MaterialExpressionComponentMask, -1250, 100, r=False, g=False, b=True, a=False)
    datum = 1800 if REGION == "Valley" else 700
    bias = node(ue.MaterialExpressionAdd, -1050, 100, const_b=(origin_z-datum)*100.0)
    scale = node(ue.MaterialExpressionMultiply, -850, 100, const_b=0.00001)
    alpha = node(ue.MaterialExpressionSaturate, -640, 100)
    valley = node(ue.MaterialExpressionConstant3Vector, -640, -340,
                  constant=ue.LinearColor(0.12, 0.19, 0.145, 1))
    summit = node(ue.MaterialExpressionConstant3Vector, -640, -125,
                  constant=ue.LinearColor(0.52, 0.405, 0.28, 1))
    tint = node(ue.MaterialExpressionLinearInterpolate, -320, -100)
    wire(pos, z)
    wire(z, bias, "A")
    wire(bias, scale, "A")
    wire(scale, alpha)
    wire(alpha, tint, "Alpha")
    wire(valley, tint, "A")
    wire(summit, tint, "B")
    require(lib.connect_material_property(tint, "", ue.MaterialProperty.MP_BASE_COLOR), "BaseColor")
    errors = lib.recompile_material(m)
    require(not errors, str(errors))
    require(ue.EditorAssetLibrary.save_loaded_asset(m), "Material save failed")
    return m


def light_and_spawn(actors, spawn):
    def add(kind, name, loc, rot=ue.Rotator()):
        a = actors.spawn_actor_from_class(kind, ue.Vector(*loc), rot)
        require(a, f"Could not spawn {name}")
        a.set_actor_label(name)
        a.set_editor_property("is_spatially_loaded", False)
        return a

    add(ue.PlayerStart, "PlayerStart_" + REGION, spawn, ue.Rotator(yaw=12))
    at = (0, 0, 95000)
    sun = add(ue.DirectionalLight, "SurveySun", at, ue.Rotator(pitch=-31, yaw=38))
    sun_comp = sun.get_components_by_class(ue.DirectionalLightComponent)[0]
    sun_comp.set_editor_property("mobility", ue.ComponentMobility.MOVABLE)
    sun_comp.set_editor_property("atmosphere_sun_light", True)
    sun_comp.set_editor_property("intensity", 7.5)
    add(ue.SkyAtmosphere, "SurveyAtmosphere", (0, 0, -102400))
    sky = add(ue.SkyLight, "SurveySky", at).get_components_by_class(ue.SkyLightComponent)[0]
    sky.set_editor_property("mobility", ue.ComponentMobility.MOVABLE)
    sky.set_editor_property("real_time_capture", True)


def runtime_hash(wp):
    return next((h for name in ("WorldPartitionRuntimeHashSet_0", "WorldPartitionRuntimeHashSet")
                 if (h := ue.find_object(wp, name))), None)


def partition(world):
    wp = world.get_world_settings().get_editor_property("world_partition")
    require(wp, "World Partition required")
    rt = runtime_hash(wp)
    if rt:
        desc = list(rt.get_editor_property("runtime_partitions"))
        grid = desc[0].get_editor_property("main_layer")
        grid.modify()
        # Keep the bare landscape horizon visible until distant HLODs exist.
        grid.set_editor_property("cell_size", 204800 if REGION == "Valley" else 51200)
        grid.set_editor_property("loading_range", 4600000 if REGION == "Valley" else 600000)
        rt.modify()
        rt.set_editor_property("runtime_partitions", desc)
    return wp


def create_guide(actors, label, feature):
    pts = [ue.Vector(*p) for p in feature["points_cm"]]
    a = actors.spawn_actor_from_class(ue.TargetPoint, pts[0])
    a.set_actor_label(label)
    a.set_folder_path("Montana/NHD")
    a.set_editor_property("is_editor_only_actor", True)
    a.set_editor_property("tags", ["NHD", feature["source"], str(feature["fcode"])])
    subs = ue.get_engine_subsystem(ue.SubobjectDataSubsystem)
    params = ue.AddNewSubobjectParams()
    params.set_editor_property("parent_handle", subs.k2_gather_subobject_data_for_instance(a)[0])
    params.set_editor_property("new_class", ue.SplineComponent)
    handle, reason = subs.add_new_subobject(params)
    splines = a.get_components_by_class(ue.SplineComponent)
    require(len(splines) == 1, str(reason))
    spline = splines[0]
    spline.modify()
    spline.set_spline_points(pts, ue.SplineCoordinateSpace.WORLD, False)
    spline.set_closed_loop(feature["loop"], False)
    for i in range(len(pts)):
        spline.set_spline_point_type(i, ue.SplinePointType.LINEAR, False)
    spline.update_spline()
    return a


def hydrology(ls, land, actors, base, add):
    has_layer = "NHD_Beds" in [str(l.get_layer_name()) for l in land.get_edit_layers()]
    if not has_layer and not add:
        return 0
    data = json.loads((OUT/"guides.json").read_text())
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    require(digest(base) == data["height_sha256"], "DEM does not match guides")
    if add:
        require(not has_layer, "Refusing to replace the existing NHD edit layer")
        require(digest(OUT/"beds.r16") == data["delta_sha256"], "Invalid bed delta")
        layer = land.create_edit_layer("NHD_Beds")
        ls.import_heightmap_from_file(land, "NHD_Beds", (OUT/"beds.r16").as_posix(), False, False)
        layer.set_visible(False)
        land.force_layers_full_update()
    ls.export_heightmap_to_file(land, "NHD_Beds", (OUT/"beds_check.r16").as_posix(), True)
    require(digest(OUT/"beds_check.r16") == data["delta_sha256"], "Invalid bed round trip")
    existing = {a.get_actor_label(): a for a in actors.get_all_level_actors()}
    for index, f in enumerate(data["guides"]):
        label = f"NHD_{f['kind']}_{index:03d}_" + (f["name"].replace(" ", "_") or str(f["fcode"]))
        if add:
            require(label not in existing, f"Duplicate guide {label}")
            actor = create_guide(actors, label, f)
        else:
            actor = existing[label]
        require(actor.get_editor_property("is_editor_only_actor"), f"Runtime guide {label}")
        spline = actor.get_components_by_class(ue.SplineComponent)[0]
        require(spline.get_number_of_spline_points() == len(f["points_cm"])
                and spline.is_closed_loop() == f["loop"], f"Invalid spline {label}")
        for i, pt in enumerate(f["points_cm"]):
            v = spline.get_location_at_spline_point(i, ue.SplineCoordinateSpace.WORLD)
            require(max(abs(x-y) for x,y in zip(pt, [v.x, v.y, v.z])) < 0.1, f"Moved point {label}:{i}")
    return len(data["guides"])


def execute():
    started = time.monotonic()
    manifest = json.loads((OUT/"manifest.json").read_text())
    cfg = manifest["config"]
    dims = manifest["unreal"]
    n = manifest["resolution"]
    require(re.fullmatch(r"/Game/Maps/Montana/L_[A-Za-z0-9_]+", MAP), "Unexpected map path")
    require(cfg["id"] == REGION and REGION in ("BullLake", "Valley")
            and cfg["world_origin_m"][2] == 1024, "Unexpected terrain dataset")
    tiles = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in (OUT/"ue").glob("*.r16")}
    require(tiles == manifest["tile_sha256"] and len(tiles) == cfg["ue_tiles"]**2, "Invalid tiles")
    ed = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
    levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    check = os.environ.get("HUNT_TERRAIN_VERIFY") == "1"
    add = os.environ.get("HUNT_TERRAIN_GUIDES") == "1"
    require(not add or REGION == "BullLake", "Valley channels are baked into the surface")
    require("-ExecutePythonScript=" in ue.SystemLibrary.get_command_line(), "Use dedicated editor")
    if not check:
        require(not ue.EditorAssetLibrary.does_asset_exist(MAP), "Refusing to replace an existing level")
        material = survey_material(cfg["world_origin_m"][2])
        require(levels.new_level(MAP, True), "Partitioned map creation failed")
        wp = partition(ed.get_editor_world())
        ue.log("[Terrain] Creating Landscape")
        land = ls.create_landscape(ue.Vector(*dims["center_cm"]), ue.Rotator(), ue.Vector(*dims["scale_cm"]),
                                   ue.IntPoint(cfg["components"], cfg["components"]), cfg["sections"],
                                   cfg["quads"], material, cfg["proxy_components"])
        land.set_actor_label("Landscape_" + REGION)
        layer = land.get_edit_layers()[0]
        layer.set_layer_name("USGS_3DEP")
        ue.log("[Terrain] Importing exact tiled heights")
        ls.import_heightmap_from_file(land, "USGS_3DEP", (OUT/manifest["ue_import"]).as_posix(), False, False)
        land.force_layers_full_update()
        light_and_spawn(actors, manifest["spawn_cm"])
    else:
        require(ed.get_editor_world().get_path_name().split(".")[0] == MAP, "Launch with target map")
        wp = ed.get_editor_world().get_world_settings().get_editor_property("world_partition")
        desc = ue.WorldPartitionBlueprintLibrary.get_actor_descs()
        ue.WorldPartitionBlueprintLibrary.load_actors([d.guid for d in desc if not str(d.label).startswith("Woodland_")])
        land = ls.get_landscapes()[0]
    proxies = [a for a in actors.get_all_level_actors() if isinstance(a, ue.LandscapeStreamingProxy)]
    res = ls.get_landscape_resolution(land)
    require(res.x == res.y == n, f"Invalid extent {res}")
    require(wp and len(proxies) == (cfg["components"]//cfg["proxy_components"])**2,
            f"Unexpected proxy count {len(proxies)}")
    require(all(p.get_editor_property("is_spatially_loaded") for p in proxies), "Nonspatial proxy")
    if REGION == "Valley":
        require(all(p.get_editor_property(field) == 0 for p in proxies
                    for field in ("collision_mip_level", "simple_collision_mip_level")),
                "Full resolution collision required for ridge test")
    ue.log("[Terrain] Exporting height samples")
    export = OUT/("reload.r16" if check else "roundtrip.r16")
    ls.export_heightmap_to_file(land, "USGS_3DEP", export.as_posix(), True)
    guides = hydrology(ls, land, actors, export, add)
    if check and not add and guides:
        require(not land.get_edit_layer("NHD_Beds").is_visible(), "Expected survey state: hide NHD_Beds")
        merged = OUT/"merged.r16"
        ls.export_heightmap_to_file(land, "", merged.as_posix(), True)
        require(merged.read_bytes() == export.read_bytes(), "Editor guides changed the merged DEM")
    if add:
        # SaveAllDirtyLevels skips an unchanged .umap with dirty external actors.
        io = ue.EditorLoadingAndSavingUtils
        prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"
        packages = [p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
                    if p.get_name().startswith(prefix) or p.get_name() == MAP]
        require(len(packages) >= guides+1, "Missing external actor packages")
        require(io.save_packages(packages, True), "Hydrology save failed")
        ue.log(f"[Terrain] Saved {len(packages)} packages")
    elif not check:
        require(levels.save_all_dirty_levels(), "Map save failed")
    bounds = land.get_loaded_bounds()
    to_list = lambda v: [v.x, v.y, v.z]
    require(all(abs(size - 100*cfg["size_m"]) < 0.1 for size in
                (bounds.max.x-bounds.min.x, bounds.max.y-bounds.min.y)), "Wrong footprint")
    rt = runtime_hash(wp)
    grid = rt.get_editor_property("runtime_partitions")[0].get_editor_property("main_layer") if rt else None
    report = dict(map=MAP, resolution=res.x, proxies=len(proxies), guides=guides, actor_location=to_list(land.get_actor_location()),
                  scale=to_list(land.get_actor_scale3d()), bounds=[to_list(bounds.min), to_list(bounds.max)],
                  loading_range_cm=grid.get_editor_property("loading_range") if grid else None,
                  cell_size_cm=grid.get_editor_property("cell_size") if grid else None,
                  layers=[str(l.get_layer_name()) for l in land.get_edit_layers()],
                  elapsed_s=round(time.monotonic()-started, 2))
    (OUT/("reload.json" if check else "import.json")).write_text(json.dumps(report, indent=2))
    ue.log("[Terrain] SUCCESS " + str(report))


execute()
