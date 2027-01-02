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

//r_alias.c -- alias model rendering

#include "quakedef.h"

/* Same breadcrumbs as the renderer, sharing its first-three-frames counter
 * (psp_render_frames in gl_rmain.c).  An alias model is drawn in stages and a
 * fault in any of them looks identical from the outside. */
#if defined(PLATFORM_PSP) || defined(__psp__)
extern void psp_trace_mark (const char *step);
extern int psp_render_frames;
#define ALIAS_MARK(x)	do { if (psp_render_frames < 3) psp_trace_mark(x); } while (0)
#else
#define ALIAS_MARK(x)	do { } while (0)
#endif

extern cvar_t r_drawflat, gl_overbright_models, gl_fullbrights, r_lerpmodels, r_lerpmove; //johnfitz
extern cvar_t scr_fov, cl_gun_fovscale, cl_gun_x, cl_gun_y, cl_gun_z;
extern cvar_t r_coloredpowerupglow; // woods
extern cvar_t r_model_light_desat; // woods - #desat
extern cvar_t r_model_light_desat_list; // woods - #desat
extern cvar_t r_outline; // woods #obmodelslist #routline
extern cvar_t r_nooutline_list; // woods #routline
extern cvar_t r_bumpmapping, r_bumpmapping_strength, r_bumpmapping_debug;

extern qboolean nameInList(const char* list, const char* name); // woods #desat #routline
extern qboolean TP_IsPlayerVisible(vec3_t origin); // woods #routline
extern qboolean IsOneVsOneMatch(void); // woods #routline
void Matrix3x4_RM_Transform4(const float* matrix, const float* vector, float* product); // woods #routline

cvar_t	gl_lightning_alpha = {"gl_lightning_alpha","1"}; // woods #lightalpha

#define NUMVERTEXNORMALS	162

float	r_avertexnormals[NUMVERTEXNORMALS][3] =
{
#include "anorms.h"
};

extern vec3_t	lightcolor; //johnfitz -- replaces "float shadelight" for lit support

// precalculated dot products for quantized angles
#define SHADEDOT_QUANT 16
float	r_avertexnormal_dots[SHADEDOT_QUANT][256] =
{
#include "anorm_dots.h"
};

extern	vec3_t			lightspot;

float	*shadedots = r_avertexnormal_dots[0];
vec3_t	shadevector;

float	entalpha; //johnfitz

qboolean	overbright; //johnfitz

qboolean shading = true; //johnfitz -- if false, disable vertex shading for various reasons (fullbright, r_lightmap, showtris, etc)

//johnfitz -- struct for passing lerp information to drawing functions
typedef struct {
	short pose1;
	short pose2;
	float blend;
	vec3_t origin;
	vec3_t angles;
	bonepose_t *bonestate;
} lerpdata_t;
//johnfitz

enum
{
	ALIAS_GLSL_BASIC,
	ALIAS_GLSL_SKELETAL,
	ALIAS_GLSL_MODES
};
typedef struct
{
	int maxbones;

	GLuint program;

	// uniforms used in vert shader
	GLuint bonesLoc;
	GLuint blendLoc;
	GLuint shadevectorLoc;
	GLuint lightColorLoc;

	// uniforms used in frag shader
	GLuint texLoc;
	GLuint normalMapLoc;
	GLuint useNormalMapLoc;
	GLuint bumpStrengthLoc;
	GLuint bumpDebugModeLoc;
	GLuint lowerTexLoc;
	GLuint upperTexLoc;
	GLuint fullbrightTexLoc;
	GLuint chromeTexLoc;
	GLuint chromeMaskLoc;
	GLuint chromeViewAnglesLoc;
	GLuint chromeIsViewModelLoc;
	GLuint reflectionTexLoc;
	GLuint reflectionEnvTexLoc;
	GLuint useReflectionLoc;
	GLuint useChromeLoc;
	GLuint useFullbrightTexLoc;
	GLuint useOverbrightLoc;
	GLuint useAlphaTestLoc;
	GLuint colorTintLoc;
	GLuint outlineWidthLoc; // woods #routline
	GLuint isOutlinePassLoc; // woods #routline
	GLuint outlineColorLoc; // woods #routline
	GLuint shellTexLoc; // woods #powershell
	GLuint useShellTexLoc; // woods #powershell
	GLuint clTimeLoc; // woods #powershell
	GLuint shellColorLoc; // woods #powershell
	GLuint shellAlphaLoc; // woods #powershell
	GLuint shellModeLoc; // woods #powershell
	GLuint shellTimeLoc; // woods #powershell
	GLuint shellWaveParamsLoc; // woods #powershell
} aliasglsl_t;
static aliasglsl_t r_alias_glsl[ALIAS_GLSL_MODES];
static qboolean r_alias_chrome_warning_printed;

#define pose1VertexAttrIndex 0
#define pose1NormalAttrIndex 1
#define pose2VertexAttrIndex 2
#define pose2NormalAttrIndex 3
#define texCoordsAttrIndex 4
#define vertColoursAttrIndex 5

#define boneWeightAttrIndex pose2VertexAttrIndex
#define boneIndexAttrIndex pose2NormalAttrIndex

/*
=============
GLARB_GetXYZOffset

Returns the offset of the first vertex's meshxyz_t.xyz in the vbo for the given
model and pose.
=============
*/
static void *GLARB_GetXYZOffset_MDL (aliashdr_t *hdr, int pose)
{
	const size_t xyzoffs = offsetof (meshxyz_mdl_t, xyz);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_mdl_t)) + xyzoffs);
}
static void *GLARB_GetXYZOffset_MDLQF (aliashdr_t *hdr, int pose)
{
	const size_t xyzoffs = offsetof (meshxyz_mdl16_t, xyz);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_mdl16_t)) + xyzoffs);
}
static void *GLARB_GetXYZOffset_MD3 (aliashdr_t *hdr, int pose)
{
	const size_t xyzoffs = offsetof (meshxyz_md3_t, xyz);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_md3_t)) + xyzoffs);
}

/*
=============
GLARB_GetNormalOffset

Returns the offset of the first vertex's meshxyz_t.normal in the vbo for the
given model and pose.
=============
*/
static void *GLARB_GetNormalOffset_MDL (aliashdr_t *hdr, int pose)
{
	const size_t normaloffs = offsetof (meshxyz_mdl_t, normal);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_mdl_t)) + normaloffs);
}
static void *GLARB_GetNormalOffset_MDLQF (aliashdr_t *hdr, int pose)
{
	const size_t normaloffs = offsetof (meshxyz_mdl16_t, normal);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_mdl16_t)) + normaloffs);
}
static void *GLARB_GetNormalOffset_MD3 (aliashdr_t *hdr, int pose)
{
	const size_t normaloffs = offsetof (meshxyz_md3_t, normal);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_md3_t)) + normaloffs);
}
static void *GLARB_GetXYZOffset_KMD (aliashdr_t *hdr, int pose)
{
	const size_t xyzoffs = offsetof (meshxyz_kmd_t, xyz);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_kmd_t)) + xyzoffs);
}
static void *GLARB_GetNormalOffset_KMD (aliashdr_t *hdr, int pose)
{
	const size_t normaloffs = offsetof (meshxyz_kmd_t, normal);
	return currententity->model->meshvboptr+(hdr->vbovertofs + (hdr->numverts_vbo * pose * sizeof (meshxyz_kmd_t)) + normaloffs);
}

