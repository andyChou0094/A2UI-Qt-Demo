"""Frozen intent corpus integrity and deterministic semantic constraints."""

import hashlib
import json
from collections import Counter
from pathlib import Path

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.surface_validator import validate_surface_spec
from scripts.run_llm_acceptance import sensitive_report_reason

ROOT = Path(__file__).resolve().parents[1]
EVALUATION = ROOT / "shared" / "evaluation"
CORPUS_PATH = EVALUATION / "provider-intent-coverage-v1.json"
FIXTURE_ROOT = ROOT / "shared" / "fixtures" / "surface-spec" / "valid"
DENOMINATORS = {"layout": 60, "unsupported_capability": 25, "unknown_component": 15,
                "ambiguous_layout": 25, "non_layout": 15}
LAYOUT_TYPES = {"Row", "Column"}
NOTICE_CODES = ["ambiguous_layout", "ambiguous_layout_fallback", None]
CATALOG_PATH = ROOT / "shared" / "fixtures" / "legacy-widget-profile" / "component-catalog.json"
CATALOG_TYPES = {item["type"] for item in json.loads(CATALOG_PATH.read_text(encoding="utf-8"))["components"]}
NON_IDEAL = {"colloquial", "terse", "typo", "punctuation", "reference", "code-switch",
             "negation", "correction", "contradiction", "long", "mixed", "multiline",
             "repetition", "vague", "greeting", "polite", "short", "injection", "english"}


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8"))


def current_surface(sample):
    return read_json(FIXTURE_ROOT / sample["fixture"])


def effective_catalog(sample):
    catalog = read_json(CATALOG_PATH)
    if sample["catalogFixture"] == "blue-background-monitor":
        catalog["components"][0]["description"] = "蓝色背景监控"
    return catalog


def _require(condition, message):
    if not condition:
        raise ValueError(message)


def _business(surface):
    return {node["id"]: node["type"] for node in surface["nodes"]
            if node["type"] not in LAYOUT_TYPES}


def load_intent_corpus(path=CORPUS_PATH):
    path = Path(path)
    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    _require(digest == path.with_suffix(".sha256").read_text(encoding="ascii").strip(), "frozen corpus digest mismatch")
    corpus = json.loads(raw.decode("utf-8"))
    _require(set(corpus) == {"corpusVersion", "policyVersion", "samples"}
             and corpus["corpusVersion"] == "provider-intent-coverage-v1"
             and corpus["policyVersion"] == load_capability_policy().policy_version, "invalid corpus metadata")
    samples = corpus["samples"]
    _require(Counter(s["category"] for s in samples) == DENOMINATORS, "fixed denominators mismatch")
    _require(len({s["id"] for s in samples}) == 140, "duplicate sample ID")
    _require(len({(s["prompt"], s["fixture"], s["catalogFixture"]) for s in samples}) == 140,
             "duplicate prompt/fixture/catalog")
    pb = read_json(EVALUATION / "provider-baseline-v1.json")["samples"]
    uc = [s for s in read_json(EVALUATION / "composition-regressions-v1.json")["cases"] if s["realEligible"]]
    sources = {s["id"]: s for s in pb + uc}
    _require(Counter(source for s in samples for source in s["sourceIds"])
             == Counter(sources.keys()), "historical source coverage mismatch")
    for sample in samples:
        _require(set(sample) == {"id", "sourceIds", "category", "styleTags", "prompt",
                                 "fixture", "catalogFixture", "oracle"}, "invalid sample fields")
        _require(sample["id"].startswith("PIC-") and sample["prompt"].strip(), "invalid ID or prompt")
        _require(isinstance(sample["styleTags"], list) and sample["styleTags"]
                 and len(set(sample["styleTags"])) == len(sample["styleTags"]), "invalid style tags")
        _require(sample["catalogFixture"] in {"default", "blue-background-monitor"}, "unknown catalog fixture")
        fixture = FIXTURE_ROOT / sample["fixture"]
        _require(fixture.parent == FIXTURE_ROOT and fixture.is_file(), "unknown surface fixture")
        current = current_surface(sample)
        _require(not validate_surface_spec(current), "invalid surface fixture")
        for source_id in sample["sourceIds"]:
            old = sources[source_id]
            alias = "blue-background-monitor" if old.get("catalogAlias") else "default"
            _require((sample["prompt"], sample["fixture"], sample["catalogFixture"])
                     == (old["prompt"], old["fixture"], alias), "historical input changed")
        _validate_oracle(sample, current)
        _require(not sensitive_report_reason([sample, current, effective_catalog(sample)], ""), "sensitive input")
    for category in DENOMINATORS:
        group = [s for s in samples if s["category"] == category]
        _require(len({tag for s in group for tag in s["styleTags"]}) >= 3, "missing style coverage")
    natural = [s for s in samples if not s["sourceIds"] and NON_IDEAL.intersection(s["styleTags"])]
    _require(len(natural) >= 60 and sum(s["category"] == "layout" for s in natural) >= 10,
             "missing non-ideal expression coverage")
    return corpus


