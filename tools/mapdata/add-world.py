#!/usr/bin/env python3
"""Fügt dem Kartenstil die einfache Weltkarte (world.mbtiles) als Hintergrund hinzu:
Wasser, Wald/Eis und Staatsgrenzen, keine Namen. Liegt unter allen Ebenen der
Detailkarte, die innerhalb der Region darüber gezeichnet wird.

  add-world.py <style.json> <kartenordner auf dem Gerät>
"""
import json
import sys


def main():
    path, maps = sys.argv[1], sys.argv[2]
    with open(path, encoding="utf-8") as f:
        style = json.load(f)
    if "world" in style.get("sources", {}) or any(
        l.get("source") == "world" or l.get("id", "").startswith("world-")
        for l in style.get("layers", [])
    ):
        return
    style["sources"]["world"] = {"type": "vector", "url": f"mbtiles://{maps}/world.mbtiles"}

    # Farben wie die gleichnamigen Ebenen der Detailkarte
    colors = {l["id"]: l.get("paint", {}) for l in style["layers"]}
    water = colors.get("water", {}).get("fill-color", "#1b4057")
    wood = colors.get("landcover-wood", {}).get("fill-color", "#17261b")
    border = colors.get("boundary-country", {}).get("line-color", "#8a8c8f")

    world = [
        {"id": "world-landcover", "type": "fill", "source": "world", "source-layer": "landcover",
         "filter": ["in", ["get", "class"], ["literal", ["wood", "forest", "ice"]]],
         "paint": {"fill-color": wood}},
        {"id": "world-water", "type": "fill", "source": "world", "source-layer": "water",
         "paint": {"fill-color": water}},
        {"id": "world-boundary", "type": "line", "source": "world", "source-layer": "boundary",
         "filter": ["all", ["<=", ["get", "admin_level"], 2], ["!=", ["get", "maritime"], 1]],
         "paint": {"line-color": border, "line-width": 1.2, "line-dasharray": [3, 2]}},
    ]
    layers = style["layers"]
    pos = 1 if layers and layers[0].get("type") == "background" else 0
    style["layers"] = layers[:pos] + world + layers[pos:]
    with open(path, "w", encoding="utf-8") as f:
        json.dump(style, f, ensure_ascii=False, indent=1)


if __name__ == "__main__":
    main()