/*
=============
GLAlias_CreateShaders
=============
*/
void GLAlias_CreateShaders (void)
{
	int i;
	aliasglsl_t *glsl;
	char processedVertSource[8192], *defines;
	const glsl_attrib_binding_t bindings[] = {
		{ "TexCoords", texCoordsAttrIndex },
		{ "Pose1Vert", pose1VertexAttrIndex },
		{ "Pose1Normal", pose1NormalAttrIndex },
		{ "Pose2Vert", pose2VertexAttrIndex },
		{ "Pose2Normal", pose2NormalAttrIndex },
		{ "VertColours", vertColoursAttrIndex }
	};

	const GLchar *vertSource = \
		"#version 110\n"
		"%s"
		"\n"
		"uniform float ClTime;\n" // woods #powershell
		"varying vec2 ShellCoord;\n" // woods #powershell
		"varying vec2 ShellCoord2;\n" // woods #powershell
		"varying vec3 ChromeViewPos;\n"
		"varying vec3 ChromeViewNormal;\n"
		"varying vec3 BumpPosition;\n"
		"varying vec3 BumpNormal;\n"
		"\n"
		"uniform int shellMode;\n"      // 0=normal, 1=outline, 2=shell
		"uniform float shellTime;\n"    // Time for animation
		"uniform vec4 shellWaveParams;\n" // x=amplitude, y=frequency, z=phase, w=unused
		"\n"
		"uniform vec3 ShadeVector;\n"
		"uniform vec4 LightColor;\n"
		"uniform float outlineWidth; // Amount to expand vertices\n" // woods #routline
		"uniform int isOutlinePass; // Indicates if this is the outline pass\n" // woods #routline
		"attribute vec4 TexCoords; // only xy are used \n"
		"attribute vec4 Pose1Vert;\n"
		"attribute vec3 Pose1Normal;\n"
		"#ifdef SKELETAL\n"
		"#define BoneWeight Pose2Vert\n"
		"#define BoneIndex Pose2Normal\n"
		"attribute vec4 BoneWeight;\n"
		"attribute vec4 BoneIndex;\n"
		"attribute vec4 VertColours;\n"
		"uniform vec4 BoneTable[MAXBONES*3];\n" //fixme: should probably try to use a UBO or SSBO.
		"#else\n"
		"uniform float Blend;\n"
		"attribute vec4 Pose2Vert;\n"
		"attribute vec3 Pose2Normal;\n"
		"#endif\n"
		"\n"
		"varying float FogFragCoord;\n"
		"\n"
		"float r_avertexnormal_dot(vec3 vertexnormal) // from MH \n"
		"{\n"
		"        float dot = dot(vertexnormal, ShadeVector);\n"
		"        // wtf - this reproduces anorm_dots within as reasonable a degree of tolerance as the >= 0 case\n"
		"        if (dot < 0.0)\n"
		"            return 1.0 + dot * (13.0 / 44.0);\n"
		"        else\n"
		"            return 1.0 + dot;\n"
		"}\n"
		"void main()\n"
		"{\n"
		"	gl_TexCoord[0] = TexCoords;\n"
		"\n"
		"	vec4 lerpedVert;\n" // woods #routline
		"	vec3 lerpedNormal;\n" // woods #routline
		"\n"
		"\n" // woods #powershell
		"	float s = TexCoords.x + sin(0.4 * (ClTime + TexCoords.y));\n"
		"	s *= -140.0 * (0.5 / 64.0);\n"
		"	float t = TexCoords.y + sin(0.4 * (ClTime + TexCoords.x));\n"
		"	t *= -140.0 * (0.5 / 64.0);\n"
		"	ShellCoord = vec2(s, t);\n"
		"\n"
		"	float s2 = TexCoords.x + sin(0.4 * (-ClTime + TexCoords.y));\n"
		"	s2 *= -140.0 * (0.5 / 64.0);\n"
		"	float t2 = TexCoords.y + sin(0.4 * (-ClTime + TexCoords.x));\n"
		"	t2 *= -140.0 * (0.5 / 64.0);\n"
		"	ShellCoord2 = vec2(s2, t2);\n"
		"\n"
		"#ifdef SKELETAL\n"
		"	mat4 wmat;"
		"	wmat[0]  = BoneTable[0+3*int(BoneIndex.x)] * BoneWeight.x;"
		"	wmat[0] += BoneTable[0+3*int(BoneIndex.y)] * BoneWeight.y;"
		"	wmat[0] += BoneTable[0+3*int(BoneIndex.z)] * BoneWeight.z;"
		"	wmat[0] += BoneTable[0+3*int(BoneIndex.w)] * BoneWeight.w;"
		"	wmat[1]  = BoneTable[1+3*int(BoneIndex.x)] * BoneWeight.x;"
		"	wmat[1] += BoneTable[1+3*int(BoneIndex.y)] * BoneWeight.y;"
		"	wmat[1] += BoneTable[1+3*int(BoneIndex.z)] * BoneWeight.z;"
		"	wmat[1] += BoneTable[1+3*int(BoneIndex.w)] * BoneWeight.w;"
		"	wmat[2]  = BoneTable[2+3*int(BoneIndex.x)] * BoneWeight.x;"
		"	wmat[2] += BoneTable[2+3*int(BoneIndex.y)] * BoneWeight.y;"
		"	wmat[2] += BoneTable[2+3*int(BoneIndex.z)] * BoneWeight.z;"
		"	wmat[2] += BoneTable[2+3*int(BoneIndex.w)] * BoneWeight.w;"
		"	wmat[3] = vec4(0.0,0.0,0.0,1.0);\n"
		"	float dot1 = r_avertexnormal_dot(normalize((vec4(Pose1Normal.xyz, 0.0) * wmat).xyz));\n"
		"\n"
		"	// Transform the vertex position\n" // woods #routline
		"	vec4 basePos = (vec4(Pose1Vert.xyz, 1.0) * wmat);\n"
		"	vec3 transformedNormal = normalize((vec4(Pose1Normal.xyz, 0.0) * wmat).xyz);\n"
		"   lerpedNormal = transformedNormal; // initialise for later use\n"
		"\n"
		"	float outlineScale = 1.0;\n"
		"	if (isOutlinePass == 1 && outlineWidth > 0.0)\n"
		"	{\n"
		"		// Add the scaled normal for outline\n"
		"		lerpedVert = basePos + vec4(transformedNormal * outlineWidth * outlineScale, 0.0);\n"
		"	}\n"
		"	else\n"
		"	{\n"
		"		lerpedVert = basePos;\n"
		"	}\n"
		"\n"
		"#else\n"
		"	// Vertex position interpolation\n" // woods #routline
		"	lerpedVert = mix(vec4(Pose1Vert.xyz, 1.0), vec4(Pose2Vert.xyz, 1.0), Blend);\n"
		"	float dot1 = mix(r_avertexnormal_dot(Pose1Normal), r_avertexnormal_dot(Pose2Normal), Blend);\n"
		"\n"
		" 	// Normal interpolation\n" // woods #routline
		"	lerpedNormal = mix(Pose1Normal, Pose2Normal, Blend);\n"
		"	lerpedNormal = normalize(lerpedNormal);\n"
		"\n"
		"	// Apply outline expansion if in the outline pass\n" // woods #routline
		"	if (isOutlinePass == 1 && outlineWidth > 0.0)\n"
		"	{\n"
		"		lerpedVert.xyz += lerpedNormal * outlineWidth;\n"
		"	}\n"
		"\n"
		"#endif\n"
		"	if (shellMode == 2)\n" // woods #powershell
		"		{\n"
		"		// Start with the original vertex position\n"
		"		vec3 finalPos = lerpedVert.xyz;\n"
		"		// Get a properly normalized normal vector\n"
		"		vec3 normalDir = normalize(lerpedNormal);\n"
		"		// Add scaled offset along the normal direction using outlineWidth\n"
		"		finalPos += normalDir * outlineWidth;\n"
		"		// Add a wave effect along the normal direction\n"
		"		float wave = sin(shellTime * shellWaveParams.y + dot(lerpedVert.xyz, vec3(0.1, 0.1, 0.1)));\n"
		"		finalPos += normalDir * wave * shellWaveParams.x;\n"
		"		lerpedVert = vec4(finalPos, 1.0);\n"
		"	}\n"
		"\tvec4 chromeViewVert = gl_ModelViewMatrix * lerpedVert;\n"
		"\tChromeViewPos = chromeViewVert.xyz;\n"
		"\tChromeViewNormal = normalize(gl_NormalMatrix * lerpedNormal);\n"
		"\tBumpPosition = lerpedVert.xyz;\n"
		"\tBumpNormal = normalize(lerpedNormal);\n"
		"	gl_Position = gl_ModelViewProjectionMatrix * lerpedVert;\n"
		"	FogFragCoord = gl_Position.w;\n"
		"	gl_FrontColor = LightColor * vec4(vec3(dot1), 1.0);\n"
		"#ifdef SKELETAL\n"
		"	gl_FrontColor *= VertColours;\n"	//this is basically only useful for vertex alphas.
		"#endif\n"
		"}\n";

		const GLchar *fragSource = \
			"#version 110\n"
			"\n"
			"uniform sampler2D Tex;\n"
			"uniform sampler2D NormalMap;\n"
			"uniform vec3 ShadeVector;\n"
			"uniform bool UseNormalMap;\n"
			"uniform float BumpStrength;\n"
			"uniform int BumpDebugMode;\n"
			"uniform sampler2D LowerTex;\n"	//team colour
			"uniform sampler2D UpperTex;\n"	//personal colour
			"uniform sampler2D FullbrightTex;\n"
			"uniform sampler2D ChromeTex;\n"
			"uniform sampler2D ChromeMaskTex;\n"
			"uniform bool UseChrome;\n"
			"uniform sampler2D ReflectionTex;\n"
			"uniform sampler2D ReflectionEnvTex;\n"
			"uniform bool UseReflection;\n"
			"uniform vec2 ChromeViewAngles;\n"
			"uniform bool ChromeIsViewModel;\n"
			"varying vec3 ChromeViewPos;\n"
			"varying vec3 ChromeViewNormal;\n"
			"varying vec3 BumpPosition;\n"
			"varying vec3 BumpNormal;\n"
			"\n"
			"uniform sampler2D ShellTex;\n" // woods #powershell
			"uniform bool UseShellTex;\n" // woods #powershell
			"uniform vec3 ShellColor;\n" // woods #powershell
			"uniform float ShellAlpha;\n" // woods #powershell
			"uniform float shellTime;\n" // woods #powershell
			"\n"
			"uniform bool UseFullbrightTex;\n"
			"uniform bool UseOverbright;\n"
			"uniform bool UseAlphaTest;\n"
			"uniform vec4 ColourTint[3];\n"	//base+bot+top+fb
			"uniform int isOutlinePass;      // Indicates if this is the outline pass\n" // woods #routline
			"uniform vec4 outlineColor;       // Color to use for the outline\n" // woods #routline
			"\n"
			"varying vec2 ShellCoord;\n" // woods #powershell
			"varying vec2 ShellCoord2;\n" // woods #powershell
			"\n"
			"varying float FogFragCoord;\n"
			"\n"
			"void main()\n"
			"{\n"
			"if (isOutlinePass == 1)\n"
			"    {\n"
			"        // Render the outline with a solid color\n"
			"        gl_FragColor = outlineColor;\n"
			"        return;\n"
			"    }\n"
			"    else if (isOutlinePass == 2)\n" // woods #powershell
			"	{\n"
			"        // Create a complex shell effect with animated patterns\n"
			"        float pattern = sin(gl_TexCoord[0].x * 10.0 + shellTime) * \n"
			"                       sin(gl_TexCoord[0].y * 10.0 + shellTime) * 0.25 + 0.75;\n"
			"        gl_FragColor = vec4(outlineColor.rgb * pattern, outlineColor.a);\n"
			"        return;\n"
			"    }\n"
			"\n"
			"	vec4 result = texture2D(Tex, gl_TexCoord[0].xy);\n"	//base
			"if (UseNormalMap)\n"
			"{\n"
			"    vec4 normalSample = texture2D(NormalMap, gl_TexCoord[0].xy);\n"
			"    vec3 tangentNormal = normalize(normalSample.xyz * 2.0 - 1.0);\n"
			"    tangentNormal.xy *= BumpStrength;\n"
			"    tangentNormal = normalize(tangentNormal);\n"
			"    vec3 N = normalize(BumpNormal);\n"
			"    vec3 dp1 = dFdx(BumpPosition);\n"
			"    vec3 dp2 = dFdy(BumpPosition);\n"
			"    vec2 duv1 = dFdx(gl_TexCoord[0].xy);\n"
			"    vec2 duv2 = dFdy(gl_TexCoord[0].xy);\n"
			"    vec3 T = normalize(dp1 * duv2.y - dp2 * duv1.y);\n"
			"    T = normalize(T - N * dot(N, T));\n"
			"    float handedness = sign(dot(cross(dp1, dp2), N) * (duv1.x * duv2.y - duv1.y * duv2.x));\n"
			"    vec3 B = normalize(cross(N, T)) * handedness;\n"
			"    vec3 mappedNormal = normalize(T * tangentNormal.x + B * tangentNormal.y + N * tangentNormal.z);\n"
			"    if (BumpDebugMode == 1) { gl_FragColor = vec4(normalSample.rgb, result.a); return; }\n"
			"    if (BumpDebugMode == 2) { gl_FragColor = vec4(mappedNormal * 0.5 + 0.5, result.a); return; }\n"
			"    vec3 lightDir = normalize(ShadeVector);\n"
			"    float baseDiffuse = max(dot(N, lightDir), 0.0);\n"
			"    float mappedDiffuse = max(dot(mappedNormal, lightDir), 0.0);\n"
			"    float lightInfluence = 0.25 + 0.75 * clamp(dot(gl_Color.rgb, vec3(0.299, 0.587, 0.114)), 0.0, 1.0);\n"
			"    result.rgb *= 1.0 + lightInfluence * 0.8 * (mappedDiffuse - baseDiffuse);\n"
			"}\n"
			"\n"
			"if (UseChrome)\n"
			"{\n"
			"    vec3 viewDir = normalize(-ChromeViewPos);\n"
			"    vec3 reflected = reflect(-viewDir, normalize(ChromeViewNormal));\n"
			"    vec2 chromeUV = reflected.xy * 0.5 + 0.5;\n"
			"    chromeUV.y = 1.0 - chromeUV.y;\n"
			"    if (ChromeIsViewModel) chromeUV += ChromeViewAngles / 360.0;\n"
			"    chromeUV = fract(chromeUV);\n"
			"    vec4 chrome = texture2D(ChromeTex, chromeUV);\n"
			"    float chromeMask = texture2D(ChromeMaskTex, gl_TexCoord[0].xy).r;\n"
			"    result.rgb = mix(result.rgb, chrome.rgb, chromeMask * chrome.a);\n"
			"}\n"
			"\n"
			"if (UseReflection)\n"
			"{\n"
			"    vec3 viewDir = normalize(-ChromeViewPos);\n"
			"    vec3 reflected = reflect(-viewDir, normalize(ChromeViewNormal));\n"
			"    vec2 reflectionUV = reflected.xy * 0.5 + 0.5;\n"
			"    reflectionUV.y = 1.0 - reflectionUV.y;\n"
			"    if (ChromeIsViewModel) reflectionUV += ChromeViewAngles / 360.0;\n"
			"    reflectionUV = fract(reflectionUV);\n"
			"    vec4 reflection = texture2D(ReflectionEnvTex, reflectionUV);\n"
			"    float reflectionMask = texture2D(ReflectionTex, gl_TexCoord[0].xy).r;\n"
			"    float fresnel = 0.25 + 0.75 * pow(1.0 - max(dot(normalize(ChromeViewNormal), viewDir), 0.0), 3.0);\n"
			"    result.rgb = clamp(result.rgb + reflection.rgb * reflectionMask * fresnel * 0.7, 0.0, 1.0);\n"
			"}\n"
			"\n"
			"if (UseShellTex)\n" // woods #powershell
			"{\n"
			"    vec4 shell1 = texture2D(ShellTex, ShellCoord);\n"
			"    float brightness1 = shell1.r;\n"
			"    vec3 coloredShell1 = mix(vec3(1.0), ShellColor, brightness1);\n"
			"    shell1.rgb *= coloredShell1;\n"
			"    shell1.a = brightness1 * ShellAlpha;\n"
			"\n"
			"    vec4 shell2 = texture2D(ShellTex, ShellCoord2);\n"
			"    float brightness2 = shell2.r;\n"
			"    vec3 coloredShell2 = mix(vec3(1.0), ShellColor, brightness2);\n"
			"    shell2.rgb *= coloredShell2;\n"
			"    shell2.a = brightness2 * ShellAlpha;\n"
			"\n"
			"    vec4 combinedShell = mix(shell1, shell2, 0.5);\n"
			"    result = mix(result, combinedShell * result + result * combinedShell, combinedShell.a);\n"
			"}\n"

			"\n"
			"	if (ColourTint[0].a != 0.0) result.rgb += texture2D(LowerTex, gl_TexCoord[0].xy).rgb * ColourTint[0].rgb;\n"	//team/lower/trousers
			"	if (ColourTint[1].a != 0.0) result.rgb += texture2D(UpperTex, gl_TexCoord[0].xy).rgb * ColourTint[1].rgb;\n"	//personal/upper/torso
			"	if (UseAlphaTest && (result.a < 0.666))\n"
			"		discard;\n"
			"	result *= gl_Color;\n"	//vertex lighting results (and colormod).
			"	if (UseOverbright)\n"
			"		result.rgb *= 2.0;\n"
			"	if (UseFullbrightTex)\n"
			"		result += texture2D(FullbrightTex, gl_TexCoord[0].xy) * ColourTint[2];\n" //fullbrights (with glowmod)
			"	result = clamp(result, 0.0, 1.0);\n"
			"	float fog = exp(-gl_Fog.density * gl_Fog.density * FogFragCoord * FogFragCoord);\n"
			"	fog = clamp(fog, 0.0, 1.0) * gl_Fog.color.a;\n"
			"	result.rgb = mix(gl_Fog.color.rgb, result.rgb, fog);\n"
			"	result.a *= gl_Color.a;\n" // FIXME: This will make almost transparent things cut holes though heavy fog
			"	gl_FragColor = result;\n"
			"}\n";

	if (!gl_glsl_alias_able)
		return;

	for (i = 0; i < ALIAS_GLSL_MODES; i++)
	{
		glsl = &r_alias_glsl[i];

		if (i == ALIAS_GLSL_SKELETAL)
		{
			defines = "#define SKELETAL\n#define MAXBONES 64\n";
			glsl->maxbones = 64;
		}
		else
		{
			defines = "";
			glsl->maxbones = 0;
		}
		q_snprintf(processedVertSource, sizeof(processedVertSource), vertSource, defines);

		glsl->program = GL_CreateProgram (processedVertSource, fragSource, sizeof(bindings)/sizeof(bindings[0]), bindings);

		if (glsl->program != 0)
		{
		// get uniform locations
			if (i == ALIAS_GLSL_SKELETAL)
			{
				glsl->bonesLoc = GL_GetUniformLocation (&glsl->program, "BoneTable");
				glsl->blendLoc = -1;
			}
			else
			{
				glsl->bonesLoc = -1;
				glsl->blendLoc = GL_GetUniformLocation (&glsl->program, "Blend");
			}
			glsl->shadevectorLoc = GL_GetUniformLocation (&glsl->program, "ShadeVector");
			glsl->lightColorLoc = GL_GetUniformLocation (&glsl->program, "LightColor");
			glsl->texLoc = GL_GetUniformLocation (&glsl->program, "Tex");
			glsl->normalMapLoc = GL_GetUniformLocation (&glsl->program, "NormalMap");
			glsl->useNormalMapLoc = GL_GetUniformLocation (&glsl->program, "UseNormalMap");
			glsl->bumpStrengthLoc = GL_GetUniformLocation (&glsl->program, "BumpStrength");
			glsl->bumpDebugModeLoc = GL_GetUniformLocation (&glsl->program, "BumpDebugMode");
			glsl->lowerTexLoc = GL_GetUniformLocation (&glsl->program, "LowerTex");
			glsl->upperTexLoc = GL_GetUniformLocation (&glsl->program, "UpperTex");
			glsl->fullbrightTexLoc = GL_GetUniformLocation (&glsl->program, "FullbrightTex");
			glsl->chromeTexLoc = GL_GetUniformLocation (&glsl->program, "ChromeTex");
			glsl->chromeMaskLoc = GL_GetUniformLocation (&glsl->program, "ChromeMaskTex");
			glsl->chromeViewAnglesLoc = GL_GetUniformLocation (&glsl->program, "ChromeViewAngles");
			glsl->chromeIsViewModelLoc = GL_GetUniformLocation (&glsl->program, "ChromeIsViewModel");
			glsl->reflectionTexLoc = GL_GetUniformLocation (&glsl->program, "ReflectionTex");
			glsl->reflectionEnvTexLoc = GL_GetUniformLocation (&glsl->program, "ReflectionEnvTex");
			glsl->useReflectionLoc = GL_GetUniformLocation (&glsl->program, "UseReflection");
			glsl->useChromeLoc = GL_GetUniformLocation (&glsl->program, "UseChrome");
			glsl->useFullbrightTexLoc = GL_GetUniformLocation (&glsl->program, "UseFullbrightTex");
			glsl->useOverbrightLoc = GL_GetUniformLocation (&glsl->program, "UseOverbright");
			glsl->useAlphaTestLoc = GL_GetUniformLocation (&glsl->program, "UseAlphaTest");
			glsl->colorTintLoc = GL_GetUniformLocation (&glsl->program, "ColourTint");

			glsl->outlineWidthLoc = GL_GetUniformLocation (&glsl->program, "outlineWidth"); // woods #routline
			glsl->isOutlinePassLoc = GL_GetUniformLocation (&glsl->program, "isOutlinePass"); // woods #routline
			glsl->outlineColorLoc = GL_GetUniformLocation (&glsl->program, "outlineColor"); // woods #routline

			// woods #powershell
			glsl->clTimeLoc = GL_GetUniformLocation (&glsl->program, "ClTime");
			glsl->shellTexLoc = GL_GetUniformLocation (&glsl->program, "ShellTex");
			glsl->useShellTexLoc = GL_GetUniformLocation (&glsl->program, "UseShellTex");
			glsl->shellColorLoc = GL_GetUniformLocation (&glsl->program, "ShellColor");
			glsl->shellAlphaLoc = GL_GetUniformLocation (&glsl->program, "ShellAlpha");
			glsl->shellModeLoc = GL_GetUniformLocation(&glsl->program, "shellMode");
			glsl->shellTimeLoc = GL_GetUniformLocation(&glsl->program, "shellTime");
			glsl->shellWaveParamsLoc = GL_GetUniformLocation(&glsl->program, "shellWaveParams");

			//we can do this here, its not going to change.
			GL_UseProgramFunc (glsl->program);
			GL_Uniform1iFunc (glsl->texLoc, 0);
			GL_Uniform1iFunc (glsl->fullbrightTexLoc, 1);
			GL_Uniform1iFunc (glsl->normalMapLoc, 1);
			GL_Uniform1iFunc (glsl->lowerTexLoc, 2);
			GL_Uniform1iFunc (glsl->upperTexLoc, 3);
			GL_Uniform1iFunc (glsl->chromeTexLoc, 4);
			GL_Uniform1iFunc (glsl->chromeMaskLoc, 5);
			GL_Uniform1iFunc (glsl->reflectionTexLoc, 6);
			GL_Uniform1iFunc (glsl->reflectionEnvTexLoc, 7);
			GL_Uniform1fFunc (glsl->outlineWidthLoc, 0.0f); // woods #routline
			GL_Uniform1iFunc (glsl->isOutlinePassLoc, 0); // woods #routline
			GL_Uniform1iFunc (glsl->shellTexLoc, 3);  // woods #powershell
			GL_Uniform1iFunc(glsl->shellModeLoc, 0);  // woods #powershell
			GL_Uniform1fFunc(glsl->shellTimeLoc, 0.0f);  // woods #powershell
			GL_Uniform4fFunc(glsl->shellWaveParamsLoc, 0.1f, 4.0f, 0.0f, 0.0f);  // woods #powershell
			GL_UseProgramFunc (0);
		}
	}
}

