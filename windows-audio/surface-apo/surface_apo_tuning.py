#!/usr/bin/env -S uv run -q --script
# /// script
# requires-python = ">=3.11"
# dependencies = ["unicorn", "pefile", "numpy"]
# ///
"""Write the surface_apo plugin's tuning file from YOUR OWN Windows install.

usage: surface_apo_tuning.py SurfaceAPO_<subsys>.json SurfaceAPO.dll OUT.txt

Both inputs come from the Windows partition (DriverStore: surfaceapoextension.inf_* and
surfaceaposwcinstaller.inf_*). Nothing from them is stored in this repository.

The side-chain band-pass filters of the "Crystal" limiters are designed by a function inside
SurfaceAPO.dll (6th-order elliptic band-pass, double precision). Instead of re-implementing it,
this script runs that function from your copy of the DLL under emulation (Unicorn), with the
F0/bandwidth values of your tuning file, so the coefficients match Windows exactly. The function
address is checked against the DLL build it was found in.
"""
import json, os, struct, sys

DESIGN_RVA = 0xC54F8          # Crystal band-pass design: (float fs, float f0, float bw, float *out15)


def find(o, name):
    if isinstance(o, dict):
        if o.get("name") == name:
            return o
        for c in o.get("children") or []:
            r = find(c, name)
            if r:
                return r
    elif isinstance(o, list):
        for c in o:
            r = find(c, name)
            if r:
                return r


def kids(o):
    return {c["name"]: c.get("value") for c in o["children"]}


def line(k, vals):
    return k + " " + " ".join(repr(float(v)) for v in vals) + "\n"


def crystal_bpf(dll, fs, f0s, bws):
    import numpy as np, pefile
    from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM
    from unicorn import arm64_const as A

    pe = pefile.PE(dll)
    if pe.FILE_HEADER.Machine != 0xAA64:
        sys.exit("SurfaceAPO.dll is not the ARM64 build")
    base = pe.OPTIONAL_HEADER.ImageBase
    img = pe.get_memory_mapped_image(ImageBase=base)
    mu = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    mu.mem_map(base, (len(img) + 0xFFF) & ~0xFFF)
    mu.mem_write(base, img)
    STK, OUT, RET = 0x7000_0000, 0x6000_0000, 0x5000_0000
    mu.mem_map(STK - 0x100000, 0x100000)
    mu.mem_map(OUT, 0x1000)
    mu.mem_map(RET, 0x1000)
    mu.reg_write(A.UC_ARM64_REG_CPACR_EL1, 0x300000)  # FP/SIMD on
    out = []
    for f0, bw in zip(f0s, bws):
        mu.mem_write(OUT, b"\0" * 0x100)
        mu.reg_write(A.UC_ARM64_REG_SP, STK - 0x1000)
        mu.reg_write(A.UC_ARM64_REG_X30, RET)
        mu.reg_write(A.UC_ARM64_REG_X0, OUT)
        for r, v in ((A.UC_ARM64_REG_S0, fs), (A.UC_ARM64_REG_S1, f0), (A.UC_ARM64_REG_S2, bw)):
            mu.reg_write(r, struct.unpack("<I", struct.pack("<f", v))[0])
        mu.emu_start(base + DESIGN_RVA, RET, count=5_000_000)
        c = np.frombuffer(bytes(mu.mem_read(OUT, 60)), dtype="<f4")
        if not np.all(np.isfinite(c)) or not np.any(c):
            sys.exit("the Crystal design function did not run as expected: this SurfaceAPO.dll build is "
                     "not the one this script knows (function address changed)")
        out += [float(x) for x in c]
    return out


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    js, dll, dst = sys.argv[1:]
    d = json.load(open(js, encoding="utf-8-sig"))
    efx = find(d["entities"], "R/EFX")
    out = [line("main_eq", kids(find(efx, "MainEQ"))["Coefficients"])]
    for key, nm in (("vd_ls", "VolumeDepLS"), ("vd_pn", "VolumeDepPN"), ("vd_hs", "VolumeDepHS")):
        k = kids(find(efx, nm))
        out += [line(key + "_table", k["ValueTable"]), line(key, k["Coefficients"])]
    mb = kids(find(efx, "VolumeDepMBDRC8"))
    out += [line("mb_xo", mb["CrossoverFreqs"]), line("mb_table", mb["ValueTable"])]
    for key, nm in (("mb_thr", "ThresholdDb"), ("mb_ratio", "Ratio"), ("mb_pre", "PreGainDb"), ("mb_olim", "OutputLimit"),
                    ("mb_att", "AttackTimeMs"), ("mb_hold", "HoldTimeMs"), ("mb_rel", "ReleaseTimeMs")):
        out.append(line(key, mb[nm]))
    cr = kids(find(efx, "Crystal"))
    out.append(line("cr_n", [int(cr["ActiveLimiterCount"][0])]))
    for key, nm in (("cr_f0", "F0"), ("cr_bw", "Bandwidth"), ("cr_lim", "Limit"), ("cr_att", "AttackTimeMs"),
                    ("cr_hold", "HoldTimeMs"), ("cr_rel", "ReleaseTimeMs")):
        out.append(line(key, cr[nm]))
    out.append(line("cr_bpf", crystal_bpf(dll, 48000.0, cr["F0"], cr["Bandwidth"])))
    ol = kids(find(efx, "OutputLimiter"))
    out.append(line("ol", [ol["AttackTimeMs"][0], ol["HoldTimeMs"][0], ol["ReleaseTimeMs"][0], ol["LookaheadTimeMs"][0]]))
    os.makedirs(os.path.dirname(os.path.abspath(dst)), exist_ok=True)
    open(dst, "w").write("".join(out))
    print(f"wrote {dst}")


if __name__ == "__main__":
    main()
