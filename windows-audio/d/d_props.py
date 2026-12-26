#!/usr/bin/env -S uv run -q --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["python-registry"]
# ///
"""Read the D parameters Windows wrote for the speaker endpoint from YOUR OWN registry.

usage: d_props.py /path/to/Windows/System32/config/SYSTEM OUT.txt [endpoint-guid]

D's settings service (D3API) writes the active profile's parameters as endpoint FX
properties {f112024a-fe30-42a8-80ab-8dd825a06f78},N; Windows keeps a copy under
ControlSet001\\Control\\DeviceClasses\\{e6327cad-...}\\...{endpoint}...\\Properties. dhost
hands exactly these values to the D APO, so it runs with the profile last chosen on Windows.
"""
import shutil, sys, tempfile
from Registry import Registry

FX = "{f112024a-fe30-42a8-80ab-8dd825a06f78}"
hive, out = sys.argv[1], sys.argv[2]
ep = (sys.argv[3] if len(sys.argv) > 3 else "{0c9ffa63-37f7-41e7-bbab-297d61dd14a8}").lower()
with tempfile.NamedTemporaryFile() as t:
    shutil.copyfile(hive, t.name)
    r = Registry.Registry(t.name)
    found = {}
    def walk(k, depth=0):
        if depth > 6:
            return False
        for s in k.subkeys():
            if s.name().lower() == FX and ep in s.path().lower():
                for p in s.subkeys():
                    for v in p.values():
                        found[int(p.name(), 16)] = (v.value_type(), v.raw_data())
                return True
            if walk(s, depth + 1):
                return True
        return False
    dc = r.open("ControlSet001\\Control\\DeviceClasses")
    for c in dc.subkeys():
        if c.name().lower().startswith("{e6327cad") and walk(c):
            break
if not found:
    sys.exit(f"no D endpoint properties for {ep} in {hive} (has D run on Windows?)")
with open(out, "w") as f:
    for pid, (t, data) in sorted(found.items()):
        if t == 6 and len(data) == 4:          # DEVPROP_TYPE_UINT32
            f.write(f"{pid} u32 0x{int.from_bytes(data, 'little'):08x}\n")
        else:                                   # binary
            f.write(f"{pid} blob {data.hex()}\n")
print(f"wrote {out}: {len(found)} properties")