/*
=============
R_CalculateAliasModelOutlineWidth -- woods #routline
=============
*/
float R_CalculateAliasModelOutlineWidth(aliashdr_t* paliashdr, entity_t* e, lerpdata_t* lerpdata)
{
	if (r_outline.value <= 0 ||
		cl.viewent.model == e->model ||
		nameInList(r_nooutline_list.string, e->model->name))
		return 0.0f;

	float radius;
	maliasframedesc_t* frame = &paliashdr->frames[e->frame];

	// Calculate radius based on model format
	switch (paliashdr->poseverttype)
	{
	case PV_QUAKE3:  // MD3 format
	{
		// Calculate current frame offset
		int frameOffset = frame->firstpose * paliashdr->numverts;
		meshxyz_md3_t* verts = (meshxyz_md3_t*)((byte*)paliashdr + paliashdr->vertexes + (frameOffset * sizeof(meshxyz_md3_t)));

		// Find maximum vertex distance
		float maxDist = 0.0f;
		for (int i = 0; i < paliashdr->numverts; i++)
		{
			// MD3 vertices are stored as signed shorts, scaled by 1/64
			float x = (float)verts[i].xyz[0] * (1.0f / 64.0f);
			float y = (float)verts[i].xyz[1] * (1.0f / 64.0f);
			float z = (float)verts[i].xyz[2] * (1.0f / 64.0f);

			// Apply model scale (MD3 models typically use this scale)
			x *= paliashdr->scale[0];
			y *= paliashdr->scale[1];
			z *= paliashdr->scale[2];

			float dist = sqrt(x * x + y * y + z * z);
			if (dist > maxDist)
				maxDist = dist;
		}
		radius = maxDist;
		break;
	}

	case PV_KMD_SKELETAL:
	case PV_IQM:
	{
		// Check if this is an MD5 model
		const iqmvert_t* verts = (const iqmvert_t*)((byte*)paliashdr + paliashdr->vertexes);
		qboolean isMD5 = true;

		// Check if this is an MD5 model by examining weight sums
		for (int i = 0; i < paliashdr->numverts && isMD5; i++)
		{
			float weightSum = 0;
			for (int j = 0; j < 4; j++)
			{
				weightSum += verts[i].weight[j];
			}
			// MD5 weights always sum to exactly 1.0
			if (fabs(weightSum - 1.0f) > 0.001f)
			{
				isMD5 = false;
			}
		}

		if (isMD5)
			return 0.0f; // Disable outlines for MD5 models

		// For non-MD5 IQM models, calculate radius
		float maxDist = 0.0f;
		if (lerpdata->bonestate)
		{
			// For animated models, transform vertices by bones
			for (int i = 0; i < paliashdr->numverts; i++)
			{
				vec3_t transformedVert = { 0, 0, 0 };

				// Transform vertex by weighted bones
				for (int j = 0; j < 4; j++)
				{
					if (verts[i].weight[j] > 0.0f)
					{
						vec3_t pos;
						Matrix3x4_RM_Transform4(lerpdata->bonestate[verts[i].idx[j]].mat,
							verts[i].xyz,
							pos);
						VectorMA(transformedVert, verts[i].weight[j], pos, transformedVert);
					}
				}

				// Standard IQM scaling
				float scaledVert[3];
				scaledVert[0] = transformedVert[0] * paliashdr->scale[0];
				scaledVert[1] = transformedVert[1] * paliashdr->scale[1];
				scaledVert[2] = transformedVert[2] * paliashdr->scale[2];

				float dist = sqrt(scaledVert[0] * scaledVert[0] +
					scaledVert[1] * scaledVert[1] +
					scaledVert[2] * scaledVert[2]);
				maxDist = q_max(maxDist, dist);
			}
		}

		radius = maxDist;
		break;
	}

	case PV_KMD_FLOAT:
	{
		kmdvertex_t *verts = (kmdvertex_t*)((byte*)paliashdr + paliashdr->vertexes);
		verts += frame->firstpose * paliashdr->numverts;
		float maxDist = 0.0f;
		for (int i = 0; i < paliashdr->numverts; i++)
		{
			float x = verts[i].xyz[0] * paliashdr->scale[0] + paliashdr->scale_origin[0];
			float y = verts[i].xyz[1] * paliashdr->scale[1] + paliashdr->scale_origin[1];
			float z = verts[i].xyz[2] * paliashdr->scale[2] + paliashdr->scale_origin[2];
			maxDist = q_max(maxDist, sqrt(x*x + y*y + z*z));
		}
		radius = maxDist;
		break;
	}
	case PV_QUAKE1:  // Standard MDL format
	default:
	{
		if (paliashdr->boundingradius > 0)
		{
			radius = paliashdr->boundingradius;
		}
		else
		{
			trivertx_t* verts = (trivertx_t*)((byte*)paliashdr + paliashdr->vertexes);
			verts += frame->firstpose * paliashdr->numverts;

			float maxDist = 0.0f;
			for (int i = 0; i < paliashdr->numverts; i++)
			{
				float dx = verts[i].v[0] * paliashdr->scale[0] + paliashdr->scale_origin[0];
				float dy = verts[i].v[1] * paliashdr->scale[1] + paliashdr->scale_origin[1];
				float dz = verts[i].v[2] * paliashdr->scale[2] + paliashdr->scale_origin[2];
				float dist = sqrt(dx * dx + dy * dy + dz * dz);
				maxDist = q_max(maxDist, dist);
			}
			radius = maxDist;
		}
		break;
	}
	}

	float modelScale = 50.0f / q_max(radius, 1.0f);
	float finalScale = modelScale / 1.5;
	float cvarValue = CLAMP(1.0f, r_outline.value, 5.0f);

	return cvarValue * finalScale;
}

/*
=============
R_BeginAliasOutlineRendering -- woods #routline
=============
*/
void R_BeginAliasOutlineRendering(aliasglsl_t* glsl)
{
	// Save the current OpenGL state that we are going to modify
	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | GL_POLYGON_BIT);

	glEnable(GL_STENCIL_TEST);

	// Configure stencil to write 1s on the stencil buffer where the model is drawn
	glStencilFunc(GL_ALWAYS, 1, 0xFF); // Set any stencil to 1
	glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); // Replace stencil with 1 where rendered
	glStencilMask(0xFF); // Enable writing to the stencil buffer

	// Enable depth testing and write to depth buffer
	glEnable(GL_DEPTH_TEST);
	glDepthFunc(GL_LESS);

	// Set uniforms for the main model pass (no outline)
	GL_Uniform1fFunc(glsl->outlineWidthLoc, 0.0f); // No outline expansion
	GL_Uniform1iFunc(glsl->isOutlinePassLoc, 0);
}

/*
=============
R_DrawAliasModelOutline -- woods #routline
=============
*/
void R_DrawAliasModelOutline(aliasglsl_t* glsl, aliashdr_t* paliashdr, lerpdata_t* lerpdata, entity_t* e)
{
	if (!(r_outline.value > 0 &&
		!(cl.viewent.model == e->model) &&
		!(nameInList(r_nooutline_list.string, e->model->name))))
		return;

	if (!strcmp(e->model->name, "progs/eyes.mdl"))
	{
		qboolean allow_outline = false;

		if (cls.demoplayback) 
			allow_outline = true;
		else if ((cl.gametype == GAME_DEATHMATCH) && (cls.state == ca_connected))
		{
			char buf[16], buf2[16];
			const char* obs, * star_obs;

			obs = Info_GetKey(cl.scores[cl.realviewentity - 1].userinfo, "observer", buf, sizeof(buf));
			star_obs = Info_GetKey(cl.scores[cl.realviewentity - 1].userinfo, "*observer", buf2, sizeof(buf2));

			if (cl.modtype == 1 || cl.modtype == 4) // mods with observer keys
			{
				if ((strcmp(obs, "eyecam") == 0 || strcmp(star_obs, "eyecam") == 0) ||
					(strcmp(obs, "chase") == 0 || strcmp(star_obs, "chase") == 0) ||
					(strcmp(obs, "fly") == 0 || strcmp(star_obs, "fly") == 0) ||
					(strcmp(obs, "walk") == 0 || strcmp(star_obs, "walk") == 0))
				{
					allow_outline = true;
				}
			}
			else if (strcmp(cl.observer, "n") != 0) // general observer flag for legacy mods/servers
				allow_outline = true;
		}

		if (!allow_outline)
			return;
	}

	float outlineWidth = R_CalculateAliasModelOutlineWidth(paliashdr, e, lerpdata);

	if (outlineWidth <= 0.0f)
		return;

	// Configure stencil to only draw where stencil is not set by the model
	glStencilFunc(GL_NOTEQUAL, 1, 0xFF); // Pass test where stencil is not 1
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP); // Keep the stencil buffer unchanged
	glStencilMask(0x00); // Disable writing to the stencil buffer

	// Disable depth writing to prevent depth buffer modifications
	glDepthMask(GL_FALSE);
	glDepthFunc(GL_LEQUAL);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	// Expand the vertices along normals for the outline
	GL_Uniform1iFunc(glsl->isOutlinePassLoc, 1);
	GL_Uniform1fFunc(glsl->outlineWidthLoc, outlineWidth);
	float outlineColor[4] = { 0.0f, 0.0f, 0.0f, entalpha }; // Outline color

	if (!strcmp(e->model->name, "progs/flag.mdl") && e->skinnum == 0)
	{
		outlineColor[0] = 1.0f; // Change red component
		outlineColor[3] = 0.2f; // Change alpha component
	}
	else if (!strcmp(e->model->name, "progs/flag.mdl") && e->skinnum == 1)
	{
		outlineColor[2] = 1.0f; // Change blue component
		outlineColor[3] = 0.2f; // Change alpha component
	}
	else if (!strcmp(e->model->name, "progs/quaddama.mdl"))
	{
		outlineColor[2] = 1.0f; // Change blue component
		outlineColor[3] = 0.2f; // Change alpha component
	}
	else if (!strcmp(e->model->name, "progs/invulner.mdl"))
	{
		outlineColor[0] = 1.0f; // Change red component
		outlineColor[3] = 0.2f; // Change alpha component
	}
	else if (!strcmp(e->model->name, "progs/invisibl.mdl"))
	{
		outlineColor[0] = 191.0f / 255.0f; // Change red component
		outlineColor[1] = 160.0f / 255.0f; // Change green component
		outlineColor[2] = 2.0f / 255.0f; // Change blue component
		outlineColor[3] = 0.2f; // Change alpha component
	}

	GL_Uniform4fvFunc(glsl->outlineColorLoc, 1, outlineColor);

	// Cull front faces to render back-facing triangles
	glEnable(GL_CULL_FACE);
	glCullFace(GL_FRONT);

	// Render the outline
	glDrawElements(GL_TRIANGLES, paliashdr->numindexes, GL_UNSIGNED_SHORT,
		e->model->meshindexesvboptr + paliashdr->eboofs);

	// Reset face culling
	glCullFace(GL_BACK);
	glDisable(GL_CULL_FACE);

	// Reset depth mask and stencil mask
	glDepthMask(GL_TRUE);
	glStencilMask(0xFF);
	glDepthRange(0, 1);

	glDisable(GL_BLEND);
}

