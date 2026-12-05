import os

from src.gui import f1tv_login_dialog


def test_login_worker_passes_credentials_without_os_environ(monkeypatch):
    seen = {}

    class FakeTokenManager:
        def get(self, force_renew=False, auth_func=None):
            seen["force_renew"] = force_renew
            seen["env_username_during_auth"] = os.environ.get("F1_USERNAME")
            seen["env_password_during_auth"] = os.environ.get("F1_PASSWORD")
            return auth_func()

    class FakeAccount:
        token_manager = FakeTokenManager()

    def fake_direct_login(username, password):
        seen["username"] = username
        seen["password"] = password
        seen["env_username_in_login"] = os.environ.get("F1_USERNAME")
        seen["env_password_in_login"] = os.environ.get("F1_PASSWORD")
        return object()

    monkeypatch.delenv("F1_USERNAME", raising=False)
    monkeypatch.delenv("F1_PASSWORD", raising=False)
    monkeypatch.setattr(f1tv_login_dialog, "_f1account", lambda: FakeAccount())
    monkeypatch.setattr(f1tv_login_dialog, "_f1login", lambda: fake_direct_login)

    worker = f1tv_login_dialog.LoginWorker("driver@example.com", "super-secret")
    outcomes = []
    worker.success.connect(lambda: outcomes.append("success"))
    worker.failure.connect(lambda msg: outcomes.append(("failure", msg)))

    worker.run()

    assert outcomes == ["success"]
    assert seen["force_renew"] is True
    assert seen["username"] == "driver@example.com"
    assert seen["password"] == "super-secret"
    assert seen["env_username_during_auth"] is None
    assert seen["env_password_during_auth"] is None
    assert seen["env_username_in_login"] is None
    assert seen["env_password_in_login"] is None
    assert worker.password is None
    assert "F1_USERNAME" not in os.environ
    assert "F1_PASSWORD" not in os.environ


def test_login_worker_emits_failure_and_clears_password_on_error(monkeypatch):
    class FakeTokenManager:
        def get(self, force_renew=False, auth_func=None):
            return auth_func()

    class FakeAccount:
        token_manager = FakeTokenManager()

    def failing_login(username, password):
        raise RuntimeError("Invalid credentials")

    monkeypatch.setattr(f1tv_login_dialog, "_f1account", lambda: FakeAccount())
    monkeypatch.setattr(f1tv_login_dialog, "_f1login", lambda: failing_login)

    worker = f1tv_login_dialog.LoginWorker("driver@example.com", "wrong-pass")
    failures = []
    worker.failure.connect(failures.append)

    worker.run()

    assert failures == ["Invalid credentials"]
    assert worker.password is None
    assert "F1_USERNAME" not in os.environ
    assert "F1_PASSWORD" not in os.environ


def test_login_worker_handles_missing_direct_login(monkeypatch):
    monkeypatch.setattr(f1tv_login_dialog, "_f1account", lambda: object())
    monkeypatch.setattr(f1tv_login_dialog, "_f1login", lambda: None)

    worker = f1tv_login_dialog.LoginWorker("driver@example.com", "secret")
    failures = []
    worker.failure.connect(failures.append)

    worker.run()

    assert len(failures) == 1
    assert "unavailable" in failures[0].lower()
    assert worker.password is None
