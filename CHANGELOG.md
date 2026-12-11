# Changelog

Notable changes to `deki-grass`. Engine and editor changes are in the
[engine changelog](https://github.com/dekiengine/deki-engine/blob/master/CHANGELOG.md).

## Unreleased

### Changed
- Code moved off C idioms, with no change in behaviour: `[[maybe_unused]]` in
  place of `(void)x`, `()` in place of `(void)` in parameter lists.

## 0.50.0

### Added
- **Grass.** A component that grows mesh grass on the Terrain in rings of
  tufts round the camera, three levels of detail, every blade solid. Put it
  on a child of the Terrain with a Mesh. It grows on one ground layer, or
  all, and only where a mask is painted if you name one.
- **Blades that look like grass.** Clumps, blades turned to face the eye,
  curved near blades that straighten with distance, tips a little lighter
  than the ground they grow from.
- **No popping.** Tufts grow in as the camera nears them and keep their
  place as they thin out with distance.
- **Wind and weather.** Patches and gusts from a tiling noise texture, the
  Sky's Wind Direction, snow that buries the grass, the low fog and the
  Stylized look's grade. Grass is kept out of the mirror.
- **Only what is seen goes to the GPU.** The rings are cut into blocks
  tested against the view; of those, only the tufts that stand and are in
  view are handed over, at 12 bytes a corner, nearest first. On the
  RG40XX H at 35 m, the CPU spends 1.8 ms a frame on it.
- Colours in 16-bit (`half`) math in `grass.shader`.
