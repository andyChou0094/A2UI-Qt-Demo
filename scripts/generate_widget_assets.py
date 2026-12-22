#!/usr/bin/env python3
"""Generate shared Catalog, schemas and default Surface for a trusted profile."""
import argparse
import sys
import re
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from backend.agent_service.component_catalog import (
    SHARED, preset_path, generate_catalog, json_bytes, read_json,
)
from backend.agent_service.surface_validator import validate_surface_spec


def assets(profile):
    catalog = generate_catalog(profile)
    types = [item["type"] for item in catalog["components"]]
    rule = {"enum": types} if types else {"not": {}}
    fixture = SHARED / "fixtures/legacy-widget-profile"
    layout = read_json(fixture / "layout-plan-v0.schema.json")
    layout["$defs"]["businessType"] = rule
    surface = read_json(fixture / "surface-spec-v0.schema.json")
    surface["$defs"]["businessNode"]["properties"]["type"] = rule
    default = read_json(preset_path(catalog["defaultPreset"]))
    diagnostics = validate_surface_spec(default, catalog=catalog)
    if diagnostics:
        raise ValueError("invalid default preset: " + "; ".join(diagnostics))
    return {
        "catalog/component-catalog.json": catalog,
        "schema/layout-plan-v0.schema.json": layout,
        "schema/surface-spec-v0.schema.json": surface,
        "schema/composition-response-v0.schema.json": read_json(SHARED / "schema/composition-response-v0.schema.json"),
        "default-surface.json": default,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--profile", default="default")
    parser.add_argument("--output", type=Path)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    if not re.fullmatch(r"[a-z][a-z0-9_]*", args.profile):
        parser.error("invalid profile name")
    if args.profile != "default" and (args.output is None or args.output.resolve() == SHARED):
        parser.error("non-default profiles require separate --output")
    output = args.output or SHARED
    profile = read_json(SHARED / "catalog/profiles" / (args.profile + ".json"))
    for name, document in assets(profile).items():
        path = output / name
        payload = json_bytes(document)
        if args.check:
            if not path.exists() or path.read_bytes() != payload:
                raise SystemExit("stale generated asset: " + str(path))
        else:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(payload)


if __name__ == "__main__":
    main()
