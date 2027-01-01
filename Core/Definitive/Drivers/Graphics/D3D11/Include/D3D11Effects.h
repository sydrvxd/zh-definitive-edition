/*
**	Definitive Edition: Draws smoke, fire, dust, sparks and debris with Direct3D 11, see GraphicsDriver/Effects.h.
*/
#pragma once

#include "GraphicsDriver/Effects.h"

#include <cstdint>
#include <functional>
#include <vector>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace Definitive
{
namespace Graphics
{
namespace D3D11
{

class D3D11Effects
{
public:
	using Compile = std::function<bool(const char *name, const char *source, const char *target, std::vector<uint8_t> &code)>;

	D3D11Effects();
	~D3D11Effects();

	bool loadSheets(ID3D11Device *device, const Effects::Sheets &sheets);
	/// Draws into the targets that are bound. Changes nearly all states, the caller has to forget what it knows about them.
	bool draw(ID3D11Device *device, ID3D11DeviceContext *context, const Compile &compile, const Effects::Frame &frame);
	void release();

private:
	struct Impl;
	Impl *m;
};

} // namespace D3D11
} // namespace Graphics
} // namespace Definitive
