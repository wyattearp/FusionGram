"""CLI entry point: python3 -m fusiongram."""
from __future__ import annotations

import argparse
from fusiongram.server import run_server


def main() -> int:
    ap = argparse.ArgumentParser(description="FusionGram Web UI & FTM-300D USB Host bridge")
    ap.add_argument("--host", default="0.0.0.0", help="Bind address (default: 0.0.0.0)")
    ap.add_argument("--port", type=int, default=8080, help="HTTP port (default: 8080)")
    args = ap.parse_args()
    run_server(host=args.host, port=args.port)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
