# VSR Scene

The live, editable scene description: Objects with ANARI-typed Parameters,
and Layers that place them.

## Language

**Camera Node**:
A Layer node that references a Camera. The Camera's position, direction and
up are in the node's local frame; the transform nodes above the node place it
in the world, the way they place a Light. One Camera may be referenced by
several Camera Nodes. A Camera that no Layer references is still a camera, just
not a Camera Node.
_Avoid_: camera instance, scene camera (as a synonym)

**Camera Frame**:
The world-space position, direction and up of a Camera Node: its Camera's own
frame transformed by every transform node above it. A Camera Node that is
disabled, itself or through an ancestor, has no Camera Frame.
_Avoid_: camera pose (that is the manipulator's configuration in VSR
Rendering)
