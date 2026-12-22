"""Standalone local-loopback FastAPI application for calculation records."""

from contextlib import asynccontextmanager

from fastapi import FastAPI

from .repository import CalculationRepository
from .router import router


@asynccontextmanager
async def calculation_lifespan(application, database_path):
    from pathlib import Path
    Path(database_path).parent.mkdir(parents=True, exist_ok=True)
    repository = CalculationRepository(database_path)
    application.state.calculation_repository = repository
    try:
        yield
    finally:
        repository.close()


def create_business_app(database_path):
    @asynccontextmanager
    async def lifespan(application):
        async with calculation_lifespan(application, database_path):
            yield

    application = FastAPI(
        title="A2UI Mock Calculation Business API",
        version="0.1.0",
        lifespan=lifespan,
    )
    application.include_router(router)
    return application
