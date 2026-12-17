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
    require(Path(task.filename).is_file(), f"Missing input {task.filename}")
    task.destination_path = FOLDER
    task.destination_name = name
    task.automated = True
    task.async_ = False
    task.replace_existing = True
    task.replace_existing_settings = True
    task.save = True
    TOOLS.import_asset_tasks([task])
    path = f"{FOLDER}/{name}.{name}"
    imported = [obj.get_path_name() for obj in task.get_objects()]
    require(path in imported or path in task.imported_object_paths,
            f"Import did not create or update {path}: {imported}")
    return require(ASSETS.load_asset(path), f"Cannot load imported asset {path}")


def texture(name):
    image = import_asset(name, ".png")
    require(isinstance(image, ue.Texture2D), f"Expected Texture2D {name}")
    sky = name.startswith("Sky")
    target = (4096, 2048) if sky else (1024, 1024) if name == "Ripples" else (2048, 2048)
    size = (image.blueprint_get_size_x(), image.blueprint_get_size_y())
    require(size == target, f"Unexpected dimensions for {name}: {size}")
    compression = (ue.TextureCompressionSettings.TC_DEFAULT if sky else
                   ue.TextureCompressionSettings.TC_MASKS if name == "Tarmac"
                   else ue.TextureCompressionSettings.TC_NORMALMAP)
    image.set_editor_property("compression_settings", compression)
    image.set_editor_property("srgb", sky)
    image.set_editor_property("address_x", ue.TextureAddress.TA_WRAP)
    image.set_editor_property("address_y", ue.TextureAddress.TA_CLAMP if sky else ue.TextureAddress.TA_WRAP)
    save(image)
    require(image.get_editor_property("srgb") == sky and image.get_editor_property("compression_settings") == compression,
            f"Incorrect sampling settings for {name}")
    return image


def material(name, images):
    path = f"{FOLDER}/{name}"
    if ASSETS.does_asset_exist(path):
        asset = ASSETS.load_asset(path)
        require(isinstance(asset, ue.Material), f"Expected a generated material at {path}")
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
    if name == "Sky":
        panorama = node(ue.MaterialExpressionTextureSampleParameter2D, -1520, 216,
                        parameter_name="Panorama", texture=images["SkyKey"],
                        sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
        sky = multiply(panorama, color, -918, -90)
        clouds = node(ue.MaterialExpressionVectorParameter, -937, 144,
                      parameter_name="Overcast", default_value=ue.LinearColor(0.31, 0.33, 0.36, 1))
        color = blend(sky, clouds, scalar("Haze", 0.0, -860, 397), -558, 76)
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
            # Puddles cover the aggregate. Blend toward the tangent-space +Z
            # normal, then renormalize so the wet highlights remain coherent.
            flat = node(ue.MaterialExpressionConstant3Vector, -1230, 966,
                        constant=ue.LinearColor(0, 0, 1, 1))
            coverage = multiply(wet, node(ue.MaterialExpressionConstant, -984, 870, r=0.93), -753, 802)
            smooth = blend(sample("Aggregate", True), flat, coverage, -494, 785)
            normal = node(ue.MaterialExpressionNormalize, -253, 771)
            connect(smooth, normal)
            output(normal, MP.MP_NORMAL)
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
    require((ROOT / "DriftglassGP.uproject").is_file(), f"Wrong UE project root: {ROOT}")
    ue.AssetRegistryHelpers.get_asset_registry().wait_for_completion()
    if not ASSETS.does_directory_exist(FOLDER):
        require(ASSETS.make_directory(FOLDER), f"Cannot create package directory {FOLDER}")
    for name in ("Saltlight", "MirageRun", "TidalCircuit"):
        audio = import_asset(name, ".wav")
        require(isinstance(audio, ue.SoundWave), f"Expected SoundWave {name}")
        require(audio.get_editor_property("num_channels") == 2 and audio.get_editor_property("duration") > 90,
                f"Unexpected channels or duration for {name}")
        audio.set_editor_property("looping", True)
        audio.set_editor_property("compression_quality", 86)
        save(audio)
        require(audio.get_editor_property("looping"), f"Looping not enabled for {name}")
    images = {key: texture(key) for key in ("Tarmac", "Aggregate", "Ripples", "SkyKey", "SkyRidge", "SkyHarbor")}
    for name in ("Solid", "Paint", "Glass", "Asphalt", "Water", "Sky", "Ghost"):
        material(name, images)
    levels = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    stage = FOLDER + "/StartLine"
    map_file = ROOT / "Content/Generated/StartLine.umap"
    exists = map_file.is_file()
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
    require(map_file.is_file() and map_file.stat().st_size, "Missing StartLine map package")
    require(sum(isinstance(a, ue.PlayerStart) for a in actors.get_all_level_actors()) >= 2,
            "The grid requires two local player starts")
    (INPUT / "prepared.txt").write_text("StartLine ready\n", encoding="utf-8")
    ue.log("Driftglass: prepared native materials, SoundWaves and StartLine.")


run()
