#!/usr/bin/env python3
# CGI script that parses query string

import os
import urllib.parse

print("Content-Type: text/plain")
print("")

query = os.environ.get('QUERY_STRING', '')
print(f"Query string: {query}")

if query:
    params = urllib.parse.parse_qs(query)
    print("\nParsed parameters:")
    for key, values in params.items():
        print(f"  {key} = {values}")
else:
    print("No query parameters")
