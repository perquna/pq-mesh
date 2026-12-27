"""mkdocs hook: puts the PQ-mesh documents from docs/ on the PQ-mesh site.

The documents stay in one place, readable on GitHub too. Here they get a short
page name, and links between them follow; a link to any other file of the
repository goes to GitHub.
"""

import posixpath
import re
from pathlib import Path

from mkdocs.structure.files import File

ROOT = Path(__file__).resolve().parent.parent
BLOB = "https://github.com/perquna/pq-mesh/blob/dmc-dev/"
PAGES = {
    "docs/pqmesh_owner_guide.md": "flash.md",
    "docs/pqmesh_manual.md": "manual.md",
    "docs/packet_filter_reference.md": "filter-reference.md",
    "docs/cli_commands.md": "commands.md",
    "PQMESH_CHANGELOG.md": "changelog.md",
}
LINK = re.compile(r"\]\(([^)#\s]+)(#[^)\s]*)?\)")


def rewrite(source, text):
    folder = posixpath.dirname(source)

    def link(m):
        target, anchor = m.group(1), m.group(2) or ""
        if "://" in target or target.startswith("mailto:"):
            return m.group(0)
        path = posixpath.normpath(posixpath.join(folder, target))
        return "](%s%s)" % (PAGES.get(path, BLOB + path), anchor)

    text = LINK.sub(link, text)
    # `docs/<file>.md` named in the text becomes a link to the page
    for path, page in PAGES.items():
        text = text.replace("`%s`" % path, "[%s](%s)" % (page[:-3].replace("-", " "), page))
    return text


def on_files(files, config):
    for source, page in PAGES.items():
        text = rewrite(source, (ROOT / source).read_text(encoding="utf-8"))
        files.append(File.generated(config, page, content=text))
    return files
