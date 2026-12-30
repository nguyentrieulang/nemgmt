#!/usr/bin/env python3
"""Export the design documents (HLD, LLD) in docs/ to web pages in docs/web/.

Usage (from the project root):  python 00_quan-ly/scripts/xuat-web.py

Each docs/<name>.md becomes docs/web/<name>.html, plus docs/web/index.html.
The page holds the markdown text and renders it in the browser with marked and
mermaid loaded from a CDN, so viewing needs internet access; nothing from the
project is sent anywhere. docs/web/ is generated output and is not committed.
"""
import html
import os
import re
import sys
from datetime import datetime

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DOCS = os.path.join(ROOT, "docs")
OUT = os.path.join(DOCS, "web")

GROUPS = [
	("Kiến trúc và HLD", re.compile(r"^(ARCHITECTURE|DESIGN-.*)\.md$")),
	("Đề xuất kiến trúc (kiêm HLD)", re.compile(r"^DE-XUAT-KT-.*\.md$")),
	("LLD", re.compile(r"^LLD-.*\.md$")),
	("Báo cáo review thiết kế", re.compile(r"^BAO-CAO-review-.*\.md$")),
]

PAGE = """<!DOCTYPE html>
<html lang="vi">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>__TITLE__</title>
<style>
:root { --bg:#ffffff; --fg:#1f2328; --muted:#59636e; --line:#d1d9e0; --soft:#f6f8fa; --link:#0969da; }
@media (prefers-color-scheme: dark) {
  :root { --bg:#0d1117; --fg:#e6edf3; --muted:#9198a1; --line:#3d444d; --soft:#151b23; --link:#4493f8; }
}
* { box-sizing: border-box; }
body { margin:0; background:var(--bg); color:var(--fg); font:16px/1.6 "Segoe UI", system-ui, sans-serif; }
a { color:var(--link); text-decoration:none; } a:hover { text-decoration:underline; }
#layout { display:flex; align-items:flex-start; }
#toc { position:sticky; top:0; width:300px; flex:none; height:100vh; overflow:auto; padding:16px;
       border-right:1px solid var(--line); background:var(--soft); font-size:14px; }
#toc .home { display:block; font-weight:600; margin-bottom:12px; }
#toc a.h2 { display:block; padding:2px 0; }
#toc a.h3 { display:block; padding:1px 0 1px 14px; color:var(--muted); }
#doc { flex:1; min-width:0; max-width:1100px; padding:24px 40px 80px; }
h1 { font-size:1.9em; border-bottom:1px solid var(--line); padding-bottom:.3em; }
h2 { font-size:1.45em; border-bottom:1px solid var(--line); padding-bottom:.25em; margin-top:2em; }
h3 { font-size:1.2em; margin-top:1.6em; }
code { background:var(--soft); padding:.15em .35em; border-radius:4px; font:0.88em Consolas, "Cascadia Mono", monospace; }
pre { background:var(--soft); padding:14px; border-radius:6px; overflow:auto; border:1px solid var(--line); }
pre code { background:none; padding:0; }
.tablewrap { overflow-x:auto; margin:1em 0; }
table { border-collapse:collapse; font-size:.93em; }
th, td { border:1px solid var(--line); padding:6px 10px; vertical-align:top; text-align:left; }
th { background:var(--soft); }
blockquote { margin:1em 0; padding:.2em 1em; border-left:4px solid var(--line); color:var(--muted); }
.mermaid { background:#ffffff; border:1px solid var(--line); border-radius:6px; padding:12px; margin:1em 0;
           overflow-x:auto; text-align:center; }
.meta { color:var(--muted); font-size:13px; margin-bottom:8px; }
ul.files { list-style:none; padding:0; } ul.files li { padding:4px 0; }
ul.files small { color:var(--muted); margin-left:8px; }
@media (max-width: 900px) { #toc { display:none; } #doc { padding:16px; } }
@media print { #toc { display:none; } }
</style>
</head>
<body>
<div id="layout">
<nav id="toc"><a class="home" href="index.html">&larr; Danh sách tài liệu</a><div id="tocitems"></div></nav>
<main id="doc"><div class="meta">__META__</div><div id="content">Đang tải (cần mạng để nạp thư viện hiển thị)…</div></main>
</div>
<textarea id="src" hidden>__MD__</textarea>
<script src="https://cdn.jsdelivr.net/npm/marked@12/marked.min.js"></script>
<script src="https://cdn.jsdelivr.net/npm/mermaid@10/dist/mermaid.min.js"></script>
<script>
(function () {
  var content = document.getElementById('content');
  var src = document.getElementById('src').value;
  if (!window.marked) { content.innerHTML = '<pre></pre>'; content.firstChild.textContent = src; return; }
  content.innerHTML = marked.parse(src, { gfm: true });
  // Links between documents: X.md -> X.html
  content.querySelectorAll('a[href]').forEach(function (a) {
    var h = a.getAttribute('href');
    if (/^[^:\\/]+\\.md(#.*)?$/.test(h)) a.setAttribute('href', h.replace(/\\.md(#|$)/, '.html$1'));
  });
  content.querySelectorAll('table').forEach(function (t) {
    var w = document.createElement('div'); w.className = 'tablewrap';
    t.parentNode.insertBefore(w, t); w.appendChild(t);
  });
  var toc = document.getElementById('tocitems'), n = 0;
  content.querySelectorAll('h2, h3').forEach(function (h) {
    h.id = 's' + (++n);
    var a = document.createElement('a');
    a.href = '#' + h.id; a.className = h.tagName.toLowerCase(); a.textContent = h.textContent;
    toc.appendChild(a);
  });
  content.querySelectorAll('pre > code.language-mermaid').forEach(function (c) {
    var d = document.createElement('div'); d.className = 'mermaid'; d.textContent = c.textContent;
    c.parentNode.replaceWith(d);
  });
  if (window.mermaid) {
    mermaid.initialize({ startOnLoad: false, theme: 'default', securityLevel: 'strict' });
    mermaid.run({ querySelector: '.mermaid' });
  }
})();
</script>
</body>
</html>
"""


