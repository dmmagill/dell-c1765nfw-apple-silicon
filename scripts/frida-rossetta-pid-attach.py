#!/usr/bin/env python3
"""Review-only PID attach controller for the harmless Rosetta fixture.

It does not spawn a target, install Frida, alter task_for_pid policy, or touch
any Dell binary. A task_for_pid/attach failure is an explicit failed proof.
"""
import argparse
import json
import os
import signal
import sys
import threading

EXPECTED_RAX = "0x1122334455667788"


def stop(message):
    print(f"STOP: {message}", file=sys.stderr)
    return 4


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pid", required=True, type=int)
    parser.add_argument("--agent", required=True)
    parser.add_argument("--result", required=True)
    args = parser.parse_args()

    try:
        import frida
    except ImportError:
        return stop("Frida Python bindings are unavailable; this controller will not install them.")

    try:
        with open(args.agent, "r", encoding="utf-8") as source_file:
            agent_source = source_file.read()
    except OSError as error:
        return stop(f"cannot read agent: {error}")

    events = []
    armed = threading.Event()
    completed = threading.Event()

    def on_message(message, _data):
        if message.get("type") != "send" or not isinstance(message.get("payload"), dict):
            return
        payload = message["payload"]
        event = payload.get("event")
        if event not in ("armed", "before", "after"):
            return
        events.append(payload)
        if event == "armed":
            armed.set()
        if event == "after":
            completed.set()

    try:
        session = frida.attach(args.pid)
    except Exception as error:
        return stop(f"PID attach failed ({error}); attach mode is unproven and no security change was attempted.")

    try:
        script = session.create_script(agent_source)
        script.on("message", on_message)
        script.load()
        if not armed.wait(10):
            return stop("agent did not report armed state before the fixture timeout.")
        # Only the local, waiting fixture receives this signal. This is the
        # gate that ensures Interceptor hooks are loaded before the instruction.
        os.kill(args.pid, signal.SIGUSR1)
        if not completed.wait(10):
            return stop("fixture did not produce its after-instruction event.")
    except Exception as error:
        return stop(f"attach-mode observation failed ({error}); attach mode is unproven.")
    finally:
        try:
            session.detach()
        except Exception:
            pass

    by_event = {name: [item for item in events if item.get("event") == name]
                for name in ("armed", "before", "after")}
    if any(len(by_event[name]) != 1 for name in by_event):
        return stop("expected exactly one armed, before, and after event.")
    armed_event = by_event["armed"][0]
    before = by_event["before"][0]
    after = by_event["after"][0]
    valid = (
        armed_event.get("expectedBytes") == "0001" and
        before.get("pc") == armed_event.get("before") and
        before.get("rax") == EXPECTED_RAX and before.get("al") == 0x88 and
        before.get("rcx") == armed_event.get("cell") and
        before.get("memoryBefore") == 0x10 and
        after.get("pc") == armed_event.get("after") and
        after.get("memoryAddress") == armed_event.get("cell") and
        after.get("memoryAfter") == 0x98 and after.get("matchingTarget") is True
    )
    if not valid:
        return stop("Frida events did not prove the expected x86_64 register/memory transition.")
    with open(args.result, "w", encoding="utf-8") as result_file:
        json.dump({"result": "pass", "events": by_event}, result_file, indent=2)
        result_file.write("\n")
    print("PASS: PID attach observed one validated before/after instruction transition.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
