"""Builds the A5 manuals (PDF) from handbuch-de.html / manual-en.html with Microsoft Edge (or Chrome).

    python docs/build.py            # both languages
    python docs/build.py de         # only German

Two passes: the first print finds the page of every heading, the second fills in the
table of contents and the page references (<span class="ref" data-to="id"></span>).
Needs PyMuPDF (pip install pymupdf).
"""
import os, re, subprocess, sys, time

import pymupdf

DOCS = os.path.dirname(os.path.abspath(__file__))
BROWSERS = [r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Google\Chrome\Application\chrome.exe",
            "/usr/bin/chromium", "/usr/bin/google-chrome"]
JOBS = {"de": ("handbuch-de.html", "mallu-handbuch-de.pdf", "Bedienungsanleitung mallu Firmware"),
        "en": ("manual-en.html", "mallu-manual-en.pdf", "Operating Manual mallu firmware")}

ICONS = {
    "INFO": '<svg viewBox="0 0 20 20"><rect x="1" y="1" width="18" height="18" fill="none" stroke="#000" stroke-width="1.4"/>'
            '<circle cx="10" cy="5.3" r="1.6"/><path d="M7.5 8.5 H11 V15 H12.6 V16.4 H7.4 V15 H9 V10 H7.5 Z"/></svg>',
    "WARN": '<svg viewBox="0 0 20 20"><rect x="1" y="1" width="18" height="18" fill="none" stroke="#000" stroke-width="1.4"/>'
            '<path d="M8.6 3.6 H11.4 L10.9 12 H9.1 Z"/><circle cx="10" cy="15.2" r="1.6"/></svg>',
    "BOOK": '<svg viewBox="0 0 20 20"><rect x="1" y="1" width="18" height="18" fill="none" stroke="#000" stroke-width="1.4"/>'
            '<path d="M3.5 6 Q7 4.4 10 6.2 Q13 4.4 16.5 6 V15.5 Q13 14 10 15.6 Q7 14 3.5 15.5 Z M10 6.2 V15.6" fill="none" stroke="#000" stroke-width="1.1"/></svg>',
}


def browser():
    for b in BROWSERS:
        if os.path.exists(b):
            return b
    sys.exit("Edge/Chrome not found")


def render(html, pdf):
    start = time.time()
    tmp = os.path.join(DOCS, "_build.html")
    with open(tmp, "w", encoding="utf-8") as f:
        f.write(html)
    subprocess.run([browser(), "--headless", "--disable-gpu", "--no-pdf-header-footer",
                    "--print-to-pdf=" + pdf, "file:///" + tmp.replace("\\", "/")],
                   check=True, capture_output=True)
    # Edge can hand the job to a background process and return before the PDF exists: wait for it
    for _ in range(600):
        if os.path.exists(pdf) and os.path.getmtime(pdf) > start:
            size = os.path.getsize(pdf)
            time.sleep(0.5)
            if size > 0 and size == os.path.getsize(pdf):
                break
        time.sleep(0.1)
    else:
        sys.exit("browser wrote no PDF: " + pdf)
    os.remove(tmp)


def prepare(src, foot):
    html = open(os.path.join(DOCS, src), encoding="utf-8").read()
    css = open(os.path.join(DOCS, "manual.css"), encoding="utf-8").read().replace("__FOOT__", foot)
    html = html.replace('<link rel="stylesheet" href="manual.css">', "<style>\n" + css + "</style>")
    for name in ("radio", "display"):
        svg = open(os.path.join(DOCS, name + ".svg"), encoding="utf-8").read()
        html = html.replace("<!--%s-->" % name.upper(), svg)
        if name == "radio":   # drawing without the numbered callouts (cover)
            html = html.replace("<!--RADIO-PLAIN-->", svg[:svg.index("<!-- callouts -->")] + "</svg>")
    for k, svg in ICONS.items():
        html = html.replace("<!--I-%s-->" % k, '<div class="ic">' + svg + "</div>")
        html = html.replace("<!--S-%s-->" % k, '<span class="ic" style="display:inline-block;width:5mm">' + svg + "</span>")

    # every h1/h2 gets an id; the table of contents lists them
    n = [0]
    def ids(m):
        tag, attrs = m.group(1), m.group(2)
        if 'id="' not in attrs:
            n[0] += 1
            attrs += ' id="s%d"' % n[0]
        return "<%s%s>" % (tag, attrs)
    html = re.sub(r"<(h[12])((?:\s[^>]*)?)>", ids, html)
    heads = re.findall(r'<(h[12])[^>]*id="([^"]+)"[^>]*>(.*?)</h[12]>', html, re.S)
    return html, [(t, i, re.sub(r"<[^>]+>", "", txt).strip()) for t, i, txt in heads
                  if 'class="notoc' not in txt]


def fill(html, heads, pages, marks):
    toc = []
    for tag, hid, text in heads:
        if hid == "toc":
            continue
        cls = "h" if tag == "h1" else "s"
        toc.append('<div class="%s"><span class="t">%s</span><span class="d"></span><span class="p">%s</span></div>'
                   % (cls, text, pages.get(hid, "00")))
    html = html.replace("<!--TOC-->", '<div class="toc">' + "\n".join(toc) + "</div>")
    html = re.sub(r'<span class="ref" data-to="([^"]+)"></span>',
                  lambda m: '<span class="ref"><i></i>%s</span>' % pages.get(m.group(1), "00"), html)
    if marks:   # invisible markers to find the pages
        html = re.sub(r'(<(h[123]|span|div|p|figure|table|td)[^>]*\sid="([^"]+)"[^>]*>)',
                      lambda m: m.group(1) + '<span class="mk">@@%s@@</span>' % m.group(3), html)
    return html


def build(lang):
    src, out, foot = JOBS[lang]
    html, heads = prepare(src, foot)
    pdf = os.path.join(DOCS, out)
    render(fill(html, heads, {}, True), pdf)
    pages = {}
    doc = pymupdf.open(pdf)
    for i, page in enumerate(doc):
        for hid in re.findall(r"@@([^@]+)@@", page.get_text()):
            pages.setdefault(hid, str(i + 1))
    doc.close()
    render(fill(html, heads, pages, False), pdf)
    doc = pymupdf.open(pdf)
    missing = sorted(set(re.findall(r'data-to="([^"]+)"', html)) - set(pages))
    print("%s: %d pages%s" % (out, len(doc), ("  MISSING REFS: " + ", ".join(missing)) if missing else ""))


if __name__ == "__main__":
    for lang in (sys.argv[1:] or ["de", "en"]):
        build(lang)
