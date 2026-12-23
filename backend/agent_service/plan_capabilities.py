"""Trusted capability requirements derived from a LayoutPlan.

The derivation runs after the caller has validated the current Surface and the
LayoutPlan. It only inspects the plan structure and the current business leaf
identities, so it cannot be influenced by untrusted capability metadata.
"""

from backend.agent_service.surface_validator import LAYOUT_TYPES


CAPABILITY_SELECT = "component.select"
CAPABILITY_ADD_REMOVE = "component.add-remove"
CAPABILITY_LAYOUT = "layout.row-column"
CAPABILITY_LAYOUT_PROPERTIES = "layout.gap-align-justify-weight"

CAPABILITY_ORDER = (
    CAPABILITY_SELECT,
    CAPABILITY_ADD_REMOVE,
    CAPABILITY_LAYOUT,
    CAPABILITY_LAYOUT_PROPERTIES,
)
GEOMETRY_FIELDS = frozenset(("gap", "align", "justify", "weight"))


def _walk(node):
    if not isinstance(node, dict):
        return
    yield node
    children = node.get("children")
    if isinstance(children, list):
        for child in children:
            for nested in _walk(child):
                yield nested


def _current_business_ids(current_surface):
    if not isinstance(current_surface, dict):
        return set()
    nodes = current_surface.get("nodes")
    if not isinstance(nodes, list):
        return set()
    identifiers = set()
    for node in nodes:
        if not isinstance(node, dict) or node.get("type") in LAYOUT_TYPES:
            continue
        node_id = node.get("id")
        if isinstance(node_id, str):
            identifiers.add(node_id)
    return identifiers


def required_plan_capabilities(plan, current_surface=None):
    """Return the ordered capabilities needed to apply an already validated plan.

    Existing business leaves require ``component.select``; new leaves and
    omitted current business leaves (removals) require ``component.add-remove``;
    any layout node requires ``layout.row-column``; any occurrence of ``gap``,
    ``align``, ``justify`` or ``weight`` requires
    ``layout.gap-align-justify-weight``.
    """
    if not isinstance(plan, dict):
        return []
    required = set()
    existing_ids = set()
    for node in _walk(plan.get("root")):
        kind = node.get("kind")
        if kind == "layout":
            required.add(CAPABILITY_LAYOUT)
        elif kind == "existing":
            required.add(CAPABILITY_SELECT)
            node_id = node.get("id")
            if isinstance(node_id, str):
                existing_ids.add(node_id)
        elif kind == "new":
            required.add(CAPABILITY_ADD_REMOVE)
        if GEOMETRY_FIELDS.intersection(node):
            required.add(CAPABILITY_LAYOUT_PROPERTIES)
    if _current_business_ids(current_surface) - existing_ids:
        required.add(CAPABILITY_ADD_REMOVE)
    return [capability for capability in CAPABILITY_ORDER if capability in required]
