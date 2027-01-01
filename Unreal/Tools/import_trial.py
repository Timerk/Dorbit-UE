"""Build the disposable /Game/Trial assets with Unreal Editor 5.9's Python commandlet."""
from pathlib import Path
import json
import re
import shutil
import sys

import unreal as ue

ROOT = Path(__file__).resolve().parents[2]
SCENE = ROOT / "build/ue59/scene"
SECTOR = SCENE / "sector"
DEST = "/Game/Trial"
TOOLS = ue.AssetToolsHelpers.get_asset_tools()
LIB = ue.EditorAssetLibrary
MAT = ue.MaterialEditingLibrary
TEXTURES = {}
# Section finishes in export order, checked against scene_cache.SCENE_HASH.
# P paint, S plate, G gunmetal, T titanium, D structure, R recess, C copper,
# M fittings, N armor composite or nacre, W glazing, V sensor, X crystal, L light.
FLEET = {
    "Pinhole": "DPWPGTRLLVMCRMLL", "Longwake": "DSGTRLCWPRMPLLL",
    "Crosswind": "DNRTGLLSCRMLLPW", "Ballast": "DPGSRTLLNWCRMLL", "Farreach": "DSRTGLLMCWRMLL",
    "Breakline": "DPRTGLLCWRMLL", "Parallax": "DGRTSPWLLCVNRMLLP", "Longspan": "DSTGRMLLNCWRMLL",
    "Havenframe": "DPGRTMLWNCLRMLL", "Watchpost": "DPWTPGRLLCRMLL", "Driftward": "DPRTGLLCWVPPSRMLL",
    "Waymark": "TDPWCRGRMMLSLLL",
    "Sentinel": "DNPGRTL", "Scout": "DNPGRTL", "Heavy": "DNPGRTL", "Skirmisher": "DNPTRGL",
    "Raider": "DNPTRGL", "Marauder": "DNPTRGL", "Warden": "DNPTRGL", "Ravager": "DNPTRGL",
    "Overlord": "DNPTRGL", "Shardling": "XLPDRT", "Spireguard": "XLDTPLR", "Mothership": "DPLXRLT",
    "Husk": "DPCTRL", "Bulwark": "DPRLTC", "Siegebreaker": "DPCRLT",
    "Wisp": "NTL", "Veilcaster": "NTL", "Ascendant": "NTL",
    "Needle": "O", "Grafter": "O", "Custodian": "O",
}
RECIPES = set()
COMPLETED = set()


def run_recipe(factory, *args, **kwargs):
    """Skipped factories only supply return values for full mesh imports."""
    if not RECIPES or factory.__name__ in RECIPES:
        result = factory(*args, **kwargs)
        COMPLETED.add(factory.__name__)
        return result


def effect(factory):
    """Standalone effects have no mesh slots to supply."""
    def run(*args, **kwargs):
        return run_recipe(factory, *args, **kwargs)
    return run


def save(asset):
    if not LIB.save_loaded_asset(asset, only_if_is_dirty=False):
        raise RuntimeError(f"Unable to save {asset.get_path_name()}")
    return asset


def texture(path):
    if path in TEXTURES:
        return TEXTURES[path]
    if RECIPES and LIB.does_asset_exist(f"{DEST}/{path.stem}"):
        tex = LIB.load_asset(f"{DEST}/{path.stem}")
        if not isinstance(tex, ue.Texture2D):
            raise RuntimeError(f"Invalid cached texture for {path}")
        TEXTURES[path] = tex
        return tex
    task = ue.AssetImportTask()
    task.set_editor_property("filename", str(path))
    task.set_editor_property("destination_path", DEST)
    task.set_editor_property("automated", True)
    task.set_editor_property("replace_existing", True)
    task.set_editor_property("replace_existing_settings", True)
    TOOLS.import_asset_tasks([task])
    textures = [obj for obj in task.get_objects() if isinstance(obj, ue.Texture2D)]
    if len(textures) != 1:
        raise RuntimeError(f"Expected a single texture from {path}")
    tex = textures[0]
    normal = path.stem.endswith("-normal")
    packed = path.stem.endswith(("-orm", "-mask", "-roughness", "-surface")) or path.stem in {
        "vapour", "markings", "plates_masks", "plates_normal", "weather"}
    mode = "TC_NORMALMAP" if normal else "TC_MASKS" if packed else "TC_DEFAULT"
    if path.stem.startswith(("Hud", "Chart")):
        # Preserve small lettering, alpha edges and the fine lights in the map art.
        mode = "TC_BC7"
        tex.set_editor_property("power_of_two_mode", ue.TexturePowerOfTwoSetting.STRETCH_TO_POWER_OF_TWO)
        tex.set_editor_property("max_texture_size", 2048 if path.stem.startswith("Chart") else 128)
    tex.set_editor_property("compression_settings", getattr(ue.TextureCompressionSettings, mode))
    tex.set_editor_property("srgb", not (normal or packed))
    tex.set_editor_property("flip_green_channel", normal)  # glTF uses +Y, UE uses -Y
    if path.parent == SECTOR or path.stem.startswith("plates_"):
        tex.set_editor_property("power_of_two_mode", ue.TexturePowerOfTwoSetting.STRETCH_TO_POWER_OF_TWO)
    if path.stem.startswith("plates_"):
        tex.set_editor_property("max_texture_size", 4096)
    TEXTURES[path] = save(tex)
    return tex


def material(name, unlit=False, additive=False):
    path = f"{DEST}/{name}"
    if LIB.does_asset_exist(path):
        result = LIB.load_asset(path)
        MAT.delete_all_material_expressions(result)
    else:
        result = TOOLS.create_asset(name, DEST, ue.Material, ue.MaterialFactoryNew())
    result.set_editor_property("two_sided", not additive)
    if unlit:
        result.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
    if additive:
        result.set_editor_property("blend_mode", ue.BlendMode.BLEND_ADDITIVE)
    return result


def node(mat, kind, x, y, **properties):
    cls = getattr(ue, "MaterialExpression" + kind)
    result = MAT.create_material_expression(mat, cls, x, y)
    for name, value in properties.items():
        result.set_editor_property(name, value)
    return result


def connect(source, target, pin, output=""):
    if not MAT.connect_material_expressions(source, output, target, pin):
        raise RuntimeError(f"Could not wire {source} {output} to {target} {pin}")


def finish(mat, **channels):
    for name, source in channels.items():
        expr, output = source if isinstance(source, tuple) else (source, "")
        if not MAT.connect_material_property(expr, output, getattr(ue.MaterialProperty, "MP_" + name)):
            raise RuntimeError(f"Failed to connect {name} on {mat}")
    errors = MAT.recompile_material(mat)
    if errors:
        raise RuntimeError(f"Failed to compile {mat}: {errors}")
    return save(mat)


def custom(mat, y, code, dims=3, **inputs):
    result = node(mat, "Custom", -420, y, code=code,
                  output_type=getattr(ue.CustomMaterialOutputType, f"CMOT_FLOAT{dims}"))
    for name, source in inputs.items():
        MAT.add_custom_input(result, name)
        expr, output = source if isinstance(source, tuple) else (source, "")
        connect(expr, result, name, output)
    return result


def surface(name, data):
    mat = material(name)
    def sample(field, y, sampler="COLOR"):
        return node(mat, "TextureSample", -1000, y, texture=texture(SCENE / data[field]),
                    sampler_type=getattr(ue.MaterialSamplerType, "SAMPLERTYPE_" + sampler))

    def scale(source, amount, y, output=""):
        if isinstance(amount, list):
            factor = node(mat, "Constant3Vector", -740, y+125, constant=ue.LinearColor(*amount, 1))
        else:
            factor = node(mat, "Constant", -740, y+125, r=amount)
        mul = node(mat, "Multiply", -340, y)
        connect(source, mul, "A", output)
        connect(factor, mul, "B")
        return mul

    paint = sample("albedo", -560)
    orm = sample("orm", 0, "MASKS")
    normal = sample("normal", 400, "NORMAL")
    glow = data["glow"]
    if data["albedo"] == "Waymark-albedo.png":
        if not any(glow):
            # Only Blue grey armor has the exported coat tint. The other
            # non-emissive finishes share a cached graph and use the atlas ORM.
            armor = number(mat, int(data["color"] != [1, 1, 1]), -1030)
            position = local_position(mat, scaled=False)
            code = Path(__file__).with_name("waymark.hlsl").read_text(encoding="utf-8")
            detail = custom(mat, -820, code, 4, PositionCM=position, Paint=paint, Packed=orm,
                            Armor=armor, Edge=node(mat, "TextureCoordinate", -1500, -150, coordinate_index=1),
                            Part=node(mat, "VertexColor", -1500, -300), Patina=map_texture(mat, SECTOR / "surfaces/weather.png", 975, "MASKS"))
            color = custom(mat, -505, """
                return lerp(Coat * Detail.x, float3(.43,.48,.54), Detail.y);
            """, Coat=scale(paint, data["color"], -660), Detail=detail)
            metal = custom(mat, -240, """
                return lerp(Packed.b * (1.-.11*Armor), .94, Detail.y);
            """, 1, Packed=orm, Detail=detail, Armor=armor)
            rough = custom(mat, -70, "return Detail.z;", 1, Detail=detail)
            relief = custom(mat, 325, """
                // Differentiate the recess depth in centimetres, independent
                // of the rotation and texel density of each small UV island.
                float3 dx = ddx(PositionCM), dy = ddy(PositionCM);
                float3 n = cross(dx,dy);
                float3 slope = (cross(dy,n)*ddx(Detail.w) + cross(n,dx)*ddy(Detail.w))
                             / max(dot(n,n), 1e-6);
                float3 world = TransformLocalVectorToWorld(Parameters, slope);
                float2 bump = TransformWorldVectorToTangent(Parameters.TangentToWorld, world).xy;
                return normalize(float3(Base.xy - clamp(bump,-.3,.3), max(Base.z,.2)));
            """, Base=normal, Detail=detail, PositionCM=position)
            open_ = custom(mat, 250, "return Packed.r*lerp(.3,1.,saturate(Part.r*1.12));", 1, Packed=orm,
                           Part=node(mat, "VertexColor", -1500, -300))
            return finish(mat, BASE_COLOR=color, AMBIENT_OCCLUSION=open_,
                          METALLIC=metal, ROUGHNESS=rough, NORMAL=relief,
                          EMISSIVE_COLOR=sky_reflection(mat, rough, metal, color, open_))

    channels = dict(BASE_COLOR=scale(paint, data["color"], -520),
                    AMBIENT_OCCLUSION=(orm, "R"), METALLIC=scale(orm, data["metal"], -210, "B"),
                    ROUGHNESS=scale(orm, data["rough"], 40, "G"),
                    NORMAL=normal)
    if "specular" in data:
        channels["SPECULAR"] = number(mat, data["specular"], 630)
    if any(glow):
        if "emissive" in data:
            # The Sylith have a separate resonance atlas. Other lights use paint.
            emission = paint if data["emissive"] == data["albedo"] else sample("emissive", 715)
            channels["EMISSIVE_COLOR"] = scale(emission, glow, 390)
        else:
            channels["EMISSIVE_COLOR"] = node(mat, "Constant3Vector", -380, 420,
                                              constant=ue.LinearColor(*glow, 1))
    elif data["albedo"] != "Waymark-albedo.png":
        channels["EMISSIVE_COLOR"] = sky_reflection(mat, channels["ROUGHNESS"], channels["METALLIC"],
                                                    channels["BASE_COLOR"], (orm, "R"))
    return finish(mat, **channels)


def knob(mat, name, y, value=0.):
    """Expose a scalar, colour or texture that each hull section can set."""
    if isinstance(value, (tuple, list)):
        value = (*value, 0., 0., 0.)[:4]
        return (node(mat, "VectorParameter", -1750, y, parameter_name=name,
                     default_value=ue.LinearColor(*value)), "RGBA")
    return node(mat, "ScalarParameter", -1750, y, parameter_name=name, default_value=float(value))


def map_knob(mat, name, y, file=None, sampler="COLOR", channel=0):
    image = texture(file) if file else LIB.load_asset("/Engine/EngineResources/Black")
    sample = node(mat, "TextureSampleParameter2D", -1300, y, parameter_name=name, texture=image,
                  sampler_type=getattr(ue.MaterialSamplerType, "SAMPLERTYPE_" + sampler))
    if channel:
        connect(node(mat, "TextureCoordinate", -1550, y, coordinate_index=channel), sample, "UVs")
    return sample


def outputs(expression, **sizes):
    """Name extra results of a custom node. Its return value is the colour."""
    extra = []
    for name, dims in sizes.items():
        item = ue.CustomOutput()
        item.set_editor_property("output_name", name)
        item.set_editor_property("output_type", getattr(ue.CustomMaterialOutputType, f"CMOT_FLOAT{dims}"))
        extra.append(item)
    expression.set_editor_property("additional_outputs", extra)
    return expression


def local_direction(mat, kind, y):
    turn = node(mat, "Transform", -1250, y, transform_source_type=ue.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                transform_type=ue.MaterialVectorCoordTransform.TRANSFORM_LOCAL)
    connect(node(mat, kind, -1500, y), turn, "")
    return turn


