/*
Copyright (C) 1996-2001 Id Software, Inc.
Copyright (C) 2002-2009 John Fitzgibbons and others
Copyright (C) 2010-2014 QuakeSpasm developers

This program is free software; you can redistribute it and/or
modify it under the terms of the GNU General Public License
as published by the Free Software Foundation; either version 2
of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, write to the Free Software
Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA  02111-1307, USA.

*/
// models.c -- model loading and caching

// models are the only shared resource between a client and server running
// on the same machine.

#include "quakedef.h"

/* PSP breadcrumbs for the model loader.  Same idea as TEX_MARK: one line to
 * the screen and the card, so the last line of kabluk.log names the step that
 * killed the console.  A model is loaded in stages (skins, verts, triangles,
 * frames), and a fault in any of them looks identical from the outside. */
#if defined(PLATFORM_PSP) || defined(__psp__)
extern void psp_mark (const char *what);
extern void psp_tracef (const char *fmt, ...);
#define MDL_MARK(x)	psp_mark(x)
#else
#define MDL_MARK(x)	do { } while (0)
#endif

qmodel_t	*loadmodel;
char	loadname[32];	// for hunk tags
char	diskname[MAX_QPATH];	// for loading related name-based files.

static void Mod_LoadSpriteModel (qmodel_t *mod, void *buffer);
static void Mod_LoadBrushModel (qmodel_t *mod, void *buffer);
static void Mod_LoadAliasModel (qmodel_t *mod, void *buffer, int pvtype, qboolean is_kmd);
void Mod_LoadMD3Model (qmodel_t *mod, void *buffer);
void Mod_LoadMD5MeshModel (qmodel_t *mod, void *buffer);
void Mod_LoadIQMModel (qmodel_t *mod, const void *buffer);
static qmodel_t *Mod_LoadModel (qmodel_t *mod, qboolean crash);

static void Mod_Print (void);
static const char *Mod_ParseWorldspawnKey(qmodel_t *mod, const char *wantkey, char *buffer, size_t sizeofbuffer);

static cvar_t	external_ents = {"external_ents", "1", CVAR_ARCHIVE};
static cvar_t	external_ents_dir = {"external_ents_dir", "", CVAR_ARCHIVE};
static cvar_t   external_lits_dir = {"external_lits_dir", "", CVAR_ARCHIVE}; // woods #litdir
#if defined(PLATFORM_PSP) || defined(__psp__)
/* Off by default on the PSP.
 *
 * With it on, every picture looks for a hi-res replacement first: seven
 * extensions per lookup, times every search path, each one a stat() on the
 * memory stick.  Sbar_Init alone loads ~60 pictures, and the startup spent ten
 * seconds and more just asking the card whether gfx/inv2_sshotgun.png exists.
 * There are no hi-res packs on a PSP card to find; the cvar stays, so it can be
 * turned back on from the config. */
cvar_t	gl_load24bit = {"gl_load24bit", "0", CVAR_ARCHIVE};
#else
cvar_t	gl_load24bit = {"gl_load24bit", "1", CVAR_ARCHIVE};
#endif
static cvar_t	mod_ignorelmscale = {"mod_ignorelmscale", "0"};
static cvar_t	mod_lightscale_broken = {"mod_lightscale_broken", "1"};	//match vanilla's brokenness bug with dlights and scaled textures. decoupled_lm bypasses this obviously buggy setting because zomgletmefixstuffffs
cvar_t	mod_lightgrid = {"mod_lightgrid", "1"};	//mostly for debugging, I dunno. just leave it set to 1.
cvar_t	r_replacemodels = {"r_replacemodels", "", CVAR_ARCHIVE};
static cvar_t	external_vis = {"external_vis", "1", CVAR_ARCHIVE};

cvar_t	gl_loadlitfiles = {"gl_loadlitfiles", "1", CVAR_ARCHIVE}; // woods #loadlits
cvar_t gl_load24bit_skins = {"gl_load24bit_skins", "0", CVAR_ARCHIVE }; // woods #loadskins
cvar_t gl_load24bit_hud = {"gl_load24bit_hud", "1", CVAR_ARCHIVE}; // woods #24bithud
void Cache_Flush_f (cvar_t* var); // woods #loadskins

cvar_t	scr_concolor = {"scr_concolor", "", CVAR_ARCHIVE}; // woods #concolor
cvar_t	scr_conback = {"scr_conback", "", CVAR_ARCHIVE}; // woods #conback

extern cvar_t	r_fastturb; // woods #fastturb

static byte	*mod_novis;
static int	mod_novis_capacity;

static byte	*mod_decompressed;
static int	mod_decompressed_capacity;

#define	MAX_MOD_KNOWN	8192 /*spike -- new value, was 2048 in qs, 512 in vanilla. Needs to be big for big maps with many many inline models. */
static qmodel_t	mod_known[MAX_MOD_KNOWN];
static int		mod_numknown;

texture_t	*r_notexture_mip; //johnfitz -- moved here from r_main.c
texture_t	*r_notexture_mip2; //johnfitz -- used for non-lightmapped surfs with a missing texture

/*
===============
Console_Color_Completion_f -- woods #iwtabcomplete
===============
*/
static void Console_Color_Completion_f(cvar_t* cvar, const char* partial)
{
	Con_AddToTabList("0x000000", partial, "black", NULL); // #demolistsort add arg
	Con_AddToTabList("0x1e1e1e", partial, "dark grey", NULL); // #demolistsort add arg
	Con_AddToTabList("0x2c190c", partial, "quake brown", NULL); // #demolistsort add arg

	return;
}

/*
===============
Mod_Init
===============
*/
void Mod_Init (void)
{
	Cvar_RegisterVariable (&gl_subdivide_size);
	Cvar_RegisterVariable (&external_vis);
	Cvar_RegisterVariable (&external_ents);
	Cvar_RegisterVariable (&external_ents_dir);
	Cvar_RegisterVariable (&external_lits_dir); // woods #litdir
	Cvar_RegisterVariable (&gl_load24bit);
	Cvar_RegisterVariable (&r_replacemodels);
	Cvar_RegisterVariable (&mod_ignorelmscale);
	Cvar_RegisterVariable (&gl_loadlitfiles); // woods #loadlits
	Cvar_RegisterVariable (&gl_load24bit_skins); // woods #loadskins
	Cvar_SetCallback (&gl_load24bit_skins, Cache_Flush_f); // woods #loadskins
	Cvar_RegisterVariable (&gl_load24bit_hud); // woods #24bithud
	Cvar_RegisterVariable (&mod_lightscale_broken);
	Cvar_RegisterVariable (&mod_lightgrid);
	Cvar_RegisterVariable (&scr_concolor); // woods #concolor
	Cvar_SetCompletion (&scr_concolor, &Console_Color_Completion_f); // woods #iwtabcomplete
	Cvar_RegisterVariable (&scr_conback); // woods #conback


	Cmd_AddCommand ("mcache", Mod_Print);

	//johnfitz -- create notexture miptex
	r_notexture_mip = (texture_t *) Hunk_AllocName (sizeof(texture_t), "r_notexture_mip");
	strcpy (r_notexture_mip->name, "notexture");
	r_notexture_mip->height = r_notexture_mip->width = 32;

	r_notexture_mip2 = (texture_t *) Hunk_AllocName (sizeof(texture_t), "r_notexture_mip2");
	strcpy (r_notexture_mip2->name, "notexture2");
	r_notexture_mip2->height = r_notexture_mip2->width = 32;
	//johnfitz
}

/*
===============
Mod_Extradata

Caches the data if needed
===============
*/
void *Mod_Extradata (qmodel_t *mod)
{
	void	*r;

	r = Cache_Check (&mod->cache);
	if (r)
		return r;

	Mod_LoadModel (mod, true);

	if (!mod->cache.data)
		Sys_Error ("Mod_Extradata: caching failed");
	return mod->cache.data;
}

/*
===============
Mod_PointInLeaf
===============
*/
mleaf_t *Mod_PointInLeaf (vec3_t p, qmodel_t *model)
{
	mnode_t		*node;
	float		d;
	mplane_t	*plane;

	if (!model || !model->nodes)
		Sys_Error ("Mod_PointInLeaf: bad model");

	node = model->nodes + model->hulls[0].firstclipnode;
	while (1)
	{
		if (node->contents < 0)
			return (mleaf_t *)node;
		plane = node->plane;
		d = DotProduct (p,plane->normal) - plane->dist;
		if (d > 0)
			node = node->children[0];
		else
			node = node->children[1];
	}

	return NULL;	// never reached
}


/*
===================
Mod_DecompressVis
===================
*/
static byte *Mod_DecompressVis (byte *in, qmodel_t *model)
{
	int		c;
	byte	*out;
	byte	*outend;
	int		row;

	row = (model->numleafs+7)>>3;
	if (mod_decompressed == NULL || row > mod_decompressed_capacity)
	{
		mod_decompressed_capacity = row;
		mod_decompressed = (byte *) realloc (mod_decompressed, mod_decompressed_capacity);
		if (!mod_decompressed)
			Sys_Error ("Mod_DecompressVis: realloc() failed on %d bytes", mod_decompressed_capacity);
	}
	out = mod_decompressed;
	outend = mod_decompressed + row;

	if (!in)
	{	// no vis info, so make all visible
		while (row)
		{
			*out++ = 0xff;
			row--;
		}
		return mod_decompressed;
	}

	do
	{
		if (*in)
		{
			*out++ = *in++;
			continue;
		}

		c = in[1];
		in += 2;
		if (c > row - (out - mod_decompressed))
			c = row - (out - mod_decompressed);	//now that we're dynamically allocating pvs buffers, we have to be more careful to avoid heap overflows with buggy maps.
		while (c)
		{
			if (out == outend)
			{
				if(!model->viswarn) {
					model->viswarn = true;
					Con_Warning("Mod_DecompressVis: output overrun on model \"%s\"\n", model->name);
				}
				return mod_decompressed;
			}
			*out++ = 0;
			c--;
		}
	} while (out - mod_decompressed < row);

	return mod_decompressed;
}

byte *Mod_LeafPVS (mleaf_t *leaf, qmodel_t *model)
{
	if (leaf == model->leafs)
		return Mod_NoVisPVS (model);
	return Mod_DecompressVis (leaf->compressed_vis, model);
}

byte *Mod_NoVisPVS (qmodel_t *model)
{
	int pvsbytes;
 
	pvsbytes = (model->numleafs+7)>>3;
	if (mod_novis == NULL || pvsbytes > mod_novis_capacity)
	{
		mod_novis_capacity = pvsbytes;
		mod_novis = (byte *) realloc (mod_novis, mod_novis_capacity);
		if (!mod_novis)
			Sys_Error ("Mod_NoVisPVS: realloc() failed on %d bytes", mod_novis_capacity);
		
		memset(mod_novis, 0xff, mod_novis_capacity);
	}
	return mod_novis;
}

/*
===================
Mod_ClearAll
===================
*/
void Mod_ClearAll (void)
{
	int		i;
	qmodel_t	*mod;

	for (i=0 , mod=mod_known ; i<mod_numknown ; i++, mod++)
	{
		if (mod->type != mod_alias)
		{
			mod->needload = true;
			TexMgr_FreeTexturesForOwner (mod); //johnfitz
			PScript_ClearSurfaceParticles(mod);
			RSceneCache_Cleanup(mod);
		}
	}
}

void Mod_ResetAll (void)
{
	int		i;
	qmodel_t	*mod;

	//ericw -- free alias model VBOs
	GLMesh_DeleteVertexBuffers ();

	for (i=0 , mod=mod_known ; i<mod_numknown ; i++, mod++)
	{
		if (!mod->needload) //otherwise Mod_ClearAll() did it already
		{
			TexMgr_FreeTexturesForOwner (mod);
			PScript_ClearSurfaceParticles(mod);
			RSceneCache_Cleanup(mod);
		}
		memset(mod, 0, sizeof(qmodel_t));
	}
	mod_numknown = 0;
}

void	Mod_ForEachModel(void(*callback)(qmodel_t *mod))
{
	int i;
	qmodel_t	*mod;
	for (i=0 , mod=mod_known ; i<mod_numknown ; i++, mod++)
	{
		callback(mod);
	}
}

/*
==================
Mod_FindName

==================
*/
static qmodel_t *Mod_FindName (const char *name)
{
	int		i;
	qmodel_t	*mod;

	if (!name[0])
		Sys_Error ("Mod_FindName: NULL name"); //johnfitz -- was "Mod_ForName"

//
// search the currently loaded models
//
	for (i=0 , mod=mod_known ; i<mod_numknown ; i++, mod++)
	{
		if (!strcmp (mod->name, name) )
			break;
	}

	if (i == mod_numknown)
	{
		if (mod_numknown == MAX_MOD_KNOWN)
			Sys_Error ("mod_numknown == MAX_MOD_KNOWN");
		q_strlcpy (mod->name, name, MAX_QPATH);
		mod->needload = true;
		mod_numknown++;
	}

	return mod;
}

/*
==================
Mod_TouchModel

==================
*/
void Mod_TouchModel (const char *name)
{
	qmodel_t	*mod;

	mod = Mod_FindName (name);

	if (!mod->needload)
	{
		if (mod->type == mod_alias)
			Cache_Check (&mod->cache);
	}
}

/*
==================
Mod_LoadModel

Loads a model into the cache
==================
*/
static qmodel_t *Mod_LoadModel (qmodel_t *mod, qboolean crash)
{
	byte	*buf;
	byte	stackbuf[1024];		// avoid dirtying the cache heap
	int	mod_type;
	qboolean buf_owned = false;	// true when buf came from malloc (see below)

	if (!mod->needload)
	{
		if (mod->type == mod_alias)
		{
			if (Cache_Check (&mod->cache))
				return mod;
		}
		else
			return mod;		// not cached at all
	}

//
MDL_MARK(va("model %s", mod->name));

// load the file
//
	if (*mod->name == '*')
		buf = NULL;
	else
	{
		const char *exts = r_replacemodels.string;
		char *e;
		char newname[MAX_QPATH];
		unsigned int origpathid;
		buf = NULL;
		q_strlcpy(newname, mod->name, sizeof(newname));
		e = (char*)COM_FileGetExtension(newname);
		if (*e) while ((exts = COM_Parse(exts)))
		{
			q_strlcpy(e, com_token, sizeof(newname)-(e-newname));
			buf = COM_LoadStackFile (newname, stackbuf, sizeof(stackbuf), & mod->path_id);
			if (buf)
			{
				if (COM_FileExists(mod->name, &origpathid))
					if (origpathid > mod->path_id)
					{
						Con_DPrintf("Ignoring %s from lower priority path\n", newname);
						continue;
					}
				memcpy(diskname, newname, sizeof(newname));
				break;
			}
		}
		if (!buf)
		{
			memcpy(diskname, mod->name, sizeof(mod->name));
			buf = COM_LoadStackFile (mod->name, stackbuf, sizeof(stackbuf), & mod->path_id);
		}
	}
	if (!buf)
	{
		if (crash)
			Host_Error ("Mod_LoadModel: %s not found", mod->name); //johnfitz -- was "Mod_NumForName"
		else if (mod->name[0] == '*' && (mod->name[1] < '0' || mod->name[1] > '9'))
			;	//*foo doesn't warn, unless its *NUM. inline models. gah.
		else
			Con_Warning("Mod_LoadModel: %s not found\n", mod->name);

		//avoid crashes
		mod->needload = false;
		mod->type = mod_ext_invalid;
		mod->flags = 0;

		Mod_SetExtraFlags (mod); //johnfitz. spike -- moved this to be generic, because most of the flags are anyway.
		return mod;
	}

//
// allocate a new model
//
	COM_FileBase (mod->name, loadname, sizeof(loadname));

	loadmodel = mod;

//
// fill it in
//

// call the apropriate loader
	mod->needload = false;

	mod_type = (buf[0] | (buf[1] << 8) | (buf[2] << 16) | (buf[3] << 24));

#if defined(PLATFORM_PSP) || defined(__psp__)
	/* A model file that is bigger than the 1 KB stack buffer comes back from
	 * COM_LoadStackFile() inside the hunk's *temp* block -- 3.4 MB of it for
	 * progs/player.mdl -- and the loader below then builds a working copy in
	 * the low hunk and finally asks the cache for a third copy of the same
	 * size.  Three copies of one model in a 19 MB hunk is what ends the run:
	 *
	 *     hunk: Cache_Alloc 3536192 bytes does not fit: 19456 KB total,
	 *           16074 KB used (low 12619 + cache 3454), 3381 KB free
	 *     *** FATAL ERROR ***  Cache_TryAlloc: 3536192 is greater then free
	 *                         hunk (3462928 free)
	 *
	 * -- 3462928 against 3536192, i.e. 72 KB short (round-81 build, first map
	 * load: maps/PAVILION.bsp, then progs/player.mdl).
	 *
	 * The file bytes are only read here, never written, and the loader copies
	 * what it keeps.  So for an alias model they are moved into the newlib
	 * heap (10 MB free, 0 KB used at the time) and the temp block is given
	 * back to the hunk before the loader runs.  Peak drops from file + 2 x
	 * model to 2 x model, which is the 3.4 MB this console does not have.
	 *
	 * Brush models are left alone on purpose: their loader keeps pointers
	 * into the file buffer for the length of the call and frees the temp
	 * itself, and a .bsp is loaded through a different budget entirely. */
	if ((mod_type == IDPOLYHEADER ||
	     mod_type == (('M'<<0)+('D'<<8)+('1'<<16)+('6'<<24)) ||
	     mod_type == (('K'<<0)+('M'<<8)+('D'<<16))) &&
	    buf != stackbuf)
	{
		int filelen = COM_LastLoadFileLength ();
		byte *owned = (byte *) malloc (filelen + 1);

		if (owned)
		{
			memcpy (owned, buf, filelen + 1);
			buf = owned;
			buf_owned = true;

			/* "Return space from the top of the hunk" -- Hunk_HighMark()
			 * is what releases the temp block (zone.c, Hunk_TempAlloc). */
			Hunk_HighMark ();

			psp_tracef ("mdl: %s is %d KB; read into the heap, the hunk's "
			            "temp copy released before the loader",
			            mod->name, (filelen + 1) / 1024);
		}
	}
#endif

	switch (mod_type)
	{
	case IDPOLYHEADER:
		Mod_LoadAliasModel (mod, buf, PV_QUAKE1, false);
		break;
	case (('M'<<0)+('D'<<8)+('1'<<16)+('6'<<24)):	//QF 16bit variation
		Mod_LoadAliasModel (mod, buf, PV_QUAKEFORGE, false);
		break;
	case (('K'<<0)+('M'<<8)+('D'<<16)):	// Kabluk Model v1
		Mod_LoadAliasModel (mod, buf, PV_QUAKE1, true);
		break;

	case IDSPRITEHEADER:
		Mod_LoadSpriteModel (mod, buf);
		break;

	//Spike -- md3 support
	case (('I'<<0)+('D'<<8)+('P'<<16)+('3'<<24)):	//md3
		Mod_LoadMD3Model(mod, buf);
		break;

	//Spike -- md5 support
	case (('M'<<0)+('D'<<8)+('5'<<16)+('V'<<24)):
		Mod_LoadMD5MeshModel(mod, buf);
		break;

	//Spike -- iqm support
	case (('I'<<0)+('N'<<8)+('T'<<16)+('E'<<24)):	//iqm
		Mod_LoadIQMModel(mod, buf);
		break;

	//Spike -- added checks for a few other model types.
	//this is useful because of the number of models with renamed extensions.
	//that and its hard to test the extension stuff when this was crashing.
	case (('R'<<0)+('A'<<8)+('P'<<16)+('O'<<24)):	//h2mp
		Con_Warning("%s is a hexen2-missionpack model (unsupported)\n", mod->name);
		mod->type = mod_ext_invalid;
		break;
	case (('I'<<0)+('D'<<8)+('P'<<16)+('2'<<24)):	//md2
		Con_Warning("%s is an md2 (unsupported)\n", mod->name);
		mod->type = mod_ext_invalid;
		break;
	case (('D'<<0)+('A'<<8)+('R'<<16)+('K'<<24)):	//dpm
		Con_Warning("%s is an dpm (unsupported)\n", mod->name);
		mod->type = mod_ext_invalid;
		break;
	case (('A'<<0)+('C'<<8)+('T'<<16)+('R'<<24)):	//psk
		Con_Warning("%s is a psk (unsupported)\n", mod->name);
		mod->type = mod_ext_invalid;
		break;
	case (('I'<<0)+('B'<<8)+('S'<<16)+('P'<<24)):	//q2/q3bsp
		Con_Warning("%s is a q2/q3bsp (unsupported)\n", mod->name);
		mod->type = mod_ext_invalid;
		break;

	default:
		Mod_LoadBrushModel (mod, buf);
		break;
	}

	/* The heap copy, if there was one: the loader above copied what it keeps
	 * (Mod_LoadAliasModel ends in Cache_Alloc + memcpy, and the working copy
	 * in the hunk is freed with Hunk_FreeToLowMark). */
	if (buf_owned)
		free (buf);

	if (crash && mod->type == mod_ext_invalid)
	{	//any of those formats for a world map will be screwed up.
		Sys_Error ("Mod_LoadModel: couldn't load %s", mod->name); //johnfitz -- was "Mod_NumForName"
		return NULL;
	}

	Mod_SetExtraFlags (mod); //johnfitz. spike -- moved this to be generic, because most of the flags are anyway.

	return mod;
}

/*
==================
Mod_ForName

Loads in a model for the given name
==================
*/
qmodel_t *Mod_ForName (const char *name, qboolean crash)
{
	qmodel_t	*mod;

	mod = Mod_FindName (name);

	return Mod_LoadModel (mod, crash);
}


/*
===============================================================================

					BRUSHMODEL LOADING

===============================================================================
*/

static byte	*mod_base;


typedef struct {
    char lumpname[24]; // up to 23 chars, zero-padded
    int fileofs;  // from file start
    int filelen;
} bspx_lump_t;
typedef struct {
    char id[4];  // 'BSPX'
    int numlumps;
	bspx_lump_t lumps[1];
} bspx_header_t;
static char *bspxbase;
static bspx_header_t *bspxheader;
//supported lumps:
//RGBLIGHTING (.lit)
//LMSHIFT (.lit2)
//LMOFFSET (LMSHIFT helper)
//LMSTYLE (LMSHIFT helper)

//unsupported lumps ('documented' elsewhere):
//BRUSHLIST (because hulls suck)
//LIGHTINGDIR (.lux)
//LIGHTING_E5BGR9 (hdr lighting)
//VERTEXNORMALS (smooth shading with dlights/rtlights)
static void *Q1BSPX_FindLump(char *lumpname, int *lumpsize)
{
	int i;
	*lumpsize = 0;
	if (!bspxheader)
		return NULL;

	for (i = 0; i < bspxheader->numlumps; i++)
	{
		if (!strncmp(bspxheader->lumps[i].lumpname, lumpname, 24))
		{
			*lumpsize = bspxheader->lumps[i].filelen;
			return bspxbase + bspxheader->lumps[i].fileofs;
		}
	}
	return NULL;
}
static void Q1BSPX_Setup(qmodel_t *mod, char *filebase, unsigned int filelen, lump_t *lumps, int numlumps)
{
	int i;
	unsigned int offs = 0;
	bspx_header_t *h;
	qboolean misaligned = false;

	bspxbase = filebase;
	bspxheader = NULL;

	for (i = 0; i < numlumps; i++, lumps++)
	{
		if ((lumps->fileofs & 3) && i != LUMP_ENTITIES)
			misaligned = true;
		if (offs < lumps->fileofs + lumps->filelen)
			offs = lumps->fileofs + lumps->filelen;
	}
	if (misaligned)
		Con_DWarning("%s contains misaligned lumps\n", mod->name);
	offs = (offs + 3) & ~3;
	if (offs + sizeof(*bspxheader) > filelen)
		return; /*no space for it*/
	h = (bspx_header_t*)(filebase + offs);

	i = LittleLong(h->numlumps);
	/*verify the header*/
	if (strncmp(h->id, "BSPX", 4) ||
		i < 0 ||
		offs + sizeof(*h) + sizeof(h->lumps[0])*(i-1) > filelen)
		return;
	h->numlumps = i;
	while(i-->0)
	{
		h->lumps[i].fileofs = LittleLong(h->lumps[i].fileofs);
		h->lumps[i].filelen = LittleLong(h->lumps[i].filelen);
		if (h->lumps[i].fileofs & 3)
			Con_DWarning("%s contains misaligned bspx limp %s\n", mod->name, h->lumps[i].lumpname);
		if ((unsigned int)h->lumps[i].fileofs + (unsigned int)h->lumps[i].filelen > filelen)
			return;
	}

	bspxheader = h;
}

