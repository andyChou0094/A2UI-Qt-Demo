"""Trusted module definitions and deterministic effective assets."""
from collections import OrderedDict
import hashlib
import json
import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SHARED = ROOT / "shared"
CATALOG_PATH = SHARED / "catalog/component-catalog.json"
FIELDS = {"type", "version", "displayName", "module", "description", "multiple",
          "allowedDisplayFields", "layoutHints"}


def read_json(path):
    return json.loads(Path(path).read_text(encoding="utf-8"), object_pairs_hook=OrderedDict)


def json_bytes(document):
    return (json.dumps(document, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def validate_component(item, module, seen_types):
    if (not isinstance(item, dict) or set(item) != FIELDS or item["module"] != module
            or not all(isinstance(item[key], str) and item[key].strip()
                       for key in ("type", "version", "displayName", "description"))
            or not re.fullmatch(r"[A-Za-z][A-Za-z0-9_-]{0,63}", item["type"])
            or item["type"] in {"Row", "Column", "Grid", "Splitter", "Dock", "Wrap", "Overlay", "Responsive"}
            or item["type"] in seen_types or type(item["multiple"]) is not bool
            or item["allowedDisplayFields"] != []
            or not isinstance(item["layoutHints"], dict)
            or set(item["layoutHints"]) != {"roles", "preferredAxis"}
            or not isinstance(item["layoutHints"]["roles"], list)
            or not all(isinstance(role, str) and role for role in item["layoutHints"]["roles"])
            or item["layoutHints"]["preferredAxis"] not in {"horizontal", "vertical", "either"}):
        raise ValueError("invalid component definition: " + repr(item))
    seen_types.add(item["type"])


def module_definitions():
    definitions = {}
    seen_types = set()
    for path in sorted((SHARED / "catalog/modules").glob("*.json")):
        definition = read_json(path)
        module = definition["module"]
        if (not isinstance(module, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", module)
                or module != path.stem or module in definitions):
            raise ValueError("invalid or duplicate module: " + module)
        definitions[module] = definition["components"]
        for item in definition["components"]:
            validate_component(item, module, seen_types)
    return definitions


def generate_catalog(profile):
    definitions = module_definitions()
    if not isinstance(profile, dict) or set(profile) != {"modules", "defaultPreset"}:
        raise ValueError("invalid profile structure")
    modules = profile["modules"]
    if (not isinstance(modules, list) or not all(isinstance(module, str) for module in modules)
            or len(set(modules)) != len(modules) or set(modules) - definitions.keys()):
        raise ValueError("invalid enabled modules")
    preset_path(profile["defaultPreset"])
    components = sorted((item for module in modules for item in definitions[module]),
                        key=lambda item: item["type"])
    return OrderedDict([("catalogVersion", "0.2"), ("modules", sorted(modules)),
                        ("defaultPreset", profile["defaultPreset"]), ("components", components)])


def load_catalog_snapshot(path=None):
    payload = Path(path or os.environ.get("A2UI_CATALOG_PATH") or CATALOG_PATH).read_bytes()
    catalog = json.loads(payload.decode("utf-8"))
    if (set(catalog) != {"catalogVersion", "modules", "defaultPreset", "components"}
            or catalog["catalogVersion"] != "0.2" or not isinstance(catalog["modules"], list)
            or not isinstance(catalog["components"], list)):
        raise ValueError("invalid effective Catalog structure")
    # Generated snapshots must match their trusted definitions, including the enabled
    # module set. Test callers can explicitly inject a separate legacy definition.
    expected = generate_catalog({"modules": catalog["modules"],
                                 "defaultPreset": catalog["defaultPreset"]})
    if catalog != expected:
        raise ValueError("effective Catalog differs from trusted module definitions")
    return catalog, hashlib.sha256(payload).hexdigest()


def load_catalog(path=None):
    return load_catalog_snapshot(path)[0]


def catalog_types(catalog=None, path=None):
    catalog = load_catalog(path) if catalog is None else catalog
    return {item["type"]: item["multiple"] for item in catalog["components"]}


def preset_path(preset):
    if not isinstance(preset, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", preset):
        raise ValueError("invalid preset name")
    return SHARED / "layout-presets" / (preset + ".json")


def default_surface_path(catalog):
    configured = os.environ.get("A2UI_DEFAULT_SURFACE_PATH")
    if configured:
        return Path(configured)
    return preset_path(catalog.get("defaultPreset", "legacy"))
