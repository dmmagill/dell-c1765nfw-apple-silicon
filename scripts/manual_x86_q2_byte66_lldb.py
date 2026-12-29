"""LLDB callbacks for one manual, offline q2-byte-66 observation.

This file is imported only by manual-x86-q2-byte66-lldb.zsh in Terminal.  It
does not modify its target or any Dell binary.  The constants are from the
instruction listing of the unmodified x86_64 color library:
  ScreenBit2ShiftCMYK: 0x39404
  q2 store:             0x39749  (addb %al,(%rcx))
  instruction after it: 0x3974b
"""

import json
import os

import lldb


SOURCE = 0
CALL_ORDINAL = 54       # zero-based source-0 callback ordinal in the retained grid run
Q2_SAMPLE = 264         # zero-based sample; packed byte is Q2 base + 66
Q2_STORE_FILE_ADDRESS = 0x39749
STORE_NEXT_FILE_ADDRESS = 0x3974B
SCREEN_ENTRY_FILE_ADDRESS = 0x39404
STORE_BYTES = b"\x00\x01"  # addb %al,(%rcx)
NEXT_INSTRUCTION_BYTES = b"\x48\x8b\x75\xa0"  # movq -0x60(%rbp),%rsi
SCREEN_ENTRY_BYTES = b"\x55\x48\x89\xe5"  # push %rbp; mov %rsp,%rbp

_state = {"source_calls": 0, "q2_stores": 0, "armed": False,
          "before_events": 0, "after_events": 0}


def _trace(event, **values):
    path = os.environ["DELL_LLDB_Q2_TRACE"]
    with open(path, "a", encoding="utf-8") as handle:
        handle.write(json.dumps({"event": event, **values}, sort_keys=True) + "\n")


def _reg(frame, name):
    value = frame.FindRegister(name)
    if not value.IsValid():
        raise RuntimeError(f"missing register {name}")
    return value.GetValueAsUnsigned()


def _registers(frame):
    names = ("rip", "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "r8", "r9",
             "r10", "r11", "r12", "r13", "r14", "r15", "rbp", "rsp", "rflags")
    values = {name: _reg(frame, name) for name in names}
    flags = values["rflags"]
    values["condition_flags"] = {
        "CF": bool(flags & (1 << 0)), "PF": bool(flags & (1 << 2)),
        "AF": bool(flags & (1 << 4)), "ZF": bool(flags & (1 << 6)),
        "SF": bool(flags & (1 << 7)), "OF": bool(flags & (1 << 11)),
    }
    return values


def _read_byte(process, address):
    error = lldb.SBError()
    data = process.ReadMemory(address, 1, error)
    if not error.Success() or len(data) != 1:
        raise RuntimeError(f"cannot read byte at 0x{address:x}: {error.GetCString()}")
    return data[0]


def _read_memory(process, address, count):
    error = lldb.SBError()
    data = process.ReadMemory(address, count, error)
    if not error.Success() or len(data) != count:
        raise RuntimeError(f"cannot read {count} bytes at 0x{address:x}: {error.GetCString()}")
    return data


def _abort(reason, **values):
    _trace("abort", reason=reason, **values)
    raise RuntimeError(reason)


def _set_callback(breakpoint, callback_name):
    """Use LLDB's explicit extra-argument overload for the four-argument ABI."""
    error = breakpoint.SetScriptCallbackFunction(callback_name, lldb.SBStructuredData())
    if not error.Success():
        raise RuntimeError(f"cannot attach {callback_name}: {error.GetCString()}")


def _module_text_base(frame):
    module = frame.GetModule()
    name = module.GetFileSpec().GetFilename()
    if name != "dlthm1zcl.dylib":
        raise RuntimeError(f"unexpected callback module {name!r}")
    target = frame.GetThread().GetProcess().GetTarget()
    base = module.FindSection("__TEXT").GetLoadAddress(target)
    if base == lldb.LLDB_INVALID_ADDRESS:
        raise RuntimeError("dlthm1zcl __TEXT has no load address")
    return base


