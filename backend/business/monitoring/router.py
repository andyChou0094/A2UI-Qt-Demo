from fastapi import APIRouter, HTTPException, Request

router = APIRouter(prefix="/api/monitoring", tags=["monitoring"])


@router.get("/snapshot")
def snapshot(request: Request):
    return request.app.state.monitoring_service.snapshot()


@router.post("/alarms/{alarm_id}/acknowledge")
def acknowledge(alarm_id: str, request: Request):
    service = request.app.state.monitoring_service
    expected = request.headers.get("X-A2UI-Monitoring-Instance")
    if expected and expected != service.instance_id:
        raise HTTPException(status_code=409, detail="monitoring instance changed")
    try:
        return service.acknowledge(alarm_id)
    except KeyError:
        raise HTTPException(status_code=404, detail="unknown alarm")
