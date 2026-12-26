// The instances that the current view can see, as indices into instances.
layout(set = 0, binding = 6, std430) readonly buffer Visible { uint visible[]; };
