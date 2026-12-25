"""Password verification and process-local, revocable login credentials."""

from datetime import datetime, timezone
from hashlib import sha256
import secrets
from threading import RLock
import time

from argon2 import PasswordHasher, Type
from argon2.exceptions import VerificationError

from .repository import WorkspaceError

# Argon2id, with 19 MiB memory, two iterations and one lane.
password_hasher = PasswordHasher(time_cost=2, memory_cost=19456, parallelism=1, type=Type.ID)


def valid_credentials(username, password):
    if not (isinstance(username, str) and 0 < len(username) <= 128 and username == username.strip()
            and isinstance(password, str) and 0 < len(password) <= 1024):
        return False
    try:
        username.encode("utf-8")
        password.encode("utf-8")
    except UnicodeError:
        return False
    return True


def unauthorized():
    return WorkspaceError(401, "authentication_required", "登录凭证无效或已过期，请重新登录")


class Authentication:
    def __init__(self, repository, ttl_seconds):
        self.repository = repository
        self.ttl_seconds = ttl_seconds
        self._dummy = password_hasher.hash(secrets.token_urlsafe(32))
        self._tokens = {}
        self._lock = RLock()

    def login(self, username, password):
        if not valid_credentials(username, password):
            raise WorkspaceError(401, "login_failed", "账号或密码错误")
        row = self.repository.user(username)
        try:
            verified = password_hasher.verify(row["password_hash"] if row else self._dummy, password)
        except (VerificationError, UnicodeError):
            verified = False
        if not row or not verified:
            raise WorkspaceError(401, "login_failed", "账号或密码错误")
        return self._issue(row)

    def register(self, username, password):
        if not valid_credentials(username, password) or len(password) < 8:
            raise WorkspaceError(422, "invalid_registration", "账号不能为空且不能有首尾空格，密码至少需要 8 个字符")
        if not self.repository.initialize_user(username, password_hasher.hash(password)):
            raise WorkspaceError(409, "account_exists", "账号已存在，请登录或换一个账号")
        return self._issue(self.repository.user(username))

    def _issue(self, row):
        token = secrets.token_urlsafe(32)
        expiry = time.time() + self.ttl_seconds
        user = {"id": row["id"], "username": row["username"]}
        with self._lock:
            self._prune()
            self._tokens[self.digest(token)] = (user, expiry)
        return {"token": token, "expiresAt": datetime.fromtimestamp(expiry, timezone.utc).isoformat(timespec="milliseconds"), "user": user}

    @staticmethod
    def digest(token):
        return sha256(token.encode("utf-8")).digest()

    def _prune(self):
        current = time.time()
        for key, (_, expiry) in list(self._tokens.items()):
            if expiry <= current:
                del self._tokens[key]

    def authenticate(self, token):
        with self._lock:
            self._prune()
            value = self._tokens.get(self.digest(token))
            if value is None:
                raise unauthorized()
            return value[0]["id"]

    def logout(self, token):
        with self._lock:
            self.authenticate(token)
            del self._tokens[self.digest(token)]
