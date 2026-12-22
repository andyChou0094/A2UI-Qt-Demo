"""FastAPI lifecycle for the independent simulator."""
import asyncio
from contextlib import asynccontextmanager
from .service import MonitoringService


@asynccontextmanager
async def monitoring_lifespan(app):
    service = MonitoringService()
    app.state.monitoring_service = service
    task = asyncio.create_task(service.run())
    try:
        yield
    finally:
        task.cancel()
        try:
            await task
        except asyncio.CancelledError:
            pass
