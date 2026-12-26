#!/usr/bin/env python3
"""Make one D parameter file per profile of D's Windows app (Dynamic, Movie, Music, ...).

usage: d_profiles.py TUNING.xml BASE-PROPS.txt OUTDIR

TUNING.xml is the speaker tuning from YOUR OWN Windows driver store
(DriverStore/FileRepository/*/SOUNDWIRE_SDCAFUNCTION_..._FUNC_1320_...xml). BASE-PROPS.txt is what
d_props.py read from the registry: the parameters Windows wrote for the profile chosen last,
including the band arrays and output-mode blocks. For each profile, the scalar parameters are
replaced by the profile's values from the XML (the same numbers D's settings service writes;
checked against the registry copy of the active profile). Writes OUTDIR/d-props-<profile>.txt
and OUTDIR/d-profiles.txt (the list, in D's Windows app order).
"""
import os, sys, xml.etree.ElementTree as ET

# endpoint FX property id -> tuning XML element (the DLL's own parameter table)
PID = {
    0: "system-gain", 1: "calibration-boost", 2: "volmax-boost", 3: "pregain", 4: "postgain",
    5: "volume-modeler-calibration", 6: "volume-leveler-out-target", 7: "volume-leveler-in-target",
    8: "volume-modeler-enable", 9: "ieq-enable", 10: "volume-leveler-enable", 11: "volume-leveler-amount",
    12: "ieq-amount", 14: "bass-enhancer-enable", 15: "bass-enhancer-boost",
    16: "bass-enhancer-cutoff-frequency", 17: "bass-enhancer-width", 19: "audio-optimizer-enable",
    20: "graphic-equalizer-enable", 23: "regulator-enable", 24: "regulator-speaker-dist-enable",
    25: "regulator-relaxation-amount", 26: "regulator-timbre-preservation", 27: "regulator-overdrive",
    31: "mi-ieq-steering-enable", 32: "mi-dv-leveler-steering-enable", 33: "mi-dialog-enhancer-steering-enable",
    34: "mi-surround-compressor-steering-enable", 35: "surround-decoder-enable", 36: "surround-boost",
    37: "dialog-enhancer-ducking", 38: "dialog-enhancer-amount", 39: "dialog-enhancer-enable",
    49: "mi-virt-steering-enable", 50: "bass-extraction-enable", 51: "bass-extraction-cutoff-frequency",
    52: "height-filter-mode", 56: "virtualizer-front-speaker-angle", 57: "virtualizer-height-speaker-angle",
    58: "virtualizer-surround-speaker-angle", 76: "volume-leveler-drc-enable",
    78: "volume-leveler-compressor-enable",
}
SKIP = {"off", "personalize_user1", "personalize_user2", "personalize_user3"}


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    xml, base, out = sys.argv[1:]
    lines = {}
    order = []
    for l in open(base):
        p = l.split()
        if len(p) == 3:
            lines[int(p[0])] = l.rstrip("\n")
            order.append(int(p[0]))
    root = ET.parse(xml).getroot()
    ep = next(e for e in root.iter("endpoint") if e.get("type") == "internal_speaker")
    os.makedirs(out, exist_ok=True)
    names = []
    for prof in ep.iter("profile"):
        name = prof.get("type")
        cp = prof.find("tuning-cp")
        if name in SKIP or cp is None:
            continue
        vals = {}
        for e in cp.iter():
            if "value" in e.attrib:
                try:
                    vals[e.tag] = int(e.get("value"))
                except ValueError:
                    pass
        res = dict(lines)
        for pid, tag in PID.items():
            if tag in vals and pid in res and res[pid].split()[1] == "u32":
                res[pid] = f"{pid} u32 0x{vals[tag] & 0xffffffff:08x}"
        with open(os.path.join(out, f"d-props-{name}.txt"), "w") as f:
            f.write("\n".join(res[p] for p in order) + "\n")
        names.append(name)
    with open(os.path.join(out, "d-profiles.txt"), "w") as f:
        f.write("\n".join(names) + "\n")
    print(f"wrote {len(names)} profiles: {' '.join(names)}")


if __name__ == "__main__":
    main()
