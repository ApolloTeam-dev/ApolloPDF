#!/usr/bin/env python3
"""Generate the ApolloPDF speed test set into tests/pdf/ with a host mutool.

The documents are generated, so the repository carries no third-party
content. Usage: tools/make-testset.py <host mutool>
(build one with: make -C mupdf build=release OUT=../build/host tools)
"""
import os, random, subprocess, sys, tempfile, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "tests", "pdf")
WORDS = ("apollo vampire core register memory display screen pixel frame "
         "render cache stream page window icon module library device driver "
         "signal message task stack vector scale zoom fit width height colour "
         "font glyph table chapter section figure value result measure time "
         "speed system update release board flash card network serial").split()


def para(rng, n):
    s = " ".join(rng.choice(WORDS) for _ in range(n))
    return s[0].upper() + s[1:] + "."


def manual_html(chapters, rng):
    out = ["<html><body>"]
    for c in range(1, chapters + 1):
        out.append(f"<h1>Chapter {c}</h1>")
        for s in range(1, 4):
            out.append(f"<h2>{c}.{s} {rng.choice(WORDS).title()} {rng.choice(WORDS)}</h2>")
            for _ in range(4):
                out.append(f"<p>{para(rng, rng.randint(40, 90))}</p>")
            out.append("<ul>" + "".join(f"<li>{para(rng, 8)}</li>" for _ in range(4)) + "</ul>")
            if s == 2:
                rows = "".join(
                    "<tr>" + "".join(f"<td>{rng.randint(0, 99999)}</td>" for _ in range(4)) + "</tr>"
                    for _ in range(6))
                out.append("<table border='1'><tr><th>Core</th><th>Cycles</th><th>Bytes</th>"
                           f"<th>Time</th></tr>{rows}</table>")
    out.append("</body></html>")
    return "\n".join(out)


def vector_svg(rng):
    shapes = []
    for _ in range(3000):
        x, y = rng.uniform(0, 595), rng.uniform(0, 842)
        col = "#%06x" % rng.randint(0, 0xFFFFFF)
        if rng.random() < 0.5:
            shapes.append(f"<circle cx='{x:.1f}' cy='{y:.1f}' r='{rng.uniform(2, 30):.1f}' "
                          f"fill='{col}' fill-opacity='0.6'/>")
        else:
            shapes.append(f"<line x1='{x:.1f}' y1='{y:.1f}' x2='{rng.uniform(0, 595):.1f}' "
                          f"y2='{rng.uniform(0, 842):.1f}' stroke='{col}' stroke-width='0.7'/>")
    return ("<svg xmlns='http://www.w3.org/2000/svg' width='595' height='842' "
            "viewBox='0 0 595 842'>" + "".join(shapes) + "</svg>")


def epub(path, rng):
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip")
        z.writestr("META-INF/container.xml",
                   "<?xml version='1.0'?><container version='1.0' "
                   "xmlns='urn:oasis:names:tc:opendocument:xmlns:container'><rootfiles>"
                   "<rootfile full-path='book.opf' media-type='application/oebps-package+xml'/>"
                   "</rootfiles></container>")
        items, spine = [], []
        for i in range(1, 6):
            body = "".join(f"<p>{para(rng, 60)}</p>" for _ in range(20))
            z.writestr(f"ch{i}.xhtml",
                       "<?xml version='1.0'?><html xmlns='http://www.w3.org/1999/xhtml'>"
                       f"<head><title>Chapter {i}</title></head><body><h1>Chapter {i}</h1>"
                       f"{body}</body></html>")
            items.append(f"<item id='c{i}' href='ch{i}.xhtml' media-type='application/xhtml+xml'/>")
            spine.append(f"<itemref idref='c{i}'/>")
        z.writestr("book.opf",
                   "<?xml version='1.0'?><package xmlns='http://www.idpf.org/2007/opf' "
                   "version='2.0' unique-identifier='id'><metadata "
                   "xmlns:dc='http://purl.org/dc/elements/1.1/'><dc:title>ApolloPDF EPUB test"
                   "</dc:title><dc:identifier id='id'>apollopdf-test</dc:identifier>"
                   "<dc:language>en</dc:language></metadata><manifest>" + "".join(items) +
                   "</manifest><spine>" + "".join(spine) + "</spine></package>")


def run(*args):
    subprocess.run(args, check=True)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    mutool = os.path.abspath(sys.argv[1])
    os.makedirs(OUT, exist_ok=True)
    rng = random.Random(1080)
    with tempfile.TemporaryDirectory() as tmp:
        h = os.path.join(tmp, "manual.html")
        open(h, "w").write(manual_html(12, rng))
        run(mutool, "convert", "-o", os.path.join(OUT, "text-manual.pdf"), h)
        # PDF 1.5+ with object streams and compressed xref
        run(mutool, "clean", "-gggg", "-z", "-Z", os.path.join(OUT, "text-manual.pdf"),
            os.path.join(OUT, "objstm.pdf"))
        h = os.path.join(tmp, "long.html")
        open(h, "w").write(manual_html(110, rng))
        run(mutool, "convert", "-o", os.path.join(OUT, "long.pdf"), h)
        s = os.path.join(tmp, "vector.svg")
        open(s, "w").write(vector_svg(rng))
        run(mutool, "convert", "-o", os.path.join(OUT, "vector.pdf"), s)
        # a "scanned" document: pages as greyscale JPEG images
        run(mutool, "draw", "-q", "-r", "150", "-c", "gray", "-o",
            os.path.join(tmp, "scan%02d.pnm"), os.path.join(OUT, "text-manual.pdf"), "1-6")
        cbz = os.path.join(OUT, "scanned.cbz")
        with zipfile.ZipFile(cbz, "w") as z:
            for i in range(1, 7):
                pnm = os.path.join(tmp, "scan%02d.pnm" % i)
                jpg = os.path.join(tmp, "scan%02d.jpg" % i)
                run("sips", "-s", "format", "jpeg", "-s", "formatOptions", "70", pnm,
                    "--out", jpg)
                z.write(jpg, "scan%02d.jpg" % i)
        run(mutool, "convert", "-o", os.path.join(OUT, "scanned.pdf"), cbz)
        epub(os.path.join(OUT, "book.epub"), rng)
    for f in sorted(os.listdir(OUT)):
        print("%-16s %9d bytes" % (f, os.path.getsize(os.path.join(OUT, f))))


if __name__ == "__main__":
    main()