def _after_store(frame, _bp_loc, _extra_args, _internal):
    process = frame.GetThread().GetProcess()
    destination = _state["destination"]
    _state["after_events"] += 1
    _trace("q2-byte66-after-store", source=SOURCE, source_call=CALL_ORDINAL,
           q2_sample=Q2_SAMPLE, destination=f"0x{destination:x}",
           byte_after=f"0x{_read_byte(process, destination):02x}",
           registers=_registers(frame))
    return False  # allow the unmodified filter to finish its offline job


def _q2_store(frame, _bp_loc, _extra_args, _internal):
    _state["q2_stores"] += 1
    if _state["q2_stores"] != Q2_SAMPLE + 1:
        return False

    process = frame.GetThread().GetProcess()
    destination = _reg(frame, "rcx")
    registers = _registers(frame)
    before = _read_byte(process, destination)
    _state["destination"] = destination
    _state["before_events"] += 1
    _trace("q2-byte66-before-store", source=SOURCE, source_call=CALL_ORDINAL,
           q2_sample=Q2_SAMPLE, q2_store_ordinal=_state["q2_stores"],
           destination=f"0x{destination:x}", destination_byte_before=f"0x{before:02x}",
           source_operand_al=f"0x{registers['rax'] & 0xff:02x}",
           registers=registers)

    # The requested store has been captured.  Disable this breakpoint before
    # resuming so later q2 samples cannot create additional observations.
    _bp_loc.GetBreakpoint().SetEnabled(False)
    target = process.GetTarget()
    post = target.BreakpointCreateByAddress(_state["text_base"] + STORE_NEXT_FILE_ADDRESS)
    post.SetOneShot(True)
    _set_callback(post, __name__ + ". _after_store".replace(". ", "."))
    post.SetAutoContinue(True)
    return False


def _screen_entry(frame, _bp_loc, _extra_args, _internal):
    if _reg(frame, "rdi") != SOURCE:
        return False
    _state["source_calls"] += 1
    if _state["source_calls"] != CALL_ORDINAL + 1:
        return False

    _state["text_base"] = _module_text_base(frame)
    target = frame.GetThread().GetProcess().GetTarget()
    process = frame.GetThread().GetProcess()
    store_address = _state["text_base"] + Q2_STORE_FILE_ADDRESS
    next_address = _state["text_base"] + STORE_NEXT_FILE_ADDRESS
    if next_address != store_address + len(STORE_BYTES):
        _abort("q2 store/next-instruction address calculation is inconsistent",
               text_base=f"0x{_state['text_base']:x}", store_address=f"0x{store_address:x}",
               next_address=f"0x{next_address:x}")
    instruction = _read_memory(process, store_address, len(STORE_BYTES) + len(NEXT_INSTRUCTION_BYTES))
    if instruction[:2] != STORE_BYTES:
        _abort("computed q2 store does not contain addb %al,(%rcx)",
               address=f"0x{store_address:x}", observed=instruction[:2].hex())
    if instruction[2:] != NEXT_INSTRUCTION_BYTES:
        _abort("computed q2 next instruction is not the expected movq", address=f"0x{next_address:x}",
               observed=instruction[2:].hex())
    store = target.BreakpointCreateByAddress(store_address)
    _set_callback(store, __name__ + ". _q2_store".replace(". ", "."))
    _state["armed"] = True
    _trace("armed", source=SOURCE, source_call=CALL_ORDINAL,
           q2_sample=Q2_SAMPLE, text_base=f"0x{_state['text_base']:x}",
           store_address=f"0x{store_address:x}", next_address=f"0x{next_address:x}",
           verified_instruction=instruction.hex())
    # The source-0 ordinal was consumed; no later callback entry can arm a
    # second store breakpoint.
    _bp_loc.GetBreakpoint().SetEnabled(False)
    return False


