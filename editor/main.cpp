#include "EditorApp.h"
#include <verya/core/CrashHandler.h>

#ifdef _WIN32
	#ifndef WIN32_LEAN_AND_MEAN
		#define WIN32_LEAN_AND_MEAN
	#endif
	#ifndef NOMINMAX
		#define NOMINMAX
	#endif
	#include <windows.h>
	#include <objbase.h>

namespace {

struct ScopedComSta
{
	bool shouldUninit = false;
	ScopedComSta()
	{
		const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
		shouldUninit = (hr == S_OK || hr == S_FALSE);
	}
	~ScopedComSta()
	{
		if (shouldUninit)
			CoUninitialize();
	}
};

} // namespace
#endif

int main(int argc, char **argv)
{
#ifdef _WIN32
	ScopedComSta comSta;
#endif
	verya::CrashHandler::install("logs");
	verya::EditorApp app;
	return app.run(argc, argv);
}