/*
=================
Mod_CheckFullbrights -- johnfitz
=================
*/
static qboolean Mod_CheckFullbrights (byte *pixels, int count)
{
	int i;
	for (i = 0; i < count; i++)
	{
		if (*pixels++ > 223)
			return true;
	}
	return false;
}

static int Mod_WadTransparentIndex (const char *name)
{
	if (!name)
		return -1;
	if (name[0] == '{')
		return 255; // Quake fence textures
	if (!q_strncasecmp(name, "sky", 3))
		return 0; // the classic Quake sky overlay uses palette index 0 as its mask
	return -1;
}

static texture_t *Mod_LoadMipTex(miptex_t *mt, byte *lumpend, enum srcformat *fmt,
	unsigned int *width, unsigned int *height, unsigned int *pixelbytes,
	qboolean *has_source_pixels, qboolean *has_custom_palette)
{
	//if offsets[0] is 0, then we've no legacy data (offsets[3] signifies the end of the extension data.
	byte *extdata;
	texture_t *tx;
	byte *srcdata = NULL;
	const byte *palette = NULL;
	unsigned int palette_colors = 0;
	size_t sz;
	size_t allocbytes;
	qboolean convert_palette = false;
	int shift = 0;

	*has_source_pixels = false;
	*has_custom_palette = false;

	if (loadmodel->bspversion == BSPVERSION_QUAKE64)
		extdata = lumpend;	//don't bother, I'm too lazy to validate offsets.
	else if (!mt->offsets[0])	//the legacy data was omitted. we may still have block-compression though.
		extdata = (byte*)(mt+1);
	else if (mt->width > 0 && mt->height > 0 && mt->offsets[0] == sizeof(miptex_t))
	{	// Check the standard four-mip layout without trusting unvalidated offsets.
		size_t palette_offset = sizeof(miptex_t);
		qboolean standard_layout = true;
		int level;
		for (level = 0; level < MIPLEVELS; level++)
		{
			size_t mipwidth = (size_t)((unsigned int)mt->width >> level);
			size_t mipheight = (size_t)((unsigned int)mt->height >> level);
			size_t level_size;
			if (mt->offsets[level] < 0 || (size_t)mt->offsets[level] != palette_offset ||
				(mipwidth && mipheight > (size_t)-1 / mipwidth))
			{
				standard_layout = false;
				break;
			}
			level_size = mipwidth * mipheight;
			if (palette_offset > (size_t)-1 - level_size)
			{
				standard_layout = false;
				break;
			}
			palette_offset += level_size;
		}
		if (standard_layout && lumpend >= (byte*)mt &&
			palette_offset <= (size_t)(lumpend - (byte*)mt))
		{
			extdata = (byte*)mt + palette_offset;
			WAD_ParsePalette((byte*)mt, (size_t)(lumpend - (byte*)mt), palette_offset, &palette, &palette_colors);
			// WAD3 stores a per-texture palette after the last mip level.
		}
		else
			extdata = lumpend;
	}
	else	//the numbers don't match what we expect... something weird is going on here... don't misinterpret it.
		extdata = lumpend;

	if (extdata <= lumpend && (size_t)(lumpend - extdata) >= 4 &&
		extdata[0] == 0 && extdata[1] == 0xfb && extdata[2] == 0x2b && extdata[3] == 0xaf)
	for (extdata += 4; extdata <= lumpend && (size_t)(lumpend - extdata) > 8; extdata += sz)
	{
		size_t remaining = (size_t)(lumpend - extdata);
		sz = (size_t)extdata[0] | ((size_t)extdata[1] << 8) |
			((size_t)extdata[2] << 16) | ((size_t)extdata[3] << 24);
		if (sz < 8 || sz > remaining)	break;	//bad! bad! bad!
		else if (sz <= 16)	continue;	//nope, no idea

		*fmt = TexMgr_FormatForCode((char*)extdata+4);
		if (*fmt == SRC_EXTERNAL)
			continue;	//nope, no idea

		*width = (extdata[8]<<0)|(extdata[9]<<8)|(extdata[10]<<16)|(extdata[11]<<24);
		*height = (extdata[12]<<0)|(extdata[13]<<8)|(extdata[14]<<16)|(extdata[15]<<24);

		if (*width != (unsigned int)TexMgr_SafeTextureSize(*width) ||
			*height != (unsigned int)TexMgr_SafeTextureSize(*height))
			continue;	//nope, can't use that. drivers are too lame (or gl_max_size is too low).

		*pixelbytes = TexMgr_ImageSize(*width, *height, *fmt);
		if ((size_t)*pixelbytes <= (size_t)-1 - 16 && 16 + (size_t)*pixelbytes == sz)
			srcdata = extdata+16;
		break;
	}

	if (!srcdata)
	{	//no replacements, load the 8bit data.
		*fmt = SRC_INDEXED;
		*width = mt->width;
		*height = mt->height;
		*pixelbytes = mt->width*mt->height;

		if (loadmodel->bspversion == BSPVERSION_QUAKE64)
		{
			miptex64_t *mt64 = (miptex64_t*)mt;
			srcdata = (byte*)(mt64 + 1);	//revert to lameness
			shift = mt64->shift;
		}
		else if (mt->offsets[0] > 0 && lumpend >= (byte*)mt &&
			(size_t)mt->offsets[0] <= (size_t)(lumpend - (byte*)mt))
		{
			srcdata = (byte*)mt + (size_t)mt->offsets[0];
		}
	}

	if (srcdata)
	{
		// ericw -- check for pixels extending past the end of the lump.
		// appears in the wild; e.g. jam2_tronyn.bsp (func_mapjam2),
		// kellbase1.bsp (quoth), and can lead to a segfault if we read past
		// the end of the .bsp file buffer
		if (srcdata > lumpend || (size_t)*pixelbytes > (size_t)(lumpend - srcdata))
		{
			Con_DPrintf("Texture %s extends past end of lump\n", mt->name);
			srcdata = NULL;
			*fmt = SRC_INDEXED;
			*width = mt->width;
			*height = mt->height;
			*pixelbytes = mt->width * mt->height;
		}
		else
			*has_source_pixels = true;
	}

	if (srcdata && *has_source_pixels && palette && *fmt == SRC_INDEXED &&
		mt->offsets[0] == sizeof(miptex_t))
		convert_palette = true;

	allocbytes = *pixelbytes;
	if (convert_palette)
	{
		*fmt = SRC_RGBA;
		*pixelbytes = TexMgr_ImageSize(*width, *height, SRC_RGBA);
		allocbytes = *pixelbytes;
		*has_custom_palette = true;
	}

	tx = (texture_t *) Hunk_AllocName (sizeof(texture_t) + allocbytes, loadname );
	memcpy (tx->name, mt->name, sizeof(tx->name));
	tx->name[sizeof(tx->name)-1] = 0;	//just in case...
	tx->width = mt->width;
	tx->height = mt->height;
	tx->shift = shift;

	if (srcdata && *has_source_pixels)
	{
		if (convert_palette)
			WAD_ConvertIndexedToRGBA(srcdata, (size_t)*width * *height, palette, palette_colors,
				Mod_WadTransparentIndex(tx->name), (byte *)(tx+1));
		else
			memcpy (tx+1, srcdata, *pixelbytes);
	}
	else
	{
		size_t x,y;
		for(y=0;y<tx->height;y++)
			for(x=0;x<tx->width;x++)
				((byte*)(tx+1))[y*tx->width+x] = (((x>>2)^(y>>2))&1)?6:2;
	}
	return tx;
}

#define MAX_MAP_WADS 32

static qboolean Mod_LoadMapWadArchive (wadarchive_t *archive, const char *path, const char *basename, const char *mapname)
{
	char candidate[MAX_OSPATH];
	qboolean absolute_path;

	if (!path || !path[0])
		return false;

	absolute_path = path[0] == '/' || (path[0] && path[1] == ':');
	if (!absolute_path && WAD_ArchiveLoad(archive, path))
		return true;
	if (basename && basename[0] && strcmp(path, basename) && WAD_ArchiveLoad(archive, basename))
		return true;
	if (mapname && mapname[0] && basename && basename[0])
	{
		q_snprintf(candidate, sizeof(candidate), "maps/%s/%s", mapname, basename);
		if (WAD_ArchiveLoad(archive, candidate))
			return true;
		q_snprintf(candidate, sizeof(candidate), "maps/%s", basename);
		if (WAD_ArchiveLoad(archive, candidate))
			return true;
	}
	return false;
}

static int Mod_LoadMapWads (wadarchive_t *archives, int max_archives)
{
	char wadlist[2048];
	char mapname[MAX_QPATH];
	char *entry;
	const char *parsed;
	int count = 0;

	if (!archives || max_archives <= 0 || !loadmodel->entities)
		return 0;
	parsed = Mod_ParseWorldspawnKey(loadmodel, "wad", wadlist, sizeof(wadlist));
	if (!parsed || !wadlist[0])
		return 0;

	COM_FileBase(loadmodel->name, mapname, sizeof(mapname));
	entry = wadlist;
	while (*entry && count < max_archives)
	{
		char *next = strchr(entry, ';');
		char normalized[MAX_OSPATH];
		char basename[MAX_OSPATH];
		size_t i;
		char *begin;
		char *end;

		if (next)
			*next = '\0';
		begin = entry;
		while (*begin == ' ' || *begin == '\t')
			begin++;
		end = begin + strlen(begin);
		while (end > begin && (end[-1] == ' ' || end[-1] == '\t'))
			*--end = '\0';
		q_strlcpy(normalized, begin, sizeof(normalized));
		for (i = 0; normalized[i]; i++)
			if (normalized[i] == '\\')
				normalized[i] = '/';
		q_strlcpy(basename, COM_SkipPath(normalized), sizeof(basename));

		if (normalized[0] && Mod_LoadMapWadArchive(&archives[count], normalized, basename, mapname))
		{
			Con_DPrintf("Loaded map WAD %s (WAD%d)\n", basename, archives[count].version);
			count++;
		}
		else if (normalized[0])
			Con_DPrintf("Couldn't load map WAD %s\n", basename[0] ? basename : normalized);

		if (!next)
			break;
		entry = next + 1;
	}
	return count;
}

static texture_t *Mod_LoadWadMipTex (const wadmiptex_t *miptex, const char *name,
	enum srcformat *fmt, unsigned int *width, unsigned int *height, unsigned int *pixelbytes)
{
	texture_t *tx;
	size_t bytes;

	if (!miptex || !miptex->pixels || !miptex->width || !miptex->height ||
		miptex->pixel_count != (size_t)miptex->width * miptex->height)
		return NULL;

	*width = miptex->width;
	*height = miptex->height;
	if (miptex->palette && miptex->palette_colors)
	{
		*fmt = SRC_RGBA;
		bytes = TexMgr_ImageSize(*width, *height, SRC_RGBA);
	}
	else
	{
		*fmt = SRC_INDEXED;
		bytes = miptex->pixel_count;
	}
	if (bytes > UINT_MAX)
		return NULL;
	*pixelbytes = (unsigned int)bytes;

	tx = (texture_t *)Hunk_AllocName(sizeof(texture_t) + bytes, loadname);
	memset(tx, 0, sizeof(*tx));
	q_strlcpy(tx->name, name && name[0] ? name : miptex->name, sizeof(tx->name));
	tx->width = *width;
	tx->height = *height;
	if (*fmt == SRC_RGBA)
		WAD_ConvertIndexedToRGBA(miptex->pixels, miptex->pixel_count,
			miptex->palette, miptex->palette_colors, Mod_WadTransparentIndex(tx->name), (byte *)(tx+1));
	else
		memcpy(tx+1, miptex->pixels, miptex->pixel_count);
	return tx;
}

static texture_t *Mod_ApplyWadPalette (texture_t *indexed_texture, const wadmiptex_t *miptex,
	enum srcformat *fmt, unsigned int *pixelbytes)
{
	texture_t *rgba_texture;
	size_t pixel_count, bytes;

	if (!indexed_texture || !miptex || !miptex->palette || !miptex->palette_colors || *fmt != SRC_INDEXED)
		return indexed_texture;
	pixel_count = (size_t)indexed_texture->width * indexed_texture->height;
	if (pixel_count > (size_t)-1 / 4)
		return indexed_texture;
	bytes = pixel_count * 4;
	if (bytes > UINT_MAX)
		return indexed_texture;

	rgba_texture = (texture_t *)Hunk_AllocName(sizeof(texture_t) + bytes, loadname);
	memcpy(rgba_texture, indexed_texture, sizeof(*rgba_texture));
	WAD_ConvertIndexedToRGBA((byte *)(indexed_texture+1), pixel_count,
		miptex->palette, miptex->palette_colors,
		Mod_WadTransparentIndex(indexed_texture->name), (byte *)(rgba_texture+1));
	*fmt = SRC_RGBA;
	*pixelbytes = (unsigned int)bytes;
	return rgba_texture;
}

/*
=================
Mod_CheckAnimTextureArrayQ64

Quake64 bsp
Check if we have any missing textures in the array
=================
*/
static qboolean Mod_CheckAnimTextureArrayQ64(texture_t *anims[], int numTex)
{
	int i;

	for (i = 0; i < numTex; i++)
	{
		if (!anims[i])
			return false;
	}
	return true;
}

/*
=================
Mod_LoadTextures
=================
*/
static void Mod_LoadTextures (lump_t *l)
{
	int		i, j, num, maxanim, altmax;
	miptex_t	*mt;
	texture_t	*tx, *tx2;
	texture_t	*anims[10];
	texture_t	*altanims[10];
	dmiptexlump_t	*m;
//johnfitz -- more variables
	char		texturename[64];
	int			nummiptex;
	src_offset_t		offset;
	int			mark, fwidth, fheight;
	char		filename[MAX_OSPATH], mapname[MAX_OSPATH];
	byte		*data;
//johnfitz
	qboolean malloced;	//spike
	enum srcformat fmt;	//spike
	unsigned int imgwidth, imgheight, imgpixels;
	unsigned int mipend;
	src_offset_t texture_offset;
	const char *texture_source;
	int num_map_wads;
	wadarchive_t map_wads[MAX_MAP_WADS];

	//johnfitz -- don't return early if no textures; still need to create dummy texture
	if (!l->filelen)
	{
		Con_Printf ("Mod_LoadTextures: no textures in bsp file\n");
		nummiptex = 0;
		m = NULL; // avoid bogus compiler warning
	}
	else
	{
		m = (dmiptexlump_t *)(mod_base + l->fileofs);
		m->nummiptex = LittleLong (m->nummiptex);
		nummiptex = m->nummiptex;
	}
	//johnfitz

	loadmodel->numtextures = nummiptex + 2; //johnfitz -- need 2 dummy texture chains for missing textures
	loadmodel->textures = (texture_t **) Hunk_AllocName (loadmodel->numtextures * sizeof(*loadmodel->textures) , loadname);
	memset(map_wads, 0, sizeof(map_wads));
	num_map_wads = (nummiptex && loadmodel->bspversion != BSPVERSION_QUAKE64) ?
		Mod_LoadMapWads(map_wads, MAX_MAP_WADS) : 0;

	//spike -- rewrote this loop to run backwards (to make it easier to track the end of the miptex) and added handling for extra texture block compression.
	for (i = nummiptex, mipend=l->filelen; i --> 0; )
	{
		qboolean has_source_pixels = false;
		qboolean has_custom_palette = false;
		qboolean source_in_memory = false;
		qboolean found_wad_texture = false;
		wadmiptex_t wad_texture;

		m->dataofs[i] = LittleLong(m->dataofs[i]);
		if (m->dataofs[i] == -1)
			continue;
		if ((unsigned int)m->dataofs[i] >= mipend)
			mipend = l->filelen;	//o.O something weird!
		mt = (miptex_t *)((byte *)m + m->dataofs[i]);
		mt->width = LittleLong (mt->width);
		mt->height = LittleLong (mt->height);
		for (j=0 ; j<MIPLEVELS ; j++)
			mt->offsets[j] = LittleLong (mt->offsets[j]);

		memset(&wad_texture, 0, sizeof(wad_texture));
		if (num_map_wads)
		{
			for (j = 0; j < num_map_wads; j++)
				if (WAD_ArchiveFindMipTex(&map_wads[j], mt->name, &wad_texture))
				{
					found_wad_texture = true;
					break;
				}
		}

		if ((!mt->width || !mt->height) && !mt->offsets[0] && found_wad_texture)
		{
			mt->width = wad_texture.width;
			mt->height = wad_texture.height;
		}
		if (mt->width == 0 || mt->height == 0)
		{
			Con_Warning ("Zero sized texture %s in %s!\n", mt->name, loadmodel->name);
			continue;
		}

		if ( (mt->width & 15) || (mt->height & 15) )
		{
			if (loadmodel->bspversion != BSPVERSION_QUAKE64)
				Con_Warning ("Texture %s (%d x %d) is not 16 aligned\n", mt->name, mt->width, mt->height);
		}

		if (!mt->offsets[0] && found_wad_texture)
		{
			tx = Mod_LoadWadMipTex(&wad_texture, mt->name, &fmt, &imgwidth, &imgheight, &imgpixels);
			if (tx)
			{
				has_source_pixels = true;
				has_custom_palette = fmt == SRC_RGBA;
				source_in_memory = true;
			}
		}
		else
			tx = NULL;

		if (!tx)
			tx = Mod_LoadMipTex(mt, (mod_base + l->fileofs + mipend), &fmt, &imgwidth, &imgheight,
				&imgpixels, &has_source_pixels, &has_custom_palette);
		if (has_custom_palette)
			source_in_memory = true;
		if (!has_custom_palette && has_source_pixels && fmt == SRC_INDEXED && found_wad_texture && wad_texture.palette)
		{
			tx = Mod_ApplyWadPalette(tx, &wad_texture, &fmt, &imgpixels);
			has_custom_palette = fmt == SRC_RGBA;
			source_in_memory = has_custom_palette;
		}
		loadmodel->textures[i] = tx;
		tx->normalmap = NULL;

		mipend = m->dataofs[i];
		texture_source = source_in_memory ? "" : loadmodel->name;
		texture_offset = source_in_memory ? (src_offset_t)(tx+1) :
			(src_offset_t)(mt+1) - (src_offset_t)mod_base;

		if (!tx->name[0]) // woods (aerowalk.bsp)
		{
			q_snprintf(tx->name, sizeof(tx->name), "unnamed%d", i);
			Con_DPrintf ("unnamed texture in %s, renaming to %s\n", loadmodel->name, tx->name);
		}

		if (tx->name[0] && strchr(tx->name + 1, '*')) // woods (oldcrat.bsp)
		{
			char safename[sizeof(tx->name)];

			q_strlcpy(safename, tx->name, sizeof(safename));

			for (size_t k = 1; safename[k]; ++k)
				if (safename[k] == '*')
					safename[k] = '#';

			Con_DPrintf("texture \"%s\" in %s renamed to \"%s\" to avoid wildcard\n",
				tx->name, loadmodel->name, safename);

			q_strlcpy(tx->name, safename, sizeof(tx->name));
		}

		//johnfitz -- lots of changes
		if (!isDedicated) //no texture uploading for dedicated server
		{
			if (!q_strncasecmp(tx->name,"sky",3)) //sky texture //also note -- was Q_strncmp, changed to match qbsp
			{
				if (!gl_load24bit.value || !Sky_LoadExternalTextures(loadmodel, tx)) // woods #extsky
				{
					if (loadmodel->bspversion == BSPVERSION_QUAKE64)
						Sky_LoadTextureQ64 (loadmodel, tx);
					else
						Sky_LoadTexture (loadmodel, tx, fmt, imgwidth, imgheight);
				}
			}
			else if (tx->name[0] == '*') //warping texture
			{
				enum srcformat rfmt = SRC_RGBA;
				fwidth = fheight = 0;
				malloced = false;
				//external textures -- first look in "textures/mapname/" then look in "textures/"
				mark = Hunk_LowMark();
				COM_StripExtension (loadmodel->name + 5, mapname, sizeof(mapname));
				q_snprintf (filename, sizeof(filename), "textures/%s/#%s", mapname, tx->name+1); //this also replaces the '*' with a '#'
				
				if (gl_load24bit.value == 2) // woods #load24bit2
				{
					data = /*!gl_load24bit.value ? NULL : */Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced); // woods load water
					if (!data)
					{
						q_snprintf (filename, sizeof(filename), "textures/#%s", tx->name+1);
						data = /*!gl_load24bit.value ? NULL : */Image_LoadImage (filename, &fwidth, &fheight, &rfmt, &malloced); // woods load water
					}
				}
				else
				{
					data = !gl_load24bit.value ? NULL : Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
					if (!data)
					{
						q_snprintf (filename, sizeof(filename), "textures/#%s", tx->name + 1);
						data = !gl_load24bit.value ? NULL : Image_LoadImage (filename, &fwidth, &fheight, &rfmt, &malloced);
					}
				}

				//now load whatever we found
				if (data && !r_fastturb.value) //load external image // woods #fastturb
				{
					q_strlcpy (texturename, filename, sizeof(texturename));
					tx->gltexture = TexMgr_LoadImage (loadmodel, texturename, fwidth, fheight,
						rfmt, data, filename, 0, TEXPREF_MIPMAP); // woods #watermip
				}
				else //use the texture from the bsp file
				{
					q_snprintf (texturename, sizeof(texturename), "%s:%s", loadmodel->name, tx->name);
					offset = texture_offset;
					tx->gltexture = TexMgr_LoadImage (loadmodel, texturename, imgwidth, imgheight,
						fmt, (byte *)(tx+1), texture_source, offset, TEXPREF_MIPMAP); // woods #watermip
				}

				Hunk_FreeToLowMark (mark);
				if (malloced)
					free(data);
			}
			else //regular texture
			{
				// ericw -- fence textures
				int	extraflags;
				enum srcformat rfmt = SRC_RGBA;
				fwidth = fheight = 0;
				malloced = false;

				extraflags = 0;
				if (tx->name[0] == '{')
					extraflags |= TEXPREF_ALPHA;
				// ericw

				//external textures -- first look in "textures/mapname/" then look in "textures/"
				mark = Hunk_LowMark ();
				COM_StripExtension (loadmodel->name + 5, mapname, sizeof(mapname));
				q_snprintf (filename, sizeof(filename), "textures/%s/%s", mapname, tx->name);

				if (gl_load24bit.value == 2) // woods #load24bit2
				{
					qboolean brushbsp = isSpecialMap(mapname);

					if (brushbsp)
						data = Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
					else
						data = (!gl_load24bit.value || gl_load24bit.value == 2) ? NULL : Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
					if (!data)
					{
						q_snprintf(filename, sizeof(filename), "textures/%s", tx->name);
						if (brushbsp)
							data = Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
						else
							data = (!gl_load24bit.value || gl_load24bit.value == 2) ? NULL : Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
					}
				}
				else
				{
					data = (!gl_load24bit.value || gl_load24bit.value == 2) ? NULL : Image_LoadImage(filename, &fwidth, &fheight, &rfmt, &malloced);
					if (!data)
					{
						q_snprintf (filename, sizeof(filename), "textures/#%s", tx->name + 1);
						data = (!gl_load24bit.value || gl_load24bit.value == 2) ? NULL : Image_LoadImage (filename, &fwidth, &fheight, &rfmt, &malloced);
					}
				}

				//now load whatever we found
				if (data) //load external image
				{
					char filename2[MAX_OSPATH];
					tx->gltexture = TexMgr_LoadImage (loadmodel, filename, fwidth, fheight,
						rfmt, data, filename, 0, TEXPREF_MIPMAP | extraflags );

					//now try to load glow/luma image from the same place
					if (malloced)
						free(data);
					Hunk_FreeToLowMark (mark);
					q_snprintf (filename2, sizeof(filename2), "%s_glow", filename);
					data = (!gl_load24bit.value || gl_load24bit.value == 2)?NULL:Image_LoadImage (filename2, &fwidth, &fheight, &rfmt, &malloced);
					if (!data)
					{
						q_snprintf (filename2, sizeof(filename2), "%s_luma", filename);
						data = (!gl_load24bit.value || gl_load24bit.value == 2)?NULL:Image_LoadImage (filename2, &fwidth, &fheight, &rfmt, &malloced);
					}

					if (data)
						tx->fullbright = TexMgr_LoadImage (loadmodel, filename2, fwidth, fheight,
							rfmt, data, filename2, 0, TEXPREF_MIPMAP | extraflags );
				}
				else //use the texture from the bsp file
				{
					q_snprintf (texturename, sizeof(texturename), "%s:%s", loadmodel->name, tx->name);
					offset = texture_offset;
					if (fmt == SRC_INDEXED && Mod_CheckFullbrights ((byte *)(tx+1), imgpixels))
					{
						tx->gltexture = TexMgr_LoadImage (loadmodel, texturename, imgwidth, imgheight,
							fmt, (byte *)(tx+1), texture_source, offset, TEXPREF_MIPMAP | TEXPREF_NOBRIGHT | extraflags);
						q_snprintf (texturename, sizeof(texturename), "%s:%s_glow", loadmodel->name, tx->name);
						tx->fullbright = TexMgr_LoadImage (loadmodel, texturename, imgwidth, imgheight,
							fmt, (byte *)(tx+1), texture_source, offset, TEXPREF_MIPMAP | TEXPREF_FULLBRIGHT | extraflags);
					}
					else
					{
						tx->gltexture = TexMgr_LoadImage (loadmodel, texturename, imgwidth, imgheight,
							fmt, (byte *)(tx+1), texture_source, offset, TEXPREF_MIPMAP | extraflags);
					}
				}
				if (malloced)
					free(data);
				Hunk_FreeToLowMark (mark);
			}
		}
		// Load optional BSP texture normal maps from the active game's loose/pak search path.
		// Image_LoadImage resolves this to textures/<texture-name>_n.png (among its supported formats).
		if (tx->name[0] && tx->name[0] != '*' && q_strncasecmp(tx->name, "sky", 3))
		{
			char normalmap_path[MAX_OSPATH];
			char normalmap_name[MAX_QPATH];
			q_snprintf(normalmap_path, sizeof(normalmap_path), "textures/%s_n", tx->name);
			q_snprintf(normalmap_name, sizeof(normalmap_name), "normal:%s", tx->name);
			tx->normalmap = TexMgr_LoadImage(loadmodel, normalmap_name, 0, 0, SRC_EXTERNAL,
				NULL, normalmap_path, 0, TEXPREF_ALLOWMISSING | TEXPREF_MIPMAP);
		}
		//johnfitz
	}

	//johnfitz -- last 2 slots in array should be filled with dummy textures
	loadmodel->textures[loadmodel->numtextures-2] = r_notexture_mip; //for lightmapped surfs
	loadmodel->textures[loadmodel->numtextures-1] = r_notexture_mip2; //for SURF_DRAWTILED surfs

