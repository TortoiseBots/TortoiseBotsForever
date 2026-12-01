"use strict";
// The dungeon/raid map panel's model: the generated art index (one entry per
// instance, one entry per floor), the floor a unit stands on from its z, and
// the projection of a world position into the floor image. No DOM and no
// markup here, so the node check can run it.
(function (root) {
  const IMAGE_BASE = "/forever-art/dungeons/";

  function num(v) {
    const n = Number(v);
    return Number.isFinite(n) ? n : null;
  }

  // A floor is usable when it names an image and has a real rectangle. The
  // generated index uses loc_left/loc_right for the y axis (west/east) and
  // loc_top/loc_bottom for x (north/south), the same order as zones.json.
  function normalizeFloor(f, index) {
    if (!f || typeof f !== "object") return null;
    const width = num(f.width);
    const height = num(f.height);
    const left = num(f.loc_left), right = num(f.loc_right);
    const top = num(f.loc_top), bottom = num(f.loc_bottom);
    if (!width || !height || !f.image) return null;
    if (left === null || right === null || top === null || bottom === null) return null;
    if (!(left > right) || !(top > bottom)) return null;
    const zMin = num(f.z_min), zMax = num(f.z_max);
    return {
      floor: num(f.floor) === null ? index + 1 : num(f.floor),
      uiMap: num(f.ui_map),
      image: String(f.image),
      width, height, left, right, top, bottom,
      zMin: zMin !== null && zMax !== null && zMax > zMin ? zMin : null,
      zMax: zMin !== null && zMax !== null && zMax > zMin ? zMax : null,
    };
  }

  function parse(raw) {
    let doc = raw;
    if (typeof doc === "string") {
      try { doc = JSON.parse(doc); } catch (_) { return { dungeons: [] }; }
    }
    if (!doc || !Array.isArray(doc.dungeons)) return { dungeons: [] };
    const dungeons = [];
    doc.dungeons.forEach((d) => {
      if (!d || typeof d !== "object") return;
      const map = num(d.map);
      if (map === null || !Array.isArray(d.floors)) return;
      const floors = d.floors.map(normalizeFloor).filter(Boolean);
      if (!floors.length) return;
      floors.sort((a, b) => a.floor - b.floor);
      dungeons.push({ map, name: String(d.name || "Map " + map), floors });
    });
    dungeons.sort((a, b) => a.map - b.map);
    return { dungeons };
  }

  function forMap(index, mapID) {
    const map = num(mapID);
    if (map === null || !index || !Array.isArray(index.dungeons)) return null;
    return index.dungeons.find((d) => d.map === map) || null;
  }

  // The floor a height belongs to: a floor with a z band wins. Without a band
  // (this client's generated art has none) the caller's choice or the first
  // floor is used; with bands but a height outside all of them, the nearest
  // band's floor is chosen so a unit in a stairwell still has a map.
  function floorAt(dungeon, z, wanted) {
    if (!dungeon || !Array.isArray(dungeon.floors) || !dungeon.floors.length) return null;
    const floors = dungeon.floors;
    const pick = wanted === undefined || wanted === null ? null : num(wanted);
    if (pick !== null) {
      const found = floors.find((f) => f.floor === pick);
      if (found) return found;
    }
    const height = num(z);
    const banded = floors.filter((f) => f.zMin !== null);
    if (height !== null && banded.length) {
      const inside = banded.find((f) => height >= f.zMin && height <= f.zMax);
      if (inside) return inside;
      let best = banded[0], bestD = Infinity;
      banded.forEach((f) => {
        const d = height < f.zMin ? f.zMin - height : height - f.zMax;
        if (d < bestD) { bestD = d; best = f; }
      });
      return best;
    }
    return floors[0];
  }

  function imageURL(floor) {
    return IMAGE_BASE + encodeURIComponent(String(floor.image || ""));
  }

  // World (x north, y west) to pixels on the floor image. The map art is
  // drawn north-up, so x grows up the image and y grows left.
  function project(floor, x, y) {
    const px = num(x), py = num(y);
    if (!floor || px === null || py === null) return null;
    return {
      x: ((floor.left - py) / (floor.left - floor.right)) * floor.width,
      y: ((floor.top - px) / (floor.top - floor.bottom)) * floor.height,
    };
  }

  function dot(floor, unit) {
    if (!floor || !unit) return null;
    const p = project(floor, unit.x, unit.y);
    if (!p) return null;
    return {
      x: Math.max(0, Math.min(floor.width, p.x)),
      y: Math.max(0, Math.min(floor.height, p.y)),
      off: p.x < 0 || p.x > floor.width || p.y < 0 || p.y > floor.height,
    };
  }

  // A game facing (0 = +x north, growing to the west) as a unit vector on the
  // image: north is up (-y), west is left (-x).
  function facing(o) {
    const a = num(o) || 0;
    return { x: -Math.sin(a), y: -Math.cos(a) };
  }

  const api = { IMAGE_BASE, parse, forMap, floorAt, imageURL, project, dot, facing };
  if (typeof module !== "undefined" && module.exports) module.exports = api; else root.DungeonMapView = api;
})(typeof self !== "undefined" ? self : this);
