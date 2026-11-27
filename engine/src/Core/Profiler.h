#pragma once

// Profiling makroları (Tracy). TRACY_ENABLE, build/Catalyst.Common.props'ta Debug ve Release için tanımlıdır;
// Dist'te makrolar boşa düşer.
//
//   CATALYST_PROFILE_FRAME()          frame sonu işareti (Application, present'ten sonra)
//   CATALYST_PROFILE_FUNCTION()       bulunduğu fonksiyon için bir zone
//   CATALYST_PROFILE_SCOPE("isim")    bulunduğu scope için isimli bir zone
//
// Görüntülemek için Tracy Profiler (tracy-profiler.exe, aynı sürüm: v0.15.0) açılıp uygulamaya bağlanır.
// TRACY_ON_DEMAND açık olduğu için veri yalnızca profiler bağlıyken toplanır.

#ifdef TRACY_ENABLE
	#include <tracy/Tracy.hpp>

	#define CATALYST_PROFILE_FRAME()		FrameMark
	#define CATALYST_PROFILE_FUNCTION()		ZoneScoped
	#define CATALYST_PROFILE_SCOPE(name)	ZoneScopedN(name)
	#define CATALYST_PROFILE_THREAD(name)	tracy::SetThreadName(name)
#else
	#define CATALYST_PROFILE_FRAME()
	#define CATALYST_PROFILE_FUNCTION()
	#define CATALYST_PROFILE_SCOPE(name)
	#define CATALYST_PROFILE_THREAD(name)
#endif
