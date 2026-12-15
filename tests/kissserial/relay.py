#!/usr/bin/env python3
"""A virtual null-modem cable for the tests: two pseudo terminals, what is written to one comes out of the other.
Prints the names of the two slave ends (one line each), then relays until it is killed."""
import os, pty, select, sys, tty

ends = []
for _ in range(2):
    master, slave = pty.openpty()
    tty.setraw(slave)            # no echo and no character translation on the way
    ends.append((master, slave, os.ttyname(slave)))
print(ends[0][2], flush=True)
print(ends[1][2], flush=True)
masters = [ends[0][0], ends[1][0]]
while True:
    ready, _, _ = select.select(masters, [], [])
    for m in ready:
        try:
            data = os.read(m, 4096)
        except OSError:
            continue
        if data:
            os.write(masters[1] if m == masters[0] else masters[0], data)
