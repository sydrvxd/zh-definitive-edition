/*
**	Definitive Edition: Light for every pixel, shadows of the sun with a shadow map, light of explosions on the ground and
**	natural darkness in corners. The shaders are in D3D11SceneLight.cpp. The values for other parts of the picture (sun, shadow map,
**	lamps, wind) are in GraphicsDriver/SceneShared.h, the matching shader include is D3D11/Include/SceneSharedHlsl.h.
*/
#pragma once

class RTS3DScene;
class RenderInfoClass;

class W3DRealLight
{
public:
	/// The steps of one picture, called by RTS3DScene for the picture on the screen, not for reflections.
	static void beginScene(RTS3DScene &scene, RenderInfoClass &rinfo);	///< Collects the lights and draws the shadow map.
	static void lightGround(RenderInfoClass &rinfo);					///< After the terrain and before everything that stands on it.
	static void shadeCorners(RenderInfoClass &rinfo);					///< After all objects and before water and smoke.
	static void endScene();

	static Bool isActive();			///< TRUE between beginScene and endScene if the graphics card can do it: lamps and explosions are drawn here.
	static Bool hasSunShadows();	///< TRUE if there is a shadow map in this picture, then the old shadows are not needed.
};