//
// sequence the animations
//
	for (i=0 ; i<nummiptex ; i++)
	{
		tx = loadmodel->textures[i];
		if (!tx || tx->name[0] != '+')
			continue;
		if (tx->anim_next)
			continue;	// already sequenced

	// find the number of frames in the animation
		memset (anims, 0, sizeof(anims));
		memset (altanims, 0, sizeof(altanims));

		maxanim = tx->name[1];
		altmax = 0;
		if (maxanim >= 'a' && maxanim <= 'z')
			maxanim -= 'a' - 'A';
		if (maxanim >= '0' && maxanim <= '9')
		{
			maxanim -= '0';
			altmax = 0;
			anims[maxanim] = tx;
			maxanim++;
		}
		else if (maxanim >= 'A' && maxanim <= 'J')
		{
			altmax = maxanim - 'A';
			maxanim = 0;
			altanims[altmax] = tx;
			altmax++;
		}
		else
			Sys_Error ("Bad animating texture %s", tx->name);

		for (j=i+1 ; j<nummiptex ; j++)
		{
			tx2 = loadmodel->textures[j];
			if (!tx2 || tx2->name[0] != '+')
				continue;
			if (strcmp (tx2->name+2, tx->name+2))
				continue;

			num = tx2->name[1];
			if (num >= 'a' && num <= 'z')
				num -= 'a' - 'A';
			if (num >= '0' && num <= '9')
			{
				num -= '0';
				anims[num] = tx2;
				if (num+1 > maxanim)
					maxanim = num + 1;
			}
			else if (num >= 'A' && num <= 'J')
			{
				num = num - 'A';
				altanims[num] = tx2;
				if (num+1 > altmax)
					altmax = num+1;
			}
			else
				Sys_Error ("Bad animating texture %s", tx->name);
		}

		if (loadmodel->bspversion == BSPVERSION_QUAKE64 && !Mod_CheckAnimTextureArrayQ64(anims, maxanim))
			continue; // Just pretend this is a normal texture

#define	ANIM_CYCLE	2
	// link them all together
		for (j=0 ; j<maxanim ; j++)
		{
			tx2 = anims[j];
			if (!tx2)
				Sys_Error ("Missing frame %i of %s",j, tx->name);
			tx2->anim_total = maxanim * ANIM_CYCLE;
			tx2->anim_min = j * ANIM_CYCLE;
			tx2->anim_max = (j+1) * ANIM_CYCLE;
			tx2->anim_next = anims[ (j+1)%maxanim ];
			if (altmax)
				tx2->alternate_anims = altanims[0];
		}
		for (j=0 ; j<altmax ; j++)
		{
			tx2 = altanims[j];
			if (!tx2)
				Sys_Error ("Missing frame %i of %s",j, tx->name);
			tx2->anim_total = altmax * ANIM_CYCLE;
			tx2->anim_min = j * ANIM_CYCLE;
			tx2->anim_max = (j+1) * ANIM_CYCLE;
			tx2->anim_next = altanims[ (j+1)%altmax ];
			if (maxanim)
				tx2->alternate_anims = anims[0];
		}
	}

	for (i = 0; i < num_map_wads; i++)
		WAD_ArchiveFree(&map_wads[i]);
}

/*
=================
Mod_LoadLighting -- johnfitz -- replaced with lit support code via lordhavoc
=================
*/
static void Mod_LoadLighting (lump_t *l)
{
	int i, mark;
	byte *in, *out, *data;
	byte d, q64_b0, q64_b1;
	char litfilename[MAX_OSPATH];
	unsigned int path_id;
	int	bspxsize;

	loadmodel->flags &= ~MOD_HDRLIGHTING; //just in case.
	loadmodel->lightdata = NULL;
	// LordHavoc: check for a .lit file
	q_strlcpy(litfilename, loadmodel->name, sizeof(litfilename));
	COM_StripExtension(litfilename, litfilename, sizeof(litfilename));
	q_strlcat(litfilename, ".lit", sizeof(litfilename));
	mark = Hunk_LowMark();
	data = NULL;

	if (gl_loadlitfiles.value >= 1) // woods #loadlits #litdir
	{
		char altlitfilename[MAX_OSPATH];
		qboolean try_external = false;

		// Check if we should try external lits first
		if (gl_loadlitfiles.value >= 2 && external_lits_dir.string[0])
		{
			q_snprintf(altlitfilename, sizeof(altlitfilename), "maps/%s/%s",
				external_lits_dir.string, COM_SkipPath(litfilename));

			if (gl_loadlitfiles.value == 2 ||
				(gl_loadlitfiles.value == 3 && (rand() & 1)))
			{
				try_external = true;
			}

			if (try_external && COM_FileExists(altlitfilename, NULL))
			{
				Con_DPrintf2("trying to load %s\n", altlitfilename);
				data = (byte*)COM_LoadHunkFile(altlitfilename, &path_id);
			}
		}

		// Load standard .lit file if no external data loaded
		if (!data)
			data = (byte*)COM_LoadHunkFile(litfilename, &path_id);
	}
	if (data)
	{
		// use lit file only from the same gamedir as the map
		// itself or from a searchpath with higher priority.
		if (path_id < loadmodel->path_id)
		{
			Hunk_FreeToLowMark(mark);
			Con_DPrintf("ignored %s from a gamedir with lower priority\n", litfilename);
		}
		else
		if (data[0] == 'Q' && data[1] == 'L' && data[2] == 'I' && data[3] == 'T')
		{
			i = LittleLong(((int *)data)[1]);
			if (i == 1)
			{
				if (8+l->filelen*3 == com_filesize)
				{
					Con_DPrintf2("%s loaded (ldr)\n", litfilename);
					loadmodel->lightdata = data + 8;
					loadmodel->lightdatasamples = l->filelen;
					return;
				}
				Hunk_FreeToLowMark(mark);
				Con_Printf("Outdated .lit file (%s should be %u bytes, not %u)\n", litfilename, 8+l->filelen*3, (unsigned)com_filesize);
			}
			else if (i == 0x10001)
			{
				if (8+l->filelen*4 == com_filesize)
				{
					Con_DPrintf2("%s loaded (hdr)\n", litfilename);
					loadmodel->lightdata = data + 8;
					loadmodel->lightdatasamples = l->filelen;
					loadmodel->flags |= MOD_HDRLIGHTING;
					for (i = 0; i < loadmodel->lightdatasamples; i++)
						((int*)loadmodel->lightdata)[i] = LittleLong(((int*)loadmodel->lightdata)[i]);
					return;
				}
				Hunk_FreeToLowMark(mark);
				Con_Printf("Outdated .lit file (%s should be %u bytes, not %u)\n", litfilename, 8+l->filelen*4, (unsigned)com_filesize);
			}
			else
			{
				Hunk_FreeToLowMark(mark);
				Con_Printf("Unknown .lit file version (%d)\n", i);
			}
		}
		else
		{
			Hunk_FreeToLowMark(mark);
			Con_Printf("Corrupt .lit file (old version?), ignoring\n");
		}
	}
	// LordHavoc: no .lit found, expand the white lighting data to color

	// Quake64 bsp lighmap data
	if (loadmodel->bspversion == BSPVERSION_QUAKE64 && l->filelen)
	{
		// RGB lightmap samples are packed in 16bits.
		// RRRRR GGGGG BBBBBB

		loadmodel->lightdata = (byte *) Hunk_AllocName ( (l->filelen / 2)*3, litfilename);
		loadmodel->lightdatasamples = (l->filelen / 2);
		in = mod_base + l->fileofs;
		out = loadmodel->lightdata;

		for (unsigned int i = 0;i < (l->filelen / 2) ;i++)
		{
			q64_b0 = *in++;
			q64_b1 = *in++;

			*out++ = q64_b0 & 0xf8;/* 0b11111000 */
			*out++ = ((q64_b0 & 0x07) << 5) + ((q64_b1 & 0xc0) >> 5);/* 0b00000111, 0b11000000 */
			*out++ = (q64_b1 & 0x3f) << 2;/* 0b00111111 */
		}
		return;
	}

	if (gl_loadlitfiles.value > 0) // woods #loadlits
	{
		in = Q1BSPX_FindLump("LIGHTING_E5BGR9", &bspxsize);
		if (in && (!l->filelen || (bspxsize && bspxsize == l->filelen * 4)))
		{
			loadmodel->lightdata = (byte*)Hunk_AllocName(bspxsize, litfilename);
			loadmodel->lightdatasamples = bspxsize / 4;
			memcpy(loadmodel->lightdata, in, bspxsize);
			loadmodel->flags |= MOD_HDRLIGHTING;
			Con_DPrintf("bspx hdr lighting loaded\n");
			for (i = 0; i < loadmodel->lightdatasamples; i++)    // native endian...
				((int*)loadmodel->lightdata)[i] = LittleLong(((int*)loadmodel->lightdata)[i]);
			return;
		}
		in = Q1BSPX_FindLump("RGBLIGHTING", &bspxsize);
		if (in && (!l->filelen || (bspxsize && bspxsize == l->filelen * 3)))
		{
			loadmodel->lightdata = (byte*)Hunk_AllocName(bspxsize, litfilename);
			loadmodel->lightdatasamples = bspxsize / 3;
			memcpy(loadmodel->lightdata, in, bspxsize);
			Con_DPrintf("bspx ldr lighting loaded\n");
			return;
		}
	}
	else {
		Con_DPrintf2("gl_loadlitfiles 0: ignoring BSPX colored lighting lumps\n");
	}

	if (l->filelen)
	{
		loadmodel->lightdata = (byte *) Hunk_AllocName ( l->filelen*3, litfilename);
		loadmodel->lightdatasamples = l->filelen;
		in = loadmodel->lightdata + l->filelen*2; // place the file at the end, so it will not be overwritten until the very last write
		out = loadmodel->lightdata;
		memcpy (in, mod_base + l->fileofs, l->filelen);
		for (unsigned int i = 0;i < l->filelen;i++)
		{
			d = *in++;
			*out++ = d;
			*out++ = d;
			*out++ = d;
		}
		return;
	}
}


/*
=================
Mod_LoadVisibility
=================
*/
static void Mod_LoadVisibility (lump_t *l)
{
	loadmodel->viswarn = false;
	if (!l->filelen)
	{
		loadmodel->visdata = NULL;
		return;
	}
	loadmodel->visdata = (byte *) Hunk_AllocName ( l->filelen, loadname);
	memcpy (loadmodel->visdata, mod_base + l->fileofs, l->filelen);
}


/*
=================
Mod_LoadEntities
=================
*/
static void Mod_LoadEntities (lump_t *l)
{
	char	basemapname[MAX_QPATH];
	char	entfilename[MAX_QPATH];
	char		*ents;
	int		mark;
	unsigned int	path_id;
	unsigned int	crc = 0;

	if (! external_ents.value)
		goto _load_embedded;

	mark = Hunk_LowMark();
	if (l->filelen > 0) {
		crc = CRC_Block(mod_base + l->fileofs, l->filelen - 1);
	}

	q_strlcpy(basemapname, loadmodel->name, sizeof(basemapname));
	COM_StripExtension(basemapname, basemapname, sizeof(basemapname));

	
	q_snprintf(entfilename, sizeof(entfilename), "maps/%s/%s@%04x.ent", external_ents_dir.string, COM_SkipPath(basemapname), crc);
	if (external_ents_dir.string && COM_FileExists(entfilename, NULL))
	{
		Con_DPrintf2("trying to load %s\n", entfilename);
		ents = (char*)COM_LoadHunkFile(entfilename, &path_id);
	}
	else
	{
		q_snprintf(entfilename, sizeof(entfilename), "%s@%04x.ent", basemapname, crc);
		Con_DPrintf2("trying to load %s\n", entfilename);
		ents = (char *) COM_LoadHunkFile (entfilename, &path_id);
	}

	if (!ents)
	{
		q_snprintf(entfilename, sizeof(entfilename), "maps/%s/%s.ent", external_ents_dir.string, COM_SkipPath(basemapname));
		if (external_ents_dir.string && COM_FileExists(entfilename, NULL))
		{
			Con_DPrintf2("trying to load %s\n", entfilename);
			ents = (char*)COM_LoadHunkFile(entfilename, &path_id);
		}
		else
		{
			q_snprintf(entfilename, sizeof(entfilename), "%s.ent", basemapname);
			Con_DPrintf2("trying to load %s\n", entfilename);
			ents = (char *) COM_LoadHunkFile (entfilename, &path_id);
		}
	}

	if (ents)
	{
		// use ent file only from the same gamedir as the map
		// itself or from a searchpath with higher priority.
		if (path_id < loadmodel->path_id)
		{
			Hunk_FreeToLowMark(mark);
			Con_DPrintf("ignored %s from a gamedir with lower priority\n", entfilename);
		}
		else
		{
			loadmodel->entities = ents;
			Con_DPrintf("Loaded external entity file %s\n", entfilename);
			return;
		}
	}

_load_embedded:
	if (!l->filelen)
	{
		loadmodel->entities = NULL;
		return;
	}
	loadmodel->entities = (char *) Hunk_AllocName ( l->filelen, loadname);
	memcpy (loadmodel->entities, mod_base + l->fileofs, l->filelen);
}


/*
=================
Mod_ParseWorldspawnKey
=================
(Blame Spike)
This just quickly scans the worldspawn entity for a single key. Returning both _prefixed and non prefixed keys.
(wantkey argument should not have a _prefix.)
*/
static const char *Mod_ParseWorldspawnKey(qmodel_t *mod, const char *wantkey, char *buffer, size_t sizeofbuffer)
{
	char foundkey[128];
	const char *data = COM_Parse(mod->entities);

	if (data && com_token[0] == '{')
	{
		while (1)
		{
			data = COM_Parse(data);
			if (!data)
				break; // error
			if (com_token[0] == '}')
				break; // end of worldspawn
			if (com_token[0] == '_')
				q_strlcpy(foundkey, com_token + 1, sizeof(foundkey));
			else
				q_strlcpy(foundkey, com_token, sizeof(foundkey));
			data = COM_Parse(data);
			if (!data)
				break; // error
			if (!strcmp(wantkey, foundkey))
			{
				q_strlcpy(buffer, com_token, sizeofbuffer);
				return buffer;
			}
		}
	}
	return NULL;
}


/*
=================
Mod_LoadVertexes
=================
*/
static void Mod_LoadVertexes (lump_t *l)
{
	dvertex_t	*in;
	mvertex_t	*out;
	int			i, count;

	in = (dvertex_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
	count = l->filelen / sizeof(*in);
	out = (mvertex_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

	loadmodel->vertexes = out;
	loadmodel->numvertexes = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		out->position[0] = LittleFloat (in->point[0]);
		out->position[1] = LittleFloat (in->point[1]);
		out->position[2] = LittleFloat (in->point[2]);
	}
}

/*
=================
Mod_LoadEdges
=================
*/
static void Mod_LoadEdges (lump_t *l, int bsp2)
{
	medge_t *out;
	int 	i, count;

	if (bsp2)
	{
		dledge_t *in = (dledge_t *)(mod_base + l->fileofs);

		if (l->filelen % sizeof(*in))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*in);
		out = (medge_t *) Hunk_AllocName ( (count + 1) * sizeof(*out), loadname);

		loadmodel->edges = out;
		loadmodel->numedges = count;

		for (i=0 ; i<count ; i++, in++, out++)
		{
			out->v[0] = LittleLong(in->v[0]);
			out->v[1] = LittleLong(in->v[1]);
		}
	}
	else
	{
		dsedge_t *in = (dsedge_t *)(mod_base + l->fileofs);

		if (l->filelen % sizeof(*in))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*in);
		out = (medge_t *) Hunk_AllocName ( (count + 1) * sizeof(*out), loadname);

		loadmodel->edges = out;
		loadmodel->numedges = count;

		for (i=0 ; i<count ; i++, in++, out++)
		{
			out->v[0] = (unsigned short)LittleShort(in->v[0]);
			out->v[1] = (unsigned short)LittleShort(in->v[1]);
		}
	}
}

/*
=================
Mod_LoadTexinfo
=================
*/
static void Mod_LoadTexinfo (lump_t *l)
{
	texinfo_t *in;
	mtexinfo_t *out;
	int	i, j, count, miptex;
	int missing = 0; //johnfitz

	in = (texinfo_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
	count = l->filelen / sizeof(*in);
	out = (mtexinfo_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

	loadmodel->texinfo = out;
	loadmodel->numtexinfo = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<4 ; j++)
		{
			out->vecs[0][j] = LittleFloat (in->vecs[0][j]);
			out->vecs[1][j] = LittleFloat (in->vecs[1][j]);
		}

		miptex = LittleLong (in->miptex);
		out->flags = LittleLong (in->flags);

		//johnfitz -- rewrote this section
		if (miptex >= loadmodel->numtextures-1 || !loadmodel->textures[miptex])
		{
			if (out->flags & TEX_SPECIAL)
				miptex = loadmodel->numtextures-1;
			else
				miptex = loadmodel->numtextures-2;
			out->flags |= TEX_MISSING;
			missing++;
		}
		out->texture = loadmodel->textures[miptex];
		out->materialidx = miptex;
		//johnfitz
	}

	//johnfitz: report missing textures
	if (missing && loadmodel->numtextures > 1)
		Con_Printf ("Mod_LoadTexinfo: %d texture(s) missing from BSP file\n", missing);
	//johnfitz
}

/*
================
CalcSurfaceExtents

Fills in s->texturemins[] and s->extents[]
================
*/
static void CalcSurfaceExtents (msurface_t *s, int lmshift)
{
	float	mins[2], maxs[2], val;
	int		i,j, e;
	mvertex_t	*v;
	mtexinfo_t	*tex;
	int		bmins[2], bmaxs[2];
	int lmscale;

	mins[0] = mins[1] = FLT_MAX;
	maxs[0] = maxs[1] = -FLT_MAX;

	tex = s->texinfo;

	for (i=0 ; i<s->numedges ; i++)
	{
		e = loadmodel->surfedges[s->firstedge+i];
		if (e >= 0)
			v = &loadmodel->vertexes[loadmodel->edges[e].v[0]];
		else
			v = &loadmodel->vertexes[loadmodel->edges[-e].v[1]];

		for (j=0 ; j<2 ; j++)
		{
			/* The following calculation is sensitive to floating-point
			 * precision.  It needs to produce the same result that the
			 * light compiler does, because R_BuildLightMap uses surf->
			 * extents to know the width/height of a surface's lightmap,
			 * and incorrect rounding here manifests itself as patches
			 * of "corrupted" looking lightmaps.
			 * Most light compilers are win32 executables, so they use
			 * x87 floating point.  This means the multiplies and adds
			 * are done at 80-bit precision, and the result is rounded
			 * down to 32-bits and stored in val.
			 * Adding the casts to double seems to be good enough to fix
			 * lighting glitches when Quakespasm is compiled as x86_64
			 * and using SSE2 floating-point.  A potential trouble spot
			 * is the hallway at the beginning of mfxsp17.  -- ericw
			 */
			val =	((double)v->position[0] * (double)tex->vecs[j][0]) +
				((double)v->position[1] * (double)tex->vecs[j][1]) +
				((double)v->position[2] * (double)tex->vecs[j][2]) +
				(double)tex->vecs[j][3];

			if (val < mins[j])
				mins[j] = val;
			if (val > maxs[j])
				maxs[j] = val;
		}
	}

	lmscale = 1<<lmshift;

	for (i=0 ; i<2 ; i++)
	{
		bmins[i] = floor(mins[i]/lmscale);
		bmaxs[i] = ceil(maxs[i]/lmscale);

		s->lmvecs[i][0] = s->texinfo->vecs[i][0] / lmscale;
		s->lmvecs[i][1] = s->texinfo->vecs[i][1] / lmscale;
		s->lmvecs[i][2] = s->texinfo->vecs[i][2] / lmscale;
		s->lmvecs[i][3] = s->texinfo->vecs[i][3] / lmscale - bmins[i];
		if (mod_lightscale_broken.value)
			s->lmvecscale[i] = 16;	//luxels->qu... except buggy so dlights have the wrong spread on large surfaces (blame shib7)
		else
			s->lmvecscale[i] = 1.0f/VectorLength(s->lmvecs[i]);	//luxels->qu
		s->extents[i] = bmaxs[i] - bmins[i];

		if ( !(tex->flags & TEX_SPECIAL) && s->extents[i] >= (i?LMBLOCK_HEIGHT:LMBLOCK_WIDTH)) //johnfitz -- was 512 in glquake, 256 in winquake
		{
			s->extents[i] = 1;
//			Sys_Error ("Bad surface extents");
		}
	}
}

/*
=================
Mod_CalcSurfaceBounds -- johnfitz -- calculate bounding box for per-surface frustum culling
=================
*/
static void Mod_CalcSurfaceBounds (msurface_t *s)
{
	int			i, e;
	mvertex_t	*v;

	s->mins[0] = s->mins[1] = s->mins[2] = FLT_MAX;
	s->maxs[0] = s->maxs[1] = s->maxs[2] = -FLT_MAX;

	for (i=0 ; i<s->numedges ; i++)
	{
		e = loadmodel->surfedges[s->firstedge+i];
		if (e >= 0)
			v = &loadmodel->vertexes[loadmodel->edges[e].v[0]];
		else
			v = &loadmodel->vertexes[loadmodel->edges[-e].v[1]];

		if (s->mins[0] > v->position[0])
			s->mins[0] = v->position[0];
		if (s->mins[1] > v->position[1])
			s->mins[1] = v->position[1];
		if (s->mins[2] > v->position[2])
			s->mins[2] = v->position[2];

		if (s->maxs[0] < v->position[0])
			s->maxs[0] = v->position[0];
		if (s->maxs[1] < v->position[1])
			s->maxs[1] = v->position[1];
		if (s->maxs[2] < v->position[2])
			s->maxs[2] = v->position[2];
	}
}