def configure():
    """Create a load gate; the direct callback breakpoint is installed later."""
    target = lldb.debugger.GetSelectedTarget()
    if not target.IsValid():
        raise RuntimeError("no LLDB target selected")
    entry = target.BreakpointCreateByName("_Z19ScreenBit2ShiftCMYKi")
    if not entry.IsValid():
        raise RuntimeError("could not create deferred ScreenBit2ShiftCMYK breakpoint")
    _state["deferred_entry"] = entry
    _trace("configured", callback_symbol="_Z19ScreenBit2ShiftCMYKi",
           q2_store_file_address=f"0x{Q2_STORE_FILE_ADDRESS:x}")


def install_loaded_callback():
    """Install the callback by runtime address after LLDB has loaded the dylib."""
    target = lldb.debugger.GetSelectedTarget()
    process = target.GetProcess()
    module = target.FindModule(lldb.SBFileSpec("dlthm1zcl.dylib"))
    if not module.IsValid() or not process.IsValid():
        raise RuntimeError("dlthm1zcl.dylib is not loaded at the launch stop")
    base = module.FindSection("__TEXT").GetLoadAddress(target)
    entry_address = base + SCREEN_ENTRY_FILE_ADDRESS
    if _read_memory(process, entry_address, len(SCREEN_ENTRY_BYTES)) != SCREEN_ENTRY_BYTES:
        _abort("computed ScreenBit2ShiftCMYK entry bytes differ", address=f"0x{entry_address:x}")
    direct = target.BreakpointCreateByAddress(entry_address)
    _set_callback(direct, __name__ + ". _screen_entry".replace(". ", "."))
    _state["direct_entry"] = direct
    _state["deferred_entry"].SetEnabled(False)
    _trace("direct-entry-installed", text_base=f"0x{base:x}", entry_address=f"0x{entry_address:x}")


def capture_stop_if_any():
    """Record read-only thread state if launch stopped before the target callback."""
    target = lldb.debugger.GetSelectedTarget()
    process = target.GetProcess()
    if not process.IsValid() or process.GetState() not in (
            lldb.eStateStopped, lldb.eStateCrashed, lldb.eStateSuspended):
        return
    thread = process.GetSelectedThread()
    if not thread.IsValid():
        _trace("unexpected-stop", process_state=str(process.GetState()), thread="invalid")
        return

    frames = []
    for index in range(thread.GetNumFrames()):
        frame = thread.GetFrameAtIndex(index)
        pc = frame.GetPCAddress().GetLoadAddress(target)
        module = frame.GetModule()
        line = frame.GetLineEntry()
        frames.append({
            "index": index,
            "pc": f"0x{pc:x}",
            "module": module.GetFileSpec().GetFilename() if module.IsValid() else None,
            "function": frame.GetFunctionName(),
            "line": line.GetLine() if line.IsValid() else None,
        })
    values = {"process_state": str(process.GetState()),
              "stop_reason": str(thread.GetStopReason()), "frames": frames}
    if thread.GetNumFrames():
        try:
            values["registers"] = _registers(thread.GetFrameAtIndex(0))
        except RuntimeError as exc:
            values["register_error"] = str(exc)
    _trace("unexpected-stop", **values)
    print("LLDB captured unexpected stop state in DELL_LLDB_Q2_TRACE")


def finalize():
    """Fail the manual review unless exactly the requested before/after pair exists."""
    expected = {"armed": True, "before_events": 1, "after_events": 1}
    observed = {key: _state[key] for key in expected}
    if observed != expected:
        _abort("expected exactly one q2 byte-66 before/after event", expected=expected, observed=observed)
    _trace("validated", source=SOURCE, source_call=CALL_ORDINAL, q2_sample=Q2_SAMPLE,
           before_events=_state["before_events"], after_events=_state["after_events"])
