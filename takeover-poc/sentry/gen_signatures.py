#!/usr/bin/env python3
"""Generate the detector's C signature table from signatures.json.

Single source of truth: signatures.json (the researched catalogue). This emits
bugged-out-sentry/src/signatures_gen.h, so the firmware never hand-duplicates the table.

Run:  python3 -I sentry/gen_signatures.py
"""
import json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "signatures.json")
OUT = os.path.join(HERE, "..", "bugged-out-sentry", "src", "signatures_gen.h")

SCOPE = {"in_scope": "SC_IN", "out_bonded": "SC_OUT",
         "out_not_ble": "SC_NOTBLE", "unknown": "SC_UNKNOWN"}

def esc(s):
    return (s or "").replace("\\", "\\\\").replace('"', '\\"')

def uuid128_encode(u):
    """'19b10000-e8f2-537e-4f6c-d104768a1214' -> BT_UUID_128_ENCODE(...)."""
    g = u.strip().lower().split("-")
    if len(g) != 5:
        raise ValueError("bad 128-bit uuid: " + u)
    return "BT_UUID_128_ENCODE(0x%s,0x%s,0x%s,0x%s,0x%s)" % (g[0], g[1], g[2], g[3], g[4])

def name_prefix(pat):
    """Reduce a simple anchored regex to a literal prefix the firmware can match.
    '(?i)^omi$' -> 'omi'; '^compass-' -> 'compass-'; '^G1_\\d+_(L|R)$' -> 'G1_'.
    Returns '' if no usable literal prefix (then we skip it)."""
    p = pat
    p = p.replace("(?i)", "")
    if p.startswith("^"):
        p = p[1:]
    out = []
    for ch in p:
        if ch in "\\.*+?()[]{}|$^":
            break
        out.append(ch)
    return "".join(out)

def main():
    data = json.load(open(SRC))
    rows = []
    for d in data["devices"]:
        label = d["name"]
        sc = SCOPE.get(d.get("scope", "unknown"), "SC_UNKNOWN")
        for u in d.get("service_uuids_128", []) or []:
            try:
                rows.append('{ "%s", SIG_UUID128, %s, 0, 0, NULL, %s },'
                            % (esc(label), uuid128_encode(u), sc))
            except ValueError as e:
                print("skip:", e, file=sys.stderr)
        for u in d.get("service_uuids_16", []) or []:
            v = int(str(u), 16) if str(u).lower().startswith("0x") else int(u)
            rows.append('{ "%s", SIG_UUID16, {0}, 0x%04X, 0, NULL, %s },'
                        % (esc(label), v, sc))
        for m in d.get("mfg_company_ids", []) or []:
            v = int(str(m), 16) if str(m).lower().startswith("0x") else int(m)
            rows.append('{ "%s", SIG_MFG, {0}, 0, 0x%04X, NULL, %s },'
                        % (esc(label), v, sc))
        for pat in d.get("name_patterns", []) or []:
            pre = name_prefix(pat)
            if len(pre) >= 2:   # avoid 1-char over-matching
                rows.append('{ "%s", SIG_NAME_PREFIX, {0}, 0, 0, "%s", %s },'
                            % (esc(label), esc(pre), sc))

    with open(OUT, "w") as f:
        f.write("/* GENERATED from sentry/signatures.json by gen_signatures.py. Do not edit. */\n")
        f.write("/* %d signature rows from %d catalogued devices. */\n"
                % (len(rows), len(data["devices"])))
        f.write("static const struct signature SIGS[] = {\n")
        for r in rows:
            f.write("\t" + r + "\n")
        f.write("};\n")
        f.write("#define N_SIGS ((int)(sizeof(SIGS) / sizeof(SIGS[0])))\n")
    print("wrote %s: %d rows from %d devices" % (OUT, len(rows), len(data["devices"])))

if __name__ == "__main__":
    main()
