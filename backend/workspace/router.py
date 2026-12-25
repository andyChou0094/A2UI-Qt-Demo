"""Personal workspace API mounted only by the Demo application."""

from contextlib import asynccontextmanager
import json
import sqlite3
from typing import Literal
from uuid import UUID

from anyio import CapacityLimiter, to_thread
from fastapi import APIRouter, Depends, Request, Response
from fastapi.responses import JSONResponse
from fastapi.routing import APIRoute
from pydantic import BaseModel, ConfigDict, Field

from backend.agent_service.surface_documents import parse_and_validate_surface_document
from .auth import Authentication, unauthorized
from .repository import WorkspaceError, WorkspaceRepository

class WorkspaceRoute(APIRoute):
    def get_route_handler(self):
        handle = super().get_route_handler()

        async def route(request):
            try:
                return await handle(request)
            except WorkspaceError as error:
                return JSONResponse(status_code=error.status, content={
                    "error": {"code": error.code, "message": str(error)}})
            except sqlite3.Error:
                return JSONResponse(status_code=503, content={
                    "error": {"code": "storage_error", "message": "个人数据存储暂不可用，请重试"}})

        return route


router = APIRouter(prefix="/api", tags=["personal-workspace"], route_class=WorkspaceRoute)


@asynccontextmanager
async def workspace_lifespan(app, path, ttl):
    repository = WorkspaceRepository(path)
    try:
        app.state.workspace_repository = repository
        app.state.workspace_auth = Authentication(repository, ttl)
        app.state.workspace_login_limiter = CapacityLimiter(2)
        yield
    finally:
        app.state.workspace_auth = None
        repository.close()


def bearer(request: Request):
    scheme, _, token = request.headers.get("Authorization", "").partition(" ")
    if scheme.lower() != "bearer" or not token or len(token) > 128:
        raise unauthorized()
    return token


def current_user(request: Request, token=Depends(bearer)):
    return request.app.state.workspace_auth.authenticate(token)


async def read_credentials(request, invalid):
    # Avoid validation errors that reflect password input back into a response.
    body = bytearray()
    async for chunk in request.stream():
        if len(body) + len(chunk) > 16384:
            raise invalid
        body.extend(chunk)
    try:
        payload = json.loads(body)
        if not isinstance(payload, dict) or set(payload) != {"username", "password"}:
            raise ValueError()
    except (ValueError, RecursionError):
        raise invalid
    return payload["username"], payload["password"]


@router.post("/auth/login")
async def login(request: Request):
    username, password = await read_credentials(request, WorkspaceError(401, "login_failed", "账号或密码错误"))
    return await to_thread.run_sync(request.app.state.workspace_auth.login,
                                    username, password,
                                    limiter=request.app.state.workspace_login_limiter)


@router.post("/auth/register", status_code=201)
async def register(request: Request):
    username, password = await read_credentials(
        request, WorkspaceError(422, "invalid_registration", "注册账号或密码格式无效"))
    return await to_thread.run_sync(request.app.state.workspace_auth.register,
                                    username, password,
                                    limiter=request.app.state.workspace_login_limiter)


@router.post("/auth/logout", status_code=204)
def logout(request: Request, token=Depends(bearer)):
    request.app.state.workspace_auth.logout(token)
    return Response(status_code=204)


class SessionCreate(BaseModel):
    model_config = ConfigDict(extra="forbid")
    id: UUID


class TurnCreate(BaseModel):
    model_config = ConfigDict(extra="forbid")
    id: UUID
    input: str = Field(min_length=1)
    source: Literal["ai", "manual"]
    surface: dict


class FavoriteCreate(BaseModel):
    model_config = ConfigDict(extra="forbid")
    id: UUID
    name: str = ""
    surface: dict


@router.get("/sessions")
def list_sessions(request: Request, q: str = "", user=Depends(current_user)):
    return {"sessions": request.app.state.workspace_repository.list_sessions(user, q)}


@router.post("/sessions")
def create_session(payload: SessionCreate, request: Request, user=Depends(current_user)):
    return request.app.state.workspace_repository.create_session(user, str(payload.id))


@router.get("/sessions/{session_id}")
def session_detail(session_id: UUID, request: Request, user=Depends(current_user)):
    return request.app.state.workspace_repository.session_detail(user, str(session_id))


@router.delete("/sessions/{session_id}", status_code=204)
def delete_session(session_id: UUID, request: Request, user=Depends(current_user)):
    request.app.state.workspace_repository.delete_session(user, str(session_id))
    return Response(status_code=204)


@router.get("/sessions/{session_id}/turns/{turn_id}")
def turn_detail(session_id: UUID, turn_id: UUID, request: Request, user=Depends(current_user)):
    return request.app.state.workspace_repository.turn_detail(user, str(session_id), str(turn_id))


@router.post("/sessions/{session_id}/turns")
def append_turn(session_id: UUID, payload: TurnCreate, request: Request, user=Depends(current_user)):
    if not payload.input.strip() or (payload.source == "manual" and payload.input != "用户手动布局"):
        raise WorkspaceError(422, "invalid_input", "轮次输入与来源不匹配")

    def validate(serialized):
        _, diagnostics = parse_and_validate_surface_document(serialized, request.app.state.effective_catalog)
        if diagnostics:
            raise WorkspaceError(422, "invalid_surface_document", diagnostics[0])

    try:
        return request.app.state.workspace_repository.append_turn(
            user, str(session_id), str(payload.id), payload.input, payload.source, payload.surface, validate)
    except (ValueError, RecursionError):
        raise WorkspaceError(422, "invalid_surface_document", "布局文档无法序列化")


@router.get("/favorites")
def list_favorites(request: Request, q: str = "", user=Depends(current_user)):
    return {"favorites": request.app.state.workspace_repository.list_favorites(user, q)}


@router.post("/favorites")
def create_favorite(payload: FavoriteCreate, request: Request, user=Depends(current_user)):
    def validate(serialized):
        _, diagnostics = parse_and_validate_surface_document(serialized, request.app.state.effective_catalog)
        if diagnostics:
            raise WorkspaceError(422, "invalid_surface_document", diagnostics[0])

    try:
        return request.app.state.workspace_repository.create_favorite(
            user, str(payload.id), payload.name, payload.surface, validate)
    except (ValueError, RecursionError):
        raise WorkspaceError(422, "invalid_surface_document", "布局文档无法序列化")


@router.get("/favorites/{favorite_id}")
def favorite_detail(favorite_id: UUID, request: Request, user=Depends(current_user)):
    return request.app.state.workspace_repository.favorite_detail(user, str(favorite_id))


@router.delete("/favorites/{favorite_id}", status_code=204)
def delete_favorite(favorite_id: UUID, request: Request, user=Depends(current_user)):
    request.app.state.workspace_repository.delete_favorite(user, str(favorite_id))
    return Response(status_code=204)
