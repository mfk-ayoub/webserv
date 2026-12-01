#!/usr/bin/env python3
"""
CGI Cookie Demo - Shows cookie setting and reading
Per CGI/1.1 specification, demonstrates HTTP_COOKIE and Set-Cookie handling.

Test with:
  curl http://localhost:8080/cgi-bin/cookie_demo.py
  curl -b "user=alice; session=abc123" http://localhost:8080/cgi-bin/cookie_demo.py
"""
import os
import sys

def main():
    # Read existing cookies from HTTP_COOKIE environment variable
    http_cookie = os.environ.get('HTTP_COOKIE', '')
    cookies = {}
    
    if http_cookie:
        for pair in http_cookie.split('; '):
            if '=' in pair:
                name, value = pair.split('=', 1)
                cookies[name.strip()] = value.strip()
    
    # Set cookies in response
    print("Content-Type: text/html")
    print("Set-Cookie: visit_count=1; Path=/; Max-Age=3600")
    print("Set-Cookie: server=webserv; Path=/")
    print()  # End of headers
    
    # HTML output
    print("""<!DOCTYPE html>
<html>
<head><title>Cookie Demo</title></head>
<body>
<h1>CGI Cookie Demonstration</h1>

<h2>Received Cookies</h2>
<table border="1">
<tr><th>Name</th><th>Value</th></tr>""")
    
    if cookies:
        for name, value in cookies.items():
            print(f"<tr><td>{name}</td><td>{value}</td></tr>")
    else:
        print("<tr><td colspan='2'><em>No cookies received</em></td></tr>")
    
    print("""</table>

<h2>Raw HTTP_COOKIE</h2>
<pre>{}</pre>

<h2>Set-Cookie Headers Sent</h2>
<ul>
<li><code>Set-Cookie: visit_count=1; Path=/; Max-Age=3600</code></li>
<li><code>Set-Cookie: server=webserv; Path=/</code></li>
</ul>

<h2>Environment Variables</h2>
<pre>""".format(http_cookie if http_cookie else "(empty)"))
    
    for key in sorted(os.environ.keys()):
        if key.startswith(('HTTP_', 'CONTENT_', 'REQUEST_', 'SCRIPT_', 'PATH_', 'QUERY_', 'SERVER_', 'REMOTE_')):
            print(f"{key}={os.environ[key]}")
    
    print("""</pre>
</body>
</html>""")

if __name__ == "__main__":
    main()
