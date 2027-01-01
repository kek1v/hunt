"""Editor-only Landscape grass and ground shading for the Big Hole habitat atlas."""
import unreal as ue
from import_highlands import MAT, require

FOLDER = "/Game/Environment/Montana"
FOREST = FOLDER+"/M_BigHoleForest"
LIB = ue.MaterialEditingLibrary
ASSETS = ue.EditorAssetLibrary


def props(obj, **kw):
    for k,v in kw.items():
        obj.set_editor_property(k,v)
    return obj


def summer_materials(mesh):
    # Frostscape hides winter geometry with translucency, unsupported on Nanite.
    materials = [slot.material_interface for slot in mesh.get_editor_property("static_materials")]
    hidden = [i for i,m in enumerate(materials) if m and m.get_name()=="M_HiddenSnowMask"]
    if not hidden:
        return []
    name = "M_BigHoleHideSnow"
    if not ASSETS.does_asset_exist(FOLDER+"/"+name):
        m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name,FOLDER,ue.Material,ue.MaterialFactoryNew())
        props(m,blend_mode=ue.BlendMode.BLEND_MASKED,used_with_instanced_static_meshes=True,used_with_nanite=True)
        zero = props(LIB.create_material_expression(m,ue.MaterialExpressionConstant,-340,0),r=0.)
        require(LIB.connect_material_property(zero,"",ue.MaterialProperty.MP_OPACITY_MASK),"Mask pin")
        require(not LIB.recompile_material(m) and ASSETS.save_loaded_asset(m),"Summer mask")
    for i in hidden:
        materials[i] = ue.load_asset(FOLDER+"/"+name)
    return materials


