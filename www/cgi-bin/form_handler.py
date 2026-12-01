#!/usr/bin/env python3
"""
CGI Form Handler - Demonstrates POST form processing
Per subject requirements: handle forms and multipart/form-data

Test with:
  # URL-encoded form:
  curl -X POST -d "name=Alice&email=alice@example.com" http://localhost:8080/cgi-bin/form_handler.py
  
  # Multipart form (file upload):
  curl -X POST -F "name=Bob" -F "file=@test.txt" http://localhost:8080/cgi-bin/form_handler.py
"""
import os
import sys
import cgi
import cgitb
cgitb.enable()

def main():
    method = os.environ.get('REQUEST_METHOD', 'GET')
    content_type = os.environ.get('CONTENT_TYPE', '')
    
    print("Content-Type: text/html")
    print()
    
    print("""<!DOCTYPE html>
<html>
<head><title>Form Handler</title></head>
<body>
<h1>CGI Form Handler</h1>
""")
    
    if method == 'GET':
        # Show form
        print("""
<h2>Submit Form (URL-encoded)</h2>
<form method="post">
    <label>Name: <input type="text" name="name"></label><br><br>
    <label>Email: <input type="email" name="email"></label><br><br>
    <input type="submit" value="Submit">
</form>

<h2>Upload File (multipart/form-data)</h2>
<form method="post" enctype="multipart/form-data">
    <label>Description: <input type="text" name="description"></label><br><br>
    <label>File: <input type="file" name="file"></label><br><br>
    <input type="submit" value="Upload">
</form>
""")
    else:
        # Process form data
        print(f"<h2>Form Data Received</h2>")
        print(f"<p><strong>Method:</strong> {method}</p>")
        print(f"<p><strong>Content-Type:</strong> {content_type}</p>")
        
        form = cgi.FieldStorage()
        
        print("<h3>Fields:</h3>")
        print("<table border='1'><tr><th>Name</th><th>Value</th><th>Type</th></tr>")
        
        for key in form.keys():
            item = form[key]
            if isinstance(item, list):
                for subitem in item:
                    show_field(key, subitem)
            else:
                show_field(key, item)
        
        print("</table>")
    
    print("""
<h2>Environment</h2>
<pre>""")
    for key in sorted(os.environ.keys()):
        if key.startswith(('HTTP_', 'CONTENT_', 'REQUEST_', 'SCRIPT_', 'PATH_', 'QUERY_', 'SERVER_', 'REMOTE_')):
            print(f"{key}={os.environ[key]}")
    print("""</pre>
</body>
</html>""")

def show_field(name, item):
    if hasattr(item, 'filename') and item.filename:
        # File upload
        content = item.file.read()
        print(f"<tr><td>{name}</td><td>File: {item.filename} ({len(content)} bytes)</td><td>file</td></tr>")
    elif hasattr(item, 'value'):
        print(f"<tr><td>{name}</td><td>{item.value}</td><td>string</td></tr>")
    else:
        print(f"<tr><td>{name}</td><td>{item}</td><td>other</td></tr>")

if __name__ == "__main__":
    main()
