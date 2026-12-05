# deki-grass

> **Experimental.** The component's properties and the shader may change
> without a migration path. Pin a version if you depend on it.

Grass on the ground round the camera, for the Deki engine. Every blade is a
solid shape, not a cut-out picture, so a GPU that skips what a solid surface
hides (as a handheld's does) draws a meadow as cheaply as any mesh its size.

Part of [Deki Engine](https://github.com/dekiengine/deki-engine). Needs
[deki-terrain](https://github.com/dekiengine/deki-terrain), whose ground the
grass grows on, and [deki-3d](https://github.com/dekiengine/deki-3d), which
draws it. It draws on a GPU only.

## Using it

1. Under the Terrain's object, add a child with a **Mesh** and a **Grass**.
   Leave the child at its parent's origin, unturned.
2. Set **Layer** to the ground layer grass grows on (the first is 0), or -1
   for all ground. To keep it to painted places, paint a mask on the Terrain
   and name it in **Mask**.

| Setting | What it does |
|---|---|
| Layer | The Terrain layer grass grows on. -1 grows it everywhere. |
| Mask | A Terrain mask that also has to be painted for grass to grow. Empty for none. |
| Radius | How far from the camera grass grows, in metres. Past it the ground's own colour carries on. |
| Spacing | Metres between tufts near the camera; further out they are further apart. Smaller is denser and costs more. |
| Blades | Blades a tuft. |
| Height | How tall the blades are, in metres. Each is a little taller or shorter. |
| Width | How wide a blade is at its widest, in metres. |
| Wind | How hard the wind bends the blades, 0 to 1. The Sky's Wind Direction says which way. |
| Shader | `shaders/grass.shader` from this package, or your own copy. |

## How it works

The CPU lays out tufts once, in rings round the camera: near ones dense and
fine, far ones fewer and broader. Each ring is cut into blocks. Each frame,
of the blocks the camera sees, only the tufts that stand and are in view go
to the GPU, at 12 bytes a corner. The vertex shader stands each blade where
it is in the world, coloured by the ground under it and bent by the wind, so
grass stays put as the camera moves. Near the rings' edge blades shrink into
the ground, so none pops in or out. Snow buries the grass, and the low fog
and the Stylized look's grade reach it.

On the Anbernic RG40XX H at 35 m of grass, the CPU spends about 1.8 ms a
frame on it.

## Community

Questions, ideas and what you made with Deki: [the Deki Discord](https://dekiengine.com/discord/).

## License

Apache 2.0. See [LICENSE](LICENSE).
