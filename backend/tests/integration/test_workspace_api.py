from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tempfile import TemporaryDirectory
import time
import unittest
from uuid import uuid4

try:
    from fastapi.testclient import TestClient
    from backend.demo_app import create_demo_app
    from backend.workspace.auth import password_hasher
except ImportError:
    TestClient = None
from backend.workspace.repository import WorkspaceRepository


def identifier():
    return str(uuid4())


@unittest.skipUnless(TestClient, "FastAPI and Argon2 runtime unavailable")
class WorkspaceApiTest(unittest.TestCase):
    def setUp(self):
        self.directory = TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.path = Path(self.directory.name) / "workspace.sqlite3"
        repository = WorkspaceRepository(self.path)
        self.password = identifier()
        try:
            self.assertTrue(repository.initialize_user("alice", password_hasher.hash(self.password)))
            self.assertFalse(repository.initialize_user("alice", password_hasher.hash(identifier())))
            self.assertTrue(repository.initialize_user("bob", password_hasher.hash(self.password)))
            self.assertNotEqual(repository.user("alice")["password_hash"], repository.user("bob")["password_hash"])
        finally:
            repository.close()
        self.app = self.make_app()
        self.client = TestClient(self.app)
        self.client.__enter__()
        self.addCleanup(self.client.__exit__, None, None, None)
        self.alice = self.login("alice")
        self.bob = self.login("bob")
        self.surface = self.client.get("/surface/default").json()["surface"]

    def make_app(self, ttl=28800):
        return create_demo_app(database_path=Path(self.directory.name) / "calculation.sqlite3",
                               workspace_database_path=self.path, workspace_token_ttl=ttl)

    def login(self, name, client=None):
        response = (client or self.client).post("/api/auth/login", json={"username": name, "password": self.password})
        self.assertEqual(response.status_code, 200)
        return {"Authorization": "Bearer " + response.json()["token"]}

    def create_session(self, headers=None):
        session = identifier()
        response = self.client.post("/api/sessions", json={"id": session}, headers=headers or self.alice)
        self.assertEqual(response.status_code, 200)
        return "/api/sessions/" + session

    def turn(self, **changes):
        payload = dict(id=identifier(), input="用户手动布局", source="manual", surface=self.surface)
        payload.update(changes)
        return payload

    def favorite(self, **changes):
        payload = dict(id=identifier(), name="我的布局", surface=self.surface)
        payload.update(changes)
        return payload

    def register(self, username):
        response = self.client.post("/api/auth/register",
                                    json={"username": username, "password": self.password})
        self.assertEqual(response.status_code, 201)
        return response

    def test_auth_and_isolation(self):
        wrong = self.client.post("/api/auth/login", json={"username": "alice", "password": "wrong"})
        unknown = self.client.post("/api/auth/login", json={"username": "unknown", "password": "wrong"})
        self.assertEqual(wrong.status_code, 401)
        self.assertEqual(wrong.json(), unknown.json())
        malformed = self.client.post("/api/auth/login", json={"username": "alice", "password": ["private"]})
        self.assertEqual(malformed.json(), wrong.json())
        self.assertNotIn("private", malformed.text)
        for team in ({}, {"Authorization": "Bearer forged"}):
            self.assertEqual(self.client.get("/api/sessions", headers=team).status_code, 401)
        url = self.create_session()
        self.assertEqual(self.client.post("/api/sessions", json={"id": url.split("/")[-1]}, headers=self.alice).status_code, 200)
        self.assertEqual(len(self.client.get("/api/sessions", headers=self.alice).json()["sessions"]), 1)
        self.assertEqual(self.client.get("/api/sessions?q=missing", headers=self.alice).json()["sessions"], [])
        self.assertEqual(self.client.get("/api/sessions", headers=self.bob).json()["sessions"], [])
        turn = self.turn()
        self.assertEqual(self.client.post(url + "/turns", json=turn, headers=self.alice).status_code, 200)
        for method, path in (("GET", url), ("GET", url + "/turns/" + turn["id"]), ("DELETE", url)):
            self.assertEqual(self.client.request(method, path, headers=self.bob).status_code, 404)
        self.assertEqual(self.client.post(url + "/turns", json=self.turn(), headers=self.bob).status_code, 404)
        self.assertEqual(self.client.post("/api/sessions", json={"id": identifier(), "user_id": "bob"}, headers=self.alice).status_code, 422)
        second = self.login("alice")
        self.assertEqual(self.client.post("/api/auth/logout", headers=self.alice).status_code, 204)
        self.assertEqual(self.client.get("/api/sessions", headers=self.alice).status_code, 401)
        self.assertEqual(self.client.get(url, headers=second).status_code, 200)
        self.assertEqual(self.client.get("/api/sessions", headers=self.bob).status_code, 200)

    def test_self_registration_and_relogin(self):
        for payload in ({"username": "", "password": self.password},
                        {"username": "new-user", "password": "short"},
                        {"username": " new-user", "password": self.password},
                        {"username": "new-user", "password": ["do-not-reflect"]}):
            response = self.client.post("/api/auth/register", json=payload)
            self.assertEqual(response.status_code, 422)
            self.assertNotIn("do-not-reflect", response.text)
        original = self.create_session()
        candidate = {"username": "new-user", "password": self.password}
        with ThreadPoolExecutor(max_workers=2) as executor:
            results = list(executor.map(lambda _: self.client.post("/api/auth/register", json=candidate), range(2)))
        self.assertEqual(sorted(response.status_code for response in results), [201, 409])
        registered = next(response.json() for response in results if response.status_code == 201)
        headers = {"Authorization": "Bearer " + registered["token"]}
        self.assertEqual(registered["user"]["username"], "new-user")
        self.assertEqual(self.client.get("/api/sessions", headers=headers).json()["sessions"], [])
        self.assertEqual(self.client.get(original, headers=headers).status_code, 404)
        session = self.create_session(headers)
        duplicate = self.client.post("/api/auth/register",
                                     json={"username": "new-user", "password": identifier()})
        self.assertEqual(duplicate.status_code, 409)
        self.assertEqual(duplicate.json()["error"]["code"], "account_exists")
        self.assertEqual(self.client.post("/api/auth/logout", headers=headers).status_code, 204)
        with TestClient(self.make_app()) as restarted:
            credentials = self.login("new-user", restarted)
            self.assertEqual(restarted.get(session, headers=credentials).status_code, 200)
            self.assertEqual(restarted.get(original, headers=credentials).status_code, 404)
        row = self.app.state.workspace_repository.user("new-user")
        self.assertTrue(password_hasher.verify(row["password_hash"], self.password))
        self.assertNotEqual(row["password_hash"], self.password)

    def test_append_concurrent_retry_delete_and_reopen(self):
        url = self.create_session()
        payloads = [self.turn() for _ in range(8)]
        with ThreadPoolExecutor(max_workers=8) as executor:
            results = list(executor.map(lambda payload: self.client.post(url + "/turns", json=payload, headers=self.alice),
                                        payloads + [payloads[0]] * 3))
        self.assertTrue(all(response.status_code == 200 for response in results))
        turns = self.client.get(url, headers=self.alice).json()["turns"]
        self.assertEqual([turn["sequence"] for turn in turns], list(range(1, 9)))
        self.assertEqual(self.client.post(url + "/turns", json=dict(payloads[0], input="另一条", source="ai"),
                                          headers=self.alice).status_code, 409)
        self.assertEqual(self.client.get(url + "/turns/" + payloads[0]["id"], headers=self.alice).json()["surface"], self.surface)
        with TestClient(self.make_app()) as restarted:
            self.assertEqual(restarted.get(url, headers=self.alice).status_code, 401)
            credentials = self.login("alice", restarted)
            self.assertEqual(restarted.get(url, headers=credentials).json()["turns"], turns)
        with ThreadPoolExecutor(max_workers=2) as executor:
            delete = executor.submit(self.client.delete, url, headers=self.alice)
            append = executor.submit(self.client.post, url + "/turns", json=self.turn(), headers=self.alice)
            self.assertEqual(delete.result().status_code, 204)
            self.assertIn(append.result().status_code, (200, 404))
        self.assertEqual(self.client.post(url + "/turns", json=self.turn(), headers=self.alice).status_code, 404)
        self.assertEqual(self.client.get(url, headers=self.alice).status_code, 404)

    def test_invalid_and_storage_failure(self):
        url = self.create_session()
        for turn in (self.turn(surface={}), self.turn(surface={"x": "x" * 65536}),
                     self.turn(input="错误来源"), self.turn(input=" ", source="ai")):
            self.assertEqual(self.client.post(url + "/turns", json=turn, headers=self.alice).status_code, 422)
        repository = self.app.state.workspace_repository
        with repository.transaction(write=True) as db:
            db.execute("CREATE TRIGGER fail_turn BEFORE UPDATE ON sessions BEGIN SELECT RAISE(ABORT, 'failure'); END;")
        self.assertEqual(self.client.post(url + "/turns", json=self.turn(), headers=self.alice).status_code, 503)
        self.assertEqual(self.client.get(url, headers=self.alice).json()["turns"], [])
        with repository.transaction(write=True) as db:
            db.execute("DROP TRIGGER fail_turn")
        self.assertEqual(self.client.post(url + "/turns", json=self.turn(), headers=self.alice).status_code, 200)

    def test_favorite_registration_isolation_and_management(self):
        alice_name = "favorite-a-" + identifier()
        bob_name = "favorite-b-" + identifier()
        self.register(alice_name)
        self.register(bob_name)
        alice = self.login(alice_name)
        bob = self.login(bob_name)
        alice_favorite = self.favorite(name="共享布局")
        bob_favorite = self.favorite(name="共享布局")
        first = self.client.post("/api/favorites", json=alice_favorite, headers=alice)
        self.assertEqual(first.status_code, 200)
        self.assertEqual(set(first.json()), {"id", "name", "createdAt"})
        self.assertEqual(first.json()["name"], "共享布局")
        self.assertEqual(self.client.post("/api/favorites", json=bob_favorite, headers=bob).status_code, 200)
        self.assertEqual(self.client.post("/api/favorites", json=alice_favorite, headers=alice).json(),
                         first.json())
        self.assertEqual(self.client.post("/api/favorites", json=dict(alice_favorite, name="另一个名称"),
                                          headers=alice).status_code, 409)
        self.assertEqual(self.client.post("/api/favorites", json=alice_favorite, headers=bob).status_code, 404)
        search = self.client.get("/api/favorites", params={"q": "共享"}, headers=alice).json()["favorites"]
        self.assertEqual([item["id"] for item in search], [alice_favorite["id"]])
        self.assertEqual(set(search[0]), {"id", "name", "createdAt"})
        bob_search = self.client.get("/api/favorites", params={"q": "共享"}, headers=bob).json()["favorites"]
        self.assertEqual([item["id"] for item in bob_search], [bob_favorite["id"]])
        detail = self.client.get("/api/favorites/" + alice_favorite["id"], headers=alice)
        self.assertEqual(detail.status_code, 200)
        self.assertEqual(detail.json()["surface"], self.surface)
        self.assertEqual(set(detail.json()), {"id", "name", "createdAt", "surface"})
        self.assertEqual(self.client.get("/api/favorites/" + alice_favorite["id"], headers=bob).status_code, 404)
        self.assertEqual(self.client.delete("/api/favorites/" + alice_favorite["id"], headers=bob).status_code, 404)
        second = self.favorite(name="另一个布局")
        self.assertEqual(self.client.post("/api/favorites", json=second, headers=alice).status_code, 200)
        self.assertEqual(self.client.delete("/api/favorites/" + alice_favorite["id"], headers=alice).status_code, 204)
        remaining = self.client.get("/api/favorites", headers=alice).json()["favorites"]
        self.assertEqual([item["id"] for item in remaining], [second["id"]])
        self.assertEqual(self.client.get("/api/favorites/" + alice_favorite["id"], headers=alice).status_code, 404)
        self.assertEqual(self.client.delete("/api/favorites/" + alice_favorite["id"], headers=alice).status_code, 404)
        bob_list = self.client.get("/api/favorites", headers=bob).json()["favorites"]
        self.assertEqual([item["id"] for item in bob_list], [bob_favorite["id"]])
        self.assertEqual(self.client.get("/api/favorites/" + bob_favorite["id"], headers=bob).status_code, 200)

    def test_favorite_names_invalid_documents_and_restart(self):
        response = self.client.post("/api/favorites", json=self.favorite(name=""), headers=self.alice)
        self.assertEqual(response.status_code, 200)
        self.assertRegex(response.json()["name"], r"^收藏 \d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2}$")
        omitted = self.favorite()
        del omitted["name"]
        response = self.client.post("/api/favorites", json=omitted, headers=self.alice)
        self.assertEqual(response.status_code, 200)
        self.assertRegex(response.json()["name"], r"^收藏 ")
        custom = self.favorite(name="  客厅布局  ")
        response = self.client.post("/api/favorites", json=custom, headers=self.alice)
        self.assertEqual(response.status_code, 200)
        self.assertEqual(response.json()["name"], "客厅布局")
        for name in ("x" * 81, "第一行\n第二行"):
            invalid = self.favorite(name=name)
            response = self.client.post("/api/favorites", json=invalid, headers=self.alice)
            self.assertEqual(response.status_code, 422)
            self.assertEqual(response.json()["error"]["code"], "invalid_name")
        invalid_surface = self.favorite(surface={})
        response = self.client.post("/api/favorites", json=invalid_surface, headers=self.alice)
        self.assertEqual(response.status_code, 422)
        self.assertEqual(response.json()["error"]["code"], "invalid_surface_document")
        extra = self.favorite(user_id="someone-else")
        self.assertEqual(self.client.post("/api/favorites", json=extra, headers=self.alice).status_code, 422)
        found = self.client.get("/api/favorites", params={"q": "客厅"}, headers=self.alice).json()["favorites"]
        self.assertEqual([item["id"] for item in found], [custom["id"]])
        self.assertEqual(self.client.get("/api/favorites", params={"q": "不存在"},
                                         headers=self.alice).json()["favorites"], [])
        self.assertEqual(self.client.get("/api/favorites", headers=self.bob).json()["favorites"], [])
        before = self.client.get("/api/favorites", headers=self.alice).json()["favorites"]
        self.assertEqual(len(before), 3)
        with TestClient(self.make_app()) as restarted:
            credentials = self.login("alice", restarted)
            self.assertEqual(restarted.get("/api/favorites", headers=credentials).json()["favorites"],
                             before)
            detail = restarted.get("/api/favorites/" + custom["id"], headers=credentials)
            self.assertEqual(detail.status_code, 200)
            self.assertEqual(detail.json()["surface"], self.surface)

    def test_favorite_storage_failure_leaves_no_record(self):
        payload = self.favorite(name="失败重试")
        repository = self.app.state.workspace_repository
        with repository.transaction(write=True) as db:
            db.execute("CREATE TRIGGER fail_favorite BEFORE INSERT ON favorites "
                       "BEGIN SELECT RAISE(ABORT, 'failure'); END;")
        self.assertEqual(self.client.post("/api/favorites", json=payload, headers=self.alice).status_code, 503)
        self.assertEqual(self.client.get("/api/favorites", headers=self.alice).json()["favorites"], [])
        self.assertEqual(self.client.get("/api/favorites/" + payload["id"], headers=self.alice).status_code, 404)
        with repository.transaction(write=True) as db:
            db.execute("DROP TRIGGER fail_favorite")
        self.assertEqual(self.client.post("/api/favorites", json=payload, headers=self.alice).status_code, 200)
        self.assertEqual(self.client.get("/api/favorites", headers=self.alice).json()["favorites"][0]["id"],
                         payload["id"])

    def test_expiry(self):
        with TestClient(self.make_app(ttl=1)) as client:
            headers = self.login("alice", client)
            self.assertEqual(client.get("/api/sessions", headers=headers).status_code, 200)
            time.sleep(1.1)
            self.assertEqual(client.get("/api/sessions", headers=headers).status_code, 401)
