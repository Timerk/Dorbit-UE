"""Build the disposable /Game/Trial assets with Unreal Editor 5.9's Python commandlet."""
from pathlib import Path
import json
import shutil

import unreal as ue

ROOT = Path(__file__).resolve().parents[2]
SCENE = ROOT / "build/ue59/scene"
SECTOR = SCENE / "sector"
DEST = "/Game/Trial"
TOOLS = ue.AssetToolsHelpers.get_asset_tools()
LIB = ue.EditorAssetLibrary
MAT = ue.MaterialEditingLibrary
TEXTURES = {}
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
        # The exporter preserves the glazing and ion strips as two different
        # albedo emitters. Leave the 1.5 ion strips and all position lights alone.
        if "emissive" in data and glow == [1.25] * 3:
            glass = custom(mat, -400, """
                float3 r = reflect(-Eye, N);
                float grazing = pow(1.-saturate(dot(N, Eye)), 3.);
                float sky = smoothstep(-.32, .85, r.z);
                float band = abs(dot(r, float3(.28, -.16, .946)) - .48);
                float glint = exp2(-band*23.) + .18*exp2(-band*4.);
                float3 reflected = lerp(float3(.025,.038,.068), float3(.08,.31,.52), sky);
                reflected += float3(.4,.72,.95) * glint;
                return Tint * .45 + (.12 + .85*grazing) * reflected;
            """, Tint=paint, N=node(mat, "PixelNormalWS", -1100, 770),
                Eye=node(mat, "CameraVectorWS", -1100, 940))
            return finish(mat, BASE_COLOR=paint, NORMAL=normal, ROUGHNESS=(orm, "G"),
                          SPECULAR=number(mat, .69, 220), EMISSIVE_COLOR=glass)
        if not any(glow):
            # Only Blue grey armor has the exported coat tint. The other
            # non-emissive finishes share a cached graph and use the atlas ORM.
            armor = number(mat, int(data["color"] != [1, 1, 1]), -1030)
            position = local_position(mat, scaled=False)
            code = Path(__file__).with_name("waymark.hlsl").read_text(encoding="utf-8")
            detail = custom(mat, -820, code, 4, PositionCM=position, Paint=paint, Packed=orm,
                            Armor=armor, Patina=map_texture(mat, SECTOR / "surfaces/weather.png", 975, "MASKS"))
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
            return finish(mat, BASE_COLOR=color, AMBIENT_OCCLUSION=(orm, "R"),
                          METALLIC=metal, ROUGHNESS=rough, NORMAL=relief,
                          EMISSIVE_COLOR=sky_reflection(mat, rough, metal, color, (orm, "R")))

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
        if data["albedo"] == "Mothership-albedo.png" and glow[0] > glow[2]:
            # Five recessed cells in the forward housing. The same material
            # also feeds the three aft nozzles, behind the hull origin.
            position = local_position(mat, scaled=False)
            # The original lens and its metal seat are coplanar at Z=-120.64.
            channels["WORLD_POSITION_OFFSET"] = custom(mat, 1150, """
                return P.x > 0. ? TransformLocalVectorToWorld(Parameters, float3(0.,0.,-1.)) : 0.;
            """, P=position)
            channels["EMISSIVE_COLOR"] = custom(mat, 685, """
                float2 q = abs(float2(P.x - 263.33, P.y));
                float row = abs(q.y - 46. * round(q.y / 46.));
                float slot = max(q.x - 34., max(row - 17., q.x + row - 45.));
                float beam = 1. - smoothstep(-3., 1., slot);
                float core = exp2(-.011 * q.x*q.x);
                float3 cell = Glow * (.008 + beam * (.225 + .11 * core));
                return P.x > 0. ? cell : Glow;
            """, P=position, Glow=channels["EMISSIVE_COLOR"])
    elif data["albedo"] != "Waymark-albedo.png":
        channels["EMISSIVE_COLOR"] = sky_reflection(mat, channels["ROUGHNESS"], channels["METALLIC"],
                                                    channels["BASE_COLOR"], (orm, "R"),
                                                    keel=data["albedo"] == "Longwake-albedo.png")
    return finish(mat, **channels)


def hull_damage(mat):
    return node(mat, "ScalarParameter", -1060, 1300, parameter_name="HullDamage",
                use_custom_primitive_data=True, primitive_data_index=0, default_value=0.)


def alien_hull(name, data):
    mat = material(name)
    paint = node(mat, "TextureSample", -1000, -560, texture=texture(SCENE / data["albedo"]),
                 sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR)
    return alien_surface(mat, data, paint)


