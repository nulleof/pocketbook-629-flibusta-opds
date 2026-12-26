"""Build the USB installation archive from a successful ARM build."""
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

root = Path("build")
app = root / "applications" / "BookFinder.app"
with app.open("rb") as binary:
    header = binary.read(20)
if header[:5] != b"\x7fELF\x01" or header[18:20] != b"\x28\x00":
    raise ValueError("Expected 32-bit ARM ELF")

Path("dist").mkdir(exist_ok=True)
with ZipFile("dist/BookFinder-PB629.zip", "w", ZIP_DEFLATED) as z:
    z.write(app, "applications/BookFinder.app")
    z.write(root / "applications/BookFinder/ca.pem", "applications/BookFinder/ca.pem")
    for library in ("openssl", "curl"):
        z.write(root / "https" / (library + "-license.txt"), "licenses/" + library + ".txt")
    z.write("vendor/minizip/LICENSE", "licenses/zlib.txt")
    z.write("vendor/minizip/unzip.h", "licenses/minizip-unzip.h")
    z.write("vendor/minizip/ioapi.h", "licenses/minizip-ioapi.h")
    z.write("INSTALL.txt")