def meadow_material(rebuild=False):
    name = "M_BigHoleMeadow"
    if ASSETS.does_asset_exist(FOLDER+"/"+name):
        m = ue.load_asset(FOLDER+"/"+name)
        if not rebuild:
            return m
        LIB.delete_all_material_expressions(m)
    else:
        m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name,FOLDER,ue.Material,ue.MaterialFactoryNew())
    props(m,blend_mode=ue.BlendMode.BLEND_MASKED,shading_model=ue.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE,
          two_sided=True,used_with_instanced_static_meshes=True,
          tangent_space_normal=False,opacity_mask_clip_value=.34)
    def node(cls,x,y,**kw):
        return props(LIB.create_material_expression(m,cls,x,y),**kw)

    def output(pin,code,inputs,y,scalar=False):
        ty = ue.CustomMaterialOutputType
        expr = node(ue.MaterialExpressionCustom,-410,y,code=code,description=str(pin).split(".")[-1],
                    inputs=[props(ue.CustomInput(),input_name=k) for k in inputs],
                    output_type=ty.CMOT_FLOAT1 if scalar else ty.CMOT_FLOAT3)
        for key,(src,channel) in inputs.items():
            require(LIB.connect_material_expressions(src,channel,expr,key),key)
        require(LIB.connect_material_property(expr,"",pin),str(pin))

    def atlas_sample(suffix,y,sampler):
        return node(ue.MaterialExpressionTextureSample,-1080,y,
                    texture=ue.load_asset("/Game/Frostscape/Textures/T_VegAtlas_"+suffix),sampler_type=sampler)

    color = atlas_sample("Basecolor",-520,ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
    alpha = atlas_sample("ORSSA",120,ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    rand = node(ue.MaterialExpressionPerInstanceRandom,-795,-180)
    fade = node(ue.MaterialExpressionPerInstanceFadeAmount,-795,365)
    local = node(ue.MaterialExpressionLocalPosition,-795,-640,local_origin=ue.LocalPositionOrigin.INSTANCE)
    mp = ue.MaterialProperty
    # These clumps are 21-27 cm tall in instance space. Shade the lower
    # blades independently of slope and the scale of each clump.
    output(mp.MP_BASE_COLOR,"""
float height = smoothstep(-1., 19., LocalPos.z);
float3 blade = lerp(float3(.46,.68,.48), float3(1.12,1.05,.73), Seed);
return Tint * blade * lerp(.29, 1.05, height);
""", dict(Tint=(color,"RGB"),Seed=(rand,""),LocalPos=(local,"")),-430)
    # Warm sun translucency through thin grass tips during golden hour & dawn backlighting.
    output(mp.MP_SUBSURFACE_COLOR,"""
float height = smoothstep(2., 20., LocalPos.z);
float3 blade = lerp(float3(.52,.74,.36), float3(1.08,1.02,.52), Seed);
return Tint * blade * (0.46 * height);
""", dict(Tint=(color,"RGB"),Seed=(rand,""),LocalPos=(local,"")),-600)
    output(mp.MP_OPACITY_MASK,"return Coverage*saturate(Fade*1.42+Seed*.44-.44);",
           dict(Coverage=(alpha,"A"),Fade=(fade,""),Seed=(rand,"")),70,True)
    # Upward-facing normals approximate light transmission through fine, two-sided blades.
    output(mp.MP_NORMAL,"return normalize(float3(.38*(Seed-.5),.13,1));",dict(Seed=(rand,"")),477)
    for pin,value,y in [(mp.MP_ROUGHNESS,.89,-100),(mp.MP_SPECULAR,.08,-200)]:
        require(LIB.connect_material_property(node(ue.MaterialExpressionConstant,-218,y,r=value),"",pin),str(pin))
    require(not LIB.recompile_material(m) and ASSETS.save_loaded_asset(m),name)
    return m


def grass_type(name, rows):
    path = FOLDER+"/LG_BigHole"+name
    grass = ue.load_asset(path) if ASSETS.does_asset_exist(path) else ue.AssetToolsHelpers.get_asset_tools().create_asset(
        path.split("/")[-1],FOLDER,ue.LandscapeGrassType,ue.LandscapeGrassTypeFactory())
    varieties = []
    for path,density,start,end,lo,hi in rows:
        mesh = ue.load_asset(path)
        require(mesh,path)
        # Only these two meshes use the Frostscape grass atlas UVs.
        overrides = ([meadow_material()] if path in ("/Game/Frostscape/Meshes/SM_Grass_A",
                                                    "/Game/Frostscape/Meshes/SM_Grass_B")
                     else summer_materials(mesh))
        varieties.append(props(ue.GrassVariety(),grass_mesh=mesh,override_materials=overrides,
            grass_density=ue.PerPlatformFloat(density),
            start_cull_distance=ue.PerPlatformInt(start),end_cull_distance=ue.PerPlatformInt(end),
            cast_dynamic_shadow=False,cast_contact_shadow=name=="ForestFloor",align_to_surface=True,
            scale_x=ue.FloatInterval(lo,hi),receives_decals=False,instance_world_position_offset_disable_distance=2600))
    props(grass,grass_varieties=varieties)
    require(ASSETS.save_loaded_asset(grass),name)
    return grass


def atlas(path):
    target = FOLDER+"/"+path.stem
    if ASSETS.does_asset_exist(target):
        return ue.load_asset(target)
    task = props(ue.AssetImportTask(),filename=path.as_posix(),destination_path=FOLDER,automated=True,save=False)
    ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    tex = ue.load_asset(target)
    props(tex,srgb=False,never_stream=True,compression_settings=ue.TextureCompressionSettings.TC_MASKS,
          mip_gen_settings=ue.TextureMipGenSettings.TMGS_NO_MIPMAPS)
    require(ASSETS.save_loaded_asset(tex),"Atlas save")
    return tex


def create_material(path, cfg):
    tex = atlas(path)
    inputs = [props(ue.GrassInput(),name=name,grass_type=grass_type(name,cfg[name.lower()]))
              for name in ("Meadow","Understory")]
    if ASSETS.does_asset_exist(FOREST):
        return ue.load_asset(FOREST)
    m = ASSETS.duplicate_asset(MAT,FOREST)
    require(m,"Highland material copy")
    def node(cls,x,y,**kw):
        return props(LIB.create_material_expression(m,cls,x,y),**kw)

    def connect(src,dst,pin):
        require(LIB.connect_material_expressions(src,"",dst,pin),"Missing pin "+pin)

    def custom(name,code,sources,x,y,output):
        args = [props(ue.CustomInput(),input_name=k) for k in sources]
        expr = node(ue.MaterialExpressionCustom,x,y,description=name,inputs=args,code=code,output_type=output)
        for key,src in sources.items():
            connect(src,expr,key)
        return expr

    pos = node(ue.MaterialExpressionWorldPosition,-1670,-1020)
    texture = node(ue.MaterialExpressionTextureObject,-1670,-1280,texture=tex,
                   sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    mask = custom("Habitat",
        "return Texture2DSampleLevel(Biomes,BiomesSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0).rgb;",
        dict(PosWS=pos,Biomes=texture),-1210,-1000,ue.CustomMaterialOutputType.CMOT_FLOAT3)
    out = node(ue.MaterialExpressionLandscapeGrassOutput,-390,-990,grass_types=inputs)
    pins = LIB.get_material_expression_input_names(out)
    require(len(pins)==2,str(pins))
    for i,pin in enumerate(pins):
        channel = node(ue.MaterialExpressionComponentMask,-780,-1100+i*170,r=i==0,g=i==1,b=False,a=False)
        connect(mask,channel,"")
        connect(channel,out,str(pin))
    color = ue.MaterialProperty.MP_BASE_COLOR
    shade = custom("Forest floor","return Ground*lerp(float3(1,1,1),float3(.39,.54,.42),Habitat.b);",
                   dict(Ground=LIB.get_material_property_input_node(m,color),Habitat=mask),
                   -335,-380,ue.CustomMaterialOutputType.CMOT_FLOAT3)
    require(LIB.connect_material_property(shade,"",color),"Forest floor")
    require(not LIB.recompile_material(m),"Compilation")
    require(ASSETS.save_loaded_asset(m),"Material save")
    return m
