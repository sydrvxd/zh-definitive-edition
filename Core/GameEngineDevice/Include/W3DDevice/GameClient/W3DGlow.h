/*
**	Definitive Edition: Soft glow around bright parts of the picture, for example fire, explosions, lasers and lamps.
*/
#pragma once

class W3DGlow
{
public:
	static void render();  ///< Call it after the 3D scene and before the interface is drawn.
	static void release(); ///< Has to be called before the device is reset.
};
