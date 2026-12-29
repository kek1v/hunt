"""Place the Big Hole cascade actor once, or verify its saved components."""
import json
import math
import os
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
sys.path.insert(0,str(HERE))
from falls import BOULDERS, sounds, spray_points, surface_sampler, foam_shader
from import_highlands import MAP, HISM, component, digest, populate, require
from import_vistas import SPRING, OUT, LIB, props

LABEL = "BigHole_Falls"
SPRAY = "/Game/Environment/Montana/Water/NS_BigHolePlunge"
AUDIO = "/Game/Audio/Ambient/SFX_BigHole"


def cm(point):
    return ue.Vector(*(v*100 for v in point))


def source(actor, wave, row):
    name,start,end,radius,falloff,gain,pitch = row
    center = tuple((a+b)/2 for a,b in zip(start,end))
    length = math.dist(start,end)
    rot = ue.MathLibrary.make_rot_from_z(ue.Vector(*(b-a for a,b in zip(start,end)))) if length else ue.Rotator()
    # UE capsules extend along local Z. Their half height includes the round cap.
    settings = props(ue.SoundAttenuationSettings(),attenuate=True,spatialize=True,
        attenuation_shape=ue.AttenuationShape.CAPSULE if length else ue.AttenuationShape.SPHERE,
        attenuation_shape_extents=cm((radius+length/2,radius,0)),falloff_distance=falloff*100,
        distance_algorithm=ue.AttenuationDistanceModel.NATURAL_SOUND,d_b_attenuation_at_max=-38.,
        non_spatialized_radius_start=radius*70,non_spatialized_radius_end=radius*170,
        attenuate_with_lpf=True,lpf_radius_min=radius*100,lpf_radius_max=falloff*85,
        lpf_frequency_at_min=19500.,lpf_frequency_at_max=1650.)
    c = component(actor,ue.AudioComponent)
    c.set_world_location_and_rotation(cm(center),rot,False,True)
    props(c,auto_activate=True,allow_spatialization=True,override_attenuation=True,
          attenuation_overrides=settings,volume_multiplier=gain,pitch_multiplier=pitch,component_tags=[name])
    c.set_sound(wave)


def place(actors,sample,system,clips,audio,points):
    origin = cm((3570,-970,956))
    actor = actors.spawn_actor_from_class(ue.Actor,origin)
    actor.set_actor_label(LABEL)
    if not actor.root_component:
        component(actor,ue.SceneComponent)
    actor.set_actor_location(origin,False,True)
    actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
    props(actor,runtime_grid="Forest",enable_auto_lod_generation=False)
    c = component(actor,HISM)
    c.set_mobility(ue.ComponentMobility.STATIC)
    rows = [[100*x,100*y,100*(sample(x,y)-.13*s),i*71,-12,9,s,s*.84,s*1.12]
            for i,(x,y,s) in enumerate(BOULDERS)]
    populate(c,"Rock_B",rows)
    for point in points:
        fx = component(actor,ue.NiagaraComponent)
        fx.set_world_location(cm(point),False,True)
        props(fx,auto_activate=True,allow_scalability=True,cast_shadow=False)
        fx.set_asset(system)
    for row in audio:
        source(actor,clips[row[0]],row)
    return actor


def run(verify):
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world and world.get_path_name().split(".")[0]==MAP,"Open Big Hole outside PIE")
    wp = ue.WorldPartitionBlueprintLibrary
    desc = {str(d.label):d for d in wp.get_actor_descs()}
    require("BigHole_Spring" in desc and (LABEL in desc)==verify,"Unexpected map stage")
    data = json.loads((OUT/"vistas.json").read_text())
    path = OUT/"BigHole_Spring.bin"
    require(digest(path)==data["mesh"],"Changed spring geometry")
    sample = surface_sampler(path,data)
    audio,points = list(sounds(sample)),list(spray_points(sample))
    clips = {name:ue.load_asset(AUDIO+name) for name in {row[0] for row in audio}}
    for name,wave in clips.items():
        require(wave and wave.get_editor_property("num_channels")==1 and wave.get_editor_property("looping")
                and wave.get_editor_property("duration")>6,name)
    system = ue.load_asset(SPRAY)
    require(system and system.get_editor_property("effect_type"),"Missing spray scalability")
    spring = ue.load_asset(SPRING)
    mix = LIB.get_material_property_input_node(spring,ue.MaterialProperty.MP_BASE_COLOR)
    require(any(isinstance(n,ue.MaterialExpressionCustom) and n.get_editor_property("code")==foam_shader()
                for n in LIB.get_inputs_for_material_expression(spring,mix)),"Missing impact foam")
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    if verify:
        wp.load_actors([desc[LABEL].guid])
        actor = next(a for a in actors.get_all_level_actors() if a.get_actor_label()==LABEL)
    else:
        require(all(a.get_actor_label()!=LABEL for a in actors.get_all_level_actors()),"Already placed")
        actor = place(actors,sample,system,clips,audio,points)
    fx = actor.get_components_by_class(ue.NiagaraComponent)
    emitters = actor.get_components_by_class(ue.AudioComponent)
    require(len(fx)==len(points) and all(c.get_asset()==system for c in fx),"Spray systems")
    for point in points:
        require(any((c.get_world_location()-cm(point)).length()<1 for c in fx),"Misplaced spray")
    require(len(emitters)==len(audio) and actor.get_component_by_class(HISM).get_instance_count()==len(BOULDERS),
            "Missing components")
    for c in emitters:
        name = str(c.get_editor_property("component_tags")[0])
        require(any(name==key and (c.get_world_location()-cm(tuple((x+y)/2 for x,y in zip(a,b)))).length()<1
                    and math.isclose(c.get_editor_property("volume_multiplier"),gain,abs_tol=.001)
                    for key,a,b,_,_,gain,_ in audio),"Misplaced or mistuned sound "+name)
        settings = c.get_editor_property("attenuation_overrides")
        require(c.get_editor_property("sound")==clips[name] and c.get_editor_property("auto_activate")
                and c.get_editor_property("override_attenuation") and settings.get_editor_property("spatialize")
                and settings.get_editor_property("falloff_distance")== (21000 if name.startswith("Falls") else 3900),
                "Invalid spatial sound "+name)
    if not verify:
        package = actor.get_package()
        require(package.get_name().startswith(MAP.replace("/Game/","/Game/__ExternalActors__/")+"/"),
                "Expected external actor")
        require(ue.EditorLoadingAndSavingUtils.save_packages([package],False),"Cannot save falls")
    ue.log(f"FALLS SUCCESS {len(fx)} impacts and {len(emitters)} sources")


if __name__=="__main__":
    run(os.getenv("HUNT_FALLS_VERIFY")=="1")