/*
=================
Mod_LoadFaces
=================
*/
static void Mod_LoadFaces (lump_t *l, qboolean bsp2)
{
	dsface_t	*ins;
	dlface_t	*inl;
	msurface_t 	*out;
	int			i, count, surfnum, lofs, shift;
	int			planenum, side, texinfon;

	unsigned char *lmshift = NULL, defaultshift = 4;
	unsigned int *lmoffset = NULL;
	unsigned char *lmstyle8 = NULL, stylesperface = 4;
	unsigned short *lmstyle16 = NULL;
	int lumpsize;
	char scalebuf[16];
	int facestyles;
	struct decoupled_lm_info_s *decoupledlm = NULL;

	if (bsp2)
	{
		ins = NULL;
		inl = (dlface_t *)(mod_base + l->fileofs);
		if (l->filelen % sizeof(*inl))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
		count = l->filelen / sizeof(*inl);
	}
	else
	{
		ins = (dsface_t *)(mod_base + l->fileofs);
		inl = NULL;
		if (l->filelen % sizeof(*ins))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
		count = l->filelen / sizeof(*ins);
	}
	out = (msurface_t *)Hunk_AllocName ( count*sizeof(*out), loadname);

	//johnfitz -- warn mappers about exceeding old limits
	if (count > 32767 && !bsp2)
		Con_DWarning ("%i faces exceeds standard limit of 32767.\n", count);
	//johnfitz

	if (!mod_ignorelmscale.value)
	{
		decoupledlm = Q1BSPX_FindLump("DECOUPLED_LM", &lumpsize); //RGB packed data
		if (decoupledlm && lumpsize == count*sizeof(*decoupledlm))
		{	//basically stomps over the lmshift+lmoffset stuff above. lmstyle/lmstyle16+lit/hdr+lux info is still needed
			lmshift = NULL;
			lmoffset = NULL;
		}
		else
		{
			decoupledlm = NULL;

			lmshift = Q1BSPX_FindLump("LMSHIFT", &lumpsize);
			if (lumpsize != sizeof(*lmshift)*count)
				lmshift = NULL;
			lmoffset = Q1BSPX_FindLump("LMOFFSET", &lumpsize);
			if (lumpsize != sizeof(*lmoffset)*count)
				lmoffset = NULL;

			if (Mod_ParseWorldspawnKey(loadmodel, "lightmap_scale", scalebuf, sizeof(scalebuf)))
			{
				char *e;
				i = strtol(scalebuf, &e, 10);
				if (i < 0 || *e)
					Con_Warning("Incorrect value for lightmap_scale field - %s - should be texels-per-luxel (and power-of-two), use 16 (or omit) to match vanilla quake.\n", scalebuf);
				else if (i == 0)
					;	//silently use default when its explicitly set to 0 or empty. a bogus value but oh well.
				else
				{
					for(defaultshift = 0; i > 1; defaultshift++)
						i >>= 1;
				}
			}
		}
		lmstyle16 = Q1BSPX_FindLump("LMSTYLE16", &lumpsize);
		stylesperface = lumpsize/(sizeof(*lmstyle16)*count);
		if (lumpsize != sizeof(*lmstyle16)*stylesperface*count)
			lmstyle16 = NULL;
		if (!lmstyle16)
		{
			lmstyle8 = Q1BSPX_FindLump("LMSTYLE", &lumpsize);
			stylesperface = lumpsize/(sizeof(*lmstyle8)*count);
			if (lumpsize != sizeof(*lmstyle8)*stylesperface*count)
				lmstyle8 = NULL;
		}
	}

	{
		void *lglump = Q1BSPX_FindLump("LIGHTGRID_OCTREE", &lumpsize);
		BSPX_LightGridLoad(loadmodel, lglump, lumpsize);
	}

	loadmodel->surfaces = out;
	loadmodel->numsurfaces = count;

	for (surfnum=0 ; surfnum<count ; surfnum++, out++)
	{
		if (bsp2)
		{	//32bit datatypes
			out->firstedge = LittleLong(inl->firstedge);
			out->numedges = LittleLong(inl->numedges);
			planenum = LittleLong(inl->planenum);
			side = LittleLong(inl->side);
			texinfon = LittleLong (inl->texinfo);
			for (i=0 ; i<4 ; i++)
				out->styles[i] = ((inl->styles[i]==INVALID_LIGHTSTYLE_OLD)?INVALID_LIGHTSTYLE:inl->styles[i]);
			lofs = LittleLong(inl->lightofs);
			inl++;
		}
		else
		{	//16bit datatypes
			out->firstedge = LittleLong(ins->firstedge);
			out->numedges = LittleShort(ins->numedges);
			planenum = LittleShort(ins->planenum);
			side = LittleShort(ins->side);
			texinfon = LittleShort (ins->texinfo);
			for (i=0 ; i<4 ; i++)
				out->styles[i] = ((ins->styles[i]==INVALID_LIGHTSTYLE_OLD)?INVALID_LIGHTSTYLE:ins->styles[i]);
			lofs = LittleLong(ins->lightofs);
			ins++;
		}
		shift = defaultshift;
		//bspx overrides (for lmscale)
		if (lmshift)
			shift = lmshift[surfnum];
		if (lmoffset)
			lofs = LittleLong(lmoffset[surfnum]);
		if (lmstyle16)
			for (i=0 ; i<stylesperface ; i++)
				out->styles[i] = lmstyle16[surfnum*stylesperface+i];
		else if (lmstyle8)
			for (i=0 ; i<stylesperface ; i++)
			{
				out->styles[i] = lmstyle8[surfnum*stylesperface+i];
				if (out->styles[i] == INVALID_LIGHTSTYLE_OLD)
					out->styles[i] = INVALID_LIGHTSTYLE;
			}
		for ( ; i<MAXLIGHTMAPS ; i++)
			out->styles[i] = INVALID_LIGHTSTYLE;

		out->flags = 0;

		if (side)
			out->flags |= SURF_PLANEBACK;

		out->plane = loadmodel->planes + planenum;
		out->texinfo = loadmodel->texinfo + texinfon;

		if (decoupledlm)
		{
			lofs = LittleLong(decoupledlm->lmoffset);
			out->extents[0] = (unsigned short)LittleShort(decoupledlm->lmsize[0]) - 1;
			out->extents[1] = (unsigned short)LittleShort(decoupledlm->lmsize[1]) - 1;
			out->lmvecs[0][0] = LittleFloat(decoupledlm->lmvecs[0][0]);
			out->lmvecs[0][1] = LittleFloat(decoupledlm->lmvecs[0][1]);
			out->lmvecs[0][2] = LittleFloat(decoupledlm->lmvecs[0][2]);
			out->lmvecs[0][3] = LittleFloat(decoupledlm->lmvecs[0][3]);
			out->lmvecs[1][0] = LittleFloat(decoupledlm->lmvecs[1][0]);
			out->lmvecs[1][1] = LittleFloat(decoupledlm->lmvecs[1][1]);
			out->lmvecs[1][2] = LittleFloat(decoupledlm->lmvecs[1][2]);
			out->lmvecs[1][3] = LittleFloat(decoupledlm->lmvecs[1][3]);
			out->lmvecscale[0] = 1.0f/VectorLength(out->lmvecs[0]);	//luxels->qu
			out->lmvecscale[1] = 1.0f/VectorLength(out->lmvecs[1]);
			decoupledlm++;

			//make sure we don't segfault even if the texture coords get crappified.
			if (out->extents[0] >= LMBLOCK_WIDTH || out->extents[1] >= LMBLOCK_HEIGHT)
			{
				Con_Warning("%s: Bad surface extents (%i*%i, max %i*%u).\n", scalebuf, out->extents[0], out->extents[1], LMBLOCK_WIDTH, LMBLOCK_HEIGHT);
				out->extents[0] = out->extents[1] = 1;
			}
		}
		else
			CalcSurfaceExtents (out, shift);

		Mod_CalcSurfaceBounds (out); //johnfitz -- for per-surface frustum culling

	// lighting info
		if (loadmodel->bspversion == BSPVERSION_QUAKE64)
			lofs /= 2; // Q64 samples are 16bits instead 8 in normal Quake 

		for (facestyles = 0 ; facestyles<MAXLIGHTMAPS && out->styles[facestyles] != INVALID_LIGHTSTYLE ; facestyles++)
			;	//count the styles so we can bound-check properly.
		if (lofs == -1)
			out->samples = NULL;
		else if (lofs+facestyles*((out->extents[0])+1)*((out->extents[1])+1) > loadmodel->lightdatasamples)
			out->samples = NULL; //corrupt...
		else if (loadmodel->flags & MOD_HDRLIGHTING)
			out->samples = loadmodel->lightdata + (lofs * 4); //spike -- hdr lighting data is 4-aligned
		else
			out->samples = loadmodel->lightdata + (lofs * 3); //johnfitz -- lit support via lordhavoc (was "+ i")

		//johnfitz -- this section rewritten
		if (!q_strncasecmp(out->texinfo->texture->name,"sky",3)) // sky surface //also note -- was Q_strncmp, changed to match qbsp
		{
			out->flags |= (SURF_DRAWSKY | SURF_DRAWTILED);
		}
		else if (out->texinfo->texture->name[0] == '*') // warp surface
		{
			out->flags |= SURF_DRAWTURB;
			if (out->texinfo->flags & TEX_SPECIAL)
				out->flags |= SURF_DRAWTILED;	//unlit water
			out->lightmaptexturenum = -1;

		// detect special liquid types
			if (!strncmp (out->texinfo->texture->name, "*lava", 5))
				out->flags |= SURF_DRAWLAVA;
			else if (!strncmp (out->texinfo->texture->name, "*slime", 6))
				out->flags |= SURF_DRAWSLIME;
			else if (!strncmp (out->texinfo->texture->name, "*tele", 5))
				out->flags |= SURF_DRAWTELE;
			else out->flags |= SURF_DRAWWATER;
		}
		else if (out->texinfo->texture->name[0] == '{') // ericw -- fence textures
		{
			out->flags |= SURF_DRAWFENCE;
		}
		else if (out->texinfo->flags & TEX_MISSING) // texture is missing from bsp
		{
			if (out->samples) //lightmapped
			{
				out->flags |= SURF_NOTEXTURE;
			}
			else // not lightmapped
			{
				out->flags |= (SURF_NOTEXTURE | SURF_DRAWTILED);
			}
		}
		//johnfitz
	}
}

/*
=================
Mod_LoadNodes
=================
*/
static void Mod_LoadNodes_S (lump_t *l)
{
	int			i, j, count, p;
	dsnode_t	*in;
	mnode_t		*out;

	in = (dsnode_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
	count = l->filelen / sizeof(*in);
	out = (mnode_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

	//johnfitz -- warn mappers about exceeding old limits
	if (count > 32767)
		Con_DWarning ("%i nodes exceeds standard limit of 32767.\n", count);
	//johnfitz

	loadmodel->nodes = out;
	loadmodel->numnodes = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleShort (in->mins[j]);
			out->minmaxs[3+j] = LittleShort (in->maxs[j]);
		}

		p = LittleLong(in->planenum);
		out->plane = loadmodel->planes + p;

		out->firstsurface = (unsigned short)LittleShort (in->firstface); //johnfitz -- explicit cast as unsigned short
		out->numsurfaces = (unsigned short)LittleShort (in->numfaces); //johnfitz -- explicit cast as unsigned short

		for (j=0 ; j<2 ; j++)
		{
			//johnfitz -- hack to handle nodes > 32k, adapted from darkplaces
			p = (unsigned short)LittleShort(in->children[j]);
			if (p < count)
				out->children[j] = loadmodel->nodes + p;
			else
			{
				p = 65535 - p; //note this uses 65535 intentionally, -1 is leaf 0
				if (p < loadmodel->numleafs)
					out->children[j] = (mnode_t *)(loadmodel->leafs + p);
				else
				{
					Con_Printf("Mod_LoadNodes: invalid leaf index %i (file has only %i leafs)\n", p, loadmodel->numleafs);
					out->children[j] = (mnode_t *)(loadmodel->leafs); //map it to the solid leaf
				}
			}
			//johnfitz
		}
	}
}

static void Mod_LoadNodes_L1 (lump_t *l)
{
	int			i, j, count, p;
	dl1node_t	*in;
	mnode_t		*out;

	in = (dl1node_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("Mod_LoadNodes: funny lump size in %s",loadmodel->name);

	count = l->filelen / sizeof(*in);
	out = (mnode_t *)Hunk_AllocName ( count*sizeof(*out), loadname);

	loadmodel->nodes = out;
	loadmodel->numnodes = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleShort (in->mins[j]);
			out->minmaxs[3+j] = LittleShort (in->maxs[j]);
		}

		p = LittleLong(in->planenum);
		out->plane = loadmodel->planes + p;

		out->firstsurface = LittleLong (in->firstface); //johnfitz -- explicit cast as unsigned short
		out->numsurfaces = LittleLong (in->numfaces); //johnfitz -- explicit cast as unsigned short

		for (j=0 ; j<2 ; j++)
		{
			//johnfitz -- hack to handle nodes > 32k, adapted from darkplaces
			p = LittleLong(in->children[j]);
			if (p >= 0 && p < count)
				out->children[j] = loadmodel->nodes + p;
			else
			{
				p = 0xffffffff - p; //note this uses 65535 intentionally, -1 is leaf 0
				if (p >= 0 && p < loadmodel->numleafs)
					out->children[j] = (mnode_t *)(loadmodel->leafs + p);
				else
				{
					Con_Printf("Mod_LoadNodes: invalid leaf index %i (file has only %i leafs)\n", p, loadmodel->numleafs);
					out->children[j] = (mnode_t *)(loadmodel->leafs); //map it to the solid leaf
				}
			}
			//johnfitz
		}
	}
}

static void Mod_LoadNodes_L2 (lump_t *l)
{
	int			i, j, count, p;
	dl2node_t	*in;
	mnode_t		*out;

	in = (dl2node_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("Mod_LoadNodes: funny lump size in %s",loadmodel->name);

	count = l->filelen / sizeof(*in);
	out = (mnode_t *)Hunk_AllocName ( count*sizeof(*out), loadname);

	loadmodel->nodes = out;
	loadmodel->numnodes = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleFloat (in->mins[j]);
			out->minmaxs[3+j] = LittleFloat (in->maxs[j]);
		}

		p = LittleLong(in->planenum);
		out->plane = loadmodel->planes + p;

		out->firstsurface = LittleLong (in->firstface); //johnfitz -- explicit cast as unsigned short
		out->numsurfaces = LittleLong (in->numfaces); //johnfitz -- explicit cast as unsigned short

		for (j=0 ; j<2 ; j++)
		{
			//johnfitz -- hack to handle nodes > 32k, adapted from darkplaces
			p = LittleLong(in->children[j]);
			if (p > 0 && p < count)
				out->children[j] = loadmodel->nodes + p;
			else
			{
				p = 0xffffffff - p; //note this uses 65535 intentionally, -1 is leaf 0
				if (p >= 0 && p < loadmodel->numleafs)
					out->children[j] = (mnode_t *)(loadmodel->leafs + p);
				else
				{
					Con_Printf("Mod_LoadNodes: invalid leaf index %i (file has only %i leafs)\n", p, loadmodel->numleafs);
					out->children[j] = (mnode_t *)(loadmodel->leafs); //map it to the solid leaf
				}
			}
			//johnfitz
		}
	}
}

static void Mod_LoadNodes (lump_t *l, int bsp2)
{
	if (bsp2 == 2)
		Mod_LoadNodes_L2(l);
	else if (bsp2)
		Mod_LoadNodes_L1(l);
	else
		Mod_LoadNodes_S(l);
}

static void Mod_ProcessLeafs_S (dsleaf_t *in, int filelen)
{
	mleaf_t		*out;
	int			i, j, count, p;

	if (filelen % sizeof(*in))
		Sys_Error ("Mod_ProcessLeafs: funny lump size in %s", loadmodel->name);
	count = filelen / sizeof(*in);
	out = (mleaf_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

	//johnfitz
	if (count > 32767)
		Host_Error ("Mod_LoadLeafs: %i leafs exceeds limit of 32767.", count);
	//johnfitz

	loadmodel->leafs = out;
	loadmodel->numleafs = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleShort (in->mins[j]);
			out->minmaxs[3+j] = LittleShort (in->maxs[j]);
		}

		p = LittleLong(in->contents);
		out->contents = p;

		out->firstmarksurface = loadmodel->marksurfaces + (unsigned short)LittleShort(in->firstmarksurface); //johnfitz -- unsigned short
		out->nummarksurfaces = (unsigned short)LittleShort(in->nummarksurfaces); //johnfitz -- unsigned short

		p = LittleLong(in->visofs);
		if (p == -1)
			out->compressed_vis = NULL;
		else
			out->compressed_vis = loadmodel->visdata + p;
		out->efrags = NULL;

		for (j=0 ; j<4 ; j++)
			out->ambient_sound_level[j] = in->ambient_level[j];

		if (out->contents == CONTENTS_WATER || out->contents == CONTENTS_SLIME || out->contents == CONTENTS_LAVA) // woods #caustics
		{
			for (j = 0; j < out->nummarksurfaces; j++)
				out->firstmarksurface[j]->flags |= SURF_UNDERWATER;
	}
}
}

static void Mod_ProcessLeafs_L1 (dl1leaf_t *in, int filelen)
{
	mleaf_t		*out;
	int			i, j, count, p;

	if (filelen % sizeof(*in))
		Sys_Error ("Mod_ProcessLeafs: funny lump size in %s", loadmodel->name);

	count = filelen / sizeof(*in);

	out = (mleaf_t *) Hunk_AllocName (count * sizeof(*out), loadname);

	loadmodel->leafs = out;
	loadmodel->numleafs = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleShort (in->mins[j]);
			out->minmaxs[3+j] = LittleShort (in->maxs[j]);
		}

		p = LittleLong(in->contents);
		out->contents = p;

		out->firstmarksurface = loadmodel->marksurfaces + LittleLong(in->firstmarksurface); //johnfitz -- unsigned short
		out->nummarksurfaces = LittleLong(in->nummarksurfaces); //johnfitz -- unsigned short

		p = LittleLong(in->visofs);
		if (p == -1)
			out->compressed_vis = NULL;
		else
			out->compressed_vis = loadmodel->visdata + p;
		out->efrags = NULL;

		for (j=0 ; j<4 ; j++)
			out->ambient_sound_level[j] = in->ambient_level[j];

		if (out->contents == CONTENTS_WATER || out->contents == CONTENTS_SLIME || out->contents == CONTENTS_LAVA) // woods #caustics
		{
			for (j = 0; j < out->nummarksurfaces; j++)
				out->firstmarksurface[j]->flags |= SURF_UNDERWATER;
		}
	}
}

static void Mod_ProcessLeafs_L2 (dl2leaf_t *in, int filelen)
{
	mleaf_t		*out;
	int			i, j, count, p;

	if (filelen % sizeof(*in))
		Sys_Error ("Mod_ProcessLeafs: funny lump size in %s", loadmodel->name);

	count = filelen / sizeof(*in);

	out = (mleaf_t *) Hunk_AllocName (count * sizeof(*out), loadname);

	loadmodel->leafs = out;
	loadmodel->numleafs = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->minmaxs[j] = LittleFloat (in->mins[j]);
			out->minmaxs[3+j] = LittleFloat (in->maxs[j]);
		}

		p = LittleLong(in->contents);
		out->contents = p;

		out->firstmarksurface = loadmodel->marksurfaces + LittleLong(in->firstmarksurface); //johnfitz -- unsigned short
		out->nummarksurfaces = LittleLong(in->nummarksurfaces); //johnfitz -- unsigned short

		p = LittleLong(in->visofs);
		if (p == -1)
			out->compressed_vis = NULL;
		else
			out->compressed_vis = loadmodel->visdata + p;
		out->efrags = NULL;

		for (j=0 ; j<4 ; j++)
			out->ambient_sound_level[j] = in->ambient_level[j];

		if (out->contents == CONTENTS_WATER || out->contents == CONTENTS_SLIME || out->contents == CONTENTS_LAVA) // woods #caustics
		{
			for (j = 0; j < out->nummarksurfaces; j++)
				out->firstmarksurface[j]->flags |= SURF_UNDERWATER;
		}
	}
}

/*
=================
Mod_LoadLeafs
=================
*/
static void Mod_LoadLeafs (lump_t *l, int bsp2)
{
	void *in = (void *)(mod_base + l->fileofs);

	if (bsp2 == 2)
		Mod_ProcessLeafs_L2 ((dl2leaf_t *)in, l->filelen);
	else if (bsp2)
		Mod_ProcessLeafs_L1 ((dl1leaf_t *)in, l->filelen);
	else
		Mod_ProcessLeafs_S  ((dsleaf_t *) in, l->filelen);
}

void Mod_CheckWaterVis(void)
{
	mleaf_t		*leaf, *other;
	int i, j, k;
	int numclusters = loadmodel->submodels[0].visleafs;
	int contentfound = 0;
	int contenttransparent = 0;
	int contenttype;
	unsigned hascontents = 0;

	if (r_novis.value)
	{	//all can be
		loadmodel->contentstransparent = (SURF_DRAWWATER|SURF_DRAWTELE|SURF_DRAWSLIME|SURF_DRAWLAVA);
		return;
	}

	//pvs is 1-based. leaf 0 sees all (the solid leaf).
	//leaf 0 has no pvs, and does not appear in other leafs either, so watch out for the biases.
	for (i=0,leaf=loadmodel->leafs+1 ; i<numclusters ; i++, leaf++)
	{
		byte *vis;
		if (leaf->contents < 0)	//err... wtf?
			hascontents |= 1u<<-leaf->contents;
		if (leaf->contents == CONTENTS_WATER)
		{
			if ((contenttransparent & (SURF_DRAWWATER|SURF_DRAWTELE))==(SURF_DRAWWATER|SURF_DRAWTELE))
				continue;
			//this check is somewhat risky, but we should be able to get away with it.
			for (contenttype = 0, j = 0; j < leaf->nummarksurfaces; j++)
				if (leaf->firstmarksurface[j]->flags & (SURF_DRAWWATER|SURF_DRAWTELE))
				{
					contenttype = leaf->firstmarksurface[j]->flags & (SURF_DRAWWATER|SURF_DRAWTELE);
					break;
				}
			//its possible that this leaf has absolutely no surfaces in it, turb or otherwise.
			if (contenttype == 0)
				continue;
		}
		else if (leaf->contents == CONTENTS_SLIME)
			contenttype = SURF_DRAWSLIME;
		else if (leaf->contents == CONTENTS_LAVA)
			contenttype = SURF_DRAWLAVA;
		//fixme: tele
		else
			continue;
		if (contenttransparent & contenttype)
		{
			nextleaf:
			continue;	//found one of this type already
		}
		contentfound |= contenttype;
		vis = Mod_DecompressVis(leaf->compressed_vis, loadmodel);
		for (j = 0; j < (numclusters+7)/8; j++)
		{
			if (vis[j])
			{
				for (k = 0; k < 8; k++)
				{
					if (vis[j] & (1u<<k))
					{
						other = &loadmodel->leafs[(j<<3)+k+1];
						if (leaf->contents != other->contents)
						{
//							Con_Printf("%p:%i sees %p:%i\n", leaf, leaf->contents, other, other->contents);
							contenttransparent |= contenttype;
							goto nextleaf;
						}
					}
				}
			}
		}
	}

	if (!contenttransparent)
	{	//no water leaf saw a non-water leaf
		//but only warn when there's actually water somewhere there...
		if (hascontents & ((1<<-CONTENTS_WATER)
						|  (1<<-CONTENTS_SLIME)
						|  (1<<-CONTENTS_LAVA)))
			Con_DPrintf("%s is not watervised\n", loadmodel->name);
	}
	else
	{
		Con_DPrintf2("%s is vised for transparent", loadmodel->name);
		if (contenttransparent & SURF_DRAWWATER)
			Con_DPrintf2(" water");
		if (contenttransparent & SURF_DRAWTELE)
			Con_DPrintf2(" tele");
		if (contenttransparent & SURF_DRAWLAVA)
			Con_DPrintf2(" lava");
		if (contenttransparent & SURF_DRAWSLIME)
			Con_DPrintf2(" slime");
		Con_DPrintf2("\n");
	}
	//any types that we didn't find are assumed to be transparent.
	//this allows submodels to work okay (eg: ad uses func_illusionary teleporters for some reason).
	loadmodel->contentstransparent = contenttransparent | (~contentfound & (SURF_DRAWWATER|SURF_DRAWTELE|SURF_DRAWSLIME|SURF_DRAWLAVA));
}

