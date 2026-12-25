"""Standalone Agent Service application factory."""

from backend.agent_service.component_catalog import load_catalog_snapshot, default_surface_path
from copy import deepcopy
from contextlib import asynccontextmanager
import os

from fastapi import FastAPI, Request
from fastapi.responses import JSONResponse

from backend.agent_service.capability_policy import load_capability_policy
from backend.agent_service.compile_router import router as compile_router
from backend.agent_service.layout_plan import SurfaceCompiler
from backend.agent_service.llm_adapter import ChatCompletionsLlmAdapter, adapter_from_environment
from backend.agent_service.router import router
from backend.agent_service.surface_documents import load_default_surface
from backend.agent_service.surface_documents import router as surface_document_router


def composition_capacity():
    raw = os.environ.get("A2UI_COMPOSITION_MAX_IN_FLIGHT", "4")
    if not raw.isascii() or not raw.isdecimal() or int(raw) <= 0:
        raise ValueError("A2UI_COMPOSITION_MAX_IN_FLIGHT 必须是正整数")
    return int(raw)


def create_agent_app(llm_adapter=None, surface_compiler=None, capability_policy_path=None,
                     catalog_path=None, effective_catalog=None, composition_observer=None, **_ignored):
    capacity = composition_capacity()
    adapter = llm_adapter or adapter_from_environment()

    @asynccontextmanager
    async def lifespan(app):
        if isinstance(adapter, ChatCompletionsLlmAdapter):
            adapter.max_connections = capacity
            async with adapter:
                yield
        else:
            yield

    application = FastAPI(
        title="A2UI Controlled Composition Agent Service",
        version="0.1.0",
        lifespan=lifespan,
    )
    application.state.composition_capacity = capacity
    application.state.composition_in_flight = 0
    application.state.composition_tasks = {}
    application.state.llm_adapter = adapter
    application.state.composition_observer = composition_observer
    catalog, digest = (load_catalog_snapshot(catalog_path) if effective_catalog is None
                       else (deepcopy(effective_catalog), None))
    application.state.surface_compiler = surface_compiler or SurfaceCompiler(catalog=catalog)
    application.state.capability_policy = load_capability_policy(
        capability_policy_path
    ) if capability_policy_path else load_capability_policy()
    application.state.effective_catalog = catalog
    application.state.default_surface = load_default_surface(default_surface_path(catalog), catalog)
    application.state.catalog_digest = digest

    @application.middleware("http")
    async def check_catalog(request: Request, call_next):
        expected = request.headers.get("X-A2UI-Catalog-Sha256")
        if expected and expected != application.state.catalog_digest:
            return JSONResponse(status_code=409, content={"error": {
                "code": "catalog_mismatch", "message": "Backend and Qt effective Catalog differ"}})
        return await call_next(request)

    application.include_router(router)
    application.include_router(compile_router)
    application.include_router(surface_document_router)
    return application
