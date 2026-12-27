# Place cameras with Camera Nodes, and view through them per viewport

A Camera can be referenced by a Layer node, a Camera Node, the same way a
Light is. The Camera's position, direction and up are in the node's local
frame, and the transform nodes above it place it in the world. The glTF
importer creates Camera Nodes, and glTF animations move them through their
parents' transforms. USD and PBRT keep baking a world-space Camera at import,
as before. Moving them to Camera Nodes can come later and does not depend on
this decision.

- **Local parameters, not baked ones.** Baking the world frame into the
  Camera would freeze it at import time. Then a camera could not follow an
  animated or edited parent, and one Camera could not be placed twice, which
  glTF allows.
- **A viewport views through a node, never through its Camera.** A viewport
  writes its manipulator into the Camera it renders with, but a node's Camera
  holds local parameters and may be shared. So each viewport renders
  View-Through with a private View Camera of its own. That camera copies the
  node Camera's non-frame parameters and takes the node's Camera Frame, and
  it is only written when something changed. The View Camera is an ordinary
  scene Camera marked with metadata, so the render index needs nothing new.
  A viewport reloading its UI state adopts it instead of creating another.
- **A chosen camera model stays.** If the viewport's current camera is a free
  one that isn't perspective, e.g., orthographic, that camera moves to the node
  instead of the View Camera. It takes the Camera Frame and the parameters both
  cameras have, unless they are defaults. Its field of view or height then isn't
  the node Camera's. Perspective is what viewports start with, so it doesn't
  count as chosen and the node's model is used.
- **Choosing is per viewport.** The node is chosen, not the Camera, since
  only the node says where the camera is. The Layer tree's request goes to
  the next viewport to update its camera, and each viewport's Camera menu
  picks one explicitly.
- **Picking a node's Camera views through its node.** Choosing that Camera in
  the Camera menu's camera list, or any other route that makes it a
  viewport's camera, starts View-Through of the first node that references
  it. A viewport never drives such a Camera with its manipulator: that would
  overwrite local parameters every referencing node shares, and through them
  every later View-Through.
- **The viewport's own input ends View-Through.** An orbit, pan or zoom, the
  orientation widget, a pick-to-center, or a manipulator edit hands over to a
  free camera. The manipulator first adopts the pose shown, so the view does
  not jump. Moving a manipulator that another viewport shares does not end
  View-Through here. Once this viewport is free, though, viewports that share
  its manipulator follow it, as they always have.
- **Layer Subtree content gains a `camera` object pool.** Without one, a
  subtree or a SciVis Studio dataset containing a Camera Node could not be
  saved. The pool is only written when it holds a Camera, so archives without
  Camera Nodes are unchanged. Older readers reject archives that do contain
  one, with an error rather than a misreading. A pool holds any number of
  Cameras.

Decisions that follow for glTF:

- **One Camera per glTF camera, one Camera Node per reference.** `yfov`,
  `aspectRatio`, `znear` and a finite `zfar` map to `fovy`, `aspect`, `near`
  and `far`. `xmag`/`ymag` map to `height = 2 * ymag` and `aspect =
  xmag / ymag`.
- **Each glTF animation becomes one Animation, with one TransformBinding per
  animated node.** A TransformBinding interpolates linearly between keys on
  a single time base. So a node's channels are merged onto the union of
  their key times, a STEP channel gets a key just before each step, and a
  CUBICSPLINE channel is sampled at subdivisions of its intervals.
  Unanimated paths keep the node's rest value. Morph target weights and
  `KHR_animation_pointer` are not imported.
- **Time is normalized over the file's last key, at 30 fps.** glTF keys are
  in seconds and carry no frame rate. Every clip in a file shares the span
  `[0, last key]`, so their relative timing holds. The animation clock is
  widened to hold it at 30 fps.

Fixed alongside: TransformBinding interpolated translation and scale with
`slerp`, which assumes unit vectors, so translations between keys came out
wrong. It now interpolates them linearly.