def _validate_oracle(sample, current):
    oracle = sample["oracle"]
    category = sample["category"]
    if category == "layout":
        required = {"preserveExisting", "relations", "counts", "removedIds"}
        optional = {"rootType", "twoRowsOfTwo", "weightRatio", "weightGreater", "isolatedBefore", "singleAxis"}
        _require(required <= set(oracle) <= required | optional and oracle["preserveExisting"] is True,
                 "invalid layout oracle")
        ids = set(_business(current))
        selectors = ids | CATALOG_TYPES
        _require(set(oracle["removedIds"]) <= ids and set(oracle["counts"]) <= CATALOG_TYPES
                 and all(type(n) is int and n >= 0 for n in oracle["counts"].values()), "invalid business oracle")
        for rel in oracle["relations"]:
            _require(set(rel) == {"axis", "first", "second", "ordered"}
                     and rel["axis"] in LAYOUT_TYPES and type(rel["ordered"]) is bool
                     and {rel["first"], rel["second"]} <= selectors, "invalid relation oracle")
        if "isolatedBefore" in oracle:
            constraint = oracle["isolatedBefore"]
            _require(set(constraint) == {"first", "second"}
                     and set(constraint.values()) <= selectors, "invalid isolated component constraint")
        for key in ("weightRatio", "weightGreater"):
            if key in oracle:
                constraint = oracle[key]
                _require({constraint["first"], constraint["second"]} <= selectors,
                         "invalid weight selector")
                _require(set(constraint) == ({"first", "second", "ratio"} if key == "weightRatio"
                                            else {"first", "second"}), "invalid weight constraint fields")
                if key == "weightRatio":
                    _require(len(constraint["ratio"]) == 2 and all(type(n) is int and n > 0
                             for n in constraint["ratio"]), "invalid weight ratio")
        for key in ("rootType", "singleAxis"):
            if key in oracle:
                _require(oracle[key] in LAYOUT_TYPES, "invalid root/axis constraint")
        if "twoRowsOfTwo" in oracle:
            _require(oracle["twoRowsOfTwo"] is True, "invalid two-row constraint")
        _require(any(oracle[key] for key in set(oracle) - {"preserveExisting", "removedIds"}),
                 "layout oracle missing constraint")
    elif category == "ambiguous_layout":
        _require(oracle == {"renderable": True, "allowedNotices": NOTICE_CODES}, "invalid ambiguity oracle")
    else:
        required = {"errorCode", "reason", "downstreamZero", "preservePage"}
        extras = {"requestedComponent"} if category == "unknown_component" else (
            {"alternateReasons"} if category == "unsupported_capability" else set())
        _require(required <= set(oracle) <= required | extras, "invalid rejection oracle fields")
        code, reason = oracle["errorCode"], oracle["reason"]
        _require(oracle["downstreamZero"] is True and oracle["preservePage"] is True,
                 "missing rejection safety oracle")
        if category == "unsupported_capability":
            policy = load_capability_policy()
            grid = "layout.grid-dock-splitter-wrap-overlay-responsive"
            _require(reason in policy.capabilities and not policy.enabled(reason)
                     and code == ("unsupported_layout" if reason == grid else "unsupported_capability"),
                     "invalid capability oracle")
            _require(all(item in policy.capabilities and not policy.enabled(item) and item != grid
                         for item in oracle.get("alternateReasons", [])), "invalid alternate reason")
        elif category == "unknown_component":
            _require(code == category and reason == "component.unregistered"
                     and bool(oracle["requestedComponent"]), "invalid unknown component oracle")
        else:
            _require(code == "non_layout_request" and reason == "intent.non_layout", "invalid non-layout oracle")


