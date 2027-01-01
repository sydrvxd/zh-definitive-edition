// Definitive Edition: cloth of the new models that waves in the vertex shader, see wave.h.

#include "WWLib/always.h"
#include "wave.h"

#include "dx8wrapper.h"
#include "WWMath/matrix3d.h"
#include "GraphicsDriver/GraphicsDriver.h"
#include "GraphicsDriver/SceneShared.h"

#include <cmath>
#include <cstring>

static void Set_Value(unsigned index, float value)
{
	unsigned bits;
	std::memcpy(&bits, &value, sizeof(bits));
	DX8Wrapper::Set_DX8_Render_State((D3DRENDERSTATETYPE)(Definitive::Graphics::kClothRenderState + index), bits);
}

float Wind_On_Cloth(const Vector3 & place)
{
	// cloth always moves a little, also on maps without a breeze
	return 0.6f + 0.9f * Definitive::Graphics::RHI::windAt(Definitive::Graphics::currentWind(), place.X, place.Y);
}

void Begin_Wave(const WaveStruct * wave, const Matrix3D & world)
{
	if (wave == nullptr) {
		return;
	}
	const Vector3 place = world.Get_Translation();
	Set_Value(0, wave->Across.X);
	Set_Value(1, wave->Across.Y);
	Set_Value(2, wave->Across.Z);
	Set_Value(3, wave->Length);
	const Definitive::Graphics::RHI::GfxWind & wind = Definitive::Graphics::currentWind();
	Set_Value(4, wind.seconds);
	Set_Value(5, std::fmod(place.X * 0.37f + place.Y * 0.23f + place.Z * 0.11f, 6.2831853f)); // no two flags in step
	Set_Value(6, 0.0f);
	Set_Value(7, Wind_On_Cloth(place));
}

void End_Wave(const WaveStruct * wave)
{
	if (wave != nullptr) {
		Set_Value(3, 0.0f);
	}
}

void Begin_Water(unsigned color)
{
	Set_Value(3, 0.0f);
	Set_Value(4, ((color >> 16) & 0xff) / 255.0f);
	Set_Value(5, ((color >> 8) & 0xff) / 255.0f);
	Set_Value(6, (color & 0xff) / 255.0f);
	DX8Wrapper::Set_DX8_Render_State((D3DRENDERSTATETYPE)Definitive::Graphics::kWaterRenderState, 1);
}

void End_Water()
{
	DX8Wrapper::Set_DX8_Render_State((D3DRENDERSTATETYPE)Definitive::Graphics::kWaterRenderState, 0);
}