/*
=============
R_DrawViewmodelShell -- woods #powershell
=============
*/
void R_DrawViewmodelShell(aliasglsl_t* glsl, aliashdr_t* paliashdr, lerpdata_t* lerpdata, entity_t* e)
{
	if (!r_coloredpowerupglow.value
		|| gl_powerupshells.value <= 0.0f
		|| gl_powerupshells.value > 1.0f
		|| e != &cl.viewent
		|| !(cl.items & (IT_QUAD | IT_INVULNERABILITY))
		|| Chase_Active())
	{
		return;
	}

	float modelRadius;

	if (paliashdr->boundingradius > 0) 
	{
		modelRadius = paliashdr->boundingradius;
	}
	else 
	{ // Calculate approximate radius from scale
		modelRadius = (paliashdr->scale[0] + paliashdr->scale[1] + paliashdr->scale[2]) / 3.0f;
	}

	float baseScale = 14.0f;
	float inverseScale = baseScale * pow(15.0f / q_max(modelRadius, 1.0f), 1.6f);
	float shellScale = CLAMP(0.08f, inverseScale, 8.0f);

	glPushAttrib(GL_ENABLE_BIT | GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

	glEnable(GL_STENCIL_TEST);
	glStencilFunc(GL_NOTEQUAL, 1, 0xFF);
	glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	glStencilMask(0x00);

	glEnable(GL_BLEND);
	glBlendFunc(GL_SRC_ALPHA, GL_ONE);

	// Disable depth writing but enable depth test
	glDepthMask(GL_FALSE);
	glDepthFunc(GL_LEQUAL);

	float waveAmp = 0.0f;      // Set to 0 to disable wave animation
	float waveFreq = 0.0f;     // Not used when waveAmp is 0

	const float kmax = 5.0f;
	float alpha_knob = CLAMP(0.0f, gl_powerupshells_alpha.value, 1.0f);
	float k = alpha_knob * kmax;
	float shellAlpha = CLAMP(0.0f, 0.1f * k, 1.0f);

	float shellColor[4] = { 0.0f, 0.0f, 0.0f, shellAlpha };

	if (cl.time <= cl.faceanimtime && cl_damagehue.value)
	{
		plcolour_t dhvalue = CL_PLColours_Parse(cl_damagehuecolor.string);
		byte* dhuecolor = CL_PLColours_ToRGB(&dhvalue);
		
		shellColor[0] = dhuecolor[0] / 255.0f;
		shellColor[1] = dhuecolor[1] / 255.0f;
		shellColor[2] = dhuecolor[2] / 255.0f;
	}
	else
	{
	if ((cl.items & IT_QUAD) && (cl.items & IT_INVULNERABILITY))
	{
		shellColor[0] = 1.0f;  // Red
		shellColor[2] = 1.0f;  // Blue
	}
	else if (cl.items & IT_QUAD)
		shellColor[2] = 1.0f;  // Blue
	else if (cl.items & IT_INVULNERABILITY)
		shellColor[0] = 1.0f;  // Red
	}

	GL_Uniform1iFunc(glsl->shellModeLoc, 2);
	GL_Uniform1iFunc(glsl->isOutlinePassLoc, 2);
	GL_Uniform1fFunc(glsl->outlineWidthLoc, shellScale);
	GL_Uniform4fFunc(glsl->outlineColorLoc, shellColor[0], shellColor[1], shellColor[2], shellAlpha);
	GL_Uniform1fFunc(glsl->shellTimeLoc, 0); // Set to 0 to disable time-based effects
	GL_Uniform4fFunc(glsl->shellWaveParamsLoc, waveAmp, waveFreq, 0.0f, 0.0f);

	// Draw the shell
	glDrawElements(GL_TRIANGLES, paliashdr->numindexes, GL_UNSIGNED_SHORT,
		e->model->meshindexesvboptr + paliashdr->eboofs);

	glPopAttrib();

	// Reset shader uniforms
	GL_Uniform1iFunc(glsl->isOutlinePassLoc, 0);
	GL_Uniform1iFunc(glsl->shellModeLoc, 0);
}

static void ApplyShellEffect(aliasglsl_t* glsl, float red, float green, float blue, float time, float alpha) // -- woods #powershell
{
	GL_Uniform1iFunc(glsl->useShellTexLoc, 1);
	GL_SelectTexture(GL_TEXTURE3);
	GL_Bind(shelltexture);
	GL_Uniform1fFunc(glsl->clTimeLoc, time);
	GL_Uniform3fFunc(glsl->shellColorLoc, red, green, blue);
	GL_Uniform1fFunc(glsl->shellAlphaLoc, alpha);
}

static void R_ApplyPowerupShellEffect(aliasglsl_t* glsl, entity_t* e) // -- woods #powershell
{
	GL_Uniform1iFunc(glsl->useShellTexLoc, 0);

	if (!r_coloredpowerupglow.value || gl_powerupshells.value <= 0.0f || e != &cl.viewent || Chase_Active())
		return;

	if (cl.time <= cl.faceanimtime && cl_damagehue.value)
	{
		if (e == &cl.viewent && !Chase_Active())
		{
			if (r_coloredpowerupglow.value && gl_powerupshells.value <= 1)
			{
				float base = CLAMP(0.0f, gl_powerupshells.value, 1.0f);
				const float kmax = 5.0f;
				float alpha_knob = CLAMP(0.0f, gl_powerupshells_alpha.value, 1.0f);
				float k = alpha_knob * kmax;
				float shellAlpha = 1.0f - powf(1.0f - base, k);
				if (shellAlpha <= 0.0001f)
					return;
				plcolour_t dhvalue = CL_PLColours_Parse(cl_damagehuecolor.string);
				byte* dhuecolor = CL_PLColours_ToRGB(&dhvalue);
				
				// apply darker damage hue color to the shell
				float red = dhuecolor[0] / 255.0f * 0.7f;
				float green = dhuecolor[1] / 255.0f * 0.7f;
				float blue = dhuecolor[2] / 255.0f * 0.7f;
				
				ApplyShellEffect(glsl, red, green, blue, cl.time, shellAlpha);
			}
		}
	}
	else
	{
		if (e == &cl.viewent && !Chase_Active())
		{
			if (r_coloredpowerupglow.value && gl_powerupshells.value <= 1)
			{
				float base = CLAMP(0.0f, gl_powerupshells.value, 1.0f);
				const float kmax = 5.0f;
				float alpha_knob = CLAMP(0.0f, gl_powerupshells_alpha.value, 1.0f);
				float k = alpha_knob * kmax;
				float shellAlpha = 1.0f - powf(1.0f - base, k);  // saturating boost
				if (shellAlpha <= 0.0001f)
					return;

				if ((cl.items & IT_QUAD) && (cl.items & IT_INVULNERABILITY))
					ApplyShellEffect(glsl, 1.0f, 0.0f, 1.0f, cl.time, shellAlpha);
				else if (cl.items & IT_QUAD)
					ApplyShellEffect(glsl, 0.0f, 0.0f, 1.0f, cl.time, shellAlpha);
				else if (cl.items & IT_INVULNERABILITY)
					ApplyShellEffect(glsl, 1.0f, 0.0f, 0.0f, cl.time, shellAlpha);
			}
		}
	}
}

/*
=============
R_EndAliasOutlineRendering -- woods #routline
=============
*/
void R_EndAliasOutlineRendering(void)
{
	// Restore the previous OpenGL state
	glDisable(GL_STENCIL_TEST);
	glPopAttrib();
}

/*
=============
GL_DrawAliasFrame_GLSL -- ericw

Optimized alias model drawing codepath.
Compared to the original GL_DrawAliasFrame, this makes 1 draw call,
no vertex data is uploaded (it's already in the r_meshvbo and r_meshindexesvbo
static VBOs), and lerping and lighting is done in the vertex shader.

Supports optional overbright, optional fullbright pixels.

Based on code by MH from RMQEngine
=============
*/
static void GL_DrawAliasFrame_GLSL (aliasglsl_t *glsl, aliashdr_t *paliashdr, lerpdata_t lerpdata, struct skintextures_s tex, entity_t *e)
{
	GLfloat	tints[3][4];
	float	blend;
	qboolean use_chrome;
	qboolean use_reflection;
	qboolean use_normal_map;

	if (!currententity->model) // woods -- flush guard
		return;

	use_chrome = tex.chrome && tex.chromemask && gl_mtexable && gl_max_texture_image_units >= 6;
	use_reflection = tex.reflection && tex.reflectenv && gl_mtexable && gl_max_texture_image_units >= 8;
	use_normal_map = tex.normalmap && r_bumpmapping.value != 0;
	if (tex.chrome && tex.chromemask && !use_chrome && !r_alias_chrome_warning_printed)
	{
		Con_Printf("Chrome textures found, but alias shader support is unavailable (requires GLSL and 6 texture units).\n");
		r_alias_chrome_warning_printed = true;
	}

	if (lerpdata.pose1 != lerpdata.pose2)
	{
		blend = lerpdata.blend;
	}
	else // poses the same means either 1. the entity has paused its animation, or 2. r_lerpmodels is disabled
	{
		blend = 0;
	}

	GL_UseProgramFunc (glsl->program);

	GL_BindBuffer (GL_ARRAY_BUFFER, currententity->model->meshvbo);
	GL_BindBuffer (GL_ELEMENT_ARRAY_BUFFER, currententity->model->meshindexesvbo);

	GL_EnableVertexAttribArrayFunc (texCoordsAttrIndex);
	GL_EnableVertexAttribArrayFunc (pose1VertexAttrIndex);
	GL_EnableVertexAttribArrayFunc (pose2VertexAttrIndex);
	GL_EnableVertexAttribArrayFunc (pose1NormalAttrIndex);
	GL_EnableVertexAttribArrayFunc (pose2NormalAttrIndex);

	switch(paliashdr->poseverttype)
	{
	case PV_QUAKE1:
		GL_VertexAttribPointerFunc (texCoordsAttrIndex, 2, GL_FLOAT, GL_FALSE, 0, currententity->model->meshvboptr+paliashdr->vbostofs);

		GL_VertexAttribPointerFunc (pose1VertexAttrIndex, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof (meshxyz_mdl_t), GLARB_GetXYZOffset_MDL (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2VertexAttrIndex, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof (meshxyz_mdl_t), GLARB_GetXYZOffset_MDL (paliashdr, lerpdata.pose2));
		// GL_TRUE to normalize the signed bytes to [-1 .. 1]
		GL_VertexAttribPointerFunc (pose1NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_mdl_t), GLARB_GetNormalOffset_MDL (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_mdl_t), GLARB_GetNormalOffset_MDL (paliashdr, lerpdata.pose2));
		break;
	case PV_QUAKEFORGE:
		GL_VertexAttribPointerFunc (texCoordsAttrIndex, 2, GL_FLOAT, GL_FALSE, 0, currententity->model->meshvboptr+paliashdr->vbostofs);

		GL_VertexAttribPointerFunc (pose1VertexAttrIndex, 4, GL_UNSIGNED_SHORT, GL_FALSE, sizeof (meshxyz_mdl16_t), GLARB_GetXYZOffset_MDLQF (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2VertexAttrIndex, 4, GL_UNSIGNED_SHORT, GL_FALSE, sizeof (meshxyz_mdl16_t), GLARB_GetXYZOffset_MDLQF (paliashdr, lerpdata.pose2));
		// GL_TRUE to normalize the signed bytes to [-1 .. 1]
		GL_VertexAttribPointerFunc (pose1NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_mdl16_t), GLARB_GetNormalOffset_MDLQF (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_mdl16_t), GLARB_GetNormalOffset_MDLQF (paliashdr, lerpdata.pose2));
		break;
	case PV_QUAKE3:
		GL_VertexAttribPointerFunc (texCoordsAttrIndex, 2, GL_FLOAT, GL_FALSE, 0, currententity->model->meshvboptr+paliashdr->vbostofs);

		GL_VertexAttribPointerFunc (pose1VertexAttrIndex, 4, GL_SHORT, GL_FALSE, sizeof (meshxyz_md3_t), GLARB_GetXYZOffset_MD3 (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2VertexAttrIndex, 4, GL_SHORT, GL_FALSE, sizeof (meshxyz_md3_t), GLARB_GetXYZOffset_MD3 (paliashdr, lerpdata.pose2));
		// GL_TRUE to normalize the signed bytes to [-1 .. 1]
		GL_VertexAttribPointerFunc (pose1NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_md3_t), GLARB_GetNormalOffset_MD3 (paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof (meshxyz_md3_t), GLARB_GetNormalOffset_MD3 (paliashdr, lerpdata.pose2));
		break;
	case PV_KMD_FLOAT:
		GL_VertexAttribPointerFunc (texCoordsAttrIndex, 2, GL_FLOAT, GL_FALSE, 0, currententity->model->meshvboptr+paliashdr->vbostofs);
		GL_VertexAttribPointerFunc (pose1VertexAttrIndex, 3, GL_FLOAT, GL_FALSE, sizeof(meshxyz_kmd_t), GLARB_GetXYZOffset_KMD(paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2VertexAttrIndex, 3, GL_FLOAT, GL_FALSE, sizeof(meshxyz_kmd_t), GLARB_GetXYZOffset_KMD(paliashdr, lerpdata.pose2));
		GL_VertexAttribPointerFunc (pose1NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof(meshxyz_kmd_t), GLARB_GetNormalOffset_KMD(paliashdr, lerpdata.pose1));
		GL_VertexAttribPointerFunc (pose2NormalAttrIndex, 4, GL_BYTE, GL_TRUE, sizeof(meshxyz_kmd_t), GLARB_GetNormalOffset_KMD(paliashdr, lerpdata.pose2));
		break;
	case PV_KMD_SKELETAL:
	case PV_IQM:
		{
			const iqmvert_t *pose = (const iqmvert_t*)(currententity->model->meshvboptr+paliashdr->vbovertofs + (paliashdr->numverts_vbo * 0 * sizeof (iqmvert_t)));

			GL_VertexAttribPointerFunc (pose1VertexAttrIndex, 3, GL_FLOAT, GL_FALSE, sizeof (iqmvert_t), pose->xyz);
			GL_VertexAttribPointerFunc (pose1NormalAttrIndex, 3, GL_FLOAT, GL_FALSE, sizeof (iqmvert_t), pose->norm);
			GL_VertexAttribPointerFunc (boneWeightAttrIndex, 4, GL_FLOAT, GL_FALSE, sizeof (iqmvert_t), pose->weight);
			GL_VertexAttribPointerFunc (boneIndexAttrIndex, 4, GL_UNSIGNED_BYTE, GL_FALSE, sizeof (iqmvert_t), pose->idx);
			GL_VertexAttribPointerFunc (texCoordsAttrIndex, 2, GL_FLOAT, GL_FALSE, sizeof (iqmvert_t), pose->st);

			GL_EnableVertexAttribArrayFunc (vertColoursAttrIndex);
			GL_VertexAttribPointerFunc (vertColoursAttrIndex, 4, GL_FLOAT, GL_FALSE, sizeof (iqmvert_t), pose->rgba);
		}
		break;
	}

#define MyVectorScale(a,s,b) do{(b)[0]=(s)*(a)[0];(b)[1]=(s)*(a)[1];(b)[2]=(s)*(a)[2];}while(0)
	if (e->netstate.colormap > 0 && e->netstate.colormap <= cl.maxclients && !CL_IsSkateBoard(e))
	{
		scoreboard_t* sb = &cl.scores[e->netstate.colormap - 1];
		byte* pal;

		const char* enemycolor = gl_enemycolor.string;
		const char* teamcolor = gl_teamcolor.string;

		plcolour_t enemy = CL_PLColours_Parse(enemycolor);
		plcolour_t team = CL_PLColours_Parse(teamcolor);

		qboolean isTeamColorSet = strcmp(gl_teamcolor.string, "") != 0;
		qboolean isEnemyColorSet = strcmp(gl_enemycolor.string, "") != 0;
		qboolean isSamePants = sb->pants.basic == cl.scores[cl.viewentity - 1].pants.basic;
		qboolean isSelf = sb->userinfo == cl.scores[cl.viewentity - 1].userinfo;

		if ((isTeamColorSet || isEnemyColorSet) && !cls.demoplayback && !isSelf && key_dest != key_menu)
		{
			if (isTeamColorSet && !isEnemyColorSet && cl.teamcolor[0]) // team color active, enemy blank
			{
				if (isSamePants) // player has SAME color than me, set TEAM COLOR
				{
					pal = CL_PLColours_ToRGB(&team);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
				else
				{
					pal = CL_PLColours_ToRGB(&sb->pants);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					pal = CL_PLColours_ToRGB(&sb->shirt);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
			}

			if (isEnemyColorSet && !isTeamColorSet && cl.teamcolor[0]) // enemy color active, team blank
			{
				if (!isSamePants) // player has diff color than me, set ENEMY COLOR
				{
					pal = CL_PLColours_ToRGB(&enemy);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
				else
				{
					pal = CL_PLColours_ToRGB(&sb->pants);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					pal = CL_PLColours_ToRGB(&sb->shirt);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
			}

			if (isEnemyColorSet && isTeamColorSet && cl.teamcolor[0]) // both enemy and team active
			{
				if (!isSamePants) // player has diff color than me, set ENEMY COLOR
				{
					pal = CL_PLColours_ToRGB(&enemy);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
				if (isSamePants) // player has SAME color than me, set TEAM COLOR
				{
					pal = CL_PLColours_ToRGB(&team);
					MyVectorScale(pal, 1.0 / 255, tints[0]);
					MyVectorScale(pal, 1.0 / 255, tints[1]);
				}
			}

			if (isEnemyColorSet && !cl.teamcolor[0])// ffa all enemies green
			{
				pal = CL_PLColours_ToRGB(&enemy);
				MyVectorScale(pal, 1.0 / 255, tints[0]);
				MyVectorScale(pal, 1.0 / 255, tints[1]);
			}
			else if (!isEnemyColorSet && !cl.teamcolor[0])
			{
				pal = CL_PLColours_ToRGB(&sb->pants);
				MyVectorScale(pal, 1.0 / 255, tints[0]);
				pal = CL_PLColours_ToRGB(&sb->shirt);
				MyVectorScale(pal, 1.0 / 255, tints[1]);
			}

		}
		else // default case, no enemy or team colors on
		{
			pal = CL_PLColours_ToRGB(&sb->pants);
			MyVectorScale(pal, 1.0 / 255, tints[0]);
			pal = CL_PLColours_ToRGB(&sb->shirt);
			MyVectorScale(pal, 1.0 / 255, tints[1]);
		}
	}
	else
	{
		MyVectorScale((byte*)&d_8to24table[BOTTOM_RANGE+15], 1.0/255, tints[0]);
		MyVectorScale((byte*)&d_8to24table[TOP_RANGE+15], 1.0/255, tints[1]);
	}
	tints[0][3] = 1;
	tints[1][3] = 1;
	MyVectorScale(e->netstate.glowmod, 1.0/32, tints[2]); tints[2][3] = 1;

	// set textures
	GL_SelectTexture (GL_TEXTURE0);
	GL_Bind (tex.base);

	if (use_normal_map)
	{
		/* KMD normal maps share unit 1 with fullbright maps; KMD skins do
		 * not use the player-colormap fullbright texture path. */
		GL_SelectTexture (GL_TEXTURE1);
		GL_Bind (tex.normalmap);
	}
	else if (tex.luma)
	{
		GL_SelectTexture (GL_TEXTURE1);
		GL_Bind (tex.luma);
	}
	else
		tints[2][0] = tints[2][1] = tints[2][2] = tints[2][3] = 0;

	if (tex.lower)
	{
		GL_SelectTexture (GL_TEXTURE2);
		GL_Bind (tex.lower);
	}
	else
		tints[0][0] = tints[0][1] = tints[0][2] = tints[0][3] = 0;	//ask the glsl to not read it

	if (tex.upper)
	{
		GL_SelectTexture (GL_TEXTURE3);
		GL_Bind (tex.upper);
	}
	else
		tints[1][0] = tints[1][1] = tints[1][2] = tints[1][3] = 0;

	if (use_chrome)
	{
		GL_SelectTexture (GL_TEXTURE4_ARB);
		GL_Bind (tex.chrome);
	}
	if (use_chrome)
	{
		GL_SelectTexture (GL_TEXTURE5_ARB);
		GL_Bind (tex.chromemask);
	}
	if (use_reflection)
	{
		GL_SelectTexture (GL_TEXTURE6_ARB);
		GL_Bind (tex.reflection);
		GL_SelectTexture (GL_TEXTURE7_ARB);
		GL_Bind (tex.reflectenv);
	}

// set uniforms
	if (glsl->useChromeLoc != -1)
		GL_Uniform1iFunc (glsl->useChromeLoc, use_chrome ? 1 : 0);
	if (glsl->chromeViewAnglesLoc != -1)
		GL_Uniform2fFunc (glsl->chromeViewAnglesLoc, r_refdef.viewangles[YAW], r_refdef.viewangles[PITCH]);
	if (glsl->chromeIsViewModelLoc != -1)
		GL_Uniform1iFunc (glsl->chromeIsViewModelLoc, (e->eflags & EFLAGS_VIEWMODEL) ? 1 : 0);
	if (glsl->useReflectionLoc != -1)
		GL_Uniform1iFunc (glsl->useReflectionLoc, use_reflection ? 1 : 0);
	if (glsl->blendLoc != -1)
		GL_Uniform1fFunc (glsl->blendLoc, blend);
	if (glsl->bonesLoc != -1)
		GL_Uniform4fvFunc (glsl->bonesLoc, paliashdr->numbones*3, lerpdata.bonestate->mat);
	GL_Uniform3fFunc (glsl->shadevectorLoc, shadevector[0], shadevector[1], shadevector[2]);
	GL_Uniform4fFunc (glsl->lightColorLoc, lightcolor[0], lightcolor[1], lightcolor[2], entalpha);	//this includes colormod
	GL_Uniform1iFunc (glsl->useFullbrightTexLoc, (tex.luma != NULL && !use_normal_map) ? 1 : 0);
	GL_Uniform1iFunc (glsl->useNormalMapLoc, use_normal_map ? 1 : 0);
	GL_Uniform1fFunc (glsl->bumpStrengthLoc, CLAMP(0.0f, r_bumpmapping_strength.value, 8.0f));
	GL_Uniform1iFunc (glsl->bumpDebugModeLoc, (int)r_bumpmapping_debug.value);
	GL_Uniform1fFunc (glsl->useOverbrightLoc, overbright ? 1 : 0);
	GL_Uniform1iFunc (glsl->useAlphaTestLoc, (currententity->model->flags & MF_HOLEY) ? 1 : 0);
	GL_Uniform4fvFunc(glsl->colorTintLoc, countof(tints), tints[0]);	//colourmapping and glowmod.

	R_BeginAliasOutlineRendering(glsl); // woods #routline

	R_ApplyPowerupShellEffect(glsl, e); // woods #powershell

// draw
	glDrawElements (GL_TRIANGLES, paliashdr->numindexes, GL_UNSIGNED_SHORT, currententity->model->meshindexesvboptr+paliashdr->eboofs);

	if (e != &cl.viewent)
		R_DrawAliasModelOutline(glsl, paliashdr, &lerpdata, e); // woods #routline
	else if (cl.items & (IT_QUAD | IT_INVULNERABILITY))
		R_DrawViewmodelShell(glsl, paliashdr, &lerpdata, e); // woods #powershell

	R_EndAliasOutlineRendering(); // woods #routline

// clean up
	GL_DisableVertexAttribArrayFunc (texCoordsAttrIndex);
	GL_DisableVertexAttribArrayFunc (pose1VertexAttrIndex);
	GL_DisableVertexAttribArrayFunc (pose2VertexAttrIndex);
	GL_DisableVertexAttribArrayFunc (pose1NormalAttrIndex);
	GL_DisableVertexAttribArrayFunc (pose2NormalAttrIndex);
	GL_DisableVertexAttribArrayFunc (vertColoursAttrIndex);

	GL_UseProgramFunc (0);
	GL_SelectTexture (GL_TEXTURE0);

	rs_aliaspasses += paliashdr->numtris;
}

/*
=============
GL_DrawAliasFrame
-- johnfitz -- rewritten to support colored light, lerping, entalpha, multitexture, and r_drawflat
-- spike -- rewritten to use vertex arrays, which should be slightly faster thanks to less branches+gl calls (note that this requires gl1.1, which we depend on anyway for texture objects, and is pretty much universal.
=============
*/
void GL_DrawAliasFrame (aliashdr_t *paliashdr, lerpdata_t lerpdata)
{
	if (!currententity->model) // woods -- flush guard
		return;

	static	vec3_t vpos[65536];
	static	vec4_t vc[65536];
	int i;
	float	blend, iblend;
	const float *texcoords = (const float *)(currententity->model->meshvboptr+paliashdr->vbostofs);
	int texcoordstride = 0;

	if (lerpdata.pose1 != lerpdata.pose2)
	{
		blend = lerpdata.blend;
		iblend = 1.0-blend;
	}
	else // poses the same means either 1. the entity has paused its animation, or 2. r_lerpmodels is disabled
	{
		blend = 1;
		iblend = 0;
	}

	//pose1*iblend + pose2*blend

	if (shading && r_drawflat_cheatsafe)
	{
		shading = false;
		glColor4f (rand()%256/255.0, rand()%256/255.0, rand()%256/255.0, entalpha);
	}

	glEnableClientState(GL_VERTEX_ARRAY);
	switch(paliashdr->poseverttype)
	{
	case PV_QUAKE1:
	case PV_QUAKEFORGE:	//just going to ignore the extra data here.
		{
			trivertx_t *verts1 = (trivertx_t*)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose1 * paliashdr->numverts_vbo*(paliashdr->poseverttype==PV_QUAKEFORGE?2:1);
			trivertx_t *verts2 = (trivertx_t*)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose2 * paliashdr->numverts_vbo*(paliashdr->poseverttype==PV_QUAKEFORGE?2:1);

			if (iblend)
			{
				for (i = 0; i < paliashdr->numverts_vbo; i++)
				{
					vpos[i][0] = verts1[i].v[0] * iblend + blend * verts2[i].v[0];
					vpos[i][1] = verts1[i].v[1] * iblend + blend * verts2[i].v[1];
					vpos[i][2] = verts1[i].v[2] * iblend + blend * verts2[i].v[2];
				}
				GL_BindBuffer (GL_ARRAY_BUFFER, 0);
				glVertexPointer(3, GL_FLOAT, sizeof (vpos[0]), vpos);

				if (shading)
				{
					for (i = 0; i < paliashdr->numverts_vbo; i++)
					{
						vc[i][0] = (shadedots[verts1->lightnormalindex]*iblend + shadedots[verts2->lightnormalindex]*blend) * lightcolor[0];
						vc[i][1] = (shadedots[verts1->lightnormalindex]*iblend + shadedots[verts2->lightnormalindex]*blend) * lightcolor[1];
						vc[i][2] = (shadedots[verts1->lightnormalindex]*iblend + shadedots[verts2->lightnormalindex]*blend) * lightcolor[2];
						vc[i][3] = entalpha;
					}
					glEnableClientState(GL_COLOR_ARRAY);
					glColorPointer(4, GL_FLOAT, sizeof(*vc), vc);
				}
			}
			else
			{
				if (shading)
				{
					for (i = 0; i < paliashdr->numverts_vbo; i++)
					{
						vc[i][0] = shadedots[verts2->lightnormalindex] * lightcolor[0];
						vc[i][1] = shadedots[verts2->lightnormalindex] * lightcolor[1];
						vc[i][2] = shadedots[verts2->lightnormalindex] * lightcolor[2];
						vc[i][3] = entalpha;
					}
					glEnableClientState(GL_COLOR_ARRAY);
					GL_BindBuffer (GL_ARRAY_BUFFER, 0);
					glColorPointer(4, GL_FLOAT, 0, vc);
				}

				//glVertexPointer may not take GL_UNSIGNED_BYTE, which means we can't use our vbos. attribute 0 MAY be vertex coords, but I don't want to depend on that.
				for (i = 0; i < paliashdr->numverts_vbo; i++)
				{
					vpos[i][0] = verts2[i].v[0];
					vpos[i][1] = verts2[i].v[1];
					vpos[i][2] = verts2[i].v[2];
				}
				GL_BindBuffer (GL_ARRAY_BUFFER, 0);
				glVertexPointer(3, GL_FLOAT, sizeof (vpos[0]), vpos);
			}
		}
		break;
	case PV_KMD_FLOAT:
		{
			kmdvertex_t *verts1 = (kmdvertex_t *)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose1 * paliashdr->numverts_vbo;
			kmdvertex_t *verts2 = (kmdvertex_t *)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose2 * paliashdr->numverts_vbo;
			for (i = 0; i < paliashdr->numverts_vbo; i++)
			{
				vpos[i][0] = verts1[i].xyz[0] * iblend + verts2[i].xyz[0] * blend;
				vpos[i][1] = verts1[i].xyz[1] * iblend + verts2[i].xyz[1] * blend;
				vpos[i][2] = verts1[i].xyz[2] * iblend + verts2[i].xyz[2] * blend;
				if (shading)
				{
					int n1 = verts1[i].normalindex < NUMVERTEXNORMALS ? verts1[i].normalindex : 0;
					int n2 = verts2[i].normalindex < NUMVERTEXNORMALS ? verts2[i].normalindex : 0;
					float light = shadedots[n1] * iblend + shadedots[n2] * blend;
					vc[i][0] = light * lightcolor[0];
					vc[i][1] = light * lightcolor[1];
					vc[i][2] = light * lightcolor[2];
					vc[i][3] = entalpha;
				}
			}
			GL_BindBuffer (GL_ARRAY_BUFFER, 0);
			glVertexPointer(3, GL_FLOAT, sizeof(vpos[0]), vpos);
			if (shading)
			{
				glEnableClientState(GL_COLOR_ARRAY);
				glColorPointer(4, GL_FLOAT, sizeof(*vc), vc);
			}
		}
		break;
	case PV_QUAKE3:
		{
			md3XyzNormal_t *verts1 = (md3XyzNormal_t*)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose1 * paliashdr->numverts_vbo;
			md3XyzNormal_t *verts2 = (md3XyzNormal_t*)((byte *)paliashdr + paliashdr->vertexes) + lerpdata.pose2 * paliashdr->numverts_vbo;

			if (iblend)
			{
				for (i = 0; i < paliashdr->numverts_vbo; i++)
				{
					vpos[i][0] = verts1[i].xyz[0] * iblend + blend * verts2[i].xyz[0];
					vpos[i][1] = verts1[i].xyz[1] * iblend + blend * verts2[i].xyz[1];
					vpos[i][2] = verts1[i].xyz[2] * iblend + blend * verts2[i].xyz[2];
				}
				GL_BindBuffer (GL_ARRAY_BUFFER, 0);
				glVertexPointer(3, GL_FLOAT, sizeof (vpos[0]), vpos);

				if (shading)
				{
					for (i = 0; i < paliashdr->numverts_vbo; i++)
					{
						vec3_t n;
						float dot;
						// map the normal coordinates in [-1..1] to [-127..127] and store in an unsigned char.
						// this introduces some error (less than 0.004), but the normals were very coarse
						// to begin with
						//this should be a table.
						float lat = (float)verts2[i].latlong[0] * (2 * M_PI)*(1.0 / 255.0);
						float lng = (float)verts2[i].latlong[1] * (2 * M_PI)*(1.0 / 255.0);
						n[0] = blend * cos ( lng ) * sin ( lat );
						n[1] = blend * sin ( lng ) * sin ( lat );
						n[2] = blend * cos ( lat );
						lat = (float)verts1[i].latlong[0] * (2 * M_PI)*(1.0 / 255.0);
						lng = (float)verts1[i].latlong[1] * (2 * M_PI)*(1.0 / 255.0);
						n[0] += iblend * cos ( lng ) * sin ( lat );
						n[1] += iblend * sin ( lng ) * sin ( lat );
						n[2] += iblend * cos ( lat );
						dot = DotProduct(n, shadevector);
						if (dot < 0.0)	//bizzare maths guessed by mh
							dot = 1.0 + dot * (13.0 / 44.0);
						else
							dot = 1.0 + dot;
						vc[i][0] = dot * lightcolor[0];
						vc[i][1] = dot * lightcolor[1];
						vc[i][2] = dot * lightcolor[2];
						vc[i][3] = entalpha;
					}
					glEnableClientState(GL_COLOR_ARRAY);
					glColorPointer(4, GL_FLOAT, 0, vc);
				}
			}
			else
			{
				if (shading)
				{
					for (i = 0; i < paliashdr->numverts_vbo; i++)
					{
						vec3_t n;
						float dot;
						// map the normal coordinates in [-1..1] to [-127..127] and store in an unsigned char.
						// this introduces some error (less than 0.004), but the normals were very coarse
						// to begin with
						//this should be a table.
						float lat = (float)verts2[i].latlong[0] * (2 * M_PI)*(1.0 / 255.0);
						float lng = (float)verts2[i].latlong[1] * (2 * M_PI)*(1.0 / 255.0);
						n[0] = cos ( lng ) * sin ( lat );
						n[1] = sin ( lng ) * sin ( lat );
						n[2] = cos ( lat );
						dot = DotProduct(n, shadevector);
						if (dot < 0.0)	//bizzare maths guessed by mh
							dot = 1.0 + dot * (13.0 / 44.0);
						else
							dot = 1.0 + dot;
						vc[i][0] = dot * lightcolor[0];
						vc[i][1] = dot * lightcolor[1];
						vc[i][2] = dot * lightcolor[2];
						vc[i][3] = entalpha;
					}
					glEnableClientState(GL_COLOR_ARRAY);
					GL_BindBuffer (GL_ARRAY_BUFFER, 0);
					glColorPointer(4, GL_FLOAT, 0, vc);
				}
				GL_BindBuffer (GL_ARRAY_BUFFER, currententity->model->meshvbo);
				glVertexPointer(3, GL_SHORT, sizeof (meshxyz_md3_t), GLARB_GetXYZOffset_MD3 (paliashdr, lerpdata.pose2));
			}
		}
		break;

	case PV_KMD_SKELETAL:
	case PV_IQM:
		{	//skeletal alias models blend with bones instead of vertex morphs
			int morphpose = 0;
			const iqmvert_t *verts2 = (const iqmvert_t*)((byte *)paliashdr + paliashdr->vertexes) + morphpose * paliashdr->numverts;
			const iqmvert_t *vboverts2 = (const iqmvert_t*)(currententity->model->meshvboptr+paliashdr->vbovertofs) + (paliashdr->numverts_vbo * morphpose);
			const aliasmesh_t *meshdesc = paliashdr->poseverttype == PV_KMD_SKELETAL
				? (const aliasmesh_t*)((byte*)paliashdr + paliashdr->meshdesc) : NULL;

			if (shading)
			{
				for (i = 0; i < paliashdr->numverts_vbo; i++)
				{
					const iqmvert_t *vertex = meshdesc ? &verts2[meshdesc[i].vertindex] : &verts2[i];
					float dot;
					dot = DotProduct(vertex->norm, shadevector);	//NOTE: ignores animated normals
					if (dot < 0.0)	//bizzare maths guessed by mh
						dot = 1.0 + dot * (13.0 / 44.0);
					else
						dot = 1.0 + dot;
					vc[i][0] = dot * lightcolor[0] * vertex->rgba[0];
					vc[i][1] = dot * lightcolor[1] * vertex->rgba[1];
					vc[i][2] = dot * lightcolor[2] * vertex->rgba[2];
					vc[i][3] = entalpha * vertex->rgba[3];
				}
				glEnableClientState(GL_COLOR_ARRAY);
				GL_BindBuffer (GL_ARRAY_BUFFER, 0);
				glColorPointer(4, GL_FLOAT, 0, vc);
			}

			if (lerpdata.bonestate)
			{	//oh dear. its animated. and we don't have any glsl to animate it for us.
				bonepose_t pose;
				const bonepose_t *in;
				const float *xyz;
				float w;
				int j, k;
				for (i = 0; i < paliashdr->numverts_vbo; i++)
				{
					const iqmvert_t *vertex = meshdesc ? &verts2[meshdesc[i].vertindex] : &verts2[i];
					//lerp the matrix... this is less of a nightmare in glsl...
					in = lerpdata.bonestate + vertex->idx[0];
					w = vertex->weight[0];
					for (j = 0; j < 12; j++)
						pose.mat[j] = in->mat[j] * w;
					for (k = 1; k < 4; k++)
					{
						w = vertex->weight[k];
						if (!w)
							continue;
						in = lerpdata.bonestate + vertex->idx[k];
						for (j = 0; j < 12; j++)
							pose.mat[j] += in->mat[j] * w;
					}

					xyz = vertex->xyz;
					vpos[i][0] = xyz[0]*pose.mat[0] + xyz[1]*pose.mat[1] + xyz[2]*pose.mat[2] + pose.mat[3];
					vpos[i][1] = xyz[0]*pose.mat[4] + xyz[1]*pose.mat[5] + xyz[2]*pose.mat[6] + pose.mat[7];
					vpos[i][2] = xyz[0]*pose.mat[8] + xyz[1]*pose.mat[9] + xyz[2]*pose.mat[10] + pose.mat[11];
				}

				GL_BindBuffer (GL_ARRAY_BUFFER, 0);
				glVertexPointer(3, GL_FLOAT, 0, vpos);
			}
			else
			{
				GL_BindBuffer (GL_ARRAY_BUFFER, currententity->model->meshvbo);
				glVertexPointer(3, GL_FLOAT, sizeof (iqmvert_t), vboverts2->xyz);
			}
			texcoordstride = sizeof(iqmvert_t);
			texcoords = vboverts2->st;
		}
		break;
	}

// set textures
	GL_BindBuffer (GL_ARRAY_BUFFER, currententity->model->meshvbo);
	if (mtexenabled)
	{
		GL_ClientActiveTextureFunc (GL_TEXTURE0);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glTexCoordPointer(2, GL_FLOAT, texcoordstride, texcoords);

		GL_ClientActiveTextureFunc (GL_TEXTURE1);
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glTexCoordPointer(2, GL_FLOAT, texcoordstride, texcoords);
	}
	else
	{
		glEnableClientState(GL_TEXTURE_COORD_ARRAY);
		glTexCoordPointer(2, GL_FLOAT, texcoordstride, texcoords);
	}

// draw
	GL_BindBuffer (GL_ELEMENT_ARRAY_BUFFER, currententity->model->meshindexesvbo);
	glDrawElements (GL_TRIANGLES, paliashdr->numindexes, GL_UNSIGNED_SHORT, currententity->model->meshindexesvboptr + paliashdr->eboofs);
	GL_BindBuffer (GL_ELEMENT_ARRAY_BUFFER, 0);

	GL_BindBuffer (GL_ARRAY_BUFFER, 0);

// clean up
	if (mtexenabled)
	{
		glDisableClientState(GL_TEXTURE_COORD_ARRAY);
		GL_ClientActiveTextureFunc (GL_TEXTURE0);
	}
	glDisableClientState(GL_TEXTURE_COORD_ARRAY);
	glDisableClientState(GL_VERTEX_ARRAY);
	glDisableClientState(GL_COLOR_ARRAY);


	rs_aliaspasses += paliashdr->numtris;
}

/*
=================
R_SetupAliasFrame -- johnfitz -- rewritten to support lerping
=================
*/
void R_SetupAliasFrame (aliashdr_t *paliashdr, entity_t *e, lerpdata_t *lerpdata)
{
	int frame = e->frame;
	int				posenum, numposes;
	float			interval;   /* never zero: it is a divisor */
	qboolean		allow_lerp;

	ALIAS_MARK(va("pose: enter frame %d/%d nbones %d", (int)e->frame,
	              (int)paliashdr->numframes, (int)paliashdr->numbones));

	if ((frame >= paliashdr->numframes) || (frame < 0))
	{
		Con_DPrintf ("R_AliasSetupFrame: no such frame %d for '%s'\n", frame, e->model->name);
		frame = 0;
	}

	if (paliashdr->numframes < 1)
	{   /* nothing to interpolate: leave the caller with pose 0 rather than
	     * indexing an empty frame table */
		ALIAS_MARK("pose: no frames");
		lerpdata->pose1 = lerpdata->pose2 = 0;
		lerpdata->blend = 0;
		lerpdata->bonestate = NULL;
		return;
	}

	/* A corrupt or unusual model can carry interval 0 or a frame group with
	 * no poses.  Dividing by either is a trap on the PSP (an integer modulo by
	 * zero is an exception, not an infinity), so both are made safe here and
	 * the values are reported. */
	interval = paliashdr->frames[frame].interval;
	if (!(interval > 0.0f))
		interval = 0.1f;

	ALIAS_MARK(va("pose: frame %d np %d iv %.3f", frame,
	              (int)paliashdr->frames[frame].numposes, paliashdr->frames[frame].interval));

	allow_lerp = r_lerpmodels.value && !(e->model->flags & MOD_NOLERP && r_lerpmodels.value < 2);

	if (e->lerpflags & LERP_EXPLICIT)
	{
		int frame2 = e->lerp.snap.frame2;
		float frac = e->lerp.snap.lerpfrac;

		if ((frame2 >= paliashdr->numframes) || (frame2 < 0))
			frame2 = 0;

		ALIAS_MARK("pose: explicit");

		if (!allow_lerp)
		{
			int selected = frac > 0.5f ? frame2 : frame;
			int selectedposes = paliashdr->frames[selected].numposes;
			float selectedtime = e->lerp.snap.time[frac > 0.5f ? 1 : 0];
			float selectedinterval = paliashdr->frames[selected].interval;
			int selectedpose = 0;
			if (selectedposes < 1) selectedposes = 1;
			if (!(selectedinterval > 0.0f)) selectedinterval = 0.1f;
			if (selectedtime < 0.0f) selectedtime = 0.0f;
			if (selectedposes > 1)
				selectedpose = (int)(selectedtime / selectedinterval) % selectedposes;
			lerpdata->pose1 = lerpdata->pose2 = paliashdr->frames[selected].firstpose + selectedpose;
			lerpdata->blend = 1.0f;
		}
		else
		{
		float time = cl.time;
		if (paliashdr->frames[(frac > 0.5)?frame2:frame].numposes > 1)
		{	//our stronger sequence is a framegroup, but we can only do two-way blends.
			if (frac > 0.5)
			{
				frame = frame2;
				time = e->lerp.snap.time[1];
			}
			else
				time = e->lerp.snap.time[0];

			if (time < 0)
				time = 0;	//just in case...
			frac = (time / interval);
			posenum = (int)frac;
			lerpdata->blend = (frac - posenum);

			posenum += paliashdr->frames[frame].firstpose;
			numposes = paliashdr->frames[frame].numposes;
			if (numposes < 1)
				numposes = 1;   /* % 0 would be an exception, not a crash message */

			lerpdata->pose1 = (posenum)%numposes;
			lerpdata->pose2 = (posenum+1)%numposes;
		}
		else
		{
			int np1 = paliashdr->frames[frame].numposes;
			int np2 = paliashdr->frames[frame2].numposes;
			float iv1 = paliashdr->frames[frame].interval;
			float iv2 = paliashdr->frames[frame2].interval;

			if (np1 < 1) np1 = 1;
			if (np2 < 1) np2 = 1;
			if (!(iv1 > 0.0f)) iv1 = 0.1f;
			if (!(iv2 > 0.0f)) iv2 = 0.1f;

			lerpdata->blend = frac;

			lerpdata->pose1 = paliashdr->frames[frame].firstpose;
			lerpdata->pose1 += (unsigned int)(e->lerp.snap.time[0]/iv1) % np1;

			lerpdata->pose2 = paliashdr->frames[frame2].firstpose;
			lerpdata->pose2 += (unsigned int)(e->lerp.snap.time[1]/iv2) % np2;
		}
		}
	}
	else
	{
		ALIAS_MARK("pose: normal");

		posenum = paliashdr->frames[frame].firstpose;
		numposes = paliashdr->frames[frame].numposes;
		if (numposes < 1)
			numposes = 1;   /* a frame with no poses would divide by zero below */

		if (numposes > 1)
		{
			float time = cl.time + e->syncbase;	//Spike: Readded syncbase
			if (time < 0)
				time = 0;	//just in case...
			e->lerp.state.lerptime = interval;	//FIXME: no per-frame intervals
			posenum += (int)(time / e->lerp.state.lerptime) % numposes;
		}
		else if (paliashdr->poseverttype == PV_KMD_SKELETAL)
		{
			int pose_delta = posenum - e->lerp.state.currentpose;
			if (pose_delta < 0)
				pose_delta = -pose_delta;
			/* Logical SKL7 frames are one pose each. Preserve their exported
			 * frame duration, scaling by skipped indices when snapshots arrive
			 * slower than the authored animation. A large jump is a sequence
			 * change (e.g. draw -> idle), not a long interpolation. */
			if (pose_delta < 1 || pose_delta > paliashdr->numframes / 2)
				pose_delta = 1;
			e->lerp.state.lerptime = interval * pose_delta;
		}
		else
			e->lerp.state.lerptime = 0.1;

		if (e->lerpflags & LERP_WRESET) // woods #wplerp weapon change reset
		{
			e->lerp.state.lerpstart = 0;
			e->lerp.state.previouspose = 0;
			e->lerp.state.currentpose = 0;
			e->lerpflags -= LERP_WRESET;
		}

		if (e->lerpflags & LERP_RESETANIM) //kill any lerp in progress
		{
			e->lerp.state.lerpstart = 0;
			e->lerp.state.previouspose = posenum;
			e->lerp.state.currentpose = posenum;
			e->lerpflags -= LERP_RESETANIM;
		}
		else if (e->lerp.state.currentpose != posenum) // pose changed, start new lerp
		{
			if (e->lerpflags & LERP_RESETANIM2) //defer lerping one more time
			{
				e->lerp.state.lerpstart = 0;
				e->lerp.state.previouspose = posenum;
				e->lerp.state.currentpose = posenum;
				e->lerpflags -= LERP_RESETANIM2;
			}
			else
			{
				e->lerp.state.lerpstart = cl.time;
				e->lerp.state.previouspose = e->lerp.state.currentpose;
				e->lerp.state.currentpose = posenum;
			}
		}

		//set up values
		if (allow_lerp) // r_lerpmodels also gates explicit CSQC lerp data
		{
			float s = (cls.demoplayback && cls.demospeed < 0.f) ? -1.f : 1.f; // woods (iw) #democontrols
			if (e->lerpflags & LERP_FINISH && numposes == 1)
				lerpdata->blend = CLAMP (0.0f, (float)(cl.time - e->lerp.state.lerpstart) / (e->lerpfinish - e->lerp.state.lerpstart), 1.0f);
			else
				lerpdata->blend = CLAMP (0.0f, (float)(cl.time - e->lerp.state.lerpstart) / e->lerp.state.lerptime * s, 1.0f); // woods (iw) #democontrols
			lerpdata->pose1 = e->lerp.state.previouspose;
			lerpdata->pose2 = e->lerp.state.currentpose;
		}
		else //don't lerp
		{
			lerpdata->blend = 1;
			lerpdata->pose1 = posenum;
			lerpdata->pose2 = posenum;
		}
	}

	ALIAS_MARK(va("pose: p1 %d p2 %d blend %.2f", (int)lerpdata->pose1,
	              (int)lerpdata->pose2, (double)lerpdata->blend));

	/* The two arrays below are fixed at 256 poses.  A model that claims more
	 * would run off the stack frame and take the console with it, so the extra
	 * bones are simply not blended. */
	if (paliashdr->numbones > 256)
	{
		ALIAS_MARK(va("pose: too many bones (%d)", (int)paliashdr->numbones));
		paliashdr->numbones = 256;
	}

	if (paliashdr->numboneposes)
	{
		static bonepose_t inverted[256];
		bonepose_t lerpbones[256], l;
		int b, j;
		const boneinfo_t *bi = (const boneinfo_t *)((byte*)paliashdr + paliashdr->boneinfo);
		const bonepose_t *p1 = (const bonepose_t *)((byte*)paliashdr + paliashdr->boneposedata) + lerpdata->pose1*paliashdr->numbones;
		const bonepose_t *p2 = (const bonepose_t *)((byte*)paliashdr + paliashdr->boneposedata) + lerpdata->pose2*paliashdr->numbones;
		float w2 = lerpdata->blend;
		float w1 = 1-w2;
		for (b = 0; b < paliashdr->numbones; b++, p1++, p2++)
		{
			//interpolate it
			for (j = 0; j < 12; j++)
				l.mat[j] = p1->mat[j]*w1 + p2->mat[j]*w2;
			//concat it onto the parent (relative->abs)
			if (bi[b].parent < 0)
				memcpy(lerpbones[b].mat, l.mat, sizeof(l.mat));
			else
				R_ConcatTransforms((void*)lerpbones[bi[b].parent].mat, (void*)l.mat, (void*)lerpbones[b].mat);
			//and finally invert it
			R_ConcatTransforms((void*)lerpbones[b].mat, (void*)bi[b].inverse.mat, (void*)inverted[b].mat);
		}
		lerpdata->bonestate = inverted;	//and now we can use it.
	}
	else
		lerpdata->bonestate = NULL;

	ALIAS_MARK("pose: done");
}

/*
=================
R_SetupEntityTransform -- johnfitz -- set up transform part of lerpdata
=================
*/
void R_SetupEntityTransform (entity_t *e, lerpdata_t *lerpdata)
{
	float blend;
	vec3_t d;
	int i;

	ALIAS_MARK("xform: enter");

	// if LERP_RESETMOVE, kill any lerps in progress
	if (e->lerpflags & LERP_RESETMOVE)
	{
		e->movelerpstart = 0;
		VectorCopy (e->origin, e->previousorigin);
		VectorCopy (e->origin, e->currentorigin);
		VectorCopy (e->angles, e->previousangles);
		VectorCopy (e->angles, e->currentangles);
		e->lerpflags -= LERP_RESETMOVE;
	}
	else if (!VectorCompare (e->origin, e->currentorigin) || !VectorCompare (e->angles, e->currentangles)) // origin/angles changed, start new lerp
	{
		e->movelerpstart = cl.time;
		VectorCopy (e->currentorigin, e->previousorigin);
		VectorCopy (e->origin,  e->currentorigin);
		VectorCopy (e->currentangles, e->previousangles);
		VectorCopy (e->angles,  e->currentangles);
	}

	//set up values
	if (r_lerpmove.value && e != &cl.viewent && e->lerpflags & LERP_MOVESTEP)
	{
		float s = (cls.demoplayback && cls.demospeed < 0.f) ? -1.f : 1.f; // woods (iw) #democontrols
		if (e->lerpflags & LERP_FINISH)
			blend = CLAMP (0.0f, (float)(cl.time - e->movelerpstart) / (e->lerpfinish - e->movelerpstart), 1.0f);
		else
			blend = CLAMP (0.0f, (float)(cl.time - e->movelerpstart) / 0.1f * s, 1.0f); // woods (iw) #democontrols

		//translation
		VectorSubtract (e->currentorigin, e->previousorigin, d);
		lerpdata->origin[0] = e->previousorigin[0] + d[0] * blend;
		lerpdata->origin[1] = e->previousorigin[1] + d[1] * blend;
		lerpdata->origin[2] = e->previousorigin[2] + d[2] * blend;

		//rotation
		VectorSubtract (e->currentangles, e->previousangles, d);
		for (i = 0; i < 3; i++)
		{
			if (d[i] > 180)  d[i] -= 360;
			if (d[i] < -180) d[i] += 360;
		}
		lerpdata->angles[0] = e->previousangles[0] + d[0] * blend;
		lerpdata->angles[1] = e->previousangles[1] + d[1] * blend;
		lerpdata->angles[2] = e->previousangles[2] + d[2] * blend;
	}
	else //don't lerp
	{
		VectorCopy (e->origin, lerpdata->origin);
		VectorCopy (e->angles, lerpdata->angles);
	}
	lerpdata->origin[2] += CL_EntitySkateLift(e);

	ALIAS_MARK("xform: done");
}

/*
=================
R_SetupAliasLighting -- johnfitz -- broken out from R_DrawAliasModel and rewritten
=================
*/
void R_SetupAliasLighting (entity_t	*e)
{
	vec3_t		dist;
	float		add;
	int			i;
	int		quantizedangle;
	float		radiansangle;
	float		*origin;

	plcolour_t dhvalue = CL_PLColours_Parse(cl_damagehuecolor.string); // woods #damage
	byte* dhuecolor = CL_PLColours_ToRGB(&dhvalue); // woods #damage

	if (!r_refdef.drawworld)
		lightcolor[0] = lightcolor[1] = lightcolor[2] = 255;
	else
	{
		if (e->eflags & EFLAGS_VIEWMODEL)
		{
			origin = r_refdef.vieworg;
			R_LightPoint (origin);
		}
		else
		{
			origin = e->origin;
			// if the initial trace is completely black, try again from above
			// this helps with models whose origin is slightly below ground level
			// (e.g. some of the candles in the DOTM start map)
			if (!R_LightPoint (origin))
			{
				vec3_t		lpos;
				VectorCopy (origin, lpos);
				lpos[2] += e->model->maxs[2] * 0.5f;
				R_LightPoint (lpos);
			}
		}

		//add dlights
		for (i=0 ; i<MAX_DLIGHTS ; i++)
		{
			if (cl_dlights[i].die >= cl.time || (cl_dlights[i].spawn > cl.mtime[0] && cls.demoplayback)) // woods (iw) #democontrols
			{
				VectorSubtract (origin, cl_dlights[i].origin, dist);
				add = cl_dlights[i].radius - VectorLength(dist);
				if (add > 0)
					VectorMA (lightcolor, add, cl_dlights[i].color, lightcolor);
			}
		}
		
		// woods #dedat -- for models on _list:  1 = greyscale: keep brightness, no hue, 2 = white-full: force` neutral shading
		// viewmodel handling: -1 = greyscale for all models except viewmodels, -2 = greyscale for viewmodels, white-full for all other models

		if (r_model_light_desat.value && e->model)
		{
			int desat_val = (int)r_model_light_desat.value;
			qboolean listed = nameInList(r_model_light_desat_list.string, e->model->name);

			/*  +1 / +2 → only models in list
			 *  -1 / -2 → list OR the view-model                              */
			if ((desat_val > 0 && listed)
				|| (desat_val < 0 && (listed || e == &cl.viewent)))
			{
				int effect_type = 0;

				if (desat_val > 0)                       /* +1 | +2 */
					effect_type = desat_val;
				else if (desat_val == -1 && e != &cl.viewent)
					effect_type = 1;                       /* world greyscale */
				else if (desat_val == -2)
					effect_type = (e == &cl.viewent) ? 1   /* view-model grey */
					: 2;   /* others white   */

				if (effect_type)
		{
					switch (effect_type)
			{
					case 1: {   /* greyscale: drop hue, keep intensity */
						float intensity = (lightcolor[0] + lightcolor[1] + lightcolor[2]) * (1.0f / 3.0f);
						lightcolor[0] = lightcolor[1] = lightcolor[2] = intensity;
						break;
			}
					case 2:      /* white full-bright */
						lightcolor[0] = lightcolor[1] = lightcolor[2] = 255.0f;
						break;
		}
				}
			}
		}

		// minimum light value on gun (24)
		if (e->eflags & EFLAGS_VIEWMODEL)
		{
			add = 72.0f - (lightcolor[0] + lightcolor[1] + lightcolor[2]);
				if (add > 0.0f)
				{
					lightcolor[0] += add / 3.0f;
					lightcolor[1] += add / 3.0f;
					lightcolor[2] += add / 3.0f;
				}
			}

		// minimum light value on players (8)
		if (e > cl.entities && e <= cl.entities + cl.maxclients)
			{
			add = 24.0f - (lightcolor[0] + lightcolor[1] + lightcolor[2]);
				if (add > 0.0f)
				{
					lightcolor[0] += add / 3.0f;
					lightcolor[1] += add / 3.0f;
					lightcolor[2] += add / 3.0f;
				}
			}
		}
	
	// begin woods for hue damage taken #damage

	if (cl.time <= cl.faceanimtime && cl_damagehue.value)
		if (e == &cl.viewent)
		{
			{
 				lightcolor[0] = dhuecolor[0];
				lightcolor[1] = dhuecolor[1];
				lightcolor[2] = dhuecolor[2];
			}
		}

	// end woods for damage taken

	// begin woods add hue to gun model with powerups, simple #powershell value of 1 to 2

	if (!(cl.time <= cl.faceanimtime && cl_damagehue.value))
	{
		if (r_coloredpowerupglow.value && gl_powerupshells.value)
		{
			if (e == &cl.viewent && (cl.items & (IT_QUAD | IT_INVULNERABILITY)))
			{
			float alpha;
				float t;

			if (gl_powerupshells.value <= 1.0f)
			{
				if (shelltexture)
				{
					// Original behavior for shell effect
						alpha = 0.95f;
				}
				else
				{
						// Treat 0..1 similarly to 1..2 for non-shell
						t = CLAMP(gl_powerupshells.value, 0.0f, 1.0f);
					alpha = t * t * (3.0f - 2.0f * t);
				}
			}
				else
			{
					// Map 1..2 -> 0..1 then ease
					t = CLAMP((gl_powerupshells.value - 1.0f) / (2.0f - 1.0f), 0.0f, 1.0f);
					alpha = t * t * (3.0f - 2.0f * t);
				}

				{
					const float kmax = 5.0f;
					float alpha_knob = CLAMP(0.0f, gl_powerupshells_alpha.value, 1.0f);
					float k = alpha_knob * kmax;
					float a = CLAMP(alpha, 0.0f, 1.0f);
					alpha = 1.0f - powf(1.0f - a, k);
			}

				// Pick a single tint to apply (no triple-blend)
				vec3_t tint = { 0, 0, 0 };
				if ((cl.items & (IT_QUAD | IT_INVULNERABILITY)) == (IT_QUAD | IT_INVULNERABILITY))
				{
					// both
					tint[0] = 211.0f; tint[1] = 113.0f; tint[2] = 194.0f;
				}
				else if (cl.items & IT_QUAD)
				{
					// quad
					tint[0] = 50.0f; tint[1] = 50.0f; tint[2] = 121.0f;
				}
				else
				{
					// invulnerability
					tint[0] = 131.0f; tint[1] = 73.0f; tint[2] = 73.0f;
				}

				// Blend toward tint in RGB
				lightcolor[0] = lightcolor[0] * (1.0f - alpha) + tint[0] * alpha;
				lightcolor[1] = lightcolor[1] * (1.0f - alpha) + tint[1] * alpha;
				lightcolor[2] = lightcolor[2] * (1.0f - alpha) + tint[2] * alpha;

				// Saturation push around luma. Reuse k derived from alpha knob (k=alpha*5).
				{
					const float kmax = 5.0f;
					float alpha_knob = CLAMP(0.0f, gl_powerupshells_alpha.value, 1.0f);
					float k = alpha_knob * kmax;
					float Y = 0.299f * lightcolor[0] + 0.587f * lightcolor[1] + 0.114f * lightcolor[2];
					float satmul = 1.0f + (k - 1.0f);

					lightcolor[0] = Y + (lightcolor[0] - Y) * satmul;
					lightcolor[1] = Y + (lightcolor[1] - Y) * satmul;
					lightcolor[2] = Y + (lightcolor[2] - Y) * satmul;

					lightcolor[0] = CLAMP(0.0f, lightcolor[0], 255.0f);
					lightcolor[1] = CLAMP(0.0f, lightcolor[1], 255.0f);
					lightcolor[2] = CLAMP(0.0f, lightcolor[2], 255.0f);
				}
				}
		}
	}

	// end woods add hue to gun model with powerups

	// clamp lighting so it doesn't overbright as much (96)
	if (overbright)
	{
		add = 288.0f / (lightcolor[0] + lightcolor[1] + lightcolor[2]);
		if (add < 1.0f)
			VectorScale(lightcolor, add, lightcolor);
	}

	//hack up the brightness when fullbrights but no overbrights (256)
	if (gl_fullbrights.value && !gl_overbright_models.value)
		if (e->model->flags & MOD_FBRIGHTHACK)
		{
			lightcolor[0] = 256.0f;
			lightcolor[1] = 256.0f;
			lightcolor[2] = 256.0f;
		}

	quantizedangle = ((int)(e->angles[1] * (SHADEDOT_QUANT / 360.0))) & (SHADEDOT_QUANT - 1);

//ericw -- shadevector is passed to the shader to compute shadedots inside the
//shader, see GLAlias_CreateShaders()
	radiansangle = (quantizedangle / 16.0) * 2.0 * 3.14159;
	shadevector[0] = cos(-radiansangle);
	shadevector[1] = sin(-radiansangle);
	shadevector[2] = 1;
	VectorNormalize(shadevector);
//ericw --

	shadedots = r_avertexnormal_dots[quantizedangle];
	VectorScale (lightcolor, 1.0f / 200.0f, lightcolor);

	lightcolor[0] *= e->netstate.colormod[0] / 32.0;
	lightcolor[1] *= e->netstate.colormod[1] / 32.0;
	lightcolor[2] *= e->netstate.colormod[2] / 32.0;
}




/*
=================
R_DrawAliasModel -- johnfitz -- almost completely rewritten
=================
*/

void R_DrawAliasModel(entity_t* e)
{
	aliasglsl_t *glsl;
	aliashdr_t	*paliashdr;
	int		anim, skinnum;
	struct skintextures_s tex;
	lerpdata_t	lerpdata;
	qboolean	alphatest = !!(e->model->flags & MF_HOLEY);
	int surf;
	float		fovscale = 1.0f;
	qmodel_t* clmodel = currententity->model;   // woods lightning alpha #lightalpha & doubleeyes 
	float		model_matrix[16];

	//
	// setup pose/lerp data -- do it first so we don't miss updates due to culling
	//
	paliashdr = (aliashdr_t *)Mod_Extradata (e->model);
	ALIAS_MARK(va("alias: %s%s", e->model->name,
	              paliashdr ? "" : "  [no extradata -- model cache full?]"));
	if (!paliashdr)
		return;	/* the model never made it into the cache: nothing to draw with */

	R_SetupAliasFrame (paliashdr, e, &lerpdata);
	R_SetupEntityTransform (e, &lerpdata);
	ALIAS_MARK("alias: pose");

	glsl = &r_alias_glsl[((paliashdr->poseverttype == PV_IQM ||
	                        paliashdr->poseverttype == PV_KMD_SKELETAL) &&
	                       lerpdata.bonestate) ? ALIAS_GLSL_SKELETAL : ALIAS_GLSL_BASIC];

	if (lerpdata.pose1 == lerpdata.pose2)
		lerpdata.blend = 0.f;

	if (e->eflags & EFLAGS_VIEWMODEL)
	{
		if (skyroom_drawing)
			return;

		glPushMatrix();
		glLoadIdentity();
		glRotatef(-90, 1, 0, 0);
		glRotatef(90, 0, 0, 1);

		glDepthRange(0, 0.3);

		if (r_refdef.basefov > 90.f && cl_gun_fovscale.value)
		{
			fovscale = tan(r_refdef.basefov * (0.5f * M_PI / 180.f));
			fovscale = 1.f + (fovscale - 1.f) * cl_gun_fovscale.value;
		}

		// Тут ты можешь сдвинуть Z, не используя vpn
		lerpdata.origin[0] += cl_gun_x.value * paliashdr->scale[0] * fovscale;
		lerpdata.origin[1] += cl_gun_y.value * paliashdr->scale[1] * fovscale;
		lerpdata.origin[2] += (cl_gun_z.value + 5.0f) * paliashdr->scale[2]; // тут Z-смещение

		glPushMatrix();
		glLoadIdentity();
		glRotatef(-90, 1, 0, 0);
		glRotatef(90, 0, 0, 1);

		glDepthRange(0, 0.3);
	}
	else
	{
		//
		// cull it
		//
		if (R_CullModelForEntity(e))
			return;

		//
		// transform it
		//
		
		glPushMatrix ();
	}

	//R_EntityMatrix (model_matrix, lerpdata.origin, lerpdata.angles, e->scale);
	//ApplyTranslation(model_matrix, paliashdr->scale_origin[0], paliashdr->scale_origin[1] * fovscale, paliashdr->scale_origin[2] * fovscale);
	//ApplyScale(model_matrix, paliashdr->scale[0], paliashdr->scale[1] * fovscale, paliashdr->scale[2] * fovscale);

	R_RotateForEntity (lerpdata.origin, lerpdata.angles, e->netstate.scale);

	// woods added doubleeyes (MH)

	if (!strcmp(clmodel->name, "progs/eyes.mdl") /*&& gl_doubleeyes.value*/)
	{	// gl_doubleeyes fix by mh Tue Sep 25, 2012 5:00 pm 
	// scaling factor - gl_doubleeyes 0 = unscaled, gl_doubleeyes 1 = 2x
		float sc = 1 + 1.0f;

		// offsets for eyes.mdl derived by taking the scaled midpoint of all verts in the mdl
		// you may wish to calculate these at load time rather than hard-code them in the engine
		float ofs[3] = { -0.13172054 * 1, -0.078105450 * 1, 25.347622 * 1 };

		// matrix for scaling and positioning the eyes
		float eyematrix[16] = { sc, 0, 0, 0, 0, sc, 0, 0, 0, 0, sc, 0, -ofs[0], -ofs[1], -ofs[2], 1 };

		// and fix things up
		glMultMatrixf(eyematrix);

		glTranslatef(paliashdr->scale_origin[0] * fovscale, paliashdr->scale_origin[1], paliashdr->scale_origin[2]); // woods
		glScalef(paliashdr->scale[0] * fovscale, paliashdr->scale[1], paliashdr->scale[2]);
	}
	else
	{
		glTranslatef(paliashdr->scale_origin[0] * fovscale, paliashdr->scale_origin[1], paliashdr->scale_origin[2]); // woods
		glScalef(paliashdr->scale[0] * fovscale, paliashdr->scale[1], paliashdr->scale[2]);
	}

	// end double eyes / woods

	if (!strcmp(clmodel->name, "progs/bolt2.mdl"))   // woods for lighting alpha #lightalpha
		currententity->alpha = ENTALPHA_ENCODE(gl_lightning_alpha.value); 
	
	//
	// random stuff
	//
	if (gl_smoothmodels.value && !r_drawflat_cheatsafe)
		glShadeModel (GL_SMOOTH);
	if (gl_affinemodels.value)
		glHint (GL_PERSPECTIVE_CORRECTION_HINT, GL_FASTEST);
	overbright = gl_overbright_models.value;
	shading = true;

	//
	// set up for alpha blending
	//
	if (r_drawflat_cheatsafe || r_lightmap_cheatsafe) //no alpha in drawflat or lightmap mode
		entalpha = 1;
	else
		entalpha = ENTALPHA_DECODE(e->alpha);
	if (entalpha == 0)
		goto cleanup;
	if (entalpha < 1)
	{
		if (!gl_texture_env_combine) overbright = false; //overbright can't be done in a single pass without combiners
		glDepthMask(GL_FALSE);
		glEnable(GL_BLEND);
	}
	else if (alphatest)
		glEnable (GL_ALPHA_TEST);
	if (e->effects & EF_ADDITIVE)
	{
		glBlendFunc (GL_SRC_ALPHA, GL_ONE);
		glEnable(GL_BLEND);
	}

	//
	// set up lighting
	//
	ALIAS_MARK("alias: lighting");
	R_SetupAliasLighting (e);

	for(surf=0;;surf++)
	{
		ALIAS_MARK(va("alias: surf %d", surf));
		rs_aliaspolys += paliashdr->numtris;

		//
		// set up textures
		//
		GL_DisableMultitexture();
		anim = (int)(cl.time*10) & 3;
		skinnum = e->skinnum;
		if ((skinnum >= paliashdr->numskins) || (skinnum < 0))
		{
			Con_DPrintf ("R_DrawAliasModel: no such skin # %d for '%s'\n", skinnum, e->model->name);
			// ericw -- display skin 0 for winquake compatibility
			skinnum = 0;
		}
		if (paliashdr->numskins <= 0)
		{
			tex.base = tex.luma = tex.lower = tex.upper = NULL; // NULL will give the checkerboard texture
		}
		else
			tex = paliashdr->textures[skinnum][anim];
		if (!gl_nocolors.value)
		{
			if (e->eflags & EFLAGS_COLOURMAPPED)
			{	//support for dp's self.colormap = 4096 | top*16 | bottom; thing (solves corpses changing colours, can't handle rich colours though)
				if (tex.base && tex.base->source_format == SRC_INDEXED && !tex.upper && !tex.lower)
				{
					struct gltexture_s *t = TexMgr_ColormapTexture(tex.base, CL_PLColours_FromLegacy(e->netstate.colormap&15), CL_PLColours_FromLegacy(e->netstate.colormap>>4));
					if (t)
						tex.base = t;
				}
			}
			else if (e->netstate.colormap>=1&&e->netstate.colormap<=cl.maxclients && !CL_IsSkateBoard(e))
			{	//despite being able to handle _shirt+_pants textures in our glsl, we still prefer to generate per-player textures.
				//1) works with non-glsl.
				//2) preserves the weird non-linear ranges.
				//3) ... and without breaking those ranges on models that are NOT colourmapped (the lower's remapped range is the worst of the non-linear ranges, so would make too many models ugly).
				//so we only use the shirt+pans stuff when using external textures
				//on the plus side, we do use a lookup so we don't break quakerally. csqc also benefits from not needing to worry about edict numbers.
				if (tex.base && tex.base->source_format == SRC_INDEXED && !tex.upper && !tex.lower)
				{
					scoreboard_t* sb = &cl.scores[e->netstate.colormap - 1];
					struct gltexture_s* t = NULL; // woods

					// woods force colors #enemycolors

					plcolour_t enemy = CL_PLColours_Parse(gl_enemycolor.string);
					plcolour_t team = CL_PLColours_Parse(gl_teamcolor.string);

					qboolean isTeamColorSet = strcmp(gl_teamcolor.string, "") != 0;
					qboolean isEnemyColorSet = strcmp(gl_enemycolor.string, "") != 0;
					qboolean isSamePants = sb->pants.basic == cl.scores[cl.viewentity - 1].pants.basic;
					qboolean isSelf = sb->userinfo == cl.scores[cl.viewentity - 1].userinfo;


					if ((isTeamColorSet || isEnemyColorSet) && !cls.demoplayback && !isSelf) // woods #enemycolors, do we run it?
					{
						if (isTeamColorSet && !isEnemyColorSet) // team color active, enemy blank
							t = isSamePants ? TexMgr_ColormapTexture(tex.base, team, team) : TexMgr_ColormapTexture(tex.base, sb->pants, sb->shirt);
						else if (!isTeamColorSet && isEnemyColorSet) // enemy color active, team blank
							t = !isSamePants ? TexMgr_ColormapTexture(tex.base, enemy, enemy) : TexMgr_ColormapTexture(tex.base, sb->pants, sb->shirt);
						else if (isTeamColorSet && isEnemyColorSet) // both enemy and team active
							t = !isSamePants ? TexMgr_ColormapTexture(tex.base, enemy, enemy) : TexMgr_ColormapTexture(tex.base, team, team);

						if (isEnemyColorSet && !cl.teamcolor[0]) // ffa, all players are enemies! 
							t = TexMgr_ColormapTexture(tex.base, enemy, enemy);
						else if (!isEnemyColorSet && !cl.teamcolor[0])
							t = TexMgr_ColormapTexture(tex.base, sb->pants, sb->shirt);
					}
					else // default case, no enemy or team colors on
						t = TexMgr_ColormapTexture(tex.base, sb->pants, sb->shirt);

					if (t)
						tex.base = t;
				}
			}
		}
		if (!gl_fullbrights.value)
			tex.luma = NULL;

		//
		// draw it
		//
		ALIAS_MARK("alias: draw");
		if (r_drawflat_cheatsafe)
		{
			glDisable (GL_TEXTURE_2D);
			GL_DrawAliasFrame (paliashdr, lerpdata);
			glEnable (GL_TEXTURE_2D);
			srand((int) (cl.time * 1000)); //restore randomness
		}
		else if (r_fullbright_cheatsafe)
		{
			GL_Bind (tex.base);
			shading = false;
			glColor4f(1,1,1,entalpha);
			GL_DrawAliasFrame (paliashdr, lerpdata);
			if (tex.luma)
			{
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
				GL_Bind(tex.luma);
				glEnable(GL_BLEND);
				glBlendFunc (GL_ONE, GL_ONE);
				glDepthMask(GL_FALSE);
				glColor3f(entalpha,entalpha,entalpha);
				Fog_StartAdditive ();
				GL_DrawAliasFrame (paliashdr, lerpdata);
				Fog_StopAdditive ();
				glDepthMask(GL_TRUE);
				glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glDisable(GL_BLEND);
			}
		}
		else if (r_lightmap_cheatsafe)
		{
			glDisable (GL_TEXTURE_2D);
			shading = false;
			glColor3f(1,1,1);
			GL_DrawAliasFrame (paliashdr, lerpdata);
			glEnable (GL_TEXTURE_2D);
		}
	// call fast path if possible. if the shader compliation failed for some reason,
	// r_alias_program will be 0.
		else if (glsl->program != 0 && (paliashdr->numbones <= glsl->maxbones||!lerpdata.bonestate))
		{
			GL_DrawAliasFrame_GLSL (glsl, paliashdr, lerpdata, tex, e);
		}
		else if (overbright)
		{
			if  (gl_texture_env_combine && gl_mtexable && gl_texture_env_add && tex.luma) //case 1: everything in one pass
			{
				GL_Bind (tex.base);
				glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE_EXT);
				glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB_EXT, GL_MODULATE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB_EXT, GL_TEXTURE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB_EXT, GL_PRIMARY_COLOR_EXT);
				glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_EXT, 2.0f);
				GL_EnableMultitexture(); // selects TEXTURE1
				GL_Bind (tex.luma);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
//				glEnable(GL_BLEND);
				GL_DrawAliasFrame (paliashdr, lerpdata);
//				glDisable(GL_BLEND);
				GL_DisableMultitexture();
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
			}
			else if (gl_texture_env_combine) //case 2: overbright in one pass, then fullbright pass
			{
			// first pass
				GL_Bind(tex.base);
				glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_COMBINE_EXT);
				glTexEnvi(GL_TEXTURE_ENV, GL_COMBINE_RGB_EXT, GL_MODULATE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE0_RGB_EXT, GL_TEXTURE);
				glTexEnvi(GL_TEXTURE_ENV, GL_SOURCE1_RGB_EXT, GL_PRIMARY_COLOR_EXT);
				glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_EXT, 2.0f);
				GL_DrawAliasFrame (paliashdr, lerpdata);
				glTexEnvf(GL_TEXTURE_ENV, GL_RGB_SCALE_EXT, 1.0f);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
			// second pass
				if (tex.luma)
				{
					glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
					GL_Bind(tex.luma);
					glEnable(GL_BLEND);
					glBlendFunc (GL_ONE, GL_ONE);
					glDepthMask(GL_FALSE);
					shading = false;
					glColor3f(entalpha,entalpha,entalpha);
					Fog_StartAdditive ();
					GL_DrawAliasFrame (paliashdr, lerpdata);
					Fog_StopAdditive ();
					glDepthMask(GL_TRUE);
					glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
					glDisable(GL_BLEND);
					glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
				}
			}
			else //case 3: overbright in two passes, then fullbright pass
			{
			// first pass
				GL_Bind(tex.base);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
				GL_DrawAliasFrame (paliashdr, lerpdata);
			// second pass -- additive with black fog, to double the object colors but not the fog color
				glEnable(GL_BLEND);
				glBlendFunc (GL_ONE, GL_ONE);
				glDepthMask(GL_FALSE);
				Fog_StartAdditive ();
				GL_DrawAliasFrame (paliashdr, lerpdata);
				Fog_StopAdditive ();
				glDepthMask(GL_TRUE);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
				glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
				glDisable(GL_BLEND);
			// third pass
				if (tex.luma)
				{
					glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
					GL_Bind(tex.luma);
					glEnable(GL_BLEND);
					glBlendFunc (GL_ONE, GL_ONE);
					glDepthMask(GL_FALSE);
					shading = false;
					glColor3f(entalpha,entalpha,entalpha);
					Fog_StartAdditive ();
					GL_DrawAliasFrame (paliashdr, lerpdata);
					Fog_StopAdditive ();
					glDepthMask(GL_TRUE);
					glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
					glDisable(GL_BLEND);
					glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
				}
			}
		}
		else
		{
			if (gl_mtexable && gl_texture_env_add && tex.luma) //case 4: fullbright mask using multitexture
			{
				GL_DisableMultitexture(); // selects TEXTURE0
				GL_Bind (tex.base);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
				GL_EnableMultitexture(); // selects TEXTURE1
				GL_Bind (tex.luma);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_ADD);
				glEnable(GL_BLEND);
				GL_DrawAliasFrame (paliashdr, lerpdata);
				glDisable(GL_BLEND);
				GL_DisableMultitexture();
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
			}
			else //case 5: fullbright mask without multitexture
			{
			// first pass
				GL_Bind(tex.base);
				glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
				GL_DrawAliasFrame (paliashdr, lerpdata);
			// second pass
				if (tex.luma)
				{
					GL_Bind(tex.luma);
					glEnable(GL_BLEND);
					glBlendFunc (GL_ONE, GL_ONE);
					glDepthMask(GL_FALSE);
					shading = false;
					glColor3f(entalpha,entalpha,entalpha);
					Fog_StartAdditive ();
					GL_DrawAliasFrame (paliashdr, lerpdata);
					Fog_StopAdditive ();
					glDepthMask(GL_TRUE);
					glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
					glDisable(GL_BLEND);
				}
			}
		}
		if (!paliashdr->nextsurface)
			break;
		paliashdr = (aliashdr_t*)((byte*)paliashdr + paliashdr->nextsurface);
	}

cleanup:
	ALIAS_MARK("alias: cleanup");
	glTexEnvf(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_REPLACE);
	glHint (GL_PERSPECTIVE_CORRECTION_HINT, GL_NICEST);
	glShadeModel (GL_FLAT);
	glDepthMask(GL_TRUE);
	glDisable(GL_BLEND);
	if (alphatest)
		glDisable (GL_ALPHA_TEST);
	glColor3f(1,1,1);
	if (e->eflags & EFLAGS_VIEWMODEL)
		glDepthRange (0, 1);
	if (e->effects & EF_ADDITIVE)
		glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	if (gl_mtexable)
		GL_SelectTexture (GL_TEXTURE0_ARB);
	glPopMatrix ();
}

//johnfitz -- values for shadow matrix
#define SHADOW_SKEW_X -0.7 //skew along x axis. -0.7 to mimic glquake shadows
#define SHADOW_SKEW_Y 0 //skew along y axis. 0 to mimic glquake shadows
#define SHADOW_VSCALE 0 //0=completely flat
#define SHADOW_HEIGHT 0.1 //how far above the floor to render the shadow
//johnfitz

#define SHADOW_COMPUTED (1 << 0) // woods #shadow
#define SHADOW_VALID    (1 << 1) // woods #shadow

qboolean GL_DrawAliasShadowCheck (entity_t* e) // woods check for shadows not on the ground (ultrav quad, ctf2m8 quad, etc) #shadow
{
	const float shadowRadius = 55.0f;  // Distance from the entity to cast the shadow
	const float traceDistance = 50.0f; // How far down to trace

	vec3_t start, end, impact;

	VectorCopy(e->origin, start); // Set the starting point as the entity's origin shifted based on SHADOW_SKEW_X (westward in this case)
	start[0] += SHADOW_SKEW_X * shadowRadius; // Skew along x-axis (westward)

	VectorCopy(start, end); // Set the ending point directly below the starting point
	end[2] -= traceDistance;  // Trace directly downwards

	TraceLine(start, end, 0, impact); // Perform the trace to check if there's ground below

	if (VectorCompare(impact, end)) // If the trace hits the maximum distance, there is no ground, so no shadow
	{
		e->shadow_state |= SHADOW_COMPUTED;  // Mark as computed
		e->shadow_state &= ~SHADOW_VALID;    // Shadow is not valid
		return false;  // No ground detected, skip shadow
	}

	e->shadow_state |= (SHADOW_COMPUTED | SHADOW_VALID);  // Mark as computed and valid
	return true;
}

/*
=============
GL_DrawAliasShadow -- johnfitz -- rewritten

TODO: orient shadow onto "lightplane" (a global mplane_t*)
=============
*/
void GL_DrawAliasShadow (entity_t *e)
{
	float	shadowmatrix[16] = {1,				0,				0,				0,
								0,				1,				0,				0,
								SHADOW_SKEW_X,	SHADOW_SKEW_Y,	SHADOW_VSCALE,	0,
								0,				0,				SHADOW_HEIGHT,	1};
	float		lheight;
	aliashdr_t	*paliashdr;
	lerpdata_t	lerpdata;
	float shade; // woods (R00k) : fade light based on ambientlight

	if (R_CullModelForEntity(e))
		return;

	if (e == &cl.viewent || e->effects & EF_NOSHADOW || e->model->flags & MOD_NOSHADOW)
		return;

	entalpha = ENTALPHA_DECODE(e->alpha);
	if (entalpha < 1) return; // woods no shadows on transparent entities

	if (r_shadows_groundcheck.value && e->model->flags & EF_ROTATE) // woods #shadow
	{
		if (!(e->shadow_state & SHADOW_COMPUTED))
			GL_DrawAliasShadowCheck(e);

		if (!(e->shadow_state & SHADOW_VALID))
			return;
	}

	paliashdr = (aliashdr_t *)Mod_Extradata (e->model);
	R_SetupAliasFrame (paliashdr, e, &lerpdata);
	R_SetupEntityTransform (e, &lerpdata);
	R_LightPoint (e->origin);
	shade = (((lightcolor[0] + lightcolor[1] + lightcolor[2]) / 3) / 128); // woods (R00k) : fade light based on ambientlight
	lheight = currententity->origin[2] + CL_EntitySkateLift(currententity) - lightspot[2];

// set up matrix
	glPushMatrix ();
	glTranslatef (lerpdata.origin[0],  lerpdata.origin[1],  lerpdata.origin[2]);
	glTranslatef (0,0,-lheight);
	glMultMatrixf (shadowmatrix);
	glTranslatef (0,0,lheight);
	glRotatef (lerpdata.angles[1],  0, 0, 1);
	glRotatef (-lerpdata.angles[0],  0, 1, 0);
	glRotatef (lerpdata.angles[2],  1, 0, 0);
	glTranslatef (paliashdr->scale_origin[0], paliashdr->scale_origin[1], paliashdr->scale_origin[2]);
	glScalef (paliashdr->scale[0], paliashdr->scale[1], paliashdr->scale[2]);

// draw it
	glDepthMask(GL_FALSE);
	glEnable (GL_BLEND);
	GL_DisableMultitexture ();
	glDisable (GL_TEXTURE_2D);
	shading = false;
	glColor4f(0,0,0,entalpha * shade * r_shadows.value); // woods (R00k) : fade light based on ambientlight
	GL_DrawAliasFrame (paliashdr, lerpdata);
	glEnable (GL_TEXTURE_2D);
	glDisable (GL_BLEND);
	glDepthMask(GL_TRUE);

//clean up
	glPopMatrix ();
}

/*
=================
R_DrawAliasModel_ShowTris -- johnfitz
=================
*/
void R_DrawAliasModel_ShowTris (entity_t *e)
{
	aliashdr_t	*paliashdr;
	lerpdata_t	lerpdata;
	float	fovscale = 1.0f;

	if (R_CullModelForEntity(e))
		return;

	paliashdr = (aliashdr_t *)Mod_Extradata (e->model);
	R_SetupAliasFrame (paliashdr, e, &lerpdata);
	R_SetupEntityTransform (e, &lerpdata);

	if (e == &cl.viewent && r_refdef.basefov > 90.f && cl_gun_fovscale.value)
		fovscale = 1.0f / tan(DEG2RAD(r_refdef.basefov / 2.0)) / cl_gun_fovscale.value;

	glPushMatrix ();
	R_RotateForEntity (lerpdata.origin,lerpdata.angles, e->netstate.scale);
	glTranslatef(paliashdr->scale_origin[0] * fovscale, paliashdr->scale_origin[1], paliashdr->scale_origin[2]);
	glScalef(paliashdr->scale[0] * fovscale, paliashdr->scale[1], paliashdr->scale[2]);

	shading = false;
	glColor3f(1,1,1);
	GL_DrawAliasFrame (paliashdr, lerpdata);

	glPopMatrix ();
}

