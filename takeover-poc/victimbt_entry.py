#!/usr/bin/env python3
"""Entry point for the bundled, relocatable VictimBT.app.

macOS SIGABRTs plain CLI Python the instant it touches Bluetooth (TCC wants an
NSBluetoothAlwaysUsageDescription in a bundle), so victim.py has to run from
inside a signed .app that carries that key. This shim is what PyInstaller freezes
as the app's executable: it works out which victim.py arguments to run, then
hands off to victim.main().

Argument resolution, in order:
  1. argv passed to the app (e.g. `open -a VictimBT --args hold --secs 45`);
  2. $VICTIMBT_CMD, a whole command line in one env var;
  3. victim_cmd.txt sat next to the .app (the drop-a-file workflow), found via
     $VICTIMBT_BASE if set, else the folder containing the .app, else cwd.

Logs go to $VICTIMBT_LOG, else victimbt.log alongside the resolved base, so a
double-clicked app leaves a trace without any hard-coded home path.
"""
import os
import shlex
import sys


def _base():
    base = os.environ.get("VICTIMBT_BASE")
    if base:
        return base
    exe = os.path.realpath(sys.argv[0])
    marker = ".app/Contents/MacOS/"
    if marker in exe:
        app = exe[: exe.index(marker)] + ".app"
        return os.path.dirname(app)  # the folder the .app lives in
    return os.getcwd()


def _resolve_args(base):
    if len(sys.argv) > 1:
        return sys.argv[1:]
    env_cmd = os.environ.get("VICTIMBT_CMD")
    if env_cmd:
        return shlex.split(env_cmd)
    cmdfile = os.path.join(base, "victim_cmd.txt")
    if os.path.exists(cmdfile):
        with open(cmdfile, encoding="utf-8") as fh:
            return shlex.split(fh.read().strip())
    return []


def main():
    base = _base()
    args = _resolve_args(base)

    log_path = os.environ.get("VICTIMBT_LOG") or os.path.join(base, "victimbt.log")
    try:
        log = open(log_path, "a", buffering=1, encoding="utf-8")
        sys.stdout = log
        sys.stderr = log
    except OSError:
        pass  # read-only location: fall back to the default streams

    if not args:
        print("[victimbt] no command given (argv / $VICTIMBT_CMD / victim_cmd.txt all empty)")
        print("[victimbt] e.g. put 'hold --secs 45' in victim_cmd.txt next to the app")
        return 2

    sys.argv = [sys.argv[0]] + args
    import victim  # noqa: E402  (deferred so import errors land in the log)

    victim.main()
    return 0


if __name__ == "__main__":
    sys.exit(main() or 0)
