"""HTTP composition contract with one LLM call and metadata gating."""

import asyncio

from fastapi import APIRouter, Request
from fastapi.responses import JSONResponse
from pydantic import BaseModel, ConfigDict, Field

from backend.agent_service.layout_plan import (
    CompositionError, layout_plan_from_surface, parse_layout_plan, validate_layout_plan,
)
from backend.agent_service.surface_validator import validate_surface_spec
from backend.agent_service.llm_adapter import (
    LAYOUT_CAPABILITY, ProviderObservation,
    validate_composition_envelope,
)
from backend.agent_service.metrics import CompositionMetrics


class ClosedModel(BaseModel):
    model_config = ConfigDict(extra="forbid")


class ComposeRequest(ClosedModel):
    __annotations__ = {"prompt": str, "currentSurface": dict}
    prompt = Field(min_length=1)


router = APIRouter(tags=["agent-composition"])


def error_response(error, stage=None, reason=None, retryable=None, status_code=422):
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
    return JSONResponse(status_code=status_code, content={"error": content})


def _intent_uncertain(metrics):
    metrics.fail("intent")
    metrics.first_failure_code = "intent_uncertain"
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
    metrics.first_failure_code = code
    diagnostic = (
        "Requested capability {} is not supported; no new page was applied"
    ).format(reason)
    return error_response(
        CompositionError(code, [diagnostic]),
        stage="intent",
        reason=reason,
        retryable=False,
    )


async def _cancel_on_disconnect(request, task):
    while not await request.is_disconnected():
        await asyncio.sleep(0.05)
    if task is not None and not task.done():
        task.cancel()


def _composition_token(request):
    token = request.headers.get("X-A2UI-Composition-Token", "")
    if len(token) > 128 or any(character not in
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_"
            for character in token):
        return ""
    return token


@router.post("/compose/{token}/cancel")
async def cancel_compose(token: str, request: Request):
    task = request.app.state.composition_tasks.get(token)
    if task is None or task.done() or not task.cancel():
        return {"cancelled": False}
    try:
        await task
    except asyncio.CancelledError:
        pass
    return {"cancelled": True}


@router.post("/compose")
async def compose(payload: ComposeRequest, request: Request):
    metrics = CompositionMetrics()
    request.state.composition_metrics = metrics
    observation = ProviderObservation()
    state = request.app.state
    observer = state.composition_observer
    # Both admission and release run on the service event loop without suspension.
    if state.composition_in_flight >= state.composition_capacity:
        metrics.fail("admission")
        metrics.first_failure_code = "composition_overloaded"
        if observer is not None:
            observer(payload, metrics, observation)
        return error_response(
            CompositionError("composition_overloaded", ["Composition service is busy; retry later"]),
            stage="admission", retryable=True, status_code=429,
        )

    state.composition_in_flight += 1
    watcher = None
    current = asyncio.current_task()
    token = _composition_token(request)
    if token:
        state.composition_tasks[token] = current
    try:
        watcher = asyncio.create_task(_cancel_on_disconnect(request, current))
        return await _compose(payload, request, metrics, observation)
    except asyncio.CancelledError:
        metrics.fail("llm")
        metrics.first_failure_code = "composition_cancelled"
        raise
    finally:
        if watcher is not None:
            watcher.cancel()
            try:
                await watcher
            except asyncio.CancelledError:
                pass
        if token and state.composition_tasks.get(token) is current:
            state.composition_tasks.pop(token, None)
        try:
            if observer is not None:
                observer(payload, metrics, observation)
        finally:
            state.composition_in_flight -= 1


async def _compose(payload, request, metrics, observation):
    catalog = request.app.state.effective_catalog
    # The adapter owns the only provider call. It returns an untrusted envelope;
    # no rule-based classifier or second model is consulted.
    try:
        with metrics.measure("llm"):
            envelope = await request.app.state.llm_adapter.generate_layout_plan(
                payload.prompt,
                payload.currentSurface,
                catalog, capability_policy=request.app.state.capability_policy,
                observation=observation,
            )
    except Exception:
        return _intent_uncertain(metrics)

    policy = request.app.state.capability_policy
    try:
        checked = validate_composition_envelope(envelope, policy)
    except CompositionError:
        return _intent_uncertain(metrics)

    kind = checked["intentKind"]
    metrics.intent_kind = kind
    if kind == "unsupported_capability":
        return _unsupported(metrics, policy, checked["capabilities"])
    if kind in {"unknown_component", "non_layout"}:
        code, reason, message = {
            "unknown_component": ("unknown_component", "component.unregistered",
                                  "Choose a registered component: " + (", ".join(item["type"] for item in catalog["components"]) or "(none enabled)")),
            "non_layout": ("non_layout_request", "intent.non_layout",
                           "Describe the arrangement or addition/removal of registered components"),
        }[kind]
        metrics.fail("intent")
        metrics.first_failure_code = code
        return error_response(CompositionError(code, [message]), "intent", reason, False)

    try:
        surface = _compile_checked(request, metrics, checked["plan"], payload.currentSurface,
                                   model_plan=True)
    except CompositionError as error:
        metrics.first_failure_code = error.code
        if kind != "ambiguous_layout":
            return error_response(error)
        metrics.fallback_attempted = True
        try:
            try:
                fallback = layout_plan_from_surface(payload.currentSurface, catalog)
            except Exception:
                metrics.fail("fallback-current-surface")
                raise
            if not any(node["type"] not in {"Row", "Column"}
                       for node in payload.currentSurface["nodes"]):
                metrics.fallback_attempted = False
                metrics.fallback_skip_reason = "empty_current_surface"
                return error_response(
                    CompositionError(error.code, ["No usable layout was generated; specify registered components and directions"]
                                     + error.diagnostics),
                    metrics.first_failure_stage, "ambiguous_layout.empty_current_surface", True,
                )
            surface = _compile_checked(request, metrics, fallback, payload.currentSurface)
        except CompositionError as fallback_error:
            metrics.fallback_error_code = fallback_error.code
            metrics.fallback_failure_stage = metrics.last_failure_stage
            return error_response(fallback_error, metrics.fallback_failure_stage,
                                  "ambiguous_layout.fallback_failed", True)
        except Exception:
            metrics.fallback_error_code = "composition_failed"
            metrics.fallback_failure_stage = metrics.last_failure_stage
            return error_response(CompositionError("composition_failed", ["Fallback validation failed"]),
                                  metrics.fallback_failure_stage, "ambiguous_layout.fallback_failed", True)
        metrics.fallback_succeeded = True
        return {"surface": surface, "notice": {"code": "ambiguous_layout_fallback"}}

    if kind == "ambiguous_layout":
        return {"surface": surface, "notice": {"code": "ambiguous_layout"}}
    return {"surface": surface}


def _compile_checked(request, metrics, raw_plan, current, model_plan=False):
    try:
        with metrics.measure("layout-plan-parser"):
            plan = parse_layout_plan(raw_plan)
            errors = validate_layout_plan(plan, current, catalog=request.app.state.effective_catalog)
            if errors:
                raise CompositionError("invalid_layout_plan", errors)
        if model_plan:
            metrics.model_plan_valid = True
        with metrics.measure("compiler"):
            surface = request.app.state.surface_compiler.compile(plan, current)
        with metrics.measure("validator"):
            errors = validate_surface_spec(surface, catalog=request.app.state.effective_catalog)
            if errors:
                raise CompositionError("invalid_compiled_surface", errors)
        return surface
    except CompositionError:
        raise
    except Exception:
        raise CompositionError("composition_failed", ["Layout compilation or validation failed"])
