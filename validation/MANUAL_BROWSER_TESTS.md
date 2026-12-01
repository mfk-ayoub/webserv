# Manual Browser Testing Guide

This guide provides step-by-step instructions for manually testing webserv functionality using a web browser. These tests complement the automated CLI tests and verify real-world usability.

---

## Prerequisites

1. Build the server: `make`
2. Start with full config: `./build/webserv config/full.toml`
3. Default port: `8080` (adjust URLs if using different port)

---

## Test Categories

### 1. Static File Serving

#### Test 1.1: Basic HTML Page
1. Open browser to: `http://localhost:8080/`
2. **Expected**: Welcome page or index.html content
3. **Verify**: Page loads, no errors in browser console

#### Test 1.2: CSS/JS Loading
1. Open: `http://localhost:8080/` (page with CSS/JS)
2. **Expected**: Styles applied, JavaScript functional
3. **Verify**: Check Network tab - all resources return 200

#### Test 1.3: Image Files
1. Open: `http://localhost:8080/files/` (if directory listing enabled)
2. Click on an image file (PNG, JPG)
3. **Expected**: Image displays correctly
4. **Verify**: Image not corrupted, correct dimensions

#### Test 1.4: Large File Download
1. Open: `http://localhost:8080/files/video.mp4`
2. **Expected**: Video plays or downloads
3. **Verify**: File not corrupted, playable

---

### 2. Directory Listing (Autoindex)

#### Test 2.1: Directory with Listing Enabled
1. Navigate to a directory with `autoindex = true`
2. **Expected**: Directory listing page with file links
3. **Verify**: 
   - Parent directory link (`../`) works
   - File links are clickable and work
   - Folders show folder icon, files show file icon

#### Test 2.2: Directory without Index File
1. Remove `index.html` from a directory
2. Navigate to that directory
3. **Expected**: 
   - If `autoindex = true`: Directory listing
   - If `autoindex = false`: 403 Forbidden

#### Test 2.3: Index File Priority
1. Ensure directory has `index.html` and `autoindex = true`
2. Navigate to directory
3. **Expected**: Serves `index.html`, NOT directory listing

---

### 3. File Upload

#### Test 3.1: Simple Form Upload
1. Create HTML form:
```html
<form action="/upload/test.txt" method="POST" enctype="text/plain">
    <textarea name="content">Hello World</textarea>
    <button type="submit">Upload</button>
</form>
```
2. Submit form
3. **Expected**: 201 Created response
4. **Verify**: File exists in upload directory

#### Test 3.2: Raw File Upload (via curl in terminal)
```bash
curl -X POST -H "Content-Type: application/octet-stream" \
     --data-binary @localfile.txt \
     http://localhost:8080/upload/myfile.txt
```
**Expected**: 201 Created, file accessible via GET

#### Test 3.3: Large File Upload
1. Upload a file > 1MB (ensure `max_body_size` allows)
2. **Expected**: 201 Created
3. **Verify**: Downloaded file matches original (compare MD5)

#### Test 3.4: Upload Size Limit
1. Upload file larger than `max_body_size`
2. **Expected**: 413 Payload Too Large

---

### 4. CGI Execution

#### Test 4.1: Python CGI Script
1. Create `www/cgi-bin/test.py`:
```python
#!/usr/bin/env python3
print("Content-Type: text/html")
print()
print("<h1>CGI Works!</h1>")
```
2. Make executable: `chmod +x www/cgi-bin/test.py`
3. Open: `http://localhost:8080/cgi-bin/test.py`
4. **Expected**: "CGI Works!" displayed

#### Test 4.2: CGI with Query String
1. Open: `http://localhost:8080/cgi-bin/test.py?name=John&age=30`
2. **Expected**: Script can access QUERY_STRING environment variable

#### Test 4.3: CGI POST Form
1. Create form pointing to CGI script
2. Submit form with POST data
3. **Expected**: CGI receives body via stdin

#### Test 4.4: CGI Error Handling
1. Request non-existent CGI script
2. **Expected**: 404 Not Found
3. Request script that exits with error
4. **Expected**: 502 Bad Gateway

---

### 5. Redirects

#### Test 5.1: 301 Permanent Redirect
1. Configure route with `redirect_to` and `redirect_code = 301`
2. Navigate to that path
3. **Expected**: Browser redirects to target URL
4. **Verify**: Network tab shows 301 status

