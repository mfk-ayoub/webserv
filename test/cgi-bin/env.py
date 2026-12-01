#!/usr/bin/env python3
# CGI script that prints environment variables

import os

print("Content-Type: text/plain")
print("")

# Print CGI/1.1 required environment variables
env_vars = [
    'REQUEST_METHOD',
    'QUERY_STRING',
    'CONTENT_LENGTH',
    'CONTENT_TYPE',
    'SCRIPT_NAME',
    'SCRIPT_FILENAME',
    'PATH_INFO',
    'SERVER_PROTOCOL',
    'SERVER_NAME',
    'SERVER_PORT',
    'REMOTE_ADDR'
]

for var in env_vars:
    value = os.environ.get(var, '(not set)')
    print(f"{var}={value}")

# Print HTTP_* headers
print("\nHTTP Headers:")
for key, value in sorted(os.environ.items()):
    if key.startswith('HTTP_'):
        print(f"{key}={value}")