/*
=================
Mod_LoadClipnodes
=================
*/
static void Mod_LoadClipnodes (lump_t *l, qboolean bsp2)
{
	dsclipnode_t *ins;
	dlclipnode_t *inl;

	mclipnode_t *out; //johnfitz -- was dclipnode_t
	int			i, count;
	hull_t		*hull;

	if (bsp2)
	{
		ins = NULL;
		inl = (dlclipnode_t *)(mod_base + l->fileofs);
		if (l->filelen % sizeof(*inl))
			Sys_Error ("Mod_LoadClipnodes: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*inl);
	}
	else
	{
		ins = (dsclipnode_t *)(mod_base + l->fileofs);
		inl = NULL;
		if (l->filelen % sizeof(*ins))
			Sys_Error ("Mod_LoadClipnodes: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*ins);
	}
	if (count)
		out = (mclipnode_t *) Hunk_AllocName ( count*sizeof(*out), loadname);
	else
		out = NULL;	//will use rnodes.

	//johnfitz -- warn about exceeding old limits
	if (count > 32767 && !bsp2)
		Con_DWarning ("%i clipnodes exceeds standard limit of 32767.\n", count);
	//johnfitz

	loadmodel->clipnodes = out;
	loadmodel->numclipnodes = count;

	hull = &loadmodel->hulls[1];
	hull->clipnodes = out;
	hull->firstclipnode = 0;
	hull->lastclipnode = count-1;
	hull->planes = loadmodel->planes;
	hull->clip_mins[0] = -16;
	hull->clip_mins[1] = -16;
	hull->clip_mins[2] = -24;
	hull->clip_maxs[0] = 16;
	hull->clip_maxs[1] = 16;
	hull->clip_maxs[2] = 32;

	hull = &loadmodel->hulls[2];
	hull->clipnodes = out;
	hull->firstclipnode = 0;
	hull->lastclipnode = count-1;
	hull->planes = loadmodel->planes;
	hull->clip_mins[0] = -32;
	hull->clip_mins[1] = -32;
	hull->clip_mins[2] = -24;
	hull->clip_maxs[0] = 32;
	hull->clip_maxs[1] = 32;
	hull->clip_maxs[2] = 64;

	if (bsp2)
	{
		for (i=0 ; i<count ; i++, out++, inl++)
		{
			out->planenum = LittleLong(inl->planenum);

			//johnfitz -- bounds check
			if (out->planenum < 0 || out->planenum >= loadmodel->numplanes)
				Host_Error ("Mod_LoadClipnodes: planenum out of bounds");
			//johnfitz

			out->children[0] = LittleLong(inl->children[0]);
			out->children[1] = LittleLong(inl->children[1]);
			//Spike: FIXME: bounds check
		}
	}
	else
	{
		for (i=0 ; i<count ; i++, out++, ins++)
		{
			out->planenum = LittleLong(ins->planenum);

			//johnfitz -- bounds check
			if (out->planenum < 0 || out->planenum >= loadmodel->numplanes)
				Host_Error ("Mod_LoadClipnodes: planenum out of bounds");
			//johnfitz

			//johnfitz -- support clipnodes > 32k
			out->children[0] = (unsigned short)LittleShort(ins->children[0]);
			out->children[1] = (unsigned short)LittleShort(ins->children[1]);

			if (out->children[0] >= count)
				out->children[0] -= 65536;
			if (out->children[1] >= count)
				out->children[1] -= 65536;
			//johnfitz
		}
	}
}

/*
=================
Mod_MakeHull0

Duplicate the drawing hull structure as a clipping hull
=================
*/
static void Mod_MakeHull0 (void)
{
	mnode_t		*in, *child;
	mclipnode_t *out; //johnfitz -- was dclipnode_t
	int			i, j, count;
	hull_t		*hull;

	hull = &loadmodel->hulls[0];

	in = loadmodel->nodes;
	count = loadmodel->numnodes;
	out = (mclipnode_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

	hull->clipnodes = out;
	hull->firstclipnode = 0;
	hull->lastclipnode = count-1;
	hull->planes = loadmodel->planes;

	for (i=0 ; i<count ; i++, out++, in++)
	{
		out->planenum = in->plane - loadmodel->planes;
		for (j=0 ; j<2 ; j++)
		{
			child = in->children[j];
			if (child->contents < 0)
				out->children[j] = child->contents;
			else
				out->children[j] = child - loadmodel->nodes;
		}
	}

	//if qbsp was run with -noclip, make sure the extra hulls use the rnodes instead of the missing clipnodes
	//this won't 'fix' it, but it will stop it from crashing if it was just quickly built for debugging or whatever.
	if (!loadmodel->hulls[1].clipnodes)
	{	//hulls will be point-sized.
		//bias that point so that its mid,mid,bottom instead of at the absmin or origin. this will retain view offsets.
		loadmodel->hulls[1].clip_maxs[2] -= loadmodel->hulls[1].clip_mins[2];
		loadmodel->hulls[1].clip_mins[2] = 0;
		loadmodel->hulls[1].clipnodes = hull->clipnodes;
		loadmodel->hulls[1].firstclipnode = hull->firstclipnode;
		loadmodel->hulls[1].lastclipnode = hull->lastclipnode;
	}
	if (!loadmodel->hulls[2].clipnodes)
	{
		loadmodel->hulls[2].clip_maxs[2] -= loadmodel->hulls[2].clip_mins[2];
		loadmodel->hulls[2].clip_mins[2] = 0;
		loadmodel->hulls[2].clipnodes = loadmodel->hulls[1].clipnodes;
		loadmodel->hulls[2].firstclipnode = loadmodel->hulls[1].firstclipnode;
		loadmodel->hulls[2].lastclipnode = loadmodel->hulls[1].lastclipnode;
	}
}

/*
=================
Mod_LoadMarksurfaces
=================
*/
static void Mod_LoadMarksurfaces (lump_t *l, int bsp2)
{
	int		i, j, count;
	msurface_t **out;
	if (bsp2)
	{
		unsigned int *in = (unsigned int *)(mod_base + l->fileofs);

		if (l->filelen % sizeof(*in))
			Host_Error ("Mod_LoadMarksurfaces: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*in);
		out = (msurface_t **)Hunk_AllocName ( count*sizeof(*out), loadname);

		loadmodel->marksurfaces = out;
		loadmodel->nummarksurfaces = count;

		for (i=0 ; i<count ; i++)
		{
			j = LittleLong(in[i]);
			if (j >= loadmodel->numsurfaces)
				Host_Error ("Mod_LoadMarksurfaces: bad surface number");
			out[i] = loadmodel->surfaces + j;
		}
	}
	else
	{
		short *in = (short *)(mod_base + l->fileofs);

		if (l->filelen % sizeof(*in))
			Host_Error ("Mod_LoadMarksurfaces: funny lump size in %s",loadmodel->name);

		count = l->filelen / sizeof(*in);
		out = (msurface_t **)Hunk_AllocName ( count*sizeof(*out), loadname);

		loadmodel->marksurfaces = out;
		loadmodel->nummarksurfaces = count;

		//johnfitz -- warn mappers about exceeding old limits
		if (count > 32767)
			Con_DWarning ("%i marksurfaces exceeds standard limit of 32767.\n", count);
		//johnfitz

		for (i=0 ; i<count ; i++)
		{
			j = (unsigned short)LittleShort(in[i]); //johnfitz -- explicit cast as unsigned short
			if (j >= loadmodel->numsurfaces)
				Sys_Error ("Mod_LoadMarksurfaces: bad surface number");
			out[i] = loadmodel->surfaces + j;
		}
	}
}

/*
=================
Mod_LoadSurfedges
=================
*/
static void Mod_LoadSurfedges (lump_t *l)
{
	int		i, count;
	int		*in, *out;

	in = (int *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
	count = l->filelen / sizeof(*in);
	out = (int *) Hunk_AllocName ( count*sizeof(*out), loadname);

	loadmodel->surfedges = out;
	loadmodel->numsurfedges = count;

	for (i=0 ; i<count ; i++)
		out[i] = LittleLong (in[i]);
}


/*
=================
Mod_LoadPlanes
=================
*/
static void Mod_LoadPlanes (lump_t *l)
{
	int			i, j;
	mplane_t	*out;
	dplane_t 	*in;
	int			count;
	int			bits;

	in = (dplane_t *)(mod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
	count = l->filelen / sizeof(*in);
	out = (mplane_t *) Hunk_AllocName ( count*2*sizeof(*out), loadname);

	loadmodel->planes = out;
	loadmodel->numplanes = count;

	for (i=0 ; i<count ; i++, in++, out++)
	{
		bits = 0;
		for (j=0 ; j<3 ; j++)
		{
			out->normal[j] = LittleFloat (in->normal[j]);
			if (out->normal[j] < 0)
				bits |= 1<<j;
		}

		out->dist = LittleFloat (in->dist);
		out->type = LittleLong (in->type);
		out->signbits = bits;
	}
}

/*
=================
RadiusFromBounds
=================
*/
static float RadiusFromBounds (vec3_t mins, vec3_t maxs)
{
	int		i;
	vec3_t	corner;

	for (i=0 ; i<3 ; i++)
	{
		corner[i] = fabs(mins[i]) > fabs(maxs[i]) ? fabs(mins[i]) : fabs(maxs[i]);
	}

	return VectorLength (corner);
}

/*
=================
Mod_LoadSubmodels
=================
*/
static void Mod_LoadSubmodels (lump_t *l)
{
	mmodel_t	*out;
	size_t			i, j, count;

	//detect whether this is a hexen2 8-hull map or a quake 4-hull map
	dmodelq1_t	*inq1 = (dmodelq1_t *)(mod_base + l->fileofs);
	dmodelh2_t	*inh2 = (dmodelh2_t *)(mod_base + l->fileofs);
	//the numfaces is a bit of a hack. hexen2 only actually uses 6 of its 8 hulls and we depend upon this.
	//this means that the 7th and 8th are null. q1.numfaces of the world equates to h2.hull[6], so should have a value for q1, and be 0 for hexen2.
	//this should work even for maps that have enough submodels to realign the size.
	//note that even if the map loads, you're on your own regarding the palette (hurrah for retexturing projects?).
	//fixme: we don't fix up the clipnodes yet, the player is fine, shamblers/ogres/fiends/vores will have issues.
	//unfortunately c doesn't do templates, which would make all this code a bit less copypastay
	if ((size_t)l->filelen >= sizeof(*inh2) && !(l->filelen % sizeof(*inh2)) && !inq1->numfaces && inq1[1].firstface)
	{
		dmodelh2_t	*in = inh2;
		if (l->filelen % sizeof(*in))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
		count = l->filelen / sizeof(*in);
		out = (mmodel_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

		loadmodel->submodels = out;
		loadmodel->numsubmodels = count;

		for (i=0 ; i<count ; i++, in++, out++)
		{
			for (j=0 ; j<3 ; j++)
			{	// spread the mins / maxs by a pixel
				out->mins[j] = LittleFloat (in->mins[j]) - 1;
				out->maxs[j] = LittleFloat (in->maxs[j]) + 1;
				out->origin[j] = LittleFloat (in->origin[j]);
			}
			for (j=0 ; j<MAX_MAP_HULLS && j<sizeof(in->headnode)/sizeof(in->headnode[0]) ; j++)
				out->headnode[j] = LittleLong (in->headnode[j]);
			for (; j<MAX_MAP_HULLS ; j++)
				out->headnode[j] = 0;
			out->visleafs = LittleLong (in->visleafs);
			out->firstface = LittleLong (in->firstface);
			out->numfaces = LittleLong (in->numfaces);
		}
	}
	else
	{
		dmodelq1_t	*in = inq1;
		if (l->filelen % sizeof(*in))
			Sys_Error ("MOD_LoadBmodel: funny lump size in %s",loadmodel->name);
		count = l->filelen / sizeof(*in);
		out = (mmodel_t *) Hunk_AllocName ( count*sizeof(*out), loadname);

		loadmodel->submodels = out;
		loadmodel->numsubmodels = count;

		for (i=0 ; i<count ; i++, in++, out++)
		{
			for (j=0 ; j<3 ; j++)
			{	// spread the mins / maxs by a pixel
				out->mins[j] = LittleFloat (in->mins[j]) - 1;
				out->maxs[j] = LittleFloat (in->maxs[j]) + 1;
				out->origin[j] = LittleFloat (in->origin[j]);
			}
			for (j=0 ; j<MAX_MAP_HULLS && j<sizeof(in->headnode)/sizeof(in->headnode[0]) ; j++)
				out->headnode[j] = LittleLong (in->headnode[j]);
			for (; j<MAX_MAP_HULLS ; j++)
				out->headnode[j] = 0;
			out->visleafs = LittleLong (in->visleafs);
			out->firstface = LittleLong (in->firstface);
			out->numfaces = LittleLong (in->numfaces);
		}
	}

	// johnfitz -- check world visleafs -- adapted from bjp
	out = loadmodel->submodels;

	if (out->visleafs > 8192)
		Con_DWarning ("%i visleafs exceeds standard limit of 8192.\n", out->visleafs);
	//johnfitz
}

/*
=================
Mod_BoundsFromClipNode -- johnfitz

update the model's clipmins and clipmaxs based on each node's plane.

This works because of the way brushes are expanded in hull generation.
Each brush will include all six axial planes, which bound that brush.
Therefore, the bounding box of the hull can be constructed entirely
from axial planes found in the clipnodes for that hull.
=================
*/
#if 0 /* disabled for now -- see in Mod_SetupSubmodels()  */
static void Mod_BoundsFromClipNode (qmodel_t *mod, int hull, int nodenum)
{
	mplane_t	*plane;
	mclipnode_t	*node;

	if (nodenum < 0)
		return; //hit a leafnode

	node = &mod->clipnodes[nodenum];
	plane = mod->hulls[hull].planes + node->planenum;
	switch (plane->type)
	{

	case PLANE_X:
		if (plane->signbits == 1)
			mod->clipmins[0] = q_min(mod->clipmins[0], -plane->dist - mod->hulls[hull].clip_mins[0]);
		else
			mod->clipmaxs[0] = q_max(mod->clipmaxs[0], plane->dist - mod->hulls[hull].clip_maxs[0]);
		break;
	case PLANE_Y:
		if (plane->signbits == 2)
			mod->clipmins[1] = q_min(mod->clipmins[1], -plane->dist - mod->hulls[hull].clip_mins[1]);
		else
			mod->clipmaxs[1] = q_max(mod->clipmaxs[1], plane->dist - mod->hulls[hull].clip_maxs[1]);
		break;
	case PLANE_Z:
		if (plane->signbits == 4)
			mod->clipmins[2] = q_min(mod->clipmins[2], -plane->dist - mod->hulls[hull].clip_mins[2]);
		else
			mod->clipmaxs[2] = q_max(mod->clipmaxs[2], plane->dist - mod->hulls[hull].clip_maxs[2]);
		break;
	default:
		//skip nonaxial planes; don't need them
		break;
	}

	Mod_BoundsFromClipNode (mod, hull, node->children[0]);
	Mod_BoundsFromClipNode (mod, hull, node->children[1]);
}
#endif /* #if 0 */

/* EXTERNAL VIS FILE SUPPORT:
 */
typedef struct vispatch_s
{
	char	mapname[32];
	int	filelen;	// length of data after header (VIS+Leafs)
} vispatch_t;
#define VISPATCH_HEADER_LEN 36

static FILE *Mod_FindVisibilityExternal(void)
{
	vispatch_t header;
	char visfilename[MAX_QPATH];
	const char* shortname;
	unsigned int path_id;
	FILE *f;
	long pos;
	size_t r;

	q_snprintf(visfilename, sizeof(visfilename), "maps/%s.vis", loadname);
	if (COM_FOpenFile(visfilename, &f, &path_id) < 0)
	{
		Con_DPrintf("%s not found, trying ", visfilename);
		q_snprintf(visfilename, sizeof(visfilename), "%s.vis", COM_SkipPath(com_gamedir));
		Con_DPrintf("%s\n", visfilename);
		if (COM_FOpenFile(visfilename, &f, &path_id) < 0)
		{
			Con_DPrintf("external vis not found\n");
			return NULL;
		}
	}
	if (path_id < loadmodel->path_id)
	{
		fclose(f);
		Con_DPrintf("ignored %s from a gamedir with lower priority\n", visfilename);
		return NULL;
	}

	Con_DPrintf("Found external VIS %s\n", visfilename);

	shortname = COM_SkipPath(loadmodel->name);
	pos = 0;
	while ((r = fread(&header, 1, VISPATCH_HEADER_LEN, f)) == VISPATCH_HEADER_LEN)
	{
		header.filelen = LittleLong(header.filelen);
		if (header.filelen <= 0) {	/* bad entry -- don't trust the rest. */
			fclose(f);
			return NULL;
		}
		if (!q_strcasecmp(header.mapname, shortname))
			break;
		pos += header.filelen + VISPATCH_HEADER_LEN;
		fseek(f, pos, SEEK_SET);
	}
	if (r != VISPATCH_HEADER_LEN) {
		fclose(f);
		Con_DPrintf("%s not found in %s\n", shortname, visfilename);
		return NULL;
	}

	return f;
}

static byte *Mod_LoadVisibilityExternal(FILE* f)
{
	int	filelen;
	byte*	visdata;

	filelen = 0;
	if (fread(&filelen, 1, 4, f) != 4) // woods
		return NULL;
	filelen = LittleLong(filelen);
	if (filelen <= 0) return NULL;
	Con_DPrintf("...%d bytes visibility data\n", filelen);
	visdata = (byte *) Hunk_AllocName(filelen, "EXT_VIS");
	if (!fread(visdata, filelen, 1, f))
		return NULL;
	return visdata;
}

static void Mod_LoadLeafsExternal(FILE* f)
{
	int	filelen;
	void*	in;

	filelen = 0;
	if (fread(&filelen, 1, 4, f) != 4) // woods
		return;
	filelen = LittleLong(filelen);
	if (filelen <= 0) return;
	Con_DPrintf("...%d bytes leaf data\n", filelen);
	in = Hunk_AllocName(filelen, "EXT_LEAF");
	if (!fread(in, filelen, 1, f))
		return;
	Mod_ProcessLeafs_S((dsleaf_t *)in, filelen);
}

/*
=================
Mod_LoadBrushModel
=================
*/
static void Mod_LoadBrushModel (qmodel_t *mod, void *buffer)
{
	int			i, j;
	int			bsp2;
	dheader_t	*header;
	mmodel_t 	*bm;
	float		radius; //johnfitz

	loadmodel->type = mod_brush;

	header = (dheader_t *)buffer;

	mod->bspversion = LittleLong (header->version);

	switch(mod->bspversion)
	{
	case BSPVERSION:
		bsp2 = false;
		break;
	case BSP2VERSION_2PSB:
		bsp2 = 1;	//first iteration
		break;
	case BSP2VERSION_BSP2:
		bsp2 = 2;	//sanitised revision
		break;
	case BSPVERSION_QUAKE64:
		bsp2 = false;
		break;
	default:
		loadmodel->type = mod_ext_invalid;
		Con_Warning ("Mod_LoadBrushModel: %s has unsupported version number (%i should be %i)\n", mod->name, mod->bspversion, BSPVERSION);
		return;
	}

// swap all the lumps
	mod_base = (byte *)header;

	for (i = 0; i < (int) sizeof(dheader_t) / 4; i++)
		((int *)header)[i] = LittleLong ( ((int *)header)[i]);

	Q1BSPX_Setup(mod, buffer, com_filesize, header->lumps, HEADER_LUMPS);

// Load entities before textures so worldspawn WAD paths are available to the texture loader.
	Mod_LoadEntities (&header->lumps[LUMP_ENTITIES]);

// load into heap

	Mod_LoadVertexes (&header->lumps[LUMP_VERTEXES]);
	Mod_LoadEdges (&header->lumps[LUMP_EDGES], bsp2);
	Mod_LoadSurfedges (&header->lumps[LUMP_SURFEDGES]);
	Mod_LoadTextures (&header->lumps[LUMP_TEXTURES]);
	Mod_LoadLighting (&header->lumps[LUMP_LIGHTING]);
	Mod_LoadPlanes (&header->lumps[LUMP_PLANES]);
	Mod_LoadTexinfo (&header->lumps[LUMP_TEXINFO]);
	Mod_LoadFaces (&header->lumps[LUMP_FACES], bsp2);
	Mod_LoadMarksurfaces (&header->lumps[LUMP_MARKSURFACES], bsp2);

	if (mod->bspversion == BSPVERSION && external_vis.value/* && sv.modelname[0] && !q_strcasecmp(loadname, sv.name)*/) // woods allow vis load online
	{
		FILE* fvis;
		Con_DPrintf("trying to open external vis file\n");
		fvis = Mod_FindVisibilityExternal();
		if (fvis) {
			int mark = Hunk_LowMark();
			loadmodel->leafs = NULL;
			loadmodel->numleafs = 0;
			Con_DPrintf("found valid external .vis file for map\n");
			loadmodel->visdata = Mod_LoadVisibilityExternal(fvis);
			if (loadmodel->visdata) {
				Mod_LoadLeafsExternal(fvis);
			}
			fclose(fvis);
			if (loadmodel->visdata && loadmodel->leafs && loadmodel->numleafs) {
				goto visdone;
			}
			Hunk_FreeToLowMark(mark);
			Con_DPrintf("External VIS data failed, using standard vis.\n");
		}
	}

	Mod_LoadVisibility (&header->lumps[LUMP_VISIBILITY]);
	Mod_LoadLeafs (&header->lumps[LUMP_LEAFS], bsp2);
visdone:
	Mod_LoadNodes (&header->lumps[LUMP_NODES], bsp2);
	Mod_LoadClipnodes (&header->lumps[LUMP_CLIPNODES], bsp2);
	Mod_LoadSubmodels (&header->lumps[LUMP_MODELS]);

	Mod_MakeHull0 ();

	mod->numframes = 2;		// regular and alternate animation

	Mod_CheckWaterVis();

//
// set up the submodels (FIXME: this is confusing)
//

	mod->submodelof = loadmodel;

	// johnfitz -- okay, so that i stop getting confused every time i look at this loop, here's how it works:
	// we're looping through the submodels starting at 0.  Submodel 0 is the main model, so we don't have to
	// worry about clobbering data the first time through, since it's the same data.  At the end of the loop,
	// we create a new copy of the data to use the next time through.
	for (i=0 ; i<mod->numsubmodels ; i++)
	{
		bm = &mod->submodels[i];

		mod->hulls[0].firstclipnode = bm->headnode[0];
		for (j=1 ; j<MAX_MAP_HULLS ; j++)
		{
			mod->hulls[j].firstclipnode = bm->headnode[j];
			if (mod->hulls[j].clipnodes == mod->hulls[0].clipnodes)
				mod->hulls[j].lastclipnode = mod->hulls[0].lastclipnode;
			else
				mod->hulls[j].lastclipnode = mod->numclipnodes-1;
		}

		mod->firstmodelsurface = bm->firstface;
		mod->nummodelsurfaces = bm->numfaces;
		mod->submodelof = loadmodel->submodelof;
		mod->submodelidx = i;

		VectorCopy (bm->maxs, mod->maxs);
		VectorCopy (bm->mins, mod->mins);

		//johnfitz -- calculate rotate bounds and yaw bounds
		radius = RadiusFromBounds (mod->mins, mod->maxs);
		mod->rmaxs[0] = mod->rmaxs[1] = mod->rmaxs[2] = mod->ymaxs[0] = mod->ymaxs[1] = mod->ymaxs[2] = radius;
		mod->rmins[0] = mod->rmins[1] = mod->rmins[2] = mod->ymins[0] = mod->ymins[1] = mod->ymins[2] = -radius;
		//johnfitz

		//johnfitz -- correct physics cullboxes so that outlying clip brushes on doors and stuff are handled right
		if (i > 0 || strcmp(mod->name, sv.modelname) != 0) //skip submodel 0 of sv.worldmodel, which is the actual world
		{
			// start with the hull0 bounds
			VectorCopy (mod->maxs, mod->clipmaxs);
			VectorCopy (mod->mins, mod->clipmins);

			// process hull1 (we don't need to process hull2 becuase there's
			// no such thing as a brush that appears in hull2 but not hull1)
			//Mod_BoundsFromClipNode (mod, 1, mod->hulls[1].firstclipnode); // (disabled for now becuase it fucks up on rotating models)
		}
		//johnfitz

		mod->numleafs = bm->visleafs;

		if (i < mod->numsubmodels-1)
		{	// duplicate the basic information
			char	name[12];

			sprintf (name, "*%i", i+1);
			loadmodel = Mod_FindName (name);
			*loadmodel = *mod;
			strcpy (loadmodel->name, name);
			mod = loadmodel;

			Mod_SetExtraFlags(mod);
		}
	}
}

/*
=================
Mod_LoadMapDescription -- woods #mapdescriptions (ironwail port)

Parses the entity lump in the given map to find its worldspawn message
Writes at most maxchars bytes to dest, including the NUL terminator
Returns true if map is playable, false otherwise
=================
*/
qboolean Mod_LoadMapDescription(char* desc, size_t maxchars, const char* map)
{
	char		buf[4 * 1024];
	char		path[MAX_QPATH];
	const char* data;
	FILE* f;
	lump_t* entlump;
	dheader_t	header;
	int			i, j, k, filesize;
	qboolean	ret = false;
	const int MAX_DESC_LENGTH = 70;

	if (!maxchars)
		return false;
	*desc = '\0';

	if ((size_t)q_snprintf(path, sizeof(path), "maps/%s.bsp", map) >= sizeof(path))
		return false;

	filesize = COM_FOpenFile(path, &f, NULL);
	if (filesize <= (int)sizeof(header))
	{
		if (filesize != -1)
			fclose(f);
		return false;
	}

	if (fread(&header, sizeof(header), 1, f) != 1)
	{
		fclose(f);
		return false;
	}

	header.version = LittleLong(header.version);

	switch (header.version)
	{
	case BSPVERSION:
	case BSP2VERSION_2PSB:
	case BSP2VERSION_BSP2:
	case BSPVERSION_QUAKE64:
		break;
	default:
		fclose(f);
		return false;
	}

	for (i = 1; i < (int)(sizeof(header) / sizeof(int)); i++)
		((int*)&header)[i] = LittleLong(((int*)&header)[i]);

	entlump = &header.lumps[LUMP_ENTITIES];
	if ((int)entlump->filelen < 0 || (int)entlump->filelen >= filesize ||
		(int)entlump->fileofs < 0 || (int)entlump->fileofs + (int)entlump->filelen > filesize)
	{
		fclose(f);
		return false;
	}

	// if the entity lump is large enough we assume the map is playable
	// and only try to parse the first entity (worldspawn) for the map title
	if (entlump->filelen >= sizeof(buf))
	{
		ret = true;
		entlump->filelen = sizeof(buf) - 1;
	}

	fseek(f, entlump->fileofs - sizeof(header), SEEK_CUR);
	i = fread(buf, 1, entlump->filelen, f);
	fclose(f);

	if (i <= 0)
		return false;
	buf[i] = '\0';

	for (i = 0, data = buf; data; i++)
	{
		data = COM_Parse(data);
		if (!data || com_token[0] != '{')
			return ret;

		while (1)
		{
			qboolean is_message;
			qboolean is_classname;

			// parse key
			data = COM_Parse(data);
			if (!data)
				return ret;
			if (com_token[0] == '}')
				break;

			is_message = i == 0 && !strcmp(com_token, "message");
			is_classname = i != 0 && !strcmp(com_token, "classname");

			// parse value
			data = COM_ParseEx(data, CPE_ALLOWTRUNC);
			if (!data)
				return ret;

			if (is_message)
			{
				unsigned char* ch; // woods dequake
				for (ch = (unsigned char*)com_token; *ch; ch++)
					*ch = dequake[*ch];

				// copy map title and clean it up a bit
				for (j = k = 0; com_token[j] && (size_t)k + 1 < maxchars; j++)
				{					
					char c = com_token[j] & 0x7f;
					if (c == '\n' || c == '\r') // replace newlines with spaces
						c = ' ';
					else if (c == '\\' && com_token[j + 1] == 'n') // replace '\\' followed by 'n' with space
					{
						c = ' ';
						j++;
					}

					// remove leading spaces, replace consecutive spaces with single one
					if (c != ' ' || (k > 0 && desc[k - 1] != c))
						desc[k++] = c;
				}
				// remove trailing space, if any
				if (k > 0 && desc[k - 1] == ' ')
					--k;

				if (k < (int)maxchars)
					desc[k] = '\0';
				else
					desc[maxchars - 1] = '\0';

				if (strlen(desc) > (size_t)MAX_DESC_LENGTH)
				{
					size_t trunc_len = MAX_DESC_LENGTH;
					if (trunc_len + 1 > maxchars)
						trunc_len = maxchars - 1;

					if (trunc_len >= 3)
					{
						desc[trunc_len - 3] = '.';
						desc[trunc_len - 2] = '.';
						desc[trunc_len - 1] = '.';
						desc[trunc_len] = '\0';
					}
					else
					{
						desc[trunc_len] = '\0'; // not enough space even for '...'
					}
				}

				if (ret)
					return true;
			}
			else if (is_classname)
			{
#define CLASSNAME_STARTS_WITH(str)	(!strncmp (com_token, str, strlen (str)))
#define CLASSNAME_IS(str)			(!strcmp (com_token, str))

				if (CLASSNAME_STARTS_WITH("info_player_") ||
					CLASSNAME_STARTS_WITH("ammo_") ||
					CLASSNAME_STARTS_WITH("weapon_") ||
					CLASSNAME_STARTS_WITH("monster_") ||
					CLASSNAME_IS("trigger_changelevel"))
				{
					return true;
				}

#undef CLASSNAME_IS
#undef CLASSNAME_STARTS_WITH
			}
		}
	}

	return ret;
}

/*
==============================================================================

ALIAS MODELS

==============================================================================
*/

aliashdr_t	*pheader;

stvert_t	stverts[MAXALIASVERTS];
mtriangle_t	*triangles;
int	max_triangles;

// a pose is a single set of vertexes.  a frame may be
// an animating sequence of poses
trivertx_t	*poseverts_mdl[MAXALIASFRAMES];
kmdvertex_t	*poseverts_kmd[MAXALIASFRAMES];
static int			posenum;

static float Mod_KMDFrameFloat (const byte *data)
{
	float value;
	memcpy (&value, data, sizeof(value));
	return LittleFloat (value);
}

static void Mod_KMDCheckBytes (const byte *data, size_t bytes)
{
	size_t filelen = (size_t)COM_LastLoadFileLength ();
	size_t offset = (size_t)(data - mod_base);
	if (offset > filelen || bytes > filelen - offset)
		Sys_Error ("Mod_LoadAliasModel: Truncated KMD frame data");
}

static void Mod_KMDCheckFramePayload (const byte *data, int numverts)
{
	if (numverts < 0)
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD vertex count");
	Mod_KMDCheckBytes (data, (size_t)numverts * 13);
}

/*
=================
Mod_LoadAliasFrame
=================
*/
static void *Mod_LoadAliasFrame (void * pin, maliasframedesc_t *frame, int pvtype, qboolean is_kmd)
{
	trivertx_t		*pinframe;
	int				i;
	daliasframe_t	*pdaliasframe;
	daliasframe_t	kmdframe;

	if (posenum >= MAXALIASFRAMES)
		Sys_Error ("posenum >= MAXALIASFRAMES");

	if (is_kmd)
	{
		Mod_KMDCheckBytes ((const byte *)pin, sizeof(kmdframe));
		memcpy (&kmdframe, pin, sizeof(kmdframe));
		pdaliasframe = &kmdframe;
	}
	else
		pdaliasframe = (daliasframe_t *)pin;

	memcpy (frame->name, pdaliasframe->name, sizeof(frame->name));
	frame->name[sizeof(frame->name) - 1] = 0;
	frame->firstpose = posenum;
	frame->numposes = 1;

	for (i=0 ; i<3 ; i++)
	{
		// these are byte values, so we don't have to worry about
		// endianness
		frame->bboxmin.v[i] = pdaliasframe->bboxmin.v[i];
		frame->bboxmax.v[i] = pdaliasframe->bboxmax.v[i];
	}

	pinframe = (trivertx_t *)(pdaliasframe + 1);

	if (is_kmd)
	{
		const byte *src = (const byte *)pin + sizeof(daliasframe_t);
		kmdvertex_t *dst = (kmdvertex_t *)Hunk_AllocName (pheader->numverts * sizeof(*dst), loadname);
		Mod_KMDCheckFramePayload (src, pheader->numverts);
		memset (dst, 0, pheader->numverts * sizeof(*dst));
		for (i = 0; i < pheader->numverts; i++)
		{
			dst[i].xyz[0] = Mod_KMDFrameFloat (src + i * 13 + 0);
			dst[i].xyz[1] = Mod_KMDFrameFloat (src + i * 13 + 4);
			dst[i].xyz[2] = Mod_KMDFrameFloat (src + i * 13 + 8);
			dst[i].normalindex = src[i * 13 + 12];
		}
		poseverts_kmd[posenum] = dst;
		posenum++;
		return (void *)(src + pheader->numverts * 13);
	}

	poseverts_mdl[posenum] = pinframe;
	posenum++;

	pinframe += pheader->numverts*(pvtype==PV_QUAKEFORGE?2:1);

	return (void *)pinframe;
}


/*
=================
Mod_LoadAliasGroup
=================
*/
static void *Mod_LoadAliasGroup (void * pin,  maliasframedesc_t *frame, int pvtype, qboolean is_kmd)
{
	daliasgroup_t		*pingroup;
	daliasgroup_t		kmdgroup;
	int					i, numframes;
	daliasinterval_t	*pin_intervals;
	void				*ptemp;
	const byte			*groupbytes = (const byte *)pin;

	if (is_kmd)
	{
		Mod_KMDCheckBytes (groupbytes, sizeof(kmdgroup));
		memcpy (&kmdgroup, groupbytes, sizeof(kmdgroup));
		pingroup = &kmdgroup;
	}
	else
		pingroup = (daliasgroup_t *)pin;

	numframes = LittleLong (pingroup->numframes);
	if (is_kmd && (numframes < 1 || numframes > MAXALIASFRAMES - posenum))
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD frame group size %d", numframes);

	frame->firstpose = posenum;
	frame->numposes = numframes;

	for (i=0 ; i<3 ; i++)
	{
		frame->bboxmin.v[i] = pingroup->bboxmin.v[i];
		frame->bboxmax.v[i] = pingroup->bboxmax.v[i];
	}

	if (is_kmd)
	{
		const byte *intervalbytes = groupbytes + sizeof(kmdgroup);
		Mod_KMDCheckBytes (intervalbytes, (size_t)numframes * sizeof(float));
		frame->interval = Mod_KMDFrameFloat (intervalbytes);
		ptemp = (void *)(intervalbytes + (size_t)numframes * sizeof(float));
	}
	else
	{
		pin_intervals = (daliasinterval_t *)(pingroup + 1);
		frame->interval = LittleFloat (pin_intervals->interval);
		pin_intervals += numframes;
		ptemp = (void *)pin_intervals;
	}

	for (i=0 ; i<numframes ; i++)
	{
		if (posenum >= MAXALIASFRAMES) Sys_Error ("posenum >= MAXALIASFRAMES");

		if (is_kmd)
		{
			const byte *framebytes = (const byte *)ptemp;
			const byte *src = framebytes + sizeof(daliasframe_t);
			kmdvertex_t *dst = (kmdvertex_t *)Hunk_AllocName (pheader->numverts * sizeof(*dst), loadname);
			int v;
			memset (dst, 0, pheader->numverts * sizeof(*dst));
			Mod_KMDCheckBytes (framebytes, sizeof(daliasframe_t));
			Mod_KMDCheckFramePayload (src, pheader->numverts);
			for (v = 0; v < pheader->numverts; v++)
			{
				dst[v].xyz[0] = Mod_KMDFrameFloat (src + v * 13 + 0);
				dst[v].xyz[1] = Mod_KMDFrameFloat (src + v * 13 + 4);
				dst[v].xyz[2] = Mod_KMDFrameFloat (src + v * 13 + 8);
				dst[v].normalindex = src[v * 13 + 12];
			}
			poseverts_kmd[posenum] = dst;
			ptemp = (void *)(src + (size_t)pheader->numverts * 13);
		}
		else
		{
			poseverts_mdl[posenum] = (trivertx_t *)((daliasframe_t *)ptemp + 1);
			ptemp = (trivertx_t *)((daliasframe_t *)ptemp + 1) + pheader->numverts*(pvtype==PV_QUAKEFORGE?2:1);
		}
		posenum++;
	}

	return ptemp;
}

//=========================================================


/*
=================
Mod_FloodFillSkin

Fill background pixels so mipmapping doesn't have haloes - Ed
=================
*/

typedef struct
{
	short		x, y;
} floodfill_t;

// must be a power of 2
#define	FLOODFILL_FIFO_SIZE		0x1000
#define	FLOODFILL_FIFO_MASK		(FLOODFILL_FIFO_SIZE - 1)

#define FLOODFILL_STEP( off, dx, dy )				\
do {								\
	if (pos[off] == fillcolor)				\
	{							\
		pos[off] = 255;					\
		fifo[inpt].x = x + (dx), fifo[inpt].y = y + (dy); \
		inpt = (inpt + 1) & FLOODFILL_FIFO_MASK;	\
	}							\
	else if (pos[off] != 255) fdc = pos[off];		\
} while (0)

static void Mod_FloodFillSkin( byte *skin, int skinwidth, int skinheight )
{
	byte		fillcolor = *skin; // assume this is the pixel to fill
	floodfill_t	fifo[FLOODFILL_FIFO_SIZE];
	int			inpt = 0, outpt = 0;
	int			filledcolor = -1;
	int			i;

	if (filledcolor == -1)
	{
		filledcolor = 0;
		// attempt to find opaque black
		for (i = 0; i < 256; ++i)
		{
			if (d_8to24table[i] == (unsigned int)LittleLong(255ul << 24)) // alpha 1.0
			{
				filledcolor = i;
				break;
			}
		}
	}

	// can't fill to filled color or to transparent color (used as visited marker)
	if ((fillcolor == filledcolor) || (fillcolor == 255))
	{
		//printf( "not filling skin from %d to %d\n", fillcolor, filledcolor );
		return;
	}

	fifo[inpt].x = 0, fifo[inpt].y = 0;
	inpt = (inpt + 1) & FLOODFILL_FIFO_MASK;

	while (outpt != inpt)
	{
		int			x = fifo[outpt].x, y = fifo[outpt].y;
		int			fdc = filledcolor;
		byte		*pos = &skin[x + skinwidth * y];

		outpt = (outpt + 1) & FLOODFILL_FIFO_MASK;

		if (x > 0)				FLOODFILL_STEP( -1, -1, 0 );
		if (x < skinwidth - 1)	FLOODFILL_STEP( 1, 1, 0 );
		if (y > 0)				FLOODFILL_STEP( -skinwidth, 0, -1 );
		if (y < skinheight - 1)	FLOODFILL_STEP( skinwidth, 0, 1 );
		skin[x + skinwidth * y] = fdc;
	}
}

/*
===============
Mod_LoadAllSkins
===============
*/
static void *Mod_LoadAllSkins (int numskins, daliasskintype_t *pskintype)
{
	int			i, j, k, size, groupskins;
	char			name[MAX_QPATH];
	byte			*skin, *texels;
	daliasskingroup_t	*pinskingroup;
	daliasskininterval_t	*pinskinintervals;
	char			fbr_mask_name[MAX_QPATH]; //johnfitz -- added for fullbright support
	char			chrome_mask_name[MAX_QPATH];
	char			chrome_name[MAX_QPATH];
	char			reflect_name[MAX_QPATH];
	char			chrome_skin_mask_name[MAX_QPATH];
	char			reflection_name[MAX_QPATH];
	char			chrome_dir[MAX_QPATH];
	char			*slash;
	gltexture_t		*chrome_mask, *chrome_texture, *reflect_texture, *skin_chrome_mask, *skin_reflection;
	qboolean		indexed_chrome_mask;
	src_offset_t		offset; //johnfitz
	unsigned int		texflags = TEXPREF_PAD;

	skin = (byte *)(pskintype + 1);

	if (numskins < 1 || numskins > MAX_SKINS)
		Sys_Error ("Mod_LoadAliasModel: Invalid # of skins: %d", numskins);

	size = pheader->skinwidth * pheader->skinheight;

	/* Image_LoadImage appends .dds/.tga/.png itself, so these search stems
	 * must not include an extension. Per-skin masks use <model>_<skin>_c.png;
	 * the legacy <model>_c.png remains a fallback. chrome.png is the chrome
	 * overlay, while reflect.png is the separate reflection environment. */
	q_snprintf(chrome_mask_name, sizeof(chrome_mask_name), "%s_c", loadmodel->name);
	COM_StripExtension(loadmodel->name, chrome_dir, sizeof(chrome_dir));
	slash = strrchr(chrome_dir, '/');
	if (slash)
		slash[1] = 0;
	else
		chrome_dir[0] = 0;
	q_snprintf(chrome_name, sizeof(chrome_name), "%schrome", chrome_dir);
	q_snprintf(reflect_name, sizeof(reflect_name), "%sreflect", chrome_dir);
	/* Load the two effects independently: chrome.png is the legacy overlay;
	 * reflect.png is the matcap used with per-skin _r masks. */
	chrome_texture = TexMgr_LoadImage(loadmodel, chrome_name, 0, 0,
		SRC_EXTERNAL, NULL, chrome_name, 0,
		TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);
	reflect_texture = gl_load24bit.value ? TexMgr_LoadImage(loadmodel, reflect_name, 0, 0,
		SRC_EXTERNAL, NULL, reflect_name, 0,
		TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP) : NULL;
	chrome_mask = NULL;
	if (chrome_texture)
		chrome_mask = TexMgr_LoadImage(loadmodel, chrome_mask_name, pheader->skinwidth, pheader->skinheight,
			SRC_EXTERNAL, NULL, chrome_mask_name, 0,
			TEXPREF_ALLOWMISSING|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);

	if (loadmodel->flags & MF_HOLEY)
		texflags |= TEXPREF_ALPHA;

	for (i=0 ; i<numskins ; i++)
	{
		MDL_MARK(va("mdl: skin %d/%d", i, numskins));

		/* Optional per-skin reflection mask, e.g. v_shot2.mdl_0_r.png.
		 * Its red channel is sampled in the skin's UV space: black disables
		 * reflection and white enables it. reflect.png supplies the matcap. */
		q_snprintf(reflection_name, sizeof(reflection_name), "%s_%d_r", loadmodel->name, i);
		skin_reflection = (gl_load24bit.value && reflect_texture) ? TexMgr_LoadImage(loadmodel, reflection_name, 0, 0,
			SRC_EXTERNAL, NULL, reflection_name, 0,
			TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP) : NULL;
		if (skin_reflection)
			Con_DPrintf("reflection: loaded %s.png for skin %d of %s\n", reflection_name, i, loadmodel->name);

		/* An indexed mask targets only this MDL skin slot. Fall back to the
		 * generic mask so existing one-mask models keep their behavior. */
		skin_chrome_mask = NULL;
		indexed_chrome_mask = false;
		if (chrome_texture)
		{
			q_snprintf(chrome_skin_mask_name, sizeof(chrome_skin_mask_name), "%s_%d_c", loadmodel->name, i);
			skin_chrome_mask = TexMgr_LoadImage(loadmodel, chrome_skin_mask_name, pheader->skinwidth, pheader->skinheight,
				SRC_EXTERNAL, NULL, chrome_skin_mask_name, 0,
				TEXPREF_ALLOWMISSING|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);
			indexed_chrome_mask = (skin_chrome_mask != NULL);
			if (!skin_chrome_mask)
				skin_chrome_mask = chrome_mask;
			if (skin_chrome_mask)
				Con_DPrintf("chrome: skin %d uses %s.png and %s.png for %s\n", i,
					indexed_chrome_mask ? chrome_skin_mask_name : chrome_mask_name,
					chrome_texture->source_file, loadmodel->name);
		}

		if (pskintype->type == ALIAS_SKIN_SINGLE)
		{
			Mod_FloodFillSkin( skin, pheader->skinwidth, pheader->skinheight );

			// save 8 bit texels for the player model to remap
			texels = (byte *) Hunk_AllocName(size, loadname);
			pheader->texels[i] = texels - (byte *)pheader;
			memcpy (texels, (byte *)(pskintype + 1), size);

			//spike - external model textures with dp naming -- eg progs/foo.mdl_0.tga
			//always use the alpha channel for external images. gpus prefer aligned data anyway.
			int mark = Hunk_LowMark ();
			char filename[MAX_QPATH];
			char filename2[MAX_QPATH];
			byte *data;
			int fwidth=0, fheight=0;
			qboolean malloced=false;
			enum srcformat fmt = SRC_RGBA;
			q_snprintf (filename, sizeof(filename), "%s_%i", loadmodel->name, i);
			if (gl_load24bit.value == 2) // woods #load24bit2
				data = /*!gl_load24bit.value ? NULL : */Image_LoadImage(filename, &fwidth, &fheight, &fmt, &malloced);
			else
				data = !gl_load24bit.value ? NULL : Image_LoadImage(filename, &fwidth, &fheight, &fmt, &malloced);
			//now load whatever we found
			if (data) //load external image
			{
				pheader->textures[i][0].base = TexMgr_LoadImage (loadmodel, filename, fwidth, fheight,
					fmt, data, filename, 0, TEXPREF_ALPHA|texflags|TEXPREF_MIPMAP );

				if (malloced)
					free(data);
				Hunk_FreeToLowMark (mark);

				q_snprintf (filename2, sizeof(filename2), "%s_pants", filename);
				pheader->textures[i][0].lower = TexMgr_LoadImage(loadmodel, filename2, fwidth, fheight, SRC_EXTERNAL, NULL, filename2, 0, TEXPREF_ALLOWMISSING|TEXPREF_MIPMAP);

				q_snprintf (filename2, sizeof(filename2), "%s_shirt", filename);
				pheader->textures[i][0].upper = TexMgr_LoadImage(loadmodel, filename2, fwidth, fheight, SRC_EXTERNAL, NULL, filename2, 0, TEXPREF_ALLOWMISSING|TEXPREF_MIPMAP);

				//now try to load glow/luma image from the same place
				q_snprintf (filename2, sizeof(filename2), "%s_glow", filename);
				data = (!gl_load24bit.value || gl_load24bit.value == 2) ?NULL:Image_LoadImage (filename2, &fwidth, &fheight, &fmt, &malloced); // woods #load24bit2
				if (!data)
				{
					q_snprintf (filename2, sizeof(filename2), "%s_luma", filename);
					data = (!gl_load24bit.value || gl_load24bit.value == 2) ?NULL:Image_LoadImage (filename2, &fwidth, &fheight, &fmt, &malloced); // woods #load24bit2
				}

				if (data)
					pheader->textures[i][0].luma = TexMgr_LoadImage (loadmodel, filename2, fwidth, fheight,
						fmt, data, filename, 0, TEXPREF_ALPHA|texflags|TEXPREF_MIPMAP );
				else
					pheader->textures[i][0].luma = NULL;

				if (malloced)
					free(data);
				Hunk_FreeToLowMark (mark);
			}
			else
			{
				//johnfitz -- rewritten
				q_snprintf (name, sizeof(name), "%s:frame%i", loadmodel->name, i);
				offset = (src_offset_t)(pskintype+1) - (src_offset_t)mod_base;
				if (Mod_CheckFullbrights ((byte *)(pskintype+1), size))
				{
					pheader->textures[i][0].base = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype+1), loadmodel->name, offset, texflags | TEXPREF_NOBRIGHT);
					q_snprintf (fbr_mask_name, sizeof(fbr_mask_name), "%s:frame%i_glow", loadmodel->name, i);
					pheader->textures[i][0].luma = TexMgr_LoadImage (loadmodel, fbr_mask_name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype+1), loadmodel->name, offset, texflags | TEXPREF_FULLBRIGHT);
				}
				else
				{
					pheader->textures[i][0].base = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype+1), loadmodel->name, offset, texflags);
					pheader->textures[i][0].luma = NULL;
				}

				pheader->textures[i][0].upper = NULL;
				pheader->textures[i][0].lower = NULL;
			}

			pheader->textures[i][3] = pheader->textures[i][2] = pheader->textures[i][1] = pheader->textures[i][0];
			//johnfitz

			pskintype = (daliasskintype_t *)((byte *)(pskintype+1) + size);
		}
		else
		{
			// animating skin group.  yuck.
			pskintype++;
			pinskingroup = (daliasskingroup_t *)pskintype;
			groupskins = LittleLong (pinskingroup->numskins);
			pinskinintervals = (daliasskininterval_t *)(pinskingroup + 1);

			pskintype = (daliasskintype_t *)(pinskinintervals + groupskins);

			for (j=0 ; j<groupskins ; j++)
			{
				Mod_FloodFillSkin( skin, pheader->skinwidth, pheader->skinheight );
				if (j == 0) {
					texels = (byte *) Hunk_AllocName(size, loadname);
					pheader->texels[i] = texels - (byte *)pheader;
					memcpy (texels, (byte *)(pskintype), size);
				}

				//johnfitz -- rewritten
				q_snprintf (name, sizeof(name), "%s:frame%i_%i", loadmodel->name, i,j);
				offset = (src_offset_t)(pskintype) - (src_offset_t)mod_base; //johnfitz
				if (Mod_CheckFullbrights ((byte *)(pskintype), size))
				{
					pheader->textures[i][j&3].base = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype), loadmodel->name, offset, texflags | TEXPREF_NOBRIGHT);
					q_snprintf (fbr_mask_name, sizeof(fbr_mask_name), "%s:frame%i_%i_glow", loadmodel->name, i,j);
					pheader->textures[i][j&3].luma = TexMgr_LoadImage (loadmodel, fbr_mask_name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype), loadmodel->name, offset, texflags | TEXPREF_FULLBRIGHT);
				}
				else
				{
					pheader->textures[i][j&3].base = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
						SRC_INDEXED, (byte *)(pskintype), loadmodel->name, offset, texflags);
					pheader->textures[i][j&3].luma = NULL;
				}
				//johnfitz
				pheader->textures[i][j&3].upper = NULL;
				pheader->textures[i][j&3].lower = NULL;

				pskintype = (daliasskintype_t *)((byte *)(pskintype) + size);
			}
			k = j;
			for (/**/; j < 4; j++)
				pheader->textures[i][j&3] = pheader->textures[i][j - k];
		}

		for (j = 0; j < 4; j++)
		{
			pheader->textures[i][j].chrome = chrome_texture;
			pheader->textures[i][j].chromemask = skin_chrome_mask;
			pheader->textures[i][j].reflection = skin_reflection;
			pheader->textures[i][j].reflectenv = reflect_texture;
		}
	}

	return (void *)pskintype;
}