#### Test 5.2: 302 Temporary Redirect
1. Configure with `redirect_code = 302`
2. **Expected**: Redirect works, browser doesn't cache

---

### 6. Error Pages

#### Test 6.1: 404 Not Found
1. Navigate to: `http://localhost:8080/nonexistent-page`
2. **Expected**: 404 error page
3. **Verify**: Custom error page if configured, else default

#### Test 6.2: 405 Method Not Allowed
1. Try POST to GET-only route (use browser dev tools or curl)
2. **Expected**: 405 Method Not Allowed

#### Test 6.3: 403 Forbidden
1. Navigate to directory with `autoindex = false` and no index
2. **Expected**: 403 Forbidden

---

### 7. DELETE Method

#### Test 7.1: Delete Uploaded File
```bash
# First upload
curl -X POST --data "content" http://localhost:8080/upload/deleteme.txt

# Then delete
curl -X DELETE http://localhost:8080/upload/deleteme.txt
```
**Expected**: 204 No Content, file removed

#### Test 7.2: Delete Non-existent File
```bash
curl -X DELETE http://localhost:8080/upload/nonexistent.txt
```
**Expected**: 404 Not Found

---

### 8. Multiple Servers/Ports

#### Test 8.1: Different Ports
1. Configure multiple `[[server]]` blocks with different ports
2. Access each port
3. **Expected**: Each serves its configured content

#### Test 8.2: Virtual Hosts (if implemented)
1. Configure different `server_name` values
2. Access via different Host headers
3. **Verify**: Correct server block handles each request

---

### 9. Stress Testing (Browser)

#### Test 9.1: Multiple Tabs
1. Open 10+ tabs to the same page
2. Refresh all rapidly
3. **Expected**: All pages load, no errors

#### Test 9.2: Concurrent Downloads
1. Start multiple large file downloads simultaneously
2. **Expected**: All complete successfully

#### Test 9.3: Mixed Operations
1. While downloading a large file:
   - Upload another file
   - Run CGI scripts
   - Browse directories
2. **Expected**: All operations complete correctly

---

### 10. Edge Cases

#### Test 10.1: URL Encoding
1. Navigate to: `http://localhost:8080/file%20with%20spaces.txt`
2. **Expected**: Correctly decodes and serves file

#### Test 10.2: Path Traversal Protection
1. Try: `http://localhost:8080/../../../etc/passwd`
2. **Expected**: 403 Forbidden or 404 (NOT file contents)

#### Test 10.3: Long URLs
1. Create URL with very long path (1000+ chars)
2. **Expected**: 404 or 414 (URI Too Long), no crash

#### Test 10.4: Special Characters in Filenames
1. Upload/access files with names containing: `@`, `#`, `$`, `%`, `+`
2. **Expected**: Handled correctly or sanitized

---

## Browser Developer Tools Checks

### Network Tab
- Verify correct HTTP status codes
- Check Content-Type headers match file types
- Verify Content-Length for downloads
- Check Connection: close for HTTP/1.0

### Console Tab
- No JavaScript errors from missing resources
- No CORS errors (for same-origin requests)

### Response Headers
- `Server: webserv/1.0`
- Correct `Content-Type` for each resource
- `Location` header present for redirects

---

## Test Report Template

```
Date: ___________
Tester: ___________
Config: ___________

| Test ID | Test Name              | Expected | Actual | Pass/Fail |
|---------|------------------------|----------|--------|-----------|
| 1.1     | Basic HTML Page        |          |        |           |
| 1.2     | CSS/JS Loading         |          |        |           |
| ...     | ...                    |          |        |           |

Notes:
_____________________________
```

---

## Quick Sanity Check (5-minute test)

1. ✅ Homepage loads (`/`)
2. ✅ Static file serves (`/files/something.txt`)
3. ✅ Directory listing works (`/files/`)
4. ✅ 404 for missing files (`/nonexistent`)
5. ✅ CGI executes (`/cgi-bin/test.py`)
6. ✅ Upload works (`curl -X POST ...`)
7. ✅ Delete works (`curl -X DELETE ...`)
8. ✅ Large file downloads correctly (`/files/video.mp4`)
