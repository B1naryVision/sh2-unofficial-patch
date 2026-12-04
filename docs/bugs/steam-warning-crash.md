# Steam Warning Messages Used as a Format String

**Status**: Fixed, unreleased
**Severity**: Unknown. The bug is real, but no crash has been traced to it yet.
**Game version**: Steam build v1.5.0, `ffonlinelib.dll` timestamp `0x5e9e199e`

---

## Symptom

Two player reports, neither with a dump:

```
Faulting module name: MSVCR100.dll, version: 10.0.40219.325, time stamp: 0x4df2be1e
Exception code: 0xc0000005
Fault offset: 0x0007d0ac
```

The offset is the length scan of a narrow `%s` (`cmp byte [eax], 0`) in the core shared
by `printf`, `fprintf` and `sprintf`: some caller supplied a bad string pointer. The offset cannot say
which caller.

**This fix is not confirmed to be the cause of those reports.** It removes the one clear
bug of that kind found in the game's own modules.

---

## Root Cause

`ffonlinelib.dll` registers a warning callback with Steam during `OnlineInterface::Init`
(`SteamUtils` vtable slot 16, `SetWarningMessageHook`, call at VA `0x100015bc`). The callback
at VA `0x100014c0` is `(int severity, const char *text)`, cdecl, and does:

```c
fprintf(stderr, text);   // should be fprintf(stderr, "%s", text)
fprintf(stderr, "\n");
fflush(stderr);
```

Steam's text is the format string. A `%s` in it makes `fprintf` read whatever is on the
stack as a string pointer, which faults at exactly the reported offset.

---

## Fix

Return at once from the callback. Addresses are VAs at `ffonlinelib.dll`'s preferred base,
`0x10000000`:

| Site | Before | After |
| --- | --- | --- |
| `0x100014c0` | `55` (`push ebp`) | `c3` (`ret`) |

The function is cdecl and nothing has been pushed yet, so a bare `ret` is a complete body.
All it did was write to `stderr`, which a player never sees.

The install checks the DLL's timestamp and the stock bytes around the relocated operand at
`+9`, and does nothing if either differs. `ffonlinelib.dll` is a static import of the exe, so
it is mapped before the patch installs.

---

## Multiplayer Compatibility

Safe for version mismatch. It only drops local log output. No simulation state is involved,
so it is not a match rule and replays are unaffected.

---

## Investigation notes

- The `%s` arguments and non-literal formats in the exe, `dragonfly.dll`, `ffonlinelib.dll`
  and `dxrenderer.dll` were matched against what is pushed for them. This was the only clear
  mismatch. The audit is static: it cannot see a pointer that goes stale at run time, or
  another program's overlay using the same runtime.
- The exe's network logger (`0x7d7d40`) has `%s` lines fed from function parameters, but its
  file path is never set, so it never prints.
- A report of this offset from a build **with** this fix means another caller. Ask for a
  minidump (WER `LocalDumps`): the stack names it.
- The `msvcr100.dll` in the game folder is the x64 build and cannot load in the game. The one
  in use is the `SysWOW64` copy.
