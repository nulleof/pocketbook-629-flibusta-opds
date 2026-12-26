from zipfile import ZipFile, ZIP_DEFLATED
from pathlib import Path

root = Path("build")
fb = b'<?xml version="1.0"?><FictionBook><body><p>Test</p></body></FictionBook>'
(root / "test.fb2").write_bytes(fb)
with ZipFile(root / "test.fb2.zip", "w", ZIP_DEFLATED) as z:
    z.writestr("test.fb2", fb)
with ZipFile(root / "test.epub", "w") as z:
    z.writestr("mimetype", "application/epub+zip")
    z.writestr("META-INF/container.xml", "<container/>")
    z.writestr("book.opf", "<package/>")
data = bytearray((root / "test.fb2.zip").read_bytes())
data[43] ^= 16
(root / "broken.zip").write_bytes(data)