def shell(mat, paint, packed, coat, part, edge, ports=None, **finish):
    """Share hull.hlsl between every faction. A finish replaces its parameter."""
    inputs = dict(Paint=paint, Packed=packed, Coat=coat, Part=part, Edge=edge,
                  P=local_position(mat, scaled=False),
                  Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 1200, "MASKS"), **finish)
    for key, y, value in (("Body", -1500, (0, .4, 0, 0)), ("Age", -1330, (1, .3, 0, .1)),
                          ("Core", -1160, (.4, .4, .4, 1)), ("Primer", -990, (.2, .2, .2, 1))):
        if key not in finish:
            inputs[key] = knob(mat, key, y, value)
    fixed = [*(ports or []), *[(0, 0, 0, 0)]*4]
    for i, port in enumerate(("PortA", "PortB", "PortC", "PortD")):
        inputs[port] = knob(mat, port, 1500 + i*170, fixed[i])
    # MAT.add_custom_input rebuilds pins, so declare the extra outputs last.
    return outputs(custom(mat, -620, Path(__file__).with_name("hull.hlsl").read_text(encoding="utf-8"), **inputs),
                   Metal=1, Rough=1, Open=1, Worn=1, Relief=1)


def coat_relief(mat, base, skin):
    """Add the thickness of worn paint to a tangent-space normal."""
    return custom(mat, 325, """
        float3 dx = ddx(PositionCM), dy = ddy(PositionCM);
        float3 n = cross(dx,dy);
        float3 slope = (cross(dy,n)*ddx(Height) + cross(n,dx)*ddy(Height)) / max(dot(n,n),1e-6);
        float3 world = TransformLocalVectorToWorld(Parameters, slope);
        float2 bump = TransformWorldVectorToTangent(Parameters.TangentToWorld, world).xy;
        return normalize(float3(Base.xy*Emboss - clamp(bump,-.3,.3), max(Base.z,.2)));
    """, Base=base, Height=(skin, "Relief"), PositionCM=local_position(mat, scaled=False),
        Emboss=knob(mat, "Emboss", 470, 1.))


@effect
def hull_shell():
    mat = material("M_HullShell")
    normal = map_knob(mat, "NormalMap", 400, SCENE / "Pinhole-normal.png", "NORMAL")
    skin = shell(mat, map_knob(mat, "Albedo", -560, SCENE / "Pinhole-albedo.png"),
                 map_knob(mat, "Packed", 0, SCENE / "Pinhole-orm.png", "MASKS"), knob(mat, "Coat", -1660, (1, 1, 1)),
                 node(mat, "VertexColor", -1500, -300), node(mat, "TextureCoordinate", -1500, -150, coordinate_index=1))
    light = sky_reflection(mat, (skin, "Rough"), (skin, "Metal"), skin, (skin, "Open"))
    lit = custom(mat, 700, """
        // Nacre shifts with the eye like stacked plates. Others leave Pearl at zero.
        float slant = 1.-saturate(dot(N,Eye));
        float3 film = .5+.5*cos(6.2831853*(slant*1.35+float3(0.,.33,.67))+.7);
        return Light + Marks*Glow + Pearl*film*slant*slant*Open*(.35+Light);
    """, Light=light, Marks=map_knob(mat, "Emission", 900),
        Glow=knob(mat, "Glow", 1070, 0.), Pearl=knob(mat, "Pearl", 1120, 0.), Open=(skin, "Open"),
        N=node(mat, "PixelNormalWS", -1500, 1240), Eye=node(mat, "CameraVectorWS", -1500, 1330))
    finish(mat, BASE_COLOR=skin, METALLIC=(skin, "Metal"), ROUGHNESS=(skin, "Rough"),
           AMBIENT_OCCLUSION=(skin, "Open"), SPECULAR=knob(mat, "Specular", 560, .5),
           NORMAL=coat_relief(mat, normal, skin), EMISSIVE_COLOR=lit)


@effect
def hull_glass():
    mat = material("M_HullGlass")
    tint = (knob(mat, "Tint", 420, (.05, .12, .16))[0], "")
    pane = outputs(custom(mat, -500, Path(__file__).with_name("canopy.hlsl").read_text(encoding="utf-8"),
                          P=local_position(mat, scaled=False), HullN=local_direction(mat, "VertexNormalWS", -200),
                          HullEye=local_direction(mat, "CameraVectorWS", -50), Paint=map_knob(mat, "Albedo", -560, SCENE / "Pinhole-albedo.png"),
                          Part=node(mat, "VertexColor", -1500, 100),
                          Edge=node(mat, "TextureCoordinate", -1500, 250, coordinate_index=1),
                          Tint=tint, Depth=knob(mat, "Depth", 560, 18.),
                          Seal=knob(mat, "Seal", 650, .8)), Seated=1, Inside=3)
    rough = custom(mat, 0, "return lerp(.055,.62,Seated);", 1, Seated=(pane, "Seated"))
    none = number(mat, 0., 120)
    # Two softbox bands bend with the surface. They come from the sector's sky.
    mirror = sky_reflection(mat, rough, none, pane, custom(mat, 260, "return 1.-.8*Seated;", 1, Seated=(pane, "Seated")))
    light = custom(mat, 500, """
        float3 r = reflect(-Eye,N);
        float grazing = pow(1.-saturate(dot(N,Eye)),4.);
        float band = abs(dot(r,float3(.28,-.16,.946))-.48);
        float glint = exp2(-band*30.)+.16*exp2(-band*5.);
        float sky = smoothstep(-.32,.85,r.z);
        float3 shine = (lerp(float3(.018,.027,.046),float3(.06,.19,.30),sky)+float3(.36,.60,.78)*glint)*Sheen.rgb;
        // A coated pane colours what it reflects, least at a grazing angle.
        float3 film = Tint/max(.001,max(Tint.r,max(Tint.g,Tint.b)));
        film = lerp(film,1.,.35+.65*grazing);
        return Inside + (Mirror*1.6+(.05+.95*grazing)*shine)*film*(1.-.9*Seated);
    """, Tint=tint, Inside=(pane, "Inside"), Seated=(pane, "Seated"), Mirror=mirror, Sheen=sector_light(mat, "Sheen", 1980),
        N=node(mat, "PixelNormalWS", -1500, 770), Eye=node(mat, "CameraVectorWS", -1500, 940))
    finish(mat, BASE_COLOR=pane, ROUGHNESS=rough, METALLIC=none, SPECULAR=number(mat, .75, 220), EMISSIVE_COLOR=light)


def instance(name, parent, textures, values):
    """One section's settings on a shared shader. Avoid a compile per section."""
    path = f"{DEST}/{name}"
    result = LIB.load_asset(path) if LIB.does_asset_exist(path) else TOOLS.create_asset(
        name, DEST, ue.MaterialInstanceConstant, ue.MaterialInstanceConstantFactoryNew())
    MAT.set_material_instance_parent(result, LIB.load_asset(f"{DEST}/{parent}"))
    MAT.clear_all_material_instance_parameters(result)
    for key, file in textures.items():
        MAT.set_material_instance_texture_parameter_value(result, key, texture(SCENE / file))
    for key, value in values.items():
        if isinstance(value, (tuple, list)):
            MAT.set_material_instance_vector_parameter_value(result, key, ue.LinearColor(*(*value, 0., 0., 0.)[:4]))
        else:
            MAT.set_material_instance_scalar_parameter_value(result, key, float(value))
    MAT.update_material_instance(result)
    return save(result)


def outlets(hull):
    """Drive outlets in hull centimetres. Contacts share the flight table."""
    ports = json.loads((SCENE / "map1.json").read_text(encoding="utf-8"))["exhausts"].get(hull)
    if ports:
        return [(-z*100, x*100, y*100, radius*100) for x, y, z, radius in ports]
    source = (ROOT / "Unreal/Source/Dorbit/FlightAlienDrive.h").read_text(encoding="utf-8")
    row = next((line for line in source.splitlines() if line.rstrip().endswith("// " + hull)), "")
    block = re.search(r"\{(\{[^{}]+\}(?:, \{[^{}]+\})*)\}", row)
    return [tuple(map(float, port.split(","))) for port in re.findall(r"\{([^{}]+)\}", block[1])] if block else []


def finish_of(hull, code):
    """Physical finish of one section kind, then how each builder treats it."""
    steel, alloy = (.42, .43, .45, 1), (.62, .62, .63, 1)
    #        metal rough brush weave   wear grime heat tone   layer under coat     undercoat, ring width
    kinds = {
        "P": ((0, .33, .10, 0),       (2.2, .42, .8, .13),   alloy,               (.30, .29, .27, 1.7)),
        "S": ((.82, .36, .55, 0),     (1.3, .34, .9, .12),   (.70, .70, .70, 1),  (0, 0, 0, 0)),
        "G": ((1, .43, .35, 0),       (1.2, .40, 1, .14),    (.52, .53, .56, 1),  (0, 0, 0, 0)),
        "T": ((1, .29, .95, 0),       (.8, .32, 1, .10),     (.72, .71, .69, 1),  (0, 0, 0, 0)),
        "D": ((0, .52, .05, 1),       (.9, .30, .5, .16),    (.075, .078, .082, 0), (0, 0, 0, 0)),
        "R": ((0, .80, .10, 0),       (0, .55, .4, .08),     (.05, .05, .05, 0),  (0, 0, 0, 0)),
        "C": ((1, .34, .50, 0),       (.7, .55, .7, .16),    (.93, .56, .35, 1),  (0, 0, 0, 0)),
        "M": ((.9, .27, .60, 0),      (.6, .25, .8, .08),    (.75, .74, .72, 1),  (0, 0, 0, 0)),
        "N": ((0, .47, .12, .55),     (1.7, .30, .7, .15),   (.17, .175, .18, .2), (0, 0, 0, 0)),
    }
    body, age, core, primer = map(list, kinds[code])
    values = {}
    # Wear reach, grime and paint roughness set how hard each hull has worked.
    crews = {
        "Pinhole": (.6, .55, .21), "Longwake": (.55, .5, .24), "Crosswind": (1.15, .9, .44),
        "Ballast": (1.25, 1.35, .36), "Farreach": (.7, .75, .30), "Breakline": (1.3, 1.2, .58),
        "Parallax": (.6, .55, .22), "Longspan": (.8, .7, .34), "Havenframe": (1.1, 1.3, .39),
        "Watchpost": (.75, .8, .27), "Driftward": (1.35, 1.25, .46),
        "Sentinel": (2.1, 1.1, .50), "Scout": (1.5, .9, .33), "Heavy": (1.9, 1.1, .36), "Skirmisher": (1.4, .85, .31),
        "Raider": (1.6, .9, .29), "Marauder": (3., 1.6, .47), "Warden": (2.9, 1.7, .60), "Ravager": (1.7, .8, .25),
        "Overlord": (2.1, 1., .27), "Shardling": (.9, .5, .24), "Spireguard": (1., .6, .26), "Mothership": (1.2, .7, .28),
        "Husk": (2.8, 2., .66), "Bulwark": (3.1, 2., .70), "Siegebreaker": (3.4, 2.1, .72),
        "Wisp": (.5, .5, .24), "Veilcaster": (.5, .5, .24), "Ascendant": (.6, .55, .24),
    }
    wear, grime, gloss = crews[hull]
    age[0] *= wear
    age[1] = min(1., age[1]*grime)
    if code == "P":
        body[1] = gloss
    korrath = hull in {"Husk", "Bulwark", "Siegebreaker"}
    sylith = hull in {"Wisp", "Veilcaster", "Ascendant"}
    if hull in {"Breakline", "Watchpost", "Havenframe"} and code == "P":
        primer = [.29, .30, .10, 1.9]  # Zinc chromate under the service greens.
    if hull == "Driftward" and code == "P":
        primer = [.42, .40, .36, 2.2]
    if hull == "Farreach" and code == "S":
        body[:3] = [.68, .28, .75]  # Blue anodised plate, bare where it rubs.
    if hull == "Longwake" and code == "S":
        body[:3] = [.96, .25, 1.]  # Racing titanium, polished along the wake.
    if hull == "Longspan" and code == "S":
        # Fired tile over a pale body. It chips dark and never shows metal.
        body[:3], age[3] = [0, .29, 0], .17
        core, primer = [.11, .10, .09, 0], [.62, .55, .45, 1.6]
        values["Specular"] = .62
    if hull == "Crosswind" and code in "NT":
        body[1] = .40 if code == "N" else .34
        core = [.46, .47, .49, 1] if code == "N" else core
    if code == "P" and hull in {"Sentinel", "Scout", "Heavy", "Skirmisher", "Raider", "Marauder", "Warden", "Ravager", "Overlord"}:
        primer = [.105, .036, .022, 1.7]  # Red oxide, sprayed on in a hurry.
        core, age[3] = list(steel), .20
    if korrath:
        # Cast iron with a scale of rust. Copper keeps verdigris in its joints.
        if code == "P":
            body, core, primer, age[3] = [.55, gloss, .15, 0], [.40, .37, .34, 1], [.21, .064, .019, 2.6], .30
        elif code == "C":
            body, age[1:], primer = [.92, .44, .25, 0], [.95, 1, .24], [.10, .27, .20, 2.]
        elif code in "TD":
            body[1] += .14
    if hull in {"Shardling", "Spireguard", "Mothership"} and code == "P":
        body, core, primer = [.85, gloss, .30, 0], [.55, .48, .70, 1], [0, 0, 0, 0]
    if sylith:
        if code == "N":
            # Grown nacre. It loses its lustre at the rim instead of chipping.
            body, age, core = [0, .20, 0, 0], [.5, .22, 0, .05], [.40, .36, .33, 0]
            values.update(Pearl=.22, Specular=.66)
        else:
            body, age = [.95, .27, .45, 0], [.8, .30, 1, .16]
    values.update(Body=body, Age=age, Core=core, Primer=primer)
    values.update(zip(("PortA", "PortB", "PortC", "PortD"), outlets(hull)))
    return values


