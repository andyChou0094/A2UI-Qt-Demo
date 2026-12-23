"""Closed deterministic LayoutPlan compilation endpoint."""

from typing import Any

from fastapi import APIRouter, Request
from pydantic import Field

from backend.agent_service.layout_plan import (
    CompositionError, parse_layout_plan, validate_layout_plan,
)
from backend.agent_service.plan_capabilities import required_plan_capabilities
from backend.agent_service.router import ClosedModel, error_response
from backend.agent_service.surface_validator import validate_surface_spec


class CompileRequest(ClosedModel):
    __annotations__ = {"currentSurface": Any, "plan": Any}
    currentSurface = Field(...)
    plan = Field(...)


router = APIRouter(tags=["agent-composition"])


def _compile_surface(request, current_surface, raw_plan):
    catalog = request.app.state.effective_catalog
    errors = validate_surface_spec(current_surface, catalog=catalog)
    if errors:
        raise CompositionError("invalid_current_surface", errors)
    if not isinstance(raw_plan, dict):
        raise CompositionError("invalid_layout_plan", ["LayoutPlan must be an object"])
    plan = parse_layout_plan(raw_plan)
    errors = validate_layout_plan(plan, current_surface, catalog=catalog)
    if errors:
        raise CompositionError("invalid_layout_plan", errors)

    policy = request.app.state.capability_policy
    required = required_plan_capabilities(plan, current_surface)
    disabled = [capability for capability in required if not policy.enabled(capability)]
    if disabled:
        raise CompositionError(
            "unsupported_capability",
            [
                "Plan requires capability {} which is disabled by the capability policy; "
                "no surface was compiled".format(capability)
                for capability in disabled
            ],
        )

    surface = request.app.state.surface_compiler.compile(plan, current_surface)
    errors = validate_surface_spec(surface, catalog=catalog)
    if errors:
        raise CompositionError("invalid_compiled_surface", errors)
    return surface


@router.post("/surface/compile")
def compile_surface(payload: CompileRequest, request: Request):
    try:
        surface = _compile_surface(request, payload.currentSurface, payload.plan)
    except CompositionError as error:
        return error_response(error)
    except Exception:
        return error_response(
            CompositionError("composition_failed", ["Layout compilation or validation failed"])
        )
    return {"surface": surface}