//=========================================================================

/*
=================
Mod_LoadKMDAllSkins
=================
*/
static byte *Mod_KMDRequireBytes (size_t offset, size_t count, size_t filelen)
{
	if (offset > filelen || count > filelen - offset)
		Sys_Error ("Mod_LoadAliasModel: Truncated KMD data");
	return mod_base + offset;
}

extern float r_avertexnormals[162][3];
static byte *mod_kmd_aligned_base;
static size_t mod_kmd_aligned_offset;
static size_t mod_kmd_aligned_length;

static int Mod_KMDReadInt (size_t offset, size_t filelen)
{
	int value;
	memcpy (&value, Mod_KMDRequireBytes (offset, sizeof(value), filelen), sizeof(value));
	return LittleLong (value);
}

static float Mod_KMDReadFloat (size_t offset, size_t filelen)
{
	return Mod_KMDFrameFloat (Mod_KMDRequireBytes (offset, sizeof(float), filelen));
}

static void Mod_KMDInvertMatrix (const float *in, float *out)
{
	/* Armature object transforms may include non-uniform scale, so invert the
	 * complete 3x3 basis instead of using the alias renderer's uniform-scale
	 * shortcut. */
	double a = in[0], b = in[1], c = in[2];
	double d = in[4], e = in[5], f = in[6];
	double g = in[8], h = in[9], i = in[10];
	double det = a*(e*i-f*h) - b*(d*i-f*g) + c*(d*h-e*g);
	if (det > -1e-12 && det < 1e-12)
		Sys_Error ("Mod_LoadAliasModel: Singular KMD bone rest matrix");
	det = 1.0 / det;
	out[0] = (float)((e*i-f*h)*det); out[1] = (float)((c*h-b*i)*det); out[2] = (float)((b*f-c*e)*det);
	out[4] = (float)((f*g-d*i)*det); out[5] = (float)((a*i-c*g)*det); out[6] = (float)((c*d-a*f)*det);
	out[8] = (float)((d*h-e*g)*det); out[9] = (float)((b*g-a*h)*det); out[10] = (float)((a*e-b*d)*det);
	out[3] = -(in[3]*out[0] + in[7]*out[1] + in[11]*out[2]);
	out[7] = -(in[3]*out[4] + in[7]*out[5] + in[11]*out[6]);
	out[11] = -(in[3]*out[8] + in[7]*out[9] + in[11]*out[10]);
}