def hull_section(name, hull, code, data):
    maps = dict(Albedo=data["albedo"])
    if code in "WV":
        amber = hull in {"Longspan", "Driftward"}
        tint = (.16, .10, .045) if amber else (.10, .13, .05) if hull == "Ballast" else (.05, .12, .16)
        return instance(name, "M_HullGlass", maps, dict(
            Tint=tint if code == "W" else (.035, .045, .075), Depth=19. if code == "W" else 6., Seal=.8 if code == "W" else .35))
    values = finish_of(hull, code)
    maps.update(Packed=data["orm"], NormalMap=data["normal"])
    if "emissive" in data:
        maps["Emission"] = data["emissive"]
        values["Glow"] = max(data["glow"])
    values.setdefault("Specular", data.get("specular", .5))
    # Fine atlas embossing reads as fabric under gloss. Keep it on machinery.
    values.update(Coat=data["color"], Emboss=.55 if code in "PSN" else 1.)
    return instance(name, "M_HullShell", maps, values)


def hull_damage(mat):
    return node(mat, "ScalarParameter", -1060, 1300, parameter_name="HullDamage",
                use_custom_primitive_data=True, primitive_data_index=0, default_value=0.)


@effect
def contact_shell():
    mat = material("M_ContactShell")
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    # The second UV set unwraps each plate exactly once. R is occlusion, G the
    # torn seams that glow under damage, B panel depth and A the plate tone.
    baked = map_knob(mat, "Baked", 0, SCENE / "Scout-surface.png", "MASKS", 1)
    # The same two meshes also fly as the Harbinger and Shield Drone.
    role = node(mat, "ScalarParameter", -2100, -1170, parameter_name="AssaultRole",
                use_custom_primitive_data=True, primitive_data_index=1, default_value=0.)

    def by_role(name, y, value):
        return custom(mat, y, "return lerp(Usual,Assault,Role);", 4, Usual=knob(mat, name, y, value),
                      Assault=knob(mat, "Assault" + name, y + 80, value), Role=role)

    hue, far = by_role("Hue", -2400, (1, .5, .1, 10)), "smoothstep(4.+Hue.w*1.2,54.+Hue.w*2.2,length(Pos-Eye)*.01)"
    reach = custom(mat, -2000, f"return {far};", 1, Hue=hue, Pos=node(mat, "WorldPosition", -1650, -1900),
                   Eye=node(mat, "CameraPositionWS", -1650, -1820))
    paint = custom(mat, -1800, "return Paint*lerp(1.,.42+1.02*Baked.a,Plating);", Baked=(baked, "RGBA"),
                   Paint=map_knob(mat, "Albedo", -560, SCENE / "Scout-albedo.png"), Plating=knob(mat, "Plating", -1880, .6))
    # Corner exposure smears across the largest plates. The baked map holds the detail.
    part = custom(mat, -1750, "return float4(min(lerp(1.,Part.r,.45),lerp(1.,Baked.r,.9)),Part.g,0.,0.);", 4,
                  Part=node(mat, "VertexColor", -1500, -1700), Baked=(baked, "RGBA"))
    skin = shell(mat, paint, node(mat, "Constant3Vector", -1500, -1600, constant=ue.LinearColor(1, .45, 0, 0)),
                 by_role("Coat", -1660, (1, 1, 1)), part, node(mat, "TextureCoordinate", -1500, -150, coordinate_index=2),
                 Body=by_role("Body", -1500, (0, .4, 0, 0)), Age=by_role("Age", -1330, (1, .3, 0, .1)))
    color = custom(mat, -330, """
        // Hold the species' colour once the plates are too small to resolve.
        float luma = dot(Skin,float3(.2126,.7152,.0722));
        return lerp(Skin,Hue.rgb*(1.5*luma+.015),Recall*Far);
    """, Skin=skin, Hue=hue, Far=reach, Recall=knob(mat, "Recall", -260, .3))
    relief = custom(mat, 330, """
        float3 p = Pos-Eye;
        float3 dx = ddx(p), dy = ddy(p), n = cross(dx,dy);
        // Edge on, one pixel spans whole panels and their steps turn to noise.
        float facing = abs(dot(n,p))/max(length(n)*length(p),1e-6);
        float height = Height + Baked.b*Depth*(1.-Far)*smoothstep(.04,.38,facing);
        float3 slope = (cross(dy,n)*ddx(height)+cross(n,dx)*ddy(height))/max(dot(n,n),1e-6);
        float2 bump = TransformWorldVectorToTangent(Parameters.TangentToWorld,slope).xy;
        return normalize(float3(-clamp(bump,-.42,.42),1.));
    """, Height=(skin, "Relief"), Baked=(baked, "RGBA"), Depth=knob(mat, "Depth", 430, 3.), Far=reach,
        Pos=node(mat, "WorldPosition", -1670, 960), Eye=node(mat, "CameraPositionWS", -1670, 1130))
    light = custom(mat, 825, """
        float edge = pow(1.-saturate(dot(N,ViewDir)),3.2)*(.55+.45*N.z);
        // A weak fill from over the pilot's shoulder keeps a distant hull off the
        // sky. The sector's own lights and reflections carry it up close.
        float3 keyDir = mul(float3(-.4851,.6929,-.5335),(float3x3)ResolvedView.ViewToTranslatedWorld);
        float key = saturate(.30+.70*dot(N,keyDir));
        float lift = clamp(sqrt(14./Hue.w),1.,1.4);
        float3 lit = Skin*key*key*lerp(.07,.46*lift,Far);
        lit += Hue.rgb*edge*lerp(.05,.85*lift,Far)*(.25+.75*Open);
        // Show heat first along exposed seams, then through the plating as
        // hull integrity falls.
        float hot = smoothstep(.3,.94,Damage);
        float seam = saturate(Baked.g*(1.-.65*Far));
        float ember = hot*(seam+.14*(1.-Baked.r)+.15*Far);
        return lit*(.3+.7*Open)+Mirror+float3(1.7,.21,.012)*ember;
    """, N=node(mat, "PixelNormalWS", -1050, 740), ViewDir=node(mat, "CameraVectorWS", -1050, 930),
        Skin=color, Hue=hue, Far=reach, Open=(skin, "Open"), Baked=(baked, "RGBA"), Damage=hull_damage(mat),
        Mirror=sky_reflection(mat, (skin, "Rough"), (skin, "Metal"), color, (skin, "Open")))
    finish(mat, BASE_COLOR=color, METALLIC=(skin, "Metal"), ROUGHNESS=(skin, "Rough"),
           AMBIENT_OCCLUSION=(skin, "Open"), NORMAL=relief, EMISSIVE_COLOR=light)


@effect
def contact_crystal():
    mat = material("M_ContactCrystal")
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    baked = map_knob(mat, "Baked", 0, SCENE / "Shardling-surface.png", "MASKS", 1)
    hue = knob(mat, "Hue", -700, (.48, .05, 1, 10))
    stone = outputs(custom(mat, -500, """
        // Obsidian is black until the eye finds a cleavage inside it. Refract
        // into the shard and catch three fixed planes at two depths.
        float3 n = normalize(HullN), v = -normalize(HullEye);
        float facing = saturate(-dot(v,n));
        float3 r = refract(v,n,.62);
        float3 light = 0.;
        float pixel = max(length(ddx(P)),length(ddy(P)));
        [unroll] for (int i=0; i<2; i++)
        {
            float depth = i ? 26. : 9.;
            float3 q = P+r*depth/max(.35,-dot(r,n));
            float3 cut = float3(dot(q,float3(.81,.47,.35)),dot(q,float3(-.36,.88,.31)),dot(q,float3(.22,-.41,.89)))/(i ? 61. : 37.);
            float3 f = abs(frac(cut)-.5);
            float width = .018+.05*saturate(pixel*.06);
            float plane = exp2(-min(f.x,min(f.y,f.z))/width);
            float bay = frac(52.98*frac(dot(floor(cut),float3(.0671,.0584,.0937))));
            // Light a few broken cleavages. Whole planes would cross like a lattice.
            plane *= smoothstep(.66,.94,bay);
            light += lerp(Hue.rgb,float3(.262,.045,1.),i ? .8 : .5)*(plane*(i ? .12 : .20)+bay*bay*(i ? .045 : .02));
        }
        float vein = Baked.a*Baked.a;
        float edge = 1.-smoothstep(.2,2.6,min(Edge.x,Edge.y)+pixel*.5);
        float rim = pow(1.-facing,3.);
        Inner = light*(.35+.65*facing)*(.4+.6*Baked.r)+float3(.262,.045,1.)*vein*1.15+Hue.rgb*(edge*.20+rim*.16);
        Rough = lerp(.10,.30,saturate(vein*1.4))+.14*(1.-Baked.r);
        return lerp(float3(.010,.006,.020),Paint*.35,.5)*(.4+.6*Baked.r)+edge*float3(.05,.03,.09);
    """, HullN=local_direction(mat, "VertexNormalWS", -350), HullEye=local_direction(mat, "CameraVectorWS", -250),
        P=local_position(mat, scaled=False), Hue=hue, Baked=(baked, "RGBA"),
        Edge=node(mat, "TextureCoordinate", -1500, -150, coordinate_index=2),
        Paint=map_knob(mat, "Albedo", -560, SCENE / "Shardling-albedo.png")), Inner=3, Rough=1)
    none = number(mat, 0., 120)
    light = custom(mat, 700, """
        float burn = smoothstep(.3,.94,Damage);
        return Inner+Mirror*1.7+float3(1.7,.21,.012)*burn*(.10+.5*Baked.g);
    """, Inner=(stone, "Inner"), Baked=(baked, "RGBA"), Damage=hull_damage(mat),
        Mirror=sky_reflection(mat, (stone, "Rough"), none, stone, (baked, "R")))
    finish(mat, BASE_COLOR=stone, METALLIC=none, ROUGHNESS=(stone, "Rough"), SPECULAR=number(mat, .72, 220),
           AMBIENT_OCCLUSION=(baked, "R"), EMISSIVE_COLOR=light)


def contact_section(name, hull, code, data):
    maps = dict(Albedo=data["albedo"], Baked=data["finish"])
    hue = (*data["hue"], data["diameter"])
    if code == "X":
        return instance(name, "M_ContactCrystal", maps, dict(Hue=hue))
    values = finish_of(hull, code)
    # The exported gains lifted unlit paint. Real metal gets its light from
    # reflections, and structure stays dark enough to separate the armor.
    gain = {"P": 1., "N": .62, "G": .92, "T": 1.35, "C": 1.15, "D": .55, "R": .5}[code]
    if hull in {"Husk", "Bulwark", "Siegebreaker"} and code == "P":
        gain = .8
    coat = [gain*c for c in data["color"]]
    # Polished metal sparkles at range under the full plate relief.
    values.update(Coat=coat, Hue=hue, Depth=100*data["relief"]*(.4 if values["Body"][0] > .8 else 1.), Recall=.7*data["recall"] if code in "PCN" else .22,
                  Plating={"P": .55, "N": .75}.get(code, .45))
    for key in ("Body", "Age"):
        values["Assault" + key] = values[key]
    role = data.get("assault")
    values["AssaultHue"] = (*role["hue"], role["diameter"]) if role else hue
    values["AssaultCoat"] = [gain*c for c in role["color"]] if role else coat
    if role and code == "P":
        body, age = list(values["Body"]), list(values["Age"])
        if hull == "Overlord":  # Harbinger: fired crimson over a scorched frame.
            body[1], age[0:3] = .42, [age[0]*1.35, min(1., age[1]*1.7), 1.]
        else:  # Shield Drone: pale ceramic, kept clean for its field.
            body[1], age[0:2] = .22, [age[0]*.45, age[1]*.6]
        values.update(AssaultBody=body, AssaultAge=age)
    if role and hull == "Overlord" and code == "N":
        values["AssaultCoat"] = [.55*c for c in values["AssaultCoat"]]
    return instance(name, "M_ContactShell", maps, values)


