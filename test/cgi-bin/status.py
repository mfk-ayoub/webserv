#!/usr/bin/env python3
# CGI script that returns custom status code

import os

# Get status from query string
query = os.environ.get('QUERY_STRING', '')
status = 200

if 'status=' in query:
    try:
        status = int(query.split('status=')[1].split('&')[0])
    except:
        status = 200

print(f"Status: {status}")
print("Content-Type: text/plain")
print("")
print(f"Custom status code: {status}")
