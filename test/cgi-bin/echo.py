#!/usr/bin/env python3
# CGI script that echoes request body

import sys

print("Content-Type: text/plain")
print("")

# Read from stdin and echo
body = sys.stdin.read()
print(f"Received {len(body)} bytes:")
print(body)