def orchard(name, hull):
    mat = material(name)
    paint = node(mat, "VertexColor", -1500, -350)
    # The axle and cutters share one draw. Vertex alpha separates pigments,
    # permanent light and the Custodian's switchable firing lenses.
    armed = node(mat, "ScalarParameter", -940, -90, parameter_name="Armed", default_value=0.)
    baked = node(mat, "TextureCoordinate", -1500, 60, coordinate_index=2)
    # Each pigment was one growth habit of the machine. Give it one substance.
    kind = custom(mat, -2300, """
        float lit = step(.25,Mask);
        float shell = step(.8,Paint.g)*(1.-lit);
        float brass = step(.6,Paint.r)*(1.-shell)*(1.-lit);
        float leaf = step(1.8*Paint.r,Paint.g)*(1.-lit);
        return float4(shell,brass,leaf,step(.35,Paint.r)*(1.-shell)*(1.-brass)*(1.-lit));
    """, 4, Paint=paint, Mask=(paint, "A"))
    body = custom(mat, -2200, """
        float4 body = float4(0.,.58,.12,.75);            // Dark woven composite.
        body = lerp(body,float4(0.,.31,.05,0.),Kind.x);  // Ivory ceramic.
        body = lerp(body,float4(.96,.27,.75,0.),Kind.y); // Turned brass.
        body = lerp(body,float4(.12,.24,.10,0.),Kind.z); // Glazed leaf.
        return lerp(body,float4(.92,.38,.45,0.),Kind.w); // Cast steel.
    """, 4, Kind=kind)
    age = custom(mat, -2100, """
        return float4(.9+.7*Kind.x+.9*Kind.z,.52+.2*Kind.y,.8,.14+.08*Kind.z);
    """, 4, Kind=kind)
    core = custom(mat, -2000, """
        float4 core = float4(.10,.105,.11,.2);
        core = lerp(core,float4(.19,.15,.11,0.),Kind.x);
        core = lerp(core,float4(.86,.60,.33,1.),Kind.y);
        core = lerp(core,float4(.56,.50,.38,1.),Kind.z);
        return lerp(core,float4(.66,.67,.68,1.),Kind.w);
    """, 4, Kind=kind)
    primer = custom(mat, -1900, """
        return lerp(lerp(float4(0.,0.,0.,0.),float4(.44,.37,.25,1.7),Kind.x),float4(.030,.085,.062,1.8),Kind.z);
    """, 4, Kind=kind)
    pigment = custom(mat, -1800, """
        float t = UV.y, a = 6.2831853*UV.x;
        float facet = cos(5.*a+1.6*t);
        float seam = abs(frac(4.*t+.16*facet)-.5);
        float ridge = (1.-smoothstep(.01,.065,seam))*(1.-smoothstep(.012,.055,fwidth(t)));
        float3 tone = pow(saturate(Paint),2.2);
        // Leaves darken towards the root and carry one pale midrib each.
        float rib = exp2(-abs(facet-1.)*46.)*(1.-smoothstep(.01,.04,fwidth(UV.x)));
        tone = lerp(tone,tone*lerp(float3(.30,.62,.66),float3(1.05,1.,.80),smoothstep(.02,.9,t))+rib*float3(.07,.10,.05),Kind.z);
        tone = lerp(tone,tone*lerp(1.,.80+.20*facet,.6),Kind.x);
        tone = lerp(tone,float3(.80,.50,.22),Kind.y*.75);
        tone = lerp(tone,float3(.40,.42,.44),Kind.w*.8);
        return tone*(1.-.62*ridge);
    """, UV=node(mat, "TextureCoordinate", -1500, -570), Paint=paint, Kind=kind)
    white = node(mat, "Constant3Vector", -1500, -700, constant=ue.LinearColor(1, 1, 1, 1))
    ports = outlets(hull)
    skin = shell(mat, pigment, node(mat, "Constant3Vector", -1500, -1600, constant=ue.LinearColor(1, .45, 0, 0)), white,
                 custom(mat, -1700, "return float4(Baked,0.,0.);", 4, Baked=baked),
                 node(mat, "TextureCoordinate", -1500, -150, coordinate_index=1), ports,
                 Body=body, Age=age, Core=core, Primer=primer)
    lens = custom(mat, 100, """
        float facet = cos(31.415927*UV.x+1.6*UV.y);
        float3 warning = lerp(float3(.035,.94,.31),float3(1.,.17,.004),Armed);
        return lerp(pow(saturate(Paint),2.2),warning,step(.75,Mask))*(.62+.30*facet);
    """, UV=node(mat, "TextureCoordinate", -1500, -570), Paint=paint, Mask=(paint, "A"), Armed=armed)
    color = custom(mat, -280, "return lerp(Skin,Lens,step(.25,Mask));", Skin=skin, Lens=lens, Mask=(paint, "A"))
    rough = custom(mat, -160, "return lerp(Rough,.22,step(.25,Mask));", 1, Rough=(skin, "Rough"), Mask=(paint, "A"))
    metal = custom(mat, -20, "return Metal*(1.-step(.25,Mask));", 1, Metal=(skin, "Metal"), Mask=(paint, "A"))
    light = custom(mat, 215, """
        float edge = pow(1.-saturate(dot(N,ViewDir)),2.5);
        float lit = step(.25,Mask);
        float far = smoothstep(25.,140.,length(Pos-Eye)*.01);
        float fill = lerp(.025,.17,far)+edge*lerp(.06,.24,far);
        float heat = smoothstep(.3,.94,Damage)*(.12+.88*smoothstep(.12,.62,1.-Open));
        float3 armor = Skin*fill*Open+Mirror+float3(1.55,.16,.008)*heat;
        return lerp(armor,Lens*(1.4+edge+1.5*Armed*step(.75,Mask)),lit);
    """, N=node(mat, "PixelNormalWS", -960, 205), ViewDir=node(mat, "CameraVectorWS", -960, 400),
        Skin=skin, Lens=lens, Open=(skin, "Open"), Mask=(paint, "A"), Armed=armed, Damage=hull_damage(mat),
        Mirror=sky_reflection(mat, rough, metal, color, (skin, "Open")),
        Pos=node(mat, "WorldPosition", -1670, 960), Eye=node(mat, "CameraPositionWS", -1670, 1130))
    return finish(mat, BASE_COLOR=color, ROUGHNESS=rough, METALLIC=metal, AMBIENT_OCCLUSION=(skin, "Open"),
                  EMISSIVE_COLOR=light)


def usage(mat):
    for feature in ("NANITE", "INSTANCED_STATIC_MESHES"):
        MAT.set_base_material_usage(mat, getattr(ue.MaterialUsage, "MATUSAGE_" + feature))


def map_texture(mat, file, y, sampler="COLOR", sample=False):
    return node(mat, "TextureSample" if sample else "TextureObject", -1260, y, texture=texture(file),
                sampler_type=getattr(ue.MaterialSamplerType, "SAMPLERTYPE_" + sampler))


def number(mat, value, y):
    return node(mat, "Constant", -750, y, r=float(value))


def local_position(mat, scaled=True):
    # LocalPosition is instance relative on UE 5.9, also for instanced meshes.
    pos = node(mat, "LocalPosition", -1840, -850)
    if not scaled:
        return pos
    metric = custom(mat, -855, """
        float3x3 basis = DFToFloat3x3(GetInstanceToWorldDF(Parameters));
        return LocalCM * float3(length(basis[0]),length(basis[1]),length(basis[2]));
    """, LocalCM=pos)
    projected = node(mat, "VertexInterpolator", -1330, -855)
    connect(metric, projected, "")
    return projected


def world_inputs(mat):
    normal = node(mat, "VertexInterpolator", -1220, -690)
    connect(node(mat, "VertexNormalWS", -1550, -690), normal, "")
    return dict(SmoothN=normal, PositionCM=local_position(mat))


def surface_relief(mat, detail):
    # Differentiate plate depth on the rendered triangle. The frigate has no usable UVs.
    return custom(mat, 475, """
        float3 p = Pos-Eye;
        float3 dx = ddx(p), dy = ddy(p);
        float3 n = cross(dx,dy);
        float3 slope = (cross(dy,n)*ddx(Detail.w) + cross(n,dx)*ddy(Detail.w)) / max(dot(n,n),1e-6);
        float2 bump = TransformWorldVectorToTangent(Parameters.TangentToWorld, slope).xy;
        return normalize(float3(-clamp(bump,-.48,.48),1.));
    """, Detail=detail, Pos=node(mat, "WorldPosition", -1670, 960),
        Eye=node(mat, "CameraPositionWS", -1670, 1130))


def sector_light(mat, name, y):
    """A colour or direction SectorLighting.cpp sets for every material on arrival."""
    # The defaults only light thumbnails.
    defaults = {"Air": (.007, .021, .039, 1.), "Sheen": (1., 1., 1., 1.),
                "SunAxis": (-.35, -.823, .45, 0.), "SunGlow": (.10, .074, .047, 1.),
                "World": (.843, -.471, .26, .322), "Worldshine": (.10, .20, .34, 0.)}
    path = f"{DEST}/SectorLight"
    shared = LIB.load_asset(path) if LIB.does_asset_exist(path) else TOOLS.create_asset(
        "SectorLight", DEST, ue.MaterialParameterCollection, ue.MaterialParameterCollectionFactoryNew())
    # Keep the entries of an earlier import. Compiled materials refer to them by identifier.
    entries = list(shared.get_editor_property("vector_parameters"))
    known = {str(entry.get_editor_property("parameter_name")) for entry in entries}
    if defaults.keys() - known:
        for key in [key for key in defaults if key not in known]:
            entry = ue.CollectionVectorParameter()
            entry.set_editor_property("parameter_name", key)
            entry.set_editor_property("default_value", ue.LinearColor(*defaults[key]))
            entries.append(entry)
        shared.set_editor_property("vector_parameters", entries)
        save(shared)
    return node(mat, "CollectionParameter", -1250, y, collection=shared, parameter_name=name)


def clearance_along(mat, reach, y):
    """Distance from a point on the mirrored ray to the closest surface, in centimetres.

    Each lookup in the global distance field cost about .1 ms on the docks with an RTX 2050 laptop."""
    probe = custom(mat, y, "return Pos + N*30. + reflect(-Eye,N)*Reach;", Reach=number(mat, reach, y),
                   Pos=node(mat, "WorldPosition", -1720, y), N=node(mat, "PixelNormalWS", -1720, y + 130),
                   Eye=node(mat, "CameraVectorWS", -1720, y + 260))
    field = node(mat, "DistanceToNearestSurface", -200, y)
    connect(probe, field, "")
    return field


def sky_reflection(mat, rough, metal, color, occlusion):
    # The sky is an unlit camera-relative mesh. Sample the same panorama
    # along the reflected ray, letting UE handle direct lights and shadows.
    return custom(mat, 805, """
        float3 r = reflect(-Eye,N);
        float2 uv = float2(atan2(r.y,r.x)*.15915494+.5,acos(clamp(r.z,-1.,1.))*.31830989);
        float3 cloud = Texture2DSampleLevel(Sky,SkySampler,uv,2.+Rough*6.).rgb;
        float spread = .034 + Rough*Rough*.64;
        float band = abs(dot(r,normalize(float3(.12,-.56,1.))));
        float dust = exp2(-band/(.085+spread));
        float3 radiance = (.022 + .36*cloud) * float3(.56,.76,1.) +
                          dust*float3(.084,.25,.46) * (.58 + cloud);
        // Restrict the bright edge of the dust lane to clear, polished facets.
        float streak = exp2(-abs(band-.115)/(.011+.22*Rough*Rough));
        radiance += float3(.25,.39,.55)*streak*saturate(1.5-2.6*Rough);
        // A broad reflected limb on the polished hull and dock panels. Keep
        // the dark seams unlit and broaden the highlight on brushed metal.
        float horizon = abs(r.z + .18);
        float limb = exp2(-horizon / (.035 + spread)) * (1.-saturate(Rough));
        radiance += float3(.13,.25,.39) * limb;
        // The panorama takes the sector's own cast.
        radiance *= Sheen.rgb;
        // The sector's world hangs in that sky with the phase the pilot sees.
        float ahead = dot(r,World.xyz);
        float3 q = (r-World.xyz*ahead)/World.w;
        float d = length(q), soft = .03+1.1*Rough*Rough;
        float3 face = q/max(1.,d);
        face -= World.xyz*sqrt(saturate(1.-dot(face,face)));
        float day = lerp(saturate(1.1*dot(face,SunAxis.xyz)+.05),1.,Worldshine.a);
        float front = step(0.,ahead);
        radiance = lerp(radiance,Worldshine.rgb*(.04+day),front*(1.-smoothstep(1.-soft,1.+soft,d)));
        radiance += Worldshine.rgb*day*front*1.4*exp2(-abs(d-1.)/(.04+soft));
        // The solar disc itself is a direct light with shadows. This is its corona.
        radiance += SunGlow.rgb*pow(saturate(dot(r,SunAxis.xyz)),lerp(22.,3.,Rough));
        // Structure close to the mirrored ray hides the sky. What it shows
        // instead comes from screen-space or Lumen reflections.
        float lean = max(.22,dot(N,r));
        float open = saturate(Gap/(30.+400.*lean));
        radiance *= lerp(.12,1.,open*open*(3.-2.*open));
        float grazing = .46*pow(1.-saturate(dot(N,Eye)),5.);
        float3 f0 = lerp(float3(.04,.04,.04),Coat,Metal);
        float3 fresnel = lerp(f0,max(f0,1.-Rough),grazing);
        return radiance * fresnel * (1.-.85*Rough) * Occlusion*Occlusion;
    """, Rough=rough, Metal=metal, Coat=color, Occlusion=occlusion, Eye=node(mat, "CameraVectorWS", -1450, 1280),
        N=node(mat, "PixelNormalWS", -1440, 1440), Sheen=sector_light(mat, "Sheen", 1830),
        SunAxis=sector_light(mat, "SunAxis", 1910), SunGlow=sector_light(mat, "SunGlow", 1990),
        World=sector_light(mat, "World", 2070), Worldshine=sector_light(mat, "Worldshine", 2150),
        Gap=clearance_along(mat, 900., 2300),
        Sky=map_texture(mat, SECTOR / "nebula-panorama.png", 1670))


