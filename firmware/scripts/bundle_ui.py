"""PlatformIO pre-build script: bundles ../ui/{index.html,style.css,app.js} into src/ui_assets_gen.h."""
from pathlib import Path

Import("env")  # noqa: F821 (provided by PlatformIO SCons)

project_dir = Path(env["PROJECT_DIR"])
ui_dir = project_dir.parent / "ui"
out_header = project_dir / "src" / "ui_assets_gen.h"

ASSETS = [
    ("index.html", "UI_INDEX_HTML"),
    ("style.css", "UI_STYLE_CSS"),
    ("app.js", "UI_APP_JS"),
]


def _format_c_array(symbol: str, data: bytes) -> str:
    hex_bytes = [f"0x{b:02x}" for b in data] + ["0x00"]
    lines = [", ".join(hex_bytes[i:i + 16]) for i in range(0, len(hex_bytes), 16)]
    body = ",\n    ".join(lines)
    return f"static const char {symbol}[] = {{\n    {body}\n}};\n"


parts = [
    "/* AUTO-GENERATED from ../ui/ by firmware/scripts/bundle_ui.py — do not edit */",
    "#ifndef UI_ASSETS_GEN_H",
    "#define UI_ASSETS_GEN_H",
    "",
]
for filename, symbol in ASSETS:
    src = ui_dir / filename
    if not src.is_file():
        raise FileNotFoundError(f"Missing shared UI asset: {src}")
    parts.append(_format_c_array(symbol, src.read_bytes()))
parts.append("#endif /* UI_ASSETS_GEN_H */\n")

out_header.write_text("\n".join(parts), encoding="utf-8")
print(f"[bundle_ui] Generated {out_header} from {ui_dir}")
