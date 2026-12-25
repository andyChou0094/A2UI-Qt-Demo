#!/usr/bin/env python3
"""Initialize a trusted local account interactively, without changing existing accounts."""
import argparse
from getpass import getpass
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from backend.workspace.auth import password_hasher, valid_credentials
from backend.workspace.config import default_workspace_path
from backend.workspace.repository import WorkspaceRepository


def main():
    parser = argparse.ArgumentParser(description="初始化本地工作台账号")
    parser.add_argument("username")
    parser.add_argument("--database", type=Path, default=default_workspace_path())
    args = parser.parse_args()
    password = getpass("密码：")
    if not valid_credentials(args.username, password) or password != getpass("确认密码："):
        parser.error("账号或密码无效，或两次输入不一致")
    repository = WorkspaceRepository(args.database)
    try:
        created = repository.initialize_user(args.username, password_hasher.hash(password))
        print("账号已初始化" if created else "账号已存在，保留原密码")
    finally:
        repository.close()


if __name__ == "__main__":
    main()