def dressing(name, data):
    mat = material(name)
    usage(mat)
    style = data["style"]
    paint = node(mat, "VertexColor", -1210, -435)
    color = node(mat, "Constant3Vector", -1020, -220, constant=ue.LinearColor(*data["color"], 1))
    inputs = dict(Paint=paint, Albedo=color)
    code = "float3 p = Paint.rgb * Albedo.rgb;"
    if style in ("panel", "wreck"):
        inputs.update(PositionCM=local_position(mat, scaled=False), Map=map_texture(mat, SCENE / data["albedo"], 0))
        code += f"float3 pos = PositionCM * {0.01 / data['tile']};" + """
            float3 w = pow(abs(normalize(cross(ddx(pos),ddy(pos)))), 5.);
            w /= max(.001, w.x+w.y+w.z);
            float3 face = Texture2DSample(Map,MapSampler,pos.yz).rgb * w.x
                        + Texture2DSample(Map,MapSampler,pos.xz).rgb * w.y
                        + Texture2DSample(Map,MapSampler,pos.xy).rgb * w.z;
            p *= .12 + face * .82;
        """
    elif "albedo" in data and style != "markings":
        inputs.update(Map=map_texture(mat, SCENE / data["albedo"], 0, sample=True))
        code += "p *= Map.rgb;"
    channels = dict(BASE_COLOR=custom(mat, -450, code + "return p;", **inputs),
                    METALLIC=number(mat, data["metal"], 275), ROUGHNESS=number(mat, data["rough"], 390))
    if "normal" in data:
        channels["NORMAL"] = map_texture(mat, SCENE / data["normal"], 580, "NORMAL", True)
    if data.get("albedo") == "freighter-panel-albedo.png" and not any(data["glow"]):
        detail = custom(mat, -860, Path(__file__).with_name("salvage.hlsl").read_text(encoding="utf-8"), 4,
                        PositionCM=inputs["PositionCM"], TileCM=number(mat, 100*data["tile"], -1100),
                        Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 585, "MASKS"))
        color = custom(mat, -295, """
            return lerp(Plate*Detail.x, float3(.46,.51,.56), Detail.y);
        """, Plate=channels["BASE_COLOR"], Detail=detail)
        metal = custom(mat, 185, """
            float alloy = .25 + .94*Base - .55*(Detail.z-.35);
            return lerp(saturate(alloy),.94,Detail.y);
        """, 1, Base=channels["METALLIC"], Detail=detail)
        rough = custom(mat, 315, "return Detail.z;", 1, Detail=detail)
        channels.update(BASE_COLOR=color, METALLIC=metal, ROUGHNESS=rough)
        # Only the pale external cladding sees the full sky. The exposed
        # inner ribs and burnt frame are lit by the surviving deck lamps.
        if max(data["color"]) > .3:
            channels["NORMAL"] = surface_relief(mat, detail)
            occlusion = custom(mat, 640, "return saturate(Detail.x);", 1, Detail=detail)
            channels["EMISSIVE_COLOR"] = sky_reflection(mat, rough, metal, color, occlusion)
    if style == "panel" and data["albedo"] == "gantry-panel-albedo.png":
        channels["ROUGHNESS"] = custom(mat, 350, """
            float3 p = PositionCM*.00014;
            float3 w = abs(normalize(cross(ddx(p),ddy(p))));
            w *= w;
            return dot(w, float3(Texture2DSample(Map,MapSampler,p.yz).r,
                Texture2DSample(Map,MapSampler,p.xz).r,Texture2DSample(Map,MapSampler,p.xy).r));
        """, 1, PositionCM=inputs["PositionCM"],
            Map=map_texture(mat, SECTOR / "gantry-roughness.png", 740, "MASKS"))
    if style == "kit":
        # Pick the projection plane in the part's own frame. A world-space
        # normal would collapse the coordinates on rotated trusses and caps.
        face = custom(mat, -310, """
            float3 q = PositionCM*.01;
            float3 n = abs(cross(ddx(q),ddy(q)));
            float2 p = n.z>max(n.x,n.y) ? q.xy : (n.y>n.x ? q.xz : q.yz);
            float2 course = p / float2(19.,11.);
            float bay = floor(course.y/3.);
            course.x *= 1.+.5*frac(bay*.618034);
            course.y -= floor(course.y/3.)*3.;
            if (course.y>1.) course.y = 1.+(course.y-1.)*.5;
            float2 edge = abs(frac(course)-.5);
            float joint = max(edge.x,edge.y);
            float reach = max(length(ddx(p)),length(ddy(p)));
            float seam = smoothstep(.475,.499,joint) * (1.-smoothstep(.62,2.4,reach));
            float lip = exp(-abs(joint-.458)*93.) * (1.-smoothstep(.7,1.9,reach));
            float plate = Texture2DSample(PanelMap,PanelMapSampler,p/35.).r;
            float4 broad = Texture2DSample(Grain,GrainSampler,p/109.+.23);
            float4 grain = Texture2DSample(Grain,GrainSampler,p/float2(21.,43.));
            float run = smoothstep(.29,.72,grain.g*.58+broad.g*.42);
            float chips = grain.a * (1.-smoothstep(.42,1.3,reach));
            float wear = saturate(.58*run + .42*smoothstep(.35,.8,broad.r) +
                                  .25*grain.g + .32*chips + .28*seam);
            float variation = frac(52.982*frac(dot(floor(course),float2(.06711,.005837))));
            float tone = (.3+.85*plate+.32*variation+.16*grain.r)*(1.-seam*.51)+.14*lip;
            float2 local = UnitCM.xy*.02;
            float2 extent = abs(q.xy / (local + .00001));
            float roundness = min(extent.x,extent.y)/max(.001,max(extent.x,extent.y));
            // End plates on the large Aegis drives. Use the original local
            // coordinates so both ends track the non-uniform instance scale.
            if (abs(UnitCM.z)>49.95 && min(extent.x,extent.y)>9. && roundness>.63 && n.z>max(n.x,n.y))
            {
                float r = length(local);
                float a = atan2(local.y,local.x)*.15915494;
                float fan = exp2(-abs(frac(a*16.+.5)-.5)*16.);
                float annulus = smoothstep(.18,.21,r)*(1.-smoothstep(.54,.56,r));
                float ring = exp2(-98.*abs(r-.55))+exp2(-110.*abs(r-.21));
                float groove = smoothstep(.31,.38,abs(frac(r*18.)-.5));
                float hub = 1.-smoothstep(.1,.14,r);
                float rim = smoothstep(.565,.58,r)*(1.-smoothstep(.72,.74,r));
                tone = lerp(tone, .36+.42*plate+.23*grain.r, 1.-smoothstep(.76,.78,r));
                tone *= 1.-annulus*(.64+.23*groove);
                tone += annulus*fan*1.1 + ring*1.65 + rim*.39 - .22*hub;
                wear = saturate(wear + annulus*.55 - ring*.7);
            }
            float rib = 1.-.67*smoothstep(.22,.5,abs(frac(p.x*.38+p.y*.47)-.5))*(1.-smoothstep(.3,1.6,reach));
            return float4(tone, saturate(.51-.25*plate+.21*seam+.32*wear+.12*grain.b), rib, wear);
        """, 4, PositionCM=local_position(mat), UnitCM=local_position(mat, scaled=False),
             PanelMap=map_texture(mat, SCENE / "station-panels.png", 210),
             Grain=map_texture(mat, SECTOR / "surfaces/weather.png", 575, "MASKS"))
        channels["BASE_COLOR"] = custom(mat, -470, """
            return Paint.rgb * Detail.x * (1.-float3(.56,.64,.72)*Detail.w);
        """, Paint=paint, Detail=face)
        channels["METALLIC"] = number(mat, .48, 710)
        channels["ROUGHNESS"] = custom(mat, 340, "return Detail.y;", 1, Detail=face)
        channels["EMISSIVE_COLOR"] = custom(mat, 65,
            "return Paint.rgb * (1.-smoothstep(.59,.7,Tag)) * 2.8 * Detail.z;", Paint=paint, Tag=(paint,"A"), Detail=face)
    elif any(data["glow"]):
        channels["EMISSIVE_COLOR"] = node(mat, "Constant3Vector", -680, 0,
                                         constant=ue.LinearColor(*(v * 2.4 for v in data["glow"]), 1))
    if style == "markings":
        mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_MASKED)
        # Fade the stencils at two scales using the original station paint mask.
        stencil = custom(mat, 50, """
            float3 q = PositionCM*.01;
            float3 n = abs(cross(ddx(q),ddy(q)));
            float2 p = n.z>max(n.x,n.y) ? q.xy : (n.y>n.x ? q.xz : q.yz);
            float4 patina = Texture2DSample(Weather,WeatherSampler,p/float2(5.3,7.1));
            float4 grit = Texture2DSample(Weather,WeatherSampler,p/float2(1.7,2.3));
            float worn = .55*patina.a + .45*smoothstep(.60,.80,.5*(grit.r+patina.g)) + .25*grit.a;
            return float3(saturate(.90-worn),.82+.36*patina.r,.46+.25*patina.r);
        """, PositionCM=local_position(mat),
             Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 500, "MASKS"))
        channels["BASE_COLOR"] = custom(mat, -390, "return Paint.rgb * Detail.x * Detail.y;",
                                        Paint=paint, Detail=stencil)
        channels["EMISSIVE_COLOR"] = custom(mat, -160, "return PaintColor * .12;",
                                            PaintColor=channels["BASE_COLOR"])
        channels["ROUGHNESS"] = custom(mat, 380, "return Detail.z;", 1, Detail=stencil)
        channels["OPACITY_MASK"] = custom(mat, 665, "return Sheet * Detail.x;", 1, Detail=stencil,
            Sheet=(map_texture(mat, SCENE / data["albedo"], 760, "MASKS", True), "R"))
    if style == "wreck":
        clearance(mat, channels)
    if style in {"kit", "panel", "plain", "wreck"}:
        # Aerial perspective on distant salvage and comms arrays. Keep
        # nearby surface contrast and the authored emissive lamp colours.
        distance = custom(mat, -760, """
            return smoothstep(.21, 7.5, length(Pos - Eye)*.00001);
        """, 1, Pos=node(mat, "WorldPosition", -1720, -1120), Eye=node(mat, "CameraPositionWS", -1720, -1300))
        channels["BASE_COLOR"] = custom(mat, -595, """
            return Painted * lerp(1.,.52,RangeFactor);
        """, Painted=channels["BASE_COLOR"], RangeFactor=distance)
        mist = custom(mat, 965, "return float3(.003,.009,.019)*RangeFactor;", RangeFactor=distance)
        if "EMISSIVE_COLOR" in channels:
            mist = custom(mat, 1150, "return Mist+Light*lerp(1.,.38,RangeFactor);",
                          Mist=mist, Light=channels["EMISSIVE_COLOR"], RangeFactor=distance)
        channels["EMISSIVE_COLOR"] = mist
        channels["SPECULAR"] = custom(mat, 1260, "return .5-.26*RangeFactor;", 1, RangeFactor=distance)
    return finish(mat, **channels)


def clearance(mat, channels):
    # The source lane is fly-through scenery. Let its faces break up near
    # the camera and around the pilot, leaving the 24 solid rocks untouched.
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_MASKED)
    code = """
        float3 v = Pos - Eye;
        float3 segment = EndPoint.rgb - Hull.rgb;
        float along = saturate(dot(Pos - Hull.rgb, segment) / max(1.,dot(segment,segment)));
        float gap = length(Pos - Hull.rgb - along * segment);
        float grit = frac(52.982 * frac(dot(floor(Pos*.017),float3(.06711,.005837,.08171))));
        return smoothstep(410., 1480., min(length(v),gap)) - grit + .333;
    """
    channels["OPACITY_MASK"] = custom(mat, 810, code, 1, Pos=node(mat, "WorldPosition", -1540, 900),
        Eye=node(mat, "CameraPositionWS", -1540, 1110),
        Hull=node(mat, "VectorParameter", -1450, 1350, parameter_name="Hull"),
        EndPoint=node(mat, "VectorParameter", -1450, 1530, parameter_name="EndPoint"))


