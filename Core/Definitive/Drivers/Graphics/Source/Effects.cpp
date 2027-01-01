/*
**	Definitive Edition: Connects the game with the graphics driver in use, see GraphicsDriver/Effects.h.
*/
#include "GraphicsDriver/Effects.h"

namespace Definitive
{
namespace Graphics
{
namespace Effects
{

static Hook s_hook;

void registerHook(const Hook &hook) { s_hook = hook; }

void unregisterHook(void *deviceToken)
{
	if (s_hook.deviceToken == deviceToken)
		s_hook = Hook();
}

bool loadSheets(void *device, const Sheets &sheets)
{
	return device != nullptr && s_hook.deviceToken == device && s_hook.loadSheets != nullptr && s_hook.loadSheets(device, sheets);
}

bool draw(void *device, const Frame &frame)
{
	return device != nullptr && s_hook.deviceToken == device && s_hook.draw != nullptr && s_hook.draw(device, frame);
}

} // namespace Effects
} // namespace Graphics
} // namespace Definitive
