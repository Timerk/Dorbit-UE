"""Fingerprint one checkout's disposable trial import without starting Unreal."""
import ast
import hashlib
import json


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True).encode()).hexdigest()


def files_key(root, paths):
    files = {}
    for path in paths:
        if path.is_file():
            hasher = hashlib.sha256()
            with path.open("rb") as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b""):
                    hasher.update(block)
            files[path.relative_to(root).as_posix()] = hasher.hexdigest()
    return digest(files)


def importer_keys(tools):
    """Track local helper references and literal shader filenames per factory.

    Keep the dispatcher, texture import, package names and module setup in the
    full-import key. The importer uses direct Python references (no reflection).
    """
    tree = ast.parse((tools / "import_trial.py").read_text(encoding="utf-8"))
    shaders = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in tools.glob("*.hlsl")}
    functions = {f.name: f for f in tree.body if isinstance(f, ast.FunctionDef)}
    # Unrecognized dispatch must never leave part of the old import in place.
    def full_only():
        return digest([ast.dump(tree), shaders]), {}

    if not {"build", "effect", "material", "run_recipe"} <= functions.keys():
        return full_only()
    recipes = {name for name, f in functions.items()
               if any(isinstance(d, ast.Name) and d.id == "effect" for d in f.decorator_list)}
    for call in ast.walk(functions["build"]):
        if isinstance(call, ast.Call) and isinstance(call.func, ast.Name) and call.func.id == "run_recipe":
            if not call.args or not isinstance(call.args[0], ast.Name) or call.args[0].id not in functions:
                return full_only()
            recipes.add(call.args[0].id)
    keys, references = {}, {}
    core = []
    for node in tree.body:
        if not isinstance(node, ast.FunctionDef):
            core.append(ast.dump(node))
            continue
        nodes = list(ast.walk(node))
        names = {n.id for n in nodes if isinstance(n, ast.Name)}
        references[node.name] = names & functions.keys()
        if node.name != "build" and references[node.name] & recipes:
            return full_only()
        inputs = {n.value: shaders[n.value] for n in nodes
                  if isinstance(n, ast.Constant) and n.value in shaders}
        keys[node.name] = digest([ast.dump(node), inputs])
        for call in nodes:
            if isinstance(call, ast.Call) and isinstance(call.func, ast.Name) and call.func.id == "material":
                if not call.args:
                    return full_only()
                # Mesh slots reference fixed package names. Only literals and
                # unmodified factory parameters have a predictable identity.
                name = call.args[0]
                if isinstance(name, ast.Name):
                    if (name.id not in {arg.arg for arg in node.args.args} or
                            any(isinstance(n, ast.Name) and n.id == name.id and
                                isinstance(n.ctx, ast.Store) for n in nodes)):
                        return full_only()
                elif not isinstance(name, ast.Constant):
                    return full_only()
                core.append((node.name, ast.dump(name)))

    def dependencies(name):
        found = set()
        pending = [name]
        while pending:
            current = pending.pop()
            if current not in found:
                found.add(current)
                pending.extend(references[current] - recipes)
        return found

    groups = {name: dependencies(name) for name in recipes}
    helpers = set().union(*groups.values())
    shared = (functions.keys() - helpers) | dependencies("build") | dependencies("material") | {"effect"}
    core.append({name: keys[name] for name in shared})
    # A new shader, or one without a known consumer, needs a full import.
    literals = {n.value for n in ast.walk(tree) if isinstance(n, ast.Constant)}
    core.append({name: None if name in literals else key for name, key in shaders.items()})
    return digest(core), {name: digest({f: keys[f] for f in deps}) for name, deps in groups.items()}


def inputs(project, scene, engine):
    core, materials = importer_keys(project / "Tools")
    # The first flight writes local input bindings after the initial import.
    generated_input = project / "Config/DefaultInput.ini"
    source = [project / "Dorbit.uproject", project / "Tools/export_scene.gd",
              project / "import_cache.py", project / "trial.py", project.parent / "tools/export_scene.py",
              *(p for p in project.glob("Tools/**/*.py") if p.name != "import_trial.py"),
              *project.glob("Tools/**/*.hlsli"), *project.glob("Tools/**/*.ush"),
              *(p for p in project.glob("Config/**/*.ini") if p != generated_input),
              *project.glob("Source/DorbitEditor/**/*"),
              project / "Source/Dorbit/FlightAlienDrive.h",  # Drive outlets for the heat stains.
              *project.glob("Source/*.cs")]
    version = (engine / "Build/Build.version").read_text(encoding="utf-8-sig")
    return {"base": digest([core, str(engine.resolve()), version, files_key(project.parent, source),
                            files_key(scene, scene.rglob("*"))]), "materials": materials}


def outputs(trial):
    return files_key(trial, [*trial.glob("*"), trial / "Data/map1.json", trial / "Data/collision.json"])


def changes(cache, current, trial):
    """None means full import. An empty list means no commandlet is needed."""
    try:
        previous = json.loads(cache.read_text(encoding="utf-8"))
        if (previous["base"] == current["base"] and
                previous["materials"].keys() == current["materials"].keys() and
                (trial / ".ready").is_file() and previous["outputs"] == outputs(trial)):
            return sorted(name for name, key in current["materials"].items()
                          if previous["materials"][name] != key)
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        pass
    return None