def basalt(name, data, solid=False):
    mat = material(name)
    usage(mat)
    position = local_position(mat)
    detail = custom(mat, -800, Path(__file__).with_name("basalt.hlsl").read_text(encoding="utf-8"),
                    PositionCM=position, Stone=map_texture(mat, SCENE / data["albedo"], -410),
                    Mask=map_texture(mat, SCENE / data["orm"], -95, "MASKS"))
    inputs = dict(Detail=detail, WorldCM=node(mat, "WorldPosition", -1530, -1190),
                  Eye=node(mat, "CameraPositionWS", -1320, -1020))
    code = """
        float3 stone = Detail.x * lerp(float3(.142,.153,.17),float3(.245,.199,.151),Detail.y);
        float reach = length(WorldCM-Eye)*.00001;
    """
    channels = {}
    if "wear" in data:
        inputs["Wear"] = map_texture(mat, SCENE / data["wear"], 150, "MASKS", True)
        code += """
            stone *= (.23+.77*Wear.r) * (1.+Wear.g*1.6);
            stone = lerp(stone, float3(.068,.063,.071), Wear.b*.34);
        """
        channels["AMBIENT_OCCLUSION"] = (inputs["Wear"], "R")
        relief = map_texture(mat, SCENE / data["relief"], 410, "NORMAL", True)
        uv = node(mat, "TextureCoordinate", -1680, 665, u_tiling=14., v_tiling=14.)
        fine = map_texture(mat, SCENE / data["normal"], 675, "NORMAL", True)
        connect(uv, fine, "UVs")
        # A third, coarser normal layer keeps the rock jagged in the chase
        # camera. Triplanar slopes avoid UV seams and screen-space 2x2 blocks.
        channels["NORMAL"] = custom(mat, 475, """
            float3 p = PositionCM / 5800.;
            float3 dx = ddx(p), dy = ddy(p);
            float3 w = normalize(cross(dx,dy));
            w *= w;
            float2 a = Texture2DSample(Rock,RockSampler,p.yz).rg*2.-1.;
            float2 b = Texture2DSample(Rock,RockSampler,p.xz).rg*2.-1.;
            float2 c = Texture2DSample(Rock,RockSampler,p.xy).rg*2.-1.;
            float3 s = float3(0.,a)*w.x + float3(b.x,0.,b.y)*w.y + float3(c,0.)*w.z;
            float3 u = ddx(Pos-Eye)/5800., v = ddy(Pos-Eye)/5800.;
            float3 n = cross(u,v);
            float3 world = (cross(v,n)*dot(s,dx)+cross(n,u)*dot(s,dy)) / max(1e-20,dot(n,n));
            float2 slope = TransformWorldVectorToTangent(Parameters.TangentToWorld,world).xy;
            return normalize(float3(Base.xy*1.48 + .63*Fine.xy + .98*slope, max(.26,Base.z)));
        """, Base=relief, Fine=fine, PositionCM=position, Pos=inputs["WorldCM"], Eye=inputs["Eye"],
             Rock=map_texture(mat, SCENE / data["normal"], 985, "NORMAL"))
    if solid:
        # The distant belt and collision bodies both use opaque basalt.
        # Only the orbital batches supply a custom brightness per rock.
        shade = node(mat, "PerInstanceCustomData", -1540, 430, const_default_value=1.)
        inputs["Shade"] = node(mat, "VertexInterpolator", -1210, 430)
        connect(shade, inputs["Shade"], "")
        code += "stone *= max(Shade,.18);"
    channels["BASE_COLOR"] = custom(mat, -520, code + """
        return stone * lerp(1.,.31,smoothstep(.22,2.9,reach));
    """, **inputs)
    channels["ROUGHNESS"] = custom(mat, 110, "return Detail.z;", 1, Detail=detail)
    channels["EMISSIVE_COLOR"] = custom(mat, -160, """
        float d = distance(PositionCM,Eye) * .00001;
        return Air.rgb*(1.-exp2(-max(d-.11,0.)*1.17));
    """, PositionCM=inputs["WorldCM"], Eye=inputs["Eye"], Air=sector_light(mat, "Air", 1960))
    if not solid:
        clearance(mat, channels)
    return finish(mat, **channels)


def docks():
    mat = material("M_Docks")
    usage(mat)
    mat.set_editor_property("tangent_space_normal", False)
    inputs = world_inputs(mat)
    color = node(mat, "VertexColor", -1300, -430)
    uv = node(mat, "TextureCoordinate", -1300, -250)
    plate = custom(mat, -550, Path(__file__).with_name("plate.hlsl").read_text(encoding="utf-8"), 4,
                   **inputs, Panel=uv, Atlas=map_texture(mat, SECTOR / "surfaces/plates_masks.png", -45, "MASKS"),
                   Relief=map_texture(mat, SECTOR / "surfaces/plates_normal.png", 270, "MASKS"),
                   Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 610, "MASKS"))
    metal = custom(mat, 80, "return saturate(Panel.x-2.*floor(.5*Panel.x+.01)+Detail.w*.4);",
                   1, Panel=uv, Detail=plate)
    rough = custom(mat, 215, "return clamp(Panel.y+.13*(1.-Detail.z)-.11*Detail.w,.18,.91);",
                   1, Panel=uv, Detail=plate)
    paint = custom(mat, -240, """
        float3 p = Paint.rgb * Paint.rgb;
        return lerp(p * Detail.z,float3(.22,.23,.27),Detail.w*.46);
    """, Paint=color, Detail=plate)
    glow = custom(mat, -45, """
        float3 spill = Baked.x * float3(2.6,1.08,.36) + Baked.y * float3(.6,1.1,1.6);
        return Paint.rgb * (Paint.rgb * Lamp * 11.6 + spill*.66);
    """, Paint=color, Lamp=(color, "A"), Baked=node(mat, "TextureCoordinate", -1320, 900, coordinate_index=1))
    # Unreal only flips tangent-space normals automatically. The mirrored
    # chevrons on the apron need the same correction in world space.
    normal = custom(mat, 360, """
        float3 n = normalize(SmoothN);
        float3 u = abs(n.z)>.92 ? float3(0,1,0) : normalize(cross(float3(0,0,1),n));
        float3 v = cross(n,u);
        return Side * normalize(n + u*Detail.x + v*Detail.y);
    """, Detail=plate, SmoothN=inputs["SmoothN"], Side=node(mat, "TwoSidedSign", -970, 1140))
    visibility = custom(mat, 590, "return saturate(Detail.z);", 1, Detail=plate)
    reflected = sky_reflection(mat, rough, metal, paint, visibility)
    lit = node(mat, "Add", -110, -45)
    connect(glow, lit, "A")
    connect(reflected, lit, "B")
    return finish(mat, BASE_COLOR=paint, METALLIC=metal, ROUGHNESS=rough, EMISSIVE_COLOR=lit, NORMAL=normal)


@effect
def facility():
    """One surface for every shipyard, ark and relay module. The paint carries its finish."""
    mat = material("M_Facility")
    # The modules are closed, so their hidden halves need no pixels.
    mat.set_editor_property("two_sided", False)
    usage(mat)
    paint = node(mat, "VertexColor", -1300, -430)
    skin = outputs(custom(mat, -550, Path(__file__).with_name("facility.hlsl").read_text(encoding="utf-8"),
                          UV=node(mat, "TextureCoordinate", -1300, -250), Paint=paint, Tag=(paint, "A"),
                          Baked=node(mat, "TextureCoordinate", -1300, -120, coordinate_index=1),
                          Seed=node(mat, "PerInstanceRandom", -1300, 20),
                          Atlas=map_texture(mat, SECTOR / "surfaces/plates_masks.png", 140, "MASKS"),
                          Relief=map_texture(mat, SECTOR / "surfaces/plates_normal.png", 400, "MASKS"),
                          Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 660, "MASKS")),
                   Metal=1, Rough=1, Open=1, Glow=3, Bump=3)
    mirror = sky_reflection(mat, (skin, "Rough"), (skin, "Metal"), skin, (skin, "Open"))
    lit = custom(mat, 500, """
        // Distant works fade into the same air as the rock around them.
        float reach = distance(WorldCM,Eye)*.00001;
        return Glow + Mirror + Air.rgb*.7*(1.-exp2(-max(reach-.11,0.)*1.17));
    """, Glow=(skin, "Glow"), Mirror=mirror, Air=sector_light(mat, "Air", 1960),
        WorldCM=node(mat, "WorldPosition", -1540, 900), Eye=node(mat, "CameraPositionWS", -1540, 1110))
    finish(mat, BASE_COLOR=skin, METALLIC=(skin, "Metal"), ROUGHNESS=(skin, "Rough"), NORMAL=(skin, "Bump"),
           AMBIENT_OCCLUSION=(skin, "Open"), EMISSIVE_COLOR=lit)


def facility_modules():
    """Generate and import the station modules that SectorScenery.cpp assembles."""
    sys.path.insert(0, str(Path(__file__).parent))
    import facilities
    folder = ROOT / "build/ue59/facility"
    skin = LIB.load_asset(f"{DEST}/M_Facility")
    for name in facilities.build(folder):
        if not ue.DorbitMeshLibrary.import_facility(str(folder / f"{name}.mesh"), name, skin):
            raise RuntimeError(f"Failed to build {name}")


@effect
def orbit():
    mat = material("M_Orbit", unlit=True)
    mat.set_editor_property("is_sky", True)
    code = Path(__file__).with_name("sky.hlsl").read_text(encoding="utf-8")
    sky = custom(mat, 0, code, ViewDir=node(mat, "CameraVectorWS", -930, -550),
                 SectorId=node(mat, "ScalarParameter", -930, -900, parameter_name="SectorId", default_value=0.),
                 SunDirection=node(mat, "VectorParameter", -930, -750, parameter_name="SunDirection",
                                   default_value=ue.LinearColor(-.35, -.823, .45, 0)),
                 PlanetOffset=node(mat, "VectorParameter", -930, -350, parameter_name="PlanetOffset",
                                   default_value=ue.LinearColor(3400, -1900, 1050, 0)),
                 MoonOffset=node(mat, "VectorParameter", -930, -160, parameter_name="MoonOffset",
                                 default_value=ue.LinearColor(4600, 855, 1250, 0)),
                 Surface=map_texture(mat, SECTOR / "colony-surface-war.png", 65),
                 Nebula=map_texture(mat, SECTOR / "nebula-panorama.png", 350),
                 Moon=map_texture(mat, SECTOR / "mineral-surface.png", 690),
                 NoiseMap=map_texture(mat, SCENE / "vapour.png", 990, "MASKS"))
    finish(mat, EMISSIVE_COLOR=sky)


@effect
def skies():
    mat = material("M_Beacon", unlit=True, additive=True)
    beacon = custom(mat, 0, """
        float3 offset = N-Eye*dot(Eye,N);
        float r2 = dot(offset,offset);
        float y = dot(offset,float3(0,0,1));
        float bloom = .58*exp2(-9.*r2)+.09*exp2(-4.*r2);
        float streak = exp2(-abs(y)*62.-r2*6.)*saturate(Tint.r*1.12-.12);
        float bulb = 19.*exp2(-195.*r2);
        float pulse = lerp(1.,.72+.35*cos(3.4*Clock),saturate(1.-Tint.g*5.));
        return Tint.rgb*(bulb+bloom+streak)*pulse*(1.-smoothstep(.35,1.,r2));
    """, N=node(mat, "PixelNormalWS", -1150, -205), Eye=node(mat, "CameraVectorWS", -1150, 50),
        Tint=node(mat, "VectorParameter", -1150, -410, parameter_name="Tint"),
        Clock=node(mat, "Time", -1150, 240))
    finish(mat, EMISSIVE_COLOR=beacon)
    mat = material("M_Aperture", unlit=True, additive=True)
    mat.set_editor_property("two_sided", True)
    code = """
        float2 p = UV * 2. - 1.;
        float r = length(p);
        float a = atan2(p.y,p.x) * .159155;
        // Integer angular periods keep the two ends of the spiral joined.
        float2 polar = float2(a*3.-Clock*.046+r*.67, r*.82-Clock*.052);
        float lod = max(0.,log2(max(.001,512.*fwidth(r))));
        float grain = Texture2DSampleLevel(Vapour,VapourSampler,polar,lod).r;
        float churn = Texture2DSampleLevel(Vapour,VapourSampler,polar*2.+grain*.18+Clock*.036,lod+.7).r;
        float thread = Texture2DSampleLevel(Vapour,VapourSampler,polar*4.+churn*.085,lod+1.6).r;
        float flow = .52*grain+.31*churn+.17*thread;
        float filament = exp2(-92.*abs(r-.81+.26*(flow-.5)));
        float arc = exp2(-110.*abs(r-.927+.04*(grain-.5)));
        float3 plasma = lerp(float3(.018,.014,.078),float3(.025,.56,1.1),smoothstep(.2,.87,r));
        plasma *= (.21+pow(flow,3.)*3.1)*smoothstep(.06,.68,r);
        float3 light = float3(.28,2.75,4.9)*(arc+filament*flow*.86);
        light += float3(.23,.48,.96)*exp2(-49.*r*r);
        return (light+plasma)*saturate(22.*(1.-r));
    """
    flash = custom(mat, 0, code, UV=node(mat, "TextureCoordinate", -1130,-300),
                   Clock=node(mat, "Time", -1130,-100),
                   Vapour=map_texture(mat, SCENE / "vapour.png", 220, "MASKS"))
    finish(mat, EMISSIVE_COLOR=flash)

    # Shade the exit face only. Analytic entry/exit keeps the bank visible
    # from inside it. Clip the integration at opaque geometry in ray space.
    mat = material("M_Dust", unlit=True, additive=True)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("disable_depth_test", True)
    code = """
        if (Side>0.) return 0.;
        float3 o = (Eye-Centre.rgb)/Radii.rgb;
        float3 v = normalize(Pos-Eye)/Radii.rgb;
        float speed = length(v);
        float3 dir = v/speed;
        float t = -dot(o,dir);
        float3 closest = o + t*dir;
        float span = sqrt(saturate(1.-dot(closest,closest)));
        float start = max(0.,t-span);
        float end = min(t+span,Opaque*speed*(length(Pos-Eye)/max(1.,Depth)));
        if (end<=start) return 0.;
        float column = 0.;
        [unroll] for (int i=0;i<4;i++)
        {
            float3 p = o + lerp(start,end,(i+.5)*.25)*dir;
            float2 uv = float2(.56*p.x-p.y,p.z-.37*p.x)+Centre.yz*.000013;
            float n = Texture2DSampleLevel(Vapour,VapourSampler,uv*.47,1.).r;
            float w = Texture2DSampleLevel(Vapour,VapourSampler,uv*1.31+n*.19,2.).r;
            float depth = saturate(1.-dot(p,p));
            column += depth*depth * (.28+1.5*n*w);
        }
        return Tint.rgb * column * (end-start)*.26;
    """
    fog = custom(mat, 0, code, Eye=node(mat, "CameraPositionWS", -1100, -680),
                 Side=node(mat, "TwoSidedSign", -1100, -890),
                 Pos=node(mat, "WorldPosition", -1100, -515), Depth=node(mat, "PixelDepth", -1100, -370),
                 Opaque=node(mat, "SceneDepth", -1100, -165),
                 Centre=node(mat, "VectorParameter", -1100, 40, parameter_name="Centre"),
                 Radii=node(mat, "VectorParameter", -1100, 240, parameter_name="Radii",
                            default_value=ue.LinearColor(1,1,1,1)),
                 Tint=node(mat, "VectorParameter", -1100, 450, parameter_name="Tint"),
                 Vapour=map_texture(mat, SCENE / "vapour.png", 680, "MASKS"))
    finish(mat, EMISSIVE_COLOR=fog)


