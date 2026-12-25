"""SQLite persistence for accounts and complete workspace snapshots."""

from contextlib import contextmanager
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import sqlite3
from threading import RLock
from uuid import uuid4


class WorkspaceError(Exception):
    def __init__(self, status, code, message):
        super().__init__(message)
        self.status = status
        self.code = code


def now():
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%fZ")


def missing():
    return WorkspaceError(404, "resource_unavailable", "个人记录不存在或不可访问")


def conflict():
    return WorkspaceError(409, "request_conflict", "请求标识已被使用")


def session_data(row):
    return {"id": row["id"], "title": row["title"],
            "createdAt": row["created_at"], "updatedAt": row["updated_at"]}


def turn_data(row, detail=False):
    result = {"id": row["id"], "sequence": row["sequence"], "input": row["input"],
              "source": row["source"], "createdAt": row["created_at"]}
    if detail:
        try:
            result["surface"] = json.loads(row["surface_json"])
        except (ValueError, RecursionError):
            raise WorkspaceError(422, "invalid_surface_document", "历史布局文档无法读取")
    return result


MAX_FAVORITE_NAME_LENGTH = 80


def favorite_data(row, detail=False):
    result = {"id": row["id"], "name": row["name"], "createdAt": row["created_at"]}
    if detail:
        try:
            result["surface"] = json.loads(row["surface_json"])
        except (ValueError, RecursionError):
            raise WorkspaceError(422, "invalid_surface_document", "收藏布局文档无法读取")
    return result


def favorite_name(name):
    if not isinstance(name, str):
        raise WorkspaceError(422, "invalid_name", "收藏名称格式无效")
    value = name.strip()
    if not value:
        return "收藏 " + datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    if len(value) > MAX_FAVORITE_NAME_LENGTH or any(
            ord(character) < 32 or ord(character) == 127 for character in value):
        raise WorkspaceError(422, "invalid_name", "收藏名称需为 1–80 个字符且不能包含换行或控制字符")
    return value


