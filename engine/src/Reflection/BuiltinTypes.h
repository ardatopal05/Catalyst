#pragma once

namespace Catalyst::Reflection {
	// Motorun bileşenlerinin ve enum'larının tip bilgisi (Transform, Camera, Light, MeshRenderer). Kayıt defteri ilk
	// sorgulandığında bir kez çağrılır.
	void registerBuiltinTypes();
}
