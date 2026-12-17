"""Executed only inside Unreal Editor. Generate the real map, material graphs and SoundWaves."""

from pathlib import Path
import unreal as ue

ROOT = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir()))
INPUT = ROOT / "Saved/Driftglass"
FOLDER = "/Game/Generated"
ASSETS = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
TOOLS = ue.AssetToolsHelpers.get_asset_tools()
GRAPH = ue.MaterialEditingLibrary
MP = ue.MaterialProperty


def require(result, message):
    if not result:
        raise RuntimeError(message)
    return result


def save(asset):
    require(ASSETS.save_loaded_asset(asset, False), f"Could not save {asset.get_path_name()}")


def import_asset(name, suffix):
    task = ue.AssetImportTask()
    task.filename = str(INPUT / (name + suffix))
    task.destination_path = FOLDER
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.replace_existing_settings = True
    task.save = True
    TOOLS.import_asset_tasks([task])
    return require(ASSETS.load_asset(f"{FOLDER}/{name}"), f"Could not import {task.filename}")


def texture(name, normal):
    image = import_asset(name, ".png")
    image.set_editor_property("srgb", False)
    image.set_editor_property("compression_settings", ue.TextureCompressionSettings.TC_NORMALMAP
                              if normal else ue.TextureCompressionSettings.TC_MASKS)
    save(image)
    return image


def material(name, images):
    path = f"{FOLDER}/{name}"
    if ASSETS.does_asset_exist(path):
        asset = ASSETS.load_asset(path)
        GRAPH.delete_all_material_expressions(asset)
    else:
        asset = require(TOOLS.create_asset(name, FOLDER, ue.Material, ue.MaterialFactoryNew()), path)
    unlit = name in ("Sky", "Ghost")
    model = ue.MaterialShadingModel.MSM_UNLIT if unlit else ue.MaterialShadingModel.MSM_DEFAULT_LIT
    if name == "Paint":
        model = ue.MaterialShadingModel.MSM_CLEAR_COAT
    asset.set_editor_property("shading_model", model)
    asset.set_editor_property("two_sided", True)
    asset.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT if name == "Ghost"
                              else ue.BlendMode.BLEND_OPAQUE)
    if name == "Sky":
        asset.set_editor_property("is_sky", True)

    def node(cls, x, y, **values):
        expr = require(GRAPH.create_material_expression(asset, cls, x, y), f"Cannot create {cls} in {name}")
        for key, value in values.items():
            expr.set_editor_property(key, value)
        return expr

    def connect(source, dest, pin=""):
        require(GRAPH.connect_material_expressions(source, "", dest, pin), f"{name}: cannot connect {pin}")

    def output(source, prop):
        require(GRAPH.connect_material_property(source, "", prop), f"{name}: cannot connect {prop}")

    def scalar(key, value, x, y):
        return node(ue.MaterialExpressionScalarParameter, x, y, parameter_name=key, default_value=value)

    def multiply(a, b, x, y):
        result = node(ue.MaterialExpressionMultiply, x, y)
        connect(a, result, "A")
        connect(b, result, "B")
        return result

    def blend(a, b, t, x, y):
        result = node(ue.MaterialExpressionLinearInterpolate, x, y)
        connect(a, result, "A")
        connect(b, result, "B")
        connect(t, result, "Alpha")
        return result

    def sample(key, normal):
        sampler = ue.MaterialSamplerType.SAMPLERTYPE_NORMAL if normal else ue.MaterialSamplerType.SAMPLERTYPE_MASKS
        return node(ue.MaterialExpressionTextureSample, -1450, 680 if normal else 180,
                    texture=images[key], sampler_type=sampler)

    tint = node(ue.MaterialExpressionVectorParameter, -1520, -303,
                parameter_name="Tint", default_value=ue.LinearColor(1, 1, 1, 1))
    color = multiply(node(ue.MaterialExpressionVertexColor, -1500, -99), tint, -1170, -240)
    if not unlit:
        rough = scalar("Roughness", 0.45, -1060, 485)
        if name == "Asphalt":
            masks = sample("Tarmac", False)

            def channel(index):
                mask = node(ue.MaterialExpressionComponentMask, -1120, 100 + index*126,
                            r=index == 0, g=index == 1, b=index == 2, a=False)
                connect(masks, mask)
                return mask

            grain = multiply(color, channel(0), -865, -110)
            dry = multiply(rough, channel(1), -769, 326)
            wet = multiply(channel(2), scalar("Rain", 0.0, -1040, 609), -732, 489)
            rough = blend(dry, node(ue.MaterialExpressionConstant, -727, 670, r=0.064), wet, -481, 307)
            dark = multiply(grain, node(ue.MaterialExpressionConstant, -777, 63, r=0.51), -585, 103)
            color = blend(grain, dark, wet, -393, -98)
            output(sample("Aggregate", True), MP.MP_NORMAL)
        if name == "Water":
            flow = node(ue.MaterialExpressionPanner, -1680, 680, speed_x=0.023, speed_y=0.049)
            ripple = sample("Ripples", True)
            connect(flow, ripple)
            output(ripple, MP.MP_NORMAL)
        output(color, MP.MP_BASE_COLOR)
        output(scalar("Metal", 0.0, -351, 157), MP.MP_METALLIC)
        output(rough, MP.MP_ROUGHNESS)
        output(node(ue.MaterialExpressionConstant, -301, 590, r=0.75 if name == "Glass" else 0.5), MP.MP_SPECULAR)
    if name == "Ghost":
        output(scalar("Opacity", 0.27, -310, 250), MP.MP_OPACITY)
    output(multiply(color, scalar("Light", 1.0 if unlit else 0.0, -645, -354), -201, -292), MP.MP_EMISSIVE_COLOR)
    errors = GRAPH.recompile_material(asset)
    if errors:
        raise RuntimeError(f"{name} shader compilation failed: {list(errors)}")
    save(asset)


def run():
    for name in ("Saltlight", "MirageRun", "TidalCircuit"):
        audio = import_asset(name, ".wav")
        require(isinstance(audio, ue.SoundWave), f"Expected SoundWave {name}")
        audio.set_editor_property("looping", True)
        audio.set_editor_property("compression_quality", 86)
        save(audio)
    images = {key: texture(key, key != "Tarmac") for key in ("Tarmac", "Aggregate", "Ripples")}
    for name in ("Solid", "Paint", "Glass", "Asphalt", "Water", "Sky", "Ghost"):
        material(name, images)
    levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    stage = FOLDER + "/StartLine"
    exists = ASSETS.does_asset_exist(stage)
    if exists:
        require(levels.load_level(stage), "Cannot open the race map")
    else:
        require(levels.new_level(stage, False), "Cannot create StartLine")
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    starts = [actor for actor in actors.get_all_level_actors() if isinstance(actor, ue.PlayerStart)]
    for i in range(len(starts), 2):
        require(actors.spawn_actor_from_class(ue.PlayerStart, ue.Vector(-750, i*400, 500)), "PlayerStart failed")
    if not exists or len(starts) < 2:
        require(levels.save_current_level(), "Cannot save StartLine")
    (INPUT / "prepared.txt").write_text("StartLine ready\n", encoding="utf-8")
    ue.log("Driftglass: prepared native materials, SoundWaves and StartLine.")


run()
