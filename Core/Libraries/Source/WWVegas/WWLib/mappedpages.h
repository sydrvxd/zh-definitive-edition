/*
**	Definitive Edition: The pages of an archive that is mapped into memory.
**
**	A page that was read once counts as memory of the game until Windows needs it for something else. Models and pictures are read only once, so
**	their pages are given back afterwards; they stay in the file cache of Windows and come back without the disk.
*/
#pragma once

#include <cstddef>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace mappedpages
{

// Fetches the pages from the disk without making the game larger. Returns when they are there.
inline void fetch(const void * data, size_t size)
{
	WIN32_MEMORY_RANGE_ENTRY range = { const_cast<void *>(data), size };
	PrefetchVirtualMemory(GetCurrentProcess(), 1, &range, 0);
}

// Gives the pages back, on a thread of Windows, because a large picture takes half a millisecond. Whoever still reads them only gets them again.
inline void release(const void * data, size_t size)
{
	typedef std::pair<void *, size_t> Range;
	Range * range = new Range(const_cast<void *>(data), size);
	const PTP_SIMPLE_CALLBACK work = [](PTP_CALLBACK_INSTANCE, void * context) {
		const Range * r = static_cast<Range *>(context);
		VirtualUnlock(r->first, r->second); // documented: pages that are not locked leave the working set
		delete r;
	};
	if (!TrySubmitThreadpoolCallback(work, range, nullptr))
		delete range;
}

} // namespace mappedpages