def alien_surface(mat, data, paint):
    # The second UV set unwraps each plate exactly once. Keep all four
    # channels linear, including the alpha used for light behind crystal.
    baked = map_texture(mat, SCENE / data["finish"], 0, "MASKS", True)
    connect(node(mat, "TextureCoordinate", -1550, 0, coordinate_index=1), baked, "UVs")
    # The same two meshes also fly as the Harbinger and Shield Drone. Switch
    # only the settings changed by AlienFinish, leaving the atlas and UVs intact.
    role = data.get("assault")
    if role:
        selector = node(mat, "ScalarParameter", -1800, -1170, parameter_name="AssaultRole",
                        use_custom_primitive_data=True, primitive_data_index=1, default_value=0.)

    def setting(key, y):
        def value(source, x):
            if key == "diameter":
                return node(mat, "Constant", x, y, r=float(source[key]))
            return node(mat, "Constant3Vector", x, y, constant=ue.LinearColor(*source[key], 1))
        normal = value(data, -1700)
        if not role or role[key] == data[key]:
            return normal
        mix = node(mat, "LinearInterpolate", -980, y)
        connect(normal, mix, "A")
        connect(value(role, -1350), mix, "B")
        connect(selector, mix, "Alpha")
        return mix

    # The Warden and Overlord family share the broad, stepped armor plates.
    # Work in the existing occlusion and abrasion unwrap, including assault paint.
    heavy = data["finish"] in ("Warden-surface.png", "Overlord-surface.png")
    enamel = heavy and data["metal"] == .1
    # At lock range a nose light can fall below one pixel. Spread its light
    # onto the adjacent wing or crystal facets, in unscaled local centimetres.
    cores = {
        "Skirmisher-surface.png": ((245, 220, -16), (154, 64, 42)),
        "Raider-surface.png": ((378, 220, -30), (82, 45, 37)),
        "Shardling-surface.png": ((124, 0, -79), (195, 58, 51)),
        "Husk-surface.png": ((337, 75, -24), (90, 43, 31)),
    }
    hue = setting("hue", -1450)
    coat = setting("color", -1700)
    diameter = setting("diameter", -440)
    damage = hull_damage(mat)
    coat = custom(mat, -1490, """
        float charred = smoothstep(.08,.85,Damage);
        return Coat * lerp(1.,.24,charred);
    """, Coat=coat, Damage=damage)
    detail = custom(mat, -640, """
        float distanceM = length(Pos - Eye) * .01;
        float startM = 4. + Size * 1.2;
        float farMix = smoothstep(startM, startM + 50. + Size, distanceM);
        float exposed = saturate(Mask.g * Wear) * (1. - .65 * farMix);
        float tone = lerp(Alpha, .62, Crystal);
        return float4(exposed, tone, farMix, Mask.b * Depth * (1. - farMix));
    """, 4, Mask=baked, Alpha=(baked, "A"), Wear=number(mat, data["wear"] * (1.32 if heavy else 1.), -220),
        Depth=number(mat, 100 * data["relief"], -110), Crystal=number(mat, data["crystal"], -340),
        Size=diameter, Pos=node(mat, "WorldPosition", -1650, -690),
        Eye=node(mat, "CameraPositionWS", -1650, -900))
    shade = (baked, "R")
    if enamel and role:
        MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
        # The command vanes use the same material as the hull, with no atlas
        # unwrap on the fittings. A value of 1 selects the crest, 2 the fins.
        vane = node(mat, "ScalarParameter", -1800, -1350, parameter_name="VanePlate",
                    use_custom_primitive_data=True, primitive_data_index=2, default_value=0.)
        fitting = custom(mat, -1270, "return saturate(Part);", 1, Part=vane)
        detail = custom(mat, -540, """
            float3 n = abs(normalize(cross(ddx(P),ddy(P))));
            float2 uv = n.z>max(n.x,n.y) ? P.xy : (n.y>n.x ? P.xz : P.yz);
            float2 grit = Texture2DSample(Grain,GrainSampler,uv * .008).rg;
            float3 u = abs(P)*.02;
            float edge = max(min(u.x,u.y),min(max(u.x,u.y),u.z));
            float lip = smoothstep(.87,.98,edge + .105*(grit.r-.5));
            // The fin has a raised centre and a 5.5 cm half-thickness at the rim.
            if (Part > 1.5) lip = 1.-smoothstep(5.55,7.5,abs(P.z) + grit.r*.48);
            float wear = smoothstep(.37,.96,Mask.g);
            float bevel = saturate(abs(Mask.b-.62)*9. + (1.-Mask.r)*2.);
            wear *= .08 + .70*bevel + .14*n.x;
            float tone = .58 + (grit.g-.5)*.24 + .11*n.x - .08*n.y;
            return float4(lerp(wear,lip,Vane)*(1.-.65*D.z), tone + (D.y-.62)*.52*(1.-Vane),
                          D.z, lerp(D.w,.72*lip*(1.-D.z),Vane));
        """, 4, P=local_position(mat, scaled=False), Vane=fitting, Part=vane, D=detail, Mask=baked,
            Grain=map_texture(mat, SECTOR / "surfaces/weather.png", 1520, "MASKS"))
        paint = custom(mat, -1660, "return lerp(Paint,float3(.44,.08,.23),Vane);", Paint=paint, Vane=fitting)
        shade = custom(mat, 950, "return lerp(Shade,1.,Vane);", 1, Shade=shade, Vane=fitting)
    compact = data["finish"] in cores
    if compact and role:
        drone = selector
        wings = node(mat, "OneMinus", -1070, 1410)
        connect(drone, wings, "")
    else:
        drone = wings = number(mat, 0., 1460)
    color = custom(mat, -410, """
        float3 plate = (Paint * Coat + float3(.262,.045,1.) * (.045 * Crystal)) * (.32 + 1.1 * D.y);
        float grey = dot(plate, float3(.2126,.7152,.0722));
        plate = lerp(plate, grey.xxx, .32 * Enamel) * (1. - .45 * Enamel);
        float3 base = lerp(plate, float3(.342,.330,.307) * (.55 + .5 * D.y), D.x);
        base *= lerp(1., .42 + .58 * Shade*Shade, Heavy);
        float luma = dot(base, float3(.2126,.7152,.0722));
        // Preserve a dark shape around the lights against a sunlit planet.
        return lerp(base, Hue * (1.5 * luma + .02), Recall * D.z) * (1. - (.48 * Compact + .40 * Wings) * D.z);
    """, Paint=paint, Coat=coat, D=detail, Hue=hue, Crystal=number(mat, data["crystal"], 155),
        Recall=number(mat, data["recall"], 265), Shade=shade,
        Heavy=number(mat, heavy, -1230), Enamel=number(mat, enamel, -1330),
        Compact=number(mat, compact, -1110), Wings=wings)
    rough = custom(mat, -120, "return clamp(lerp(Rough + (.62-D.y)*.45,Edge,D.x*.8),.06,1.);",
                   1, D=detail, Rough=number(mat, .45 if enamel else data["rough"], 380),
                   Edge=number(mat, .23 if heavy else .36, 520))
    metal = custom(mat, 15, "return lerp(Metal,Edge,D.x);", 1, D=detail,
                   Metal=number(mat, .4 if enamel else data["metal"], 480), Edge=number(mat, .82 if heavy else .62, 620))
    light = custom(mat, 825, """
        float edge = pow(1.-saturate(dot(N,ViewDir)),3.2) * (.55+.45*N.z);
        // Godot view space looks down -Z, Unreal down +Z.
        float3 keyDir = mul(float3(-.4851,.6929,-.5335), (float3x3)ResolvedView.ViewToTranslatedWorld);
        float key = saturate(.38 + .62 * dot(N,keyDir));
        float sheen = pow(saturate(dot(N,normalize(keyDir+ViewDir))),26.)*(1.-Rough*.8);
        float lift = clamp(sqrt(14./Diameter),1.,1.4);
        float3 lit = Base * (key*key + 1.5*sheen) * lerp(.16,.95*lift,D.z);
        lit += Hue * edge * lerp(.12,1.1*lift,D.z) * (.25+.75*Shade);
        lit += float3(.12,.22,.33) * Scout * saturate(-N.z) * edge * (1.-D.z);
        float3 veins = float3(.262,.045,1.) * (Crystal * Alpha * Alpha * 1.6);
        // Char the plate. Only sharp, exposed tears stay incandescent.
        // Fade unresolved cracks before the mip turns into a uniform glow.
        float burn = smoothstep(.08,.85,Damage);
        float ember = smoothstep(.43,.88,D.x) * smoothstep(.42,.91,Damage) * (1.-D.z);
        return (lit * (.3+.7*Shade) + veins * (1.+.5*D.z)) * (1.-.73*burn) +
               float3(1.65,.18,.01)*ember;
    """, N=node(mat, "PixelNormalWS", -1050, 740), ViewDir=node(mat, "CameraVectorWS", -1050, 930),
        D=detail, Base=color, Hue=hue, Rough=rough, Diameter=diameter,
        Shade=shade, Alpha=(baked, "A"), Scout=number(mat, data["finish"] == "Scout-surface.png", 1230),
        Crystal=number(mat, data["crystal"], 1100), Damage=damage)
    if compact:
        centre, radius = cores[data["finish"]]
        light = custom(mat, 1210, """
            float3 q = (float3(P.x, abs(P.y), P.z) - Centre) / Radius;
            // The drone's caged core lights the middle of the shared hull.
            q = lerp(q, (P + float3(55.,0.,0.)) / float3(475.,66.,70.), Drone);
            float body = 1. - smoothstep(.16, 1., dot(q,q));
            float3 lens = lerp(Hue, 1., .07) * body * (4.5 + 6.*Wings);
            return Light * (1. - (.50 + .39*Wings) * D.z) + lens * D.z * D.z;
        """, Light=light, P=local_position(mat, scaled=False), D=detail, Hue=hue,
            Drone=drone, Wings=wings,
            Centre=node(mat, "Constant3Vector", -1610, 1470, constant=ue.LinearColor(*centre, 1)),
            Radius=node(mat, "Constant3Vector", -1260, 1470, constant=ue.LinearColor(*radius, 1)))
    return finish(mat, BASE_COLOR=color, METALLIC=metal, ROUGHNESS=rough,
                  AMBIENT_OCCLUSION=shade, NORMAL=surface_relief(mat, detail), EMISSIVE_COLOR=light)


