"""Exercise the real CLI and controller with inert, linked substitutes."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

exe = Path(sys.argv[1]).resolve()

with tempfile.TemporaryDirectory(prefix="arc-controller-") as directory:
    root = Path(directory)
    cfg = root / "example config.ini"

    def run(*args, state="idle", code=0):
        proc = subprocess.run(
            [exe, *args], cwd=root, env={**os.environ, "ARC_TEST_SCENARIO": state},
            capture_output=True, text=True, timeout=15,
        )
        assert proc.returncode == code, (args, proc.returncode, proc.stdout, proc.stderr)
        return proc.stdout, proc.stderr

    default = json.loads(run("--status-json", "--config", str(cfg))[0])
    assert default["config_path"] == str(cfg)
    assert default["config_exists"] is False
    assert default["trigger"] == "LEFT"
    assert default["restart_history_count"] == 0
    assert default["restart_history_last"] is None
    assert not any(default[key] for key in ("interactive_running", "monitor_running", "service_running",
                                             "scheduled_task_present"))

    for trigger in ("MIDDLE", "X1", "X2"):
        cfg.write_text(f"trigger={trigger}\nmodifier=CTRL+SHIFT\nshow_tray=false\n"
                       "watch_config=true\nlog_thread_id=true\npersistence=true\n", encoding="ascii")
        opts = ("--config", str(cfg))
        result = json.loads(run("--status-json", *opts, state="occupied")[0])
        assert result["config_exists"] is True and result["show_tray"] is False
        assert result["trigger"] == trigger and result["modifier_combo_vks"] == [17, 16]
        assert result["restart_history_count"] == 2
        assert result["restart_history_last"] == "2025-01-01T00:00:01Z"
        assert all(result[key] for key in ("watch_config", "log_thread_id", "persistence_enabled",
                                           "interactive_running", "monitor_running", "service_running",
                                           "scheduled_task_present"))
        out, _ = run("--status", *opts, state="occupied")
        lines = dict(line.split("=", 1) for line in out.splitlines())
        assert lines["trigger"] == trigger and lines["service_running"] == "true"
        assert lines["restart_history_last"] == result["restart_history_last"]

    out, _ = run("--status", "--config", str(root / "missing.ini"))
    assert "restart_history_last=none" in out and "(missing)" in out
    assert run("--task-status", state="occupied")[0].splitlines() == ["PRESENT", "OK"]
    assert run("--task-status", code=1)[0].splitlines() == ["MISSING", "FAILED"]

    # Impossible destination, not a permission escalation.
    blocked = root / "a_regular_file"
    blocked.write_text("unchanged", encoding="ascii")
    _, err = run("--generate-config", "--config", str(blocked / "config.ini"), code=1)
    assert "Failed to write config" in err
    assert blocked.read_text(encoding="ascii") == "unchanged"

    cfg.write_text("persistence=true\nexit_key=disabled\n", encoding="ascii")
    opts = ("--config", str(cfg), "--no-persistence")
    output, stderr = run(*opts, state="occupied")
    assert "already running" in output + stderr
    log = root / "test log.txt"
    output, stderr = run(*opts, "--log-file", str(log), "--log-level", "debug", state="hook-failure", code=1)
    assert "Failed to start hook worker" in output + stderr
    assert "Failed to start hook worker" in log.read_text(encoding="utf-8")
    run(*opts, state="graceful-exit")

    # No subprocess below links SCM, Task Scheduler, monitor, or hook implementations.
    for state in ("idle", "token-fails", "fallback-user", "fallback-sid-fails"):
        _, err = run("--install", state=state, code=1)
        assert "Administrator privileges" in err
    for state in ("admin-missing", "admin-directory"):
        out, err = run("--install", state=state, code=1)
        assert "executable path does not exist" in out + err
    assert run("--start", state="fallback-admin")[0].splitlines() == ["OK"]
    assert run("--install", "--uninstall", "--start", "--stop", "--service-status",
               "--config", "case.ini", state="admin-all")[0].splitlines() == ["RUNNING", "OK"]
    assert run("--install", "--stop",
               "--config", "case.ini", state="admin-fail", code=1)[0].splitlines() == ["FAILED"]
    assert run("--service-status", state="admin-stopped", code=1)[0].splitlines() == ["STOPPED", "FAILED"]
    assert run("--install", "--config", "tab\tpath.ini",
               state="admin-skip-config")[0].splitlines() == ["OK"]
    run("--service", state="service-entry", code=7)
    run("--monitor", "--parent", "21", "--config", "case.ini", state="monitor-valid")
    run("--monitor", "--parent", "not-a-number", "--config", "case.ini", state="monitor-invalid", code=7)
    assert run("--task-install", "--task-uninstall", "--task-update", "--task-status",
               "--config", "case.ini", state="task-all")[0].splitlines() == ["PRESENT", "OK"]
    assert run("--task-install", "--task-update", "--config", "case.ini",
               state="task-fail", code=1)[0].splitlines() == ["FAILED"]

    # Real controller output/cleanup; console signals and key state are synthetic.
    for state, exit_key in (("console-exit", "disabled"), ("combo-exit", "CTRL+SHIFT"),
                            ("single-exit", "ESC")):
        cfg.write_text(f"persistence=false\nexit_key={exit_key}\n", encoding="ascii")
        run(*opts, state=state)

    watched = root / "watch.ini"
    watched.write_text("show_tray=true\nwatch_config=true\nexit_key=DISABLED\npersistence=false\n", encoding="ascii")
    log = root / "watch-overridden.log"
    run("--config", str(watched), "--log-level", "debug", "--log-file", str(log), state="watch-reload")
    assert "Configuration reloaded" in log.read_text(encoding="utf-8")
    assert "enabled=false" in watched.read_text(encoding="ascii")
    assert not (root / "must-not-exist.log").exists()
