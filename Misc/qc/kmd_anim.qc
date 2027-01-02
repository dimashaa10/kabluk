/*
 * Optional QC helper for server-driven KMD frame-range playback.
 * Include this file after defs.qc, or copy the fields/function into your mod.
 *
 * `first` is one-based for consistency with frame labels in Blender/QC.
 * `frames` is the number of samples in the selected action. `fps` may be 10,
 * 30, or 60. Set `loop` to non-zero for a cycle; zero freezes on the last
 * sample. The engine evaluates the frame from server time while building
 * entity updates, so this does not depend on the entity's think interval.
 */
.float kmd_anim_start;
.float kmd_anim_first;
.float kmd_anim_frames;
.float kmd_anim_fps;
.float kmd_anim_loop;

void(entity ent, float first, float frames, float fps, float loop)
kmd_playanim =
{
	if (first < 1)
		first = 1;
	if (frames < 1)
		frames = 1;
	if (fps <= 0)
		fps = 10;
	if (fps > 60)
		fps = 60;

	ent.kmd_anim_start = time;
	ent.kmd_anim_first = first - 1; // engine and model frame indices are zero-based
	ent.kmd_anim_frames = frames;
	ent.kmd_anim_fps = fps;
	ent.kmd_anim_loop = loop;
	ent.frame = first - 1;
};

void(entity ent) kmd_stopanim =
{
	ent.kmd_anim_frames = 0;
};