def orchard(name, data):
    mat = material(name)
    paint = node(mat, "VertexColor", -1000, -350)
    # The axle and cutters share one draw. Vertex alpha separates pigments,
    # permanent light and the Custodian's switchable firing lenses.
    armed = node(mat, "ScalarParameter", -940, -90, parameter_name="Armed", default_value=0.)
    shell = custom(mat, -485, """
        float t = UV.y, a = 6.2831853 * UV.x;
        float facet = cos(5.*a + 1.6*t);
        float seam = abs(frac(4.*t + .16*facet)-.5);
        float fade = 1.-smoothstep(.012,.055,fwidth(t));
        float ridge = (1.-smoothstep(.01,.065,seam))*fade;
        float grain = sin(27.*a+12.*t+2.*facet)*(1.-smoothstep(.005,.025,fwidth(UV.x)));
        float3 pigment = pow(saturate(Paint),2.2);
        float3 warning = lerp(float3(.035,.94,.31),float3(1.,.17,.004),Armed);
        pigment = lerp(pigment,warning,step(.75,Mask));
        float enamel = (.72+.21*facet+.06*grain)*(1.-.77*ridge);
        float sap = .58+.29*facet+.13*grain;
        return float4(pigment * lerp(enamel,sap,step(.25,Mask)), .34+.22*ridge-.06*facet);
    """, 4, UV=node(mat, "TextureCoordinate", -1000, -570), Paint=paint, Mask=(paint, "A"), Armed=armed)
    light = custom(mat, 215, """
        float edge = pow(1.-saturate(dot(N,ViewDir)),2.);
        float power = lerp(.16+.36*edge, 1.4+edge+1.5*Armed*step(.75,Mask), step(.25,Mask));
        float heat = smoothstep(.3,.94,Damage)*smoothstep(.365,.55,Shell.a);
        return Shell.rgb * power + float3(1.55,.16,.008)*heat*(1.-step(.25,Mask));
    """, N=node(mat, "PixelNormalWS", -960, 205), ViewDir=node(mat, "CameraVectorWS", -960, 400),
        Shell=shell, Mask=(paint, "A"), Armed=armed, Damage=hull_damage(mat))
    return finish(mat, BASE_COLOR=custom(mat, -280, "return Shell.rgb;", Shell=shell),
                  ROUGHNESS=custom(mat, -160, "return Shell.w;", 1, Shell=shell),
                  METALLIC=custom(mat, -20, "return lerp(.52,.1,step(.25,Mask));", 1, Mask=(paint, "A")),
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
    """A colour SectorLighting.cpp sets for every material on arrival."""
    path = f"{DEST}/SectorLight"
    if LIB.does_asset_exist(path):
        shared = LIB.load_asset(path)
    else:
        shared = TOOLS.create_asset("SectorLight", DEST, ue.MaterialParameterCollection,
                                    ue.MaterialParameterCollectionFactoryNew())
        colours = []
        for key, value in (("Air", (.007, .021, .039)), ("Sheen", (1, 1, 1))):
            colour = ue.CollectionVectorParameter()
            colour.set_editor_property("parameter_name", key)
            colour.set_editor_property("default_value", ue.LinearColor(*value, 1))
            colours.append(colour)
        shared.set_editor_property("vector_parameters", colours)
        save(shared)
    return node(mat, "CollectionParameter", -1250, y, collection=shared, parameter_name=name)


def sky_reflection(mat, rough, metal, color, occlusion, keel=False):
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
        float grazing = .46*pow(1.-saturate(dot(N,Eye)),5.);
        float3 f0 = lerp(float3(.04,.04,.04),Coat,Metal);
        // The panorama takes the sector's own cast.
        float3 fresnel = lerp(f0,max(f0,1.-Rough),grazing) * Sheen.rgb;
        // A broad reflected limb on the polished hull and dock panels. Keep
        // the dark seams unlit and broaden the highlight on brushed metal.
        float horizon = abs(r.z + .18);
        float limb = exp2(-horizon / (.035 + spread)) * (1.-saturate(Rough));
        radiance += float3(.13,.25,.39) * limb;
        // Pick up the reflected limb on Longwake's lower wing bevels.
        float rim = Keel * saturate(-N.z) * pow(1.-saturate(dot(N,Eye)), 2.);
        radiance += float3(.32,.54,.88) * rim;
        return radiance * fresnel * (1.-.85*Rough) * Occlusion*Occlusion;
    """, Keel=number(mat, keel, 1550), Rough=rough, Metal=metal, Coat=color, Occlusion=occlusion,
        Eye=node(mat, "CameraVectorWS", -1450, 1280),
        N=node(mat, "PixelNormalWS", -1440, 1440), Sheen=sector_light(mat, "Sheen", 1830),
        Sky=map_texture(mat, SECTOR / "nebula-panorama.png", 1670))


def sector_id(mat):
    # Per component, including instanced belts. Unset is the original M1 finish.
    return node(mat, "ScalarParameter", -1800, -1460, parameter_name="Mineral",
                use_custom_primitive_data=True, primitive_data_index=0)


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
        sector = sector_id(mat)
        # Pick the projection plane in the part's own frame. A world-space
        # normal would collapse the coordinates on rotated trusses and caps.
        face = custom(mat, -310, """
            // Kilometre-scale arena cladding needs larger panels and
            // broader corrosion than the service walkways.
            float3 q = PositionCM * (Region>3.5 && Region<6.5 ? .00019 : .01);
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
            if ((Region < 1.5 || Region == 3.) && abs(UnitCM.z)>49.95 &&
                min(extent.x,extent.y)>9. && roundness>.63 && n.z>max(n.x,n.y))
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
        """, 4, PositionCM=local_position(mat), UnitCM=local_position(mat, scaled=False), Region=sector,
             PanelMap=map_texture(mat, SCENE / "station-panels.png", 210),
             Grain=map_texture(mat, SECTOR / "surfaces/weather.png", 575, "MASKS"))
        channels["BASE_COLOR"] = custom(mat, -470, """
            float3 plate = Paint.rgb * Detail.x * (1.-float3(.56,.64,.72)*Detail.w);
            int id = (int)round(Region);
            if (id == 2) return plate * lerp(float3(.64,.5,.46),float3(.84,.24,.086),Detail.w);
            if (id == 4) return plate * float3(.49,.29,.72);
            if (id == 5) return plate * float3(.55,.38,.32);
            if (id == 6) return plate * float3(.19,.62,.44);
            if (id == 7) return plate * lerp(float3(.36,.52,.45),float3(.055,.34,.23),Detail.w);
            return plate;
        """, Paint=paint, Detail=face, Region=sector)
        channels["METALLIC"] = number(mat, .48, 710)
        channels["ROUGHNESS"] = custom(mat, 340, "return Detail.y;", 1, Detail=face)
        dim = node(mat, "ScalarParameter", -1820, 740, parameter_name="CoreDim",
                   use_custom_primitive_data=True, primitive_data_index=2, default_value=0.)
        channels["EMISSIVE_COLOR"] = custom(mat, 65, """
            int id = (int)round(Region);
            float3 bulb = id == 4 ? float3(.38,.041,.59) : id == 5 ? float3(.52,.061,.005)
                        : id == 6 ? float3(.11,.87,.49) : id == 7 ? float3(1.,.52,.11) : Paint.rgb;
            float level = id == 5 ? (.28+.5*Detail.x) : 1.;
            if (id == 2)
            {
                float phase = Clock*2.7 + dot(Centre,float3(.00017,.00024,.00013));
                level = .15+.74*smoothstep(-.78,.12,sin(phase)+.17*sin(phase*4.3));
            }
            return bulb * (1.-smoothstep(.59,.7,Tag)) * 2.8 * level * Detail.z * (1.-Dim);
        """, Paint=paint, Tag=(paint,"A"), Detail=face, Region=sector, Dim=dim,
             Clock=node(mat, "Time", -1250, 890), Centre=node(mat, "ObjectPositionWS", -1250, 1090))
    elif any(data["glow"]):
        channels["EMISSIVE_COLOR"] = node(mat, "Constant3Vector", -680, 0,
                                         constant=ue.LinearColor(*(v * 2.4 for v in data["glow"]), 1))
        if style == "plain":
            # Only arena exits set the region on a transit gate. Keep the
            # common cyan aperture and pick out its existing outer lamps.
            channels["EMISSIVE_COLOR"] = custom(mat, -35, """
                int id = (int)round(Region);
                return id == 4 ? float3(3.8,.29,5.) : id == 5 ? float3(5.,.65,.07)
                     : id == 6 ? float3(.19,4.7,1.48) : Lamp.rgb;
            """, Lamp=channels["EMISSIVE_COLOR"], Region=sector_id(mat))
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
        mist = custom(mat, 965, """
            int id = (int)round(Region);
            float3 haze = id == 4 ? float3(.015,.006,.028) : id == 5 ? float3(.014,.004,.003)
                        : id == 6 ? float3(.002,.016,.012) : float3(.003,.009,.019);
            return haze*RangeFactor;
        """, RangeFactor=distance, Region=sector) if style == "kit" else custom(
            mat, 965, "return float3(.003,.009,.019)*RangeFactor;", RangeFactor=distance)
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
    detail = custom(mat, -800, Path(__file__).with_name("basalt.hlsl").read_text(encoding="utf-8"), 4,
                    PositionCM=position, Stone=map_texture(mat, SCENE / data["albedo"], -410),
                    Mask=map_texture(mat, SCENE / data["orm"], -95, "MASKS"))
    region = sector_id(mat)
    inputs = dict(Detail=detail, Region=region, WorldCM=node(mat, "WorldPosition", -1530, -1190),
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
        float fade = smoothstep(.22,2.9,reach);
        int id = (int)round(Region);
        if (id == 0) return stone * lerp(1.,.62,fade);
        // Mineral deposits follow the cut strata and the packed cavity mask.
        float cut = saturate(.18 + .78*Detail.y - .37*Detail.w);
        float3 rock = id == 1 ? lerp(float3(.29,.145,.05),float3(.67,.44,.19),cut)
                    : id == 2 ? lerp(float3(.19,.06,.037),float3(.77,.215,.059),cut)
                    : id == 3 ? lerp(float3(.34,.42,.52),float3(.86,.95,1.),cut)
                    : id == 4 ? lerp(float3(.19,.043,.4),float3(.64,.24,.97),cut)
                    : id == 5 ? lerp(float3(.095,.062,.059),float3(.36,.13,.06),cut)
                    : id == 6 ? lerp(float3(.13,.185,.16),float3(.057,.69,.32),smoothstep(.28,.65,cut))
                    : lerp(float3(.032,.086,.07),float3(.112,.29,.2),cut);
        return rock * dot(stone,float3(1.3,3.,1.4)) * lerp(1.,.55,fade);
    """, **inputs)
    channels["ROUGHNESS"] = custom(mat, 110, """
        int id = (int)round(Region);
        float polish = id == 4 ? .48 : id == 3 ? .31 : id == 6 ? .23 : 0.;
        float rough = max(.23,Detail.z-polish*(1.-Detail.w));
        if (id != 4) return rough;
        // Widen Vashar's highlights where a pixel spans several facets.
        float3 dx = ddx(N), dy = ddy(N);
        float spread = min(.36,.5*(dot(dx,dx)+dot(dy,dy)));
        return saturate(sqrt(sqrt(pow(rough,4.)+spread)));
    """, 1, Detail=detail, Region=region, N=node(mat, "PixelNormalWS", -1550, 1300))
    channels["EMISSIVE_COLOR"] = custom(mat, -160, """
        float d = distance(PositionCM,Eye) * .00001;
        int id = (int)round(Region);
        float3 scatter = Air.rgb * (1.-exp2(-max(d-.11,0.)*1.17));
        float rim = pow(1.-saturate(dot(N,ViewDir)),4.)*(1.-Detail.w);
        if (id == 4) scatter += float3(.16,.008,.14)*rim;
        if (id == 5) scatter += float3(.12,.012,.001)*smoothstep(.59,.96,Detail.w)*Detail.y;
        if (id == 6) scatter += float3(.006,.081,.036)*rim*Detail.y;
        return scatter;
    """, PositionCM=inputs["WorldCM"], Eye=inputs["Eye"], Detail=detail, Region=region, Air=sector_light(mat, "Air", 1960),
        N=node(mat, "PixelNormalWS", -1550, 1520), ViewDir=node(mat, "CameraVectorWS", -1550, 1740))
    if not solid:
        clearance(mat, channels)
    return finish(mat, **channels)


