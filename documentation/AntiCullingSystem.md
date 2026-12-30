# Anti-Culling System

## Anti-Culling objects

In most rasterization-based games, aggressive geometry culling, especially frustum culling, is employed to significantly reduce the number of draw call commands. However, in a path tracing-based renderer, this approach leads to a situation where the bounding volume hierarchy (BVH) only includes geometries that pass the culling rules of the original game, such as those within the frustum.

This missing of geometries that outside the frustum can result in several issues, including incorrect indirect bounces, light leaks, and missing shadows. These problems are even worse when the player's camera changes location or direction, or when the game scene involves many dynamic objects, causing severe flickering due to inconsistent geometries.

To address this issue, Remix introduces an anti-culling system that aggressively preserves geometries that are outside of the camera frustum, without requiring modifications to the original game code. Remix transforms drawcalls into "instances" and uses them to build or update the BVH every frame. When anti-culling is enabled, the system performs a robust bounding box and frustum intersection check for the instances from the previous frame. Instances outside the frustum become candidates to be preserved in the current frame (no need to handle instances inside the frustum, as the original game provides drawcalls for them). These candidates' hashes and locations are checked to avoid duplication issues caused by objects outside the frustum. The final surviving candidates are combined with all new instances in the current frame to create an anti-culling BVH, ensuring the correct retention of all necessary geometries for scene rendering and the elimination of flickering artifacts.

User Instructions:
1. When you notice issues caused by game culling, such as incorrect shadows or light leaks, consider enabling this system using [rtx.antiCulling.object.enable](../RtxOptions.md).  It's a very general and robust solution, so you don't need to do lots of setup in most cases.
2. Unless you experience a significant performance drop, please use the default settings. In such worst cases, consider disabling high-precision intersection checks. [rtx.antiCulling.object.enableHighPrecisionAntiCulling](../RtxOptions.md)
3. In very rare cases where the game employs a different and extremely aggressive culling mechanism, which may cause the anti-culling system to miss preserving some geometries, you can either reduce the camera field of view (FOV) by using [rtx.antiCulling.object.fovScale](../RtxOptions.md), or, if the issue pertains to specific geometries, add them to [rtx.antiCulling.antiCullingTextures](../RtxOptions.md).

Limitations:
1. The system cannot predict draw calls that have never been sent by the game, primarily causing issues at the beginning of the game when it has no knowledge of geometries outside the frustum.
2. It cannot predict the precise culling method used by a specific game, which could be frustum culling, octree culling, or other custom methods. Our system adopts the very aggressive approach to attempt to encompass the actual culling domain, preserving geometries as comprehensively as possible. In the worst case, users may need to manually configure anti-culling (refer to User Instructions 3), though this is exceptionally rare.

World-space captured draws:
- The vertex shader of a captured draw holds its place, so its bounding box is tested where the shader draws it.
- A mesh its shader draws at several places, such as a person posed by bones or a batch of plants, has no single box. It is dropped as soon as the game stops drawing it, so no one is left standing in an old pose.

### Still objects drawn only every few frames

Every draw costs processor time in the game and in Remix, also when nothing about it has changed. A mod or a wrapper that controls what the engine draws can save most of it: it draws an object that stands still only every few frames. [rtx.antiCulling.object.framesToKeepStillObjects](../RtxOptions.md) then keeps the object in the scene between two draws, in view or not. It counts from the frame of the last draw, so it has to be at least the number of frames from one draw to the next. It works without `rtx.antiCulling.object.enable`. While the option is on, an object whose move from one frame to the next is no larger than the rounding of its matrices counts as standing still.

- An object is kept when it is solid, has been drawn at least twice at the same place and did not move at its last draw. Rounding is no move. When a new object is drawn only every few frames from the start, it is in the picture for one frame and stays from its second draw on, so draw a new object in some frames in a row first.
- The copies of a mesh are told apart by their places. A game often gives a still object another vertex shader when other lights reach it or the camera turns, and the copies then change one after another, each at its next draw. A draw at a place where an object of the same mesh stood within the last frames is that object, so it takes none of the other copies' objects (`InstanceMatcher::Query::restFrames`). Copies with one pivot, such as the parts of a round railing, are told apart by how they are turned about it (`InstanceMatcher::Query::axes`). An object that spins keeps its object up to about 40 degrees per frame. The game draws it in every frame, so a draw with other axes after a gap is another copy.
- Not kept are see-through draws, draws from vertex buffers that the game rewrites, skinned meshes, meshes their shader draws at several places, and draws of another camera, such as the weapon in the player's hands. The game has to draw them in every frame. An object that fades in or out is see-through until the fade has ended.
- A draw can come back under a new identity, as after a change of its shader. The new object takes the place of the old one at once.
- An object that starts to move farther than its reach becomes a new object. It takes the place of the old one at once when the old one had been drawn in every frame for twice `framesToKeepStillObjects` and the new one lies within the object's own size or a tenth of `rtx.uniqueObjectDistance` of it (`startedToMove`). So draw everything that a person or a creature wears or holds in every frame, also while they stand still. Otherwise the old copy hangs in the air for the rest of its frames.
- An object that the game removes stays for the rest of its frames. With 8 frames at 60 fps that is about a tenth of a second.
- After a jump of the camera, a loading screen or a menu without a scene, draw everything for some frames.
- The game's own picture has gaps in these frames. While nothing is path traced, everything has to be drawn, and so it has while an effect of the game reads the depth of the scene, such as depth of field. The runtime tells the game when to draw everything, see [RemixWorldAPI.md](RemixWorldAPI.md#objects-the-game-need-not-draw-in-every-frame).
- To find an object that blinks, turn on `rtx.d3d9v2.log` and hold the camera still. Every 300 frames the line `objects that come and go at one place` names the mesh, its place, how often it was collected and why. `objects not kept` counts all of them by reason. People and effects show up there too.

Debugging:
Enable debugging view [Is Inside Frustum](../RtxOptions.md) or [rtx.debugView.debugViewIdx = 700](../src/dxvk/shaders/rtx/utility/debug_view_indices.h), green means inside frustum, red means outside. All pixels that the ray is not missing are expected to be green. Please report bug if find any artifacts or wrong results on the debugging view.

Future plans:
- GPU-based anti-culling: Since each instance is independent, optimizing with GPU is a viable option. However, the lack of indirect BVH generation commands necessitates additional synchronizations and copies, potentially impacting performance compared to the current CPU version.
- Initial frame geometries prediction: Addressing the issue of missing geometries at the beginning of the game remains a challenge. Options include fetching shadow passes or moving the camera around to pre-warm the BVH.

## Free camera

Anti-culling always follows the game camera, never the free camera. The game culls against its own camera, so an object is kept while it is outside the game camera's frustum and dropped when the game stops drawing it inside that frustum, wherever the free camera looks. With the free camera you can fly around and see the world behind and beside the game camera, as the path tracer sees it.

- [rtx.antiCulling.enableWithFreeCamera](../RtxOptions.md) (on by default) keeps object and light anti-culling running while the free camera is on. Turn it off to stop anti-culling while the free camera is on; the objects it kept are then dropped.
- A jump of the game camera (a level change, a loading screen) still frees the old scene while the free camera is on.
- Objects the game never drew cannot be shown. Fly the game camera around first to fill the scene.

## Anti-Culling Lights

Similar to the Anti-Culling objects, some games also do culling on analytical lights. Current anti-culling system only support spherical lights and rectangle lights, but it's easy to extend to other shapes. Enable this feature by simply setup [rtx.antiCulling.light.enable](../RtxOptions.md)
