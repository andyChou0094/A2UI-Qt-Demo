"""Trusted composition root for the local-loopback demo process."""
import os
from contextlib import AsyncExitStack, asynccontextmanager
from pathlib import Path

from backend.agent_service.app import create_agent_app
from backend.business.calculation.app import calculation_lifespan
from backend.business.calculation.router import router as calculation_router

from backend.business.monitoring.lifecycle import monitoring_lifespan
from backend.business.monitoring.router import router as monitoring_router

from backend.workspace.config import default_workspace_path, credential_ttl
from backend.workspace.router import router as workspace_router, workspace_lifespan

ROOT = Path(__file__).resolve().parents[1]


def default_database_path():
    configured = os.environ.get("A2UI_CALCULATION_DB_PATH", "").strip()
    return Path(configured) if configured else ROOT / "data" / "calculations.sqlite3"


def create_demo_app(database_path=None, llm_adapter=None, surface_compiler=None,
                    capability_policy_path=None, catalog_path=None, composition_observer=None,
                    workspace_database_path=None, workspace_token_ttl=None):
    database = Path(database_path) if database_path else default_database_path()
    workspace_database = (workspace_database_path if workspace_database_path is not None
                          else default_workspace_path())
    ttl = credential_ttl() if workspace_token_ttl is None else workspace_token_ttl
    application = create_agent_app(llm_adapter, surface_compiler, capability_policy_path,
                                   catalog_path=catalog_path, composition_observer=composition_observer)
    modules = application.state.effective_catalog["modules"]

    business_modules = {
        "calculation": (calculation_router, lambda app: calculation_lifespan(app, database)),
        "monitoring": (monitoring_router, monitoring_lifespan),
    }
    enabled = [business_modules[module] for module in modules if module in business_modules]

    agent_lifespan = application.router.lifespan_context

    @asynccontextmanager
    async def lifespan(app):
        async with AsyncExitStack() as stack:
            await stack.enter_async_context(agent_lifespan(app))
            await stack.enter_async_context(workspace_lifespan(app, workspace_database, ttl))
            for _, start in enabled:
                await stack.enter_async_context(start(app))
            yield

    application.router.lifespan_context = lifespan
    application.include_router(workspace_router)
    for router, _ in enabled:
        application.include_router(router)

    @application.get("/health")
    def health():
        result = {"status": "ok", "compositionApi": "/compose",
                  "catalogSha256": application.state.catalog_digest,
                  "modules": modules}
        if "calculation" in modules:
            result["calculationApi"] = "/api/calculations"
        return result

    return application


app = create_demo_app()
