# SPDX-License-Identifier: AGPL-3.0-or-later
"""tgmods: offline planner for "Visor for analog + every other tinkerglass mod".

Reads a snapshot of the public tinkerglass mod catalog (the mod proxy at
https://api.tinkerglass.org/repos), classifies what each mod touches on the goggles
from its own manifest (mod.json: build parts and declared capabilities), and

  matrix   writes the compatibility matrix against a closed analog mod (Visor) as Markdown
  plan     picks the set "everything except analog video" for one platform/firmware,
           resolves `requires`, drops duplicates, and prints the `tg mod plan` command
  snapshot refreshes the catalog snapshot from the proxy (network; read-only)

Nothing here talks to the goggles. The classification is only as good as the manifests:
a mod that does not declare a resource is not seen to use it (see README.md).
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SNAPSHOT = os.path.join(HERE, "catalog-2026-12-27.json")
PROXY = "https://api.tinkerglass.org"

# Goggles 3 = zv902 (fw 01.00.1600 = "1.0.1600"), Goggles N3 = zv300 (tinkerglass contract/device.json)
PLATFORMS = {"zv902": "Goggles 3", "zv300": "Goggles N3"}

# ---- resources --------------------------------------------------------------------------------------------------
# tag -> (what it means, how it meets a closed analog mod such as Visor)
RESOURCES = {
    "runtime": ("tinkerglass runtime: root over ADB to install, loader preloaded into dji_glasses",
                "Visor closes ADB/root and refuses other frameworks; tinkerglass refuses to install beside another framework"),
    "ui_preload": ("code inside DJI's UI process (dji_glasses) via build.preload",
                   "shares dji_glasses with Visor's UI code: hooks on the same symbols must chain"),
    "radio": ("restarts the Sparrow2 (O4) radio with its own program",
              "same radio Visor uses for analog: needs a radio hand-over both sides honour"),
    "select_aircraft": ("adds a row to DJI's Select Aircraft menu",
                        "Visor's analog row hooks the same menu: rows must chain, not replace"),
    "video0": ("draws full-screen on the VIDEO0 plane",
               "VIDEO0 is where an analog picture goes: only one owner at a time"),
    "overlay": ("draws on GFX0/GFX1 or core.display's overlay card",
                "may cover or be covered by Visor's HUD; cosmetic"),
    "wifi": ("takes the goggles' Wi-Fi radio (directly or through the network mod)",
             "no known overlap with analog"),
    "rc_radio": ("the goggles' 2.4 GHz RC co-processor or DJI's radio process",
                 "analog mods switch the 2.4 GHz link off while analog is on"),
    "usb_peripheral": ("USB OTG, serial or Bluetooth peripherals", "no known overlap"),
    "analog_video": ("receives analog 5.8 GHz video", "duplicates Visor: excluded by the owner's choice"),
}

_CAP_RULES = [
    ("radio", re.compile(r"O4 radio|goggles' radio|goggles' own radio|Sparrow2|receive hook in RAM", re.I)),
    ("select_aircraft", re.compile(r"Select Aircraft", re.I)),
    ("video0", re.compile(r"VIDEO0|video plane", re.I)),
    ("overlay", re.compile(r"GFX0|GFX1|gfx0|overlay|scanout framebuffer|core\.display", re.I)),
    ("wifi", re.compile(r"Wi-Fi|sprdwl|hostapd", re.I)),
    ("rc_radio", re.compile(r"2\.4 GHz|nRF52810|DJI's radio process", re.I)),
    ("usb_peripheral", re.compile(r"USB OTG|USB serial|ttyACM|Bluetooth|USB webcam|USB mass-storage", re.I)),
    ("analog_video", re.compile(r"analog (5\.8 GHz )?video|for analog video|Analog 5\.8 GHz", re.I)),
]


def classify(manifest: dict) -> set[str]:
    """Resource tags of one mod, from its manifest alone."""
    tags = {"runtime"}
    build = manifest.get("build", {})
    if build.get("preload"):
        tags.add("ui_preload")
    if build.get("images"):  # raw images for another processor: in tinkerglass only the radio's (docs/mods.md)
        tags.add("radio")
    if "network" in (manifest.get("requires") or {}):
        tags.add("wifi")
    text = " ".join([manifest.get("summary", "")] + list(manifest.get("capabilities", [])))
    for tag, rx in _CAP_RULES:
        if rx.search(text):
            tags.add(tag)
    return tags


def visor_level(tags: set[str]) -> str:
    """How far a mod is from running beside Visor once the install itself is allowed.

    A  own processes only: needs nothing from Visor beyond the install
    B  code in dji_glasses or the menu: needs Visor's hooks to chain
    C  takes the radio or VIDEO0: needs a hand-over protocol with Visor
    X  analog video: duplicates Visor, excluded
    """
    if "analog_video" in tags:
        return "X"
    if tags & {"radio", "video0"}:
        return "C"
    if tags & {"ui_preload", "select_aircraft"}:
        return "B"
    return "A"


# ---- versions ---------------------------------------------------------------------------------------------------
def _ver(s: str) -> tuple:
    out = []
    for p in re.split(r"[.+-]", s.strip().lstrip("v")):
        out.append(int(p) if p.isdigit() else 0)
    return tuple(out + [0] * (3 - len(out)))


def fw_matches(rng: str, fw: str) -> bool:
    """The subset of SemVer ranges the catalog uses: exact, >=, <, and space-separated conjunctions."""
    v = _ver(fw)
    for part in rng.split():
        m = re.match(r"(>=|<=|>|<|=|\^)?(.+)", part)
        op, val = m.group(1) or "=", _ver(m.group(2))
        ok = {"=": v == val, ">=": v >= val, "<=": v <= val, ">": v > val, "<": v < val,
              "^": v >= val and v[0] == val[0] and (val[0] != 0 or v[1] == val[1])}[op]
        if not ok:
            return False
    return True


# ---- catalog ----------------------------------------------------------------------------------------------------
@dataclass
class Mod:
    repo: str
    tag: str
    id: str
    version: str
    maturity: str
    manifest: dict
    sha256: str
    tags: set[str] = field(default_factory=set)

    @property
    def level(self) -> str:
        return visor_level(self.tags)


def load(path: str = DEFAULT_SNAPSHOT) -> dict:
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def variants_for(cat: dict, platform: str, fw: str) -> list[Mod]:
    """One Mod per (repo, mod id) whose latest release has a variant for this platform and firmware."""
    out = []
    for repo in cat["repos"]:
        for mid, vs in repo["mods"].items():
            for v in vs:
                m = v["manifest"]
                rng = (m.get("platforms") or {}).get(platform)
                if rng and fw_matches(rng, fw):
                    out.append(Mod(repo["url"], repo["tag"], mid, m.get("version", "?"), m.get("maturity") or "?",
                                   m, v["sha256"], classify(m)))
                    break
    return out


@dataclass
class Plan:
    chosen: list[Mod]
    dropped: list[tuple[Mod, str]]


def plan(mods: list[Mod], exclude_tags=frozenset({"analog_video"}), exclude_ids=frozenset({"crashtest", "template"}),
         prefer: dict | None = None) -> Plan:
    """Everything but the excluded, one repository per mod id, with every `requires` satisfied."""
    prefer = prefer or {}
    dropped: list[tuple[Mod, str]] = []
    keep: dict[str, Mod] = {}
    for m in mods:
        if m.id in exclude_ids or m.id.startswith("core."):
            dropped.append((m, "bench/test or template mod"))
            continue
        hit = m.tags & set(exclude_tags)
        if hit:
            dropped.append((m, "excluded: " + ", ".join(sorted(hit))))
            continue
        old = keep.get(m.id)
        if old is None:
            keep[m.id] = m
            continue
        want = prefer.get(m.id)
        better = (m.repo == want) if want else (old.repo != want and _ver(m.version) > _ver(old.version))
        loser = old if better else m
        if better:
            keep[m.id] = m
        dropped.append((loser, f"same mod id as {keep[m.id].repo} (one per id; --prefer to choose)"))
    changed = True
    while changed:  # drop mods whose requirement is missing, until stable
        changed = False
        for mid, m in list(keep.items()):
            for dep, rng in (m.manifest.get("requires") or {}).items():
                if dep.startswith("core."):
                    continue  # first-party, always installed
                d = keep.get(dep)
                if d is None or not fw_matches(rng, d.version):
                    dropped.append((m, f"requires {dep} {rng}, not in the set"))
                    del keep[mid]
                    changed = True
                    break
    return Plan(sorted(keep.values(), key=lambda m: (m.level, m.id)), dropped)


def tg_command(p: Plan, bundle: str = "out/tinkerglass-<version>.zip") -> str:
    urls = " \\\n  ".join(m.repo for m in p.chosen)
    return f"tg mod plan --bundle={bundle} \\\n  {urls}"


# ---- output -----------------------------------------------------------------------------------------------------
LEVEL_TEXT = {
    "A": "own processes only: beside Visor once the install is allowed",
    "B": "code in DJI's UI or menu: also needs Visor's hooks to chain",
    "C": "radio or VIDEO0: also needs a radio/plane hand-over with Visor",
    "X": "analog video: duplicates Visor, left out",
}


def matrix_md(mods: list[Mod], platform: str, fw: str, snapshot: str) -> str:
    rows = sorted(mods, key=lambda m: (m.level, m.id, m.repo))
    lines = [
        f"<!-- generated by tools/tgmods/tgmods.py matrix from {os.path.basename(snapshot)}; do not edit by hand -->",
        f"Platform `{platform}` ({PLATFORMS.get(platform, '?')}), firmware `{fw}`: {len(rows)} mods with a variant.",
        "",
        "| Level | Mod | Version | Maturity | Repository | Touches |",
        "|---|---|---|---|---|---|",
    ]
    for m in rows:
        touches = ", ".join(sorted(m.tags - {"runtime"})) or "—"
        repo = m.repo.replace("https://github.com/", "")
        lines.append(f"| {m.level} | `{m.id}` | {m.version} | {m.maturity} | [{repo}]({m.repo}) | {touches} |")
    lines += ["", "Levels:", ""] + [f"- **{k}**: {v}" for k, v in LEVEL_TEXT.items()]
    lines += ["", "Resources:", ""] + [f"- `{k}`: {a}. Beside Visor: {b}." for k, (a, b) in RESOURCES.items()]
    return "\n".join(lines) + "\n"


def plan_md(p: Plan) -> str:
    lines = [f"Chosen: {len(p.chosen)} mods.", ""]
    for m in p.chosen:
        lines.append(f"- [{m.level}] `{m.id}` {m.version} ({m.maturity}) {m.repo}")
    lines += ["", f"Left out: {len(p.dropped)}.", ""]
    for m, why in sorted(p.dropped, key=lambda t: t[0].id):
        lines.append(f"- `{m.id}` {m.repo}: {why}")
    lines += ["", "Preview command (changes nothing on the goggles; run only on goggles without Visor):", "",
              "```sh", tg_command(p), "```"]
    return "\n".join(lines) + "\n"


def snapshot(path: str) -> None:
    def get(url: str) -> dict:
        # curl: the proxy's CDN refuses Python's default User-Agent
        r = subprocess.run(["curl", "-fsS", "-m", "30", url], capture_output=True, text=True, check=True)
        return json.loads(r.stdout)

    keep = ("id", "name", "version", "maturity", "platforms", "summary", "capabilities", "requires", "conflicts",
            "license", "sdk")
    out = {"source": PROXY + "/repos (tinkerglass mod proxy, public catalog)", "repos": []}
    for r in get(PROXY + "/repos")["repos"]:
        u = r["url"].replace("https://", "")
        rels = get(f"{PROXY}/repos/{u}/-/releases").get("releases", [])
        if not rels:
            continue
        mods = {}
        for mid, vs in rels[0]["mods"].items():
            mods[mid] = []
            for v in vs:
                m, b = v["manifest"], v["manifest"].get("build", {})
                e = {k: m[k] for k in keep if k in m}
                e["build"] = {"preload": "preload" in b, "bins": sorted(b.get("bins", {})),
                              "images": sorted(b.get("images", {}))}
                e["source"] = (m.get("links") or {}).get("source")
                mods[mid].append({"sha256": v["sha256"], "manifest": e})
        out["repos"].append({"url": r["url"], "tag": rels[0]["tag"], "mods": mods})
    with open(path, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    print(f"{len(out['repos'])} repositories -> {path}")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--snapshot", default=DEFAULT_SNAPSHOT)
    ap.add_argument("--platform", default="zv902", choices=sorted(PLATFORMS))
    ap.add_argument("--fw", default="1.0.1600", help="firmware as the catalog writes it (01.00.1600 = 1.0.1600)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("matrix")
    pp = sub.add_parser("plan")
    pp.add_argument("--keep-analog", action="store_true", help="do not leave analog video mods out")
    pp.add_argument("--prefer", action="append", default=[], metavar="ID=REPO_URL")
    ps = sub.add_parser("snapshot")
    ps.add_argument("out")
    a = ap.parse_args(argv)
    if a.cmd == "snapshot":
        snapshot(a.out)
        return 0
    mods = variants_for(load(a.snapshot), a.platform, a.fw)
    if a.cmd == "matrix":
        sys.stdout.write(matrix_md(mods, a.platform, a.fw, a.snapshot))
    else:
        prefer = dict(x.split("=", 1) for x in a.prefer)
        p = plan(mods, exclude_tags=frozenset() if a.keep_analog else frozenset({"analog_video"}), prefer=prefer)
        sys.stdout.write(plan_md(p))
    return 0


if __name__ == "__main__":
    sys.exit(main())