class WorkspaceRepository:
    def __init__(self, path):
        if str(path) != ":memory:":
            Path(path).parent.mkdir(parents=True, exist_ok=True, mode=0o700)
            try:
                descriptor = os.open(str(path), os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
            except FileExistsError:
                pass
            else:
                os.close(descriptor)
        self._lock = RLock()
        self._db = sqlite3.connect(str(path), check_same_thread=False, isolation_level=None)
        self._db.row_factory = sqlite3.Row
        try:
            self._db.execute("PRAGMA foreign_keys = ON")
            self._db.executescript("""
                BEGIN IMMEDIATE;
                CREATE TABLE IF NOT EXISTS users (
                    id TEXT PRIMARY KEY, username TEXT NOT NULL UNIQUE,
                    password_hash TEXT NOT NULL, created_at TEXT NOT NULL
                );
                CREATE TABLE IF NOT EXISTS sessions (
                    id TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                    title TEXT NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
                );
                CREATE INDEX IF NOT EXISTS sessions_by_user ON sessions(user_id, updated_at DESC, id);
                CREATE TABLE IF NOT EXISTS turns (
                    id TEXT PRIMARY KEY, session_id TEXT NOT NULL REFERENCES sessions(id) ON DELETE CASCADE,
                    sequence INTEGER NOT NULL, input TEXT NOT NULL,
                    source TEXT NOT NULL CHECK(source IN ('ai', 'manual')),
                    surface_json TEXT NOT NULL, created_at TEXT NOT NULL,
                    UNIQUE(session_id, sequence)
                );
                CREATE TABLE IF NOT EXISTS favorites (
                    id TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                    name TEXT NOT NULL, surface_json TEXT NOT NULL, created_at TEXT NOT NULL
                );
                CREATE INDEX IF NOT EXISTS favorites_by_user ON favorites(user_id, created_at DESC, id);
                COMMIT;
            """)
        except Exception:
            self._db.close()
            raise

    def close(self):
        with self._lock:
            self._db.close()

    @contextmanager
    def transaction(self, write=False):
        with self._lock:
            self._db.execute("BEGIN IMMEDIATE" if write else "BEGIN")
            try:
                yield self._db
                self._db.commit()
            except BaseException:
                self._db.rollback()
                raise

    def initialize_user(self, username, password_hash):
        with self.transaction(write=True) as db:
            if db.execute("SELECT 1 FROM users WHERE username = ?", (username,)).fetchone():
                return False
            db.execute("INSERT INTO users VALUES (?, ?, ?, ?)",
                       (str(uuid4()), username, password_hash, now()))
            return True

    def user(self, username):
        with self.transaction() as db:
            return db.execute("SELECT * FROM users WHERE username = ?", (username,)).fetchone()

    @staticmethod
    def owned_session(db, user, session):
        row = db.execute("SELECT * FROM sessions WHERE id = ? AND user_id = ?", (session, user)).fetchone()
        if row is None:
            raise missing()
        return row

    def create_session(self, user, session):
        with self.transaction(write=True) as db:
            existing = db.execute("SELECT * FROM sessions WHERE id = ?", (session,)).fetchone()
            if existing:
                if existing["user_id"] != user:
                    raise missing()
                return session_data(existing)
            timestamp = now()
            title = "会话 " + datetime.now().strftime("%Y-%m-%d %H:%M:%S") + " · " + session[:4]
            db.execute("INSERT INTO sessions VALUES (?, ?, ?, ?, ?)",
                       (session, user, title, timestamp, timestamp))
            return session_data(self.owned_session(db, user, session))

    def list_sessions(self, user, query):
        with self.transaction() as db:
            rows = db.execute("SELECT * FROM sessions WHERE user_id = ? AND instr(title, ?) > 0 "
                              "ORDER BY updated_at DESC, id", (user, query)).fetchall()
            return [session_data(row) for row in rows]

    def session_detail(self, user, session):
        with self.transaction() as db:
            result = session_data(self.owned_session(db, user, session))
            result["turns"] = [turn_data(row) for row in db.execute(
                "SELECT * FROM turns WHERE session_id = ? ORDER BY sequence", (session,))]
            return result

    def turn_detail(self, user, session, turn):
        with self.transaction() as db:
            self.owned_session(db, user, session)
            row = db.execute("SELECT * FROM turns WHERE session_id = ? AND id = ?", (session, turn)).fetchone()
            if not row:
                raise missing()
            return turn_data(row, detail=True)

    def delete_session(self, user, session):
        with self.transaction(write=True) as db:
            if not db.execute("DELETE FROM sessions WHERE id = ? AND user_id = ?", (session, user)).rowcount:
                raise missing()

    def append_turn(self, user, session, turn, text, source, surface, validate):
        serialized = json.dumps(surface, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)
        with self.transaction(write=True) as db:
            self.owned_session(db, user, session)
            existing = db.execute("SELECT * FROM turns WHERE id = ?", (turn,)).fetchone()
            if existing:
                if (existing["session_id"], existing["input"], existing["source"], existing["surface_json"]) != (session, text, source, serialized):
                    raise conflict()
                return turn_data(existing)
            validate(serialized.encode("utf-8"))
            sequence = db.execute("SELECT COALESCE(MAX(sequence), 0) + 1 FROM turns WHERE session_id = ?",
                                  (session,)).fetchone()[0]
            timestamp = now()
            db.execute("INSERT INTO turns VALUES (?, ?, ?, ?, ?, ?, ?)",
                       (turn, session, sequence, text, source, serialized, timestamp))
            db.execute("UPDATE sessions SET updated_at = ? WHERE id = ?", (timestamp, session))
            return turn_data(db.execute("SELECT * FROM turns WHERE id = ?", (turn,)).fetchone())

    def create_favorite(self, user, favorite, name, surface, validate):
        serialized = json.dumps(surface, ensure_ascii=False, sort_keys=True, separators=(",", ":"), allow_nan=False)
        with self.transaction(write=True) as db:
            existing = db.execute("SELECT * FROM favorites WHERE id = ?", (favorite,)).fetchone()
            if existing and existing["user_id"] != user:
                raise missing()
            normalized = favorite_name(name)
            supplied = bool(name.strip())
            if existing:
                if existing["surface_json"] != serialized:
                    raise conflict()
                if supplied and normalized != existing["name"]:
                    raise conflict()
                return favorite_data(existing)
            validate(serialized.encode("utf-8"))
            db.execute("INSERT INTO favorites VALUES (?, ?, ?, ?, ?)",
                       (favorite, user, normalized, serialized, now()))
            return favorite_data(db.execute("SELECT * FROM favorites WHERE id = ?", (favorite,)).fetchone())

    def list_favorites(self, user, query):
        with self.transaction() as db:
            rows = db.execute("SELECT * FROM favorites WHERE user_id = ? AND instr(name, ?) > 0 "
                              "ORDER BY created_at DESC, id", (user, query)).fetchall()
            return [favorite_data(row) for row in rows]

    def favorite_detail(self, user, favorite):
        with self.transaction() as db:
            row = db.execute("SELECT * FROM favorites WHERE id = ? AND user_id = ?",
                             (favorite, user)).fetchone()
            if row is None:
                raise missing()
            return favorite_data(row, detail=True)

    def delete_favorite(self, user, favorite):
        with self.transaction(write=True) as db:
            if not db.execute("DELETE FROM favorites WHERE id = ? AND user_id = ?",
                              (favorite, user)).rowcount:
                raise missing()
