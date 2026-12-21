#!/usr/bin/env python3
"""Sends a TRex profile out of port 0 for a fixed time, then returns.

Usage: bench_trex.py <trex api dir> <server> <profile.py> <mult> <seconds>
"""

import sys

api_dir, server, profile, mult, seconds = sys.argv[1:6]
sys.path.insert(0, api_dir)

from trex.stl.api import STLClient, STLProfile  # noqa: E402

PORT = 0

client = STLClient(server=server)
client.connect()
try:
    # force: take the port even if a trex-console still holds it
    client.acquire(ports=[PORT], force=True)
    client.reset(ports=[PORT])
    client.add_streams(STLProfile.load_py(profile).get_streams(), ports=[PORT])
    client.start(ports=[PORT], mult=mult, duration=int(seconds))
    client.wait_on_traffic(ports=[PORT])
finally:
    client.disconnect()
