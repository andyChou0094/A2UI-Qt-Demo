"""HTTP composition contract with one LLM call and metadata gating."""

from fastapi import APIRouter, Request
from fastapi.responses import JSONResponse
from pydantic import BaseModel, ConfigDict, Field

from backend.agent_service.layout_plan import CompositionError, parse_layout_plan, validate_layout_plan
from backend.agent_service.llm_adapter import (
    LAYOUT_CAPABILITY,
    validate_composition_envelope,
)
from backend.agent_service.metrics import CompositionMetrics


class ClosedModel(BaseModel):
    model_config = ConfigDict(extra="forbid")


class ComposeRequest(ClosedModel):
    __annotations__ = {"prompt": str, "currentSurface": dict}
    prompt = Field(min_length=1)


router = APIRouter(tags=["agent-composition"])


def error_response(error, stage=None, reason=None, retryable=None):
    content = {
        "code": error.code,
        "message": error.diagnostics[0] if error.diagnostics else error.code,
        "diagnostics": error.diagnostics,
    }
    if stage is not None:
        content["stage"] = stage
    if reason is not None:
        content["reason"] = reason
    if retryable is not None:
        content["retryable"] = retryable
    return JSONResponse(status_code=422, content={"error": content})


def _intent_uncertain(metrics):
    metrics.fail("intent")
    error = CompositionError(
        "intent_uncertain",
        ["Intent could not be verified; rewrite the request using registered components and Row or Column"],
    )
    return error_response(error, stage="intent", reason="intent.uncertain", retryable=True)


def _unsupported(metrics, policy, capabilities):
    metrics.fail("intent")
    disabled = [item for item in capabilities if not policy.enabled(item)]
    layout_only = set(disabled) == {LAYOUT_CAPABILITY}
    code = "unsupported_layout" if layout_only else "unsupported_capability"
    reason = next((item for item in disabled if item != LAYOUT_CAPABILITY), disabled[0])
    diagnostic = (
        "Requested capability {} is not supported; no new page was applied"
    ).format(reason)
    return error_response(
        CompositionError(code, [diagnostic]),
        stage="intent",
        reason=reason,
        retryable=False,
    )


@router.post("/compose")
def compose(payload: ComposeRequest, request: Request):
    metrics = CompositionMetrics()
    request.state.composition_metrics = metrics
    request.app.state.composition_metrics = metrics

    # The adapter owns the only provider call. It returns an untrusted envelope;
    # no rule-based classifier or second model is consulted.
    try:
        with metrics.measure("llm"):
            envelope = request.app.state.llm_adapter.generate_layout_plan(
                payload.prompt,
                payload.currentSurface,
                request.app.state.effective_catalog,
            )
    except Exception:
        return _intent_uncertain(metrics)

    policy = request.app.state.capability_policy
    try:
        checked = validate_composition_envelope(envelope, policy)
    except CompositionError:
        return _intent_uncertain(metrics)

    if checked["decision"] == "reject":
        return _unsupported(metrics, policy, checked["capabilities"])

    # Only a verified allow response reaches the DSL validation boundary.
    try:
        with metrics.measure("layout-plan-parser"):
            plan = parse_layout_plan(checked["plan"])
            errors = validate_layout_plan(plan, payload.currentSurface)
            if errors:
                raise CompositionError("invalid_layout_plan", errors)
    except CompositionError as error:
        return error_response(error)
    try:
        with metrics.measure("compiler"):
            surface = request.app.state.surface_compiler.compile(plan, payload.currentSurface)
    except CompositionError as error:
        return error_response(error)
    except Exception as error:
        return error_response(CompositionError("composition_failed", [str(error)]))
    return {"surface": surface}