def first_title(text, fallback):
	for line in text.splitlines():
		if line.startswith("# "):
			return line[2:].strip()
	return fallback


def main():
	os.makedirs(OUT, exist_ok=True)
	names = sorted(f for f in os.listdir(DOCS) if f.endswith(".md"))
	now = datetime.now().strftime("%d/%m/%Y %H:%M")
	sections = []
	count = 0
	for label, pattern in GROUPS:
		items = []
		for name in names:
			if not pattern.match(name):
				continue
			path = os.path.join(DOCS, name)
			with open(path, encoding="utf-8") as f:
				text = f.read()
			title = first_title(text, name)
			mtime = datetime.fromtimestamp(os.path.getmtime(path))
			page = (PAGE.replace("__TITLE__", html.escape(title))
			        .replace("__META__", html.escape("docs/%s · xuất lúc %s" % (name, now)))
			        .replace("__MD__", html.escape(text, quote=False)))
			with open(os.path.join(OUT, name[:-3] + ".html"), "w", encoding="utf-8", newline="\n") as f:
				f.write(page)
			items.append((mtime, name, title))
			count += 1
		if items:
			items.sort(reverse=True)
			sections.append((label, items))
	md = ["# Tài liệu thiết kế ccplatform", "",
	      "Mới sửa gần nhất ở trên. Xuất lại: `python 00_quan-ly/scripts/xuat-web.py`.", ""]
	for label, items in sections:
		md += ["## " + label, ""]
		for mtime, name, title in items:
			md.append("- [%s](%s) · `%s` · sửa %s" % (title, name, name, mtime.strftime("%d/%m/%Y %H:%M")))
		md.append("")
	page = (PAGE.replace("__TITLE__", "Tài liệu thiết kế ccplatform")
	        .replace("__META__", html.escape("xuất lúc %s" % now))
	        .replace("__MD__", html.escape("\n".join(md), quote=False)))
	with open(os.path.join(OUT, "index.html"), "w", encoding="utf-8", newline="\n") as f:
		f.write(page)
	print("%d documents -> %s" % (count, os.path.join(OUT, "index.html")))
	return 0


if __name__ == "__main__":
	sys.exit(main())
