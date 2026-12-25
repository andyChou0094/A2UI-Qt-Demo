from pathlib import Path
from tempfile import TemporaryDirectory
from concurrent.futures import ThreadPoolExecutor
from uuid import uuid4
import sqlite3
import unittest

from backend.workspace.repository import WorkspaceError, WorkspaceRepository


class WorkspaceRepositoryTest(unittest.TestCase):
    def test_concurrent_connections_allocate_unique_sequences(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "workspace.sqlite3"
            first = WorkspaceRepository(path)
            second = WorkspaceRepository(path)
            try:
                first.initialize_user("test", "hash")
                user = first.user("test")["id"]
                session = str(uuid4())
                first.create_session(user, session)
                with ThreadPoolExecutor(max_workers=2) as executor:
                    values = list(executor.map(
                        lambda repository: repository.append_turn(user, session, str(uuid4()), "input",
                                                                 "ai", {}, lambda _: None),
                        [first, second]))
                self.assertEqual(sorted(value["sequence"] for value in values), [1, 2])
                second.delete_session(user, session)
                with first.transaction() as db:
                    self.assertEqual(db.execute("SELECT count(*) FROM turns").fetchone()[0], 0)
            finally:
                first.close()
                second.close()

    def test_existing_database_gains_favorites_and_keeps_data(self):
        with TemporaryDirectory() as directory:
            path = Path(directory) / "workspace.sqlite3"
            db = sqlite3.connect(str(path))
            try:
                db.executescript("""
                    CREATE TABLE users (
                        id TEXT PRIMARY KEY, username TEXT NOT NULL UNIQUE,
                        password_hash TEXT NOT NULL, created_at TEXT NOT NULL
                    );
                    CREATE TABLE sessions (
                        id TEXT PRIMARY KEY, user_id TEXT NOT NULL REFERENCES users(id) ON DELETE CASCADE,
                        title TEXT NOT NULL, created_at TEXT NOT NULL, updated_at TEXT NOT NULL
                    );
                    INSERT INTO users VALUES ('user-1', 'alice', 'hash', '2026-01-01T00:00:00.000000Z');
                    INSERT INTO sessions VALUES ('session-1', 'user-1', '旧会话',
                        '2026-01-01T00:00:00.000000Z', '2026-01-01T00:00:00.000000Z');
                """)
                db.commit()
            finally:
                db.close()
            repository = WorkspaceRepository(path)
            try:
                with repository.transaction() as db:
                    columns = [row["name"] for row in db.execute("PRAGMA table_info(favorites)")]
                    indexes = [row["name"] for row in db.execute("PRAGMA index_list(favorites)")]
                self.assertEqual(columns, ["id", "user_id", "name", "surface_json", "created_at"])
                self.assertIn("favorites_by_user", indexes)
                self.assertEqual(repository.user("alice")["id"], "user-1")
                self.assertEqual(repository.list_sessions("user-1", ""), [{
                    "id": "session-1", "title": "旧会话",
                    "createdAt": "2026-01-01T00:00:00.000000Z",
                    "updatedAt": "2026-01-01T00:00:00.000000Z"}])
                favorite = repository.create_favorite(
                    "user-1", "favorite-1", "旧库收藏", {"nodes": []}, lambda _: None)
                self.assertEqual(favorite["name"], "旧库收藏")
                self.assertEqual(repository.favorite_detail("user-1", "favorite-1")["surface"], {"nodes": []})
            finally:
                repository.close()

    def test_favorite_isolation_query_order_and_delete(self):
        with TemporaryDirectory() as directory:
            repository = WorkspaceRepository(Path(directory) / "workspace.sqlite3")
            try:
                self.assertTrue(repository.initialize_user("alice", "hash"))
                self.assertTrue(repository.initialize_user("bob", "hash"))
                alice = repository.user("alice")["id"]
                bob = repository.user("bob")["id"]
                surface = {"version": "0.1", "nodes": []}
                validate = lambda _: None
                for favorite, name in (("favorite-a", "客厅温湿度"), ("favorite-b", "卧室温湿度"),
                                       ("favorite-c", "历史布局")):
                    repository.create_favorite(alice, favorite, name, surface, validate)
                with repository.transaction(write=True) as db:
                    db.execute("UPDATE favorites SET created_at = '2026-01-01T00:00:00.000000Z' "
                               "WHERE id = 'favorite-a'")
                    db.execute("UPDATE favorites SET created_at = '2026-02-01T00:00:00.000000Z' "
                               "WHERE id = 'favorite-b'")
                    db.execute("UPDATE favorites SET created_at = '2026-03-01T00:00:00.000000Z' "
                               "WHERE id = 'favorite-c'")
                self.assertEqual([item["id"] for item in repository.list_favorites(alice, "")],
                                 ["favorite-c", "favorite-b", "favorite-a"])
                self.assertEqual([item["id"] for item in repository.list_favorites(alice, "温湿度")],
                                 ["favorite-b", "favorite-a"])
                self.assertEqual([item["id"] for item in repository.list_favorites(alice, "客厅")],
                                 ["favorite-a"])
                self.assertEqual(repository.list_favorites(alice, "不存在"), [])
                self.assertEqual(repository.list_favorites(bob, ""), [])
                repository.create_favorite(bob, "favorite-bob", "客厅温湿度", surface, validate)
                self.assertEqual([item["id"] for item in repository.list_favorites(bob, "")],
                                 ["favorite-bob"])
                self.assertEqual([item["id"] for item in repository.list_favorites(alice, "")],
                                 ["favorite-c", "favorite-b", "favorite-a"])
                for operation in (lambda: repository.favorite_detail(bob, "favorite-a"),
                                  lambda: repository.delete_favorite(bob, "favorite-a")):
                    with self.assertRaises(WorkspaceError) as raised:
                        operation()
                    self.assertEqual((raised.exception.status, raised.exception.code),
                                     (404, "resource_unavailable"))
                self.assertEqual(repository.favorite_detail(alice, "favorite-a")["name"], "客厅温湿度")
                repository.delete_favorite(alice, "favorite-a")
                self.assertEqual([item["id"] for item in repository.list_favorites(alice, "")],
                                 ["favorite-c", "favorite-b"])
                with self.assertRaises(WorkspaceError) as raised:
                    repository.favorite_detail(alice, "favorite-a")
                self.assertEqual(raised.exception.status, 404)
                with self.assertRaises(WorkspaceError) as raised:
                    repository.delete_favorite(alice, "favorite-a")
                self.assertEqual(raised.exception.status, 404)
            finally:
                repository.close()

    def test_favorite_idempotency_conflict_and_foreign_id(self):
        with TemporaryDirectory() as directory:
            repository = WorkspaceRepository(Path(directory) / "workspace.sqlite3")
            try:
                self.assertTrue(repository.initialize_user("alice", "hash"))
                self.assertTrue(repository.initialize_user("bob", "hash"))
                alice = repository.user("alice")["id"]
                bob = repository.user("bob")["id"]
                surface = {"version": "0.1", "nodes": []}
                changed = {"version": "0.1", "nodes": [{"id": "root", "type": "NotePad"}]}
                validate = lambda _: None
                first = repository.create_favorite(alice, "favorite-1", "布局", surface, validate)
                self.assertEqual(
                    repository.create_favorite(alice, "favorite-1", " 布局 ", surface, validate), first)
                self.assertEqual(
                    repository.create_favorite(alice, "favorite-1", "", surface, validate), first)
                for name, value in (("另一个名称", surface), ("布局", changed)):
                    with self.assertRaises(WorkspaceError) as raised:
                        repository.create_favorite(alice, "favorite-1", name, value, validate)
                    self.assertEqual((raised.exception.status, raised.exception.code),
                                     (409, "request_conflict"))
                with self.assertRaises(WorkspaceError) as raised:
                    repository.create_favorite(alice, "favorite-1", "x" * 81, surface, validate)
                self.assertEqual((raised.exception.status, raised.exception.code),
                                 (422, "invalid_name"))
                with self.assertRaises(WorkspaceError) as raised:
                    repository.create_favorite(bob, "favorite-1", "布局", surface, validate)
                self.assertEqual((raised.exception.status, raised.exception.code),
                                 (404, "resource_unavailable"))
                self.assertEqual(repository.favorite_detail(alice, "favorite-1")["surface"], surface)
                with repository.transaction() as db:
                    self.assertEqual(db.execute("SELECT count(*) FROM favorites").fetchone()[0], 1)
            finally:
                repository.close()

    def test_favorite_names_default_validation_and_failed_write(self):
        with TemporaryDirectory() as directory:
            repository = WorkspaceRepository(Path(directory) / "workspace.sqlite3")
            try:
                self.assertTrue(repository.initialize_user("alice", "hash"))
                alice = repository.user("alice")["id"]
                surface = {"version": "0.1", "nodes": []}
                validate = lambda _: None
                default = repository.create_favorite(alice, "favorite-1", "   ", surface, validate)
                self.assertRegex(default["name"], r"^收藏 \d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}$")
                custom = repository.create_favorite(alice, "favorite-2", "  客厅  ", surface, validate)
                self.assertEqual(custom["name"], "客厅")
                longest = repository.create_favorite(alice, "favorite-3", "x" * 80, surface, validate)
                self.assertEqual(longest["name"], "x" * 80)
                for name in ("x" * 81, "第一行\n第二行", "bad\tname", "bad\x7fname", None):
                    with self.assertRaises(WorkspaceError) as raised:
                        repository.create_favorite(alice, str(uuid4()), name, surface, validate)
                    self.assertEqual((raised.exception.status, raised.exception.code),
                                     (422, "invalid_name"))
                self.assertEqual(len(repository.list_favorites(alice, "")), 3)

                def reject(_):
                    raise WorkspaceError(422, "invalid_surface_document", "布局文档无效")

                with self.assertRaises(WorkspaceError) as raised:
                    repository.create_favorite(alice, str(uuid4()), "坏布局", surface, reject)
                self.assertEqual(raised.exception.status, 422)
                self.assertEqual(len(repository.list_favorites(alice, "")), 3)
            finally:
                repository.close()