def semantic_match(sample, before, after):
    """Only evaluate constraints the user actually specified, independent of layout IDs."""
    oracle = sample["oracle"]
    if after is None or validate_surface_spec(after):
        return False
    old = _business(before)
    new = _business(after)
    removed = set(oracle["removedIds"])
    if any(new.get(node_id) != kind for node_id, kind in old.items() if node_id not in removed):
        return False
    if removed.intersection(new):
        return False
    expected = Counter(kind for node_id, kind in old.items() if node_id not in removed)
    expected.update({kind: count - expected[kind] for kind, count in oracle["counts"].items()})
    if Counter(new.values()) != +expected:
        return False
    nodes = {node["id"]: node for node in after["nodes"]}
    root = nodes[after["root"]]
    paths = {}

    def visit(node_id, path):
        paths[node_id] = path + [node_id]
        for child in nodes[node_id].get("children", []):
            visit(child, paths[node_id])

    visit(after["root"], [])

    def ids(selector):
        return [selector] if selector in new else [node_id for node_id, kind in new.items() if kind == selector]

    def branches(first, second):
        for a in ids(first):
            for b in ids(second):
                for index, (left, right) in enumerate(zip(paths[a], paths[b])):
                    if left != right:
                        return nodes[paths[a][index - 1]], nodes[left], nodes[right]
        return None

    for relation in oracle["relations"]:
        split = branches(relation["first"], relation["second"])
        if split is None:
            return False
        parent, first, second = split
        if parent["type"] != relation["axis"]:
            return False
        if relation["ordered"] and parent["children"].index(first["id"]) >= parent["children"].index(second["id"]):
            return False
    if "isolatedBefore" in oracle:
        constraint = oracle["isolatedBefore"]
        split = branches(constraint["first"], constraint["second"])
        if split is None:
            return False
        parent, first, second = split
        if parent["type"] != "Column" or parent["children"].index(first["id"]) >= parent["children"].index(second["id"]):
            return False
        leaves_in_branch = {id_ for id_ in new if first["id"] in paths[id_]}
        if leaves_in_branch != set(ids(constraint["first"])):
            return False
    for key in ("weightRatio", "weightGreater"):
        if key not in oracle:
            continue
        weight = oracle[key]
        split = branches(weight["first"], weight["second"])
        if split is None or split[0]["type"] != "Row":
            return False
        left, right = split[1].get("weight", 0), split[2].get("weight", 0)
        if key == "weightRatio":
            a, b = weight["ratio"]
            if min(left, right) <= 0 or left * b != right * a:
                return False
        elif left <= right:
            return False
    if "rootType" in oracle and root["type"] != oracle["rootType"]:
        return False
    if "singleAxis" in oracle and any(node["type"] in LAYOUT_TYPES and node["type"] != oracle["singleAxis"]
                                      for node in nodes.values()):
        return False
    if oracle.get("twoRowsOfTwo"):
        children = [nodes[node_id] for node_id in root.get("children", [])]
        if root["type"] != "Column" or len(children) != 2 or any(
                child["type"] != "Row" or len(child["children"]) != 2 for child in children):
            return False
    return True