static byte *Mod_LoadKMDSkeleton (byte *data)
{
	static float restlocal[256][12];
	static float basis[12];
	size_t offset;
	size_t filelen = (size_t)COM_LastLoadFileLength ();
	uintptr_t dataaddr = (uintptr_t)data;
	uintptr_t baseaddr = (uintptr_t)mod_base;
	if (mod_kmd_aligned_base && dataaddr >= (uintptr_t)mod_kmd_aligned_base &&
	    dataaddr - (uintptr_t)mod_kmd_aligned_base < mod_kmd_aligned_length)
		offset = mod_kmd_aligned_offset + (size_t)(dataaddr - (uintptr_t)mod_kmd_aligned_base);
	else if (dataaddr >= baseaddr && dataaddr - baseaddr < filelen)
		offset = (size_t)(dataaddr - baseaddr);
	else
		Sys_Error ("Mod_LoadAliasModel: KMD extension pointer is outside file data");
	int numbones, numposes, bone, pose, vertex;
	int has_fps, has_logical_frames;
	float frame_interval = 0.1f;
	boneinfo_t *outbones;
	bonepose_t *outposes;
	iqmvert_t *outverts;

	if (offset > filelen || filelen - offset < 4 ||
	    (memcmp (data, "SKL5", 4) && memcmp (data, "SKL6", 4) && memcmp (data, "SKL7", 4)))
		return data;
	has_fps = !memcmp (data, "SKL6", 4) || !memcmp (data, "SKL7", 4);
	has_logical_frames = !memcmp (data, "SKL7", 4);
	offset += 4;
	numbones = Mod_KMDReadInt (offset, filelen); offset += 4;
	if (numbones < 1 || numbones > 256)
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD skeleton bone count %d", numbones);

	outbones = (boneinfo_t *)Hunk_AllocName (numbones * sizeof(*outbones), loadname);
	memset (outbones, 0, numbones * sizeof(*outbones));
	for (bone = 0; bone < numbones; bone++)
	{
		int namelen, parent, col, row;
		float global[12];
		char name[33];
		namelen = Mod_KMDReadInt (offset, filelen); offset += 4;
		if (namelen < 0 || namelen > 4096)
			Sys_Error ("Mod_LoadAliasModel: Invalid KMD bone name length %d", namelen);
		Mod_KMDRequireBytes (offset, (size_t)namelen, filelen);
		memset (name, 0, sizeof(name));
		memcpy (name, mod_base + offset, q_min(namelen, (int)sizeof(name)-1));
		offset += (size_t)namelen;
		q_strlcpy (outbones[bone].name, name, sizeof(outbones[bone].name));
		parent = Mod_KMDReadInt (offset, filelen); offset += 4;
		if (parent < -1 || parent >= bone)
			Sys_Error ("Mod_LoadAliasModel: Invalid KMD parent index %d for bone %d", parent, bone);
		outbones[bone].parent = parent;
		/* head/tail are retained in the file for import tools; runtime skinning
		 * uses the full armature-space rest matrix which follows. */
		Mod_KMDRequireBytes (offset, 6 * sizeof(float), filelen);
		offset += 6 * sizeof(float);
		for (row = 0; row < 4; row++)
			for (col = 0; col < 4; col++)
			{
				float value = Mod_KMDReadFloat (offset, filelen); offset += 4;
				if (row < 3 && col < 4)
					global[row*4+col] = value;
			}
		Mod_KMDRequireBytes (offset, 2 * sizeof(int), filelen);
		offset += 2 * sizeof(int); /* connectivity/inheritance settings are editor metadata */
		Mod_KMDInvertMatrix (global, outbones[bone].inverse.mat);
		if (parent < 0)
			memcpy (restlocal[bone], global, sizeof(global));
		else
			R_ConcatTransforms ((float (*)[4])outbones[parent].inverse.mat,
			                    (float (*)[4])global,
			                    (float (*)[4])restlocal[bone]);
	}

	/* KMD SKL5+ stores all influences, while the alias shader accepts
	 * four. Keep the strongest four and renormalize them for this first engine
	 * implementation. */
	outverts = (iqmvert_t *)Hunk_AllocName (pheader->numverts * sizeof(*outverts), loadname);
	memset (outverts, 0, pheader->numverts * sizeof(*outverts));
	for (vertex = 0; vertex < pheader->numverts; vertex++)
	{
		int influence_count, influence;
		float best_weight[4] = {0,0,0,0};
		byte best_bone[4] = {0,0,0,0};
		int normal = poseverts_kmd[0][vertex].normalindex;
		outverts[vertex].xyz[0] = poseverts_kmd[0][vertex].xyz[0] * pheader->scale[0] + pheader->scale_origin[0];
		outverts[vertex].xyz[1] = poseverts_kmd[0][vertex].xyz[1] * pheader->scale[1] + pheader->scale_origin[1];
		outverts[vertex].xyz[2] = poseverts_kmd[0][vertex].xyz[2] * pheader->scale[2] + pheader->scale_origin[2];
		if (normal >= 162) normal = 0;
		memcpy (outverts[vertex].norm, r_avertexnormals[normal], sizeof(outverts[vertex].norm));
		outverts[vertex].rgba[0] = outverts[vertex].rgba[1] = outverts[vertex].rgba[2] = outverts[vertex].rgba[3] = 1.0f;
		influence_count = Mod_KMDReadInt (offset, filelen); offset += 4;
		if (influence_count < 0 || influence_count > numbones * 16)
			Sys_Error ("Mod_LoadAliasModel: Invalid KMD vertex influence count %d", influence_count);
		for (influence = 0; influence < influence_count; influence++)
		{
			int index = Mod_KMDReadInt (offset, filelen); offset += 4;
			float weight = Mod_KMDReadFloat (offset, filelen); offset += 4;
			int slot;
			if (index < 0 || index >= numbones || weight < 0.0f)
				Sys_Error ("Mod_LoadAliasModel: Invalid KMD vertex influence");
			for (slot = 0; slot < 4; slot++)
				if (weight > best_weight[slot])
				{
					int move;
					for (move = 3; move > slot; move--)
					{
						best_weight[move] = best_weight[move-1];
						best_bone[move] = best_bone[move-1];
					}
					best_weight[slot] = weight;
					best_bone[slot] = (byte)index;
					break;
				}
		}
		{
			float total = best_weight[0]+best_weight[1]+best_weight[2]+best_weight[3];
			if (total <= 0.0f)
			{
				best_weight[0] = total = 1.0f;
				best_bone[0] = 0;
			}
			for (influence = 0; influence < 4; influence++)
			{
				outverts[vertex].idx[influence] = best_bone[influence];
				outverts[vertex].weight[influence] = best_weight[influence] / total;
			}
		}
	}

	numposes = Mod_KMDReadInt (offset, filelen); offset += 4;
	if (has_fps)
	{
		frame_interval = Mod_KMDReadFloat (offset, filelen); offset += 4;
		if (!(frame_interval > 0.0f) || frame_interval > 10.0f)
			Sys_Error ("Mod_LoadAliasModel: Invalid KMD skeletal frame interval");
	}
	if (numposes < 1 || numposes > MAXALIASFRAMES)
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD skeletal pose count %d", numposes);
	outposes = (bonepose_t *)Hunk_AllocName (numposes * numbones * sizeof(*outposes), loadname);
	for (pose = 0; pose < numposes; pose++)
		for (bone = 0; bone < numbones; bone++)
		{
			int row, col;
			for (row = 0; row < 4; row++)
				for (col = 0; col < 4; col++)
				{
					float value = Mod_KMDReadFloat (offset, filelen); offset += 4;
					if (row < 3 && col < 4)
						basis[row*4+col] = value;
				}
			R_ConcatTransforms ((float (*)[4])restlocal[bone],
			                    (float (*)[4])basis,
			                    (float (*)[4])outposes[pose*numbones+bone].mat);
		}

	pheader->numbones = numbones;
	pheader->numboneposes = numposes;
	pheader->boneinfo = (intptr_t)outbones - (intptr_t)pheader;
	pheader->boneposedata = (intptr_t)outposes - (intptr_t)pheader;
	if (has_logical_frames)
	{
		int frame;
		if (pheader->numframes != numposes)
			Sys_Error ("Mod_LoadAliasModel: KMD logical frame count does not match skeletal poses");
		for (frame = 0; frame < pheader->numframes; frame++)
		{
			pheader->frames[frame].firstpose = frame;
			pheader->frames[frame].numposes = 1;
			pheader->frames[frame].interval = frame_interval;
			if (frame > 0)
			{
				pheader->frames[frame].bboxmin = pheader->frames[0].bboxmin;
				pheader->frames[frame].bboxmax = pheader->frames[0].bboxmax;
			}
			q_snprintf (pheader->frames[frame].name,
			            sizeof(pheader->frames[frame].name), "frame%d", frame);
		}
	}
	else
	{
		pheader->frames[0].firstpose = 0;
		pheader->frames[0].numposes = numposes;
		pheader->frames[0].interval = frame_interval;
	}
	pheader->nummorphposes = 1;
	pheader->poseverttype = PV_KMD_SKELETAL;
	pheader->vertexes = (intptr_t)outverts - (intptr_t)pheader;
	pheader->scale[0] = pheader->scale[1] = pheader->scale[2] = 1.0f;
	pheader->scale_origin[0] = pheader->scale_origin[1] = pheader->scale_origin[2] = 0.0f;
	return mod_base + offset;
}

static void *Mod_LoadKMDAllSkins (int numskins, daliasskintype_t *pskintype, int kmd_version)
{
	int i, j;
	size_t offset, pixelcount, filelen;
	char chrome_mask_name[MAX_QPATH], chrome_name[MAX_QPATH], reflect_name[MAX_QPATH];
	char chrome_skin_mask_name[MAX_QPATH], reflection_name[MAX_QPATH], chrome_dir[MAX_QPATH];
	char *slash;
	gltexture_t *chrome_env, *reflect_env, *generic_chrome_mask;
	unsigned int texflags = TEXPREF_PAD | TEXPREF_ALPHA | TEXPREF_MIPMAP;

	filelen = (size_t)COM_LastLoadFileLength ();
	if (numskins < 1 || numskins > MAX_SKINS)
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD # of skins: %d", numskins);
	if (pheader->skinwidth <= 0 || pheader->skinheight <= 0 ||
	    (size_t)pheader->skinwidth > (size_t)-1 / (size_t)pheader->skinheight / 4)
		Sys_Error ("Mod_LoadAliasModel: Invalid KMD skin size %dx%d",
		           pheader->skinwidth, pheader->skinheight);
	pixelcount = (size_t)pheader->skinwidth * (size_t)pheader->skinheight;
	offset = (size_t)((byte *)pskintype - mod_base);

	/* Effect environment maps retain the existing external asset names;
	 * KMD v3 stores per-skin UV masks inline. */
	q_snprintf (chrome_mask_name, sizeof(chrome_mask_name), "%s_c", loadmodel->name);
	COM_StripExtension (loadmodel->name, chrome_dir, sizeof(chrome_dir));
	slash = strrchr (chrome_dir, '/');
	if (slash)
		slash[1] = 0;
	else
		chrome_dir[0] = 0;
	q_snprintf (chrome_name, sizeof(chrome_name), "%schrome", chrome_dir);
	q_snprintf (reflect_name, sizeof(reflect_name), "%sreflect", chrome_dir);
	chrome_env = TexMgr_LoadImage (loadmodel, chrome_name, 0, 0, SRC_EXTERNAL, NULL, chrome_name, 0,
		TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);
	reflect_env = gl_load24bit.value ? TexMgr_LoadImage (loadmodel, reflect_name, 0, 0, SRC_EXTERNAL, NULL, reflect_name, 0,
		TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP) : NULL;
	generic_chrome_mask = chrome_env ? TexMgr_LoadImage (loadmodel, chrome_mask_name,
		pheader->skinwidth, pheader->skinheight, SRC_EXTERNAL, NULL, chrome_mask_name, 0,
		TEXPREF_ALLOWMISSING|TEXPREF_NOPICMIP|TEXPREF_MIPMAP) : NULL;

	for (i = 0; i < numskins; i++)
	{
		int skin_type = Mod_KMDReadInt (offset, filelen);
		int image_count;

		pheader->texels[i] = 0; /* never palette/player-colormap remapped */
		memset (pheader->textures[i], 0, sizeof(pheader->textures[i]));
		offset += sizeof(int);
		if (skin_type == ALIAS_SKIN_SINGLE)
			image_count = 1;
		else if (skin_type == ALIAS_SKIN_GROUP)
		{
			int groupskins = Mod_KMDReadInt (offset, filelen);
			if (groupskins < 1 || groupskins > 1024)
				Sys_Error ("Mod_LoadAliasModel: Invalid KMD skin group size %d", groupskins);
			offset += sizeof(int);
			if ((size_t)groupskins > (filelen - offset) / sizeof(daliasskininterval_t))
				Sys_Error ("Mod_LoadAliasModel: Truncated KMD skin intervals");
			offset += (size_t)groupskins * sizeof(daliasskininterval_t);
			image_count = groupskins;
		}
		else
			Sys_Error ("Mod_LoadAliasModel: Invalid KMD skin type %d", skin_type);

		for (j = 0; j < image_count; j++)
		{
			int channels = Mod_KMDReadInt (offset, filelen);
			byte *pixels;
			byte *upload_pixels;
			char name[MAX_QPATH];
			int slot = j & 3;
			src_offset_t source_offset;
			size_t image_bytes;

			offset += sizeof(int);
			if (channels != 3 && channels != 4)
				Sys_Error ("Mod_LoadAliasModel: Invalid KMD skin channel count %d", channels);
			if (pixelcount > (size_t)-1 / (size_t)channels)
				Sys_Error ("Mod_LoadAliasModel: KMD skin size overflow");
			image_bytes = pixelcount * (size_t)channels;
			pixels = Mod_KMDRequireBytes (offset, image_bytes, filelen);
			upload_pixels = pixels;
			/* TexMgr's 32-bit upload path reads uint32 pixels. Align inline
			 * RGBA data even when a preceding odd-sized RGB skin left it offset. */
			if (channels == 4 && ((uintptr_t)pixels & 3))
			{
				upload_pixels = (byte *)Hunk_AllocName ((int)image_bytes, loadname);
				memcpy (upload_pixels, pixels, image_bytes);
			}
			source_offset = (src_offset_t)offset;
			q_snprintf (name, sizeof(name), "%s:kmd_skin%d_%d", loadmodel->name, i, j);
			pheader->textures[i][slot].base = TexMgr_LoadImage (
				loadmodel, name, pheader->skinwidth, pheader->skinheight,
				channels == 3 ? SRC_RGB : SRC_RGBA, upload_pixels, diskname, source_offset, texflags);
			pheader->textures[i][slot].luma = NULL;
			pheader->textures[i][slot].upper = NULL;
			pheader->textures[i][slot].lower = NULL;
			offset += image_bytes;
		}

		for (j = image_count; j < 4; j++)
			pheader->textures[i][j] = pheader->textures[i][(image_count - 1) & 3];
	}

	for (i = 0; i < numskins; i++)
	{
		int mask_flags = 0;
		gltexture_t *chrome_mask = NULL, *reflection_mask = NULL, *normalmap = NULL;
		if (kmd_version >= 2)
		{
			mask_flags = Mod_KMDReadInt (offset, filelen);
			offset += sizeof(int);
			if (mask_flags & ~7)
				Sys_Error ("Mod_LoadAliasModel: Unknown KMD skin auxiliary-texture flags 0x%x", mask_flags);
		}

		if (mask_flags & 1)
		{
			byte *pixels = Mod_KMDRequireBytes (offset, pixelcount * 4, filelen);
			byte *upload_pixels = pixels;
			char name[MAX_QPATH];
			if ((uintptr_t)pixels & 3)
			{
				upload_pixels = (byte *)Hunk_AllocName ((int)(pixelcount * 4), loadname);
				memcpy (upload_pixels, pixels, pixelcount * 4);
			}
			q_snprintf (name, sizeof(name), "%s:kmd_chromemask%d", loadmodel->name, i);
			chrome_mask = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
				SRC_RGBA, upload_pixels, diskname, (src_offset_t)offset, texflags);
			offset += pixelcount * 4;
		}
		else if (chrome_env)
		{
			q_snprintf (chrome_skin_mask_name, sizeof(chrome_skin_mask_name), "%s_%d_c", loadmodel->name, i);
			chrome_mask = TexMgr_LoadImage (loadmodel, chrome_skin_mask_name, pheader->skinwidth, pheader->skinheight,
				SRC_EXTERNAL, NULL, chrome_skin_mask_name, 0,
				TEXPREF_ALLOWMISSING|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);
			if (!chrome_mask)
				chrome_mask = generic_chrome_mask;
		}

		if (mask_flags & 2)
		{
			byte *pixels = Mod_KMDRequireBytes (offset, pixelcount * 4, filelen);
			byte *upload_pixels = pixels;
			char name[MAX_QPATH];
			if ((uintptr_t)pixels & 3)
			{
				upload_pixels = (byte *)Hunk_AllocName ((int)(pixelcount * 4), loadname);
				memcpy (upload_pixels, pixels, pixelcount * 4);
			}
			q_snprintf (name, sizeof(name), "%s:kmd_reflectionmask%d", loadmodel->name, i);
			reflection_mask = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
				SRC_RGBA, upload_pixels, diskname, (src_offset_t)offset, texflags);
			offset += pixelcount * 4;
		}
		else if (gl_load24bit.value && reflect_env)
		{
			q_snprintf (reflection_name, sizeof(reflection_name), "%s_%d_r", loadmodel->name, i);
			reflection_mask = TexMgr_LoadImage (loadmodel, reflection_name, 0, 0,
				SRC_EXTERNAL, NULL, reflection_name, 0,
				TEXPREF_ALLOWMISSING|TEXPREF_ALPHA|TEXPREF_NOPICMIP|TEXPREF_MIPMAP);
		}

		if (mask_flags & 4)
		{
			byte *pixels = Mod_KMDRequireBytes (offset, pixelcount * 4, filelen);
			byte *upload_pixels = pixels;
			char name[MAX_QPATH];
			if ((uintptr_t)pixels & 3)
			{
				upload_pixels = (byte *)Hunk_AllocName ((int)(pixelcount * 4), loadname);
				memcpy (upload_pixels, pixels, pixelcount * 4);
			}
			q_snprintf (name, sizeof(name), "%s:kmd_normalmap%d", loadmodel->name, i);
			normalmap = TexMgr_LoadImage (loadmodel, name, pheader->skinwidth, pheader->skinheight,
				SRC_RGBA, upload_pixels, diskname, (src_offset_t)offset, texflags);
			offset += pixelcount * 4;
		}

		for (j = 0; j < 4; j++)
		{
			pheader->textures[i][j].chrome = chrome_env;
			pheader->textures[i][j].chromemask = chrome_mask;
			pheader->textures[i][j].reflection = reflection_mask;
			pheader->textures[i][j].reflectenv = reflect_env;
			pheader->textures[i][j].normalmap = normalmap;
		}
	}

	Mod_KMDRequireBytes (offset, 0, filelen);
	return mod_base + offset;
}

