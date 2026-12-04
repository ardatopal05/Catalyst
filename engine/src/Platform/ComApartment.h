#pragma once

namespace Catalyst::ComApartment {
	// Windows: ana thread'in COM apartmanı. Uygulama başlarken, ses motorundan önce tek iş parçacıklı (STA) açılır:
	// Windows'un dosya/klasör seçme pencereleri (IFileDialog) ve ShellExecute bunu ister. Ses kütüphanesi (miniaudio)
	// çağıran thread'i aksi halde çok iş parçacıklı (MTA) açar ve bu pencereler açılmadan donar. Ses kütüphanesinin kendi
	// thread'leri kendi apartmanlarını açar, etkilenmez. Diğer platformlarda boş.
	void initializeMainThread();
	void shutdownMainThread();
}