@effect
def vent():
    # Short jets of coolant at the torn edges of the frigate. Project into
    # an ellipsoid aligned with the breach, then advect noise down its axis.
    mat = material("M_Vent", unlit=True, additive=True)
    code = """
        float3 x = normalize(Axis.rgb);
        float3 y = normalize(cross(float3(0,0,1),x));
        float3 z = cross(x,y);
        float3x3 basis = float3x3(x,y,z);
        float3 inv = float3(2.,5.,5.)/Extent;
        float3 p = mul(basis,Pos-Center)*inv;
        float3 v = mul(basis,-Eye)*inv;
        float front = length(Pos-Camera)/max(1.,Depth);
        float path = min(max(0.,(Opaque-Depth)*front),max(0.,-2.*dot(p,v)/dot(v,v)));
        float column = 0.;
        [unroll] for (int i=0; i<6; i++)
        {
            float3 q = p+v*path*((i+.5)/6.);
            float t = saturate(.5+.5*q.x);
            float2 uv = float2(1.7*t-Clock*.21, .53*q.y+.29*q.z);
            float puff = Texture2DSampleLevel(Vapour,VapourSampler,uv,1.3).r;
            float swirl = Texture2DSampleLevel(Vapour,VapourSampler,uv*3.1+.21*puff+q.z*.38,2.).r;
            float width = .057+t*(.44+.48*puff);
            float density = exp2(-dot(q.yz,q.yz)/(width*width));
            column += density*saturate(1.-dot(q,q))*pow(1.-t,2.)*(.06+puff*swirl);
        }
        return Tint.rgb * column * path/Extent * smoothstep(0.,.36,Depth/Extent);
    """
    fog = custom(mat, 0, code, Pos=node(mat, "WorldPosition", -1100, -850),
                 Center=node(mat, "ObjectPositionWS", -1100, -650),
                 Camera=node(mat, "CameraPositionWS", -1100, -450),
                 Eye=node(mat, "CameraVectorWS", -1100, -250),
                 Depth=node(mat, "PixelDepth", -1100, -90), Opaque=node(mat, "SceneDepth", -1100, 40),
                 Axis=node(mat, "VectorParameter", -1100, 210, parameter_name="Axis",
                           default_value=ue.LinearColor(1,0,0,0)),
                 Extent=node(mat, "ScalarParameter", -1100, 430, parameter_name="Extent", default_value=100.),
                 Tint=node(mat, "VectorParameter", -1100, 680, parameter_name="Tint"),
                 Clock=node(mat, "Time", -1100, 850),
                 Vapour=map_texture(mat, SCENE / "vapour.png", 1060, "MASKS"))
    finish(mat, EMISSIVE_COLOR=fog)