@effect
def sylith_arch():
    """Sweep a fluted, tapering rib between two roots. DRB2 uses Y up."""
    from math import cos, sin, pi
    import struct

    vertices, triangles = [], []
    steps, sides = 80, 36
    for i in range(steps + 1):
        t = i / steps
        a = pi * t
        radius = .031 + .065*cos(a)**2 + .014*sin(a*7)**2
        for j in range(sides + 1):
            v = j / sides
            b = 2*pi*v
            ridge = .5 + .5*cos(6*b - 5*a)
            r = radius * (.66 + .34*ridge)
            x = cos(a)*(1. + r*cos(b))
            y = sin(a)*(1. + r*cos(b))
            z = .19*sin(3*a) + r*sin(b)
            vertices.append(struct.pack("<14f", x, y, z, cos(a)*cos(b), sin(a)*cos(b), sin(b),
                                        t, v, ridge, sin(a), 0., 1., 0., 0.))
            if i and j:
                k = len(vertices) - 1
                p = k - sides - 1
                triangles.extend((p-1, p, k, p-1, k, k-1))
    path = ROOT / "Unreal/Saved/SylithArch.mesh"
    with path.open("wb") as file:
        file.write(struct.pack("<4I", 0x44524232, 1, len(vertices), len(triangles)))
        file.writelines(vertices)
        file.write(struct.pack(f"<{len(triangles)}I", *triangles))
    mat = material("M_SylithArch")
    usage(mat)
    paint = node(mat, "VertexColor", -1300, -250)
    uv = node(mat, "TextureCoordinate", -1300, 100)
    vein = custom(mat, -310, """
        float2 flow = float2(UV.x*7.,UV.y*2.-UV.x);
        float pores = Texture2DSample(Grain,GrainSampler,flow).g;
        float stain = Texture2DSample(Grain,GrainSampler,flow*float2(3.,1.)+.26*pores).r;
        float enamel = smoothstep(.34,.95,.55*Paint.r+.5*pores+.27*stain);
        float seam = pow(saturate(1.-Paint.r),5.) * (.13+.87*Paint.g)*smoothstep(.16,.68,pores);
        return float4(lerp(float3(.005,.017,.021),float3(.041,.15,.084),enamel),seam);
    """, 4, Paint=paint, UV=uv, Grain=map_texture(mat, SECTOR / "surfaces/weather.png", 380, "MASKS"))
    finish(mat, BASE_COLOR=custom(mat, 0, "return Vein.rgb;", Vein=vein),
           EMISSIVE_COLOR=custom(mat, 215, "return float3(.002,.011,.008)+float3(.019,.29,.125)*Vein.a;", Vein=vein),
           ROUGHNESS=number(mat, .59, 440))
    if not ue.DorbitMeshLibrary.import_trial_mesh(str(path), "SylithArch", [mat], False):
        raise RuntimeError("Failed to build SylithArch")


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
        // Additive gas cannot darken what it covers. Thin it over solid
        // bodies so distant rock keeps its outline against the bank.
        float solid = 1.-smoothstep(1000000.,1200000.,Opaque);
        return Tint.rgb * column * (end-start)*.26 * lerp(1.,Veil,solid);
    """
    fog = custom(mat, 0, code, Eye=node(mat, "CameraPositionWS", -1100, -680),
                 Side=node(mat, "TwoSidedSign", -1100, -890),
                 Pos=node(mat, "WorldPosition", -1100, -515), Depth=node(mat, "PixelDepth", -1100, -370),
                 Opaque=node(mat, "SceneDepth", -1100, -165),
                 Centre=node(mat, "VectorParameter", -1100, 40, parameter_name="Centre"),
                 Radii=node(mat, "VectorParameter", -1100, 240, parameter_name="Radii",
                            default_value=ue.LinearColor(1,1,1,1)),
                 Tint=node(mat, "VectorParameter", -1100, 450, parameter_name="Tint"),
                 Veil=node(mat, "ScalarParameter", -1100, 590, parameter_name="Veil", default_value=1.),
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
        int id = (int)round(Region);
        float3 grain = id == 1 ? float3(.81,.52,.23) : id == 2 ? float3(.73,.26,.12)
                     : id == 3 ? float3(.63,.72,.84) : id == 4 ? float3(.65,.27,.87)
                     : id == 5 ? float3(.78,.19,.04) : id == 6 ? float3(.23,.74,.43)
                     : id == 7 ? float3(.18,.58,.47) : float3(.34,.52,.76);
        return grain*edge*edge*lerp(.5,1.3,Random);
    """, UV=node(mat, "TextureCoordinate", -940, -200), Random=seed, Region=sector_id(mat))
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
        float facing = saturate(dot(normalize(N),normalize(Eye)));
        float coverage = 1.;
        if (Barrier > .5)
        {
            // The unrotated sphere is only a raster proxy. Intersect the
            // sightline with the true field in units of its 58 m radius.
            float3 view = normalize(Eye);
            float3 shellPoint = LocalCM * (.02*Barrier);
            float3 closest = shellPoint - view*dot(view,shellPoint);
            float chord = 1.-dot(closest,closest);
            float aa = max(.0001,.55*fwidth(chord));
            coverage = smoothstep(-aa,aa,chord);
            facing = sqrt(saturate(chord));
            n = closest + view*facing;
        }
        float3 h = normalize(Hit.rgb);
        float3 u = normalize(cross(h,abs(h.z)<.94 ? float3(0,0,1) : float3(0,1,0)));
        float2 p = float2(dot(n,u),dot(n,cross(h,u)));
        float d = length(n-h);
        // Same pitch as the pieces released by ScatterShield.
        float2 q = p*(Barrier > .5 ? 7.5 : 4.15);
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
        float rim = pow(1.-facing,4.);
        // The persistent drone field has no travelling wave. Only a
        // recent impact can energise the cells under the beam.
        if (Barrier > .5)
        {
            float edge = .14*rim+.94*rim*rim*rim;
            float patch = exp2(-51.*d*d)*(1.-smoothstep(.04,1.,Age));
            float cells = seam*smoothstep(.22,.62,seed)*patch;
            return coverage * (Tint.rgb*(edge+.32*cells)+float3(1.,.51,.22)*cells);
        }
        float arc = .5+.5*sin(p.x*9.+p.y*6.+sin(15.*p.y)-Age*7.);
        float contactGlow = exp2(-14.*d*d) * (1.-smoothstep(.16,.68,Age));
        float charge = .067*rim*(.63+arc) + wave*(.055+.065*arc) + wake*.054*seed;
        float3 light = Tint.rgb*charge + float3(.35,.76,1.)*wave*wave*.56;
        light += float3(.38,1.,1.62)*contactGlow*(.045+seam*(.78+seed));
        return light * (1.-smoothstep(.23,1.,Age));
        """
        glow = custom(mat, 0, code, Tint=tint, Age=age, N=node(mat, "PixelNormalWS", -950, 180),
                      LocalCM=local_position(mat, False), Eye=node(mat, "CameraVectorWS", -950, 335),
                      Barrier=node(mat, "ScalarParameter", -950, 650, parameter_name="Barrier"),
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
        float facets = saturate(.56+.36*p.x-.32*p.y);
        return mask*Charge*(float3(.08,.47,.69)*facets+border*float3(.86,1.78,2.14));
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
        float3 body = Heat<0. ? float3(.08,1.95,5.9) : float3(4.4,.43+2.35*heat,.06+.41*heat*heat);
        float3 tip = Heat<0. ? float3(1.,2.,3.) : float3(5.,4.1,2.45);
        return heat*(body*(trail*2.+head)*(.31*exp2(-6.*y*y)+core) + tip*core*head*heat);
    """, Heat=heat, LocalCM=local_position(mat, False))
    finish(mat, EMISSIVE_COLOR=glow)

    # One stream for breakup streaks and small coasting embers. Keep the
    # sign separate from the shield/warp convention on M_Tracer.
    mat = material("M_BlastSpark", unlit=True, additive=True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    mat.set_editor_property("two_sided", True)
    glow = custom(mat, 0, """
        float2 p = LocalCM.xy*.02;
        float h = saturate(abs(Heat));
        float3 red = float3(1.35,.067,.002);
        float3 gold = float3(4.2,1.92,.17);
        float3 white = float3(7.5,6.6,4.2);
        if (Heat < 0.)
        {
            float3 ember = lerp(red,gold,smoothstep(.29,.76,h));
            ember = lerp(ember,white,smoothstep(.77,1.,h));
            return ember * exp2(-12.*dot(p,p)) * smoothstep(.0,.48,h);
        }
        float t = saturate(.5+.5*p.x);
        float across = p.y/(.62+.38*t);
        float spine = exp2(-19.*across*across);
        float mask = smoothstep(0.,.16,t)*(1.-smoothstep(.88,1.,t));
        float3 chip = lerp(red,gold,smoothstep(.04,.44,h));
        chip = lerp(chip,white,smoothstep(.4,.8,h)*(.32+.68*t));
        return chip * mask * (.28+.94*t) * smoothstep(.0,.38,h) *
               (1.7*spine+.25*exp2(-4.8*across*across));
    """, Heat=particle_heat(mat), LocalCM=local_position(mat, False))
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
        if (Tint.r < 0.)
        {
            // Hostile plasma, a single coral ribbon with a hot leading star.
            float3 coral = float3(1.,.122,.06);
            if (Tint.b > .5)
            {
                float core = exp2(-89.*dot(p,p));
                float crossRay = exp2(-64.*min(abs(p.x),abs(p.y))-11.*dot(p,p));
                return Tint.g*(coral*2.7*exp2(-9.*dot(p,p))+float3(6.,4.7,3.8)*(core+crossRay));
            }
            float plume = exp2(-6.4*p.y*p.y);
            float core = exp2(-154.*p.y*p.y);
            float gain = (.36+.64*smoothstep(-1.,1.,p.x))*smoothstep(-1.,-.84,p.x);
            return Tint.g*gain*(coral*1.52*plume+float3(5.2,3.16,2.1)*core);
        }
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
        return float3(6.,.12+1.35*Heat*Heat,.022)*(Mask.r+.08*Mask.b)*Heat*Heat;
    """, Heat=heat, Mask=mask)
    paint = custom(mat, -320, """
        return float3(.024,.026,.032) + Mask.g*float3(.24,.044,.026)*(.18+.82*Heat) + Mask.b*.15;
    """, Mask=mask, Heat=heat)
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
        float front = exp2(-57.*abs(r-.84-.014*ribs));
        float glare = exp2(-112.*r*r);
        float streak = exp2(-77.*abs(p.y)-6.*p.x*p.x);
        if (Peak > 0.)
        {
            // The main flash lasts 120 ms with a softer 200 ms streak.
            float d2 = p.x*p.x+.4225*p.y*p.y;
            float ignition = 1.-smoothstep(.16,.36,Age);
            float halo = exp2(-14.*d2)*(1.-smoothstep(.05,.70,Age));
            float ray = exp2(-60.*abs(p.y)-3.4*p.x*p.x)*(1.-smoothstep(.18,.59,Age));
            float3 core = float3(13.,11.4,8.2)*exp2(-91.*d2)*ignition;
            float3 glow = float3(1.,.67,.24)*(halo*1.26+ray*1.63);
            return Peak*(core+glow)*saturate((1.-r)*8.);
        }
        float flash = (glare+streak)*exp2(-Age*(3.7+Kill*8.));
        float3 light = flash*(Tint.rgb*5.+float3(1.7,1.5,1.3));
        light += Kill*front*(.012+.073*ribs)*float3(1.9,.61,.16);
        return light*(1.-Age)*saturate((1.-r)*11.);
    """, LocalCM=local_position(mat, False),
        Age=node(mat, "ScalarParameter", -900, -400, parameter_name="Age"),
        Tint=node(mat, "VectorParameter", -900, -190, parameter_name="Tint"),
        Kill=node(mat, "ScalarParameter", -900, 20, parameter_name="Kill"),
        Peak=node(mat, "ScalarParameter", -900, 210, parameter_name="Peak"))
    finish(mat, EMISSIVE_COLOR=glow)

    # Offset, expanding plumes have an opaque soot component, so bright
    # scenery behind a destroyed ship does not wash out the cooling phase.
    mat = material("M_Detonation", unlit=True, additive=True)
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("two_sided", True)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    state = node(mat, "VertexInterpolator", -1060, -450)
    connect(node(mat, "PerInstanceCustomData3Vector", -1420, -450, data_index=0), state, "")
    radial = node(mat, "VertexInterpolator", -1060, -620)
    connect(node(mat, "PerInstanceCustomData3Vector", -1420, -620, data_index=3), radial, "")
    cloud = custom(mat, 0, """
        float Age = State.x;
        float2 Seed = frac(State.y*float2(.376,.729));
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
        heat *= (1.-smoothstep(.24,.44,Age))*State.z;
        // Keep the boss core white. Cool the turbulent front through
        // amber into soot before the plates have crossed its silhouette.
        float radialDist = length(Radial.xy + p*float2(1.,.88)*Radial.z);
        float front = smoothstep(.34,1.,radialDist + (.5-turbulence)*.46);
        heat *= 1.-front*(.38+.28*smoothstep(.02,.17,Age));
        float light = saturate(.48-.36*p.x+.42*p.y+1.4*(turbulence-.5));
        float3 soot = lerp(float3(.009,.009,.012),float3(.107,.112,.129),light*light);
        // Keep green in the shoulder and hold blue back until ignition.
        // A red-only HDR peak turns pastel under the filmic highlight curve.
        float3 fire = lerp(float3(.29,.014,.001),float3(1.24,.29,.007),smoothstep(.1,.42,heat));
        fire = lerp(fire,float3(2.58,1.54,.103),smoothstep(.36,.69,heat));
        fire = lerp(fire,float3(5.3,4.61,2.72),smoothstep(.68,.97,heat));
        float burning = smoothstep(.055,.34,heat);
        float alpha = smoothstep(-.19,.25,density)*saturate((1.-radius)*6.);
        alpha *= (1.-smoothstep(.38,1.,Age))*smoothstep(0.,.032,Age);
        alpha *= saturate((Opaque-Depth)*.009)*smoothstep(100.,520.,Depth);
        return float4(lerp(soot,fire,burning),alpha*lerp(.79,.69,burning));
    """, 4, LocalCM=local_position(mat, False), State=state, Radial=radial,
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


@effect
def hangar():
    mat = material("M_Hangar")
    mat.set_editor_property("two_sided", False)
    MAT.set_base_material_usage(mat, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
    def triplet(index):
        values = node(mat, "PerInstanceCustomData3Vector", -1610, index * 75, data_index=index)
        pin = node(mat, "VertexInterpolator", -1200, index * 75)
        connect(values, pin, "")
        return pin

    paint, finish_data = triplet(0), triplet(3)
    detail = custom(mat, -740, Path(__file__).with_name("hangar.hlsl").read_text(encoding="utf-8"), 4,
                    Paint=paint, Finish=finish_data, LocalCM=local_position(mat, False),
                    PositionCM=node(mat, "WorldPosition", -1440, -350),
                    Feet=(node(mat, "VectorParameter", -1450, -120, parameter_name="Feet"), "RGBA"),
                    Weather=map_texture(mat, SECTOR / "surfaces/weather.png", 440, "MASKS"))
    base = custom(mat, -430, "return Surface.rgb;", Surface=detail)
    rough = custom(mat, -240, "return Surface.w;", 1, Surface=detail)
    metal = custom(mat, -60, "return Finish.y;", 1, Finish=finish_data)
    # A low, fixed ambient term and a broad strip reflected in the steel.
    # No reflection capture or screen tracing in the preview.
    emission = custom(mat, 200, """
        float3 r = reflect(-Eye,N);
        float3 p = (PositionCM-float3(0,0,500000))*.01;
        float radius = length(p.xy);
        float wall = smoothstep(5.,7.6,radius);
        float strip = pow(saturate(1.-abs(r.z-.52)),16.);
        float spec = Finish.y*(1.-Surface.w)*(.075+.41*strip);
        float sky = .5+.5*N.z;
        float3 indirect = Surface.rgb*(.43+.46*sky+max(0.,Finish.z));
        float3 ambient = float3(.009,.010,.013)+wall*float3(.011,.010,.010);
        float azimuth = atan2(p.y,p.x)*3.819719-9.33333;
        float across = abs(frac(azimuth+.5)-.5)*2.22;
        float lamp = exp2(-4.6*across-3.1*abs(p.z-1.84))*.17;
        float tread = exp2(-4.*abs(across-1.1)-2.9*abs(radius-8.19)-2.*abs(p.z))*.35;
        float3 spill = float3(1.,.37,.092)*(wall*lamp+tread);
        // Keep the shadows under the belly dense. The back wall picks up
        // narrow warm pools from the sconces, even when the rim is off.
        return indirect + ambient + spec*float3(.82,.86,1.) + spill;
    """, Surface=detail, Finish=finish_data, PositionCM=node(mat, "WorldPosition", -1440, 570),
                      Eye=node(mat, "CameraVectorWS", -1100, 900),
                      N=node(mat, "PixelNormalWS", -1100, 700))
    finish(mat, BASE_COLOR=base, ROUGHNESS=rough, METALLIC=metal, EMISSIVE_COLOR=emission)


def lift_sector():
    # Build one watertight 30 degree sector per side of the open trench.
    # DRB2 expects Godot axes, metres and one normal per corner.
    import math
    import struct
    import tempfile
    vertices, indices = [], []
    def point(radius, angle, height):
        return (radius * math.sin(angle), height, -radius * math.cos(angle))

    def quad(points, normal):
        start = len(vertices)
        for p in points:
            vertices.append(struct.pack("<14f", *p, *normal, 0, 0, 1, 1, 1, 1, 0, 0))
        indices.extend(start + i for i in (0, 1, 2, 0, 2, 3))

    for inner, outer in ((.001, 3.60), (3.98, 9.2)):
        for i in range(10):
            a, b = math.radians(3*i), math.radians(3*i+3)
            for z, up in ((0, 1), (-.45, -1)):
                quad([point(r, t, z) for r, t in ((inner, a), (outer, a), (outer, b), (inner, b))], (0, up, 0))
            for r, sign in ((inner, -1), (outer, 1)):
                quad([point(r, t, z) for t, z in ((a, 0), (b, 0), (b, -.45), (a, -.45))],
                     point(sign, (a+b)*.5, 0))
        for t, sign in ((0, -1), (math.pi/6, 1)):
            quad([point(r, t, z) for r, z in ((inner, 0), (outer, 0), (outer, -.45), (inner, -.45))],
                 point(sign, t+math.pi/2, 0))
    with tempfile.TemporaryDirectory() as folder:
        mesh = Path(folder) / "Lift.mesh"
        mesh.write_bytes(struct.pack("<4I", 0x44524232, 1, len(vertices), len(indices)) +
                         b"".join(vertices) + struct.pack(f"<{len(indices)}I", *indices))
        if not ue.DorbitMeshLibrary.import_trial_mesh(str(mesh), "LiftSector", [LIB.load_asset(f"{DEST}/M_Hangar")], False):
            raise RuntimeError("Failed to build hangar lift")


@effect
def console_ship():
    # SceneColor HDR stores inverse opacity. Composite just the live hull
    # onto the painted deck and compress highlights from the flight lights.
    mat = material("M_ConsoleShip", unlit=True)
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    image = node(mat, "TextureSampleParameter2D", -900, 0, parameter_name="Capture",
                 texture=LIB.load_asset("/Engine/EngineResources/DefaultTexture"))
    opacity = node(mat, "OneMinus", -380, 240)
    connect(image, opacity, "", "A")
    color = custom(mat, 0, "return max(0, C * 1.4) / (1 + max(0, C));", C=image)
    finish(mat, EMISSIVE_COLOR=color, OPACITY=opacity)

    # Reuse the same HDR capture on a shallow strip of deck. A widening
    # footprint and vertical fade soften the inverted image into the paint.
    deck = material("M_ConsoleReflection", unlit=True, additive=True)
    deck.set_editor_property("two_sided", True)
    source = node(deck, "TextureObjectParameter", -900, 0, parameter_name="Capture",
                  texture=LIB.load_asset("/Engine/EngineResources/DefaultTexture"))
    reflected = custom(deck, 0, """
        float depth = UV.y;
        float2 at = float2(UV.x, Contact - .50 * depth);
        float2 blur = (.45 + depth) * float2(.004, .022);
        float3 light = 0;
        [unroll] for (int i = -1; i <= 1; ++i)
        [unroll] for (int j = -1; j <= 1; ++j) {
            float4 c = Texture2DSample(Hull, HullSampler, saturate(at + blur*float2(i,j)));
            light += (1 - saturate(c.a)) * max(0,c.rgb) / (1 + max(0,c.rgb));
        }
        return light * float3(.014,.018,.023) * (1 - smoothstep(.05,1.,depth));
    """, Hull=source, UV=node(deck, "TextureCoordinate", -900, 330),
        Contact=node(deck, "ScalarParameter", -900, 190, parameter_name="Contact", default_value=.62))
    finish(deck, EMISSIVE_COLOR=reflected)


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
    console_ship()
    hangar()
    if not RECIPES:
        lift_sector()
    orbit()
    skies()
    vent()
    motes()
    sylith_arch()
    cache = {}
    station = run_recipe(docks)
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
            key = json.dumps(data, sort_keys=True)
            if key not in cache:
                asset = f"M_{name}_{i}"
                if style == "basalt":
                    cache[key] = run_recipe(basalt, asset, data)
                elif style == "orchard":
                    cache[key] = run_recipe(orchard, asset, data)
                elif style is not None:
                    cache[key] = run_recipe(dressing, asset, data)
                elif "finish" in data:
                    cache[key] = run_recipe(alien_hull, asset, data)
                else:
                    cache[key] = run_recipe(surface, asset, data)
            if name in opaque_rocks and i == 0:
                run_recipe(basalt, "M_Solid_" + name, data, solid=True)
            slots.append(cache[key])
        if RECIPES:
            continue  # Unchanged meshes reference the same material package paths.
        mesh = ue.DorbitMeshLibrary.import_trial_mesh(
            str(SCENE / f"{name}.mesh"), name, slots, name == "Outpost" or name.startswith("Basalt") or name in {"Gantry", "Derelict", "Frigate"})
        if not mesh:
            raise RuntimeError(f"Failed to build {name}")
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
