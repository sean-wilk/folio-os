import struct
import sys
import zlib
from html import escape
from pathlib import Path
from xml.etree import ElementTree
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile

chapters = [
    (
        "The last boat",
        """The ferry arrived at the north pier at nine on the dot. Every window was lit. Nobody came down the gangway.

I put down the tins of paint I’d been carrying and went aboard to find Kit. He was in the wheelhouse, writing on the back of a tide table.

“You’ve forgotten the passengers,” I said.

Kit looked past me at the harbour wall. “I’ve brought the library.”

Below deck the benches had been replaced with wooden shelves. The first book I took down was a guide to the birds of the estuary. A bus ticket marked the page about swifts. In the margin somebody had drawn a little house with three chimneys.

It was my house.

I turned the page. There was the same house again, this time in winter. Two chimneys gave off a faint blue smoke. At the garden gate stood a woman in a dark coat, holding a parcel.

I knew that coat. We had given it to the charity shop when my mother died, eleven years ago.""",
    ),
    (
        "The return slip",
        """The last time I’d seen my mother’s handwriting it was on a label tied to a jar of damson jam. She wrote in capitals, except for a small, very decisive letter e.

On the return slip inside the back cover she’d written my name.

Kit came down the stairs with tea and a packet of biscuits. He took the little green book from me, found the drawing and turned it sideways.

“See that?” he said.

At the very edge of the picture, beyond the gate, a thin pencil line ran from the road all the way down to the shore. It ended in an arrow at a place I knew well. We’d spent entire summers there, picking bits of sea glass out of the shingle.

Underneath, in her careful letters, she’d written LOW WATER.

I checked my watch. We had twenty minutes.

Kit found a torch in the locker and handed me his spare pair of boots. I left the paint tins on the pier. We went down the steps two at a time.""",
    ),
    (
        "Low water",
        """The tide had pulled back far enough to expose the foot of the old sea wall. Low on the stones, almost hidden beneath a curtain of weed, was a brass ring.

We pulled. A square door opened in the wall.

Inside was a dry shelf just wide enough for a parcel. The brown paper had softened at the corners, but the string was still tied in the complicated knot my mother used for everything from birthday presents to runner beans.

I unwrapped a small red notebook. It was full of drawings, one to a page. A window on a wet morning. A blackbird in the pear tree. A man carrying two tins of paint along a pier.

On the last page she’d drawn the ferry heading out to sea, riding high in the water. There was a blank space beside it.

Kit lent me his pencil.

I drew the two of us on the upper deck, a little smaller than we should have been, leaning over the rail to watch the swifts come home.""",
    ),
]
out = Path(sys.argv[1])


def html(title, body):
    return f'<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops" lang="en"><head><title>{escape(title)}</title></head><body>{body}</body></html>'


with ZipFile(out, "w", compression=ZIP_DEFLATED) as z:
    z.writestr("mimetype", "application/epub+zip", compress_type=ZIP_STORED)
    z.writestr(
        "META-INF/container.xml",
        '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="book.opf" media-type="application/oebps-package+xml"/></rootfiles></container>',
    )
    nav = manifest = spine = ""
    if "--cover" in sys.argv:
        # A self-contained grayscale test image with a known horizon and sun.
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

        def ink(x, y):
            if y < 210:
                if (x - 141)**2 + (y - 83)**2 < 40**2:
                    return 255
                if y > 130 + abs(x - 55) // 2 and x < 160:
                    return 14
                if y > 187 - (x-110)//3:
                    return 55
                return 130 + y // 2
            return 240 if (y + (x//16)%3)%17 < 2 else 16

        lines = b"".join(b"\x00" + bytes(ink(x, y) for x in range(224)) for y in range(328))
        z.writestr("art/front.png", b"\x89PNG\r\n\x1a\n" +
                   chunk(b"IHDR", struct.pack(">IIBBBBB", 224, 328, 8, 0, 0, 0, 0)) +
                   chunk(b"IDAT", zlib.compress(lines)) + chunk(b"IEND", b""))
        manifest = '<item id="jacket" properties="cover-image" href="art/front.png" media-type="image/png"/>'

    for i, (title, paragraphs) in enumerate(chapters, 1):
        body = f"<h1>{i}. {title}</h1>" + "".join(
            "<p>" + escape(p) + "</p>" for p in paragraphs.split("\n\n")
        )
        sub = ""
        if i == 1 and "--cover" in sys.argv:
            body += "<p>" + "Over the sea. " * 120 + "</p>"
            body += '<h2 id="harbour">The harbour</h2><p>The boats return.</p>'
            sub = '<ol><li><a href="ch1.xhtml#harbour">The harbour</a></li></ol>'
        z.writestr(f"ch{i}.xhtml", html(title, body))
        nav += f'<li><a href="ch{i}.xhtml">{title}</a>{sub}</li>'
        manifest += (
            f'<item id="ch{i}" href="ch{i}.xhtml" media-type="application/xhtml+xml"/>'
        )
        spine += f'<itemref idref="ch{i}"/>'
    z.writestr(
        "nav.xhtml",
        html(
            "Low Water", f'<nav epub:type="toc"><h1>Low Water</h1><ol>{nav}</ol></nav>'
        ),
    )
    z.writestr(
        "book.opf",
        f"""<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
    <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Low Water</dc:title><dc:creator>Folio</dc:creator><dc:identifier id="id">urn:uuid:6b683ef6-5041-495e-9afc-7e39677e137e</dc:identifier><dc:language>en</dc:language><meta property="dcterms:modified">2026-12-29T09:40:00Z</meta></metadata>
    <manifest><item id="nav" properties="nav" href="nav.xhtml" media-type="application/xhtml+xml"/>{manifest}</manifest>
    <spine>{spine}</spine></package>""",
    )
with ZipFile(out) as z:
    assert z.testzip() is None
    for name in z.namelist()[1:]:
        if not name.endswith(".png"):
            ElementTree.fromstring(z.read(name))
print(out.name, out.stat().st_size, "bytes, XML OK")