@effect
def motes():
    mat = material("M_Mote", unlit=True, additive=True)
    mat.set_editor_property("two_sided", True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    seed = node(mat, "VertexInterpolator", -940, 20)
    connect(node(mat, "PerInstanceRandom", -1210, 20), seed, "")
    light = custom(mat, 0, """
        float2 p = (UV-.5)*2.;
        float edge = saturate(1.-dot(p,p));
        return float3(.34,.52,.76)*edge*edge*lerp(.5,1.3,Random);
    """, UV=node(mat, "TextureCoordinate", -940, -200), Random=seed)
    finish(mat, EMISSIVE_COLOR=light)


@effect
def light_material(name, shield=False):
    mat = material(name, unlit=True, additive=True)
    tint = node(mat, "VectorParameter", -950, -240, parameter_name="Tint",
                default_value=ue.LinearColor(.1, .6, 1, 1))
    age = node(mat, "ScalarParameter", -950, 0, parameter_name="Age")
    if shield:
        # Measure the wave on the actual curved surface. Small conductive
        # cells light up briefly as it passes and leave the hull visible.
        code = """
        float3 n = normalize(LocalCM);
        float3 h = normalize(Hit.rgb);
        float3 u = normalize(cross(h,abs(h.z)<.94 ? float3(0,0,1) : float3(0,1,0)));
        float2 p = float2(dot(n,u),dot(n,cross(h,u)));
        float d = length(n-h);
        // Same pitch as the pieces released by ScatterShield.
        float2 q = p*4.15;
        float2 stepXY = float2(1.,1.73205);
        float2 a = q-stepXY*round(q/stepXY);
        float2 b = q-stepXY*(floor(q/stepXY)+.5);
        float2 cell = dot(a,a)<dot(b,b) ? a : b;
        float seed = frac(sin(dot(q-cell,float2(34.56,13.74)))*236.42);
        cell = abs(cell);
        float seam = smoothstep(.448,.497,max(cell.x,dot(cell,float2(.5,.866025))));
        float pulse = d-1.6*Age-.021*sin(p.x*19.+sin(p.y*36.));
        float wave = exp2(-54.*abs(pulse));
        float wake = exp2(-9.*abs(pulse+.09));
        float rim = pow(1.-saturate(dot(normalize(N),normalize(Eye))),4.);
        float arc = .5+.5*sin(p.x*9.+p.y*6.+sin(15.*p.y)-Age*7.);
        float contactGlow = exp2(-14.*d*d) * (1.-smoothstep(.16,.68,Age));
        float charge = .067*rim*(.63+arc) + wave*(.055+.065*arc) + wake*.054*seed;
        float3 light = Tint.rgb*charge + float3(.35,.76,1.)*wave*wave*.56;
        light += float3(.38,1.,1.62)*contactGlow*(.045+seam*(.78+seed));
        return light * (1.-smoothstep(.23,1.,Age));
        """
        glow = custom(mat, 0, code, Tint=tint, Age=age, N=node(mat, "PixelNormalWS", -950, 180),
                      LocalCM=local_position(mat, False), Eye=node(mat, "CameraVectorWS", -950, 335),
                      Hit=node(mat, "VectorParameter", -950, 490, parameter_name="Hit",
                               default_value=ue.LinearColor(-1, 0, 0, 0)))
    else:
        mat.set_editor_property("two_sided", True)
        glow = custom(mat, 0, """
            float2 p = LocalCM.xy*.01;
            float x = p.x+.5;
            float travel = x - Age*1.65;
            float surge = exp2(-82.*travel*travel);
            float w = p.y/(.78+.38*surge+.24*(1.-Age));
            // Integrate the bright line over the pixel footprint at long range.
            float footprint = min(.4, fwidth(w));
            float width = sqrt(.0018+.14*footprint*footprint);
            float core = exp2(-w*w/(width*width))*.042/width;
            float sheath = exp2(-94.*w*w)+.14*exp2(-26.*w*w);
            float3 light = Tint.rgb*sheath + float3(7.,9.,10.)*core;
            return light*(.86+.84*surge)*(1.-smoothstep(.16,1.,Age))*saturate(30.*(1.-x));
        """, Tint=tint, Age=age, LocalCM=local_position(mat, False))
    finish(mat, EMISSIVE_COLOR=glow)


@effect
def ejecta_materials():
    mat = material("M_ShieldCell", unlit=True, additive=True)
    mat.set_editor_property("two_sided", True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    charge = node(mat, "VertexInterpolator", -1060, 100)
    connect(node(mat, "PerInstanceCustomData", -1400, 100, const_default_value=0.), charge, "")
    glow = custom(mat, 0, """
        float2 p = abs(LocalCM.xy)*.02;
        float d = max(p.x,dot(p,float2(.5,.866025)));
        float edge = max(.035,fwidth(d));
        float mask = saturate(.5+(.839-d)/edge);
        float border = saturate(.5+(d-.736)/edge);
        return mask*Charge*(float3(.012,.068,.14)+border*float3(.38,.95,1.36));
    """, Charge=charge, LocalCM=local_position(mat, False))
    finish(mat, EMISSIVE_COLOR=glow)

    mat = material("M_Tracer", unlit=True, additive=True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    heat = particle_heat(mat)
    mat.set_editor_property("two_sided", True)
    glow = custom(mat, 0, """
        float2 p = LocalCM.xy*.02;
        float t = saturate(.5+.5*p.x);
        float y = p.y/(.58+.42*t);
        float trail = t*t*saturate((1.-t)*17.);
        float head = exp2(-215.*(t-.88)*(t-.88));
        float core = exp2(-25.*y*y);
        float heat = abs(Heat);
        float3 body = Heat<0. ? float3(.08,1.95,5.9) : float3(5.2,.18+1.67*heat*heat,.038);
        float3 tip = Heat<0. ? float3(1.,2.,3.) : float3(4.,2.,.45);
        return heat*(body*(trail*2.+head)*(.31*exp2(-6.*y*y)+core) + tip*core*head*heat);
    """, Heat=heat, LocalCM=local_position(mat, False))
    finish(mat, EMISSIVE_COLOR=glow)


@effect
def alien_drive():
    # One two-sided plane per nozzle. RGB comes from an instance stream
    # shared by all active species, including the assault reinforcements.
    mat = material("M_AlienDrive", unlit=True, additive=True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    mat.set_editor_property("two_sided", True)
    colour = node(mat, "PerInstanceCustomData3Vector", -1420, 100, data_index=0)
    tint = node(mat, "VertexInterpolator", -1060, 100)
    connect(colour, tint, "")
    plume = custom(mat, 0, """
        float2 p = LocalCM.xy*.02;
        float t = saturate(.5+.5*p.x);
        float y = p.y/(1.-.55*t);
        float core = exp2(-18.*y*y);
        float halo = exp2(-6.*y*y);
        float knots = .83+.17*cos(t*17.-Clock*7.);
        float base = smoothstep(.0,.17,t);
        float fade = base*(1.-t)*(1.-t);
        return (Tint*3.1*halo+lerp(Tint,1.,.34)*core*knots*4.2)*fade;
    """, Tint=tint, LocalCM=local_position(mat, False), Clock=node(mat, "Time", -1020, 350))
    finish(mat, EMISSIVE_COLOR=plume)


@effect
def rocket_wake():
    # World-space puffs share the existing detonation vapour texture. Each
    # particle receives its own fade from the owner, even after impact.
    mat = material("M_RocketWake", unlit=True)
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    opacity = custom(mat, 0, """
        float2 p = LocalCM.xy * .02;
        float n = Texture2DSample(Vapour,VapourSampler,p*.31+.5).r;
        float mask = saturate(1.-dot(p,p));
        return mask*mask*Density*(.28+1.3*n)*saturate((Opaque-Depth)*.015);
    """, 1, LocalCM=local_position(mat, False), Density=particle_heat(mat),
        Vapour=map_texture(mat, SCENE / "vapour.png", -220, "MASKS"),
        Opaque=node(mat, "SceneDepth", -980, 80), Depth=node(mat, "PixelDepth", -980, 310))
    finish(mat, EMISSIVE_COLOR=node(mat, "Constant3Vector", -570, -490,
                                    constant=ue.LinearColor(.31, .32, .35, 1)), OPACITY=opacity)


def particle_heat(mat):
    value = node(mat, "PerInstanceCustomData", -1400, 100, const_default_value=0.)
    heat = node(mat, "VertexInterpolator", -1060, 100)
    connect(value, heat, "")
    return heat


def fragment_material():
    mat = material("M_Spall")
    heat = particle_heat(mat)
    # DestructionVfx.hull_fragment marks torn faces, painted plate
    # and exposed bevels with separate vertex colour channels.
    usage(mat)
    mask = node(mat, "VertexColor", -930, -210)
    glow = custom(mat, 0, """
        return float3(4.5,.15+.87*Heat*Heat,.018)*Mask.r*Heat*Heat;
    """, Heat=heat, Mask=mask)
    paint = custom(mat, -320, """
        return float3(.025,.027,.03) + Mask.g*float3(.32,.048,.03) + Mask.b*.3;
    """, Mask=mask)
    return finish(mat, BASE_COLOR=paint, ROUGHNESS=number(mat, .39, 320),
                  METALLIC=number(mat, .71, 490), EMISSIVE_COLOR=glow)


@effect
def detonation():
    mat = material("M_Strike", unlit=True, additive=True)
    mat.set_editor_property("two_sided", True)
    glow = custom(mat, 0, """
        float2 p = LocalCM.xy*.02;
        float r = length(p);
        float a = atan2(p.y,p.x);
        float ribs = .5+.5*sin(9.*a+sin(7.*a+Age*4.));
        float front = exp2(-94.*abs(r-.84-.009*ribs));
        float glare = exp2(-112.*r*r);
        float streak = exp2(-77.*abs(p.y)-6.*p.x*p.x);
        float flash = (glare+streak)*exp2(-Age*(3.7+Kill*8.));
        float3 light = flash*(Tint.rgb*5.+float3(1.7,1.5,1.3));
        light += Kill*front*(.012+.073*ribs)*float3(1.9,.61,.16);
        return light*(1.-Age)*saturate((1.-r)*11.);
    """, LocalCM=local_position(mat, False),
        Age=node(mat, "ScalarParameter", -900, -400, parameter_name="Age"),
        Tint=node(mat, "VectorParameter", -900, -190, parameter_name="Tint"),
        Kill=node(mat, "ScalarParameter", -900, 20, parameter_name="Kill"))
    finish(mat, EMISSIVE_COLOR=glow)

    # Offset, expanding plumes have an opaque soot component, so bright
    # scenery behind a destroyed ship does not wash out the cooling phase.
    mat = material("M_Detonation", unlit=True, additive=True)
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    cloud = custom(mat, 0, """
        float2 p = LocalCM.xy*.02;
        float2 uv = p*.32 + Seed.xy;
        float n = Texture2DSample(Vapour,VapourSampler,uv-Age*.12).r;
        float w = Texture2DSample(Vapour,VapourSampler,uv*2.7+.19*n+Age*.1).r;
        float fine = Texture2DSample(Vapour,VapourSampler,uv*5.8+w*.14).r;
        float curl = Texture2DSample(Vapour,VapourSampler,uv*14.1+fine*.15-Age*.2).r;
        float turbulence = .48*n+.29*w+.15*fine+.08*curl;
        float radius = length(p);
        float density = .67-radius + (turbulence-.5)*1.43;
        float heat = saturate(.74+.61*density+(w-.5)*1.34+.42*(fine-.5)-Age*1.94);
        heat *= 1.-smoothstep(.75,1.25,Age/.36);
        float3 soot = float3(.032,.036,.047)*(.16+1.6*turbulence);
        float3 flame = float3(3.9,.94,.035)*pow(heat,3.) + float3(3.3,2.5,.56)*pow(heat,8.);
        float alpha = smoothstep(-.19,.25,density)*saturate((1.-radius)*6.);
        alpha *= (1.-smoothstep(.26,1.,Age))*smoothstep(0.,.045,Age);
        alpha *= saturate((Opaque-Depth)*.009)*smoothstep(100.,520.,Depth);
        return float4(soot+flame,alpha*.79);
    """, 4, LocalCM=local_position(mat, False), Seed=node(mat, "VectorParameter", -980, -640, parameter_name="Tint"),
        Age=node(mat, "ScalarParameter", -980, -430, parameter_name="Age"),
        Vapour=map_texture(mat, SCENE / "vapour.png", -220, "MASKS"),
        Opaque=node(mat, "SceneDepth", -980, 80), Depth=node(mat, "PixelDepth", -980, 310))
    finish(mat, EMISSIVE_COLOR=custom(mat, 280, "return Plume.rgb;", Plume=cloud),
           OPACITY=custom(mat, 510, "return Plume.a;", 1, Plume=cloud))


@effect
def exhaust():
    mat = material("M_Exhaust", unlit=True, additive=True)
    # ShipExhaust's lens and hot neck share one additive volume per port.
    # Project the eye ray into the housing so horizontal slots bank with it.
    code = """
        float3x3 frame = float3x3(Axis.rgb, Lateral.rgb, cross(Lateral.rgb, Axis.rgb));
        float3 v = mul(frame, normalize(Eye));
        float3 p = mul(frame, Pos - Center);
        p.x += Extent * .5;
        float thrust = Drive.x, boost = Drive.y;
        float2 uv = abs(p.yz - v.yz * (p.x / max(.1,v.x))) / Radius;
        float aa = clamp(.55 * max(fwidth(uv.x),fwidth(uv.y)), .035,.38);
        float d;
        if (Drive.z < .5) d = length(float2(max(0.,uv.x-.55),uv.y))-.23;
        else if (Drive.z < 1.5) d = abs(length(uv)-.59)-.19;
        else if (Drive.z < 2.5) d = uv.x + .58*uv.y - .48;
        else d = length(float2(uv.x-.39,max(0.,uv.y-.37)))-.21;
        float aperture = (1.-smoothstep(-aa,aa,d)) * smoothstep(.1,.45,v.x);
        float hot = 1.-smoothstep(-.19-aa,.01+aa,d);
        float3 lens = lerp(Lens.rgb, float3(.85,1.,1.), hot*(.32+.22*thrust));
        lens *= aperture * (1.3+.75*thrust+.35*boost);

        // Closest point on the finite jet axis in elliptical cross-section.
        // Clamp the ends, then measure perpendicular to the eye ray.
        p.yz /= Shape.xy;
        v.yz /= Shape.xy;
        float along = p.x - v.x*dot(p.yz,v.yz)/max(.0001,dot(v.yz,v.yz));
        float t = saturate(along/Extent);
        p.x -= t*Extent;
        float r = length(p - v*dot(p,v)/dot(v,v));
        float width = Radius * (.54+.19*thrust) * (1.+.12*boost);
        width *= lerp(1.,.1,pow(t,Shape.z));
        float q = r*r / max(.01,width*width);
        float pulse = Seed < 0. ? .35 : pow(saturate(.5+.5*sin(6.2831853 *
            (t*lerp(3.,5.,boost)-Clock*lerp(2.5,4.5,boost)+Seed))),6.);
        float3 tint = lerp(Gas.rgb,float3(.342,.787,1.),.38*boost);
        float3 core = lerp(tint,1.,.35*(1.-t));
        float3 jet = tint*exp2(-.45*q)*2.6 + core*exp2(-2.2*q)*(4.+3.*pulse);
        float fade = (1.-t)*(1.-t)*lerp(1.,.18,smoothstep(.70,.98,abs(v.x)));
        return (lens + jet * fade * thrust * (1.+.5*boost)) * smoothstep(0.,.22,dot(N,Eye));
    """
    glow = custom(mat, 0, code, Pos=node(mat, "WorldPosition", -950, -570),
                  Clock=node(mat, "Time", -950, -770),
                  Center=node(mat, "ObjectPositionWS", -950, -360),
                  Eye=node(mat, "CameraVectorWS", -950, -180),
                  N=node(mat, "PixelNormalWS", -950, 10),
                  Axis=node(mat, "VectorParameter", -950, 220, parameter_name="Axis",
                            default_value=ue.LinearColor(-1, 0, 0, 0)),
                  Lateral=node(mat, "VectorParameter", -950, 880, parameter_name="Lateral",
                               default_value=ue.LinearColor(0, 1, 0, 0)),
                  Gas=node(mat, "VectorParameter", -950, 1070, parameter_name="Gas"),
                  Lens=node(mat, "VectorParameter", -950, 1260, parameter_name="Lens"),
                  Shape=node(mat, "VectorParameter", -950, 1450, parameter_name="Shape",
                             default_value=ue.LinearColor(1, 1, 1, 0)),
                  Drive=node(mat, "VectorParameter", -950, 1640, parameter_name="Drive"),
                  Seed=node(mat, "ScalarParameter", -950, 1830, parameter_name="Seed", default_value=0.),
                  Extent=node(mat, "ScalarParameter", -950, 460, parameter_name="Extent", default_value=55.),
                  Radius=node(mat, "ScalarParameter", -950, 670, parameter_name="Radius", default_value=14.))
    finish(mat, EMISSIVE_COLOR=glow)


def build():
    if not ue.SystemLibrary.get_engine_version().startswith("5.9."):
        raise RuntimeError("The flight trial requires UE 5.9")
    for arg in ue.SystemLibrary.get_command_line().split():
        if arg.startswith("-DorbitRecipes="):
            RECIPES.update(arg.split("=", 1)[1].split(","))
    LIB.make_directory(DEST)
    # Python commandlets can run before the editor has indexed project assets.
    ue.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([DEST])
    catalog = json.loads((SCENE / "materials.json").read_text(encoding="utf-8"))
    if not RECIPES:
        for pattern in ("Hud*.png", "Chart*.png"):
            for path in sorted(SCENE.glob(pattern)):
                texture(path)
    groups = json.loads((SCENE / "map1.json").read_text(encoding="utf-8"))["groups"]
    opaque_rocks = {g["mesh"].removesuffix("Far") for g in groups if g["kind"] in {"physical", "belt"}}
    orbit()
    skies()
    vent()
    motes()
    cache = {}
    station = run_recipe(docks)
    facility()
    if not RECIPES:
        facility_modules()
    hull_shell()
    hull_glass()
    contact_shell()
    contact_crystal()
    ejecta_materials()
    spall = run_recipe(fragment_material)
    for name, sections in catalog.items():
        slots = []
        for i, data in enumerate(sections):
            style = data.get("style")
            if style == "spall":
                slots.append(spall)
                continue
            if name == "Outpost" or style == "station":
                slots.append(station)
                continue
            # Lights, orchard hulls and most of Waymark share recipes by data alone.
            code = FLEET.get(name, "")[i:i+1].strip("LO")
            if name == "Waymark" and code != "W":
                code = ""
            # The orchard machines export alike, but each has its own drive outlet.
            key = json.dumps([data, name, code] if code or style == "orchard" else data, sort_keys=True)
            if key not in cache:
                asset = f"M_{name}_{i}"
                if code and "finish" not in data:
                    cache[key] = run_recipe(hull_section, "MI" + asset[1:], name, code, data)
                elif style == "basalt":
                    cache[key] = run_recipe(basalt, asset, data)
                elif style == "orchard":
                    cache[key] = run_recipe(orchard, asset, name)
                elif style is not None:
                    cache[key] = run_recipe(dressing, asset, data)
                elif "finish" in data:
                    cache[key] = run_recipe(contact_section, "MI" + asset[1:], name, code, data)
                else:
                    cache[key] = run_recipe(surface, asset, data)
            if name in opaque_rocks and i == 0:
                run_recipe(basalt, "M_Solid_" + name, data, solid=True)
            slots.append(cache[key])
        if RECIPES:
            continue  # Unchanged meshes reference the same material package paths.
        mesh = ue.DorbitMeshLibrary.import_trial_mesh(
            str(SCENE / f"{name}.mesh"), name, slots, name == "Outpost" or name.startswith("Basalt") or name in {"Gantry", "Derelict", "Frigate"},
            name in FLEET)
        if not mesh:
            raise RuntimeError(f"Failed to build {name}")
    if not RECIPES:
        # Everything under Trial is cooked, so drop sections an earlier importer built.
        kept = {asset.get_name() for asset in cache.values()}
        for path in LIB.list_assets(DEST, recursive=False):
            stem = path.rsplit(".", 1)[-1]
            if re.fullmatch(rf"MI?_({'|'.join(catalog)})_\d+", stem) and stem not in kept:
                LIB.delete_asset(path)
    light_material("M_Pulse")
    light_material("M_Shield", shield=True)
    exhaust()
    alien_drive()
    rocket_wake()
    detonation()
    if RECIPES:
        if RECIPES != COMPLETED:
            raise RuntimeError(f"Unmatched trial material groups: {sorted(RECIPES - COMPLETED)}")
        ue.log("DORBIT_MATERIAL_IMPORT_OK " + ",".join(sorted(COMPLETED)))
        return
    for system in ("SimpleExplosion", "DirectionalBurst"):
        target = f"{DEST}/{system}"
        if not LIB.does_asset_exist(target):
            source = f"/Niagara/DefaultAssets/Templates/Systems/{system}.{system}"
            template = ue.load_object(None, source)
            if not isinstance(template, ue.NiagaraSystem):
                raise RuntimeError(f"Missing Niagara system {source}")
            effect = TOOLS.duplicate_asset(system, DEST, template)
            if not effect:
                raise RuntimeError(f"Unable to create {target}")
            save(effect)
    dest = ROOT / "Unreal/Content/Trial/Data"
    dest.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(SECTOR / "outpost-01-collision.json", dest / "collision.json")
    shutil.copyfile(SCENE / "map1.json", dest / "map1.json")
    ue.log("DORBIT_TRIAL_IMPORT_OK")


if __name__ == "__main__":
    build()
