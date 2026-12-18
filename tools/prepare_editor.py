"""Executed only inside Unreal Editor. Generate the real map, material graphs and SoundWaves."""

from pathlib import Path
import sys
import unreal as ue

ROOT = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_dir()))
sys.path.insert(0, str(ROOT / "tools"))
from assets import MATERIALS, SURFACES

INPUT = ROOT / "Saved/Driftglass"
FOLDER = "/Game/Generated"
ASSETS = ue.get_editor_subsystem(ue.EditorAssetSubsystem)
TOOLS = ue.AssetToolsHelpers.get_asset_tools()
GRAPH = ue.MaterialEditingLibrary
MP = ue.MaterialProperty
MASKS = ("Tarmac", "RoadWear", "Strata", "Veil", "Beads")
NORMALS = ("Ripples", "Aggregate")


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
    srgb = name not in MASKS and name not in NORMALS
    size = (image.blueprint_get_size_x(), image.blueprint_get_size_y())
    require(size == SURFACES[name], f"Unexpected dimensions for {name}: {size}")
    compression = (ue.TextureCompressionSettings.TC_DEFAULT if srgb else
                   ue.TextureCompressionSettings.TC_MASKS if name in MASKS
                   else ue.TextureCompressionSettings.TC_NORMALMAP)
    image.set_editor_property("compression_settings", compression)
    image.set_editor_property("srgb", srgb)
    image.set_editor_property("address_x", ue.TextureAddress.TA_WRAP)
    image.set_editor_property("address_y", ue.TextureAddress.TA_CLAMP if sky else ue.TextureAddress.TA_WRAP)
    save(image)
    require(image.get_editor_property("srgb") == srgb and image.get_editor_property("compression_settings") == compression,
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
    transparent = name in ("Ghost", "Particles")
    unlit = name == "Sky" or transparent
    model = ue.MaterialShadingModel.MSM_UNLIT if unlit else ue.MaterialShadingModel.MSM_DEFAULT_LIT
    if name == "Paint":
        model = ue.MaterialShadingModel.MSM_CLEAR_COAT
    elif name == "Canopy":
        model = ue.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE
    asset.set_editor_property("shading_model", model)
    asset.set_editor_property("two_sided", True)
    asset.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT if transparent else
                              ue.BlendMode.BLEND_MASKED if name == "Canopy" else ue.BlendMode.BLEND_OPAQUE)
    if name == "Sky":
        asset.set_editor_property("is_sky", True)

    def node(cls, x, y, **values):
        expr = require(GRAPH.create_material_expression(asset, cls, x, y), f"Cannot create {cls} in {name}")
        for key, value in values.items():
            expr.set_editor_property(key, value)
        return expr

    def connect(source, dest, pin=""):
        require(GRAPH.connect_material_expressions(source, "", dest, pin), f"{name}: cannot connect {pin}")

    def output(source, prop, channel=""):
        require(GRAPH.connect_material_property(source, channel, prop), f"{name}: cannot connect {prop}")

    def scalar(key, value, x, y):
        return node(ue.MaterialExpressionScalarParameter, x, y, parameter_name=key, default_value=value)

    def multiply(a, b, x, y):
        result = node(ue.MaterialExpressionMultiply, x, y)
        connect(a, result, "A")
        connect(b, result, "B")
        return result

    def sample(key, y, coords=None):
        sampler = (ue.MaterialSamplerType.SAMPLERTYPE_NORMAL if key in NORMALS else
                   ue.MaterialSamplerType.SAMPLERTYPE_MASKS if key in MASKS else
                   ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
        result = node(ue.MaterialExpressionTextureSample, -1480, y, texture=images[key], sampler_type=sampler)
        if coords is not None:
            connect(coords, result)
        return result

    def shader(label, y, code, *, channels=3, **inputs):
        kind = ue.CustomMaterialOutputType
        result = node(ue.MaterialExpressionCustom, -580, y, description=label, code=code,
                      output_type={1: kind.CMOT_FLOAT1, 2: kind.CMOT_FLOAT2, 3: kind.CMOT_FLOAT3}[channels])
        for pin, source in inputs.items():
            GRAPH.add_custom_input(result, pin)
            connect(source, result, pin)
        return result

    tint = node(ue.MaterialExpressionVectorParameter, -1520, -303,
                parameter_name="Tint", default_value=ue.LinearColor(1, 1, 1, 1))
    color = multiply(node(ue.MaterialExpressionVertexColor, -1500, -99), tint, -1170, -240)
    if name in ("Sky", "Glass"):
        panorama = node(ue.MaterialExpressionTextureSampleParameter2D, -1520, 216,
                        parameter_name="Panorama", texture=images["SkyKey"],
                        sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
    if name == "Sky":
        sky = multiply(panorama, color, -918, -90)
        clouds = node(ue.MaterialExpressionVectorParameter, -937, 144,
                      parameter_name="Overcast", default_value=ue.LinearColor(0.31, 0.33, 0.36, 1))
        # The painted disk in an 8-bit panorama clips before the filmic curve.
        # Rebuild the core in scene-linear HDR at the directional light's bearing.
        sun = node(ue.MaterialExpressionVectorParameter, -1160, 782, parameter_name="Sun",
                   default_value=ue.LinearColor(0.96, 0.34, 1, 1))
        color = shader("Solar radiance and storm front", -30, """
            float2 delta = float2(frac(UV.x - Disc.x + 0.5) - 0.5, UV.y - Disc.y);
            float angle = length(delta * float2(2 * sin(Disc.y * 3.141593), 1));
            float wet = saturate(Haze * 2.15);
            float3 sky = lerp(Dome, dot(Dome, float3(0.21,0.72,0.07)).xxx, wet * 0.81);
            float3 sunlight = lerp(float3(1,0.91,0.71), float3(1,0.69,0.31), saturate((Disc.y-0.34)*14));
            float halo = exp(-angle * 51.0);
            float core = 9.5 * (1 - smoothstep(0.0015, 0.0044, angle));
            sky = lerp(sky, sunlight, Disc.z * (1 - smoothstep(0.017,0.045,angle)));
            sky += sunlight * (halo * 1.64 + core) * Disc.z * (1-wet);
            return lerp(sky, Clouds, Haze);
        """, Dome=sky, Clouds=clouds, Haze=scalar("Haze", 0, -924, 406), Disc=sun,
                        UV=node(ue.MaterialExpressionTextureCoordinate, -1232, 555))
    if name == "Particles":
        mask = sample("Veil", 50)
        moving = sample("Veil", 350, node(ue.MaterialExpressionPanner, -1780, 350, speed_x=-0.86, speed_y=0.34))
        opacity = shader("Feathered contact, mesh or spray", 125, """
            return saturate(Strength * Atlas.r * lerp(1.0, 0.3 + Swirl.g * 1.2, Flow));
        """, channels=1, Atlas=mask, Swirl=moving, Strength=scalar("Opacity", 1, -918, 535),
                         Flow=scalar("Flow", 0, -918, 717))
        output(opacity, MP.MP_OPACITY)
    if not unlit:
        rough = scalar("Roughness", 0.45, -1060, 485)
        specular = 0.5
        if name in ("Paint", "Glass"):
            drops = sample("Beads", 783)
            rain = scalar("Rain", 0, -1022, 924)
            output(shader("Beaded water", 1090, """
                return normalize(float3((Bead.xy * 2 - 1) * Bead.z * Rain * 0.37, 1));
            """, Rain=rain, Bead=drops), MP.MP_NORMAL)
            rough = shader("Water film", 558, "return lerp(Dry, 0.108 - Bead.z * 0.076, Rain);",
                           channels=1, Rain=rain, Bead=drops, Dry=rough)
        if name == "Asphalt":
            # A whole-width road tile covers 56 m. Aggregate repeats at a much finer scale.
            wear = sample("RoadWear", 88)
            grain = sample("Tarmac", 390, node(ue.MaterialExpressionTextureCoordinate, -1790, 390,
                                              u_tiling=11, v_tiling=4))
            detail = sample("Aggregate", 773, node(ue.MaterialExpressionTextureCoordinate, -1790, 773,
                                                   u_tiling=28, v_tiling=10))
            wet = shader("Pooling between tyre paths", 760,
                         "return Rain * smoothstep(0.21, 0.83, 0.62 * Wear.g + 0.38 * Grit.b);",
                         channels=1, Wear=wear, Grit=grain, Rain=scalar("Rain", 0, -1002, 847))
            color = shader("Rubber, tar and aggregate", -89, """
                return Base * (0.16 + Grit.r * 0.93) * (Wear.r * Wear.r + 0.14) * (1.0 - 0.58 * Wet);
            """, Base=color, Wear=wear, Grit=grain, Wet=wet)
            rough = shader("Polished patches and wet sheen", 247, """
                float dry = saturate(Dry * (0.39 + 0.61 * Grit.g) - 0.21 * Wear.b);
                return lerp(dry, 0.115, Wet);
            """, channels=1, Dry=rough, Wear=wear, Grit=grain, Wet=wet)
            output(shader("Smooth puddle normals", 997, """
                return normalize(float3(Bump.xy * (1.04 - Wet), Bump.z));
            """, Bump=detail, Wet=wet), MP.MP_NORMAL)
            specular = 0.27
        elif name == "Water":
            flow = node(ue.MaterialExpressionPanner, -1791, 125, speed_x=0.016, speed_y=0.026)
            cross = node(ue.MaterialExpressionPanner, -1791, 502, speed_x=-0.023, speed_y=-0.015)
            connect(node(ue.MaterialExpressionTextureCoordinate, -2100, 502, u_tiling=3, v_tiling=4), cross)
            output(shader("Crosswind", 602, "return normalize(Swell + 0.49 * Wind);",
                          Swell=sample("Ripples", 110, flow), Wind=sample("Ripples", 506, cross)), MP.MP_NORMAL)
        elif name == "Rock":
            stone = sample("Strata", 182)
            color = shader("Erosion and bedding", -110, "return Base * (0.11 + Layers.r * Layers.r);",
                           Base=color, Layers=stone)
            output(shader("Stone relief", 723, "return normalize(float3(2 * Layers.gb - 1, 1.38));",
                          Layers=stone), MP.MP_NORMAL)
            specular = 0.23
        elif name == "Structure":
            grain = sample("Veil", 159)
            color = shader("Weathered metal and track paint", -100,
                           "return Base * (0.24 + 0.69 * Patina.b + 0.19 * Patina.g);", Base=color, Patina=grain)
        elif name == "Paint":
            edge = node(ue.MaterialExpressionFresnel, -1151, 88, exponent=2.7, base_reflect_fraction=0)
            color = shader("Metallic pigment falloff", -92,
                           "return Base * lerp(0.94, 0.48, Edge);", Base=color, Edge=edge)
            output(node(ue.MaterialExpressionConstant, -285, 785, r=1), MP.MP_CUSTOM_DATA0)
            output(shader("Lacquer", 885, "return 0.097 - 0.047 * Rain * Bead.z;",
                          channels=1, Rain=rain, Bead=drops), MP.MP_CUSTOM_DATA1)
        elif name == "Trim":
            # Fade subpixel fibres and optical moulding before they can shimmer.
            color = shader("Carbon weave and lamp prisms", -130, """
                float2 cell = float2(UV.x + UV.y, UV.y - UV.x) * 39;
                float2 pattern = cos(cell * 6.283185) * saturate(1.0 - fwidth(cell) * 1.25);
                return Base * (0.96 + 0.54 * pattern.x * pattern.y);
            """, Base=color, UV=node(ue.MaterialExpressionTextureCoordinate, -1334, 135))
        elif name == "Glass":
            specular = 0.86
            direction = node(ue.MaterialExpressionReflectionVectorWS, -2120, 61)
            coords = shader("Panorama coordinates", 362, """
                return float2(atan2(Ray.y, Ray.x) * 0.15915494, acos(clamp(Ray.z,-1,1)) * 0.31830989);
            """, channels=2, Ray=direction)
            connect(coords, panorama)
            glass = shader("Off-screen sky on tinted glass", -115, """
                return Environment * float3(0.81,0.93,1.0) * (0.11 + Edge * 0.84)
                     * smoothstep(-0.08,0.32,Ray.z);
            """, Environment=panorama, Edge=node(ue.MaterialExpressionFresnel, -1120, 71, exponent=2.1),
                           Ray=direction)
        elif name in ("Canopy", "Panel", "Facade"):
            tex = sample({"Canopy": "Frond", "Panel": "Circuit", "Facade": "Glazing"}[name], 146)
            color = multiply(color, tex, -755, -52)
            if name == "Canopy":
                output(tex, MP.MP_OPACITY_MASK, "A")
                output(color, MP.MP_SUBSURFACE_COLOR)
                specular = 0.19
        output(color, MP.MP_BASE_COLOR)
        output(scalar("Metal", 0.0, -351, 157), MP.MP_METALLIC)
        output(rough, MP.MP_ROUGHNESS)
        output(node(ue.MaterialExpressionConstant, -301, 590, r=specular), MP.MP_SPECULAR)
    if name == "Ghost":
        output(scalar("Opacity", 0.27, -310, 250), MP.MP_OPACITY)
    radiance = glass if name == "Glass" else color
    output(multiply(radiance, scalar("Light", 1.0 if unlit else 0.0, -645, -354), -201, -292), MP.MP_EMISSIVE_COLOR)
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
    images = {key: texture(key) for key in SURFACES}
    for name in MATERIALS:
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
