"""CLI entry point: python3 -m fusiongram."""
from __future__ import annotations

import argparse
from fusiongram.protocol import FTM300DClient, MockUsbTransport
from fusiongram.server import run_server


def main() -> int:
    ap = argparse.ArgumentParser(description="FusionGram Web UI & FTM-300D USB Host bridge")
    ap.add_argument("--host", default="0.0.0.0", help="Bind address (default: 0.0.0.0)")
    ap.add_argument("--port", type=int, default=8080, help="HTTP port (default: 8080)")
    ap.add_argument(
        "--mock",
        choices=["verified", "unverified", "disconnected"],
        default=None,
        help="Run against an in-memory mock FTM-300D for local UI testing",
    )
    args = ap.parse_args()
    client = FTM300DClient(MockUsbTransport(mode=args.mock)) if args.mock else FTM300DClient()
    run_server(host=args.host, port=args.port, client=client)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
