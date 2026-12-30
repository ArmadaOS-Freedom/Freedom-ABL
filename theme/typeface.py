# SPDX-License-Identifier: GPL-3.0-or-later
"""Subset the pinned Regular face without changing its TrueType outlines."""
import io
import sys
from hashlib import sha256
from pathlib import Path
from fontTools import subset
from fontTools.ttLib import TTFont
from mkfont import BASE, PRIMARY_END, check, string_chars

SOURCE = "39ad71264b588165b469e35e6afb162a378dacd1f95348160240ba9038ac3009"


def build(which, name, strings):
    raw = Path(name).read_bytes()
    if sha256(raw).hexdigest() != SOURCE:
        raise ValueError("Expected the original kShim WenKai Regular file")
    font = TTFont(io.BytesIO(raw), recalcTimestamp=False)
    wanted = {u: "menu" for u in range(32, 127)}
    wanted.update({ord(c): "menu" for c in BASE})
    wanted.update(string_chars(strings))
    check(name, font.getBestCmap(), wanted)
    # Keep the two OpenABL assets disjoint. The core face also carries
    # symbols outside the Latin range used in resolution and other values.
    core = {u for u in wanted if u < PRIMARY_END or chr(u) in BASE}
    points = {"core": core, "rest": set(wanted) - core}[which]
    opts = subset.Options()
    opts.layout_features = []
    opts.hinting = False
    opts.notdef_outline = True
    opts.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
    opts.drop_tables += ["GSUB", "GPOS", "GDEF", "BASE", "VORG", "vhea", "vmtx", "DSIG"]
    task = subset.Subsetter(opts)
    task.populate(unicodes=points)
    task.subset(font)
    out = io.BytesIO()
    font.save(out)
    out.seek(0)
    target = TTFont(out)
    if (points != set(target.getBestCmap()) or "glyf" not in target
            or target["head"].unitsPerEm != 1000 or "fvar" in target
            or not 0 < target["OS/2"].sCapHeight <= 1000):
        raise ValueError("Altered WenKai coverage or metrics")
    return out.getvalue()


if __name__ == "__main__":
    sys.stdout.buffer.write(build(sys.argv[1], sys.argv[2], sys.argv[3:]))
