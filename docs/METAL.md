# Metal renderer: design

**Status (2026-12-03):** steps 1–5 are done, and `NFS_RENDERER=metal` selects Metal (`runtime/metal.m`).
- **Image parity, measured.** `NFS_RENDERER=both` (`runtime/rb_tee.c`) sends every draw to both backends in one process and
  compares the same frames: menus, the Auvergne race with 7 opponents, camera changes, cockpit, fog. Mean difference
  0.000–0.003 of 255; pixels off by more than 8: 0.0001–0.005%, single pixels on edges and alpha-tested foliage (rasterization
  and texel rules of the two GPUs' paths). The loading screen's leftmost pixel column differs by up to 38.
- **Present pacing:** the game thread waits until the previous frame is on screen, like a GL swap (`NFS_PACE=0` off).
- **Not checked yet:** the brightness setting on the shown frame (hidden test runs have no drawable), frame pacing on a real
  display, the black screen seen once at start, and the user's play test. Then step 6.

Goal: replace the OpenGL 2.1 backend of the Glide renderer with Metal, keeping today's image pixel for pixel.
macOS has deprecated OpenGL. Metal also gives a little more speed, exact frame pacing, and later MetalFX.

## Scope

- **Ported.** The Glide path, which is what the game uses by default:
  - `runtime/glide.c`, the Glide 3 entry points;
  - the offscreen target, present, 60 FPS pacing and screenshots in `runtime/gl.c`;
  - the performance overlay in `runtime/hud.c`.
- **Not ported.** The OpenGL THRASH driver path (`NFS_DRIVER=opengl`, every `xgl*` call in `gl.c`) forwards the
  game's own fixed-function OpenGL calls. It stays on OpenGL as a debug fallback, and is removed once Metal is proven.
- **Fallback during the work.** `NFS_RENDERER=gl` keeps the old backend until Metal reaches parity, so the two can
  be compared at any time.

## Structure

The Glide front end stays as it is: argument decoding, state tracking, the variant key, texture format conversion,
and the triangle batch (15 floats per vertex). Only the backend calls under it change. They go behind a small
interface (`runtime/rbackend.h`), implemented twice:

| Backend call               | OpenGL today                          | Metal                                                      |
|----------------------------|---------------------------------------|------------------------------------------------------------|
| target(w, h)               | FBO color + depth renderbuffer        | `MTLTexture` BGRA8 + Depth32Float, Retina size             |
| draw(batch, state)         | `glDrawArrays` from a client array    | per-frame ring buffer (3 frames in flight), `drawPrimitives` |
| fragment variant (29-int key) | GLSL program with `#define`s       | `MTLRenderPipelineState` from function constants, cached by key + blend + color mask |
| depth mode / func / mask   | GL state                              | cached `MTLDepthStencilState`                              |
| filter / clamp / mipmap    | `glTexParameter`                      | cached `MTLSamplerState`                                   |
| texture upload             | `glTexImage2D` / `glTexSubImage2D`    | `replaceRegion` (shared storage), mip levels as today      |
| fog table                  | uniform array                         | 64-entry buffer argument                                   |
| clear                      | `glClear` with scissor                | full clear = load action; partial clear = quad draw        |
| clip window                | `glScissor`                           | `setScissorRect`                                           |
| LFB read                   | `glReadPixels` (stall)                | blit to shared buffer, commit, wait (same stall)           |
| LFB write                  | texture + quad                        | texture + quad                                             |
| present                    | blit to the window, letterboxed       | render pass into the `CAMetalLayer` drawable, letterboxed  |
| 60 FPS lock                | swap interval                         | `presentDrawable:afterMinimumDuration:` (even pacing)      |
| overlay                    | glyph atlas + immediate mode          | same atlas as a texture, one quad batch                    |

- **Shaders.** The GLSL fragment program becomes one Metal shader. The same 29 constants are compiled in as function
  constants, so each Glide state still gets a specialized program without branches.
  - The vertex stage is trivial: pixels to clip space, plus perspective-correct s/w, t/w and 1/w.
  - The W buffer and table fog keep today's math. Depth is written from the fragment only when the depth buffer is on.
- **Threading.** The guest thread that calls Glide encodes the commands. The main thread only owns the window and
  the `CAMetalLayer`, made with `SDL_Metal_CreateView`. One command buffer per game frame; up to 3 frames in flight,
  limited by a semaphore.
- **Code.** A new file `runtime/metal.m` (Objective-C, ARC), linked with `-framework Metal -framework QuartzCore`.

## Verification

- **Image parity.** The scripted runs (`NFS_INJECT`) go through the same scenes on both backends, with fixed
  inputs: the menu, a race with 7 opponents, the cockpit view, the pause menu and a movie. Frames saved with
  `NFS_SHOT_*` are compared pixel by pixel. Small differences from rounding are allowed. Anything larger is a bug.
  - First, the scripted run that now stops at the player selection screen gets fixed. The profile state changed,
    and the script must not depend on it.
- **Performance.** FPS and frame times are compared on the same scripted race, with `NFS_FPS=1`.
- **Stability.** A long scripted race and window changes (full screen, resizing, switching Spaces).

## Steps

1. Backend interface in `glide.c` and `gl.c`; the OpenGL backend moved behind it with no change in output
   (checked with screenshots).
2. Metal device, layer, offscreen target, present, clears. A frame with only the clear color shows.
3. Pipelines, depth, samplers, textures, triangle batches. The menus render.
4. Fog, W buffer, chroma key, alpha test, LFB read and write, movies. Races render. Parity checked frame by frame.
5. Overlay, screenshots, 60 FPS pacing, full screen and Retina resizing.
6. Metal by default; OpenGL kept as `NFS_RENDERER=gl` until the user has played for a while; then OpenGL removed.

Estimate: 1–2 weeks of sessions.