/*
=================
Mod_CalcAliasBounds -- johnfitz -- calculate bounds of alias model for nonrotated, yawrotated, and fullrotated cases
=================
*/
void Mod_CalcAliasBounds (aliashdr_t *a)
{
	int			i,j,k;
	float		dist, yawradius, radius;
	vec3_t		v;

	//clear out all data
	for (i=0; i<3;i++)
	{
		loadmodel->mins[i] = loadmodel->ymins[i] = loadmodel->rmins[i] = FLT_MAX;
		loadmodel->maxs[i] = loadmodel->ymaxs[i] = loadmodel->rmaxs[i] = -FLT_MAX;
	}
	radius = yawradius = 0;

	for (;;)
	{
		if (a->nummorphposes && a->numverts)
		{
			switch(a->poseverttype)
			{
			case PV_QUAKE1:
				//process verts
				for (i=0 ; i<a->nummorphposes; i++)
					for (j=0; j<a->numverts; j++)
					{
						for (k=0; k<3;k++)
							v[k] = poseverts_mdl[i][j].v[k] * pheader->scale[k] + pheader->scale_origin[k];

						for (k=0; k<3;k++)
						{
							loadmodel->mins[k] = q_min(loadmodel->mins[k], v[k]);
							loadmodel->maxs[k] = q_max(loadmodel->maxs[k], v[k]);
						}
						dist = v[0] * v[0] + v[1] * v[1];
						if (yawradius < dist)
							yawradius = dist;
						dist += v[2] * v[2];
						if (radius < dist)
							radius = dist;
					}
				break;
			case PV_KMD_FLOAT:
				for (i=0 ; i<a->nummorphposes; i++)
					for (j=0; j<a->numverts; j++)
					{
						for (k=0; k<3; k++)
							v[k] = poseverts_kmd[i][j].xyz[k] * pheader->scale[k] + pheader->scale_origin[k];
						for (k=0; k<3; k++)
						{
							loadmodel->mins[k] = q_min(loadmodel->mins[k], v[k]);
							loadmodel->maxs[k] = q_max(loadmodel->maxs[k], v[k]);
						}
					dist = v[0] * v[0] + v[1] * v[1];
					if (yawradius < dist) yawradius = dist;
					dist += v[2] * v[2];
					if (radius < dist) radius = dist;
				}
				break;
			case PV_QUAKEFORGE:
				//process verts
				for (i=0 ; i<a->nummorphposes; i++)
					for (j=0; j<a->numverts; j++)
					{
						for (k=0; k<3;k++)
							v[k] = (poseverts_mdl[i][j].v[k] * pheader->scale[k]) + (poseverts_mdl[i][j+a->numverts].v[k] * pheader->scale[k]/256.f) + (pheader->scale_origin[k]);

						for (k=0; k<3;k++)
						{
							loadmodel->mins[k] = q_min(loadmodel->mins[k], v[k]);
							loadmodel->maxs[k] = q_max(loadmodel->maxs[k], v[k]);
						}
						dist = v[0] * v[0] + v[1] * v[1];
						if (yawradius < dist)
							yawradius = dist;
						dist += v[2] * v[2];
						if (radius < dist)
							radius = dist;
					}
				break;
			case PV_QUAKE3:
				//process verts
				for (i=0 ; i<a->nummorphposes; i++)
				{
					md3XyzNormal_t *pv = (md3XyzNormal_t *)((byte*)a+a->vertexes) + i*a->numverts;
					for (j=0; j<a->numverts; j++)
					{
						for (k=0; k<3;k++)
							v[k] = pv[j].xyz[k] * 1/64.0;

						for (k=0; k<3;k++)
						{
							loadmodel->mins[k] = q_min(loadmodel->mins[k], v[k]);
							loadmodel->maxs[k] = q_max(loadmodel->maxs[k], v[k]);
						}
						dist = v[0] * v[0] + v[1] * v[1];
						if (yawradius < dist)
							yawradius = dist;
						dist += v[2] * v[2];
						if (radius < dist)
							radius = dist;
					}
				}
				break;
			case PV_KMD_SKELETAL:
			{
				const iqmvert_t *verts = (const iqmvert_t *)((byte*)a + a->vertexes);
				const boneinfo_t *bones = (const boneinfo_t *)((byte*)a + a->boneinfo);
				const bonepose_t *poses = (const bonepose_t *)((byte*)a + a->boneposedata);
				bonepose_t globalpose[256], skinpose[256];
				int f, b, vert, influence;
				for (f = 0; f < a->numboneposes; f++)
				{
					for (b = 0; b < a->numbones; b++)
					{
						const bonepose_t *local = poses + f*a->numbones + b;
						if (bones[b].parent < 0)
							memcpy (globalpose[b].mat, local->mat, sizeof(local->mat));
						else
							R_ConcatTransforms ((float (*)[4])globalpose[bones[b].parent].mat,
							                    (float (*)[4])local->mat,
							                    (float (*)[4])globalpose[b].mat);
						R_ConcatTransforms ((float (*)[4])globalpose[b].mat,
						                    (float (*)[4])bones[b].inverse.mat,
						                    (float (*)[4])skinpose[b].mat);
					}
					for (vert = 0; vert < a->numverts; vert++)
					{
						vec3_t skinned = {0,0,0};
						for (influence = 0; influence < 4; influence++)
						{
							int idx = verts[vert].idx[influence];
							float weight = verts[vert].weight[influence];
							const float *m;
							if (weight <= 0.0f || idx >= a->numbones) continue;
							m = skinpose[idx].mat;
						for (k = 0; k < 3; k++)
							skinned[k] += weight * (verts[vert].xyz[0]*m[k*4+0] + verts[vert].xyz[1]*m[k*4+1] + verts[vert].xyz[2]*m[k*4+2] + m[k*4+3]);
						}
						for (k = 0; k < 3; k++)
					{
						loadmodel->mins[k] = q_min(loadmodel->mins[k], skinned[k]);
						loadmodel->maxs[k] = q_max(loadmodel->maxs[k], skinned[k]);
					}
					dist = skinned[0]*skinned[0] + skinned[1]*skinned[1];
					if (yawradius < dist) yawradius = dist;
					dist += skinned[2]*skinned[2];
					if (radius < dist) radius = dist;
				}
				}
				break;
			}
			case PV_IQM:
				//process verts
				for (i=0 ; i<a->nummorphposes; i++)
				{
					const iqmvert_t *pv = (const iqmvert_t *)((byte*)a+a->vertexes) + i*a->numverts;
					for (j=0; j<a->numverts; j++)
					{
						for (k=0; k<3;k++)
							v[k] = pv[j].xyz[k];

						for (k=0; k<3;k++)
						{
							loadmodel->mins[k] = q_min(loadmodel->mins[k], v[k]);
							loadmodel->maxs[k] = q_max(loadmodel->maxs[k], v[k]);
						}
						dist = v[0] * v[0] + v[1] * v[1];
						if (yawradius < dist)
							yawradius = dist;
						dist += v[2] * v[2];
						if (radius < dist)
							radius = dist;
					}
				}
				break;
			}
		}

		if (!a->nextsurface)
			break;
		a = (aliashdr_t*)((byte*)a + a->nextsurface);
	}

	//dodgy model that lacks any frames or verts
	for (i=0; i<3;i++)
	{
		if (loadmodel->mins[i] > loadmodel->maxs[i])
		{	//set sizes to 0 if its invalid.
			loadmodel->mins[i] = 0;
			loadmodel->maxs[i] = 0;
		}
	}

	//rbounds will be used when entity has nonzero pitch or roll
	radius = sqrt(radius);
	loadmodel->rmins[0] = loadmodel->rmins[1] = loadmodel->rmins[2] = -radius;
	loadmodel->rmaxs[0] = loadmodel->rmaxs[1] = loadmodel->rmaxs[2] = radius;

	//ybounds will be used when entity has nonzero yaw
	yawradius = sqrt(yawradius);
	loadmodel->ymins[0] = loadmodel->ymins[1] = -yawradius;
	loadmodel->ymaxs[0] = loadmodel->ymaxs[1] = yawradius;
	loadmodel->ymins[2] = loadmodel->mins[2];
	loadmodel->ymaxs[2] = loadmodel->maxs[2];
}

qboolean // woods #obmodelslist remove static
nameInList(const char *list, const char *name)
{
	const char *s;
	char tmp[MAX_QPATH];
	int i;

	s = list;

	while (*s)
	{
		// make a copy until the next comma or end of string
		i = 0;
		while (*s && *s != ',')
		{
			if (i < MAX_QPATH - 1)
				tmp[i++] = *s;
			s++;
		}
		tmp[i] = '\0';
		//compare it to the model name
		if (!strcmp(name, tmp))
		{
			return true;
		}
		//search forwards to the next comma or end of string
		while (*s && *s == ',')
			s++;
	}
	return false;
}

/*
=================
Mod_SetExtraFlags -- johnfitz -- set up extra flags that aren't in the mdl
=================
*/
void Mod_SetExtraFlags (qmodel_t *mod)
{
	extern cvar_t r_nolerp_list, r_noshadow_list;

	if (!mod)
		return;

	mod->flags &= (0xFF | MF_HOLEY | MOD_HDRLIGHTING); //only preserve first byte, plus MF_HOLEY

	if (mod->type == mod_alias)
	{
		// nolerp flag
		if (nameInList(r_nolerp_list.string, mod->name))
			mod->flags |= MOD_NOLERP;

		// noshadow flag
		if (nameInList(r_noshadow_list.string, mod->name))
			mod->flags |= MOD_NOSHADOW;

		// fullbright hack (TODO: make this a cvar list)
		if (!strcmp (mod->name, "progs/flame2.mdl") ||
			!strcmp (mod->name, "progs/flame.mdl") ||
			!strcmp (mod->name, "progs/boss.mdl"))
		{
			mod->flags |= MOD_FBRIGHTHACK;
		}
	}

	if (mod->type == mod_brush) // woods #shadow
	{
		if (nameInList(r_noshadow_list.string, mod->name))
			mod->flags |= MOD_NOSHADOW;
	}

#ifdef PSET_SCRIPT
	PScript_UpdateModelEffects(mod);
#endif
}

/*
=================
Mod_LoadAliasModel
=================
*/
static void Mod_LoadAliasModel (qmodel_t *mod, void *buffer, int pvtype, qboolean is_kmd)
{
	int					i, j;
	mdl_t				*pinmodel;
	stvert_t			*pinstverts;
	dtriangle_t			*pintriangles;
	int					version, numframes, disk_numframes;
	int					size;
	daliasframetype_t	*pframetype;
	daliasskintype_t	*pskintype;
	int					start, end, total;

	start = Hunk_LowMark ();
	mod_kmd_aligned_base = NULL;
	mod_kmd_aligned_offset = mod_kmd_aligned_length = 0;

	pinmodel = (mdl_t *)buffer;
	mod_base = (byte *)buffer; //johnfitz

	version = LittleLong (pinmodel->version);
	if ((is_kmd && version != 3) || (!is_kmd && version != ALIAS_VERSION))
		Sys_Error ("%s has wrong version number (%i)", mod->name, version);

//
// allocate space for a working header, plus all the data except the frames,
// skin and group info
//
	size	= sizeof(aliashdr_t) +
		 (LittleLong (pinmodel->numframes) - 1) * sizeof (pheader->frames[0]);
	pheader = (aliashdr_t *) Hunk_AllocName (size, loadname);

	mod->flags = LittleLong (pinmodel->flags);

//
// endian-adjust and copy the data, starting with the alias model header
//
	pheader->boundingradius = LittleFloat (pinmodel->boundingradius);
	pheader->numskins = LittleLong (pinmodel->numskins);
	pheader->skinwidth = LittleLong (pinmodel->skinwidth);
	pheader->skinheight = LittleLong (pinmodel->skinheight);

	if (pheader->skinheight > MAX_LBM_HEIGHT)
		Con_DWarning ("model %s has a skin taller than %d\n", mod->name,
				   MAX_LBM_HEIGHT);	//Spike -- this was always a bogus error in gl renderers. its width*height that really matters.

	pheader->numverts = LittleLong (pinmodel->numverts);

	if (pheader->numverts <= 0)
		Sys_Error ("model %s has no vertices", mod->name);
	if (pheader->numverts > MAXALIASVERTS)
	{	//Spike -- made this more tollerant. its still an error of course.
		Con_Warning("model %s has too many vertices (%i > %i)\n", mod->name, pheader->numverts, MAXALIASVERTS);
		mod->type = mod_ext_invalid;
		return;
	}
	if (pheader->numverts > VANILLA_MAXALIASVERTS)
		Con_DWarning("model %s exceeds standard vertex limit (%i > %i)\n", mod->name, pheader->numverts, VANILLA_MAXALIASVERTS);

	pheader->numtris = LittleLong (pinmodel->numtris);

	if (pheader->numtris <= 0)
		Sys_Error ("model %s has no triangles", mod->name);
	if (pheader->numtris > max_triangles)
	{
		mtriangle_t *n = malloc(sizeof(*triangles) * pheader->numtris);
		if (n)
		{
			free(triangles);
			triangles = n;
			max_triangles = pheader->numtris;
		}
		else
		{
			max_triangles = 0;
			//Spike -- added this check, because I'm segfaulting out.
			Con_Warning("model %s has too many triangles (%i)\n", mod->name, pheader->numtris);
			mod->type = mod_ext_invalid;
			return;
		}
	}

	pheader->numframes = LittleLong (pinmodel->numframes);
	numframes = pheader->numframes;
	if (numframes < 1)
		Sys_Error ("Mod_LoadAliasModel: Invalid # of frames: %d", numframes);
	if (numframes > MAXALIASFRAMES)
	{
		if (is_kmd && (mod->flags & (1 << 30)))
			Sys_Error ("Mod_LoadAliasModel: Skeletal KMD has too many logical frames (%i > %i)", numframes, MAXALIASFRAMES);
		numframes = MAXALIASFRAMES;
		Con_Warning("model %s has too many frames (%i > %i)\n", mod->name, numframes, MAXALIASFRAMES);
	}
	disk_numframes = (is_kmd && (mod->flags & (1 << 30))) ? 1 : numframes;

	pheader->size = LittleFloat (pinmodel->size) * ALIAS_BASE_SIZE_RATIO;
	mod->synctype = (synctype_t) LittleLong (pinmodel->synctype);
	mod->numframes = pheader->numframes;

	for (i=0 ; i<3 ; i++)
	{
		pheader->scale[i] = LittleFloat (pinmodel->scale[i]);
		pheader->scale_origin[i] = LittleFloat (pinmodel->scale_origin[i]);
		pheader->eyeposition[i] = LittleFloat (pinmodel->eyeposition[i]);
	}

//
// load the skins
//
	pskintype = (daliasskintype_t *)&pinmodel[1];
	MDL_MARK(va("mdl: %d skin(s)", pheader->numskins));
	pskintype = (daliasskintype_t *) (is_kmd
		? Mod_LoadKMDAllSkins (pheader->numskins, pskintype, version)
		: Mod_LoadAllSkins (pheader->numskins, pskintype));
	if (is_kmd && ((uintptr_t)pskintype & 3))
	{
		size_t filelen = (size_t)COM_LastLoadFileLength ();
		size_t offset = (size_t)((byte *)pskintype - mod_base);
		byte *aligned;
		if (offset > filelen)
			Sys_Error ("Mod_LoadAliasModel: KMD skin data exceeds file size");
		aligned = (byte *)Hunk_AllocName ((int)(filelen - offset), loadname);
		memcpy (aligned, pskintype, filelen - offset);
		mod_kmd_aligned_base = aligned;
		mod_kmd_aligned_offset = offset;
		mod_kmd_aligned_length = filelen - offset;
		pskintype = (daliasskintype_t *)aligned;
	}

//
// load base s and t vertices
//
	MDL_MARK("mdl: stverts");
	pinstverts = (stvert_t *)pskintype;

	for (i=0 ; i<pheader->numverts ; i++)
	{
		stverts[i].onseam = LittleLong (pinstverts[i].onseam);	//should only be 0 or ALIAS_ONSEAM. other values (particuarly 1) is a model bug and will be treated as ALIAS_ONSEAM in this implementation.
		stverts[i].s = LittleLong (pinstverts[i].s);
		stverts[i].t = LittleLong (pinstverts[i].t);
	}

//
// load triangle lists
//
	MDL_MARK("mdl: triangles");
	pintriangles = (dtriangle_t *)&pinstverts[pheader->numverts];

	for (i=0 ; i<pheader->numtris ; i++)
	{
		triangles[i].facesfront = LittleLong (pintriangles[i].facesfront);

		for (j=0 ; j<3 ; j++)
		{
			triangles[i].vertindex[j] =
					LittleLong (pintriangles[i].vertindex[j]);
		}
	}

//
// load the frames
//
	posenum = 0;
	MDL_MARK(va("mdl: %d frame(s)", numframes));
	pframetype = (daliasframetype_t *)&pintriangles[pheader->numtris];

	for (i=0 ; i<disk_numframes ; i++)
	{
		aliasframetype_t	frametype;
		void *frame_data = (byte *)pframetype + sizeof(pframetype->type);
		if (is_kmd)
		{
			int rawtype;
			memcpy (&rawtype, pframetype, sizeof(rawtype));
			frametype = (aliasframetype_t)LittleLong (rawtype);
		}
		else
			frametype = (aliasframetype_t)LittleLong (pframetype->type);
		if (frametype == ALIAS_SINGLE)
			pframetype = (daliasframetype_t *)Mod_LoadAliasFrame (frame_data, &pheader->frames[i], pvtype, is_kmd);
		else
			pframetype = (daliasframetype_t *)Mod_LoadAliasGroup (frame_data, &pheader->frames[i], pvtype, is_kmd);
	}

	pheader->nummorphposes = posenum;
	pheader->poseverttype = is_kmd ? PV_KMD_FLOAT : pvtype;	//it would be safe to always store PV_QUAKE1 here if you wanted to drop the low-order data.
	if (is_kmd && (mod->flags & (1 << 30)))
	{
		Mod_LoadKMDSkeleton ((byte *)pframetype);
		if (pheader->poseverttype != PV_KMD_SKELETAL)
			Sys_Error ("Mod_LoadAliasModel: Skeletal KMD is missing its SKL5+ extension");
	}

	mod->type = mod_alias;

	MDL_MARK("mdl: bounds");
	Mod_CalcAliasBounds (pheader); //johnfitz

	//Spike: for setmodel compat with vanilla
	mod->clipmins[0] = mod->clipmins[1] = mod->clipmins[2] = -16;
	mod->clipmaxs[0] = mod->clipmaxs[1] = mod->clipmaxs[2] = 16;

	//
	// build the draw lists
	//
	MDL_MARK("mdl: display lists");
	GL_MakeAliasModelDisplayLists (mod, pheader);
	MDL_MARK("mdl: vertex buffer");
	GLMesh_LoadVertexBuffer (mod, pheader);
	MDL_MARK("mdl: to cache");

//
// move the complete, relocatable alias model to the cache
//
	end = Hunk_LowMark ();
	total = end - start;

	Cache_Alloc (&mod->cache, total, loadname);
	if (!mod->cache.data)
	{	/* Silent until now: the model stayed 'mod_alias' with no extradata,
		 * and the first thing that drew it dereferenced NULL.  On the PSP the
		 * cache lives in the same 33 MB zone, so this is a real possibility. */
		Con_Warning("Mod_LoadAliasModel: no cache memory for %s (%i bytes)\n",
		            mod->name, total);
		MDL_MARK("mdl: CACHE FULL");
		return;
	}
	memcpy (mod->cache.data, pheader, total);

	Hunk_FreeToLowMark (start);
}

//=============================================================================

/*
=================
Mod_LoadSpriteFrame
=================
*/
static void *Mod_LoadSpriteFrame (void * pin, mspriteframe_t **ppframe, int framenum, enum srcformat fmt)
{
	dspriteframe_t		*pinframe;
	mspriteframe_t		*pspriteframe;
	int					width, height, size, origin[2];
	char				name[64];
	src_offset_t			offset; //johnfitz
	byte* data = NULL;
	qboolean malloced = false;
	int fwidth = 0, fheight = 0;
	enum srcformat rfmt = SRC_RGBA;
	int hunkmark;

	pinframe = (dspriteframe_t *)pin;

	width = LittleLong (pinframe->width);
	height = LittleLong (pinframe->height);
	size = width * height;
	if (fmt == SRC_RGBA)
		size *= 4;

	pspriteframe = (mspriteframe_t *) Hunk_AllocName (sizeof (mspriteframe_t),loadname);
	*ppframe = pspriteframe;

	pspriteframe->width = width;
	pspriteframe->height = height;
	origin[0] = LittleLong (pinframe->origin[0]);
	origin[1] = LittleLong (pinframe->origin[1]);

	pspriteframe->up = origin[1];
	pspriteframe->down = origin[1] - height;
	pspriteframe->left = origin[0];
	pspriteframe->right = width + origin[0];

	//johnfitz -- image might be padded
	pspriteframe->smax = (float)width/(float)TexMgr_PadConditional(width);
	pspriteframe->tmax = (float)height/(float)TexMgr_PadConditional(height);
	//johnfitz

	if (gl_load24bit.value) // woods #extsprites
	{
		hunkmark = Hunk_LowMark();
		q_snprintf(name, sizeof(name), "%s_%i", loadmodel->name, framenum);
		data = Image_LoadImage(name, &fwidth, &fheight, &rfmt, &malloced);

		if (data)
		{
			pspriteframe->gltexture =
				TexMgr_LoadImage(loadmodel, name, fwidth, fheight, rfmt,
					data, name, 0, TEXPREF_PAD | TEXPREF_NOPICMIP | TEXPREF_LINEAR | TEXPREF_ALPHA);

			if (malloced)
				free(data);
			Hunk_FreeToLowMark(hunkmark);

			return (void*)((byte*)pinframe + sizeof(dspriteframe_t) + size);
		}
	}

	q_snprintf (name, sizeof(name), "%s:frame%i", loadmodel->name, framenum);
	offset = (src_offset_t)(pinframe+1) - (src_offset_t)mod_base; //johnfitz
	pspriteframe->gltexture =
		TexMgr_LoadImage (loadmodel, name, width, height, fmt,
				  (byte *)(pinframe + 1), loadmodel->name, offset,
				  TEXPREF_PAD | TEXPREF_ALPHA | TEXPREF_NOPICMIP); //johnfitz -- TexMgr

	return (void *)((byte *)pinframe + sizeof (dspriteframe_t) + size);
}


/*
=================
Mod_LoadSpriteGroup
=================
*/
static void *Mod_LoadSpriteGroup (void * pin, mspriteframe_t **ppframe, int framenum, enum srcformat fmt)
{
	dspritegroup_t		*pingroup;
	mspritegroup_t		*pspritegroup;
	int					i, numframes;
	dspriteinterval_t	*pin_intervals;
	float				*poutintervals;
	void				*ptemp;
	float				prevtime;

	pingroup = (dspritegroup_t *)pin;

	numframes = LittleLong (pingroup->numframes);

	pspritegroup = (mspritegroup_t *) Hunk_AllocName (sizeof (mspritegroup_t) +
				(numframes - 1) * sizeof (pspritegroup->frames[0]), loadname);

	pspritegroup->numframes = numframes;

	*ppframe = (mspriteframe_t *)pspritegroup;

	pin_intervals = (dspriteinterval_t *)(pingroup + 1);

	poutintervals = (float *) Hunk_AllocName (numframes * sizeof (float), loadname);

	pspritegroup->intervals = poutintervals;

	for (i=0,prevtime=0 ; i<numframes ; i++)
	{
		*poutintervals = LittleFloat (pin_intervals->interval);
		if (*poutintervals <= 0.0)
			Sys_Error ("Mod_LoadSpriteGroup: interval<=0");
		//Spike -- we need to accumulate the previous time too, so we get actual timestamps, otherwise spritegroups won't animate (vanilla bug).
		prevtime = *poutintervals = prevtime+*poutintervals;

		poutintervals++;
		pin_intervals++;
	}

	ptemp = (void *)pin_intervals;

	for (i=0 ; i<numframes ; i++)
	{
		ptemp = Mod_LoadSpriteFrame (ptemp, &pspritegroup->frames[i], framenum * 100 + i, fmt);
	}

	return ptemp;
}


/*
=================
Mod_LoadSpriteModel
=================
*/
static void Mod_LoadSpriteModel (qmodel_t *mod, void *buffer)
{
	int					i;
	int					version;
	dsprite_t			*pin;
	msprite_t			*psprite;
	int					numframes;
	int					size;
	dspriteframetype_t	*pframetype;
	enum srcformat fmt = SRC_INDEXED;

	pin = (dsprite_t *)buffer;
	mod_base = (byte *)buffer; //johnfitz

	version = LittleLong (pin->version);
	if (version == 32)
		fmt = SRC_RGBA;	//Spike -- spr32 is identical to regular sprites, but uses rgba instead of indexed values. should probably also blend these sprites instead of alphatest, but meh.
	else if (version != SPRITE_VERSION)
	{
		//Spike -- made this more tolerant. its still an error, it just won't crash us out
		Con_Printf(	"%s has wrong version number "
					"(%i should be %i)\n", mod->name, version, SPRITE_VERSION);
					mod->type = mod_ext_invalid;
		return;
	}

	numframes = LittleLong (pin->numframes);

	size = sizeof (msprite_t) + (numframes - 1) * sizeof (psprite->frames);

	psprite = (msprite_t *) Hunk_AllocName (size, loadname);

	mod->cache.data = psprite;

	psprite->type = LittleLong (pin->type);
	psprite->maxwidth = LittleLong (pin->width);
	psprite->maxheight = LittleLong (pin->height);
	psprite->beamlength = LittleFloat (pin->beamlength);
	mod->synctype = (synctype_t) LittleLong (pin->synctype);
	psprite->numframes = numframes;

	mod->mins[0] = mod->mins[1] = -psprite->maxwidth/2;
	mod->maxs[0] = mod->maxs[1] = psprite->maxwidth/2;
	mod->mins[2] = -psprite->maxheight/2;
	mod->maxs[2] = psprite->maxheight/2;
	VectorCopy(mod->mins, mod->clipmins);
	VectorCopy(mod->maxs, mod->clipmaxs);

//
// load the frames
//
	if (numframes < 1)
		Sys_Error ("Mod_LoadSpriteModel: Invalid # of frames: %d", numframes);

	mod->numframes = numframes;

	pframetype = (dspriteframetype_t *)(pin + 1);

	for (i=0 ; i<numframes ; i++)
	{
		spriteframetype_t	frametype;

		frametype = (spriteframetype_t) LittleLong (pframetype->type);
		psprite->frames[i].type = frametype;

		if (frametype == SPR_SINGLE)
		{
			pframetype = (dspriteframetype_t *)
					Mod_LoadSpriteFrame (pframetype + 1, &psprite->frames[i].frameptr, i, fmt);
		}
		else
		{
			pframetype = (dspriteframetype_t *)
					Mod_LoadSpriteGroup (pframetype + 1, &psprite->frames[i].frameptr, i, fmt);
		}
	}

	mod->type = mod_sprite;
}

//=============================================================================

/*
================
Mod_Print
================
*/
static void Mod_Print (void)
{
	int		i;
	qmodel_t	*mod;

	Con_SafePrintf ("Cached models:\n"); //johnfitz -- safeprint instead of print
	for (i=0, mod=mod_known ; i < mod_numknown ; i++, mod++)
	{
		Con_SafePrintf ("%8p : %s\n", mod->cache.data, mod->name); //johnfitz -- safeprint instead of print
	}
	Con_Printf ("%i models\n",mod_numknown); //johnfitz -- print the total too
}

